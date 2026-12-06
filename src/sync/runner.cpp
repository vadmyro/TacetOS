// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "runner.h"

#include "listing.h"
#include "sources.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QStorageInfo>
#include <QThread>
#include <algorithm>
#include <memory>
#include <vector>

namespace tacetos::sync {

namespace {

using journal::Level;

bool registerTypes()
{
    qRegisterMetaType<SyncProgress>();
    qRegisterMetaType<SyncResult>();
    return true;
}

// How a copy of one file ended.
enum class FileEnd {
    Ok,
    Failed,
    Stopped,
};

struct Failure
{
    QString step;
    QString error;
};

class Run
{
public:
    Run(SyncWorker &worker, const SyncRequest &request, const std::atomic<bool> &stop)
        : m_worker(worker), m_request(request), m_stop(stop)
    {
        if (m_request.hooks.clock)
            m_clock = m_request.hooks.clock;
        else {
            m_timer.start();
            m_clock = [this] { return m_timer.elapsed(); };
        }
        m_chunk = qMax<qint64>(1, m_request.hooks.chunk);
    }

    SyncResult execute()
    {
        m_start = m_clock();
        SyncResult result = run();
        result.elapsedMs = m_clock() - m_start;
        result.failed = m_failed;
        result.failures = m_failures;
        result.bytesWritten = m_bytesDone;
        result.converted = m_converted;
        result.copied = m_copied;
        result.replaced = m_replaced;
        result.renamed = m_renamed;
        result.foldersCreated = m_foldersCreated;
        result.removed = m_removed;
        result.leftoversRemoved = m_leftoversRemoved;
        result.skipped = m_plan.skipped.size();
        result.database = m_database;
        result.plan = m_plan;
        writeEndLines(result);
        return result;
    }

private:
    SyncResult refuse(const QString &reason, qint64 missing = 0)
    {
        SyncResult result;
        result.outcome = SyncOutcome::Refused;
        result.reason = reason;
        result.missing = missing;
        log(Level::Warning,
            missing > 0 ? QStringLiteral("plan refused: %1 %2 bytes").arg(reason).arg(missing)
                        : QStringLiteral("plan refused: %1").arg(reason));
        return result;
    }

    SyncResult run()
    {
        if (!thereNow())
            return refuse(QStringLiteral("ipod-not-ready"));
        SyncListing library = listLibrary(m_request.libraryRoot);
        if (!library.readable)
            return refuse(QStringLiteral("library-unavailable"));
        if (!m_request.convertFolder.isEmpty()) {
            m_cache = std::make_unique<ConvertCache>(m_request.convertFolder);
            m_cache->load();
            m_liveKeys = applyConversion(library, m_request.libraryRoot, *m_cache,
                                         {m_request.saveSpace, m_request.converter.found()});
        }
        const SyncListing ipod = listIpod(m_request.mountPoint);
        if (!ipod.readable)
            return refuse(QStringLiteral("ipod-not-ready"));
        m_plan = planWithPlaylists(
            library, ipod, m_request.mirror,
            {m_request.libraryRoot, m_request.cacheFile, m_request.playlistStaging});
        if (!m_plan.playlistsError.isEmpty())
            return refuse(QStringLiteral("playlists-failed"));
        m_library = library;
        // Music database, section 11.1: nothing else to do, but the database is not the one
        // the files give.
        if (m_plan.isEmpty() && !m_request.database.firmwareFolder.isEmpty()) {
            const DatabaseBuild build = buildForIpod(m_library, ipod, m_request.mountPoint,
                                                     m_request.libraryRoot, m_request.database);
            m_plan.database = databaseNeedsUpdate(build);
        }
        log(Level::Info, planLogText(m_plan, m_request.mirror));
        const QString skipped = skippedLogText(m_plan);
        if (!skipped.isEmpty())
            log(Level::Warning, skipped);
        const QString playlists = playlistsLogText(m_plan);
        if (!playlists.isEmpty())
            log(Level::Info, playlists);
        const QString conversion = convertLogText(m_plan);
        if (!conversion.isEmpty())
            log(Level::Info, conversion);

        // Section 7.3: nothing is removed that was not shown.
        if (m_request.shown && !sameRemovals(*m_request.shown, m_plan))
            return refuse(QStringLiteral("plan-changed"));
        // Section 5: the space is checked again.
        const SpaceCheck space = checkSpace(m_plan, freeBytes(), clusterSize());
        if (!space.fits)
            return refuse(QStringLiteral("no-space"), space.missing);
        m_progress.phase = SyncPhase::Planning;
        sendProgress(true);

        log(Level::Info, QStringLiteral("sync start"));
        const SyncResult result = write();
        cleanCache();
        return result;
    }

