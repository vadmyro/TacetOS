// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "library/rulespage.h"

#include "artisttable.h"
#include "cache.h"
#include "import/importsettingsview.h"
#include "library/artisttablemodel.h"
#include "library/librarycontroller.h"
#include "rules.h"
#include "style/appfont.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QShortcut>
#include <QStyledItemDelegate>
#include <QTableView>
#include <QUrl>
#include <QVBoxLayout>

namespace tacetos {

using namespace library;

namespace {

QString ltr(const char *text)
{
    return QCoreApplication::translate("library", text);
}

QString shortPath(const QString &path)
{
    const QString home = QDir::cleanPath(QDir::homePath());
    if (!home.isEmpty() && (path == home || path.startsWith(home + QLatin1Char('/'))))
        return QStringLiteral("~") + path.mid(home.size());
    return path;
}

// The message under the name field for the rule of `library.md` section 9 that a name breaks.
QString problemText(const SettingsProblem &problem)
{
    if (problem.reason == QLatin1String("duplicate"))
        return ltr("This name is already in the list.");
    if (problem.reason == QLatin1String("empty"))
        return ltr("The name is empty.");
    if (problem.reason == QLatin1String("too-long"))
        return ltr("This name is too long.");
    if (problem.reason == QLatin1String("bad-edge"))
        return ltr("A name cannot start or end with a space or a dot.");
    return ltr("This name has a character that cannot be used.");
}

// The name asked by a small dialog, with the message of `check` under the field.
QString promptDialog(QWidget *parent, const QString &title, const QString &initial,
                     const std::function<QString(const QString &)> &check)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    auto *layout = new QVBoxLayout(&dialog);
    auto *edit = new QLineEdit(initial, &dialog);
    auto *hint = new QLabel(&dialog);
    hint->setProperty("role", QStringLiteral("secondary"));
    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    auto *ok = new QPushButton(ltr("OK"), &dialog);
    auto *cancel = new QPushButton(ltr("Cancel"), &dialog);
    buttons->addWidget(cancel);
    buttons->addWidget(ok);
    layout->addWidget(new QLabel(title, &dialog));
    layout->addWidget(edit);
    layout->addWidget(hint);
    layout->addLayout(buttons);
    auto update = [&] {
        const QString message = check(edit->text());
        hint->setText(message);
        ok->setEnabled(message.isEmpty());
    };
    QObject::connect(edit, &QLineEdit::textChanged, &dialog, update);
    QObject::connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
    QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    update();
    return dialog.exec() == QDialog::Accepted ? edit->text() : QString();
}

// Section 10.7: what the import would do, before anything is written.
std::optional<bool> importDialog(QWidget *parent, const ImportPlan &plan)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(ltr("Import artists"));
    auto *layout = new QVBoxLayout(&dialog);
    auto line = [&](const QString &text) { layout->addWidget(new QLabel(text, &dialog)); };
    line(ltr("%1 new artists").arg(plan.added.size()));
    line(ltr("%1 already here").arg(plan.alreadyHere));
    line(ltr("%1 with another place").arg(plan.otherPlace.size()));
    auto *use = new QCheckBox(
        ltr("Use the imported place for these %1").arg(plan.otherPlace.size()), &dialog);
    use->setEnabled(!plan.otherPlace.isEmpty());
    layout->addWidget(use);
    if (plan.notInLists > 0) {
        line(ltr("%1 name places that are not in your lists").arg(plan.notInLists));
        for (const QString &genre : plan.missingGenres)
            line(ltr("Add %1 to your genres first").arg(genre));
        for (const QString &language : plan.missingLanguages)
            line(ltr("Add %1 to your languages first").arg(language));
    }
    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    auto *cancel = new QPushButton(ltr("Cancel"), &dialog);
    auto *go = new QPushButton(ltr("Import"), &dialog);
    go->setDefault(true);
    buttons->addWidget(cancel);
    buttons->addWidget(go);
    layout->addLayout(buttons);
    auto update = [&] {
        go->setEnabled(!plan.added.isEmpty() || (use->isChecked() && !plan.otherPlace.isEmpty()));
    };
    QObject::connect(use, &QCheckBox::toggled, &dialog, update);
    QObject::connect(go, &QPushButton::clicked, &dialog, &QDialog::accept);
    QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    update();
    if (dialog.exec() != QDialog::Accepted)
        return std::nullopt;
    return use->isChecked();
}

