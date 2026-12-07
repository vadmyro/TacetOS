// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "ipodfiles/fileswindow.h"

#include "ipodfiles/filesmanager.h"
#include "ipodfiles/filesmodel.h"
#include "library/librarycontroller.h"
#include "libraryconstants.h"
#include "m3u.h"
#include "playlistconstants.h"
#include "rulesjobs.h"
#include "sync/syncmanager.h"
#include "sync/syncoffer.h"

#include <QAction>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QDragMoveEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QTimer>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>
#include <journal.h>

namespace tacetos {

using namespace ipodfiles;

namespace {

struct Text
{
    Q_DECLARE_TR_FUNCTIONS(files)
};

QString join(const QString &folder, const QString &name)
{
    return folder.isEmpty() ? name : folder + QLatin1Char('/') + name;
}

QString parentOf(const QString &path)
{
    return path.left(qMax(0, path.lastIndexOf(QLatin1Char('/'))));
}

QString nameOf(const QString &path)
{
    return path.mid(path.lastIndexOf(QLatin1Char('/')) + 1);
}

// Drops from the computer, and moves inside the tree: both give local paths.
class FilesView : public QTreeView
{
public:
    explicit FilesView(FilesWindow *window) : QTreeView(window), window_(window) {}

protected:
    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (event->mimeData()->hasUrls())
            event->acceptProposedAction();
    }

    void dragMoveEvent(QDragMoveEvent *event) override
    {
        QTreeView::dragMoveEvent(event); // opens folders and scrolls
        if (event->mimeData()->hasUrls() && window_->acceptsDrop(folderAt(event))) {
            event->setDropAction(Qt::CopyAction);
            event->accept();
        } else {
            event->ignore();
        }
    }

    void dropEvent(QDropEvent *event) override
    {
        QStringList paths;
        for (const QUrl &url : event->mimeData()->urls())
            if (url.isLocalFile())
                paths << url.toLocalFile();
        const QString folder = folderAt(event);
        if (paths.isEmpty() || !window_->acceptsDrop(folder))
            return;
        event->setDropAction(Qt::CopyAction);
        event->accept();
        // The questions come after the end of the drag.
        QTimer::singleShot(0, window_,
                           [window = window_, paths, folder] { window->dropPaths(paths, folder); });
    }

private:
    QString folderAt(const QDropEvent *event) const
    {
        const QModelIndex index = indexAt(event->position().toPoint()).siblingAtColumn(0);
        if (!index.isValid() || !window_->model())
            return {};
        const QString path = window_->model()->relativePath(index);
        return window_->model()->isDir(index) ? path : parentOf(path);
    }

    FilesWindow *window_;
};

} // namespace

QString FilesWindow::libraryRefusalText(const QString &code, const QString &name)
{
    if (code == QLatin1String("gone"))
        return Text::tr("%1 is no longer there.").arg(name);
    if (code == QLatin1String("exists"))
        return Text::tr("%1 is already there.").arg(name);
    if (code == QLatin1String("convert-name"))
        return Text::tr("%1 is converted for the iPod: its name must end with .mp3.").arg(name);
    if (code == QLatin1String("artist-table-changed"))
        return Text::tr("The artist table was changed outside TacetOS. Try again.");
    if (code == QLatin1String("broken-settings"))
        return Text::tr("The settings of your library cannot be read.");
    if (code == QLatin1String("sync-running"))
        return Text::tr("A sync is running.");
    return code;
}

QString FilesWindow::libraryFailureText(const QString &step, const QString &name)
{
    if (step == QLatin1String("trash"))
        return Text::tr("This file cannot go to the trash: %1. Remove it yourself if you do not "
                        "want it.")
            .arg(name);
    if (step == QLatin1String("folder"))
        return Text::tr("Could not create the folder %1.").arg(name);
    if (step == QLatin1String("rename"))
        return Text::tr("Could not rename %1.").arg(name);
    if (step == QLatin1String("copy"))
        return Text::tr("Could not copy %1.").arg(name);
    if (step == QLatin1String("artists-file"))
        return Text::tr("The artist table could not be written.");
    return Text::tr("Some files of the artist could not be moved.");
}