    // Section 6.1 from step 3: the conversions, then what writes on the iPod.
    SyncResult write()
    {
        if (m_plan.toConvert() > 0) {
            const SyncOutcome converted = convertAll();
            if (converted != SyncOutcome::Done)
                return ended(converted);
            // The real sizes are known now.
            const SpaceCheck again = checkSpace(m_plan, freeBytes(), clusterSize());
            if (!again.fits)
                return refuse(QStringLiteral("no-space"), again.missing);
            m_progress = {};
        }
        m_cleanTotal = m_plan.leftovers.size() + m_plan.removals.size() + m_plan.renames.size() +
                       m_plan.folders.size();
        m_progress.filesTotal = m_cleanTotal;
        m_progress.bytesTotal = m_plan.bytesToSend;

        m_progress.phase = SyncPhase::Cleaning;
        const SyncOutcome cleaned = clean();
        if (cleaned != SyncOutcome::Done)
            return ended(cleaned);
        sendProgress(true);

        m_progress.phase = SyncPhase::Copying;
        m_progress.filesDone = 0;
        m_progress.filesTotal = m_plan.copies.size() + m_plan.replaces.size();
        const SyncOutcome copied = copyAll();
        if (copied != SyncOutcome::Done)
            return ended(copied);
        m_progress.current.clear();
        sendProgress(true);

        step(QStringLiteral("database"));
        m_progress.phase = SyncPhase::Database;
        m_progress.filesDone = 0;
        m_progress.filesTotal = 0;
        m_progress.bytesDone = 0;
        m_progress.bytesTotal = 0;
        sendProgress(true);
        const SyncOutcome written = writeMusicDatabase();
        if (written != SyncOutcome::Done)
            return ended(written);
        return ended(m_failed > 0 || m_database.state == DatabaseState::Failed
                         ? SyncOutcome::DoneWithErrors
                         : SyncOutcome::Done);
    }

    // music-database.md section 11: after the copies of a run that ended `done` or
    // `done-with-errors`.
    SyncOutcome writeMusicDatabase()
    {
        if (m_stop)
            return SyncOutcome::Stopped;
        const SyncListing ipod = listIpod(m_request.mountPoint);
        DatabaseBuild build;
        if (!ipod.readable) {
            build.result.state = DatabaseState::Failed;
            build.result.reason = QStringLiteral("read-failed cannot list the iPod");
        } else {
            build = buildForIpod(m_library, ipod, m_request.mountPoint, m_request.libraryRoot,
                                 m_request.database);
        }
        m_database = build.result;
        if (build.built && build.changed) {
            if (m_stop)
                return SyncOutcome::Stopped;
            DatabaseWriteHooks hooks;
            hooks.failWrite = [this] {
                return m_request.hooks.failWrite ? m_request.hooks.failWrite(++m_writes)
                                                 : QString();
            };
            m_database =
                writeDatabase(build, m_request.mountPoint, m_request.database.firmwareFolder,
                              freeBytes(), clusterSize(), hooks);
        }
        for (const DatabaseLine &line : databaseLogLines(build, m_database))
            log(line.warning ? Level::Warning : Level::Info, line.text);
        if (m_database.state == DatabaseState::Failed && !thereNow())
            return SyncOutcome::DeviceGone;
        return SyncOutcome::Done;
    }

