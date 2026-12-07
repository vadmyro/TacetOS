// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "mainwindow.h"

#include "home/bootlogodialog.h"
#include "home/healthwatcher.h"
#include "home/healthwindow.h"
#include "home/homescreen.h"
#include "home/updatewatcher.h"
#include "import/dropframe.h"
#include "import/findpage.h"
#include "import/importsummary.h"
#include "library/librarycontroller.h"
#include "library/libraryempty.h"
#include "library/libraryframe.h"
#include "library/librarypage.h"
#include "library/librarysidebar.h"
#include "library/rulespage.h"
#include "library/tageditor.h"
#include "library/tosortpage.h"
#include "library/trackmodel.h"
#include "playlists/importdialog.h"
#include "playlists/playlistpage.h"
#include "playlists/playlistsection.h"
#include "style/appfont.h"

#include <QCloseEvent>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QShortcut>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QSysInfo>
#include <QUrl>
#include <QVBoxLayout>
#ifdef Q_OS_LINUX
#include "linuxsource.h"
#include "mountwatcher.h"
#ifdef TACETOS_HAVE_UDEV
#include "udevmonitor.h"
#endif
#endif

namespace tacetos {

using namespace device;

namespace {

// The model list is embedded (app/CMakeLists.txt), so the app never reads the source tree.
const QString kModelsResource = QStringLiteral(":/data/models.toml");

// Used where the disk service does not exist: every operation fails with the same error.
class NoDiskActions : public DiskActions
{
public:
    DiskResult run(OperationKind, const QString &) override
    {
        DiskResult result;
        result.error = DiskError::ServiceMissing;
        result.detail = QStringLiteral("no disk service on this system");
        return result;
    }
};

// Section 3.1 of the state spec: the domain and the level of a line the device code sends. The
// lines are English and for people who read logs, so this only sorts them.
journal::Domain domainOfDetectionLine(const QString &port, const QString &line)
{
    if (port.isEmpty() || line.startsWith(QLatin1String("added")) ||
        line.startsWith(QLatin1String("removed")))
        return journal::Domain::Usb;
    return journal::Domain::Merge;
}

journal::Level levelOfOperationLine(const QString &line)
{
    if (line.contains(QLatin1String(": failed")))
        return journal::Level::Error;
    if (line.contains(QLatin1String("refused")) || line.contains(QLatin1String("the iPod left")))
        return journal::Level::Warning;
    return journal::Level::Info;
}

} // namespace

void openFolderInFileManager(const QString &folder)
{
    QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent), open_(openFolderInFileManager)
{
    setup();
    // The organization and the app are both called TacetOS, so AppDataLocation would give
    // TacetOS/TacetOS: the generic folder and one TacetOS give the single folder wanted.
    journal_->attachFile(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
                         QStringLiteral("/TacetOS"));
    journal_->add(journal::Level::Info, journal::Domain::App, QString(),
                  QStringLiteral("start: version %1, %2")
                      .arg(QStringLiteral(TACETOS_VERSION), QSysInfo::prettyProductName()));

#ifdef Q_OS_LINUX
    ownClock_ = std::make_unique<SystemClock>();
    ownSource_ = std::make_unique<LinuxDeviceSource>(models_);
#ifdef TACETOS_HAVE_DBUS
    ownActions_ = std::make_unique<LinuxDiskActions>();
#else
    ownActions_ = std::make_unique<NoDiskActions>();
#endif
    ownExecutor_ = std::make_unique<ThreadExecutor>();
    wire(ownSource_.get(), ownClock_.get(), ownActions_.get(), ownExecutor_.get());

    // Like tacet-watch: the mount table only says something next to udev. Without udev the
    // driver polls.
#ifdef TACETOS_HAVE_UDEV
    if (UdevMonitor::attach(driver_.get()))
        MountWatcher::attach(driver_.get());
#endif
    WizardLauncher::Config wizard;
    wizard.dataDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
                     QStringLiteral("/TacetOS");
    wizard.appVersion = QStringLiteral(TACETOS_VERSION);
    wizard.models = models_;
    attachWizard(wizard);
    const update::ChannelChoice channel = update::channelOfThisBuild();
    for (const QString &line : channel.log)
        journal_->add(journal::Level::Info, journal::Domain::App, QString(), line);
    attachUpdateChannel(channel.address);
    attachHealth(wizard.dataDir);
    attachLibrary(wizard.dataDir);
    driver_->start();
#else
    // Detection is not there yet on this system: a plain message, no error.
    home_->setDetectionAvailable(false);
    // The library needs no detection; only the sync, which stays off without it.
    attachLibrary(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
                  QStringLiteral("/TacetOS"));
#endif
}

MainWindow::MainWindow(DeviceSource *source, const Clock *clock, DiskActions *actions,
                       Executor *executor, OpenFolderFunction open, QWidget *parent)
    : QMainWindow(parent), open_(std::move(open))
{
    setup();
    wire(source, clock, actions, executor);
    driver_->start();
}

MainWindow::~MainWindow()
{
    if (driver_)
        driver_->stop();
}

void MainWindow::attachWizard(const WizardLauncher::Config &config)
{
    if (launcher_ || !tracker_)
        return;
    launcher_ = std::make_unique<WizardLauncher>(config, *tracker_, journal_.get());
    connect(launcher_.get(), &WizardLauncher::stateChanged, this, &MainWindow::showWizardState);
    connect(launcher_.get(), &WizardLauncher::flowFinished, this, &MainWindow::readIpodAgain);
    // The buttons of a card are those of the first screen: the progress files that wait are
    // known at once.
    showEntries();
}

void MainWindow::attachUpdateChannel(const update::ChannelAddress &address)
{
    if (updates_ || !model_)
        return;
    updates_ = std::make_unique<UpdateWatcher>(address, journal_.get());
    connect(updates_.get(), &UpdateWatcher::updateChanged, this,
            [this](const QString &port) { home_->setUpdate(port, updates_->updateFor(port)); });
    showEntries();
}

void MainWindow::attachHealth(const QString &dataFolder)
{
    if (health_ || !model_)
        return;
    health_ = std::make_unique<HealthWatcher>(dataFolder, journal_.get());
    connect(health_.get(), &HealthWatcher::healthChanged, this, [this](const QString &port) {
        const std::optional<HealthState> state = health_->stateFor(port);
        if (state)
            home_->setHealth(port, state->usable(), cardHealthLine(*state));
        else
            home_->setHealth(port, false);
    });
    showEntries();
}

void MainWindow::attachLibrary(const QString &dataFolder)
{
    if (library_)
        return;
    library_ = std::make_unique<LibraryController>(dataFolder);
    library_->setJournal(journal_.get());
    library_->setIpodMounts([this] {
        QStringList mounts;
        if (!model_)
            return mounts;
        for (const ScreenEntry &entry : model_->entries()) {
            if (entry.ipod && entry.ipod->volume && !entry.ipod->volume->mountPoint.isEmpty())
                mounts.append(entry.ipod->volume->mountPoint);
        }
        return mounts;
    });

    // Section 2: Rescan sits in the header next to Refresh, and only one of them is shown.
    const QString rescan = QCoreApplication::translate("library", "Rescan");
    rescan_ = new QPushButton(rescan, home_->header());
    rescan_->setObjectName(QStringLiteral("rescanButton"));
    rescan_->setProperty("role", QStringLiteral("secondary"));
    rescan_->setFont(fontFor(TextStyle::Button));
    rescan_->setFocusPolicy(Qt::StrongFocus);
    rescan_->setAccessibleName(rescan);
    rescan_->hide();
    home_->header()->layout()->addWidget(rescan_);
    connect(rescan_, &QPushButton::clicked, library_.get(), &LibraryController::rescan);

    libraryFrame_ = new LibraryFrame(false, pages_);
    libraryFrame_->setObjectName(QStringLiteral("libraryPage"));
    libraryBody_ = new QStackedWidget(libraryFrame_->body());
    libraryBody_->setObjectName(QStringLiteral("libraryBody"));
    libraryFrame_->body()->layout()->addWidget(libraryBody_);
    libraryEmpty_ = new LibraryEmpty(library_.get(), libraryBody_);
    libraryBody_->addWidget(libraryEmpty_);
    libraryPage_ = new LibraryPage(library_.get(), libraryBody_);
    libraryPage_->setFolderOpener([this](const QString &folder) { open_(folder); });
    connect(libraryPage_, &LibraryPage::editRequested, this, &MainWindow::openTagEditor);
    libraryBody_->addWidget(libraryPage_);
    toSortFrame_ = new LibraryFrame(true, pages_);
    toSortFrame_->setObjectName(QStringLiteral("toSortPage"));
    toSortPage_ = new ToSortPage(library_.get(), toSortFrame_->body());
    toSortFrame_->body()->layout()->addWidget(toSortPage_);
    toSortPage_->setFolderOpener([this](const QString &folder) { open_(folder); });
    connect(toSortPage_, &ToSortPage::editRequested, this, &MainWindow::openTagEditorOn);
    rulesFrame_ = new LibraryFrame(true, pages_);
    rulesFrame_->setObjectName(QStringLiteral("rulesPage"));
    rulesPage_ = new RulesPage(library_.get(), rulesFrame_->body());
    rulesFrame_->body()->layout()->addWidget(rulesPage_);
    rulesPage_->setFolderChanger([this] { libraryEmpty_->chooseFolder(); });
    pages_->addWidget(libraryFrame_);
    pages_->addWidget(toSortFrame_);
    pages_->addWidget(rulesFrame_);

    for (LibraryFrame *frame : {toSortFrame_, rulesFrame_}) {
        connect(frame, &LibraryFrame::tryAgainClicked, library_.get(),
                &LibraryController::readSettingsAgain);
    }
    connect(sidebar_, &LibrarySidebar::stopRequested, library_.get(), &LibraryController::stopScan);
    connect(library_.get(), &LibraryController::stateChanged, this, &MainWindow::showLibraryState);
    connect(library_.get(), &LibraryController::countsChanged, this, &MainWindow::showLibraryState);
    connect(library_.get(), &LibraryController::statusChanged, this,
            [this] { sidebar_->setStatus(library_->status()); });

    if (model_ && runner_ && tracker_) {
        sync_ = std::make_unique<SyncManager>(
            *model_, *runner_, *library_,
            [tracker = tracker_.get()](const QString &port, bool held) {
                tracker->setHeld(port, held);
            },
            models_, nullptr, journal_.get());
        files_ = std::make_unique<FilesManager>(
            *model_, *sync_,
            [tracker = tracker_.get()](const QString &port, bool held) {
                tracker->setHeld(port, held);
            },
            models_, nullptr, journal_.get());
        files_->setBusyCheck([this](const QString &port) {
            // Held by neither a sync nor a write of the files: an operation of the disk.
            if (tracker_->isHeld(port) && !files_->writing(port) && sync_->runningPort() != port)
                return true;
            const auto entry = model_->entry(port);
            return launcher_ && entry && entry->ipod &&
                   launcher_->manager().windowFor(launcher_->flowSerial(*entry->ipod));
        });
        connect(files_.get(), &FilesManager::writingChanged, this, [this](const QString &port) {
            home_->setFilesWriting(port, files_->writing(port));
        });
        connect(sync_.get(), &SyncManager::stateChanged, this, &MainWindow::showSyncState);
        connect(sync_.get(), &SyncManager::libraryRequested, this, [this] {
            showPage(MainPage::Library);
            raise();
            activateWindow();
        });
        connect(sync_.get(), &SyncManager::toSortRequested, this, [this] {
            showPage(MainPage::ToSort);
            raise();
            activateWindow();
        });
    }

    wirePlaylists(); // after the four pages: its page comes last
    wireImport();
    wireFind();
    sidebar_->setLibraryShown(true);
    library_->start();
    showLibraryState();
    showEntries();
}

// Section 2: what the sidebar and the pages show of the state of the library.
void MainWindow::openTagEditor(const QStringList &paths)
{
    const TrackModel *model = libraryPage_->model();
    QList<library::CachedTrack> tracks;
    for (const QString &path : paths) {
        const int row = model->rowOfPath(path);
        if (row >= 0)
            tracks.append(model->track(row));
    }
    openTagEditorOn(tracks);
}

void MainWindow::openTagEditorOn(const QList<library::CachedTrack> &tracks)
{
    if (tracks.isEmpty())
        return;
    auto *editor = new TagEditor(library_.get(), libraryPage_->thumbnails(), tracks, this);
    editor->setObjectName(QStringLiteral("tagEditor"));
    editor->setAttribute(Qt::WA_DeleteOnClose);
    editor->open();
}

void MainWindow::showLibraryState()
{
    if (!library_)
        return;
    const bool ready = library_->state() == library::LibraryState::Ready;
    sidebar_->setLibraryReady(ready);
    sidebar_->setCount(MainPage::Library, library_->musicCount(), ready);
    sidebar_->setCount(MainPage::ToSort, library_->inboxCount(),
                       ready && library_->inboxCount() > 0);
    libraryBody_->setCurrentIndex(ready ? 1 : 0);
    rescan_->setEnabled(ready);
    for (LibraryFrame *frame : {toSortFrame_, rulesFrame_})
        frame->setSettingsProblem(ready ? library_->settingsProblem() : QString());
    // A page that is off while the library is not ready: back to Library.
    const MainPage page = currentPage();
    showFindCount();
    if (!ready && (page == MainPage::ToSort || page == MainPage::Rules || page == MainPage::ToFind))
        showPage(MainPage::Library);
}

QWidget *MainWindow::pageWidget(MainPage page) const
{
    switch (page) {
    case MainPage::Ipods:
        return home_;
    case MainPage::Library:
        return libraryFrame_;
    case MainPage::ToSort:
        return toSortFrame_;
    case MainPage::Rules:
        return rulesFrame_;
    case MainPage::ToFind:
        return findFrame_;
    }
    return nullptr;
}

LibraryFrame *MainWindow::libraryFrame(MainPage page) const
{
    return qobject_cast<LibraryFrame *>(pageWidget(page));
}

QPushButton *MainWindow::headerButton(MainPage page) const
{
    switch (page) {
    case MainPage::Ipods:
        return home_->refreshButton();
    case MainPage::Library:
    case MainPage::ToSort:
        return rescan_;
    case MainPage::Rules:
    case MainPage::ToFind:
        break;
    }
    return nullptr;
}

MainPage MainWindow::currentPage() const
{
    for (int i = 0; i < 5; ++i) {
        if (pageWidget(MainPage(i)) && pageWidget(MainPage(i)) == pages_->currentWidget())
            return MainPage(i);
    }
    return MainPage::Ipods;
}

void MainWindow::showPage(MainPage page)
{
    QWidget *widget = pageWidget(page);
    if (!widget || !sidebar_->item(page)->isEnabled())
        return;
    pages_->setCurrentWidget(widget);
    sidebar_->setCurrent(page);
    if (playlistSection_)
        playlistSection_->clearSelection();
    QPushButton *shown = headerButton(page);
    for (QPushButton *button : {home_->refreshButton(), rescan_}) {
        if (button)
            button->setVisible(button == shown);
    }
}

void MainWindow::refreshCurrentPage()
{
    switch (currentPage()) {
    case MainPage::Ipods:
        home_->refreshButton()->click();
        break;
    case MainPage::Library:
    case MainPage::ToSort:
        if (library_)
            library_->rescan();
        break;
    case MainPage::Rules:
    case MainPage::ToFind:
        break;
    }
}

// Playlists section 9: the section of the sidebar, the page of a playlist and the import.
void MainWindow::wirePlaylists()
{
    playlistSection_ = new PlaylistSection(library_.get(), libraryPage_->model(), sidebar_);
    sidebar_->setPlaylistSection(playlistSection_);
    playlistPage_ = new PlaylistPage(playlistSection_, pages_);
    pages_->addWidget(playlistPage_);

    connect(playlistSection_, &PlaylistSection::playlistSelected, this,
            [this](const QString &path) {
                playlistPage_->showPlaylist(path);
                pages_->setCurrentWidget(playlistPage_);
                sidebar_->clearCurrent();
                for (QPushButton *button : {home_->refreshButton(), rescan_}) {
                    if (button)
                        button->setVisible(false);
                }
            });
    // A rename, a move or a delete: the page follows the tree.
    connect(playlistSection_, &PlaylistSection::refreshed, this, [this] {
        if (pages_->currentWidget() != playlistPage_)
            return;
        const QString selected = playlistSection_->selected();
        if (selected.isEmpty() && playlistSection_->item(playlistPage_->path()))
            playlistSection_->select(playlistPage_->path()); // a `.m3u` became a `.m3u8`
        else if (selected.isEmpty())
            showPage(MainPage::Library);
        else if (selected != playlistPage_->path())
            playlistPage_->showPlaylist(selected);
    });
    connect(library_.get(), &LibraryController::stateChanged, this, [this] {
        if (library_->state() == library::LibraryState::Ready)
            playlistSection_->refresh();
        else if (pages_->currentWidget() == playlistPage_)
            showPage(MainPage::Library);
    });
    // Sent after each scan, sort, tag write and rules job.
    connect(library_.get(), &LibraryController::tracksChanged, playlistSection_,
            &PlaylistSection::refresh);
    libraryPage_->setRowMenuExtender([this](QMenu *menu, const QStringList &tracks) {
        playlistSection_->extendTrackMenu(menu, tracks);
    });
    connect(playlistPage_, &PlaylistPage::trackMenuRequested, this,
            [this](const QStringList &tracks, const QPoint &position) {
                if (QMenu *menu = libraryPage_->makeRowMenu(tracks))
                    menu->popup(position);
            });
    connect(playlistSection_, &PlaylistSection::importRequested, this,
            &MainWindow::importPlaylists);
    playlistSection_->refresh();
}

// Import sections 17.1 and 17.2: the summary bar, the lists and the playlists a run hands on.
void MainWindow::wireImport()
{
    connect(library_.get(), &LibraryController::importFinished, this,
            [this](const import::ImportReport &report) { summary_->showReport(report); });
    connect(summary_, &ImportSummaryBar::showToSortRequested, this,
            [this] { showPage(MainPage::ToSort); });
    connect(summary_, &ImportSummaryBar::showDetailsRequested, this,
            [this](const import::ImportReport &report) {
                auto *dialog = new ImportDetailsDialog(report, this);
                dialog->setAttribute(Qt::WA_DeleteOnClose);
                dialog->open();
            });
    connect(library_.get(), &LibraryController::playlistsDropped, this,
            &MainWindow::startPlaylistImport);
}

// Import section 17.5: the To find page, its count and the lists a drop hands on.
void MainWindow::wireFind()
{
    findFrame_ = new LibraryFrame(false, pages_);
    findFrame_->setObjectName(QStringLiteral("findFrame"));
    findPage_ = new FindPage(library_.get(), findFrame_->body());
    findFrame_->body()->layout()->addWidget(findPage_);
    findPage_->setFolderOpener([this](const QString &folder) { open_(folder); });
    findPage_->setPlaylistStore(
        [this]() -> playlists::PlaylistStore * { return playlistSection_->store(); });
    pages_->addWidget(findFrame_);
    connect(findPage_, &FindPage::attentionChanged, this, &MainWindow::showFindCount);
    connect(findPage_, &FindPage::playlistWritten, playlistSection_, &PlaylistSection::refresh);
    connect(findPage_, &FindPage::showInLibraryRequested, this, [this](const QString &path) {
        showPage(MainPage::Library);
        libraryPage_->selectPaths({path});
    });
    connect(library_.get(), &LibraryController::listsDropped, this,
            [this](const QStringList &paths) {
                showPage(MainPage::ToFind);
                findPage_->addFiles(paths);
            });
    showFindCount();
}

void MainWindow::showFindCount()
{
    if (!findPage_)
        return;
    const bool ready = library_->state() == library::LibraryState::Ready;
    sidebar_->setCount(MainPage::ToFind, findPage_->attentionCount(),
                       ready && findPage_->attentionCount() > 0);
}

bool MainWindow::dragAccepted(const QMimeData *data, const QObject *source, DropKind *kind) const
{
    // The drags inside the app are those of their views.
    if (source || !library_ || !isLocalDrop(data))
        return false;
    if (library_->state() == library::LibraryState::NotSet) {
        *kind = DropKind::ChooseFirst;
        return true; // the frame says so; the drop does nothing
    }
    if (library_->state() != library::LibraryState::Ready)
        return false;
    QStringList paths;
    for (const QUrl &url : data->urls())
        paths << url.toLocalFile();
    *kind = classifyDrop(paths);
    return *kind != DropKind::None;
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    DropKind kind = DropKind::None;
    if (!dragAccepted(event->mimeData(), event->source(), &kind)) {
        QMainWindow::dragEnterEvent(event);
        return;
    }
    dropFrame_->setKind(kind);
    dropFrame_->setGeometry(pagesArea_->rect());
    dropFrame_->raise();
    dropFrame_->show();
    if (kind == DropKind::ChooseFirst)
        event->ignore();
    else
        event->acceptProposedAction();
}

void MainWindow::dragMoveEvent(QDragMoveEvent *event)
{
    if (dropFrame_->isVisible() && dropFrame_->kind() != DropKind::ChooseFirst)
        event->acceptProposedAction();
    else
        QMainWindow::dragMoveEvent(event);
}

void MainWindow::dragLeaveEvent(QDragLeaveEvent *event)
{
    dropFrame_->hide();
    QMainWindow::dragLeaveEvent(event);
}

void MainWindow::dropEvent(QDropEvent *event)
{
    dropFrame_->hide();
    DropKind kind = DropKind::None;
    if (!dragAccepted(event->mimeData(), event->source(), &kind) || kind == DropKind::ChooseFirst) {
        event->ignore();
        return;
    }
    QStringList paths;
    for (const QUrl &url : event->mimeData()->urls())
        paths << url.toLocalFile();
    event->acceptProposedAction();
    importPaths(paths);
}

void MainWindow::importPaths(const QStringList &paths)
{
    if (library_ && library_->state() == library::LibraryState::Ready)
        library_->startImport(paths, import::ImportOrigin::Drop);
}

void MainWindow::importPlaylists()
{
    QMessageBox box(QMessageBox::Question, tr("Import playlists..."), tr("Import playlists..."),
                    QMessageBox::Cancel, this);
    const QPushButton *files = box.addButton(tr("Choose files"), QMessageBox::ActionRole);
    const QPushButton *folder = box.addButton(tr("Choose a folder"), QMessageBox::ActionRole);
    box.exec();
    QStringList sources;
    if (box.clickedButton() == files) {
        sources = QFileDialog::getOpenFileNames(this, tr("Choose files"));
    } else if (box.clickedButton() == folder) {
        const QString chosen = QFileDialog::getExistingDirectory(this, tr("Choose a folder"));
        if (!chosen.isEmpty())
            sources << chosen;
    }
    startPlaylistImport(sources);
}

void MainWindow::startPlaylistImport(const QStringList &sources)
{
    if (sources.isEmpty() || !playlistSection_->store())
        return;
    auto *dialog = new ImportDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setModal(true);
    connect(dialog, &ImportDialog::imported, playlistSection_, &PlaylistSection::refresh);
    dialog->show();
    dialog->start(sources, playlistSection_->root(), playlistSection_->index(),
                  library_->journal());
}

QString MainWindow::quitRefusal() const
{
    return launcher_ ? launcher_->manager().quitRefusal() : QString();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    const QString refusal = quitRefusal();
    if (!refusal.isEmpty()) {
        QMessageBox::information(this, QString(), refusal);
        event->ignore();
        return;
    }
    // Section 2.1: the scan is stopped and the job that runs is waited for.
    if (library_)
        library_->shutdown();
    QMainWindow::closeEvent(event);
}

// Section 2.1: the window becoming active is a trigger of the watch.
void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::ActivationChange && isActiveWindow() && library_)
        library_->windowActivated();
}