FilesWindow::FilesWindow(FilesManager &manager, const QString &port, const QString &name)
    : manager_(manager), port_(port), mount_(manager.sync().mountPointOf(port)),
      present_(std::make_shared<std::atomic<bool>>(true))
{
    setObjectName(QStringLiteral("filesWindow"));
    setWindowTitle(Text::tr("Files: %1").arg(name));
    resize(760, 560);

    auto *layout = new QVBoxLayout(this);
    auto *toolbar = new QHBoxLayout;
    const auto button = [this](const QString &text, const char *objectName, QBoxLayout *into) {
        auto *made = new QPushButton(text, this);
        made->setObjectName(QLatin1String(objectName));
        made->setProperty("role", QStringLiteral("secondary"));
        made->setAutoDefault(false);
        into->addWidget(made);
        return made;
    };
    newFolder_ = button(Text::tr("New folder"), "newFolderButton", toolbar);
    addFiles_ = button(Text::tr("Add files..."), "addFilesButton", toolbar);
    addFolder_ = button(Text::tr("Add a folder..."), "addFolderButton", toolbar);
    toolbar->addStretch();
    hidden_ = new QCheckBox(Text::tr("Show hidden files"), this);
    hidden_->setObjectName(QStringLiteral("showHiddenBox"));
    hidden_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_H));
    toolbar->addWidget(hidden_);
    layout->addLayout(toolbar);

    const auto line = [this, layout](const QString &text, const char *objectName) {
        auto *made = new QLabel(text, this);
        made->setObjectName(QLatin1String(objectName));
        made->setProperty("role", QStringLiteral("secondary"));
        made->setWordWrap(true);
        made->hide();
        layout->addWidget(made);
        return made;
    };
    syncLine_ =
        line(Text::tr("A sync is running. Files can be changed again when it ends."), "syncLine");
    menuLine_ =
        line(Text::tr("The Artists, Albums and Genres menus of the iPod change at the next sync."),
             "menusLine");

    model_ = new FilesModel(mount_, manager_.firmwareFolders(), this);
    hidden_->setChecked(manager_.settings()->value(kShowHiddenKey, false).toBool());
    model_->setShowHidden(hidden_->isChecked());
    view_ = new FilesView(this);
    view_->setModel(model_);
    view_->setRootIndex(model_->rootIndex());
    view_->setSortingEnabled(true);
    view_->sortByColumn(0, Qt::AscendingOrder);
    view_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    view_->setDragDropMode(QAbstractItemView::DragDrop);
    view_->setDefaultDropAction(Qt::CopyAction);
    view_->setContextMenuPolicy(Qt::CustomContextMenu);
    view_->header()->setStretchLastSection(false);
    view_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    view_->header()->resizeSection(2, 140);
    body_ = new QStackedWidget(this);
    body_->addWidget(view_);
    auto *gone = new QLabel(Text::tr("The iPod was unplugged."), this);
    gone->setObjectName(QStringLiteral("unpluggedLabel"));
    gone->setAlignment(Qt::AlignCenter);
    body_->addWidget(gone);
    layout->addWidget(body_, 1);

    status_ = new QWidget(this);
    auto *statusLayout = new QHBoxLayout(status_);
    statusLayout->setContentsMargins(0, 0, 0, 0);
    free_ = new QLabel(status_);
    free_->setObjectName(QStringLiteral("freeLabel"));
    selection_ = new QLabel(status_);
    selection_->setObjectName(QStringLiteral("selectionLabel"));
    for (QLabel *label : {free_, selection_})
        label->setProperty("role", QStringLiteral("secondary"));
    statusLayout->addWidget(free_);
    statusLayout->addStretch();
    statusLayout->addWidget(selection_);
    layout->addWidget(status_);
    progress_ = new QProgressBar(this);
    progress_->hide();
    layout->addWidget(progress_);

    auto *footer = new QHBoxLayout;
    footer->addStretch();
    stop_ = button(Text::tr("Stop"), "stopButton", footer);
    stop_->hide();
    QPushButton *close = button(Text::tr("Close"), "closeButton", footer);
    close->setProperty("role", QStringLiteral("primary"));
    layout->addLayout(footer);

    const auto action = [this](const QString &text, const QKeySequence &key, auto slot) {
        auto *made = new QAction(text, this);
        made->setShortcut(key);
        made->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        made->setShortcutVisibleInContextMenu(true);
        connect(made, &QAction::triggered, this, slot);
        view_->addAction(made);
        return made;
    };
    newAction_ = action(Text::tr("New folder"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N),
                        [this] { newFolder(); });
    renameAction_ =
        action(Text::tr("Rename"), QKeySequence(Qt::Key_F2), [this] { renameSelected(); });
    deleteAction_ =
        action(Text::tr("Delete"), QKeySequence(Qt::Key_Delete), [this] { deleteSelected(); });
    cutAction_ =
        action(Text::tr("Cut"), QKeySequence(Qt::CTRL | Qt::Key_X), [this] { cutSelected(); });
    pasteAction_ =
        action(Text::tr("Paste"), QKeySequence(Qt::CTRL | Qt::Key_V), [this] { paste(); });
    action({}, QKeySequence(Qt::Key_Escape), [this] {
        cut_.clear();
        model_->setCut(cut_);
        updateActions();
    });
    action({}, QKeySequence(Qt::Key_F5), [this] { reload(); });
    action({}, QKeySequence(Qt::CTRL | Qt::Key_A), [this] {
        const QModelIndex current = view_->currentIndex();
        const QModelIndex folder = current.isValid() ? current.parent() : view_->rootIndex();
        const int rows = model_->rowCount(folder);
        if (rows > 0)
            view_->selectionModel()->select(
                QItemSelection(model_->index(0, 0, folder), model_->index(rows - 1, 0, folder)),
                QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    });

    connect(view_, &QTreeView::activated, this, [this](const QModelIndex &index) {
        const QModelIndex first = index.siblingAtColumn(0);
        view_->setExpanded(first, !view_->isExpanded(first));
    });
    connect(view_, &QWidget::customContextMenuRequested, this, [this](const QPoint &at) {
        if (!view_->indexAt(at).isValid())
            view_->clearSelection();
        QMenu menu(this);
        menu.addActions({newAction_, renameAction_, deleteAction_, cutAction_, pasteAction_});
        menu.addAction(Text::tr("Show in your file manager"), this, [this] {
            const QStringList paths = selected();
            QDesktopServices::openUrl(QUrl::fromLocalFile(
                model_->absolutePath(paths.isEmpty() ? QString() : parentOf(paths.first()))));
        });
        menu.exec(view_->viewport()->mapToGlobal(at));
    });
    connect(view_->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] {
        updateActions();
        updateStatus();
    });
    connect(hidden_, &QCheckBox::toggled, this, [this](bool on) {
        manager_.settings()->setValue(kShowHiddenKey, on);
        if (model_)
            model_->setShowHidden(on);
    });
    connect(newFolder_, &QPushButton::clicked, this, [this] { newFolder(); });
    connect(addFiles_, &QPushButton::clicked, this, [this] {
        const QString folder = targetFolder();
        const QStringList paths = QFileDialog::getOpenFileNames(this, Text::tr("Add files..."));
        if (!paths.isEmpty())
            dropPaths(paths, folder);
    });
    connect(addFolder_, &QPushButton::clicked, this, [this] {
        const QString folder = targetFolder();
        const QString path = QFileDialog::getExistingDirectory(this, Text::tr("Add a folder..."));
        if (!path.isEmpty())
            dropPaths({path}, folder);
    });
    connect(stop_, &QPushButton::clicked, this, [this] {
        if (worker_)
            worker_->stop();
    });
    connect(close, &QPushButton::clicked, this, &QWidget::close);

    SyncManager &sync = manager_.sync();
    connect(&sync, &SyncManager::stateChanged, this, [this] { updateActions(); });
    connect(&sync, &SyncManager::runFinished, this, [this](const QString &port) {
        if (port == port_)
            reload();
    });
    connect(&manager_.model(), &device::DeviceStateModel::listChanged, this,
            [this] { checkPresent(); });
    // The mount point can go before the tracker says so.
    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] { checkPresent(); });
    timer->start(1000);

    updateActions();
    updateStatus();
}