    SyncResult ended(SyncOutcome outcome)
    {
        SyncResult result;
        result.outcome = outcome;
        return result;
    }

    // Section 17.8: `kConvertJobs` files at a time, in the order of the paths. The signals and
    // the hooks stay in this thread.
    SyncOutcome convertAll()
    {
        step(QStringLiteral("convert"));
        QList<PlannedFile> todo;
        for (const QList<PlannedFile> &list : {m_plan.copies, m_plan.replaces}) {
            for (const PlannedFile &file : list) {
                if (!file.key.isEmpty() && !file.cached)
                    todo.append(file);
            }
        }
        std::stable_sort(todo.begin(), todo.end(), [](const PlannedFile &a, const PlannedFile &b) {
            return pathLess(a.path, b.path);
        });
        m_progress.phase = SyncPhase::Converting;
        m_progress.filesTotal = todo.size();
        sendProgress(true);

        std::atomic<bool> gone{false};
        QMutex mutex;
        QList<QPair<qsizetype, ConvertResult>> ready;
        std::atomic<qsizetype> next{0};
        ConvertOptions options;
        options.stop = [this, &gone] { return m_stop || gone; };
        const auto job = [&] {
            for (qsizetype i = next++; i < todo.size() && !options.stop(); i = next++) {
                const ConvertResult one = convertFile(m_request.converter, m_request.libraryRoot,
                                                      todo.at(i).libraryPath, *m_cache, options);
                const QMutexLocker lock(&mutex);
                ready.append({i, one});
            }
        };
        std::vector<std::unique_ptr<QThread>> threads;
        for (int i = 0;
             i < qMin<qsizetype>(qBound(1, QThread::idealThreadCount() / 2, kConvertJobsMax),
                                 todo.size());
             ++i) {
            threads.emplace_back(QThread::create(job));
            threads.back()->start();
        }

        QHash<QString, ConvertResult> results; // by library path
        const auto collect = [&] {
            QList<QPair<qsizetype, ConvertResult>> taken;
            {
                const QMutexLocker lock(&mutex);
                taken.swap(ready);
            }
            for (const auto &[index, one] : std::as_const(taken)) {
                results.insert(todo.at(index).libraryPath, one);
                ++m_progress.filesDone;
                m_progress.current = todo.at(index).path;
                if (!thereNow())
                    gone = true;
                sendProgress(false);
            }
        };
        for (const auto &thread : threads) {
            while (!thread->wait(50)) {
                collect();
                if (!thereNow())
                    gone = true;
            }
        }
        collect();
        if (!thereNow())
            return SyncOutcome::DeviceGone;
        if (m_stop)
            return SyncOutcome::Stopped;
        sendProgress(true);
        settle(m_plan.copies, results, false);
        settle(m_plan.replaces, results, true);
        m_plan.bytesToSend = 0;
        for (const QList<PlannedFile> &list : {m_plan.copies, m_plan.replaces}) {
            for (const PlannedFile &file : list)
                m_plan.bytesToSend += file.size;
        }
        return SyncOutcome::Done;
    }

