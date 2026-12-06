// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "importjob.h"

#include "converter.h"
#include "duplicates.h"
#include "importconstants.h"
#include "settings.h"
#include "skeleton.h"
#include "worker.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMetaObject>
#include <QStorageInfo>
#include <QThread>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <journal.h>
#include <zipreader.h>

namespace tacetos::import {

namespace {

const QString kInboxName = QStringLiteral("To Add");

enum class Outcome {
    Written,
    Duplicate,
    Failed,
    Stopped,
    DiskFull,
    RootGone,
};

struct Step
{
    Outcome outcome = Outcome::Written;
    QString error;
    QString existing; // Duplicate
};

QString tempPathOf(const QString &finalPath)
{
    const QFileInfo info(finalPath);
    return info.absolutePath() + QLatin1Char('/') + QLatin1Char('.') + info.fileName() +
           QStringLiteral(".tacetos-tmp");
}

bool looksFull(int err, const QFileDevice &device)
{
    return err == ENOSPC || device.error() == QFileDevice::ResourceError;
}

QString join(const QString &zip, const QString &entry)
{
    return zip + QLatin1Char('/') + entry;
}

class Runner
{
public:
    Runner(const ImportRequest &request, const ImportHooks &hooks)
        : m_request(request), m_hooks(hooks), m_root(request.root), m_finder(request.root)
    {
    }

    ImportReport run();

private:
    bool stopRequested() const { return m_hooks.stop && m_hooks.stop(); }
    bool rootThere() const { return QFileInfo(m_request.root).isDir(); }
    void log(journal::Level level, const QString &text) const
    {
        if (m_hooks.log)
            m_hooks.log(level, text);
    }
    qint64 freeSpace() const
    {
        if (m_hooks.freeSpace)
            return m_hooks.freeSpace(m_request.root);
        return QStorageInfo(m_request.root).bytesAvailable();
    }
    bool sameVolume(const QString &path) const
    {
        QStorageInfo a(path);
        QStorageInfo b(m_request.root);
        return a.isValid() && b.isValid() && a.rootPath() == b.rootPath() &&
               a.device() == b.device();
    }
    qint64 bytesToWrite(const ImportPlan &plan) const;
    void removeLeftTemps() const;

    Step writeBlocks(QFile &in, QFile &out, const QString &target, qint64 modified);
    Step copyFile(const QString &source, const QString &target, qint64 modified);
    Step takeFile(const PlannedSource &source, const PlannedFile &file, archive::ZipReader *zip,
                  const QHash<QString, archive::ZipEntry> &entries);
    void takeSource(const PlannedSource &source);
    void cleanFolders(const ImportPlan &plan);
    void countConvert();
    void note(const Step &step, const PlannedSource &source, const PlannedFile &file);

