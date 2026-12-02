// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Copy" of docs/specs/sync.md section 6, on a fake iPod (a temporary folder).

#include "runner.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>
#include <atomic>

using namespace tacetos::sync;
using tacetos::journal::Level;

namespace {

const QDateTime kTime = QDateTime(QDate(2021, 3, 4), QTime(10, 20, 30), QTimeZone::UTC);

void put(const QString &root, const QString &relative, const QByteArray &content,
         const QDateTime &time = kTime)
{
    const QString path = QDir(root).filePath(relative);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
    QVERIFY(file.flush());
    QVERIFY(file.setFileTime(time, QFileDevice::FileModificationTime));
}

QByteArray content(const QString &root, const QString &relative)
{
    QFile file(QDir(root).filePath(relative));
    if (!file.open(QIODevice::ReadOnly))
        return QByteArray("<missing>");
    return file.readAll();
}

bool exists(const QString &root, const QString &relative)
{
    return QFileInfo::exists(QDir(root).filePath(relative));
}

QStringList partFiles(const QString &root)
{
    QStringList found;
    QDirIterator it(root, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        if (path.endsWith(QLatin1String(".tacetos-part")))
            found.append(path);
    }
    return found;
}

struct Outcome
{
    SyncResult result;
    QList<SyncProgress> progress;
    QStringList logs;
};

} // namespace

