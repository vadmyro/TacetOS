// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "address.h"
#include "automount.h"
#include "home/homeaction.h"
#include "ipodfiles/filesmanager.h"
#include "journal.h"
#include "live.h"
#include "livedriver.h"
#include "models.h"
#include "operations.h"
#include "screenstate.h"
#include "sync/syncmanager.h"
#include "wizard/wizardlauncher.h"

#include <QHash>
#include <QList>
#include <QMainWindow>
#include <QString>
#include <functional>
#include <memory>

class QCloseEvent;
class QDragEnterEvent;
class QDragLeaveEvent;
class QDragMoveEvent;
class QDropEvent;
class QEvent;
class QMimeData;
class QPushButton;
class QStackedWidget;

namespace tacetos::library {
struct CachedTrack;
}

namespace tacetos {

enum class DropKind;
class DropFrame;
class HealthWatcher;
class ImportSummaryBar;
class HomeScreen;
class LibraryController;
class LibraryEmpty;
class LibraryPage;
class PlaylistPage;
class PlaylistSection;
class RulesPage;
class ToSortPage;
class FindPage;
class LibraryFrame;
class LibrarySidebar;
enum class MainPage;
class UpdateWatcher;

// Opens a folder in the file manager of the system. The window is given one so that a test
// never opens anything.
using OpenFolderFunction = std::function<void(const QString &folder)>;

// The real one: QDesktopServices::openUrl on the folder.
void openFolderInFileManager(const QString &folder);

// The main window: the home screen in the middle, wired to the device code
// (docs/specs/home-screen.md section 6).
class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    // The real app: the readers of this system, the disk service, the journal file in the data
    // folder. On a system without detection the screen says so and nothing runs.
    explicit MainWindow(QWidget *parent = nullptr);

    // For the tests: what the window reads from, the clock, what is done to the disks, where it
    // runs and how a folder is opened are given, and none of them is owned. No journal file
    // and no udev or mount watcher: the test calls the tracker and the driver itself.
    MainWindow(device::DeviceSource *source, const device::Clock *clock,
               device::DiskActions *actions, device::Executor *executor, OpenFolderFunction open,
               QWidget *parent = nullptr);

    ~MainWindow() override;

    HomeScreen *homeScreen() const { return home_; }
    device::LiveTracker *tracker() const { return tracker_.get(); }
    device::LiveDriver *driver() const { return driver_.get(); }
    device::DeviceStateModel *stateModel() const { return model_.get(); }
    journal::Journal *journal() const { return journal_.get(); }
    // The mount on arrival: none where the system mounts by itself (not Linux).
    device::AutoMounter *autoMounter() const { return autoMounter_.get(); }