    // The plan after the conversions: the real sizes, without the failed files and without
    // the replaces that are now the same as what is on the iPod.
    void settle(QList<PlannedFile> &files, const QHash<QString, ConvertResult> &results,
                bool replaces)
    {
        QList<PlannedFile> kept;
        for (PlannedFile file : std::as_const(files)) {
            const auto found = results.constFind(file.libraryPath);
            if (file.key.isEmpty() || found == results.constEnd()) {
                kept.append(file);
                continue;
            }
            if (found->status != ConvertStatus::Done) {
                // Not a failure of the iPod: it does not count in `kFailStreak`.
                ++m_failed;
                m_failures.append({file.path, QStringLiteral("convert"), found->error});
                if (m_failed <= kLogFailures)
                    log(Level::Error, QStringLiteral("file failed: convert, ") +
                                          (found->error == QLatin1String("Timed out")
                                               ? QStringLiteral("timeout")
                                               : QStringLiteral("exit %1").arg(found->exitCode)));
                continue;
            }
            ++m_converted;
            // The original changed since the plan: the copy has another key.
            file.key = found->key;
            file.sourcePath = m_cache->filePath(found->key);
            file.size = found->size;
            file.cached = true;
            file.estimated = false;
            const qint64 modified = QFileInfo(file.sourcePath).lastModified().toMSecsSinceEpoch();
            if (replaces && file.size == file.oldSize && sameTime(file.oldModified, modified)) {
                ++m_plan.same;
                m_plan.sameKeys.append(file.key);
                continue;
            }
            file.modified = modified;
            kept.append(file);
        }
        files = kept;
    }

    // Section 17.6, at the end of every run that started.
    void cleanCache()
    {
        if (!m_cache)
            return;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        for (const QString &key : std::as_const(m_plan.sameKeys))
            m_cache->setUsed(key, now);
        for (const QList<PlannedFile> &list : {m_plan.copies, m_plan.replaces}) {
            for (const PlannedFile &file : list) {
                if (!file.key.isEmpty() && m_cache->hasFile(file.key)) {
                    m_cache->setUsed(file.key, now);
                    m_liveKeys.insert(file.key);
                }
            }
        }
        const QDir folder(m_cache->folder());
        const auto copies = [&folder] {
            return folder.entryInfoList({QStringLiteral("*.mp3"), QStringLiteral(".*.part")},
                                        QDir::Files | QDir::Hidden);
        };
        const qsizetype before = copies().size();
        m_cache->clean(m_liveKeys, m_request.hooks.cacheMax);
        const QFileInfoList after = copies();
        qint64 bytes = 0;
        for (const QFileInfo &file : after)
            bytes += file.size();
        if (before > 0)
            log(Level::Info, QStringLiteral("cache: %1 files, %2 bytes, %3 removed")
                                 .arg(after.size())
                                 .arg(bytes)
                                 .arg(before - after.size()));
    }

    // Sections 6.1 steps 3 to 6.
    SyncOutcome clean()
    {
        step(QStringLiteral("leftovers"));
        for (const PlannedLeftover &leftover : m_plan.leftovers) {
            if (m_stop)
                return SyncOutcome::Stopped;
            if (QFile::remove(abs(leftover.path)))
                ++m_leftoversRemoved;
            else if (const SyncOutcome out =
                         failure(leftover.path,
                                 {QStringLiteral("remove"), QStringLiteral("cannot remove")});
                     out != SyncOutcome::Done)
                return out;
            tick();
        }
        step(QStringLiteral("removals"));
        for (const PlannedRemoval &removal : m_plan.removals) {
            if (m_stop)
                return SyncOutcome::Stopped;
            const bool ok = removal.isFolder ? QDir().rmdir(abs(removal.path))
                                             : QFile::remove(abs(removal.path));
            if (ok) {
                if (!removal.isFolder)
                    ++m_removed;
            } else if (const SyncOutcome out =
                           failure(removal.path, {QStringLiteral("remove"), removalError(removal)});
                       out != SyncOutcome::Done)
                return out;
            tick();
        }
        step(QStringLiteral("renames"));
        for (const PlannedRename &rename : m_plan.renames) {
            if (m_stop)
                return SyncOutcome::Stopped;
            const QString target = joinPath(parentPath(rename.from), rename.newName);
            if (QDir().rename(abs(rename.from), abs(target)))
                ++m_renamed;
            else if (const SyncOutcome out = failure(
                         rename.from, {QStringLiteral("rename"), QStringLiteral("cannot rename")});
                     out != SyncOutcome::Done)
                return out;
            tick();
        }
        step(QStringLiteral("folders"));
        for (const QString &folder : m_plan.folders) {
            if (m_stop)
                return SyncOutcome::Stopped;
            if (QDir().mkpath(abs(folder)))
                ++m_foldersCreated;
            else if (const SyncOutcome out =
                         failure(folder, {QStringLiteral("write"),
                                          QStringLiteral("cannot create the folder")});
                     out != SyncOutcome::Done)
                return out;
            tick();
        }
        return SyncOutcome::Done;
    }

