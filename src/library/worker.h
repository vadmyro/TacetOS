// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "cache.h"
#include "filechange.h"
#include "journallevel.h"
#include "libraryconstants.h"
#include "placing.h"
#include "rulesjobs.h"
#include "sorting.h"
#include "tagwriter.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>

class QThread;

// The work in the background (docs/specs/library.md section 7): one thread, one cache
// connection that writes, and a queue of jobs.

namespace tacetos::library {

enum class ScanOutcome {
    Done,
    Stopped,
    Failed,
};

// Section 7.3: what `scanFinished` carries.
struct ScanResult
{
    ScanOutcome outcome = ScanOutcome::Done;
    QString error; // for `Failed`: `folder-missing`, `cache` or `walk`
    ScanCounts counts;
    qint64 elapsedMs = 0;
};

// Section 7.2: the two phases of the progress.
enum class ScanPhase {
    Listing,
    Reading,
};

// A short piece of work that runs in the worker thread with the cache that writes and the
// root. A scan being read gives it a turn between two files (section 7.1).
using JobFunction = std::function<void(LibraryCache &cache, const QString &root)>;

struct WorkerOptions
{
    QString root;      // the library folder
    QString cacheFile; // `library/cache.sqlite` in the data folder
    // The clock of the progress and of `elapsedMs`, in milliseconds. A monotonic one when
    // empty. The tests give their own.
    std::function<qint64()> clock;
    int progressIntervalMs = kProgressIntervalMs;
    // The reader of one file (absolute path). `readTrack` when empty. For the tests.
    std::function<TrackInfo(const QString &)> read;
    // Called in the worker thread after each track found by the walk. For the tests.
    std::function<void(int)> found;
};

class LibraryWorker : public QObject
{
    Q_OBJECT

public:
    explicit LibraryWorker(const WorkerOptions &options, QObject *parent = nullptr);
    // Stops what runs, waits for the thread and closes the cache.
    ~LibraryWorker() override;

    // Starts the thread. The requests made before are kept and run now.
    void start();

    // Section 7.1. From any thread. A scan asked while one is queued only changes the reason
    // of the queued one; asked while one runs, it queues one more.
    void requestScan(const QString &reason);

    // Queues a job and returns its number. `jobFinished` follows, with false when the root
    // was missing and the job did not run.
    // `exclusive` jobs never run between two files of a scan: they wait for its end (the sort
    // moves files, which the files of the scan being read must not see).
    quint64 runJob(JobFunction job, bool exclusive = false);

    // Sections 5 and 7.1: a tag write as a job. It runs between two files of a scan, reads
    // the file again and puts its row back in the cache. `tagsWritten` follows, or only
    // `jobFinished` with false when the root was missing. The hooks are for the tests.
    quint64 requestTagWrite(const QString &absolutePath, const TagChanges &changes,
                            const WriteHooks &hooks = {});

    // `library-rules.md` section 11: the sort of the inbox as an exclusive job. `sortFinished`
    // follows, then a scan with the reason `own` when the sort was not refused; only
    // `jobFinished` with false when the root was missing.
    quint64 requestSort();

    // `library-screens.md` section 8.3: the same sort for the inbox tracks of `paths` only
    // (paths relative to the root). The cleanup of the inbox and the skeleton are the same.
    quint64 requestSort(const QStringList &paths);

    // Section 8.1: `planSort` on the inbox as a job that is not exclusive. `planReady`
    // follows (an empty plan when `Library.json` cannot be used), or only `jobFinished` with
    // false when the root was missing.
    quint64 requestPlan();

    // Section 9: the exclusive job that places the tracks of `paths` again. `placingFinished`
    // follows, then a scan with the reason `own` when it was not refused.
    quint64 requestPlacing(const QStringList &paths);

    // Sections 10.1, 10.3 and 10.4: a change of the genres, the languages or the categories
    // as an exclusive job. `rulesChangeFinished` follows, then a scan with the reason `own`
    // after a rename that moved folders; only `jobFinished` with false when the root was
    // missing. `hooks` is for the tests (its `read` and `log` are the worker's when empty).
    quint64 requestRulesChange(const RulesChange &change, const RulesHooks &hooks = {});

