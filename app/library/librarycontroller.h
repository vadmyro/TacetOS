// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "importjob.h"
#include "importsettings.h"
#include "journallevel.h"
#include "location.h"
#include "settings.h"
#include "watchedfolder.h"
#include "watcher.h"
#include "worker.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>
#include <memory>

namespace tacetos::journal {
class Journal;
}

namespace tacetos {

// What the status of the scan shows (docs/specs/library-screens.md section 4).
enum class ScanState {
    Idle,    // nothing ran yet
    Listing, // `Looking for files`
    Reading, // `Reading`
    Job,     // a job of the screens: a rules job, a placing again, a write of several files
    Done,    // `Up to date`
    Stopped, // `Scan stopped`
    Failed,  // `Scan failed`
};

struct ScanStatus
{
    ScanState state = ScanState::Idle;
    int done = 0;
    int total = 0; // 0 when not known
    QString job;   // the name of the job, for `Job`
    QString error; // the error of the worker (`folder-missing`, `cache`, `walk`), for `Failed`
    // Import section 17.2: the second line when it is not the count, and a Stop that is not the
    // scan's.
    QString detail;
    bool stoppable = false;

    // The scan is running, so Stop is offered.
    bool scanning() const { return state == ScanState::Listing || state == ScanState::Reading; }
};

// The text of a scan error for the user (section 12).
QString scanErrorText(const QString &error);
// The text of a folder refusal for the user (section 12), empty for none.
QString folderRefusalText(library::FolderRefusal refusal);

// The text of a refusal of a watched folder (import section 18), empty for none.
QString watchedRefusalText(import::WatchedRefusal refusal);

// What the pages of the library need (section 2.1): the location, the worker and the watcher
// of the library folder, the counts of the sidebar, the state of the scan, and the state of
// `Library.json`. It lives in the thread of the screens.
class LibraryController : public QObject
{
    Q_OBJECT

public:
    explicit LibraryController(const QString &dataFolder, QObject *parent = nullptr);
    ~LibraryController() override;

    // Before `start`: the mount points of the iPods (given again at each check of a folder),
    // the home folder that is refused, the options of the worker (its root and cache file are
    // always the controller's), the journal.
    void setIpodMounts(std::function<QStringList()> mounts) { ipodMounts_ = std::move(mounts); }
    void setHomeFolder(const QString &folder) { homeFolder_ = folder; }
    void setWorkerOptions(const library::WorkerOptions &options) { workerOptions_ = options; }
    void setJournal(journal::Journal *journal);
    journal::Journal *journal() const { return journal_; }

    // Reads `location.json`. With a library `ready`, the worker starts and a scan runs with
    // the reason `start`.
    void start();

    library::LibraryState state() const { return state_; }
    QString folder() const { return folder_; }
    QString dataFolder() const { return dataFolder_; }
    // The counts of the sidebar, read from the cache after each change.
    int musicCount() const { return musicCount_; }
    int inboxCount() const { return inboxCount_; }
    ScanStatus status() const { return status_; }
    // The text for the banner of section 3, empty when `Library.json` can be used.
    QString settingsProblem() const { return settingsProblem_; }
    library::LibraryWorker *worker() const { return worker_.get(); }
    library::LibraryWatcher *watcher() const { return watcher_.get(); }

    // Section 3: the checks of the folder, then the choice. A folder that `needs-confirmation`
    // is only applied when `confirmed`. The scan with the reason `folder` follows when it is.
    library::ChooseResult chooseFolder(const QString &path, bool confirmed);
    // Section 3, Try again on the page: the root is looked at again (trigger `request`).
    void retry();
    // The header button of Library and To sort, and F5: a scan with the reason `request`.
    void rescan();
    // The window became active (trigger `window`).
    void windowActivated();
    // Stop in the sidebar.
    void stopScan();
    // Try again of the banner: `Library.json` is read again.
    void readSettingsAgain();

    // Section 4, third row: a job of the pages shows its name and its progress, until
    // `clearJob`.
    void showJob(const QString &name, int done = 0, int total = 0);
    void clearJob();

    // `sync.md` section 11: a sync to an iPod runs, so the jobs that move or remove files are
    // refused with `sync-running`. Kept when there is no worker yet.
    void setSyncRunning(bool running);
    bool syncRunning() const { return syncRunning_; }

    // Import section 11: the settings of this computer, read at `start`.
    import::ImportSettings importSettings() const { return importSettings_; }
    void setImportMode(import::ImportMode mode);
    // Section 10: the checks, then the choice and a look (trigger `set`). A refusal changes
    // nothing.
    import::WatchedRefusal setWatchedFolder(const QString &path);
    void clearWatchedFolder();
    // Check now of the Import section (trigger `request`).
    void checkWatchedNow();
    bool watchedAvailable() const { return watched_->available(); }
    // Import sections 7 and 17.1: a run on these local files and folders (the library must be
    // `ready`). The lists and the playlists among them are handed on when it ends.
    void startImport(const QStringList &sources, import::ImportOrigin origin);
    bool importing() const { return importJob_->isBusy(); }
    import::ImportJob *importJob() const { return importJob_.get(); }
    import::WatchedFolder *watchedFolder() const { return watched_.get(); }
    // The last run that ended, for the summary bar.
    import::ImportReport lastImportReport() const { return lastReport_; }

    // Section 2.1, quitting: stops the scan and waits for the job that runs.
    void shutdown();

signals:
    // The state, the folder or the broken settings changed.
    void stateChanged();
    void countsChanged();
    // The cache or the settings may hold something new: after a scan, a sort, a write, a
    // placing and a rules job. The list reads its rows again.
    void tracksChanged();
    void statusChanged();
    // Import section 9: a run ended.
    void importFinished(const tacetos::import::ImportReport &report,
                        tacetos::import::ImportOrigin origin);
    // Import section 7.2 step 5: the list files a run was given (To find) and the playlist
    // files (the import of playlists). Absolute paths.
    void listsDropped(const QStringList &paths);
    void playlistsDropped(const QStringList &paths);
    // The settings of the import changed, or the watched folder was found gone or back.
    void importSettingsChanged();

private:
    void startWorker();
    void stopWorker();
    void refreshState();
    void refreshCounts();
    void setStatus(const ScanStatus &status);
    void syncWatched();
    void onImportProgress(const QString &phase, int done, int total);
    void onImportFinished(const import::ImportReport &report);
    void log(journal::Level level, const QString &text);
    void onScanFinished(const library::ScanResult &result);

    QString dataFolder_;
    bool syncRunning_ = false;
    std::function<QStringList()> ipodMounts_;
    QString homeFolder_;
    library::WorkerOptions workerOptions_;
    journal::Journal *journal_ = nullptr;
    std::unique_ptr<library::LibraryWorker> worker_;
    std::unique_ptr<library::LibraryWatcher> watcher_;
    library::LibraryState state_ = library::LibraryState::NotSet;
    QString folder_;
    QString settingsProblem_;
    int musicCount_ = 0;
    int inboxCount_ = 0;
    ScanStatus status_;
    ScanStatus lastScan_;
    // The import (docs/specs/import.md section 20): the job is destroyed before the worker.
    import::ImportSettings importSettings_;
    std::unique_ptr<import::ImportJob> importJob_;
    std::unique_ptr<import::WatchedFolder> watched_;
    import::ImportOrigin importOrigin_ = import::ImportOrigin::Drop;
    import::ImportReport lastReport_;
    bool watchStartPending_ = false;
};

} // namespace tacetos