    ImportRequest m_request;
    ImportHooks m_hooks;
    QString m_root;
    ImportReport m_report;
    DuplicateFinder m_finder;
    int m_done = 0;
    int m_total = 0;
    bool m_move = false;
    bool m_halt = false; // stopped: the loops end
    // The state of the zip being unpacked.
    bool m_zipClean = true;
};

qint64 Runner::bytesToWrite(const ImportPlan &plan) const
{
    qint64 bytes = 0;
    for (const PlannedSource &source : plan.sources) {
        const bool rename =
            m_move && !source.onIpod && source.kind != FileKind::Zip && sameVolume(source.path);
        if (rename)
            continue;
        for (const PlannedFile &file : source.files)
            bytes += file.size;
    }
    return bytes;
}

// Section 7.3: a temporary file left by a crash in the inbox is removed.
void Runner::removeLeftTemps() const
{
    const QDir inbox(QDir(m_root).filePath(kInboxName));
    const QStringList left = inbox.entryList({QStringLiteral(".*.tacetos-tmp")},
                                             QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot);
    for (const QString &name : left)
        QFile::remove(inbox.filePath(name));
}

Step Runner::writeBlocks(QFile &in, QFile &out, const QString &target, qint64 modified)
{
    while (!in.atEnd()) {
        if (stopRequested())
            return {Outcome::Stopped, {}, {}};
        const QByteArray block = in.read(kCompareBlock);
        if (block.isEmpty()) {
            if (in.error() != QFileDevice::NoError)
                return {Outcome::Failed, in.errorString(), {}};
            break;
        }
        if (m_hooks.write) {
            const int err = m_hooks.write(target);
            if (err != 0) {
                return {err == ENOSPC ? Outcome::DiskFull : Outcome::Failed,
                        QString::fromLocal8Bit(strerror(err)),
                        {}};
            }
        }
        errno = 0;
        if (out.write(block) != block.size()) {
            const bool full = looksFull(errno, out);
            return {full ? Outcome::DiskFull : Outcome::Failed, out.errorString(), {}};
        }
    }
    if (!out.flush())
        return {looksFull(errno, out) ? Outcome::DiskFull : Outcome::Failed, out.errorString(), {}};
    if (modified > 0)
        out.setFileTime(QDateTime::fromMSecsSinceEpoch(modified),
                        QFileDevice::FileModificationTime);
    return {};
}

// A copy through the temporary name (7.3), the time of the source kept (6.1).
Step Runner::copyFile(const QString &source, const QString &target, qint64 modified)
{
    const QString finalPath = QDir(m_root).filePath(target);
    const QString temp = tempPathOf(finalPath);
    QFile in(source);
    if (!in.open(QIODevice::ReadOnly))
        return {Outcome::Failed, in.errorString(), {}};
    QFile out(temp);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return {looksFull(errno, out) ? Outcome::DiskFull : Outcome::Failed, out.errorString(), {}};
    Step step =
        writeBlocks(in, out, target,
                    modified > 0 ? modified : QFileInfo(source).lastModified().toMSecsSinceEpoch());
    out.close();
    if (step.outcome != Outcome::Written) {
        QFile::remove(temp);
        return step;
    }
    if (!QFile::rename(temp, finalPath)) {
        QFile::remove(temp);
        return {Outcome::Failed, QStringLiteral("cannot rename"), {}};
    }
    return step;
}

Step Runner::takeFile(const PlannedSource &source, const PlannedFile &file, archive::ZipReader *zip,
                      const QHash<QString, archive::ZipEntry> &entries)
{
    if (stopRequested())
        return {Outcome::Stopped, {}, {}};
    if (!rootThere())
        return {Outcome::RootGone, {}, {}};

    const QString finalPath = QDir(m_root).filePath(file.target);
    if (!QDir().mkpath(QFileInfo(finalPath).absolutePath()))
        return {Outcome::Failed, QStringLiteral("cannot make the folder"), {}};

    const bool isZip = source.kind == FileKind::Zip;
    if (isZip) {
        // Unpacked into the temporary name, compared, then renamed.
        const auto it = entries.constFind(file.entry);
        if (!zip || it == entries.cend())
            return {Outcome::Failed, QStringLiteral("entry not found"), {}};
        const QString temp = tempPathOf(finalPath);
        QFile out(temp);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return {
                looksFull(errno, out) ? Outcome::DiskFull : Outcome::Failed, out.errorString(), {}};
        int err = m_hooks.write ? m_hooks.write(file.target) : 0;
        errno = 0;
        const bool ok = err == 0 && zip->extractTo(*it, out, m_hooks.stop);
        const int savedErrno = err != 0 ? err : errno;
        const bool full = looksFull(savedErrno, out);
        QString error = err != 0 ? QString::fromLocal8Bit(strerror(err)) : zip->error();
        if (ok && !out.flush())
            error = out.errorString();
        if (!ok || out.error() != QFileDevice::NoError) {
            out.close();
            QFile::remove(temp);
            if (stopRequested())
                return {Outcome::Stopped, {}, {}};
            return {full ? Outcome::DiskFull : Outcome::Failed, error, {}};
        }
        const qint64 modified = file.modified > 0
                                    ? file.modified
                                    : QFileInfo(source.path).lastModified().toMSecsSinceEpoch();
        out.setFileTime(QDateTime::fromMSecsSinceEpoch(modified),
                        QFileDevice::FileModificationTime);
        out.close();
        if (file.audio) {
            const QString same = m_finder.findSame(temp, m_hooks.stop);
            if (!same.isEmpty()) {
                QFile::remove(temp);
                return {Outcome::Duplicate, {}, same};
            }
        }
        if (!QFile::rename(temp, finalPath)) {
            QFile::remove(temp);
            return {Outcome::Failed, QStringLiteral("cannot rename"), {}};
        }
        if (file.audio)
            m_finder.add(file.target, QFileInfo(finalPath).size());
        return {};
    }

    if (file.audio) {
        const QString same = m_finder.findSame(file.source, m_hooks.stop);
        if (!same.isEmpty())
            return {Outcome::Duplicate, {}, same};
        if (stopRequested())
            return {Outcome::Stopped, {}, {}};
    }

    const bool move = m_move && !source.onIpod;
    const qint64 size = QFileInfo(file.source).size();
    Step step;
    bool moved = false;
    if (move) {
        const bool renamed = m_hooks.rename ? m_hooks.rename(file.source, finalPath)
                                            : QFile::rename(file.source, finalPath);
        if (renamed)
            moved = true; // nothing left behind: no copy, no deletion
        else
            QFile::remove(finalPath); // a rename that failed halfway leaves nothing of ours
    }
    if (!moved) {
        step = copyFile(file.source, file.target, file.modified);
        if (step.outcome != Outcome::Written)
            return step;
        if (move) {
            if (QFileInfo(finalPath).size() != size) {
                QFile::remove(finalPath);
                return {
                    Outcome::Failed, QStringLiteral("the copy is not the size of the source"), {}};
            }
            const bool removed =
                m_hooks.remove ? m_hooks.remove(file.source) : QFile::remove(file.source);
            if (!removed) {
                ++m_report.notRemoved;
                m_report.notRemovedFiles << file.source;
            }
        }
    }
    if (file.audio)
        m_finder.add(file.target, size);
    return step;
}

void Runner::note(const Step &step, const PlannedSource &source, const PlannedFile &file)
{
    const QString name = source.kind == FileKind::Zip ? join(file.source, file.entry) : file.source;
    switch (step.outcome) {
    case Outcome::Written:
        if (file.audio)
            m_report.written << file.target;
        break;
    case Outcome::Duplicate:
        ++m_report.duplicates;
        m_report.duplicateFiles.append({name, step.existing});
        break;
    case Outcome::Failed:
        ++m_report.failed;
        m_report.failedFiles.append({name, step.error});
        m_zipClean = false;
        break;
    default:
        m_zipClean = false;
        break;
    }
}

void Runner::takeSource(const PlannedSource &source)
{
    const bool isZip = source.kind == FileKind::Zip;
    archive::ZipReader zip(source.path);
    QHash<QString, archive::ZipEntry> entries;
    bool opened = !isZip;
    if (isZip) {
        archive::ZipLimits limits;
        limits.entries = kAlbumZipMaxEntries;
        limits.unpackedBytes = kAlbumZipMaxBytes;
        opened = zip.open(limits);
        if (opened) {
            for (const archive::ZipEntry &entry : zip.entries())
                entries.insert(entry.name, entry);
        }
    }
    m_zipClean = true;
    int audioDone = 0;
    int audioTotal = 0;
    for (const PlannedFile &file : source.files) {
        if (file.audio)
            ++audioTotal;
    }
    for (const PlannedFile &file : source.files) {
        Step step = opened ? takeFile(source, file, isZip ? &zip : nullptr, entries)
                           : Step{Outcome::Failed, zip.error(), {}};
        if (step.outcome == Outcome::Stopped || step.outcome == Outcome::DiskFull ||
            step.outcome == Outcome::RootGone) {
            m_halt = true;
            m_report.stopped = true;
            m_report.stopReason = step.outcome == Outcome::Stopped ? QStringLiteral("stop")
                                  : step.outcome == Outcome::DiskFull
                                      ? QStringLiteral("disk-full")
                                      : QStringLiteral("root-missing");
            if (step.outcome == Outcome::RootGone)
                m_report.sortAllowed = false;
            m_zipClean = false;
            break;
        }
        if (step.outcome == Outcome::Failed && !rootThere()) {
            m_halt = true;
            m_report.stopped = true;
            m_report.stopReason = QStringLiteral("root-missing");
            m_report.sortAllowed = false;
        }
        note(step, source, file);
        if (file.audio && (step.outcome == Outcome::Written || step.outcome == Outcome::Duplicate))
            ++audioDone;
        ++m_report.taken;
        ++m_done;
        if (m_hooks.progress)
            m_hooks.progress(m_done, m_total);
        if (m_halt)
            break;
    }
    // Section 4 "After": the archive of a move goes to the trash once every audio entry is in.
    if (isZip && m_move && !m_halt && m_zipClean && opened && audioDone == audioTotal) {
        const bool trashed =
            m_hooks.trash ? m_hooks.trash(source.path) : QFile::moveToTrash(source.path);
        if (!trashed) {
            ++m_report.notRemoved;
            m_report.notRemovedFiles << source.path;
        }
    }
}

// Section 6.3: the folders of the sources left empty, deepest first.
void Runner::cleanFolders(const ImportPlan &plan)
{
    QStringList folders;
    for (const PlannedSource &source : plan.sources) {
        if (source.onIpod || !source.folder)
            continue;
        folders += source.folders;
    }
    const QString watched =
        m_request.origin == ImportOrigin::Watched && !m_request.sources.isEmpty()
            ? QDir::cleanPath(m_request.sources.first())
            : QString();
    std::sort(folders.begin(), folders.end(), [](const QString &a, const QString &b) {
        const int da = a.count(QLatin1Char('/'));
        const int db = b.count(QLatin1Char('/'));
        return da != db ? da > db : a > b;
    });
    folders.removeDuplicates();
    for (const QString &folder : std::as_const(folders)) {
        if (!watched.isEmpty() && QDir::cleanPath(folder) == watched)
            continue;
        const QFileInfo info(folder);
        if (!info.isDir() || info.isSymLink())
            continue;
        const QDir dir(folder);
        if (dir.isEmpty(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot))
            QDir().rmdir(folder);
    }
}

// Section 8.
void Runner::countConvert()
{
    for (const QString &path : std::as_const(m_report.written)) {
        const QString absolute = QDir(m_root).filePath(path);
        const QString extension = QFileInfo(path).suffix().toLower();
        sync::Probe probe;
        if (sync::needsProbe(extension, false))
            probe = m_hooks.probe ? m_hooks.probe(absolute) : sync::probeFile(absolute);
        if (sync::convertReason(extension, probe, false) == sync::ConvertReason::NotRead)
            ++m_report.toConvert;
    }
}

ImportReport Runner::run()
{
    QElapsedTimer timer;
    timer.start();
    m_move = m_request.effectiveMode() == ImportMode::Move;
    auto refuse = [&](const QString &why) {
        m_report.refusal = why;
        m_report.sortAllowed = false;
        m_report.elapsedMs = timer.elapsed();
        log(journal::Level::Warning, QStringLiteral("import refused: ") + why);
        return m_report;
    };

    if (!rootThere())
        return refuse(QStringLiteral("root-missing"));

    // Step 1: the skeleton, as the sort makes it. Made before the plan, so that the names of its
    // folders count as taken in the inbox (section 6.2).
    const library::LibrarySettings::LoadResult loaded = library::LibrarySettings::load(m_root);
    const library::SkeletonResult skeleton =
        loaded.status == library::LibrarySettings::Status::Broken
            ? library::createEntries(m_root)
            : library::createSkeleton(m_root, loaded.settings);
    if (!skeleton.ok && skeleton.error == QStringLiteral("root-missing"))
        return refuse(QStringLiteral("root-missing"));
    ImportContext context;
    context.root = m_request.root;
    context.ipodMounts = m_request.ipodMounts;
    context.origin = m_request.origin;
    context.settled = m_request.settled;
    context.stop = m_hooks.stop;
    const ImportPlan plan = planImport(m_request.sources, context);
    if (!plan.refusal.isEmpty())
        return refuse(plan.refusal);

    m_report.skipped = plan.skipped;
    m_report.skippedArchives = plan.skippedArchives;
    m_report.waiting = plan.waiting;
    m_report.listFiles = plan.lists;
    m_report.listArchives = plan.listArchives;
    m_report.playlistFiles = plan.playlists;
    m_report.playlists = int(plan.playlists.size());
    m_report.lists = int(plan.lists.size());
    for (const ListArchive &archive : plan.listArchives)
        m_report.lists += int(archive.entries.size());
    for (const SkippedArchive &archive : plan.skippedArchives) {
        if (!archive.error.isEmpty())
            log(journal::Level::Warning, QStringLiteral("import: zip refused: ") + archive.error);
    }

    m_total = plan.fileCount();
    if (m_total == 0) {
        m_report.sortAllowed = false;
        m_report.elapsedMs = timer.elapsed();
        return m_report;
    }

    // Section 7.1 step 5.
    const qint64 needed = bytesToWrite(plan) + kImportFreeMargin;
    const qint64 available = freeSpace();
    if (available < needed) {
        m_report.needed = needed;
        m_report.available = available;
        return refuse(QStringLiteral("no-space"));
    }

    log(journal::Level::Info, QStringLiteral("import start: %1 files, %2 zips, mode %3, from %4")
                                  .arg(m_total)
                                  .arg(plan.zipCount())
                                  .arg(m_move ? QStringLiteral("move") : QStringLiteral("copy"),
                                       importOriginName(m_request.origin)));

    removeLeftTemps();

    // Step 2.
    m_finder.loadCache(m_request.cacheFile);

    // Step 3.
    if (m_hooks.progress)
        m_hooks.progress(0, m_total);
    for (const PlannedSource &source : plan.sources) {
        if (m_halt)
            break;
        takeSource(source);
    }

    // Step 4.
    if (m_move)
        cleanFolders(plan);

    if (m_report.failed > 0) {
        log(journal::Level::Warning,
            QStringLiteral("import: %1 files failed").arg(m_report.failed));
    }
    countConvert();
    m_report.elapsedMs = timer.elapsed();
    return m_report;
}

} // namespace

ImportReport runImport(const ImportRequest &request, const ImportHooks &hooks)
{
    Runner runner(request, hooks);
    return runner.run();
}

void addSort(ImportReport &report, const library::SortReport *sort)
{
    if (!sort || sort->refused()) {
        report.toSort += int(report.written.size());
        return;
    }
    report.imported += sort->sorted;
    report.toSort += sort->unsorted;
    report.duplicates += sort->duplicates;
    report.sortDuplicates = sort->duplicateFiles;
    report.failed += sort->failed;
}

QString doneLine(const ImportReport &report)
{
    const QString counts = QStringLiteral("%1 imported, %2 to sort, %3 duplicates, %4 to convert, "
                                          "%5 skipped, %6 failed, %7 ms")
                               .arg(report.imported)
                               .arg(report.toSort)
                               .arg(report.duplicates)
                               .arg(report.toConvert)
                               .arg(report.skipped)
                               .arg(report.failed)
                               .arg(report.elapsedMs);
    if (report.stopped)
        return QStringLiteral("import stopped: %1, %2").arg(report.stopReason, counts);
    return QStringLiteral("import done: ") + counts;
}

QStringList summaryLines(const ImportReport &report, bool ffmpegMissing)
{
    auto tr = [](const char *text) { return QCoreApplication::translate("import", text); };
    auto plural = [](const char *one, const char *many, int n) {
        return n == 1 ? QCoreApplication::translate("import", one)
                      : QCoreApplication::translate("import", many, nullptr, n);
    };
    QStringList lines;
    QStringList parts;
    if (report.imported > 0)
        parts << tr("%n imported").replace(QStringLiteral("%n"), QString::number(report.imported));
    if (report.toSort > 0)
        parts << tr("%n to sort").replace(QStringLiteral("%n"), QString::number(report.toSort));
    if (report.duplicates > 0)
        parts << plural("1 duplicate", "%n duplicates", report.duplicates);
    QString head;
    if (report.stopped) {
        head = report.stopReason == QStringLiteral("disk-full")
                   ? tr("The disk of your library is full.")
                   : tr("Import stopped.");
    }
    if (!parts.isEmpty()) {
        const QString counts = parts.join(QStringLiteral(", ")) + QLatin1Char('.');
        lines << (head.isEmpty() ? counts : head + QLatin1Char(' ') + counts);
    } else if (!head.isEmpty()) {
        lines << head;
    } else if (report.taken == 0 && report.failed == 0 && report.lists == 0 &&
               report.playlists == 0) {
        lines << tr("Nothing to import here.");
    }
    if (report.toConvert > 0) {
        lines << plural("1 will be converted when sent to the iPod.",
                        "%n will be converted when sent to the iPod.", report.toConvert);
        if (ffmpegMissing)
            lines << tr("Install ffmpeg before the next sync: see the sync window.");
    }
    if (report.skipped > 0)
        lines << plural("1 file skipped: not music.", "%n files skipped: not music.",
                        report.skipped);
    if (report.failed > 0)
        lines << plural("1 could not be imported.", "%n could not be imported.", report.failed);
    if (report.notRemoved > 0)
        lines << plural("1 could not be removed from where it was.",
                        "%n could not be removed from where it was.", report.notRemoved);
    if (report.lists > 0)
        lines << plural("1 list added to To find.", "%n lists added to To find.", report.lists);
    return lines;
}

// ---------------------------------------------------------------------------------------

ImportJob::ImportJob(QObject *parent) : QObject(parent) {}

ImportJob::~ImportJob()
{
    m_queue.clear();
    if (m_stop)
        m_stop->store(true);
    if (m_thread) {
        m_thread->wait();
        delete m_thread;
        m_thread = nullptr;
    }
}

void ImportJob::setWorker(library::LibraryWorker *worker)
{
    if (m_worker)
        disconnect(m_worker, nullptr, this, nullptr);
    m_worker = worker;
    if (!worker)
        return;
    connect(worker, &library::LibraryWorker::sortFinished, this,
            [this](const library::SortReport &report) {
                if (m_sortId != 0) {
                    m_sortReport = report;
                    m_haveSortReport = true;
                }
            });
    connect(worker, &library::LibraryWorker::jobFinished, this, [this](quint64 id, bool ran) {
        if (m_sortId == 0 || id != m_sortId)
            return;
        m_sortId = 0;
        const bool have = ran && m_haveSortReport;
        ImportReport report = m_pending;
        m_haveSortReport = false;
        finish(report, have ? &m_sortReport : nullptr);
    });
}

void ImportJob::stop()
{
    if (m_stop)
        m_stop->store(true);
}

void ImportJob::start(const ImportRequest &request)
{
    m_queue.append(request);
    if (!m_busy)
        next();
}

void ImportJob::next()
{
    if (m_busy || m_queue.isEmpty())
        return;
    m_busy = true;
    const ImportRequest request = m_queue.takeFirst();
    m_stop = std::make_shared<std::atomic_bool>(false);
    m_startedAt = QDateTime::currentMSecsSinceEpoch();
    emit importStarted(request.origin);
    emit importProgress(QStringLiteral("importing"), 0, 0);

    ImportHooks hooks = m_hooks;
    const std::shared_ptr<std::atomic_bool> stopFlag = m_stop;
    hooks.stop = [stopFlag] { return stopFlag->load(); };
    hooks.progress = [this](int done, int total) {
        QMetaObject::invokeMethod(
            this,
            [this, done, total] { emit importProgress(QStringLiteral("importing"), done, total); },
            Qt::QueuedConnection);
    };
    hooks.log = [this](journal::Level level, const QString &text) {
        QMetaObject::invokeMethod(
            this, [this, level, text] { emit logLine(level, text); }, Qt::QueuedConnection);
    };
    const auto result = std::make_shared<ImportReport>();
    QThread *thread =
        QThread::create([request, hooks, result] { *result = runImport(request, hooks); });
    m_thread = thread;
    connect(thread, &QThread::finished, this, [this, thread, result] {
        thread->wait();
        thread->deleteLater();
        if (m_thread == thread)
            m_thread = nullptr;
        runDone(*result);
    });
    thread->start();
}

void ImportJob::runDone(const ImportReport &report)
{
    if (report.refused()) {
        finish(report, nullptr);
        return;
    }
    if (!m_worker || !report.sortAllowed || report.written.isEmpty()) {
        finish(report, nullptr);
        return;
    }
    m_pending = report;
    m_haveSortReport = false;
    emit importProgress(QStringLiteral("sorting"), 0, 0);
    m_sortId = m_worker->requestSort(report.written);
}

void ImportJob::finish(ImportReport report, const library::SortReport *sort)
{
    if (!report.refused())
        addSort(report, sort);
    report.elapsedMs = QDateTime::currentMSecsSinceEpoch() - m_startedAt;
    if (!report.refused() && report.taken > 0)
        emit logLine(journal::Level::Info, doneLine(report));
    m_busy = false;
    emit importFinished(report);
    next();
}

void connectToJournal(ImportJob *job, journal::Journal *journal)
{
    QObject::connect(job, &ImportJob::logLine, journal,
                     [journal](journal::Level level, const QString &text) {
                         journal->add(level, journal::Domain::Library, QString(), text);
                     });
}

} // namespace tacetos::import