FilesWindow::~FilesWindow()
{
    worker_.reset();
    manager_.endWrite(port_);
}

QStringList FilesWindow::selected() const
{
    QStringList paths;
    if (model_)
        for (const QModelIndex &index : view_->selectionModel()->selectedRows(0))
            paths << model_->relativePath(index);
    return paths;
}

QString FilesWindow::targetFolder() const
{
    const QStringList paths = selected();
    if (paths.isEmpty())
        return {};
    const QModelIndex index = view_->selectionModel()->selectedRows(0).first();
    return model_->isDir(index) ? paths.first() : parentOf(paths.first());
}

bool FilesWindow::canWrite() const
{
    return !unplugged_ && !manager_.writing(port_) && manager_.sync().runningPort() != port_;
}

bool FilesWindow::acceptsDrop(const QString &folder) const
{
    if (!canWrite())
        return false;
    const EntryKind kind = model_->kindOf(folder);
    return kind == EntryKind::Normal || kind == EntryKind::AreaFolder;
}

void FilesWindow::updateActions()
{
    const QStringList paths = selected();
    const bool write = canWrite();
    const bool target = write && acceptsDrop(targetFolder());
    const bool entries =
        write && !paths.isEmpty() && std::all_of(paths.begin(), paths.end(), [this](const auto &p) {
            return model_->kindOf(p) == EntryKind::Normal;
        });
    for (QWidget *widget : {newFolder_, addFiles_, addFolder_})
        widget->setEnabled(target);
    newAction_->setEnabled(target);
    renameAction_->setEnabled(entries && paths.size() == 1);
    deleteAction_->setEnabled(entries);
    cutAction_->setEnabled(entries);
    pasteAction_->setEnabled(target && !cut_.isEmpty());
    syncLine_->setVisible(manager_.sync().runningPort() == port_);
}