// The combo boxes of the Genre and Language cells.
class PlaceDelegate : public QStyledItemDelegate
{
public:
    PlaceDelegate(ArtistTableModel *model, QObject *parent)
        : QStyledItemDelegate(parent), model_(model)
    {
    }

    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option,
                          const QModelIndex &index) const override
    {
        if (index.column() == ArtistTableModel::NameColumn)
            return QStyledItemDelegate::createEditor(parent, option, index);
        auto *combo = new QComboBox(parent);
        combo->addItems(index.column() == ArtistTableModel::GenreColumn ? model_->genres()
                                                                        : model_->languages());
        return combo;
    }

    void setEditorData(QWidget *editor, const QModelIndex &index) const override
    {
        if (auto *combo = qobject_cast<QComboBox *>(editor))
            combo->setCurrentText(index.data(Qt::EditRole).toString());
        else
            QStyledItemDelegate::setEditorData(editor, index);
    }

    void setModelData(QWidget *editor, QAbstractItemModel *model,
                      const QModelIndex &index) const override
    {
        if (auto *combo = qobject_cast<QComboBox *>(editor))
            model->setData(index, combo->currentText(), Qt::EditRole);
        else
            QStyledItemDelegate::setModelData(editor, model, index);
    }

private:
    ArtistTableModel *model_;
};

} // namespace

// What a job on `Artists.tsv` does (sections 10.5 to 10.7), run in the worker thread.
struct RulesPage::TableJob
{
    enum class Kind { Edit, Add, Remove, Import } kind = Kind::Add;
    int line = -1;
    QString name;
    Place place;
    QList<int> lines;
    ImportPlan plan;
    bool useImportedPlaces = false;
};

RulesPage::RulesPage(LibraryController *controller, QWidget *parent)
    : QWidget(parent), controller_(controller)
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("rulesScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    outer->addWidget(scroll);
    auto *content = new QWidget(scroll);
    scroll->setWidget(content);
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(24, 20, 24, 20);
    layout->setSpacing(10);

    auto heading = [&](const QString &text) {
        auto *label = new QLabel(text, content);
        label->setFont(fontFor(TextStyle::Title));
        layout->addSpacing(8);
        layout->addWidget(label);
    };
    auto button = [&](const QString &text, const char *name, QWidget *parent) {
        auto *b = new QPushButton(text, parent);
        b->setObjectName(QLatin1String(name));
        b->setFont(fontFor(TextStyle::Button));
        return b;
    };

    message_ = new QLabel(content);
    message_->setObjectName(QStringLiteral("rulesMessage"));
    message_->setFont(fontFor(TextStyle::Body));
    message_->setWordWrap(true);
    message_->hide();
    layout->addWidget(message_);

    heading(ltr("Library folder"));
    auto *folderRow = new QHBoxLayout;
    folderLabel_ = new QLabel(content);
    folderLabel_->setObjectName(QStringLiteral("rulesFolder"));
    folderLabel_->setFont(fontFor(TextStyle::Body));
    show_ = button(ltr("Show in the file manager"), "rulesShow", content);
    change_ = button(ltr("Change folder..."), "rulesChange", content);
    folderRow->addWidget(folderLabel_, 1);
    folderRow->addWidget(show_);
    folderRow->addWidget(change_);
    layout->addLayout(folderRow);
    connect(show_, &QPushButton::clicked, this, &RulesPage::showFolder);
    connect(change_, &QPushButton::clicked, this, &RulesPage::changeFolder);

    // Import section 17.4, after the library folder.
    heading(QCoreApplication::translate("import", "Import"));
    importSettings_ = new ImportSettingsView(controller_, content);
    layout->addWidget(importSettings_);

    const struct
    {
        Section section;
        const char *title;
        const char *prefix;
    } sections[] = {{Section::Genres, "Genres", "genres"},
                    {Section::Languages, "Languages", "languages"},
                    {Section::Categories, "Categories", "categories"}};
    for (const auto &entry : sections) {
        heading(QCoreApplication::translate("library", entry.title));
        Block &block = blocks_[int(entry.section)];
        block = buildBlock(QString::fromLatin1(entry.prefix), entry.section, content);
        layout->addWidget(block.list);
        auto *row = new QHBoxLayout;
        for (QPushButton *b : {block.add, block.rename, block.remove, block.up, block.down})
            row->addWidget(b);
        row->addStretch(1);
        layout->addLayout(row);
        if (entry.section == Section::Categories) {
            found_ = new QListWidget(content);
            found_->setObjectName(QStringLiteral("categoriesFound"));
            found_->setMaximumHeight(110);
            addToList_ = button(ltr("Add to the list"), "categoriesAddToList", content);
            layout->addWidget(found_);
            layout->addWidget(addToList_, 0, Qt::AlignLeft);
            connect(found_, &QListWidget::currentRowChanged, this, [this] { updateButtons(); });
            connect(addToList_, &QPushButton::clicked, this, [this] {
                if (found_->currentItem())
                    addFoundCategory(found_->currentItem()->text());
            });
        }
    }

    heading(ltr("Artist table"));
    search_ = new QLineEdit(content);
    search_->setObjectName(QStringLiteral("artistSearch"));
    search_->setPlaceholderText(ltr("Search artists"));
    search_->setClearButtonEnabled(true);
    layout->addWidget(search_);
    model_ = new ArtistTableModel(this);
    table_ = new QTableView(content);
    table_->setObjectName(QStringLiteral("artistTable"));
    table_->setModel(model_);
    table_->setItemDelegate(new PlaceDelegate(model_, table_));
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->verticalHeader()->hide();
    table_->setMinimumHeight(260);
    layout->addWidget(table_);
    auto *tableButtons = new QHBoxLayout;
    addArtist_ = button(ltr("Add"), "artistAdd", content);
    removeArtist_ = button(ltr("Remove"), "artistRemove", content);
    import_ = button(ltr("Import..."), "artistImport", content);
    for (QPushButton *b : {addArtist_, removeArtist_, import_})
        tableButtons->addWidget(b);
    tableButtons->addStretch(1);
    layout->addLayout(tableButtons);
    otherLines_ = new QLabel(content);
    otherLines_->setObjectName(QStringLiteral("artistOtherLines"));
    otherLines_->setProperty("role", QStringLiteral("secondary"));
    layout->addWidget(otherLines_);
    layout->addStretch(1);

    connect(search_, &QLineEdit::textChanged, model_, &ArtistTableModel::setSearch);
    connect(model_, &ArtistTableModel::editRequested, this, &RulesPage::editArtist);
    connect(model_, &ArtistTableModel::addRequested, this, &RulesPage::addArtist);
    connect(addArtist_, &QPushButton::clicked, this, [this] {
        if (!model_->beginAdd())
            return;
        const QModelIndex index = model_->index(model_->rowCount() - 1, 0);
        table_->setCurrentIndex(index);
        table_->edit(index);
    });
    connect(removeArtist_, &QPushButton::clicked, this, &RulesPage::removeSelectedArtists);
    connect(import_, &QPushButton::clicked, this, &RulesPage::importArtists);
    connect(table_->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            [this] { updateButtons(); });
    auto *del = new QShortcut(QKeySequence(Qt::Key_Delete), table_);
    del->setContext(Qt::WidgetShortcut);
    connect(del, &QShortcut::activated, this, &RulesPage::removeSelectedArtists);

    connect(controller_, &LibraryController::stateChanged, this, [this] {
        bindWorker();
        if (!busy())
            reload();
    });
    bindWorker();
    reload();
}

