// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "convertrule.h"
#include "importsettings.h"
#include "importsources.h"
#include "journallevel.h"
#include "sorting.h"

#include <QList>
#include <QMetaType>
#include <QObject>
#include <QString>
#include <QStringList>
#include <atomic>
#include <functional>
#include <memory>

class QThread;

namespace tacetos::journal {
class Journal;
}

namespace tacetos::library {
class LibraryWorker;
}

// The run of an import (docs/specs/import.md sections 4 to 9): the files of the plan copied,
// moved or unpacked into the inbox, then sorted by the worker of the library.
namespace tacetos::import {

struct ImportRequest
{
    QStringList sources; // absolute; the watched folder alone for `Watched`
    ImportOrigin origin = ImportOrigin::Drop;
    ImportMode mode = ImportMode::Copy; // the watched folder always moves
    QString root;                       // the root of the library
    QString cacheFile;                  // the cache, read for the duplicates of 5.1
    QStringList ipodMounts;
    // The watched folder only: the settle rule of section 10 (see `ImportContext`).
    std::function<bool(const QFileInfo &)> settled;

    // The mode the run uses: `Move` for the watched folder.
    ImportMode effectiveMode() const
    {
        return origin == ImportOrigin::Watched ? ImportMode::Move : mode;
    }
};

// A duplicate of the same content (5.1).
struct ImportDuplicate
{
    QString source;   // the absolute path, or `<zip>/<entry>` for an entry of a zip
    QString existing; // the track of the library with the same bytes, relative to the root
};

struct ImportFailure
{
    QString path; // as `ImportDuplicate::source`
    QString error;
};

// Section 9.
struct ImportReport
{
    QString refusal;      // empty, `root-missing`, `inside-library` or `no-space`
    qint64 needed = 0;    // `no-space`: the bytes to write, margin included
    qint64 available = 0; // `no-space`: the free bytes
    bool stopped = false;
    QString stopReason; // `stop`, `disk-full` or `root-missing`

    int imported = 0;
    int toSort = 0;
    int duplicates = 0;
    int toConvert = 0;
    int skipped = 0;
    int failed = 0;
    int notRemoved = 0;
    int lists = 0;
    int playlists = 0;
    int waiting = 0; // files the watched folder left for later (not in the summary)
    qint64 elapsedMs = 0;

    QList<ImportDuplicate> duplicateFiles;        // 5.1
    QList<library::SortDuplicate> sortDuplicates; // 5.2
    QList<ImportFailure> failedFiles;
    QList<SkippedArchive> skippedArchives;
    QStringList notRemovedFiles;

    // Handed on (section 7.2 step 5).
    QStringList listFiles;
    QList<ListArchive> listArchives;
    QStringList playlistFiles;

    // The audio files written in the inbox, relative to the root: the paths of the sort.
    QStringList written;
    // False when the sort must not run (a refusal, or the root gone during the run).
    bool sortAllowed = true;
    // The files the run took from the sources (written, duplicates and failed): 0 means
    // "Nothing to import here."
    int taken = 0;

    bool refused() const { return !refusal.isEmpty(); }
};

struct ImportHooks
{
    // Asked between two files and two blocks of a copy.
    std::function<bool()> stop;
    // After each file taken, with the number done and the number to do.
    std::function<void(int done, int total)> progress;
    // The free bytes of the volume of the root. `QStorageInfo` when empty.
    std::function<qint64(const QString &root)> freeSpace;
    // A move by renaming. `QFile::rename` when empty; false makes the run copy, then delete.
    std::function<bool(const QString &from, const QString &to)> rename;
    // The deletion of a source moved by copy. `QFile::remove` when empty.
    std::function<bool(const QString &path)> remove;
    // A zip moved to the trash. `QFile::moveToTrash` when empty.
    std::function<bool(const QString &path)> trash;
    // Called before each block written to `target` (the final path, relative to the root): a
    // value other than 0 (an `errno`, `ENOSPC` for a full disk) makes that write fail. For
    // the tests.
    std::function<int(const QString &target)> write;
    // What TagLib says of a file, for `toConvert`. `sync::probeFile` when empty.
    std::function<sync::Probe(const QString &absolutePath)> probe;
    // Lines for the journal, domain `library`.
    std::function<void(journal::Level level, const QString &text)> log;
};

// Sections 7.1 and 7.2, steps 1 to 5, and the `toConvert` of section 8. Runs in the calling
// thread. The sort of step 6 is for the caller (`ImportJob`): `written` holds its paths.
ImportReport runImport(const ImportRequest &request, const ImportHooks &hooks = {});

// Section 7.2 step 7: the counts of the sort added to those of the run. `sort` is null when
// the sort did not run (nothing written, or refused before it started): every file written
// is then to sort.
void addSort(ImportReport &report, const library::SortReport *sort);

// Section 19: the line of the end of a run.
QString doneLine(const ImportReport &report);

// Section 9: the lines shown at the end of a run, the parts at 0 left out, each with its own
// text for 1. The first holds "N imported, N to sort, N duplicates" (or "Nothing to import
// here."), after "Import stopped." or "The disk of your library is full." when it stopped.
QStringList summaryLines(const ImportReport &report, bool ffmpegMissing = false);

// Sections 7.2 and 7.4: one run at a time in a thread of its own, the next ones queued; the
// sort of step 6 asked to the worker of the library when there is one.
class ImportJob : public QObject
{
    Q_OBJECT

public:
    explicit ImportJob(QObject *parent = nullptr);
    // Stops the run, drops the queue and waits for the thread.
    ~ImportJob() override;

    // The worker whose `requestSort(paths)` sorts the files written. Without one, the run
    // ends with every file written counted as to sort.
    void setWorker(library::LibraryWorker *worker);

    // For the tests: the hooks of every run (`stop`, `progress` and `log` are the job's).
    void setHooks(const ImportHooks &hooks) { m_hooks = hooks; }

    // Queues a run. It starts at once when none runs.
    void start(const ImportRequest &request);

    // Section 7.4: the running run stops after the block it is writing. The queue stays.
    void stop();

    bool isBusy() const { return m_busy; }
    int queued() const { return int(m_queue.size()); }

signals:
    // `walking` (done: files found, total 0), `importing`, `sorting`.
    void importProgress(const QString &phase, int done, int total);
    void importStarted(tacetos::import::ImportOrigin origin);
    void importFinished(const tacetos::import::ImportReport &report);
    void logLine(tacetos::journal::Level level, const QString &text);

private:
    void next();
    void runDone(const ImportReport &report);
    void finish(ImportReport report, const library::SortReport *sort);

    library::LibraryWorker *m_worker = nullptr;
    ImportHooks m_hooks;
    QList<ImportRequest> m_queue;
    bool m_busy = false;
    std::shared_ptr<std::atomic_bool> m_stop;
    QThread *m_thread = nullptr;
    qint64 m_startedAt = 0;

    // The sort being waited for.
    quint64 m_sortId = 0;
    ImportReport m_pending;
    bool m_haveSortReport = false;
    library::SortReport m_sortReport;
};

// The lines of `logLine`, in the domain `library`.
void connectToJournal(ImportJob *job, journal::Journal *journal);

} // namespace tacetos::import

Q_DECLARE_METATYPE(tacetos::import::ImportRequest)
Q_DECLARE_METATYPE(tacetos::import::ImportReport)
Q_DECLARE_METATYPE(tacetos::import::ImportOrigin)