class TestSyncCopy : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(m_library.isValid());
        QVERIFY(m_ipod.isValid());
        lib = m_library.path();
        ipod = m_ipod.path();
    }
    void cleanup()
    {
        QDir(lib).removeRecursively();
        QDir(ipod).removeRecursively();
        QDir().mkpath(lib);
        QDir().mkpath(ipod);
    }

    void newAndReplacedFiles()
    {
        put(lib, "Music/A/new.mp3", QByteArray(3000, 'n'));
        put(lib, "Music/A/changed.mp3", QByteArray(2000, 'c'));
        put(ipod, "Music/A/changed.mp3", QByteArray(10, 'o'), kTime.addDays(-5));
        put(lib, "Music/A/same.mp3", QByteArray(500, 's'));
        put(ipod, "Music/A/same.mp3", QByteArray(500, 's'));
        const Outcome out = run(request());
        QCOMPARE(out.result.outcome, SyncOutcome::Done);
        QCOMPARE(out.result.copied, 1);
        QCOMPARE(out.result.replaced, 1);
        QCOMPARE(out.result.failed, 0);
        QCOMPARE(out.result.bytesWritten, qint64(5000));
        QCOMPARE(content(ipod, "Music/A/new.mp3"), QByteArray(3000, 'n'));
        QCOMPARE(content(ipod, "Music/A/changed.mp3"), QByteArray(2000, 'c'));
        for (const QString &name : QStringList{QStringLiteral("Music/A/new.mp3"),
                                               QStringLiteral("Music/A/changed.mp3")}) {
            const qint64 diff = QFileInfo(QDir(ipod).filePath(name)).lastModified().msecsTo(kTime);
            QVERIFY2(qAbs(diff) <= kTimeSlackMs, qPrintable(name));
        }
        QVERIFY(partFiles(ipod).isEmpty());
        // The four areas are there, empty ones too.
        QVERIFY(QFileInfo(QDir(ipod).filePath("Playlists")).isDir());
    }

    void stepsAreInTheOrderOfTheSpec()
    {
        put(lib, "Music/new/a.mp3", QByteArray(100, 'a'));
        put(lib, "Music/Artist/b.mp3", QByteArray(100, 'b'));
        put(ipod, "Music/artist/b.mp3", QByteArray(100, 'b'));
        put(ipod, "Music/gone.mp3", QByteArray(10, 'g'));
        put(ipod, "Music/.x.mp3.tacetos-part", QByteArray(10, 'p'));
        QStringList steps;
        SyncRequest req = request();
        req.mirror = true;
        req.hooks.step = [&steps](const QString &step) { steps.append(step); };
        const Outcome out = run(req);
        QCOMPARE(out.result.outcome, SyncOutcome::Done);
        QCOMPARE(steps, (QStringList{"leftovers", "removals", "renames", "folders", "copies",
                                     "database"}));
        QCOMPARE(out.result.leftoversRemoved, 1);
        QCOMPARE(out.result.removed, 1);
        QCOMPARE(out.result.renamed, 1);
        QVERIFY(out.result.foldersCreated >= 1);
        QVERIFY(!exists(ipod, "Music/gone.mp3"));
        QVERIFY(exists(ipod, "Music/Artist/b.mp3"));
        QVERIFY(exists(ipod, "Music/new/a.mp3"));
        QVERIFY(partFiles(ipod).isEmpty());
        // The phases come in order and each one ends with a message.
        QList<SyncPhase> phases;
        for (const SyncProgress &p : out.progress) {
            if (phases.isEmpty() || phases.last() != p.phase)
                phases.append(p.phase);
        }
        QCOMPARE(phases, (QList<SyncPhase>{SyncPhase::Planning, SyncPhase::Cleaning,
                                           SyncPhase::Copying, SyncPhase::Database}));
    }

    void progressIsThrottledAndEndsWithTheCounts()
    {
        for (int i = 0; i < 20; ++i)
            put(lib, QStringLiteral("Music/f%1.mp3").arg(i, 2, 10, QLatin1Char('0')),
                QByteArray(2500, 'x'));
        SyncRequest req = request();
        req.hooks.chunk = 1000;
        req.hooks.clock = [] { return qint64(1000); }; // the time never moves
        req.hooks.progressIntervalMs = 100;
        const Outcome frozen = run(req);
        QCOMPARE(frozen.result.outcome, SyncOutcome::Done);
        // The four phase ends, and the first message of the interval.
        QVERIFY2(frozen.progress.size() <= 5, qPrintable(QString::number(frozen.progress.size())));
        SyncProgress lastCopy;
        for (const SyncProgress &p : frozen.progress) {
            if (p.phase == SyncPhase::Copying)
                lastCopy = p;
        }
        QCOMPARE(lastCopy.filesDone, 20);
        QCOMPARE(lastCopy.filesTotal, 20);
        QCOMPARE(lastCopy.bytesDone, qint64(50000));
        QCOMPARE(lastCopy.bytesTotal, qint64(50000));

        // With a free interval every chunk is announced, with the file being sent.
        cleanup();
        for (int i = 0; i < 3; ++i)
            put(lib, QStringLiteral("Music/f%1.mp3").arg(i), QByteArray(2500, 'x'));
        SyncRequest fast = request();
        fast.hooks.chunk = 1000;
        fast.hooks.progressIntervalMs = 0;
        const Outcome free = run(fast);
        QVERIFY(free.progress.size() > 9);
        bool sawCurrent = false;
        for (const SyncProgress &p : free.progress)
            sawCurrent = sawCurrent || p.current.startsWith(QLatin1String("Music/f"));
        QVERIFY(sawCurrent);
    }

    void stopInTheMiddleOfAFile()
    {
        put(lib, "Music/a.mp3", QByteArray(500, 'a'));
        put(lib, "Music/b.mp3", QByteArray(10000, 'b'));
        put(lib, "Music/c.mp3", QByteArray(500, 'c'));
        SyncWorker worker;
        SyncRequest req = request();
        req.hooks.chunk = 1024;
        SyncWorker *w = &worker;
        req.hooks.failWrite = [w](int n) {
            if (n == 3)
                w->stop();
            return QString();
        };
        const Outcome out = run(req, &worker);
        QCOMPARE(out.result.outcome, SyncOutcome::Stopped);
        QCOMPARE(content(ipod, "Music/a.mp3"), QByteArray(500, 'a'));
        QVERIFY(!exists(ipod, "Music/b.mp3"));
        QVERIFY(!exists(ipod, "Music/c.mp3"));
        QVERIFY(partFiles(ipod).isEmpty());
        QCOMPARE(out.result.copied, 1);
        QVERIFY(out.logs.last().startsWith(QLatin1String("sync stopped:")));
    }

    void unreadableSourceFailsAlone()
    {
#ifdef Q_OS_WIN
        QSKIP("no permissions to take away on Windows");
#endif
        put(lib, "Music/a.mp3", QByteArray(500, 'a'));
        put(lib, "Music/b.mp3", QByteArray(500, 'b'));
        const QString path = QDir(lib).filePath("Music/a.mp3");
        QVERIFY(QFile::setPermissions(path, QFileDevice::Permissions()));
        if (QFile(path).open(QIODevice::ReadOnly))
            QSKIP("the files are readable whatever their mode (root)");
        const Outcome out = run(request());
        QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        QCOMPARE(out.result.outcome, SyncOutcome::DoneWithErrors);
        QCOMPARE(out.result.failed, 1);
        QCOMPARE(out.result.failures.at(0).step, QStringLiteral("read"));
        QCOMPARE(out.result.failures.at(0).path, QStringLiteral("Music/a.mp3"));
        QCOMPARE(out.result.copied, 1);
        QVERIFY(exists(ipod, "Music/b.mp3"));
        QVERIFY(!exists(ipod, "Music/a.mp3"));
        QVERIFY(partFiles(ipod).isEmpty());
    }

    void oneFailedWriteIsOneFailure()
    {
        put(lib, "Music/a.mp3", QByteArray(500, 'a'));
        put(lib, "Music/b.mp3", QByteArray(500, 'b'));
        SyncRequest req = request();
        req.hooks.failWrite = [](int n) {
            return n == 1 ? QStringLiteral("Input/output error") : QString();
        };
        const Outcome out = run(req);
        QCOMPARE(out.result.outcome, SyncOutcome::DoneWithErrors);
        QCOMPARE(out.result.failed, 1);
        QCOMPARE(out.result.failures.at(0).step, QStringLiteral("write"));
        QCOMPARE(out.result.failures.at(0).error, QStringLiteral("Input/output error"));
        QCOMPARE(out.result.copied, 1);
        QVERIFY(partFiles(ipod).isEmpty());
        QVERIFY(out.logs.contains(QStringLiteral("file failed: write, Input/output error")));
    }

    void aFailedReplaceKeepsTheOldFile()
    {
        put(lib, "Music/a.mp3", QByteArray(2000, 'n'));
        put(ipod, "Music/a.mp3", QByteArray(100, 'o'), kTime.addDays(-3));
        SyncRequest req = request();
        req.hooks.failWrite = [](int) { return QStringLiteral("Input/output error"); };
        const Outcome out = run(req);
        QCOMPARE(out.result.failed, 1);
        QCOMPARE(out.result.replaced, 0);
        QCOMPARE(content(ipod, "Music/a.mp3"), QByteArray(100, 'o'));
        QVERIFY(partFiles(ipod).isEmpty());
    }

    void aRowOfFailuresEndsTheRun()
    {
        for (int i = 0; i < 10; ++i)
            put(lib, QStringLiteral("Music/f%1.mp3").arg(i, 2, 10, QLatin1Char('0')),
                QByteArray(100, 'x'));
        SyncRequest req = request();
        req.hooks.failWrite = [](int) { return QStringLiteral("Read-only file system"); };
        const Outcome out = run(req);
        QCOMPARE(out.result.outcome, SyncOutcome::TooManyErrors);
        QCOMPARE(out.result.failed, kFailStreak);
        QVERIFY(partFiles(ipod).isEmpty());
    }

    void aFullVolumeEndsTheRun()
    {
        for (int i = 0; i < 4; ++i)
            put(lib, QStringLiteral("Music/f%1.mp3").arg(i), QByteArray(100, 'x'));
        std::atomic<bool> full{false};
        SyncRequest req = request();
        req.target.freeBytes = [&full] { return full ? qint64(10) : kSpaceMargin * 4; };
        req.hooks.failWrite = [&full](int) {
            full = true;
            return QStringLiteral("No space left on device");
        };
        const Outcome out = run(req);
        QCOMPARE(out.result.outcome, SyncOutcome::Full);
        QCOMPARE(out.result.failed, 1);
        QVERIFY(partFiles(ipod).isEmpty());
    }

    void anIpodThatLeavesEndsTheRun()
    {
        for (int i = 0; i < 4; ++i)
            put(lib, QStringLiteral("Music/f%1.mp3").arg(i), QByteArray(100, 'x'));
        std::atomic<int> writes{0};
        const QString root = ipod;
        SyncRequest req = request();
        req.hooks.failWrite = [&writes, root](int n) {
            writes = n;
            if (n == 2)
                QDir(root).removeRecursively();
            return QString();
        };
        const Outcome out = run(req);
        QCOMPARE(out.result.outcome, SyncOutcome::DeviceGone);
        QCOMPARE(writes.load(), 2);
        QCOMPARE(out.result.failed, 0);
        QVERIFY(!QFileInfo::exists(ipod));
        QVERIFY(out.logs.last().startsWith(QLatin1String("sync device-gone:")));
    }

    void aLeftoverIsRemovedByTheNextRun()
    {
        put(lib, "Music/a.mp3", QByteArray(100, 'a'));
        put(ipod, "Music/.b.mp3.tacetos-part", QByteArray(50, 'p'));
        put(ipod, "Playlists/.l.m3u.tacetos-part", QByteArray(50, 'p'));
        const Outcome out = run(request()); // the mirror is off
        QCOMPARE(out.result.outcome, SyncOutcome::Done);
        QCOMPARE(out.result.leftoversRemoved, 2);
        QVERIFY(partFiles(ipod).isEmpty());
    }

    void theRemovalsShownAreTheRemovalsMade()
    {
        put(lib, "Music/a.mp3", QByteArray(100, 'a'));
        put(ipod, "Music/old.mp3", QByteArray(10, 'o'));
        put(ipod, "Music/old2.mp3", QByteArray(10, 'o'));
        SyncRequest req = request();
        req.mirror = true;
        const SyncPlan shown = planSync(listLibrary(lib), listIpod(ipod), true);
        req.shown = shown;
        // A file of the mirror's list was removed on the iPod after the preview.
        QVERIFY(QFile::remove(QDir(ipod).filePath("Music/old2.mp3")));
        const Outcome refused = run(req);
        QCOMPARE(refused.result.outcome, SyncOutcome::Refused);
        QCOMPARE(refused.result.reason, QStringLiteral("plan-changed"));
        QVERIFY(!exists(ipod, "Music/a.mp3"));
        QVERIFY(exists(ipod, "Music/old.mp3"));
        QCOMPARE(refused.result.plan.removals.size(), 1);

        // Only the copies changed: the new plan is run.
        put(ipod, "Music/old2.mp3", QByteArray(10, 'o'));
        const SyncPlan shown2 = planSync(listLibrary(lib), listIpod(ipod), true);
        req.shown = shown2;
        put(lib, "Music/b.mp3", QByteArray(100, 'b'));
        const Outcome ran = run(req);
        QCOMPARE(ran.result.outcome, SyncOutcome::Done);
        QCOMPARE(ran.result.copied, 2);
        QCOMPARE(ran.result.removed, 2);
    }

    void refusals()
    {
        put(lib, "Music/a.mp3", QByteArray(1000, 'a'));
        SyncRequest small = request();
        small.target.freeBytes = [] { return qint64(1000); };
        const Outcome space = run(small);
        QCOMPARE(space.result.outcome, SyncOutcome::Refused);
        QCOMPARE(space.result.reason, QStringLiteral("no-space"));
        QVERIFY(space.result.missing > 0);
        QVERIFY(!exists(ipod, "Music/a.mp3"));
        QVERIFY(!QFileInfo(QDir(ipod).filePath("Music")).isDir());

        SyncRequest noLibrary = request();
        noLibrary.libraryRoot = QDir(lib).filePath("missing");
        QCOMPARE(run(noLibrary).result.reason, QStringLiteral("library-unavailable"));

        SyncRequest gone = request();
        gone.target.stillThere = [] { return false; };
        QCOMPARE(run(gone).result.reason, QStringLiteral("ipod-not-ready"));
        SyncRequest noMount = request();
        noMount.mountPoint = QDir(ipod).filePath("missing");
        QCOMPARE(run(noMount).result.reason, QStringLiteral("ipod-not-ready"));
    }

    void theJournalHoldsNoName()
    {
        put(lib, "Music/SecretArtist/secret-song.mp3", QByteArray(100, 'a'));
        put(lib, "Music/SecretArtist/other.mp3", QByteArray(100, 'b'));
        SyncRequest req = request();
        req.hooks.failWrite = [](int n) {
            return n == 1 ? QStringLiteral("Input/output error") : QString();
        };
        const Outcome out = run(req);
        QVERIFY(out.logs.first().startsWith(QLatin1String("plan:")));
        QVERIFY(out.logs.contains(QStringLiteral("sync start")));
        for (const QString &line : out.logs) {
            QVERIFY2(!line.contains(QLatin1String("Secret"), Qt::CaseInsensitive),
                     qPrintable(line));
            QVERIFY2(!line.contains(QLatin1String("secret"), Qt::CaseInsensitive),
                     qPrintable(line));
        }
        QVERIFY(out.logs.last().startsWith(QLatin1String("sync done-with-errors:")));
    }