    // Wires the window of the install wizard to the home screen (docs/specs/install-screens.md
    // section 1): the buttons of a card open it, and the app refuses to quit while a step is
    // writing. The real app calls this itself; a test calls it with its own folders.
    void attachWizard(const WizardLauncher::Config &config);
    WizardLauncher *wizard() const { return launcher_.get(); }
    // Update section 8: the cards of `tacetos` iPods read this channel. The real app calls this
    // with the address of its build; a test calls it with its own channel, and without it
    // nothing is read.
    void attachUpdateChannel(const update::ChannelAddress &address);
    UpdateWatcher *updateWatcher() const { return updates_.get(); }
    // Health section 3: the cards of `tacetos` iPods read their health files, and each reading
    // goes to the history in `dataFolder` (not kept when it is empty). The real app calls this
    // with its data folder; without it nothing is read.
    void attachHealth(const QString &dataFolder);
    HealthWatcher *healthWatcher() const { return health_.get(); }
    // Library screens section 2.1: the library of the music folder in the pages of the window.
    // The real app calls this with its data folder; a test gives its own. Without it the
    // sidebar shows iPods only.
    void attachLibrary(const QString &dataFolder);
    LibraryController *library() const { return library_.get(); }
    // Sync section 14: one window per iPod and one run at a time. Made with the library, when
    // there is a state model.
    SyncManager *syncManager() const { return sync_.get(); }
    FilesManager *filesManager() const { return files_.get(); }
    LibrarySidebar *sidebar() const { return sidebar_; }
    // Import section 17: the frame of a drag over the window and the summary bar.
    DropFrame *dropFrame() const { return dropFrame_; }
    ImportSummaryBar *summaryBar() const { return summary_; }
    // The same as the drop of these local paths (a test calls it without a drag).
    void importPaths(const QStringList &paths);
    QStackedWidget *pages() const { return pages_; }
    LibraryEmpty *libraryEmpty() const { return libraryEmpty_; }
    RulesPage *rulesPage() const { return rulesPage_; }
    ToSortPage *toSortPage() const { return toSortPage_; }
    FindPage *findPage() const { return findPage_; }
    LibraryPage *libraryPage() const { return libraryPage_; }
    PlaylistSection *playlistSection() const { return playlistSection_; }
    PlaylistPage *playlistPage() const { return playlistPage_; }
    // The page of each entry of the sidebar, and its header button (none on Rules).
    QWidget *pageWidget(MainPage page) const;
    QPushButton *headerButton(MainPage page) const;
    LibraryFrame *libraryFrame(MainPage page) const;
    MainPage currentPage() const;
    // Shows a page, unless it is off (no library, or a library not ready).
    void showPage(MainPage page);
    // F5: Refresh on iPods, Rescan on Library and To sort.
    void refreshCurrentPage();
    // Section 1.3: why the app cannot quit now, empty when it can.
    QString quitRefusal() const;
    // Update section 8: a wizard flow reached `finish`, so detection reads the iPods again.
    void readIpodAgain();
    // Library screens section 7: the tag editor on these tracks of the list (paths relative to
    // the library folder), modal to this window. Does nothing when none of them is in the list.
    void openTagEditor(const QStringList &paths);
    // The same on rows of the cache that are not in the list (the inbox, from To sort).
    void openTagEditorOn(const QList<library::CachedTrack> &tracks);

signals:
    void wizardRequested(const QString &port, tacetos::HomeAction action);

protected:
    void closeEvent(QCloseEvent *event) override;
    void changeEvent(QEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    void showWizardState(const QString &port);
    void showSyncState(const QString &port);
    void showLibraryState();
    // Builds the screen and the journal, then the device part when there is a source.
    void setup();
    void wire(device::DeviceSource *source, const device::Clock *clock,
              device::DiskActions *actions, device::Executor *executor);
    void onAction(const QString &port, HomeAction action);
    void onOperation(const device::Operation &operation);
    void showEntries();
    void openBootLogo(const QString &port);
    void openHealth(const QString &port);
    void startAndOpen(device::OperationKind kind, const QString &port);

    HomeScreen *home_ = nullptr;
    LibrarySidebar *sidebar_ = nullptr;
    DropFrame *dropFrame_ = nullptr;
    ImportSummaryBar *summary_ = nullptr;
    QWidget *pagesArea_ = nullptr;
    QStackedWidget *pages_ = nullptr;
    LibraryFrame *libraryFrame_ = nullptr;
    LibraryFrame *toSortFrame_ = nullptr;
    LibraryFrame *rulesFrame_ = nullptr;
    LibraryEmpty *libraryEmpty_ = nullptr;
    RulesPage *rulesPage_ = nullptr;
    ToSortPage *toSortPage_ = nullptr;
    LibraryFrame *findFrame_ = nullptr;
    FindPage *findPage_ = nullptr;
    void wirePlaylists();
    void importPlaylists();
    void startPlaylistImport(const QStringList &sources);
    void wireImport();
    void wireFind();
    void showFindCount();
    bool dragAccepted(const QMimeData *data, const QObject *source, DropKind *kind) const;
    PlaylistSection *playlistSection_ = nullptr;
    PlaylistPage *playlistPage_ = nullptr;
    LibraryPage *libraryPage_ = nullptr;
    // The header button of Library and To sort, made by `attachLibrary`.
    QPushButton *rescan_ = nullptr;
    QStackedWidget *libraryBody_ = nullptr;
    OpenFolderFunction open_;
    QList<device::Model> models_;
    // What the real app made for itself (empty when a test gave its own), then the parts in the
    // order they need each other. They are destroyed in the opposite order.
    std::unique_ptr<device::SystemClock> ownClock_;
    std::unique_ptr<device::DeviceSource> ownSource_;
    std::unique_ptr<device::DiskActions> ownActions_;
    std::unique_ptr<device::Executor> ownExecutor_;
    std::unique_ptr<journal::Journal> journal_;
    std::unique_ptr<device::LiveTracker> tracker_;
    std::unique_ptr<device::OperationRunner> runner_;
    std::unique_ptr<device::DeviceStateModel> model_;
    std::unique_ptr<device::LiveDriver> driver_;
    // Linux only: the other systems mount a FAT32 volume by themselves.
    std::unique_ptr<device::AutoMounter> autoMounter_;
    // Mount and mount read only open the mount point when they end well: the id of the
    // operation that asked, by port.
    QHash<QString, quint64> openAfter_;
    // It holds a pointer to the journal.
    std::unique_ptr<UpdateWatcher> updates_;
    std::unique_ptr<HealthWatcher> health_;
    // The worker of the library stops with it, before the journal it writes to goes.
    std::unique_ptr<LibraryController> library_;
    // It reads the library and the state model, and its windows go before them.
    std::unique_ptr<SyncManager> sync_;
    // After the sync manager, which it uses: destroyed before it.
    std::unique_ptr<FilesManager> files_;
    // Last: it holds references to the tracker and the journal, and its windows go first.
    std::unique_ptr<WizardLauncher> launcher_;
};

} // namespace tacetos