// Update section 8, after a flow: the volume stayed mounted, so detection still has the info file
// of before. Reading the iPod again gives the card the version now on it, which the update watcher
// compares with its last read of the index. The state of the card stays `ready`, so the list is
// not sent again by itself: it is set here.
void MainWindow::readIpodAgain()
{
    if (!tracker_)
        return;
    tracker_->refresh();
    showEntries();
}

// Screens section 1.1: a card shows "Resume" when a progress file waits and "Show" when the
// window is open.
void MainWindow::showWizardState(const QString &port)
{
    const auto entry = model_ ? model_->entry(port) : std::nullopt;
    if (!entry || !entry->ipod || !launcher_)
        return;
    const QString serial = launcher_->flowSerial(*entry->ipod);
    home_->setWizardState(port, launcher_->manager().hasProgress(serial),
                          launcher_->manager().windowFor(serial) != nullptr,
                          launcher_->lastRecordIsUninstall(serial));
}

// Sync section 10: "Show the sync" while the window is open, and Sync off while another iPod
// syncs.
void MainWindow::showSyncState(const QString &port)
{
    if (!sync_)
        return;
    home_->setSyncState(port, sync_->windowOpen(port), sync_->anotherSyncing(port));
}

void MainWindow::setup()
{
    setObjectName(QStringLiteral("mainWindow"));
    setWindowTitle(QStringLiteral("TacetOS"));
    setMinimumSize(900, 600);
    resize(1100, 720);

    journal_ = std::make_unique<journal::Journal>();

    const ModelList list = loadModels(kModelsResource);
    if (list.error.isEmpty()) {
        models_ = list.models;
    } else {
        journal_->add(journal::Level::Error, journal::Domain::App, QString(),
                      QStringLiteral("the model list cannot be read: %1").arg(list.error));
    }

    // Library screens section 2: the sidebar and the pages. The home screen is the first page,
    // unchanged.
    home_ = new HomeScreen(this);
    auto *central = new QWidget(this);
    auto *column = new QVBoxLayout(central);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    // The header of home section 1, over the whole width.
    column->addWidget(home_->header());
    auto *row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    column->addLayout(row, 1);
    sidebar_ = new LibrarySidebar(central);
    sidebar_->setLibraryShown(false);
    row->addWidget(sidebar_);
    // The summary bar of an import sits over the page shown (import section 17.2).
    pagesArea_ = new QWidget(central);
    auto *area = new QVBoxLayout(pagesArea_);
    area->setContentsMargins(0, 0, 0, 0);
    area->setSpacing(0);
    summary_ = new ImportSummaryBar(pagesArea_);
    area->addWidget(summary_);
    pages_ = new QStackedWidget(pagesArea_);
    pages_->setObjectName(QStringLiteral("pages"));
    pages_->addWidget(home_);
    area->addWidget(pages_, 1);
    dropFrame_ = new DropFrame(pagesArea_);
    row->addWidget(pagesArea_, 1);
    setAcceptDrops(true);
    setCentralWidget(central);
    connect(sidebar_, &LibrarySidebar::pageRequested, this, &MainWindow::showPage);

    // Section 11: Ctrl+1 to Ctrl+4 and F5; import section 17.5: Ctrl+5.
    const MainPage order[4] = {MainPage::Ipods, MainPage::Library, MainPage::ToSort,
                               MainPage::Rules};
    for (int i = 0; i < 4; ++i) {
        auto *shortcut = new QShortcut(QKeySequence(Qt::CTRL | (Qt::Key_1 + i)), this);
        const MainPage page = order[i];
        connect(shortcut, &QShortcut::activated, this, [this, page] { showPage(page); });
    }
    auto *findShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_5), this);
    connect(findShortcut, &QShortcut::activated, this, [this] { showPage(MainPage::ToFind); });
    auto *refresh = new QShortcut(QKeySequence(Qt::Key_F5), this);
    connect(refresh, &QShortcut::activated, this, &MainWindow::refreshCurrentPage);
}