private:
    SyncRequest request() const
    {
        SyncRequest req;
        req.libraryRoot = lib;
        req.mountPoint = ipod;
        req.hooks.clock = nullptr;
        req.target.freeBytes = [] { return Q_INT64_C(1) << 40; };
        return req;
    }

    Outcome run(const SyncRequest &req, SyncWorker *given = nullptr)
    {
        SyncWorker local;
        SyncWorker &worker = given ? *given : local;
        Outcome out;
        connect(&worker, &SyncWorker::syncProgress, this,
                [&out](const SyncProgress &p) { out.progress.append(p); });
        connect(&worker, &SyncWorker::logLine, this,
                [&out](Level, const QString &text) { out.logs.append(text); });
        QSignalSpy finished(&worker, &SyncWorker::syncFinished);
        if (!worker.start(req)) {
            QTest::qFail("the worker did not start", __FILE__, __LINE__);
            return out;
        }
        worker.wait();
        QCoreApplication::processEvents();
        if (finished.count() != 1) {
            QTest::qFail("no syncFinished", __FILE__, __LINE__);
            return out;
        }
        out.result = finished.at(0).at(0).value<SyncResult>();
        disconnect(&worker, nullptr, this, nullptr);
        return out;
    }

    QTemporaryDir m_library;
    QTemporaryDir m_ipod;
    QString lib;
    QString ipod;
};

QTEST_GUILESS_MAIN(TestSyncCopy)
#include "tst_sync_copy.moc"
