// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "converter.h"
#include "database.h"
#include "libraryconstants.h"
#include "plan.h"
#include "syncconstants.h"

#include <QList>
#include <QMetaType>
#include <QObject>
#include <QString>
#include <atomic>
#include <functional>
#include <journal.h>
#include <optional>

// The run of a sync (docs/specs/sync.md section 6): the plan made again, the space checked
// again, then the files written to the volume, in a thread of its own.

class QThread;

namespace tacetos::sync {

// Section 6.3.
enum class SyncPhase {
    Planning,
    Converting, // section 17.8: nothing is written on the iPod
    Cleaning,
    Copying,
    Database,
    Eject,
};

// `planning`, `converting`, `cleaning`, `copying`, `database`, `eject`.
QString syncPhaseName(SyncPhase phase);

struct SyncProgress
{
    SyncPhase phase = SyncPhase::Planning;
    int filesDone = 0;
    int filesTotal = 0;
    qint64 bytesDone = 0;
    qint64 bytesTotal = 0;
    // The relative path of the file being sent: for the window only, never for the journal.
    QString current;
};

// Section 6.6.
enum class SyncOutcome {
    Done,
    DoneWithErrors,
    Stopped,
    DeviceGone,
    Full,
    TooManyErrors,
    Refused,
};

// `done`, `done-with-errors`, `stopped`, `device-gone`, `full`, `too-many-errors`, `refused`.
QString syncOutcomeName(SyncOutcome outcome);

// Section 6.5: one file that failed, with its step (`convert`, `read`, `write`, `time`,
// `remove`, `rename`, `size`) and the error of the system.
struct FailedFile
{
    QString path;
    QString step;
    QString error;
};

struct SyncResult
{
    SyncOutcome outcome = SyncOutcome::Done;
    // For `Refused`: `plan-changed`, `no-space`, `library-unavailable`, `ipod-not-ready`.
    QString reason;
    qint64 missing = 0; // `no-space`: the bytes that are missing
    int converted = 0;
    int copied = 0;
    int replaced = 0;
    int renamed = 0;
    int foldersCreated = 0;
    int removed = 0; // files removed by the mirror
    int leftoversRemoved = 0;
    int failed = 0;
    int skipped = 0;
    // The music database step (music-database.md section 11.5).
    DatabaseResult database;
    qint64 bytesWritten = 0;
    qint64 elapsedMs = 0;
    QList<FailedFile> failures;
    // The plan the run was made from: for `plan-changed` it is the new one, which the preview
    // shows again (section 7.3).
    SyncPlan plan;
};

// Section 14: what the worker asks of the volume. Every hook is optional.
struct SyncTarget
{
    // The free space of the volume. The one of the mount point when empty.
    std::function<qint64()> freeBytes;
    // The cluster size of the volume. `QStorageInfo::blockSize`, then `kClusterDefault`, when
    // empty.
    std::function<qint64()> clusterSize;
    // False when the tracker no longer sees the iPod. True when empty.
    std::function<bool()> stillThere;
};

// For the tests only.
struct SyncHooks
{
    // The clock of the progress and of `elapsedMs`, in milliseconds. A monotonic one when empty.
    std::function<qint64()> clock;
    int progressIntervalMs = library::kProgressIntervalMs;
    qint64 chunk = kCopyChunk;
    // Called in the worker thread at the start of each step of section 6.1: `leftovers`,
    // `removals`, `renames`, `folders`, `copies`, `database`.
    std::function<void(const QString &step)> step;
    // The size the cache of converted copies is brought back to.
    qint64 cacheMax = kConvertCacheMax;
    // Called before each write of a chunk with its number in the run (from 1). A text that is
    // not empty makes that write fail with it as the error of the system.
    std::function<QString(int)> failWrite;
};

struct SyncRequest
{
    QString libraryRoot;
    QString mountPoint;
    // The port of the iPod, for the journal.
    QString port;
    bool mirror = false;
    // The playlists of the run (playlists.md section 7.4); none when `playlistStaging` is empty.
    QString cacheFile;
    QString playlistStaging;
    // The conversion (section 17); none when `convertFolder`, the cache, is empty.
    QString convertFolder;
    Converter converter;
    bool saveSpace = false;
    // The music database (music-database.md section 11): nothing is written when
    // `database.firmwareFolder` is empty.
    DatabaseSettings database;
    // The plan the user was shown. When it is set, the run is refused with `plan-changed` if
    // the removals of the new plan are not the same ones (section 7.3).
    std::optional<SyncPlan> shown;
    SyncTarget target;
    SyncHooks hooks;
};

class SyncWorker : public QObject
{
    Q_OBJECT

public:
    explicit SyncWorker(QObject *parent = nullptr);
    // Stops what runs and waits for the thread.
    ~SyncWorker() override;

    // Starts the run in a thread of its own. False when one runs already.
    bool start(const SyncRequest &request);

    // Section 6.4. From any thread: the file being written stops after its chunk, its part
    // file is removed, and the run ends `stopped`.
    void stop();

    bool isRunning() const;
    // Waits for the thread to end (the signals of the end are sent before).
    void wait();

signals:
    void syncProgress(tacetos::sync::SyncProgress progress);
    void syncFinished(tacetos::sync::SyncResult result);
    // One line for the journal, domain `sync` (section 13).
    void logLine(tacetos::journal::Level level, const QString &text);

private:
    void join();

    QThread *m_thread = nullptr;
    std::atomic<bool> m_stop{false};
    std::atomic<bool> m_running{false};
};

// Sends the `logLine` signals to the journal, in the domain `sync` with the port of the iPod.
// The lines come across threads by queued signals.
void connectToJournal(SyncWorker *worker, journal::Journal *journal, const QString &port);

} // namespace tacetos::sync

Q_DECLARE_METATYPE(tacetos::sync::SyncProgress)
Q_DECLARE_METATYPE(tacetos::sync::SyncResult)
