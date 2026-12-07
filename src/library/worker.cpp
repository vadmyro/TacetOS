// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "worker.h"

#include "walk.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QMetaObject>
#include <QThread>

namespace tacetos::library {

namespace {

QString countsText(const ScanResult &result)
{
    const ScanCounts &c = result.counts;
    return QStringLiteral("%1 files, %2 added, %3 updated, %4 removed, %5 unreadable, %6 ms")
        .arg(c.listed)
        .arg(c.added)
        .arg(c.updated)
        .arg(c.removed)
        .arg(c.unreadable)
        .arg(result.elapsedMs);
}

} // namespace

LibraryWorker::LibraryWorker(const WorkerOptions &options, QObject *parent)
    : QObject(parent), m_options(options), m_owner(QThread::currentThread())
{
    qRegisterMetaType<ScanPhase>();
    qRegisterMetaType<ScanResult>();
    qRegisterMetaType<WriteResult>();
    qRegisterMetaType<SortReport>();
    qRegisterMetaType<SortPlan>();
    qRegisterMetaType<PlacingReport>();
    qRegisterMetaType<RulesReport>();
    qRegisterMetaType<FileChangeReport>();
    qRegisterMetaType<journal::Level>();
    if (!m_options.clock) {
        auto timer = std::make_shared<QElapsedTimer>();
        timer->start();
        m_options.clock = [timer] { return timer->elapsed(); };
    }
}

LibraryWorker::~LibraryWorker()
{
    shutdown();
}

qint64 LibraryWorker::now() const
{
    return m_options.clock();
}

void LibraryWorker::start()
{
    if (m_thread)
        return;
    m_thread = new QThread;
    moveToThread(m_thread);
    m_thread->start();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_started = true;
    }
    wake();
}

void LibraryWorker::wake()
{
    QMetaObject::invokeMethod(this, [this] { processQueue(); }, Qt::QueuedConnection);
}

void LibraryWorker::requestScan(const QString &reason)
{
    bool started = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        bool queued = false;
        for (Item &item : m_queue) {
            if (item.scan) {
                item.reason = reason;
                queued = true;
                break;
            }
        }
        if (!queued) {
            Item item;
            item.scan = true;
            item.reason = reason;
            m_queue.push_back(item);
        }
        started = m_started;
    }
    if (started)
        wake();
}

quint64 LibraryWorker::runJob(JobFunction job, bool exclusive)
{
    quint64 id = 0;
    bool started = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        Item item;
        item.id = id = m_nextId++;
        item.exclusive = exclusive;
        item.run = std::move(job);
        m_queue.push_back(std::move(item));
        started = m_started;
    }
    if (started)
        wake();
    return id;
}

quint64 LibraryWorker::requestTagWrite(const QString &absolutePath, const TagChanges &changes,
                                       const WriteHooks &hooks)
{
    const QStringList fields = changes.fieldNames();
    return runJob([this, absolutePath, changes, hooks, fields](LibraryCache &cache,
                                                               const QString &root) {
        const WriteResult result = tacetos::library::writeTags(root, absolutePath, changes, hooks);
        if (!result.ok()) {
            log(journal::Level::Error,
                QStringLiteral("tag write failed: %1, %2, %3")
                    .arg(result.format, outcomeName(result.outcome),
                         result.error.isEmpty() ? result.field : result.error));
        } else {
            log(journal::Level::Info, QStringLiteral("tags written: %1, %2")
                                          .arg(result.format, fields.join(QLatin1Char(','))));
            // Section 5.3: the row of the track is read again by the same job.
            std::optional<WalkedFile> file = locateTrack(root, absolutePath);
            const TrackInfo info = readTrack(absolutePath);
            if (file) {
                file->size = info.size;
                file->modified = info.modified;
            }
            if (!file || !cache.refreshTrack(*file, info))
                log(journal::Level::Warning, QStringLiteral("tag write: cache row not updated"));
        }
        emit tagsWritten(absolutePath, result);
    });
}