void FilesWindow::updateStatus()
{
    if (unplugged_)
        return;
    const SyncManager::VolumeSpace space = manager_.sync().volumeSpace(port_);
    free_->setText(Text::tr("%1 free of %2")
                       .arg(FilesModel::sizeText(space.free), FilesModel::sizeText(space.total)));
    qint64 bytes = 0;
    const QModelIndexList rows = view_->selectionModel()->selectedRows(0);
    for (const QModelIndex &index : rows)
        bytes += model_->fileSize(index);
    const QString size = FilesModel::sizeText(bytes);
    selection_->setText(
        rows.isEmpty() ? QString()
        : rows.size() == 1
            ? Text::tr("1 item selected, %1").arg(size)
            : Text::tr("%n items selected, %1", nullptr, int(rows.size())).arg(size));
}

void FilesWindow::reload()
{
    if (unplugged_)
        return;
    model_->reload();
    view_->setRootIndex(model_->rootIndex());
    updateActions();
    updateStatus();
}

void FilesWindow::checkPresent()
{
    if (unplugged_ || (manager_.sync().ipodPresent(port_) && QDir(mount_).exists()))
        return;
    unplugged_ = true;
    present_->store(false);
    body_->setCurrentIndex(1);
    view_->setModel(nullptr);
    delete model_;
    model_ = nullptr;
    for (QWidget *widget : {newFolder_, addFiles_, addFolder_})
        widget->setEnabled(false);
    for (QAction *action : view_->actions())
        action->setEnabled(false);
    hidden_->setEnabled(false);
    status_->hide();
    syncLine_->hide();
}

int FilesWindow::ask(FilesQuestion &question)
{
    if (asker_)
        return asker_(question);
    QDialog dialog(this);
    dialog.setWindowTitle(question.title.isEmpty() ? windowTitle() : question.title);
    auto *layout = new QVBoxLayout(&dialog);
    auto *text = new QLabel(question.text, &dialog);
    text->setWordWrap(true);
    layout->addWidget(text);
    QLineEdit *field = nullptr;
    QLabel *problem = nullptr;
    if (question.hasField) {
        field = new QLineEdit(question.field, &dialog);
        field->setAccessibleName(question.title);
        field->selectAll();
        layout->addWidget(field);
        problem = new QLabel(&dialog);
        problem->setProperty("role", QStringLiteral("danger"));
        layout->addWidget(problem);
    }
    if (!question.note.isEmpty()) {
        auto *note = new QLabel(question.note, &dialog);
        note->setWordWrap(true);
        layout->addWidget(note);
    }
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    const int cancel = int(question.buttons.size()) - 1;
    int answer = cancel;
    QList<QPushButton *> writes;
    // The main button is on the right, Cancel on the left.
    for (int i = cancel; i >= 0; --i) {
        auto *button = new QPushButton(question.buttons.at(i), &dialog);
        button->setProperty("role", i != 0            ? QStringLiteral("secondary")
                                    : question.danger ? QStringLiteral("danger")
                                                      : QStringLiteral("primary"));
        button->setDefault(i == 0);
        buttons->addWidget(button);
        if (i != cancel)
            writes << button;
        connect(button, &QPushButton::clicked, &dialog, [&answer, &dialog, i] {
            answer = i;
            dialog.accept();
        });
    }
    layout->addLayout(buttons);
    if (field) {
        const auto check = [&] {
            const QString wrong = question.problem ? question.problem(field->text()) : QString();
            problem->setText(wrong);
            for (QPushButton *button : writes)
                button->setEnabled(wrong.isEmpty());
            if (question.textFor)
                text->setText(question.textFor(field->text()));
        };
        connect(field, &QLineEdit::textChanged, &dialog, check);
        check();
    }
    dialog.exec();
    if (field)
        question.field = field->text();
    return answer;
}

int FilesWindow::askButtons(const QString &text, const QStringList &buttons, const QString &note)
{
    FilesQuestion question;
    question.text = text;
    question.buttons = buttons;
    question.note = note;
    return ask(question);
}

void FilesWindow::message(const QString &text)
{
    askButtons(text, {Text::tr("Close")});
}

bool FilesWindow::libraryPossible() const
{
    const auto entry = manager_.model().entry(port_);
    return entry && syncOffered(*entry, false) &&
           manager_.sync().library().state() == library::LibraryState::Ready;
}

bool FilesWindow::libraryMissing(const QString &path) const
{
    const auto entry = manager_.model().entry(port_);
    return entry && syncOffered(*entry, false) && !mirroredArea(path).isEmpty() &&
           manager_.sync().library().state() == library::LibraryState::Unavailable;
}

namespace {

QStringList libraryButtons()
{
    return {Text::tr("Here and in the library"), Text::tr("On the iPod only"), Text::tr("Cancel")};
}

QString undoNote()
{
    return Text::tr("The next sync will undo this change: your library still has the old version.");
}

} // namespace