    // Section 6.1 step 7: copies and replaces mixed, in the order of the paths.
    SyncOutcome copyAll()
    {
        step(QStringLiteral("copies"));
        struct Item
        {
            const PlannedFile *file;
            bool replace;
        };
        QList<Item> items;
        for (const PlannedFile &file : m_plan.copies)
            items.append({&file, false});
        for (const PlannedFile &file : m_plan.replaces)
            items.append({&file, true});
        std::stable_sort(items.begin(), items.end(), [](const Item &a, const Item &b) {
            return pathLess(a.file->path, b.file->path);
        });
        for (const Item &item : items) {
            if (m_stop)
                return SyncOutcome::Stopped;
            m_progress.current = item.file->path;
            Failure fail;
            switch (copyOne(*item.file, item.replace, fail)) {
            case FileEnd::Ok:
                item.replace ? ++m_replaced : ++m_copied;
                m_streak = 0;
                break;
            case FileEnd::Stopped:
                return SyncOutcome::Stopped;
            case FileEnd::Failed:
                if (const SyncOutcome out = failure(item.file->path, fail);
                    out != SyncOutcome::Done)
                    return out;
                break;
            }
            ++m_progress.filesDone;
            sendProgress(false);
        }
        return SyncOutcome::Done;
    }

    // Section 6.2.
    FileEnd copyOne(const PlannedFile &file, bool replace, Failure &fail)
    {
        const QString target = abs(file.path);
        const QString partPath =
            abs(joinPath(parentPath(file.path),
                         QString(kPartPrefix) + entryName(file.path) + QString(kPartSuffix)));
        QFile source(file.sourcePath);
        if (!source.open(QIODevice::ReadOnly)) {
            fail = {QStringLiteral("read"), source.errorString()};
            return FileEnd::Failed;
        }
        const qint64 size = source.size();
        const QDateTime time = source.fileTime(QFileDevice::FileModificationTime);
        QFile part(partPath);
        if (!part.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            fail = {QStringLiteral("write"), part.errorString()};
            return FileEnd::Failed;
        }
        const auto abandon = [&](FileEnd end) {
            part.close();
            if (thereNow())
                QFile::remove(partPath);
            return end;
        };
        qint64 total = 0;
        while (true) {
            if (m_stop)
                return abandon(FileEnd::Stopped);
            const QByteArray data = source.read(m_chunk);
            if (data.isEmpty()) {
                if (source.error() != QFileDevice::NoError || !source.atEnd()) {
                    fail = {QStringLiteral("read"), source.errorString()};
                    return abandon(FileEnd::Failed);
                }
                break;
            }
            const QString injected =
                m_request.hooks.failWrite ? m_request.hooks.failWrite(++m_writes) : QString();
            if (!injected.isEmpty()) {
                fail = {QStringLiteral("write"), injected};
                return abandon(FileEnd::Failed);
            }
            if (part.write(data) != data.size()) {
                fail = {QStringLiteral("write"), part.errorString()};
                return abandon(FileEnd::Failed);
            }
            total += data.size();
            m_bytesDone += data.size();
            m_progress.bytesDone = m_bytesDone;
            sendProgress(false);
        }
        if (!part.flush() || !part.setFileTime(time, QFileDevice::FileModificationTime)) {
            fail = {QStringLiteral("time"), part.errorString()};
            return abandon(FileEnd::Failed);
        }
        part.close();
        if (part.error() != QFileDevice::NoError) {
            fail = {QStringLiteral("write"), part.errorString()};
            return abandon(FileEnd::Failed);
        }
        if (replace && !QFile::remove(abs(file.oldPath))) {
            fail = {QStringLiteral("remove"), QStringLiteral("cannot remove the old file")};
            return abandon(FileEnd::Failed);
        }
        if (!part.rename(target)) {
            fail = {QStringLiteral("rename"), part.errorString()};
            return abandon(FileEnd::Failed);
        }
        if (QFileInfo(target).size() != total || total != size) {
            fail = {QStringLiteral("size"),
                    QStringLiteral("the size is not the one of the source")};
            return abandon(FileEnd::Failed);
        }
        return FileEnd::Ok;
    }

