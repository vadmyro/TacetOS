// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "playlists/playlistsection.h"

#include "library/librarycontroller.h"
#include "library/trackmodel.h"
#include "playlists/ruleseditor.h"
#include "style/appfont.h"

#include <QCollator>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDragMoveEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QShortcut>
#include <QToolButton>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <playlistconstants.h>
#include <smart.h>

namespace tacetos {

namespace pl = playlists;

namespace {

constexpr int kPathRole = Qt::UserRole;
constexpr int kFolderRole = Qt::UserRole + 1;
constexpr int kSmartRole = Qt::UserRole + 2;
constexpr QLatin1String kItemMimeType{"application/x-tacetos-playlist-item"};

QString parentOf(const QString &path)
{
    return path.section(QLatin1Char('/'), 0, -2);
}

class Tree : public QTreeWidget
{
public:
    explicit Tree(PlaylistSection *section) : QTreeWidget(section), section_(section) {}

protected:
    QStringList mimeTypes() const override { return {pl::kTrackMimeType, kItemMimeType}; }
    QMimeData *mimeData(const QList<QTreeWidgetItem *> &items) const override
    {
        return items.isEmpty() ? nullptr : section_->dragData(items.first());
    }
    void dragEnterEvent(QDragEnterEvent *event) override
    {
        setState(DraggingState);
        event->acceptProposedAction();
    }
    void dragMoveEvent(QDragMoveEvent *event) override
    {
        QTreeWidgetItem *target = itemAt(event->position().toPoint());
        if (target && section_->canDrop(event->mimeData(), target))
            event->acceptProposedAction();
        else
            event->ignore();
    }
    void dropEvent(QDropEvent *event) override
    {
        QTreeWidgetItem *target = itemAt(event->position().toPoint());
        setState(NoState);
        // The tree is built again from the disk: Qt must not move or remove any row itself.
        event->setDropAction(Qt::CopyAction);
        if (target && section_->drop(event->mimeData(), target))
            event->accept();
        else
            event->ignore();
    }

private:
    PlaylistSection *section_;
};

} // namespace

QString trackCountText(qsizetype count)
{
    return count == 1 ? PlaylistSection::tr("1 track")
                      : PlaylistSection::tr("%1 tracks").arg(count);
}

PlaylistSection::PlaylistSection(LibraryController *controller, const TrackModel *model,
                                 QWidget *parent)
    : QWidget(parent), controller_(controller), model_(model)
{
    setObjectName(QStringLiteral("playlistSection"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->setSpacing(2);

    title_ = new QWidget(this);
    title_->setFixedHeight(28);
    title_->setAcceptDrops(true);
    title_->installEventFilter(this);
    auto *titleRow = new QHBoxLayout(title_);
    titleRow->setContentsMargins(12, 0, 4, 0);
    auto *name = new QLabel(tr("Playlists"), title_);
    name->setProperty("role", QStringLiteral("secondary"));
    name->setFont(fontFor(TextStyle::Secondary));
    titleRow->addWidget(name, 1);
    add_ = new QToolButton(title_);
    add_->setText(QStringLiteral("+"));
    add_->setToolTip(tr("New playlist"));
    add_->setAccessibleName(tr("New playlist"));
    add_->setPopupMode(QToolButton::InstantPopup);
    auto *menu = new QMenu(add_);
    connect(menu->addAction(tr("New playlist")), &QAction::triggered, this,
            [this] { newPlaylist(pl::kPlaylistFolder); });
    connect(menu->addAction(tr("New smart playlist...")), &QAction::triggered, this, [this] {
        QString folder = pl::kPlaylistFolder;
        if (const QTreeWidgetItem *current = tree_->currentItem()) {
            const QString path = current->data(0, kPathRole).toString();
            folder = current->data(0, kFolderRole).toBool() ? path
                                                            : path.section(QLatin1Char('/'), 0, -2);
        }
        newSmartPlaylist(folder);
    });
    connect(menu->addAction(tr("New folder")), &QAction::triggered, this,
            [this] { newFolder(pl::kPlaylistFolder); });
    connect(menu->addAction(tr("Import playlists...")), &QAction::triggered, this,
            &PlaylistSection::importRequested);
    add_->setMenu(menu);
    titleRow->addWidget(add_);
    layout->addWidget(title_);

    tree_ = new Tree(this);
    tree_->setObjectName(QStringLiteral("playlistTree"));
    tree_->setAccessibleName(tr("Playlists"));
    tree_->setColumnCount(2);
    tree_->setHeaderHidden(true);
    tree_->setIndentation(16);
    tree_->setFont(fontFor(TextStyle::Body));
    tree_->setFrameShape(QFrame::NoFrame);
    tree_->header()->setStretchLastSection(false);
    tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    tree_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tree_->setDragEnabled(true);
    tree_->setAcceptDrops(true);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    layout->addWidget(tree_, 1);
    empty_ = new QLabel(tr("No playlist yet"), this);
    empty_->setProperty("role", QStringLiteral("secondary"));
    empty_->setContentsMargins(12, 0, 0, 0);
    layout->addWidget(empty_, 1, Qt::AlignTop);

    connect(tree_, &QTreeWidget::currentItemChanged, this, [this] {
        // A folder only opens or closes: the page is kept.
        if (!building_ && !selected().isEmpty())
            emit playlistSelected(selected());
    });
    connect(tree_, &QTreeWidget::itemClicked, this, [](QTreeWidgetItem *item) {
        if (item->data(0, kFolderRole).toBool())
            item->setExpanded(!item->isExpanded());
    });
    connect(tree_, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *item, int column) {
        if (!building_ && column == 0)
            renamed(item);
    });
    connect(tree_, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        if (QMenu *shown = makeMenu(tree_->itemAt(pos)))
            shown->popup(tree_->viewport()->mapToGlobal(pos));
    });
    auto *rename =
        new QShortcut(QKeySequence(Qt::Key_F2), tree_, nullptr, nullptr, Qt::WidgetShortcut);
    connect(rename, &QShortcut::activated, this, [this] {
        if (tree_->currentItem())
            tree_->editItem(tree_->currentItem(), 0);
    });
    auto *erase =
        new QShortcut(QKeySequence(Qt::Key_Delete), tree_, nullptr, nullptr, Qt::WidgetShortcut);
    connect(erase, &QShortcut::activated, this, [this] { remove(tree_->currentItem()); });

    confirm_ = [this](const QString &text, const QString &button) {
        QMessageBox box(QMessageBox::Question, tr("Playlists"), text, QMessageBox::NoButton, this);
        box.setTextFormat(Qt::PlainText);
        QPushButton *yes = box.addButton(button, QMessageBox::AcceptRole);
        box.setDefaultButton(box.addButton(tr("Cancel"), QMessageBox::RejectRole));
        box.exec();
        return box.clickedButton() == yes;
    };
    askName_ = [this] { return QInputDialog::getText(this, tr("New playlist"), tr("Name")); };
    report_ = [this](const QString &text) { QMessageBox::warning(this, tr("Playlists"), text); };
    open_ = [](const QString &folder) { QDesktopServices::openUrl(QUrl::fromLocalFile(folder)); };
    runEditor_ = [](RulesEditor &editor) { return editor.exec() == QDialog::Accepted; };
}

void PlaylistSection::refresh()
{
    if (controller_->state() != library::LibraryState::Ready)
        return;
    if (!store_ || root_ != controller_->folder()) {
        root_ = controller_->folder();
        store_ = std::make_unique<pl::PlaylistStore>(root_);
        if (controller_->journal())
            pl::connectToJournal(store_.get(), controller_->journal());
        // Queued: a change can start inside a signal of the tree.
        connect(store_.get(), &pl::PlaylistStore::changed, this, &PlaylistSection::rebuild,
                Qt::QueuedConnection);
    }
    library::LibraryCache cache;
    const QDir data(controller_->dataFolder());
    if (cache.openReader(data.filePath(library::kCacheFile))) {
        tracks_ = cache.tracks();
        byPath_.clear();
        for (qsizetype i = 0; i < tracks_.size(); ++i)
            byPath_.insert(tracks_.at(i).path, i);
        index_ = pl::TrackIndex(tracks_);
    }
    store_->read();
    rebuild();
}

const library::CachedTrack *PlaylistSection::track(const QString &path) const
{
    const auto found = byPath_.constFind(path);
    return found == byPath_.constEnd() ? nullptr : &tracks_.at(*found);
}

void PlaylistSection::openFolderOf(const QString &path)
{
    open_(QFileInfo(QDir(root_).filePath(path)).absolutePath());
}

void PlaylistSection::rebuild()
{
    const QString current = selected();
    QStringList closed;
    for (const QString &folder : store_->folders()) {
        if (item(folder) && !item(folder)->isExpanded())
            closed << folder;
    }
    building_ = true;
    tree_->clear();

    QCollator collator;
    const auto less = [&collator](const QString &a, const QString &b) {
        return collator.compare(a.section(QLatin1Char('/'), -1), b.section(QLatin1Char('/'), -1)) <
               0;
    };
    const auto make = [this](const QString &path, const QString &name, bool folder) {
        QTreeWidgetItem *parent = item(parentOf(path));
        auto *made = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(tree_);
        made->setText(0, name);
        made->setData(0, kPathRole, path);
        made->setData(0, kFolderRole, folder);
        made->setSizeHint(0, QSize(0, 32));
        made->setFlags(made->flags() | Qt::ItemIsEditable);
        return made;
    };
    // Parents first, and in each level the folders before the playlists.
    QStringList folders = store_->folders();
    std::stable_sort(folders.begin(), folders.end(), less);
    std::stable_sort(folders.begin(), folders.end(), [](const QString &a, const QString &b) {
        return a.count(QLatin1Char('/')) < b.count(QLatin1Char('/'));
    });
    for (const QString &folder : std::as_const(folders)) {
        make(folder, folder.section(QLatin1Char('/'), -1), true)
            ->setExpanded(!closed.contains(folder));
    }

    QList<pl::PlaylistInfo> all = store_->playlists();
    std::stable_sort(all.begin(), all.end(), [&](const auto &a, const auto &b) {
        return collator.compare(a.name, b.name) < 0;
    });
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (const pl::PlaylistInfo &info : std::as_const(all)) {
        const QString name =
            info.showExtension ? info.path.section(QLatin1Char('/'), -1) : info.name;
        QTreeWidgetItem *made = make(info.path, name, false);
        made->setData(0, kSmartRole, info.smart);
        qsizetype count = 0;
        QString sign;
        if (info.smart) {
            const auto parsed = pl::loadSmart(QDir(root_).filePath(info.path));
            if (parsed.ok()) {
                count = pl::evaluate(parsed.definition, tracks_, model_->settings(), now).size();
                sign = QStringLiteral("⚙ ") + QString::number(count);
            } else {
                sign = QStringLiteral("⚠");
            }
        } else {
            pl::LoadedPlaylist loaded;
            const bool read = store_->load(info.path, index_, &loaded);
            for (const pl::LibraryEntry &entry : std::as_const(loaded.entries))
                count += entry.track.isEmpty() ? 0 : 1;
            sign = QString::number(count);
            if (!read || count < loaded.entries.size())
                sign.prepend(QStringLiteral("⚠ "));
        }
        made->setText(1, sign);
        made->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
        if (count > pl::kPlaylistLoadDefaultOld) {
            made->setToolTip(1, tr("Some iPods load only the first 2,000 tracks of a playlist. "
                                   "It is a setting of the iPod."));
        }
    }
    tree_->setVisible(tree_->topLevelItemCount() > 0);
    empty_->setVisible(tree_->topLevelItemCount() == 0);
    if (item(current))
        tree_->setCurrentItem(item(current));
    else
        tree_->setCurrentItem(nullptr);
    building_ = false;
    emit refreshed();
}

QTreeWidgetItem *PlaylistSection::item(const QString &path) const
{
    for (QTreeWidgetItemIterator it(tree_); *it; ++it) {
        if ((*it)->data(0, kPathRole).toString() == path)
            return *it;
    }
    return nullptr;
}

QString PlaylistSection::selected() const
{
    const QTreeWidgetItem *current = tree_->currentItem();
    if (!current || current->data(0, kFolderRole).toBool())
        return {};
    return current->data(0, kPathRole).toString();
}

void PlaylistSection::select(const QString &path)
{
    if (item(path))
        tree_->setCurrentItem(item(path));
}

void PlaylistSection::clearSelection()
{
    building_ = true;
    tree_->setCurrentItem(nullptr);
    tree_->clearSelection();
    building_ = false;
}

bool PlaylistSection::succeeded(const pl::StoreResult &result)
{
    if (!result.ok)
        report_(errorText(result.error));
    return result.ok;
}

QString PlaylistSection::freeName(const QString &folder, const QString &base) const
{
    QString name = base;
    // Only a taken name is worth another try.
    const QString taken = store_->nameError(folder, base);
    for (int i = 2; i < 100 && !taken.isEmpty() && !store_->nameError(folder, name).isEmpty(); ++i)
        name = QStringLiteral("%1 %2").arg(base).arg(i);
    return name;
}

void PlaylistSection::newPlaylist(const QString &folder)
{
    if (!store_)
        return;
    const auto result = store_->createPlaylist(folder, freeName(folder, tr("New playlist")));
    if (!succeeded(result))
        return;
    editLater(result.path);
}

void PlaylistSection::newFolder(const QString &parent)
{
    if (!store_)
        return;
    const auto result = store_->createFolder(parent, freeName(parent, tr("New folder")));
    if (!succeeded(result))
        return;
    editLater(result.path);
}

// Queued behind the rebuild of the tree, which would close the editor of the name.
void PlaylistSection::editLater(const QString &path)
{
    QMetaObject::invokeMethod(
        this,
        [this, path] {
            if (QTreeWidgetItem *made = item(path)) {
                tree_->setCurrentItem(made);
                tree_->editItem(made, 0);
            }
        },
        Qt::QueuedConnection);
}

void PlaylistSection::renamed(QTreeWidgetItem *changed)
{
    const QString path = changed->data(0, kPathRole).toString();
    const bool folder = changed->data(0, kFolderRole).toBool();
    const bool current = changed == tree_->currentItem();
    const auto result = folder ? store_->renameFolder(path, changed->text(0))
                               : store_->renamePlaylist(path, changed->text(0));
    // Queued: the tree cannot be built again while it is telling about this item.
    QMetaObject::invokeMethod(
        this,
        [this, result, current] {
            succeeded(result);
            rebuild();
            if (result.ok && current)
                select(result.path);
        },
        Qt::QueuedConnection);
}

void PlaylistSection::remove(const QTreeWidgetItem *target)
{
    if (!target)
        return;
    const QString path = target->data(0, kPathRole).toString();
    const bool folder = target->data(0, kFolderRole).toBool();
    QString text;
    if (folder) {
        const int count = store_->playlistCount(path);
        text = count == 1
                   ? tr("Delete the folder \"%1\" and its 1 playlist? The tracks stay in your "
                        "library.")
                         .arg(target->text(0))
                   : tr("Delete the folder \"%1\" and its %2 playlists? The tracks stay in your "
                        "library.")
                         .arg(target->text(0), QString::number(count));
    } else {
        text =
            tr("Delete the playlist \"%1\"? The tracks stay in your library.").arg(target->text(0));
    }
    if (!confirm_(text, tr("Delete")))
        return;
    succeeded(folder ? store_->deleteFolder(path) : store_->deletePlaylist(path));
}

QMenu *PlaylistSection::makeMenu(QTreeWidgetItem *target)
{
    if (!target)
        return nullptr;
    delete menu_;
    menu_ = new QMenu(this);
    const QString path = target->data(0, kPathRole).toString();
    const bool folder = target->data(0, kFolderRole).toBool();
    const auto add = [this](const QString &text, auto slot) {
        QAction *action = menu_->addAction(text);
        connect(action, &QAction::triggered, this, slot);
        return action;
    };
    if (folder) {
        add(tr("New playlist here"), [this, path] { newPlaylist(path); });
        add(tr("New smart playlist here..."), [this, path] { newSmartPlaylist(path); });
        add(tr("New folder here"), [this, path] { newFolder(path); });
    }
    add(tr("Rename"), [this, path] {
        if (item(path))
            tree_->editItem(item(path), 0);
    });
    add(tr("Delete"), [this, path] { remove(item(path)); });
    if (!folder) {
        add(tr("Show in the file manager"), [this, path] { openFolderOf(path); });
        if (target->data(0, kSmartRole).toBool())
            add(tr("Edit rules..."), [this, path] { editRules(path); });
    }
    return menu_;
}

QMimeData *PlaylistSection::dragData(const QTreeWidgetItem *source) const
{
    auto *data = new QMimeData;
    data->setData(kItemMimeType, source->data(0, kPathRole).toString().toUtf8());
    return data;
}

bool PlaylistSection::canDrop(const QMimeData *data, const QTreeWidgetItem *target) const
{
    if (data->hasFormat(pl::kTrackMimeType)) {
        return target && !target->data(0, kFolderRole).toBool() &&
               !target->data(0, kSmartRole).toBool();
    }
    if (!data->hasFormat(kItemMimeType) || (target && !target->data(0, kFolderRole).toBool()))
        return false;
    const QString source = QString::fromUtf8(data->data(kItemMimeType));
    const QString folder =
        target ? target->data(0, kPathRole).toString() : QString(pl::kPlaylistFolder);
    return folder != source && !folder.startsWith(source + QLatin1Char('/')) &&
           parentOf(source) != folder;
}

bool PlaylistSection::drop(const QMimeData *data, const QTreeWidgetItem *target)
{
    if (!store_ || !canDrop(data, target))
        return false;
    if (data->hasFormat(pl::kTrackMimeType)) {
        addTracks(target->data(0, kPathRole).toString(),
                  QString::fromUtf8(data->data(pl::kTrackMimeType))
                      .split(QLatin1Char('\n'), Qt::SkipEmptyParts));
        return true;
    }
    const QString source = QString::fromUtf8(data->data(kItemMimeType));
    const QString folder =
        target ? target->data(0, kPathRole).toString() : QString(pl::kPlaylistFolder);
    return succeeded(store_->folders().contains(source) ? store_->moveFolder(source, folder)
                                                        : store_->movePlaylist(source, folder));
}

bool PlaylistSection::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == title_ &&
        (event->type() == QEvent::DragEnter || event->type() == QEvent::Drop)) {
        auto *dragged = static_cast<QDropEvent *>(event);
        if (canDrop(dragged->mimeData(), nullptr)) {
            dragged->setDropAction(Qt::CopyAction);
            dragged->accept();
            if (event->type() == QEvent::Drop)
                drop(dragged->mimeData(), nullptr);
        }
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void PlaylistSection::addTracks(const QString &playlist, const QStringList &added)
{
    pl::LoadedPlaylist loaded;
    if (!store_ || !store_->load(playlist, index_, &loaded)) {
        report_(tr("The playlist could not be saved: %1").arg(playlist));
        return;
    }
    succeeded(store_->addTracks(loaded, loaded.entries.size(), added));
}

void PlaylistSection::fillAddMenu(QMenu *menu, const QString &folder, const QStringList &added)
{
    for (const QString &sub : store_->folders()) {
        if (parentOf(sub) == folder && store_->playlistCount(sub) > 0)
            fillAddMenu(menu->addMenu(sub.section(QLatin1Char('/'), -1)), sub, added);
    }
    for (const pl::PlaylistInfo &info : store_->playlists()) {
        if (info.folder != folder || info.smart)
            continue;
        connect(menu->addAction(info.name), &QAction::triggered, this,
                [this, path = info.path, added] { addTracks(path, added); });
    }
}

void PlaylistSection::extendTrackMenu(QMenu *menu, const QStringList &chosen)
{
    if (!store_ || chosen.isEmpty())
        return;
    QMenu *addTo = menu->addMenu(tr("Add to playlist"));
    addTo->setObjectName(QStringLiteral("addToPlaylist"));
    fillAddMenu(addTo, pl::kPlaylistFolder, chosen);
    connect(addTo->addAction(tr("New playlist...")), &QAction::triggered, this, [this, chosen] {
        const QString name = askName_();
        if (name.isEmpty())
            return;
        const auto result = store_->createPlaylist(pl::kPlaylistFolder, name);
        if (succeeded(result))
            addTracks(result.path, chosen);
    });
    QMenu *ofFolder = menu->addMenu(tr("Make a playlist of a folder"));
    ofFolder->setObjectName(QStringLiteral("playlistOfFolder"));
    // From the folder of the first track up to its area.
    for (QString folder = parentOf(chosen.first()); !folder.isEmpty(); folder = parentOf(folder)) {
        connect(ofFolder->addAction(folder), &QAction::triggered, this,
                [this, folder] { createFromFolder(folder); });
    }
}

void PlaylistSection::createFromFolder(const QString &folder)
{
    const QDir root(root_);
    root.mkpath(pl::kPlaylistFolder);
    const QString name = freeName(pl::kPlaylistFolder, pl::folderPlaylistName(folder));
    if (const QString error = store_->nameError(pl::kPlaylistFolder, name); !error.isEmpty()) {
        report_(errorText(error));
        return;
    }
    const QString path =
        QStringLiteral("%1/%2.%3").arg(pl::kPlaylistFolder, name, pl::kSmartExtension);
    if (!pl::saveSmart(root.filePath(path), pl::folderDefinition(folder))) {
        report_(tr("The playlist could not be saved: %1").arg(name));
        return;
    }
    store_->read();
    rebuild();
    select(path);
}

void PlaylistSection::newSmartPlaylist(const QString &folder)
{
    if (!store_)
        return;
    RulesEditor::Context context{
        root_, tracks_, model_->settings(), model_->foundCategories(),
        [this, folder](const QString &name) { return store_->nameError(folder, name); }};
    RulesEditor editor(std::move(context), true, freeName(folder, tr("New playlist")), {}, this);
    if (!runEditor_(editor))
        return;
    const QDir root(root_);
    root.mkpath(folder);
    const QString path = QStringLiteral("%1/%2.%3").arg(folder, editor.name(), pl::kSmartExtension);
    if (!pl::saveSmart(root.filePath(path), editor.definition())) {
        report_(tr("The playlist could not be saved: %1").arg(editor.name()));
        return;
    }
    store_->read();
    rebuild();
    select(path);
}

void PlaylistSection::editRules(const QString &path)
{
    if (!store_)
        return;
    const QString folder = path.section(QLatin1Char('/'), 0, -2);
    const QString name = path.section(QLatin1Char('/'), -1).section(QLatin1Char('.'), 0, -2);
    const auto parsed = pl::loadSmart(QDir(root_).filePath(path));
    RulesEditor::Context context{root_, tracks_, model_->settings(), model_->foundCategories(),
                                 [this, folder, path](const QString &typed) {
                                     return store_->nameError(folder, typed, path);
                                 }};
    // A file that cannot be read is written over with what the user saves.
    RulesEditor editor(std::move(context), false, name,
                       parsed.ok() ? parsed.definition : pl::SmartDefinition(), this);
    if (!runEditor_(editor))
        return;
    QString saved = path;
    if (editor.name() != name) {
        const auto result = store_->renamePlaylist(path, editor.name());
        if (!succeeded(result))
            return;
        saved = result.path;
    }
    if (!pl::saveSmart(QDir(root_).filePath(saved), editor.definition()))
        report_(tr("The playlist could not be saved: %1").arg(editor.name()));
    store_->read();
    rebuild();
    select(saved);
    emit refreshed(); // the page reads its file again
}

QString PlaylistSection::errorText(const QString &error)
{
    if (error == QLatin1String("empty"))
        return tr("This name is empty.");
    if (error == QLatin1String("bad-character"))
        return tr("This name has a character that is not allowed.");
    if (error == QLatin1String("bad-edge"))
        return tr("This name starts or ends with a space or a dot.");
    if (error == QLatin1String("taken"))
        return tr("Another playlist here has this name.");
    if (error == QLatin1String("the file changed on the disk"))
        return tr("The playlist changed on the disk. It was read again.");
    if (error == QLatin1String("the system refused the trash"))
        return tr("The system could not move it to the trash. Nothing was deleted.");
    return tr("The playlist could not be saved: %1").arg(error);
}

} // namespace tacetos