void FilesWindow::newFolder()
{
    const QString folder = targetFolder();
    if (!acceptsDrop(folder))
        return;
    const bool mirrored = libraryPossible() && !mirroredArea(join(folder, "x")).isEmpty();
    FilesQuestion question;
    question.title = Text::tr("New folder");
    question.hasField = true;
    question.field = Text::tr("New folder");
    question.buttons =
        mirrored ? libraryButtons() : QStringList{Text::tr("Create"), Text::tr("Cancel")};
    if (mirrored) {
        question.note = undoNote();
        question.textFor = [](const QString &name) {
            return Text::tr("Create %1 here and in your library?").arg(name);
        };
    }
    if (libraryMissing(join(folder, "x")))
        question.note = Text::tr("Your music folder cannot be found: only the iPod is changed.");
    question.problem = [this, folder](const QString &name) {
        if (!model_) // unplugged while the dialog is open
            return QString();
        const QString wrong = nameProblemText(name);
        if (!wrong.isEmpty())
            return wrong;
        const QDir dir(model_->absolutePath(folder));
        return dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System)
                       .contains(name, Qt::CaseInsensitive)
                   ? Text::tr("An item with this name is already here.")
                   : QString();
    };
    const int answer = ask(question);
    if (answer == question.buttons.size() - 1 || !model_)
        return;
    FilesOperation operation;
    operation.kind = OperationKind::NewFolder;
    operation.target = folder;
    operation.name = question.field;
    perform(operation, mirrored && answer == 0);
}

void FilesWindow::renameSelected()
{
    const QStringList paths = selected();
    if (!renameAction_->isEnabled() || paths.size() != 1)
        return;
    const QString path = paths.first();
    const bool mirrored = libraryPossible() && !mirroredArea(path).isEmpty();
    FilesQuestion question;
    question.title = Text::tr("Rename");
    question.hasField = true;
    question.field = nameOf(path);
    question.buttons =
        mirrored ? libraryButtons() : QStringList{Text::tr("Rename"), Text::tr("Cancel")};
    if (mirrored) {
        question.note = undoNote();
        question.textFor = [path](const QString &name) {
            return Text::tr("Rename %1 to %2 here and in your library?").arg(nameOf(path), name);
        };
    }
    if (libraryMissing(path))
        question.note = Text::tr("Your music folder cannot be found: only the iPod is changed.");
    question.problem = [](const QString &name) { return nameProblemText(name); };
    const int answer = ask(question);
    if (answer == question.buttons.size() - 1 || question.field == nameOf(path))
        return;
    FilesOperation operation;
    operation.kind = OperationKind::Rename;
    operation.entries = {path};
    operation.name = question.field;
    perform(operation, mirrored && answer == 0);
}

void FilesWindow::deleteSelected()
{
    if (!deleteAction_->isEnabled())
        return;
    FilesOperation operation;
    operation.kind = OperationKind::Delete;
    operation.entries = selected();
    perform(operation);
}

void FilesWindow::cutSelected()
{
    if (!cutAction_->isEnabled())
        return;
    cut_ = selected();
    model_->setCut(cut_);
    updateActions();
}

void FilesWindow::paste()
{
    if (!pasteAction_->isEnabled())
        return;
    FilesOperation operation;
    operation.kind = OperationKind::Move;
    operation.entries = cut_;
    operation.target = targetFolder();
    cut_.clear();
    model_->setCut(cut_);
    perform(operation);
}

void FilesWindow::dropPaths(const QStringList &paths, const QString &folder)
{
    if (!acceptsDrop(folder))
        return;
    FilesOperation operation;
    operation.kind = OperationKind::CopyIn;
    operation.target = folder;
    operation.sources = paths;
    // Sources that are all inside this iPod are a move (section 6.5).
    const QString root = QDir(mount_).canonicalPath() + QLatin1Char('/');
    QStringList inside;
    for (const QString &path : paths) {
        const QString real = QFileInfo(path).canonicalFilePath();
        if (real.startsWith(root))
            inside << real.mid(root.size());
    }
    if (inside.size() == paths.size()) {
        operation.kind = OperationKind::Move;
        operation.sources.clear();
        operation.entries = inside;
    }
    perform(operation);
}

bool FilesWindow::appPlaylist(const QStringList &paths) const
{
    for (const QString &path : paths) {
        if (!path.startsWith(QLatin1String("Playlists/"), Qt::CaseInsensitive))
            continue;
        QFile file(model_->absolutePath(path));
        if (QFileInfo(file).isFile() && file.open(QIODevice::ReadOnly) &&
            playlists::hasAppMark(file.read(playlists::kPlaylistMarkBytes)))
            return true;
    }
    return false;
}