RulesPage::Block RulesPage::buildBlock(const QString &prefix, Section section, QWidget *parent)
{
    Block block;
    block.list = new QListWidget(parent);
    block.list->setObjectName(prefix + QStringLiteral("List"));
    block.list->setDragDropMode(QAbstractItemView::InternalMove);
    block.list->setMaximumHeight(150);
    auto make = [&](const QString &text, const QString &suffix) {
        auto *b = new QPushButton(text, parent);
        b->setObjectName(prefix + suffix);
        b->setFont(fontFor(TextStyle::Button));
        return b;
    };
    block.add = make(ltr("Add"), QStringLiteral("Add"));
    block.rename = make(ltr("Rename"), QStringLiteral("Rename"));
    block.remove = make(ltr("Remove"), QStringLiteral("Remove"));
    block.up = make(ltr("Move up"), QStringLiteral("Up"));
    block.down = make(ltr("Move down"), QStringLiteral("Down"));

    QListWidget *list = block.list;
    connect(list, &QListWidget::currentRowChanged, this, [this] { updateButtons(); });
    connect(block.add, &QPushButton::clicked, this, [this, section] {
        const QString name = namePrompt_ ? namePrompt_(ltr("Add"), QString(),
                                                       [this, section](const QString &text) {
                                                           return check(section, text, QString());
                                                       })
                                         : promptDialog(this, ltr("Add"), QString(),
                                                        [this, section](const QString &text) {
                                                            return check(section, text, QString());
                                                        });
        if (!name.isEmpty())
            addName(section, name);
    });
    connect(block.rename, &QPushButton::clicked, this, [this, section, list] {
        if (!list->currentItem())
            return;
        const QString old = list->currentItem()->text();
        auto checker = [this, section, old](const QString &text) {
            return check(section, text, old);
        };
        const QString name = namePrompt_ ? namePrompt_(ltr("Rename"), old, checker)
                                         : promptDialog(this, ltr("Rename"), old, checker);
        if (!name.isEmpty())
            renameName(section, old, name);
    });
    connect(block.remove, &QPushButton::clicked, this, [this, section, list] {
        if (list->currentItem())
            removeName(section, list->currentItem()->text());
    });
    connect(block.up, &QPushButton::clicked, this, [this, section, list] {
        if (list->currentItem() && list->currentRow() > 0)
            moveName(section, list->currentItem()->text(), list->currentRow() - 1);
    });
    connect(block.down, &QPushButton::clicked, this, [this, section, list] {
        if (list->currentItem() && list->currentRow() < list->count() - 1)
            moveName(section, list->currentItem()->text(), list->currentRow() + 1);
    });
    // Dragging: the name whose place changed goes to its new place.
    connect(list->model(), &QAbstractItemModel::rowsMoved, this, [this, section, list] {
        QStringList now;
        for (int i = 0; i < list->count(); ++i)
            now.append(list->item(i)->text());
        const QStringList old = namesOf(section);
        for (const QString &name : old) {
            QStringList without = old;
            without.removeAll(name);
            without.insert(now.indexOf(name), name);
            if (without == now && now != old) {
                moveName(section, name, now.indexOf(name));
                return;
            }
        }
        reload();
    });
    return block;
}