quint64 LibraryWorker::requestSort()
{
    return requestSortOf(std::nullopt);
}

quint64 LibraryWorker::requestSort(const QStringList &paths)
{
    return requestSortOf(paths);
}

quint64 LibraryWorker::requestSortOf(const std::optional<QStringList> &only)
{
    return runJob(
        [this, only](LibraryCache &cache, const QString &root) {
            SortHooks hooks;
            hooks.read = m_options.read;
            hooks.log = [this](bool warning, const QString &text) {
                log(warning ? journal::Level::Warning : journal::Level::Info, text);
            };
            if (m_syncRunning) {
                SortReport refused;
                refused.refusal = QStringLiteral("sync-running");
                log(journal::Level::Warning, QStringLiteral("sort refused: sync-running"));
                emit sortFinished(refused);
                return;
            }
            const SortReport report = runSort(root, cache, hooks, only);
            emit sortFinished(report);
            if (!report.refused())
                requestScan(QStringLiteral("own"));
        },
        true);
}

quint64 LibraryWorker::requestPlan()
{
    return runJob([this](LibraryCache &cache, const QString &root) {
        // A broken `Library.json` gives an empty plan: the sort would be refused anyway.
        const LibrarySettings::LoadResult loaded = LibrarySettings::load(root);
        SortPlan plan;
        if (loaded.status != LibrarySettings::Status::Broken) {
            plan = planSort(root, cache.tracks(areaName(Area::Inbox)), loaded.settings,
                            ArtistTable::load(root));
        }
        emit planReady(plan);
    });
}

quint64 LibraryWorker::requestPlacing(const QStringList &paths)
{
    return runJob(
        [this, paths](LibraryCache &cache, const QString &root) {
            SortHooks hooks;
            hooks.read = m_options.read;
            hooks.log = [this](bool warning, const QString &text) {
                log(warning ? journal::Level::Warning : journal::Level::Info, text);
            };
            if (m_syncRunning) {
                PlacingReport refused;
                refused.refusal = QStringLiteral("sync-running");
                log(journal::Level::Warning, QStringLiteral("placing refused: sync-running"));
                emit placingFinished(refused);
                return;
            }
            const PlacingReport report = runPlacing(root, cache, paths, hooks);
            emit placingFinished(report);
            if (!report.refused())
                requestScan(QStringLiteral("own"));
        },
        true);
}

quint64 LibraryWorker::requestRulesChange(const RulesChange &change, const RulesHooks &hooks)
{
    return runJob(
        [this, change, hooks](LibraryCache &cache, const QString &root) {
            RulesHooks used = hooks;
            if (!used.read)
                used.read = m_options.read;
            if (!used.log) {
                used.log = [this](bool warning, const QString &text) {
                    log(warning ? journal::Level::Warning : journal::Level::Info, text);
                };
            }
            if (m_syncRunning && !change.previewOnly) {
                RulesReport refused;
                refused.kind = change.kind;
                refused.refusal = QStringLiteral("sync-running");
                log(journal::Level::Warning, QStringLiteral("rules change refused: sync-running"));
                emit rulesChangeFinished(refused);
                return;
            }
            const RulesReport report = runRulesChange(root, cache, change, used);
            emit rulesChangeFinished(report);
            // A rename moved folders: the cache is brought up to date by a scan.
            const bool renamed = change.kind == RulesKind::Rename && !change.previewOnly;
            if (renamed && !report.refused())
                requestScan(QStringLiteral("own"));
        },
        true);
}