LibrarySide FilesWindow::librarySide(const FilesOperation &operation,
                                     const OperationCheck &check) const
{
    LibraryController &controller = manager_.sync().library();
    const auto entry = manager_.model().entry(port_);
    LibrarySideInput input;
    input.syncOffered = entry && syncOffered(*entry, false);
    input.state = controller.state();
    input.mountPoint = mount_;
    if (input.syncOffered && input.state == library::LibraryState::Ready) {
        const QString root = controller.folder();
        input.listing = sync::listLibrary(root);
        input.settingsStamp = library::stampOf(root, library::kSettingsFile);
        input.artistsStamp = library::stampOf(root, QStringLiteral("Artists.tsv"));
        input.settings = library::LibrarySettings::load(root);
        input.table = library::ArtistTable::load(root);
        library::LibraryCache cache;
        if (cache.openReader(QDir(controller.dataFolder()).filePath(library::kCacheFile)))
            input.tracks = cache.tracks();
    }
    return planLibrarySide(operation, check, input);
}

bool FilesWindow::confirm(const FilesOperation &operation, const OperationCheck &check,
                          const LibrarySide &side, std::optional<bool> &both)
{
    const QString size = FilesModel::sizeText(check.bytes);
    QString note;
    if (side.unavailable)
        note = Text::tr("Your music folder cannot be found: only the iPod is changed.");
    else if (!side.refusal.isEmpty())
        note = Text::tr("In your library: %1").arg(libraryRefusalText(side.refusal, side.name));
    else if (side.tableNotChanged)
        note = Text::tr("The artist table is not changed.");

    // A name dialog already asked.
    if (both.has_value()) {
        if (*both && !side.offered() && !note.isEmpty())
            return askButtons(note, {Text::tr("Go on"), Text::tr("Cancel")}) == 0;
        return true;
    }
    both = false;
    const bool removal = operation.kind == OperationKind::Delete;
    const QString to = operation.target.isEmpty() ? QStringLiteral("/") : nameOf(operation.target);

    if (side.offered()) {
        QString text;
        if (removal) {
            text = (check.entries == 1
                        ? Text::tr("Delete 1 item from the iPod (%2 files, %3)? It cannot be "
                                   "undone. In your library, it goes to the trash.")
                        : Text::tr("Delete %n items from the iPod (%2 files, %3)? They cannot be "
                                   "undone. In your library, they go to the trash.",
                                   nullptr, check.entries))
                       .arg(check.files)
                       .arg(size);
        } else if (side.change.kind == library::LibraryFileChange::Kind::Artist) {
            text = Text::tr("Move %1 to %2 here and in your library? In the artist table, %1 now "
                            "goes in %2.")
                       .arg(side.change.artistName,
                            parentOf(operation.target).isEmpty() ? to : operation.target);
        } else if (operation.kind == OperationKind::Move) {
            text = (check.entries == 1 ? Text::tr("Move 1 item to %2 here and in your library?")
                                       : Text::tr("Move %n items to %2 here and in your library?",
                                                  nullptr, check.entries))
                       .arg(to);
        } else {
            text =
                (check.files == 1 ? Text::tr("Copy 1 file (%2) to the iPod and to your library?")
                                  : Text::tr("Copy %n files (%2) to the iPod and to your library?",
                                             nullptr, check.files))
                    .arg(size);
        }
        if (side.counterparts > 0 && side.counterparts < check.entries)
            text += QLatin1Char('\n') +
                    Text::tr("%1 of them are in your library.").arg(side.counterparts);
        FilesQuestion question;
        question.text = text;
        question.note = undoNote();
        question.buttons = libraryButtons();
        question.danger = removal;
        const int answer = ask(question);
        both = answer == 0;
        return answer == 0 || answer == 1;
    }
    if (side.leavesAreas) {
        const QString what = nameOf(operation.entries.value(0));
        return askButtons(Text::tr("The next sync will copy %1 again from your library.").arg(what),
                          {Text::tr("Move"), Text::tr("Cancel")}) == 0;
    }
    if (removal) {
        FilesQuestion question;
        question.text =
            check.entries == 1 && check.files == 1 && check.removeFolders.isEmpty()
                ? Text::tr("Delete %1 from the iPod? It cannot be undone.")
                      .arg(nameOf(operation.entries.first()))
                : (check.entries == 1
                       ? Text::tr("Delete 1 item from the iPod (%2 files, %3)? It cannot be "
                                  "undone.")
                       : Text::tr("Delete %n items from the iPod (%2 files, %3)? They cannot be "
                                  "undone.",
                                  nullptr, check.entries))
                      .arg(check.files)
                      .arg(size);
        question.note = note;
        question.buttons = {Text::tr("Delete"), Text::tr("Cancel")};
        question.danger = true;
        return ask(question) == 0;
    }
    return note.isEmpty() || askButtons(note, {Text::tr("Go on"), Text::tr("Cancel")}) == 0;
}