PlacePart RulesPage::partOf(Section section) const
{
    return section == Section::Languages ? PlacePart::Language : PlacePart::Genre;
}

QStringList RulesPage::namesOf(Section section) const
{
    switch (section) {
    case Section::Genres:
        return settings_.genres;
    case Section::Languages:
        return settings_.languages;
    case Section::Categories:
        return settings_.categories;
    }
    return {};
}

QListWidget *RulesPage::list(Section section) const
{
    return blocks_[int(section)].list;
}
QPushButton *RulesPage::addButton(Section s) const
{
    return blocks_[int(s)].add;
}
QPushButton *RulesPage::renameButton(Section s) const
{
    return blocks_[int(s)].rename;
}
QPushButton *RulesPage::removeButton(Section s) const
{
    return blocks_[int(s)].remove;
}
QPushButton *RulesPage::upButton(Section s) const
{
    return blocks_[int(s)].up;
}
QPushButton *RulesPage::downButton(Section s) const
{
    return blocks_[int(s)].down;
}

QString RulesPage::check(Section section, const QString &candidate, const QString &old) const
{
    LibrarySettings next = settings_;
    QStringList *names = section == Section::Genres      ? &next.genres
                         : section == Section::Languages ? &next.languages
                                                         : &next.categories;
    if (!old.isEmpty())
        names->removeAll(old);
    names->append(candidate);
    const std::optional<SettingsProblem> problem = LibrarySettings::validate(next);
    return problem ? problemText(*problem) : QString();
}

void RulesPage::bindWorker()
{
    LibraryWorker *worker = controller_->worker();
    if (worker == boundWorker_.data())
        return;
    for (const QMetaObject::Connection &connection : std::as_const(connections_))
        disconnect(connection);
    connections_.clear();
    boundWorker_ = worker;
    if (!worker)
        return;
    connections_ << connect(worker, &LibraryWorker::rulesChangeFinished, this,
                            &RulesPage::onRulesFinished);
    connections_ << connect(worker, &LibraryWorker::placingFinished, this, [this] {
        if (pending_ == Pending::Placing)
            finishChange();
    });
    connections_ << connect(worker, &LibraryWorker::jobFinished, this,
                            [this](quint64 id, bool ran) {
                                if (pending_ == Pending::Table && id == tableJobId_ && !ran)
                                    finishChange();
                            });
    connections_ << connect(worker, &LibraryWorker::scanFinished, this, [this] {
        if (!busy())
            reload();
    });
}

void RulesPage::say(const QString &text)
{
    message_->setText(text);
    message_->setVisible(!text.isEmpty());
}

int RulesPage::ask(const QString &text, const QStringList &buttons)
{
    if (asker_)
        return asker_(text, buttons);
    QMessageBox box(this);
    box.setText(text);
    QList<QPushButton *> added;
    for (const QString &name : buttons)
        added.append(box.addButton(name, QMessageBox::AcceptRole));
    QPushButton *cancel = box.addButton(ltr("Cancel"), QMessageBox::RejectRole);
    box.setEscapeButton(cancel);
    box.exec();
    return added.indexOf(qobject_cast<QPushButton *>(box.clickedButton()));
}

void RulesPage::reload()
{
    const bool ready = controller_->state() == LibraryState::Ready;
    const QString root = controller_->folder();
    folderLabel_->setText(shortPath(root));
    tracks_.clear();
    artists_ = ArtistFile::fromBytes({});
    artistBytes_.clear();
    settings_ = LibrarySettings::defaults();
    readOnly_ = !ready;
    if (ready) {
        const LibrarySettings::LoadResult loaded = LibrarySettings::load(root);
        readOnly_ = loaded.status == LibrarySettings::Status::Broken ||
                    !controller_->settingsProblem().isEmpty();
        settings_ = loaded.settings;
        settingsStamp_ = stampOf(root, QStringLiteral("Library.json"));
        artistsStamp_ = stampOf(root, QStringLiteral("Artists.tsv"));
        QFile file(QDir(root).filePath(QStringLiteral("Artists.tsv")));
        if (file.open(QIODevice::ReadOnly))
            artistBytes_ = file.readAll();
        artists_ = ArtistFile::fromBytes(artistBytes_);
        LibraryCache cache;
        if (cache.openReader(QDir(controller_->dataFolder()).filePath(kCacheFile)))
            tracks_ = cache.tracks();
    }

    for (Section section : {Section::Genres, Section::Languages, Section::Categories}) {
        QListWidget *view = list(section);
        const QString current = view->currentItem() ? view->currentItem()->text() : QString();
        view->blockSignals(true);
        view->clear();
        view->addItems(namesOf(section));
        view->blockSignals(false);
        const QList<QListWidgetItem *> same = view->findItems(current, Qt::MatchExactly);
        view->setCurrentItem(same.isEmpty() ? nullptr : same.first());
    }

    // The categories of tracks that no known list holds, in italics.
    QStringList extra;
    for (const CachedTrack &track : std::as_const(tracks_)) {
        for (const QString &name : track.info.grouping) {
            bool known = false;
            for (const QString &other : std::as_const(settings_.categories))
                known = known || other.compare(name, Qt::CaseInsensitive) == 0;
            for (const QString &other : std::as_const(extra))
                known = known || other.compare(name, Qt::CaseInsensitive) == 0;
            if (!known && !name.isEmpty())
                extra.append(name);
        }
    }
    extra.sort(Qt::CaseInsensitive);
    found_->clear();
    found_->addItems(extra);
    for (int i = 0; i < found_->count(); ++i) {
        QFont font = found_->item(i)->font();
        font.setItalic(true);
        found_->item(i)->setFont(font);
    }

    model_->setRows(artists_.rows(settings_.genres, settings_.languages), settings_.genres,
                    settings_.languages);
    const int others = artists_.otherLineCount();
    otherLines_->setText(others > 0 ? ltr("%1 lines of Artists.tsv are comments or not artists, "
                                          "and are kept as they are.")
                                          .arg(others)
                                    : QString());
    updateButtons();
}