void MainWindow::wire(DeviceSource *source, const Clock *clock, DiskActions *actions,
                      Executor *executor)
{
    tracker_ = std::make_unique<LiveTracker>(models_, clock, source);
    runner_ = std::make_unique<OperationRunner>(
        clock, actions, executor, [tracker = tracker_.get()](const QString &port, bool held) {
            tracker->setHeld(port, held);
        });
    model_ = std::make_unique<DeviceStateModel>(tracker_.get(), runner_.get(), clock);
    driver_ = std::make_unique<LiveDriver>(tracker_.get(), clock);
    driver_->addWakeSource(model_.get());

    connect(tracker_.get(), &LiveTracker::logged, this,
            [this](const QString &port, const QStringList &lines) {
                for (const QString &line : lines)
                    journal_->add(journal::Level::Info, domainOfDetectionLine(port, line), port,
                                  line);
            });
    connect(runner_.get(), &OperationRunner::logged, this,
            [this](const QString &port, const QStringList &lines) {
                for (const QString &line : lines)
                    journal_->add(levelOfOperationLine(line), journal::Domain::Op, port, line);
            });

#ifdef Q_OS_LINUX
    // Section 2.8 of the state spec: an iPod that arrives with its volume not mounted is mounted
    // here, without waiting for the desktop. The setting is always on until Settings (v0.7).
    autoMounter_ = std::make_unique<AutoMounter>(model_.get(), tracker_.get(), runner_.get());
    connect(autoMounter_.get(), &AutoMounter::logged, this,
            [this](const QString &port, const QStringList &lines) {
                for (const QString &line : lines)
                    journal_->add(journal::Level::Warning, journal::Domain::Op, port, line);
            });
#endif

    // stateChanged is always followed by listChanged, so the screen is set once per change.
    connect(model_.get(), &DeviceStateModel::listChanged, this, &MainWindow::showEntries);
    connect(runner_.get(), &OperationRunner::operationChanged, this, &MainWindow::onOperation);
    connect(home_, &HomeScreen::actionRequested, this, &MainWindow::onAction);
    connect(home_, &HomeScreen::refreshRequested, this, [this] {
        model_->refresh();
        if (updates_)
            updates_->refresh();
        if (health_)
            health_->refresh();
    });
    showEntries();
}

