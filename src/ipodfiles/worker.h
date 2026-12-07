// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "../sync/runner.h"
#include "filesconstants.h"
#include "operation.h"

#include <QList>
#include <QMetaType>
#include <QObject>
#include <QString>
#include <atomic>
#include <functional>
#include <journal.h>
#include <libraryconstants.h>

// The run of a checked operation (docs/specs/ipod-files.md section 6.9), in a thread of its own.

class QThread;

namespace tacetos::ipodfiles {

// What the worker asks of the volume, as for a sync.
using FilesTarget = sync::SyncTarget;

struct FilesProgress
{
    OperationKind kind = OperationKind::NewFolder;
    // Files for a copy, entries for the rest.
    int done = 0;
    int total = 0;
    qint64 bytesDone = 0;
    qint64 bytesTotal = 0;
};

struct FilesResult
{
    OperationKind kind = OperationKind::NewFolder;
    // Never `Refused`.
    sync::SyncOutcome outcome = sync::SyncOutcome::Done;
    int done = 0; // files copied, entries moved or removed, folders made
    int failed = 0;
    int skipped = 0;
    qint64 bytesWritten = 0;
    qint64 elapsedMs = 0;
    // The step is also `mkdir`.
    QList<sync::FailedFile> failures;
};

// For the tests only.
struct FilesHooks
{
    std::function<qint64()> clock;
    int progressAfterMs = kProgressAfterMs;
    int progressIntervalMs = library::kProgressIntervalMs;
    qint64 chunk = sync::kCopyChunk;
    // Called before each write of a chunk with its number in the run (from 1).
    std::function<QString(int)> failWrite;
};

struct FilesRequest
{
    QString mountPoint;
    OperationCheck check; // of `checkOperation`, not refused
    // The library side of the change, for the journal: `none`, `files` or `artist`.
    QString library = QStringLiteral("none");
    FilesTarget target;
    FilesHooks hooks;
};

class FilesWorker : public QObject
{
    Q_OBJECT

public:
    explicit FilesWorker(QObject *parent = nullptr);
    // Stops what runs and waits for the thread.
    ~FilesWorker() override;

    // False when one runs already, or when the check is a refusal.
    bool start(const FilesRequest &request);
    // From any thread.
    void stop();
    bool isRunning() const;
    void wait();

signals:
    void filesProgress(tacetos::ipodfiles::FilesProgress progress);
    void filesFinished(tacetos::ipodfiles::FilesResult result);
    // One line for the journal, domain `files` (section 11).
    void logLine(tacetos::journal::Level level, const QString &text);

private:
    void join();

    QThread *m_thread = nullptr;
    std::atomic<bool> m_stop{false};
    std::atomic<bool> m_running{false};
};

// Sends the `logLine` signals to the journal, in the domain `files` with the port of the iPod.
void connectToJournal(FilesWorker *worker, journal::Journal *journal, const QString &port);

} // namespace tacetos::ipodfiles

Q_DECLARE_METATYPE(tacetos::ipodfiles::FilesProgress)
Q_DECLARE_METATYPE(tacetos::ipodfiles::FilesResult)