void RulesPage::updateButtons()
{
    const bool on = !readOnly_ && !busy();
    show_->setEnabled(controller_->state() == LibraryState::Ready);
    change_->setEnabled(on);
    const QStringList tracks = [&] {
        QStringList paths;
        for (const CachedTrack &track : std::as_const(tracks_))
            paths.append(track.path);
        return paths;
    }();
    for (Section section : {Section::Genres, Section::Languages, Section::Categories}) {
        Block &block = blocks_[int(section)];
        const QListWidgetItem *item = block.list->currentItem();
        const int row = block.list->currentRow();
        block.list->setDragEnabled(on);
        block.add->setEnabled(on);
        block.rename->setEnabled(on && item);
        block.up->setEnabled(on && item && row > 0);
        block.down->setEnabled(on && item && row < block.list->count() - 1);
        bool removable = on && item;
        QString tip;
        if (removable && !isCategory(section)) {
            const RemoveCheck result =
                checkRemove(partOf(section), item->text(), settings_, tracks, artists_);
            removable = result.allowed();
            if (result.lastOfList) {
                tip = ltr("This is the last one of the list.");
            } else if (result.uses.any()) {
                QStringList parts;
                if (result.uses.tracks > 0)
                    parts.append(QString::number(result.uses.tracks) + QLatin1Char(' ') +
                                 ltr("tracks"));
                if (result.uses.artists > 0)
                    parts.append(QString::number(result.uses.artists) + QLatin1Char(' ') +
                                 ltr("artists"));
                tip = ltr("%1 use %2.").arg(parts.join(QStringLiteral(" and ")), item->text());
            }
        }
        block.remove->setEnabled(removable);
        block.remove->setToolTip(tip);
    }
    addToList_->setEnabled(on && found_->currentItem());
    addArtist_->setEnabled(on);
    import_->setEnabled(on);
    removeArtist_->setEnabled(on && table_->selectionModel()->hasSelection());
    table_->setEditTriggers(
        on ? (QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed)
           : QAbstractItemView::NoEditTriggers);
}

// Section 10.2.
void RulesPage::showFolder()
{
    if (folderOpener_)
        folderOpener_(controller_->folder());
    else
        QDesktopServices::openUrl(QUrl::fromLocalFile(controller_->folder()));
}

void RulesPage::changeFolder()
{
    if (!folderChanger_)
        return;
    const QString old = controller_->folder();
    folderChanger_();
    if (controller_->folder() != old) {
        say(ltr("TacetOS now uses %1. Nothing was moved: your old folder stays as it was.")
                .arg(shortPath(controller_->folder())));
        reload();
    }
}

// The jobs of sections 10.3 and 10.4.
void RulesPage::startChange(RulesChange change)
{
    if (busy() || readOnly_)
        return;
    say(QString());
    change.settingsStamp = settingsStamp_;
    change.artistsStamp = artistsStamp_;
    pendingChange_ = change;
    if (change.previewOnly) {
        pending_ = Pending::Preview;
        if (LibraryWorker *worker = controller_->worker())
            worker->requestRulesChange(change);
        else
            finishChange();
        updateButtons();
        return;
    }
    sendJob(change);
}

void RulesPage::sendJob(const RulesChange &asked)
{
    RulesChange change = asked;
    change.previewOnly = false;
    LibraryWorker *worker = controller_->worker();
    if (!worker)
        return finishChange();
    pending_ = Pending::Job;
    const bool category =
        change.kind == RulesKind::RenameCategory || change.kind == RulesKind::RemoveCategory;
    if (change.kind == RulesKind::Rename)
        controller_->showJob(ltr("Renaming"));
    else if (category && (change.kind == RulesKind::RenameCategory || change.alsoFromTracks))
        controller_->showJob(ltr("Writing tags"));
    else
        controller_->showJob(ltr("Saving the rules"));
    updateButtons();
    worker->requestRulesChange(change);
}