    // Section 6.5: a failure of one entry. `Done` means that the run goes on.
    SyncOutcome failure(const QString &path, const Failure &fail)
    {
        if (!thereNow())
            return SyncOutcome::DeviceGone;
        ++m_failed;
        ++m_streak;
        m_failures.append({path, fail.step, fail.error});
        if (m_failed <= kLogFailures)
            log(Level::Error, QStringLiteral("file failed: %1, %2").arg(fail.step, fail.error));
        if (fail.step == QLatin1String("write") && freeBytes() < m_chunk)
            return SyncOutcome::Full;
        if (m_streak >= kFailStreak)
            return SyncOutcome::TooManyErrors;
        return SyncOutcome::Done;
    }

    void writeEndLines(const SyncResult &result)
    {
        if (result.outcome == SyncOutcome::Refused)
            return;
        if (m_failed > kLogFailures)
            log(Level::Error, QStringLiteral("%1 more failures").arg(m_failed - kLogFailures));
        const QString counts = QStringLiteral("%1 converted, %2 copied, %3 replaced, "
                                              "%4 renamed, %5 removed, %6 failed, %7 bytes, "
                                              "%8 ms")
                                   .arg(result.converted)
                                   .arg(result.copied)
                                   .arg(result.replaced)
                                   .arg(result.renamed)
                                   .arg(result.removed)
                                   .arg(result.failed)
                                   .arg(result.bytesWritten)
                                   .arg(result.elapsedMs);
        if (result.outcome == SyncOutcome::Done)
            log(Level::Info, QStringLiteral("sync done: ") + counts);
        else
            log(Level::Warning,
                QStringLiteral("sync %1: ").arg(syncOutcomeName(result.outcome)) + counts);
    }

    static QString removalError(const PlannedRemoval &removal)
    {
        return removal.isFolder ? QStringLiteral("cannot remove the folder")
                                : QStringLiteral("cannot remove");
    }

    static QString joinPath(const QString &parent, const QString &name)
    {
        return parent.isEmpty() ? name : parent + QLatin1Char('/') + name;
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
        if (m_request.target.freeBytes)
            return m_request.target.freeBytes();
        return QStorageInfo(m_request.mountPoint).bytesAvailable();
    }

    qint64 clusterSize() const
    {
        if (m_request.target.clusterSize)
            return m_request.target.clusterSize();
        const qint64 block = QStorageInfo(m_request.mountPoint).blockSize();
        return block > 0 ? block : kClusterDefault;
    }

    void step(const QString &name)
    {
        if (m_request.hooks.step)
            m_request.hooks.step(name);
    }

    void log(Level level, const QString &text) { emit m_worker.logLine(level, text); }

    // One entry of the `cleaning` phase is done.
    void tick()
    {
        ++m_progress.filesDone;
        sendProgress(false);
    }