void FilesWindow::refuse(const OperationCheck &check)
{
    if (journal::Journal *journal = manager_.journal())
        journal->add(journal::Level::Warning, journal::Domain::Files, port_, refusalLogText(check));
    message(check.refusal == Refusal::Nothing ? check.message + skippedLines(check.skipped)
                                              : check.message);
}

QString FilesWindow::skippedLines(const QList<SkippedSource> &skipped)
{
    QString lines;
    for (const SkippedSource &source : skipped.mid(0, kLogFailures)) {
        const QString reason =
            source.reason == QLatin1String("too-big")
                ? Text::tr("Too big for the iPod (4 GB or more)")
            : source.reason == QLatin1String("bad-name") ? Text::tr("Name not allowed on the iPod")
            : source.reason == QLatin1String("name-clash")
                ? Text::tr("Same name as another file with other capital letters")
            : source.reason == QLatin1String("type-clash")
                ? Text::tr("A file and a folder have the same name")
            : source.reason == QLatin1String("link") ? Text::tr("Link, not copied")
                                                     : Text::tr("Cannot be read");
        lines +=
            QLatin1Char('\n') + QFileInfo(source.path).fileName() + QStringLiteral(": ") + reason;
    }
    if (skipped.size() > kLogFailures)
        lines += QLatin1Char('\n') + Text::tr("and %1 more").arg(skipped.size() - kLogFailures);
    return lines;
}

void FilesWindow::perform(FilesOperation operation, std::optional<bool> both)
{
    if (!canWrite())
        return;
    const auto volume = [this] {
        const SyncManager::VolumeSpace space = manager_.sync().volumeSpace(port_);
        FilesVolume made;
        made.mountPoint = mount_;
        made.firmwareFolders = manager_.firmwareFolders();
        made.freeBytes = space.free;
        made.clusterSize = space.cluster;
        made.busy = manager_.busy(port_);
        return made;
    };
    OperationCheck check = checkOperation(operation, volume());
    if (!check.ok()) {
        refuse(check);
        return;
    }
    if (operation.kind == OperationKind::Move && check.moves.isEmpty())
        return;
    if ((operation.kind == OperationKind::Rename && appPlaylist(operation.entries)) ||
        (operation.kind == OperationKind::Delete && appPlaylist(check.removeFiles))) {
        if (askButtons(Text::tr("This playlist comes from your library. The next sync will send "
                                "it again. Change it in the Playlists of the library."),
                       {Text::tr("Go on"), Text::tr("Cancel")}) != 0)
            return;
    }
    if (operation.kind == OperationKind::CopyIn && check.existing > 0) {
        const int answer =
            askButtons(check.existing == 1
                           ? Text::tr("1 file is already on the iPod.")
                           : Text::tr("%n files are already on the iPod.", nullptr, check.existing),
                       {Text::tr("Replace"), Text::tr("Skip"), Text::tr("Cancel")});
        if (answer != 0 && answer != 1)
            return;
        operation.replace = answer == 0;
        check = checkOperation(operation, volume());
        if (!check.ok()) {
            refuse(check);
            return;
        }
    }
    const LibrarySide side = librarySide(operation, check);
    // The window can lose its iPod while a question is open.
    if (!confirm(operation, check, side, both) || !canWrite())
        return;
    // An operation or the wizard can have started while a question was open.
    if (!manager_.beginWrite(port_)) {
        message(Text::tr("Wait for the current change to end."));
        return;
    }
    updateActions();
    const QStringList touched = operation.entries + QStringList{join(operation.target, "x")};
    for (const QString &path : touched)
        if (!mirroredArea(path).isEmpty())
            mirroredWrite_ = true;
    if (!both.value_or(false) || !side.offered()) {
        startWrite(check, QStringLiteral("none"));
        return;
    }
    const QString kind = side.change.kind == library::LibraryFileChange::Kind::Artist
                             ? QStringLiteral("artist")
                             : QStringLiteral("files");
    if (journal::Journal *journal = manager_.journal())
        journal->add(journal::Level::Info, journal::Domain::Files, port_, librarySideLogText(side));
    manager_.changeLibrary(
        side.change, [self = QPointer<FilesWindow>(this), check, kind](const QString &problem) {
            if (!self)
                return;
            if (problem.isEmpty()) {
                self->startWrite(check, kind);
                return;
            }
            self->manager_.endWrite(self->port_);
            self->updateActions();
            self->message(Text::tr("The change stopped in your library. %1\nNothing was changed "
                                   "on the iPod.")
                              .arg(problem));
        });
}