void RulesPage::addName(Section section, const QString &name)
{
    RulesChange change;
    change.kind = isCategory(section) ? RulesKind::AddCategory : RulesKind::Add;
    change.part = partOf(section);
    change.name = name;
    startChange(change);
}

void RulesPage::addFoundCategory(const QString &name)
{
    addName(Section::Categories, name);
}

void RulesPage::moveName(Section section, const QString &name, int position)
{
    RulesChange change;
    change.kind = isCategory(section) ? RulesKind::MoveCategory : RulesKind::Move;
    change.part = partOf(section);
    change.name = name;
    change.position = position;
    startChange(change);
}

void RulesPage::renameName(Section section, const QString &name, const QString &newName)
{
    RulesChange change;
    change.kind = isCategory(section) ? RulesKind::RenameCategory : RulesKind::Rename;
    change.part = partOf(section);
    change.name = name;
    change.newName = newName;
    change.previewOnly = true; // the counts of the question
    startChange(change);
}

void RulesPage::removeName(Section section, const QString &name)
{
    RulesChange change;
    change.part = partOf(section);
    change.name = name;
    if (isCategory(section)) {
        change.kind = RulesKind::RemoveCategory;
        change.alsoFromTracks = true;
        change.previewOnly = true; // how many tracks have it
        return startChange(change);
    }
    change.kind = RulesKind::Remove;
    const QString question = section == Section::Genres ? ltr("Remove %1 from your genres?")
                                                        : ltr("Remove %1 from your languages?");
    if (ask(question.arg(name), {ltr("Remove")}) == 0)
        startChange(change);
}

QString RulesPage::changedOutsideFile() const
{
    const QString root = controller_->folder();
    if (stampOf(root, QStringLiteral("Library.json")) != settingsStamp_)
        return QStringLiteral("Library.json");
    return QStringLiteral("Artists.tsv");
}

void RulesPage::onRulesFinished(const RulesReport &report)
{
    if (pending_ != Pending::Preview && pending_ != Pending::Job)
        return;
    if (report.refused()) {
        if (report.refusal == QLatin1String("changed-outside"))
            say(ltr("%1 was changed outside TacetOS. It was read again: make your change again.")
                    .arg(changedOutsideFile()));
        else if (report.refusal == QLatin1String("name-taken"))
            say(ltr("A folder %1 already exists. Move or rename it first.")
                    .arg(report.takenFolder));
        else if (report.refusal == QLatin1String("settings"))
            say(ltr("Library.json cannot be used: %1.").arg(report.problem));
        else if (report.refusal == QLatin1String("invalid-name"))
            say(report.problem);
        else if (report.refusal == QLatin1String("sync-running"))
            say(ltr("A sync to an iPod is running. Try again when it ends."));
        else
            say(ltr("This change was refused: %1.").arg(report.refusal));
        return finishChange();
    }
    if (pending_ == Pending::Preview) {
        const RulesChange next = pendingChange_;
        int choice = -1;
        if (next.kind == RulesKind::Rename) {
            choice = ask(ltr("Rename %1 to %2? %3 folders and %4 lines of the artist table follow.")
                             .arg(next.name, next.newName)
                             .arg(report.folders)
                             .arg(report.lines),
                         {ltr("Rename")});
        } else if (next.kind == RulesKind::RenameCategory) {
            choice = ask(ltr("Rename %1 to %2? The tags of %3 tracks are written again, and each "
                             "one goes to the iPod again at the next sync.")
                             .arg(next.name, next.newName)
                             .arg(report.tracksWritten),
                         {ltr("Rename")});
        } else if (next.kind == RulesKind::RemoveCategory) {
            const int tracks = report.tracksWritten + report.tracksReadOnly;
            QStringList buttons = {ltr("Remove from the list")};
            if (tracks > 0)
                buttons.append(ltr("Also remove it from %1 tracks").arg(tracks));
            choice = ask(ltr("Remove %1 from your categories?").arg(next.name), buttons);
        }
        if (choice < 0)
            return finishChange();
        RulesChange job = next;
        job.alsoFromTracks = next.kind == RulesKind::RemoveCategory && choice == 1;
        return sendJob(job);
    }

    settingsStamp_ = report.settingsStamp;
    artistsStamp_ = report.artistsStamp;
    if (!report.stopped.isEmpty())
        say(ltr("The rename stopped: %1. Press Rename again to finish it.").arg(report.stopped));
    QStringList notes;
    for (const QString &folder : report.foldersKept)
        notes.append(ltr("%1 still holds files and was kept.").arg(folder));
    if (report.tracksReadOnly > 0 && pendingChange_.kind != RulesKind::AddCategory)
        notes.append(ltr("%1 tracks of read only formats keep %2.")
                         .arg(report.tracksReadOnly)
                         .arg(pendingChange_.name));
    if (!notes.isEmpty())
        say(notes.join(QLatin1Char(' ')));
    finishChange();
}