    // `ipod-files.md` section 7.6: the change made on the iPod, made in the library as an
    // exclusive job. `fileChangeFinished` follows, then a scan with the reason `own`; only
    // `jobFinished` with false when the root was missing. `hooks` is for the tests.
    quint64 requestFileChange(const LibraryFileChange &change, const FileChangeHooks &hooks = {});

    // `sync.md` section 11: while a sync runs, the jobs that move or remove files (the sort, the
    // placing and the rules changes that write) are refused with `sync-running`. From any
    // thread. Scans and tag writes go on.
    void setSyncRunning(bool running) { m_syncRunning = running; }
    bool syncRunning() const { return m_syncRunning; }

    // Section 7.3. From any thread. The running scan ends with `Stopped` after the file it is
    // reading, and the scans still queued are dropped.
    void stopScan();

    // Stops, drops the queue, waits for the thread. Called by the destructor too.
    void shutdown();

signals:
    void scanStarted(const QString &reason);
    void scanProgress(tacetos::library::ScanPhase phase, int done, int total);
    void scanFinished(const tacetos::library::ScanResult &result);
    void jobFinished(quint64 id, bool ran);
    // The end of a tag write, with the absolute path it was asked for. The row of the cache
    // is already up to date when the write was `ok`.
    void tagsWritten(const QString &absolutePath, const tacetos::library::WriteResult &result);
    // The end of a sort, with what it did (`SortReport`). No file name goes to the journal.
    void sortFinished(const tacetos::library::SortReport &report);
    // The answer of `requestPlan`.
    void planReady(const tacetos::library::SortPlan &plan);
    // The end of a placing, with what it did (`PlacingReport`). No file name goes to the journal.
    void placingFinished(const tacetos::library::PlacingReport &report);
    // The end of a rules job, with what it did. No name goes to the journal.
    void rulesChangeFinished(const tacetos::library::RulesReport &report);
    // The end of a file change. The iPod side runs only when `report.done()`.
    void fileChangeFinished(const tacetos::library::FileChangeReport &report);
    // The root is missing: the library is `unavailable`. Sent when it becomes so.
    void folderMissing();
    // The root is back after `folderMissing`.
    void folderBack();
    // One line for the journal, domain `library` (section 10).
    void logLine(tacetos::journal::Level level, const QString &text);

private:
    struct Item
    {
        bool scan = false;
        QString reason;
        quint64 id = 0;
        bool exclusive = false;
        JobFunction run;
    };

    quint64 requestSortOf(const std::optional<QStringList> &only);
    void processQueue();
    void wake();
    bool takeJobs(std::deque<Item> &jobs);
    bool checkRoot();
    bool ensureCache();
    void runScan(const QString &reason);
    void runJobItem(const Item &item);
    void runPendingJobs();
    void release();
    qint64 now() const;
    void log(journal::Level level, const QString &text) { emit logLine(level, text); }

    WorkerOptions m_options;
    QThread *m_thread = nullptr;
    QThread *m_owner = nullptr;

    std::mutex m_mutex;
    std::deque<Item> m_queue;
    quint64 m_nextId = 1;
    bool m_started = false;
    std::atomic<bool> m_stop{false};
    std::atomic<bool> m_syncRunning{false};

    // Only used in the worker thread.
    bool m_processing = false;
    bool m_unavailable = false;
    std::unique_ptr<LibraryCache> m_cache;
    qint64 m_lastProgress = 0;
    bool m_progressSent = false;
};

} // namespace tacetos::library

Q_DECLARE_METATYPE(tacetos::library::ScanPhase)
Q_DECLARE_METATYPE(tacetos::library::ScanResult)
Q_DECLARE_METATYPE(tacetos::library::WriteResult)
Q_DECLARE_METATYPE(tacetos::library::SortReport)
Q_DECLARE_METATYPE(tacetos::library::SortPlan)
Q_DECLARE_METATYPE(tacetos::library::PlacingReport)
Q_DECLARE_METATYPE(tacetos::library::RulesReport)
Q_DECLARE_METATYPE(tacetos::library::FileChangeReport)
