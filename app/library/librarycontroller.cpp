// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "library/librarycontroller.h"

#include "cache.h"
#include "importconstants.h"
#include "journalbridge.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

namespace tacetos {

using namespace library;

namespace {

QString ltr(const char *text)
{
    return QCoreApplication::translate("library", text);
}

} // namespace

QString scanErrorText(const QString &error)
{
    if (error == QLatin1String("folder-missing"))
        return ltr("The music folder is gone.");
    if (error == QLatin1String("cache"))
        return ltr("The list of tracks could not be saved.");
    if (error == QLatin1String("walk"))
        return ltr("The music folder cannot be read.");
    return error;
}

QString folderRefusalText(FolderRefusal refusal)
{
    switch (refusal) {
    case FolderRefusal::None:
        return QString();
    case FolderRefusal::Missing:
        return ltr("This folder cannot be found.");
    case FolderRefusal::ReadOnly:
        return ltr("TacetOS cannot write in this folder.");
    case FolderRefusal::TooBroad:
        return ltr("Choose a folder of its own for your music, not a whole disk or your home "
                   "folder.");
    case FolderRefusal::AppData:
        return ltr("This folder belongs to TacetOS itself. Choose another one.");
    case FolderRefusal::OnIpod:
        return ltr("This folder is on an iPod. Choose a folder on this computer.");
    }
    return QString();
}

QString watchedRefusalText(import::WatchedRefusal refusal)
{
    using import::WatchedRefusal;
    switch (refusal) {
    case WatchedRefusal::None:
        return QString();
    case WatchedRefusal::Missing:
        return folderRefusalText(FolderRefusal::Missing);
    case WatchedRefusal::ReadOnly:
        return folderRefusalText(FolderRefusal::ReadOnly);
    case WatchedRefusal::TooBroad:
        return folderRefusalText(FolderRefusal::TooBroad);
    case WatchedRefusal::AppData:
        return folderRefusalText(FolderRefusal::AppData);
    case WatchedRefusal::InsideLibrary:
        return ltr("This folder is in your library. Choose a folder outside it.");
    case WatchedRefusal::OnIpod:
        return folderRefusalText(FolderRefusal::OnIpod);
    }
    return QString();
}

LibraryController::LibraryController(const QString &dataFolder, QObject *parent)
    : QObject(parent), dataFolder_(dataFolder)
{
    importJob_ = std::make_unique<import::ImportJob>();
    watched_ = std::make_unique<import::WatchedFolder>();
    connect(importJob_.get(), &import::ImportJob::importStarted, this,
            [this](import::ImportOrigin origin) {
                importOrigin_ = origin;
                watched_->setBusy(true);
            });
    connect(importJob_.get(), &import::ImportJob::importProgress, this,
            &LibraryController::onImportProgress);
    connect(importJob_.get(), &import::ImportJob::importFinished, this,
            &LibraryController::onImportFinished);
    connect(watched_.get(), &import::WatchedFolder::importWanted, this,
            [this](const import::ImportRequest &request) { importJob_->start(request); });
    connect(watched_.get(), &import::WatchedFolder::availabilityChanged, this,
            [this] { emit importSettingsChanged(); });
}

void LibraryController::log(journal::Level level, const QString &text)
{
    if (journal_)
        journal_->add(level, journal::Domain::Library, QString(), text);
}

void LibraryController::setJournal(journal::Journal *journal)
{
    journal_ = journal;
    if (journal) {
        import::connectToJournal(importJob_.get(), journal);
        connect(watched_.get(), &import::WatchedFolder::logLine, journal,
                [journal](journal::Level level, const QString &text) {
                    journal->add(level, journal::Domain::Library, QString(), text);
                });
    }
}

LibraryController::~LibraryController()
{
    stopWorker();
}

void LibraryController::start()
{
    const import::ImportSettingsLoad loaded = import::loadImportSettings(dataFolder_);
    importSettings_ = loaded.settings;
    if (!loaded.reason.isEmpty())
        log(journal::Level::Warning,
            QStringLiteral("import settings cannot be used: ") + loaded.reason);
    watchStartPending_ = true;
    refreshState();
    if (!folder_.isEmpty())
        startWorker();
    if (state_ == LibraryState::Ready)
        worker_->requestScan(scanReasonName(ScanReason::Start));
    refreshCounts();
}

void LibraryController::setSyncRunning(bool running)
{
    syncRunning_ = running;
    if (worker_)
        worker_->setSyncRunning(running);
}

void LibraryController::startWorker()
{
    stopWorker();
    WorkerOptions options = workerOptions_;
    options.root = folder_;
    options.cacheFile = QDir(dataFolder_).filePath(kCacheFile);
    worker_ = std::make_unique<LibraryWorker>(options);
    worker_->setSyncRunning(syncRunning_);
    watcher_ = std::make_unique<LibraryWatcher>();
    watcher_->setUnavailable(state_ == LibraryState::Unavailable);
    watcher_->setRoot(folder_);
    if (journal_) {
        connectToJournal(worker_.get(), journal_);
        connectToJournal(watcher_.get(), journal_);
    }

    LibraryWorker *worker = worker_.get();
    connect(watcher_.get(), &LibraryWatcher::scanWanted, this,
            [worker](const QString &reason) { worker->requestScan(reason); });
    connect(watcher_.get(), &LibraryWatcher::folderBack, this, [this] { refreshState(); });
    connect(worker, &LibraryWorker::folderMissing, this, [this] {
        watcher_->setUnavailable(true);
        refreshState();
    });
    connect(worker, &LibraryWorker::folderBack, this, [this] {
        watcher_->setUnavailable(false);
        refreshState();
    });
    connect(worker, &LibraryWorker::scanStarted, this, [this] {
        ScanStatus status;
        status.state = ScanState::Listing;
        setStatus(status);
    });
    connect(
        worker, &LibraryWorker::scanProgress, this, [this](ScanPhase phase, int done, int total) {
            ScanStatus status;
            status.state = phase == ScanPhase::Listing ? ScanState::Listing : ScanState::Reading;
            status.done = done;
            status.total = total;
            setStatus(status);
        });
    connect(worker, &LibraryWorker::scanFinished, this, &LibraryController::onScanFinished);
    // Each end of a job changes what the cache holds.
    connect(worker, &LibraryWorker::jobFinished, this, [this] { refreshCounts(); });
    connect(worker, &LibraryWorker::tagsWritten, this, [this] { refreshCounts(); });
    connect(worker, &LibraryWorker::sortFinished, this, [this] { emit tracksChanged(); });
    connect(worker, &LibraryWorker::placingFinished, this, [this] { emit tracksChanged(); });
    connect(worker, &LibraryWorker::rulesChangeFinished, this, [this] { emit tracksChanged(); });
    connect(worker, &LibraryWorker::scanFinished, this, [this] { emit tracksChanged(); });
    connect(worker, &LibraryWorker::tagsWritten, this, [this] { emit tracksChanged(); });
    worker->start();
    importJob_->setWorker(worker);
    // The state was said before this worker existed: the pages bind the worker they listen to
    // when the state is said, so it is said again.
    emit stateChanged();
}

void LibraryController::stopWorker()
{
    // The watcher goes first: it only asks the worker for scans.
    importJob_->setWorker(nullptr);
    watcher_.reset();
    worker_.reset();
}

void LibraryController::onScanFinished(const ScanResult &result)
{
    ScanStatus status;
    switch (result.outcome) {
    case ScanOutcome::Done:
        status.state = ScanState::Done;
        break;
    case ScanOutcome::Stopped:
        status.state = ScanState::Stopped;
        break;
    case ScanOutcome::Failed:
        status.state = ScanState::Failed;
        status.error = result.error;
        break;
    }
    lastScan_ = status;
    if (watcher_)
        watcher_->scanEnded();
    if (watchStartPending_ && result.outcome == ScanOutcome::Done) {
        watchStartPending_ = false;
        watched_->trigger(import::WatchReason::Start);
    }
    refreshState();
    refreshCounts();
    if (status_.state != ScanState::Job)
        setStatus(status);
}

// The library status as the location says it, and `Library.json` when it can be read.
void LibraryController::refreshState()
{
    const LibraryStatus now = libraryStatus(dataFolder_);
    QString problem;
    if (now.state == LibraryState::Ready) {
        const LibrarySettings::LoadResult loaded = LibrarySettings::load(now.folder);
        if (loaded.status == LibrarySettings::Status::Broken)
            problem = loaded.problem.text();
    }
    const bool changed =
        now.state != state_ || now.folder != folder_ || problem != settingsProblem_;
    state_ = now.state;
    folder_ = now.folder;
    settingsProblem_ = problem;
    syncWatched();
    if (changed)
        emit stateChanged();
}

// The watched folder follows the library: its root, and whether it is `ready`.
void LibraryController::syncWatched()
{
    QStringList mounts;
    if (ipodMounts_)
        mounts = ipodMounts_();
    watched_->setLibrary(folder_, QDir(dataFolder_).filePath(kCacheFile), mounts);
    watched_->setReady(state_ == LibraryState::Ready);
    const QString wanted = importSettings_.watched;
    if (wanted == watched_->folder())
        return;
    if (wanted.isEmpty()) {
        watched_->setFolder(QString());
        return;
    }
    // Section 10: a folder that cannot be used any more (the library moved onto it, for
    // example) is not looked at; a folder gone is only waited for.
    import::WatchedContext context;
    context.dataFolder = dataFolder_;
    context.root = state_ == LibraryState::Ready ? folder_ : QString();
    context.ipodMounts = mounts;
    context.homeFolder = homeFolder_;
    const import::WatchedRefusal refusal = import::checkWatchedFolder(context, wanted);
    if (refusal == import::WatchedRefusal::None || refusal == import::WatchedRefusal::Missing)
        watched_->setFolder(wanted);
    else
        log(journal::Level::Warning,
            QStringLiteral("watched folder refused: ") + import::watchedRefusalName(refusal));
}

void LibraryController::refreshCounts()
{
    int music = 0;
    int inbox = 0;
    if (state_ == LibraryState::Ready) {
        LibraryCache cache;
        if (cache.openReader(QDir(dataFolder_).filePath(kCacheFile))) {
            music = cache.trackCount({QStringLiteral("music"), QStringLiteral("podcasts"),
                                      QStringLiteral("audiobooks")});
            inbox = cache.trackCount({QStringLiteral("inbox")});
        }
    }
    if (music != musicCount_ || inbox != inboxCount_) {
        musicCount_ = music;
        inboxCount_ = inbox;
        emit countsChanged();
    }
}

void LibraryController::setStatus(const ScanStatus &status)
{
    status_ = status;
    emit statusChanged();
}

ChooseResult LibraryController::chooseFolder(const QString &path, bool confirmed)
{
    FolderContext context;
    context.dataFolder = dataFolder_;
    context.homeFolder = homeFolder_;
    if (ipodMounts_)
        context.ipodMounts = ipodMounts_();

    // The worker keeps the cache of the old root open: it is stopped only once the folder is
    // accepted, and the checks themselves touch nothing.
    const FolderCheck check = library::checkFolder(context, path);
    if (check.verdict == FolderVerdict::Refused ||
        (check.verdict == FolderVerdict::NeedsConfirmation && !confirmed)) {
        ChooseResult result;
        result.check = check;
        return result;
    }

    stopWorker();
    const ChooseResult result = library::chooseFolder(context, path, confirmed);
    refreshState();
    lastScan_ = ScanStatus();
    setStatus(ScanStatus());
    if (!folder_.isEmpty()) {
        startWorker();
        if (result.applied && state_ == LibraryState::Ready)
            worker_->requestScan(scanReasonName(ScanReason::Folder));
    }
    refreshCounts();
    emit stateChanged();
    return result;
}

void LibraryController::retry()
{
    if (watcher_)
        watcher_->trigger(ScanReason::Request);
    refreshState();
}

void LibraryController::rescan()
{
    if (watcher_)
        watcher_->trigger(ScanReason::Request);
}

void LibraryController::windowActivated()
{
    if (watcher_)
        watcher_->windowActivated();
    watched_->windowActivated();
}

void LibraryController::stopScan()
{
    if (importJob_->isBusy()) {
        importJob_->stop();
        return;
    }
    if (worker_)
        worker_->stopScan();
}

void LibraryController::readSettingsAgain()
{
    refreshState();
}

void LibraryController::showJob(const QString &name, int done, int total)
{
    ScanStatus status;
    status.state = ScanState::Job;
    status.job = name;
    status.done = done;
    status.total = total;
    setStatus(status);
}

void LibraryController::clearJob()
{
    if (status_.state == ScanState::Job)
        setStatus(lastScan_);
}

void LibraryController::setImportMode(import::ImportMode mode)
{
    if (importSettings_.mode == mode)
        return;
    importSettings_.mode = mode;
    import::saveImportSettings(dataFolder_, importSettings_);
    emit importSettingsChanged();
}

import::WatchedRefusal LibraryController::setWatchedFolder(const QString &path)
{
    import::WatchedContext context;
    context.dataFolder = dataFolder_;
    context.root = state_ == LibraryState::Ready ? folder_ : QString();
    if (ipodMounts_)
        context.ipodMounts = ipodMounts_();
    context.homeFolder = homeFolder_;
    const import::WatchedRefusal refusal = import::checkWatchedFolder(context, path);
    if (refusal != import::WatchedRefusal::None) {
        log(journal::Level::Warning,
            QStringLiteral("watched folder refused: ") + import::watchedRefusalName(refusal));
        return refusal;
    }
    importSettings_.watched = QDir::cleanPath(path);
    import::saveImportSettings(dataFolder_, importSettings_);
    watched_->setFolder(importSettings_.watched);
    log(journal::Level::Info, QStringLiteral("watched folder set"));
    emit importSettingsChanged();
    watched_->trigger(import::WatchReason::Set);
    return refusal;
}

void LibraryController::clearWatchedFolder()
{
    if (importSettings_.watched.isEmpty())
        return;
    importSettings_.watched.clear();
    import::saveImportSettings(dataFolder_, importSettings_);
    watched_->setFolder(QString());
    log(journal::Level::Info, QStringLiteral("watched folder cleared"));
    emit importSettingsChanged();
}

void LibraryController::checkWatchedNow()
{
    watched_->trigger(import::WatchReason::Request);
}

void LibraryController::startImport(const QStringList &sources, import::ImportOrigin origin)
{
    if (state_ != LibraryState::Ready || sources.isEmpty())
        return;
    import::ImportRequest request;
    request.sources = sources;
    request.origin = origin;
    request.mode = importSettings_.mode;
    request.root = folder_;
    request.cacheFile = QDir(dataFolder_).filePath(kCacheFile);
    if (ipodMounts_)
        request.ipodMounts = ipodMounts_();
    importJob_->start(request);
}

// Import section 17.2, the progress in the status of the sidebar.
void LibraryController::onImportProgress(const QString &phase, int done, int total)
{
    ScanStatus status;
    status.state = ScanState::Job;
    status.stoppable = true;
    const bool watched = importOrigin_ == import::ImportOrigin::Watched;
    if (phase == QLatin1String("sorting")) {
        status.job = ltr("Sorting");
    } else if (phase == QLatin1String("walking") || total == 0) {
        status.job =
            watched ? ltr("Importing from %1").arg(QFileInfo(importSettings_.watched).fileName())
                    : ltr("Looking at what you dropped");
        status.detail = ltr("%1 found").arg(done);
    } else {
        status.job =
            watched ? ltr("Importing from %1").arg(QFileInfo(importSettings_.watched).fileName())
                    : ltr("Importing");
        status.done = done;
        status.total = total;
    }
    setStatus(status);
}

void LibraryController::onImportFinished(const import::ImportReport &report)
{
    lastReport_ = report;
    watched_->setBusy(false);
    if (status_.state == ScanState::Job)
        setStatus(lastScan_);
    refreshCounts();
    emit tracksChanged();
    emit importFinished(report, importOrigin_);
    // The zips of CSV files go with the list files: the page reads their `.csv` entries.
    QStringList lists = report.listFiles;
    for (const import::ListArchive &archive : report.listArchives)
        lists << archive.path;
    if (!lists.isEmpty())
        emit listsDropped(lists);
    if (!report.playlistFiles.isEmpty())
        emit playlistsDropped(report.playlistFiles);
}

void LibraryController::shutdown()
{
    importJob_->stop();
    if (worker_)
        worker_->shutdown();
}

} // namespace tacetos