void RulesPage::finishChange()
{
    pending_ = Pending::None;
    controller_->clearJob();
    reload();
    emit changeFinished();
}

// The artist table (sections 10.5 to 10.7).
QStringList RulesPage::tracksOfLine(int line) const
{
    QStringList paths;
    QString place;
    for (const ArtistEntry &entry : artists_.entries()) {
        if (entry.line == line)
            place = entry.place;
    }
    const QStringList parts = place.split(QLatin1Char('/'));
    if (parts.size() != 2 || !settings_.genres.contains(parts[0]) ||
        !settings_.languages.contains(parts[1]))
        return paths;
    const QString prefix = QStringLiteral("Music/") + place + QLatin1Char('/');
    const ArtistTable table = ArtistTable::parse(artistBytes_);
    const QList<ArtistEntry> entries = artists_.entries();
    for (const CachedTrack &track : tracks_) {
        if (track.area != QLatin1String("music") || !track.path.startsWith(prefix))
            continue;
        const QString artist = sortingArtist(track.info.albumArtist, track.info.artist);
        if (artist.isEmpty())
            continue;
        int winner = -1;
        const QString full = normalizeName(artist);
        for (const ArtistEntry &entry : entries) {
            if (entry.key == full) {
                winner = entry.line;
                break;
            }
        }
        if (winner < 0) {
            const QString first = normalizeName(firstName(mainArtist(artist, &table)));
            for (const ArtistEntry &entry : entries) {
                if (entry.key == first)
                    winner = entry.line;
            }
        }
        if (winner == line)
            paths.append(track.path);
    }
    return paths;
}

void RulesPage::editArtist(int line, const QString &name, const QString &genre,
                           const QString &language)
{
    if (busy() || readOnly_)
        return;
    say(QString());
    movesAfter_.clear();
    movesPlaces_.clear();
    askBeforePlacing_ = false;
    const QStringList tracks = tracksOfLine(line);
    if (!tracks.isEmpty()) {
        const QString place = genre + QLatin1Char('/') + language;
        if (ask(ltr("Move %1 tracks to Music/%2/?").arg(tracks.size()).arg(place), {ltr("Move")}) !=
            0) {
            reload();
            return;
        }
        movesAfter_.append(tracks);
        movesPlaces_.append(place);
    }
    TableJob job;
    job.kind = TableJob::Kind::Edit;
    job.line = line;
    job.name = name;
    job.place = Place{genre, language};
    runTableJob(job);
}

void RulesPage::addArtist(const QString &name, const QString &genre, const QString &language)
{
    if (busy() || readOnly_)
        return;
    say(QString());
    movesAfter_.clear();
    TableJob job;
    job.kind = TableJob::Kind::Add;
    job.name = name;
    job.place = Place{genre, language};
    runTableJob(job);
}

void RulesPage::removeSelectedArtists()
{
    if (busy() || readOnly_)
        return;
    QList<int> lines;
    for (const QModelIndex &index : table_->selectionModel()->selectedRows()) {
        const int line = model_->lineAt(index.row());
        if (line >= 0)
            lines.append(line);
    }
    if (lines.isEmpty())
        return;
    say(QString());
    if (ask(ltr("Remove %1 artists from the table? Their sorted tracks stay where they are.")
                .arg(lines.size()),
            {ltr("Remove")}) != 0)
        return;
    movesAfter_.clear();
    TableJob job;
    job.kind = TableJob::Kind::Remove;
    job.lines = lines;
    runTableJob(job);
}

void RulesPage::importArtists()
{
    if (busy() || readOnly_)
        return;
    const QString path = filePicker_
                             ? filePicker_()
                             : QFileDialog::getOpenFileName(this, ltr("Import..."), QString(),
                                                            ltr("Artist lists (*.tsv *.txt)"));
    if (path.isEmpty())
        return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        say(ltr("This file cannot be read."));
        return;
    }
    const ArtistFile imported = ArtistFile::fromBytes(file.readAll());
    const ImportPlan plan = artists_.planImport(imported, settings_.genres, settings_.languages);
    const std::optional<bool> choice =
        importChoice_ ? importChoice_(plan) : importDialog(this, plan);
    if (!choice)
        return;
    const bool use = *choice && !plan.otherPlace.isEmpty();
    if (plan.added.isEmpty() && !use)
        return;
    say(QString());
    movesAfter_.clear();
    movesPlaces_.clear();
    askBeforePlacing_ = true;
    if (use) {
        for (const ImportEntry &entry : plan.otherPlace) {
            const QStringList tracks = tracksOfLine(entry.line);
            if (tracks.isEmpty())
                continue;
            const QString place = entry.place.genre + QLatin1Char('/') + entry.place.language;
            const int at = movesPlaces_.indexOf(place);
            if (at < 0) {
                movesPlaces_.append(place);
                movesAfter_.append(tracks);
            } else {
                movesAfter_[at].append(tracks);
            }
        }
    }
    TableJob job;
    job.kind = TableJob::Kind::Import;
    job.plan = plan;
    job.useImportedPlaces = use;
    runTableJob(job);
}

