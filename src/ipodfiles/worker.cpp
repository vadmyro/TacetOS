// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "worker.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>
#include <QThread>
#include <filecopy.h>

namespace tacetos::ipodfiles {

using journal::Level;
using sync::SyncOutcome;

namespace {

class Run
{
public:
    Run(FilesWorker *worker, const FilesRequest &request, const std::atomic<bool> &stop)
        : m_worker(worker), m_request(request), m_stop(stop)
    {
        m_elapsed.start();
    }

    FilesResult run()
    {
        const OperationCheck &check = m_request.check;
        m_result.kind = check.kind;
        m_result.skipped = static_cast<int>(check.skipped.size());
        m_started = now();
        log(Level::Info, QStringLiteral("%1: %2 entries, %3 files, %4 bytes, library %5")
                             .arg(operationKindName(check.kind))
                             .arg(check.entries)
                             .arg(check.files)
                             .arg(check.bytes)
                             .arg(m_request.library));
        m_progress.kind = check.kind;
        const bool copy = check.kind == OperationKind::CopyIn;
        m_progress.total = static_cast<int>(
            check.moves.size() + check.plan.copies.size() + check.plan.replaces.size() +
            (copy ? 0
                  : check.plan.folders.size() + check.removeFiles.size() +
                        check.removeFolders.size()));
        m_progress.bytesTotal = copy ? check.bytes : 0;
        m_result.outcome = steps();
        if (m_result.outcome == SyncOutcome::Done && m_result.failed > 0)
            m_result.outcome = SyncOutcome::DoneWithErrors;
        m_result.elapsedMs = now() - m_started;
        writeEndLines();
        return m_result;
    }

private:
    SyncOutcome steps()
    {
        const OperationCheck &check = m_request.check;
        for (const FilesMove &move : check.moves) {
            const SyncOutcome out = entry(move.from, [&](sync::CopyFailure &fail) {
                return renameEntry(move.from, move.to, fail);
            });
            if (out != SyncOutcome::Done)
                return out;
        }
        for (const QString &path : check.removeFiles) {
            const SyncOutcome out = entry(path, [&](sync::CopyFailure &fail) {
                QFile file(abs(path));
                if (file.remove())
                    return sync::CopyEnd::Ok;
                fail = {QStringLiteral("remove"), file.errorString()};
                return sync::CopyEnd::Failed;
            });
            if (out != SyncOutcome::Done)
                return out;
        }
        for (const QString &path : check.removeFolders) {
            const SyncOutcome out = entry(path, [&](sync::CopyFailure &fail) {
                if (QDir().rmdir(abs(path)))
                    return sync::CopyEnd::Ok;
                fail = {QStringLiteral("remove"), QStringLiteral("cannot remove the folder")};
                return sync::CopyEnd::Failed;
            });
            if (out != SyncOutcome::Done)
                return out;
        }
        // The folders of a copy are not counted in its progress.
        const bool counted = check.kind != OperationKind::CopyIn;
        for (const QString &path : check.plan.folders) {
            const SyncOutcome out = entry(
                path,
                [&](sync::CopyFailure &fail) {
                    if (QDir().mkdir(abs(path)))
                        return sync::CopyEnd::Ok;
                    fail = {QStringLiteral("mkdir"), QStringLiteral("cannot create the folder")};
                    return sync::CopyEnd::Failed;
                },
                counted);
            if (out != SyncOutcome::Done)
                return out;
        }
        for (const QList<sync::PlannedFile> *list : {&check.plan.copies, &check.plan.replaces}) {
            for (const sync::PlannedFile &file : *list) {
                const SyncOutcome out =
                    entry(file.path, [&](sync::CopyFailure &fail) { return copy(file, fail); });
                if (out != SyncOutcome::Done)
                    return out;
            }
        }
        return SyncOutcome::Done;
    }

    // One entry: the stop, the iPod and the failures are looked at around it.
    template <typename Action>
    SyncOutcome entry(const QString &path, Action action, bool counted = true)
    {
        if (m_stop)
            return SyncOutcome::Stopped;
        if (!thereNow())
            return SyncOutcome::DeviceGone;
        sync::CopyFailure fail;
        switch (action(fail)) {
        case sync::CopyEnd::Ok:
            m_streak = 0;
            if (counted)
                ++m_result.done;
            break;
        case sync::CopyEnd::Stopped:
            return SyncOutcome::Stopped;
        case sync::CopyEnd::Failed:
            if (!thereNow())
                return SyncOutcome::DeviceGone;
            ++m_result.failed;
            ++m_streak;
            m_result.failures.append({path, fail.step, fail.error});
            if (m_result.failed <= kLogFailures)
                log(Level::Error, QStringLiteral("failed: %1, %2").arg(fail.step, fail.error));
            if (fail.step == QLatin1String("write") && freeBytes() < m_request.hooks.chunk)
                return SyncOutcome::Full;
            if (m_streak >= sync::kFailStreak)
                return SyncOutcome::TooManyErrors;
            break;
        }
        if (counted)
            ++m_progress.done;
        sendProgress();
        return SyncOutcome::Done;
    }