    // Section 6.3: at most one signal in the interval, and one at the end of each phase.
    void sendProgress(bool force)
    {
        const qint64 now = m_clock();
        if (!force && m_progressSent && now - m_lastProgress < m_request.hooks.progressIntervalMs)
            return;
        m_progressSent = true;
        m_lastProgress = now;
        if (m_progress.phase == SyncPhase::Cleaning && force)
            m_progress.filesDone = m_cleanTotal;
        emit m_worker.syncProgress(m_progress);
    }

    SyncWorker &m_worker;
    const SyncRequest m_request;
    const std::atomic<bool> &m_stop;
    QElapsedTimer m_timer;
    std::function<qint64()> m_clock;
    qint64 m_chunk = kCopyChunk;
    qint64 m_start = 0;
    qint64 m_lastProgress = 0;
    bool m_progressSent = false;

    SyncPlan m_plan;
    SyncListing m_library;
    DatabaseResult m_database;
    std::unique_ptr<ConvertCache> m_cache;
    QSet<QString> m_liveKeys;
    int m_converted = 0;
    SyncProgress m_progress;
    int m_cleanTotal = 0;
    int m_writes = 0;
    int m_streak = 0;
    qint64 m_bytesDone = 0;
    int m_copied = 0;
    int m_replaced = 0;
    int m_renamed = 0;
    int m_foldersCreated = 0;
    int m_removed = 0;
    int m_leftoversRemoved = 0;
    int m_failed = 0;
    QList<FailedFile> m_failures;
};

} // namespace

QString syncPhaseName(SyncPhase phase)
{
    switch (phase) {
    case SyncPhase::Planning:
        return QStringLiteral("planning");
    case SyncPhase::Converting:
        return QStringLiteral("converting");
    case SyncPhase::Cleaning:
        return QStringLiteral("cleaning");
    case SyncPhase::Copying:
        return QStringLiteral("copying");
    case SyncPhase::Database:
        return QStringLiteral("database");
    case SyncPhase::Eject:
        return QStringLiteral("eject");
    }
    return {};
}

QString syncOutcomeName(SyncOutcome outcome)
{
    switch (outcome) {
    case SyncOutcome::Done:
        return QStringLiteral("done");
    case SyncOutcome::DoneWithErrors:
        return QStringLiteral("done-with-errors");
    case SyncOutcome::Stopped:
        return QStringLiteral("stopped");
    case SyncOutcome::DeviceGone:
        return QStringLiteral("device-gone");
    case SyncOutcome::Full:
        return QStringLiteral("full");
    case SyncOutcome::TooManyErrors:
        return QStringLiteral("too-many-errors");
    case SyncOutcome::Refused:
        return QStringLiteral("refused");
    }
    return {};
}

SyncWorker::SyncWorker(QObject *parent) : QObject(parent)
{
    static const bool registered = registerTypes();
    Q_UNUSED(registered);
}

SyncWorker::~SyncWorker()
{
    stop();
    join();
}

bool SyncWorker::start(const SyncRequest &request)
{
    if (m_running.exchange(true))
        return false;
    join();
    m_stop = false;
    m_thread = QThread::create([this, request] {
        Run run(*this, request, m_stop);
        const SyncResult result = run.execute();
        emit syncFinished(result);
        m_running = false;
    });
    m_thread->start();
    return true;
}

void SyncWorker::stop()
{
    m_stop = true;
}

bool SyncWorker::isRunning() const
{
    return m_running;
}

void SyncWorker::wait()
{
    join();
}

void SyncWorker::join()
{
    if (!m_thread)
        return;
    m_thread->wait();
    delete m_thread;
    m_thread = nullptr;
}

void connectToJournal(SyncWorker *worker, journal::Journal *journal, const QString &port)
{
    QObject::connect(worker, &SyncWorker::logLine, journal,
                     [journal, port](journal::Level level, const QString &text) {
                         journal->add(level, journal::Domain::Sync, port, text);
                     });
}

} // namespace tacetos::sync