void RulesPage::runTableJob(const TableJob &job)
{
    LibraryWorker *worker = controller_->worker();
    if (!worker)
        return;
    pending_ = Pending::Table;
    controller_->showJob(job.kind == TableJob::Kind::Import ? ltr("Importing artists")
                                                            : ltr("Saving the rules"));
    updateButtons();
    const FileStamp expected = artistsStamp_;
    tableJobId_ = worker->runJob(
        [this, worker, job, expected](LibraryCache &, const QString &root) {
            QString refusal;
            QString problem;
            int added = 0, changed = 0, removed = 0;
            const LibrarySettings::LoadResult loaded = LibrarySettings::load(root);
            if (loaded.status == LibrarySettings::Status::Broken) {
                refusal = QStringLiteral("settings");
                problem = loaded.problem.text();
            } else if (stampOf(root, QStringLiteral("Artists.tsv")) != expected)
                refusal = QStringLiteral("changed-outside");
            const QString path = QDir(root).filePath(QStringLiteral("Artists.tsv"));
            if (refusal.isEmpty()) {
                QFile in(path);
                ArtistFile table = in.open(QIODevice::ReadOnly)
                                       ? ArtistFile::fromBytes(in.readAll())
                                       : ArtistFile::fromBytes({});
                in.close();
                switch (job.kind) {
                case TableJob::Kind::Edit:
                    changed = table.edit(job.line, job.name, job.place) ? 1 : 0;
                    break;
                case TableJob::Kind::Add:
                    added = table.add(job.name, job.place) >= 0 ? 1 : 0;
                    break;
                case TableJob::Kind::Remove:
                    removed = table.remove(job.lines);
                    break;
                case TableJob::Kind::Import: {
                    const ArtistFile::ImportApplied applied =
                        table.applyImport(job.plan, job.useImportedPlaces);
                    added = applied.added;
                    changed = applied.changed;
                    break;
                }
                }
                QSaveFile out(path);
                if (!out.open(QIODevice::WriteOnly) || out.write(table.toBytes()) < 0 ||
                    !out.commit())
                    refusal = QStringLiteral("write");
            }
            if (refusal.isEmpty()) {
                const QString text = job.kind == TableJob::Kind::Import
                                         ? QStringLiteral("artists imported: %1 added, %2 changed, "
                                                          "%3 skipped")
                                               .arg(added)
                                               .arg(changed)
                                               .arg(job.plan.notInLists)
                                         : QStringLiteral("artists: %1 added, %2 changed, "
                                                          "%3 removed")
                                               .arg(added)
                                               .arg(changed)
                                               .arg(removed);
                emit worker->logLine(journal::Level::Info, text);
            } else {
                emit worker->logLine(journal::Level::Warning,
                                     QStringLiteral("rules change refused: %1").arg(refusal));
            }
            const FileStamp stamp = stampOf(root, QStringLiteral("Artists.tsv"));
            QMetaObject::invokeMethod(
                this, [this, refusal, problem, stamp] { onTableDone(refusal, problem, stamp); },
                Qt::QueuedConnection);
        },
        true);
}

void RulesPage::onTableDone(const QString &refusal, const QString &problem, const FileStamp &stamp)
{
    if (pending_ != Pending::Table)
        return;
    if (!refusal.isEmpty()) {
        if (refusal == QLatin1String("changed-outside"))
            say(ltr("%1 was changed outside TacetOS. It was read again: make your change again.")
                    .arg(QStringLiteral("Artists.tsv")));
        else if (refusal == QLatin1String("settings"))
            say(ltr("Library.json cannot be used: %1.").arg(problem));
        else
            say(ltr("Artists.tsv could not be written."));
        movesAfter_.clear();
        return finishChange();
    }
    artistsStamp_ = stamp;
    QStringList paths;
    for (int i = 0; i < movesAfter_.size(); ++i) {
        if (askBeforePlacing_ &&
            ask(ltr("Move %1 tracks to Music/%2/?").arg(movesAfter_[i].size()).arg(movesPlaces_[i]),
                {ltr("Move")}) != 0)
            continue;
        paths.append(movesAfter_[i]);
    }
    movesAfter_.clear();
    if (paths.isEmpty())
        return finishChange();
    placeAgain(paths);
}

void RulesPage::placeAgain(const QStringList &paths)
{
    LibraryWorker *worker = controller_->worker();
    if (!worker)
        return finishChange();
    pending_ = Pending::Placing;
    controller_->showJob(ltr("Placing tracks again"));
    updateButtons();
    worker->requestPlacing(paths);
}

} // namespace tacetos