quint64 LibraryWorker::requestFileChange(const LibraryFileChange &change,
                                         const FileChangeHooks &hooks)
{
    return runJob(
        [this, change, hooks](LibraryCache &cache, const QString &root) {
            if (m_syncRunning) {
                FileChangeReport refused;
                refused.refusal = QStringLiteral("sync-running");
                log(journal::Level::Warning, QStringLiteral("ipod change refused: sync-running"));
                emit fileChangeFinished(refused);
                requestScan(QStringLiteral("own"));
                return;
            }
            FileChangeHooks used = hooks;
            if (!used.placing.read)
                used.placing.read = m_options.read;
            if (!used.placing.log) {
                used.placing.log = [this](bool warning, const QString &text) {
                    log(warning ? journal::Level::Warning : journal::Level::Info, text);
                };
            }
            const FileChangeReport report = runFileChange(root, cache, change, used);
            log(report.done() ? journal::Level::Info : journal::Level::Warning,
                QStringLiteral("ipod change: %1, %2 entries, %3 failed")
                    .arg(change.operation)
                    .arg(report.entries)
                    .arg(report.failed));
            emit fileChangeFinished(report);
            requestScan(QStringLiteral("own"));
        },
        true);
}

void LibraryWorker::stopScan()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    for (auto it = m_queue.begin(); it != m_queue.end();) {
        if (it->scan)
            it = m_queue.erase(it);
        else
            ++it;
    }
    m_stop = true;
}

void LibraryWorker::shutdown()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_queue.clear();
        m_stop = true;
        m_started = false;
    }
    if (!m_thread)
        return;
    // The cache connection belongs to the thread that opened it: it is closed there, and the
    // object goes back to the thread that made it.
    QMetaObject::invokeMethod(this, [this] { release(); }, Qt::BlockingQueuedConnection);
    m_thread->quit();
    m_thread->wait();
    delete m_thread;
    m_thread = nullptr;
}

void LibraryWorker::release()
{
    m_cache.reset();
    moveToThread(m_owner);
}

bool LibraryWorker::takeJobs(std::deque<Item> &jobs)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    for (auto it = m_queue.begin(); it != m_queue.end();) {
        // An exclusive job waits for the end of the scan.
        if (!it->scan && !it->exclusive) {
            jobs.push_back(std::move(*it));
            it = m_queue.erase(it);
        } else {
            ++it;
        }
    }
    return !jobs.empty();
}

void LibraryWorker::processQueue()
{
    if (m_processing)
        return;
    m_processing = true;
    for (;;) {
        Item item;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_queue.empty())
                break;
            item = std::move(m_queue.front());
            m_queue.pop_front();
            // Under the lock, so that a stop asked after this point is not lost.
            if (item.scan)
                m_stop = false;
        }
        if (item.scan)
            runScan(item.reason);
        else
            runJobItem(item);
    }
    m_processing = false;
}

// Section 7.1: the root is checked before each job. A missing one moves the library to
// `unavailable` (once), and its return is noted.
bool LibraryWorker::checkRoot()
{
    const bool present = QFileInfo(m_options.root).isDir();
    if (!present) {
        if (!m_unavailable) {
            m_unavailable = true;
            log(journal::Level::Info, QStringLiteral("folder unavailable: ") + m_options.root);
            emit folderMissing();
        }
        return false;
    }
    if (m_unavailable) {
        m_unavailable = false;
        log(journal::Level::Info, QStringLiteral("folder back: ") + m_options.root);
        emit folderBack();
    }
    return true;
}

bool LibraryWorker::ensureCache()
{
    if (m_cache && m_cache->isOpen())
        return true;
    m_cache = std::make_unique<LibraryCache>();
    const bool opened = m_cache->openWriter(m_options.cacheFile, m_options.root);
    for (const CacheNote &note : m_cache->notes()) {
        log(note.level == CacheNote::Level::Warning ? journal::Level::Warning
                                                    : journal::Level::Info,
            note.text);
    }
    if (!opened) {
        m_cache.reset();
        return false;
    }
    return true;
}

void LibraryWorker::runJobItem(const Item &item)
{
    bool ran = false;
    if (checkRoot() && ensureCache()) {
        item.run(*m_cache, m_options.root);
        ran = true;
    }
    emit jobFinished(item.id, ran);
}

