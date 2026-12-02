// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "library/librarycontroller.h"

#include "cache.h"
#include "journalbridge.h"

#include <QCoreApplication>
#include <QDir>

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

LibraryController::LibraryController(const QString &dataFolder, QObject *parent)
    : QObject(parent), dataFolder_(dataFolder)
{
}

LibraryController::~LibraryController()
{
    stopWorker();
}

void LibraryController::start()
{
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
    // The state was said before this worker existed: the pages bind the worker they listen to
    // when the state is said, so it is said again.
    emit stateChanged();
}

void LibraryController::stopWorker()
{
    // The watcher goes first: it only asks the worker for scans.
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
    if (changed)
        emit stateChanged();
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
}

void LibraryController::stopScan()
{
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

void LibraryController::shutdown()
{
    if (worker_)
        worker_->shutdown();
}

} // namespace tacetos