void MainWindow::showEntries()
{
    const QList<ScreenEntry> entries = model_->entries();
    home_->setEntries(entries, models_);
    // The sidebar counts the cards; the page never changes by itself.
    sidebar_->setCount(MainPage::Ipods, int(home_->cards().size()), !home_->cards().isEmpty());
    for (const ScreenEntry &entry : entries) {
        showWizardState(entry.portPath);
        showSyncState(entry.portPath);
    }
    if (updates_)
        updates_->show(entries, models_);
    if (health_)
        health_->show(entries, models_);
}

void MainWindow::onAction(const QString &port, HomeAction action)
{
    switch (action) {
    case HomeAction::Open: {
        const auto entry = model_->entry(port);
        if (entry && entry->ipod && entry->ipod->volume &&
            !entry->ipod->volume->mountPoint.isEmpty())
            open_(entry->ipod->volume->mountPoint);
        break;
    }
    case HomeAction::Mount:
        startAndOpen(OperationKind::Mount, port);
        break;
    case HomeAction::MountReadOnly:
        startAndOpen(OperationKind::MountRo, port);
        break;
    case HomeAction::Eject:
        model_->startOperation(OperationKind::Eject, port);
        break;
    case HomeAction::BootLogo:
        openBootLogo(port);
        break;
    case HomeAction::Health:
        openHealth(port);
        break;
    case HomeAction::Files:
        if (files_)
            files_->open(port);
        break;
    case HomeAction::Sync:
    case HomeAction::ShowSync:
        if (sync_)
            sync_->open(port);
        break;
    case HomeAction::InstallWizard:
    case HomeAction::UninstallWizard:
    case HomeAction::ResumeWizard:
    case HomeAction::ShowWizard:
    case HomeAction::UpdateWizard:
        if (launcher_)
            launcher_->open(port, action,
                            action == HomeAction::UpdateWizard && updates_
                                ? updates_->updateFor(port)
                                : QString());
        emit wizardRequested(port, action);
        break;
    }
}