// Between two files of a scan: the jobs asked meanwhile, then the scan goes on.
void LibraryWorker::runPendingJobs()
{
    std::deque<Item> jobs;
    if (!takeJobs(jobs))
        return;
    for (const Item &item : jobs)
        runJobItem(item);
}

void LibraryWorker::runScan(const QString &reason)
{
    const qint64 started = now();
    ScanResult result;
    const auto finish = [&](ScanOutcome outcome, const QString &error) {
        result.outcome = outcome;
        result.error = error;
        result.elapsedMs = now() - started;
        switch (outcome) {
        case ScanOutcome::Done:
            log(journal::Level::Info, QStringLiteral("scan done: ") + countsText(result));
            break;
        case ScanOutcome::Stopped:
            log(journal::Level::Info, QStringLiteral("scan stopped: ") + countsText(result));
            break;
        case ScanOutcome::Failed:
            log(journal::Level::Error, QStringLiteral("scan failed: ") + error);
            break;
        }
        if (result.counts.skippedFolders > 0) {
            log(journal::Level::Warning, QStringLiteral("scan: %1 folders could not be read")
                                             .arg(result.counts.skippedFolders));
        }
        emit scanFinished(result);
    };

    log(journal::Level::Info, QStringLiteral("scan start: reason ") + reason);
    emit scanStarted(reason);
    if (!checkRoot())
        return finish(ScanOutcome::Failed, QStringLiteral("folder-missing"));
    if (!ensureCache())
        return finish(ScanOutcome::Failed, QStringLiteral("cache"));

    m_progressSent = false;
    // At most one signal in `progressIntervalMs`; `force` is the end of a phase.
    const auto progress = [this](ScanPhase phase, int done, int total, bool force) {
        const qint64 time = now();
        if (!force && m_progressSent && time - m_lastProgress < m_options.progressIntervalMs)
            return;
        m_progressSent = true;
        m_lastProgress = time;
        emit scanProgress(phase, done, total);
    };

    bool rootGone = false;
    WalkHooks walkHooks;
    walkHooks.stop = [this, &rootGone] {
        if (m_stop)
            return true;
        if (!QFileInfo(m_options.root).isDir()) {
            rootGone = true;
            return true;
        }
        return false;
    };
    walkHooks.found = [this, &progress](int count) {
        if (m_options.found)
            m_options.found(count);
        progress(ScanPhase::Listing, count, 0, false);
    };
    const WalkResult walk = walkLibrary(m_options.root, walkHooks);
    result.counts.listed = static_cast<int>(walk.files.size());
    result.counts.skippedFolders = walk.skippedFolders();

    // A root that went away during the walk gives a partial list: nothing is deleted.
    if (rootGone || !QFileInfo(m_options.root).isDir()) {
        checkRoot();
        return finish(ScanOutcome::Failed, QStringLiteral("folder-missing"));
    }
    if (!walk.rootReadable)
        return finish(ScanOutcome::Failed, QStringLiteral("walk"));
    if (walk.stopped)
        return finish(ScanOutcome::Stopped, {});
    progress(ScanPhase::Listing, result.counts.listed, 0, true);

    UpdateHooks hooks;
    hooks.read = m_options.read;
    hooks.stop = [this] {
        runPendingJobs();
        return m_stop.load();
    };
    hooks.readProgress = [&progress](int done, int total) {
        progress(ScanPhase::Reading, done, total, done == total);
    };
    const UpdateResult update = m_cache->update(walk, hooks);
    result.counts = update.counts;

    if (update.outcome == UpdateOutcome::Failed)
        return finish(ScanOutcome::Failed, update.error);
    if (update.outcome == UpdateOutcome::Stopped)
        return finish(ScanOutcome::Stopped, {});
    // A root that went away while the files were read is noted for the screens.
    checkRoot();
    finish(ScanOutcome::Done, {});
}

} // namespace tacetos::library