void FilesWindow::startWrite(const OperationCheck &check, const QString &library)
{
    FilesRequest request;
    request.mountPoint = mount_;
    request.check = check;
    request.library = library;
    skipped_ = check.skipped;
    request.hooks = hooks_;
    request.target.stillThere = [present = present_] { return present->load(); };
    worker_ = std::make_unique<FilesWorker>();
    if (manager_.journal())
        ipodfiles::connectToJournal(worker_.get(), manager_.journal(), port_);
    connect(worker_.get(), &FilesWorker::filesProgress, this,
            [this](const FilesProgress &progress) { showProgress(progress); });
    connect(worker_.get(), &FilesWorker::filesFinished, this,
            [this](const FilesResult &result) { finishWrite(result); });
    if (!worker_->start(request)) {
        manager_.endWrite(port_);
        updateActions();
    }
}

void FilesWindow::showProgress(const FilesProgress &progress)
{
    QString text;
    int value = progress.total > 0 ? progress.done * 1000 / progress.total : 0;
    if (progress.kind == OperationKind::CopyIn) {
        text = Text::tr("Copying %1 of %2 files, %3 of %4")
                   .arg(progress.done)
                   .arg(progress.total)
                   .arg(FilesModel::sizeText(progress.bytesDone),
                        FilesModel::sizeText(progress.bytesTotal));
        if (progress.bytesTotal > 0)
            value = int(progress.bytesDone * 1000 / progress.bytesTotal);
    } else {
        text = (progress.kind == OperationKind::Delete ? Text::tr("Deleting %1 of %2")
                                                       : Text::tr("Moving %1 of %2"))
                   .arg(progress.done)
                   .arg(progress.total);
    }
    progress_->setRange(0, 1000);
    progress_->setValue(value);
    progress_->setFormat(text);
    progress_->setAccessibleName(text);
    status_->hide();
    progress_->show();
    stop_->show();
}

void FilesWindow::finishWrite(const FilesResult &result)
{
    progress_->hide();
    stop_->hide();
    status_->setVisible(!unplugged_);
    manager_.endWrite(port_);
    const auto entry = manager_.model().entry(port_);
    if (mirroredWrite_ && entry && syncOffered(*entry, false))
        menuLine_->show();
    updateActions();
    updateStatus();

    using sync::SyncOutcome;
    QString text;
    switch (result.outcome) {
    case SyncOutcome::Done:
        if (!skipped_.isEmpty())
            message((skipped_.size() == 1
                         ? Text::tr("1 item was not copied:")
                         : Text::tr("%n items were not copied:", nullptr, int(skipped_.size()))) +
                    skippedLines(skipped_));
        return;
    case SyncOutcome::Stopped:
        text = Text::tr("The change was stopped. What is done stays done.");
        break;
    case SyncOutcome::DeviceGone:
        text = Text::tr("The iPod was unplugged during the change.");
        break;
    case SyncOutcome::Full:
        text = Text::tr("The iPod is full.");
        break;
    case SyncOutcome::TooManyErrors:
        text = Text::tr("The iPod stopped accepting changes. Eject it, plug it in again, and try "
                        "again.");
        break;
    default:
        text = Text::tr("Some files could not be changed.");
        break;
    }
    QStringList counts;
    if (result.done > 0)
        counts << (result.kind == OperationKind::CopyIn   ? Text::tr("%1 copied")
                   : result.kind == OperationKind::Delete ? Text::tr("%1 deleted")
                                                          : Text::tr("%1 moved"))
                      .arg(result.done);
    if (result.failed > 0)
        counts << Text::tr("%1 failed").arg(result.failed);
    if (!counts.isEmpty())
        text += QLatin1Char('\n') + counts.join(QStringLiteral(", "));
    for (const sync::FailedFile &failure : result.failures.mid(0, kLogFailures)) {
        const QString step =
            failure.step == QLatin1String("read")     ? Text::tr("Could not read the file")
            : failure.step == QLatin1String("write")  ? Text::tr("Could not write to the iPod")
            : failure.step == QLatin1String("time")   ? Text::tr("Could not set the date")
            : failure.step == QLatin1String("remove") ? Text::tr("Could not remove the old file")
            : failure.step == QLatin1String("rename") ? Text::tr("Could not rename the file")
            : failure.step == QLatin1String("mkdir")  ? Text::tr("Could not create the folder")
                                                      : Text::tr("Size check failed");
        text += QLatin1Char('\n') + failure.path + QStringLiteral(": ") + step;
    }
    text += skippedLines(skipped_);
    message(text);
}

void FilesWindow::closeEvent(QCloseEvent *event)
{
    if (worker_ && worker_->isRunning()) {
        if (askButtons(Text::tr("Stop the change? What is done stays done."),
                       {Text::tr("Stop"), Text::tr("Go on")}) != 0) {
            event->ignore();
            return;
        }
        worker_->stop();
        worker_->wait();
    } else if (manager_.writing(port_)) {
        event->ignore(); // the library job comes first, and cannot be stopped
        return;
    }
    event->accept();
}

} // namespace tacetos