// Boot screen section 8.1: the dialog is modal to the window, on the firmware folder of the iPod.
void MainWindow::openBootLogo(const QString &port)
{
    const auto entry = model_->entry(port);
    if (!entry || !entry->ipod || !entry->ipod->volume || entry->ipod->volume->mountPoint.isEmpty())
        return;
    for (const Model &m : models_) {
        if (m.id != entry->ipod->model || !m.screen)
            continue;
        auto *dialog = new BootLogoDialog(m, entry->ipod->volume->mountPoint, this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->open();
        return;
    }
}

// Health section 8: a window of its own, with the name of the card.
void MainWindow::openHealth(const QString &port)
{
    const auto entry = model_->entry(port);
    const std::optional<HealthState> state = health_ ? health_->stateFor(port) : std::nullopt;
    if (!entry || !entry->ipod || !state)
        return;
    const QString name = ipodName(*entry->ipod, models_);
    auto *window = new HealthWindow(name.isEmpty() ? tr("iPod") : name, *state, this);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->show();
}

void MainWindow::startAndOpen(OperationKind kind, const QString &port)
{
    const OperationRequest answer = model_->startOperation(kind, port);
    if (answer.accepted)
        openAfter_.insert(port, answer.id);
}

// Section 6: when the mount ends in `done` the mount point is opened; when it fails, nothing is.
void MainWindow::onOperation(const Operation &operation)
{
    if (operation.active() || openAfter_.value(operation.portPath) != operation.id)
        return;
    openAfter_.remove(operation.portPath);
    if (operation.status != OperationStatus::Done)
        return;
    QString folder = operation.result.mountPoint;
    if (folder.isEmpty()) {
        const auto entry = model_->entry(operation.portPath);
        if (entry && entry->ipod && entry->ipod->volume)
            folder = entry->ipod->volume->mountPoint;
    }
    if (!folder.isEmpty())
        open_(folder);
}

} // namespace tacetos