    // A change of letter case goes through `<name>.tacetos-case` (sync.md section 4.4).
    sync::CopyEnd renameEntry(const QString &from, const QString &to, sync::CopyFailure &fail)
    {
        QDir dir;
        const bool caseOnly = from.compare(to, Qt::CaseInsensitive) == 0;
        QString source = abs(from);
        if (caseOnly) {
            const QString between = abs(to) + QString(sync::kCaseSuffix);
            if (!dir.rename(source, between)) {
                fail = {QStringLiteral("rename"), QStringLiteral("cannot rename")};
                return sync::CopyEnd::Failed;
            }
            source = between;
        }
        // The system would silently replace a file that came since the check.
        const QFileInfo target(abs(to));
        if ((!caseOnly && target.exists()) || !dir.rename(source, abs(to))) {
            fail = {QStringLiteral("rename"), QStringLiteral("cannot rename")};
            return sync::CopyEnd::Failed;
        }
        return sync::CopyEnd::Ok;
    }

    sync::CopyEnd copy(const sync::PlannedFile &file, sync::CopyFailure &fail)
    {
        sync::FileCopy one;
        one.source = file.sourcePath;
        one.target = abs(file.path);
        if (!file.oldPath.isEmpty())
            one.replaced = abs(file.oldPath);
        one.chunk = m_request.hooks.chunk;
        one.stop = &m_stop;
        one.failWrite = [this] {
            return m_request.hooks.failWrite ? m_request.hooks.failWrite(++m_writes) : QString();
        };
        one.stillThere = [this] { return thereNow(); };
        one.written = [this](qint64 bytes) {
            m_result.bytesWritten += bytes;
            m_progress.bytesDone = m_result.bytesWritten;
            sendProgress();
        };
        return sync::copyFile(one, fail);
    }

    // Section 6.9 point 3: nothing at first, then at most once per interval.
    void sendProgress()
    {
        const qint64 time = now();
        if (time - m_started < m_request.hooks.progressAfterMs)
            return;
        if (m_sent >= 0 && time - m_sent < m_request.hooks.progressIntervalMs)
            return;
        m_sent = time;
        emit m_worker->filesProgress(m_progress);
    }

    void writeEndLines()
    {
        if (m_result.failed > kLogFailures)
            log(Level::Error,
                QStringLiteral("%1 more failures").arg(m_result.failed - kLogFailures));
        const bool done = m_result.outcome == SyncOutcome::Done;
        const QString counts = QStringLiteral("%1 done, %2 failed, %3 skipped, %4 bytes, %5 ms")
                                   .arg(m_result.done)
                                   .arg(m_result.failed)
                                   .arg(m_result.skipped)
                                   .arg(m_result.bytesWritten)
                                   .arg(m_result.elapsedMs);
        log(done ? Level::Info : Level::Warning,
            QStringLiteral("%1 %2: %3")
                .arg(operationKindName(m_result.kind), sync::syncOutcomeName(m_result.outcome),
                     counts));
    }

    qint64 now() const
    {
        return m_request.hooks.clock ? m_request.hooks.clock() : m_elapsed.elapsed();
    }

    QString abs(const QString &relative) const
    {
        return QDir(m_request.mountPoint).filePath(relative);
    }

    bool thereNow() const
    {
        if (m_request.target.stillThere && !m_request.target.stillThere())
            return false;
        return QFileInfo(m_request.mountPoint).isDir();
    }

    qint64 freeBytes() const
    {
        return m_request.target.freeBytes ? m_request.target.freeBytes()
                                          : QStorageInfo(m_request.mountPoint).bytesAvailable();
    }

    void log(Level level, const QString &line) { emit m_worker->logLine(level, line); }

    FilesWorker *m_worker;
    const FilesRequest &m_request;
    const std::atomic<bool> &m_stop;
    QElapsedTimer m_elapsed;
    FilesProgress m_progress;
    FilesResult m_result;
    qint64 m_started = 0;
    qint64 m_sent = -1;
    int m_writes = 0;
    int m_streak = 0;
};

} // namespace

FilesWorker::FilesWorker(QObject *parent) : QObject(parent)
{
    qRegisterMetaType<FilesProgress>();
    qRegisterMetaType<FilesResult>();
    qRegisterMetaType<journal::Level>("tacetos::journal::Level");
}

FilesWorker::~FilesWorker()
{
    stop();
    join();
}

bool FilesWorker::start(const FilesRequest &request)
{
    if (m_running || !request.check.ok())
        return false;
    join();
    m_stop = false;
    m_running = true;
    m_thread = QThread::create([this, request] {
        const FilesResult result = Run(this, request, m_stop).run();
        m_running = false;
        emit filesFinished(result);
    });
    m_thread->start();
    return true;
}

void FilesWorker::stop()
{
    m_stop = true;
}

bool FilesWorker::isRunning() const
{
    return m_running;
}

void FilesWorker::wait()
{
    if (m_thread)
        m_thread->wait();
}

void FilesWorker::join()
{
    wait();
    delete m_thread;
    m_thread = nullptr;
}

void connectToJournal(FilesWorker *worker, journal::Journal *journal, const QString &port)
{
    QObject::connect(worker, &FilesWorker::logLine, journal,
                     [journal, port](journal::Level level, const QString &line) {
                         journal->add(level, journal::Domain::Files, port, line);
                     });
}

} // namespace tacetos::ipodfiles
