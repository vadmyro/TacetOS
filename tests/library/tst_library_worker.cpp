// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Worker" of docs/specs/library.md section 12: the progress of both phases, a stop in the
// middle, two requests that give two scans and not three, a job between two files of a scan,
// the root removed during the walk and a missing root. The tracks are files of one byte in a
// QTemporaryDir, read by a reader given by the test, with a clock given by the test.

#include "cache.h"
#include "libraryconstants.h"
#include "worker.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <atomic>
#include <memory>
#include <mutex>

using namespace tacetos::library;

namespace {

void writeFile(const QString &root, const QString &relative)
{
    const QString path = QDir(root).filePath(relative);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("x");
}

TrackInfo fakeRead(const QString &path)
{
    TrackInfo info;
    info.status = ReadStatus::Ok;
    info.title = QFileInfo(path).completeBaseName();
    return info;
}

} // namespace

class TestLibraryWorker : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    QString m_root;
    QString m_cacheFile;

    void makeFiles(int count)
    {
        for (int i = 1; i <= count; ++i)
            writeFile(m_root, QStringLiteral("Music/Album/%1.mp3").arg(i, 2, 10, QLatin1Char('0')));
    }

    WorkerOptions options() const
    {
        WorkerOptions options;
        options.root = m_root;
        options.cacheFile = m_cacheFile;
        options.read = fakeRead;
        return options;
    }

    int cachedTracks() const
    {
        LibraryCache cache;
        if (!cache.openReader(m_cacheFile))
            return -1;
        return cache.trackCount();
    }

private slots:
    void init()
    {
        m_dir.remove();
        m_dir = QTemporaryDir();
        QVERIFY(m_dir.isValid());
        m_root = m_dir.filePath("library");
        m_cacheFile = m_dir.filePath("data/library/cache.sqlite");
        QVERIFY(QDir().mkpath(m_root));
    }

    void progressOfBothPhases()
    {
        makeFiles(5);
        // A clock that never moves: after the first signal of a phase only its end is sent.
        qint64 fixed = 0;
        WorkerOptions opts = options();
        opts.clock = [&fixed] { return fixed; };
        LibraryWorker worker(opts);
        QSignalSpy progress(&worker, &LibraryWorker::scanProgress);
        QSignalSpy finished(&worker, &LibraryWorker::scanFinished);
        worker.start();
        worker.requestScan(QStringLiteral("start"));
        QTRY_COMPARE(finished.count(), 1);

        const auto result = finished.at(0).at(0).value<ScanResult>();
        QCOMPARE(result.outcome, ScanOutcome::Done);
        QCOMPARE(result.counts.listed, 5);
        QCOMPARE(result.counts.added, 5);
        QCOMPARE(progress.count(), 3);
        QCOMPARE(progress.at(0).at(0).value<ScanPhase>(), ScanPhase::Listing);
        QCOMPARE(progress.at(0).at(1).toInt(), 1);
        QCOMPARE(progress.at(1).at(0).value<ScanPhase>(), ScanPhase::Listing);
        QCOMPARE(progress.at(1).at(1).toInt(), 5);
        QCOMPARE(progress.at(1).at(2).toInt(), 0);
        QCOMPARE(progress.at(2).at(0).value<ScanPhase>(), ScanPhase::Reading);
        QCOMPARE(progress.at(2).at(1).toInt(), 5);
        QCOMPARE(progress.at(2).at(2).toInt(), 5);
    }

    void progressFollowsTheInterval()
    {
        makeFiles(5);
        // A clock that moves a whole interval at each look: every signal goes out.
        std::atomic<qint64> time{0};
        WorkerOptions opts = options();
        opts.clock = [&time] { return time.fetch_add(1000); };
        LibraryWorker worker(opts);
        QSignalSpy progress(&worker, &LibraryWorker::scanProgress);
        QSignalSpy finished(&worker, &LibraryWorker::scanFinished);
        worker.start();
        worker.requestScan(QStringLiteral("start"));
        QTRY_COMPARE(finished.count(), 1);
        // 5 found, the end of the listing, 5 read.
        QCOMPARE(progress.count(), 11);
    }

    void nothingToReadHasNoReadingPhase()
    {
        makeFiles(3);
        LibraryWorker worker(options());
        QSignalSpy progress(&worker, &LibraryWorker::scanProgress);
        QSignalSpy finished(&worker, &LibraryWorker::scanFinished);
        worker.start();
        worker.requestScan(QStringLiteral("start"));
        QTRY_COMPARE(finished.count(), 1);
        progress.clear();
        worker.requestScan(QStringLiteral("request"));
        QTRY_COMPARE(finished.count(), 2);
        const auto result = finished.at(1).at(0).value<ScanResult>();
        QCOMPARE(result.counts.unchanged, 3);
        for (const QList<QVariant> &signal : progress)
            QCOMPARE(signal.at(0).value<ScanPhase>(), ScanPhase::Listing);
    }

    void stopInTheMiddle()
    {
        makeFiles(10);
        WorkerOptions opts = options();
        LibraryWorker *workerPtr = nullptr;
        std::atomic<int> reads{0};
        opts.read = [&](const QString &path) {
            if (++reads == 3)
                workerPtr->stopScan();
            return fakeRead(path);
        };
        LibraryWorker worker(opts);
        workerPtr = &worker;
        QSignalSpy finished(&worker, &LibraryWorker::scanFinished);
        worker.start();
        worker.requestScan(QStringLiteral("start"));
        QTRY_COMPARE(finished.count(), 1);
        const auto result = finished.at(0).at(0).value<ScanResult>();
        QCOMPARE(result.outcome, ScanOutcome::Stopped);
        // The scan stops after the file it is reading, and keeps what it read.
        QCOMPARE(reads.load(), 3);
        QCOMPARE(result.counts.added, 3);
        QCOMPARE(cachedTracks(), 3);
    }

    void twoRequestsGiveTwoScans()
    {
        makeFiles(3);
        WorkerOptions opts = options();
        LibraryWorker *workerPtr = nullptr;
        std::atomic<int> reads{0};
        opts.read = [&](const QString &path) {
            if (++reads == 1) {
                workerPtr->requestScan(QStringLiteral("x"));
                workerPtr->requestScan(QStringLiteral("y"));
            }
            return fakeRead(path);
        };
        LibraryWorker worker(opts);
        workerPtr = &worker;
        QSignalSpy started(&worker, &LibraryWorker::scanStarted);
        QSignalSpy finished(&worker, &LibraryWorker::scanFinished);
        worker.start();
        worker.requestScan(QStringLiteral("start"));
        QTRY_COMPARE(finished.count(), 2);
        QTest::qWait(50);
        QCOMPARE(finished.count(), 2);
        QCOMPARE(started.count(), 2);
        QCOMPARE(started.at(0).at(0).toString(), QStringLiteral("start"));
        // The reason of the last request.
        QCOMPARE(started.at(1).at(0).toString(), QStringLiteral("y"));
    }

    void requestsBeforeStartMakeOneScan()
    {
        makeFiles(2);
        LibraryWorker worker(options());
        QSignalSpy started(&worker, &LibraryWorker::scanStarted);
        QSignalSpy finished(&worker, &LibraryWorker::scanFinished);
        worker.requestScan(QStringLiteral("start"));
        worker.requestScan(QStringLiteral("folder"));
        worker.start();
        QTRY_COMPARE(finished.count(), 1);
        QTest::qWait(50);
        QCOMPARE(started.count(), 1);
        QCOMPARE(started.at(0).at(0).toString(), QStringLiteral("folder"));
    }

    void jobRunsBetweenTwoFiles()
    {
        makeFiles(4);
        WorkerOptions opts = options();
        LibraryWorker *workerPtr = nullptr;
        std::mutex lock;
        QStringList order;
        const auto note = [&](const QString &text) {
            std::lock_guard<std::mutex> guard(lock);
            order << text;
        };
        std::atomic<int> reads{0};
        opts.read = [&](const QString &path) {
            const int n = ++reads;
            note(QStringLiteral("read %1").arg(n));
            if (n == 2) {
                workerPtr->runJob([&](LibraryCache &cache, const QString &root) {
                    // The job sees the cache of the scan and the root.
                    note(QStringLiteral("job %1 %2")
                             .arg(cache.trackCount())
                             .arg(root == m_root ? QStringLiteral("root") : QStringLiteral("?")));
                });
            }
            return fakeRead(path);
        };
        LibraryWorker worker(opts);
        workerPtr = &worker;
        QSignalSpy finished(&worker, &LibraryWorker::scanFinished);
        QSignalSpy job(&worker, &LibraryWorker::jobFinished);
        worker.start();
        worker.requestScan(QStringLiteral("start"));
        QTRY_COMPARE(finished.count(), 1);
        QCOMPARE(job.count(), 1);
        QVERIFY(job.at(0).at(1).toBool());
        // The job waits for the file being read, then goes before the next one. The first
        // file is in the transaction that the job shares, so it counts the two read.
        QCOMPARE(order, (QStringList{QStringLiteral("read 1"), QStringLiteral("read 2"),
                                     QStringLiteral("job 2 root"), QStringLiteral("read 3"),
                                     QStringLiteral("read 4")}));
        QCOMPARE(cachedTracks(), 4);
    }

    void jobOnItsOwnRuns()
    {
        makeFiles(1);
        LibraryWorker worker(options());
        QSignalSpy job(&worker, &LibraryWorker::jobFinished);
        std::atomic<bool> ran{false};
        worker.start();
        const quint64 id = worker.runJob([&](LibraryCache &, const QString &) { ran = true; });
        QTRY_COMPARE(job.count(), 1);
        QCOMPARE(job.at(0).at(0).toULongLong(), id);
        QVERIFY(ran);
    }

    void rootRemovedDuringTheWalkDeletesNothing()
    {
        makeFiles(6);
        WorkerOptions opts = options();
        std::atomic<bool> arm{false};
        QString root = m_root;
        opts.found = [&](int count) {
            if (arm && count == 3)
                QDir(root).removeRecursively();
        };
        LibraryWorker worker(opts);
        QSignalSpy finished(&worker, &LibraryWorker::scanFinished);
        QSignalSpy missing(&worker, &LibraryWorker::folderMissing);
        worker.start();
        worker.requestScan(QStringLiteral("start"));
        QTRY_COMPARE(finished.count(), 1);
        QCOMPARE(cachedTracks(), 6);

        arm = true;
        worker.requestScan(QStringLiteral("request"));
        QTRY_COMPARE(finished.count(), 2);
        const auto result = finished.at(1).at(0).value<ScanResult>();
        QCOMPARE(result.outcome, ScanOutcome::Failed);
        QCOMPARE(result.error, QStringLiteral("folder-missing"));
        QCOMPARE(result.counts.removed, 0);
        QCOMPARE(missing.count(), 1);
        QCOMPARE(cachedTracks(), 6);
    }

    void missingRootCreatesNothing()
    {
        const QString gone = m_dir.filePath("not-there");
        WorkerOptions opts = options();
        opts.root = gone;
        LibraryWorker worker(opts);
        QSignalSpy finished(&worker, &LibraryWorker::scanFinished);
        QSignalSpy missing(&worker, &LibraryWorker::folderMissing);
        QSignalSpy back(&worker, &LibraryWorker::folderBack);
        QSignalSpy job(&worker, &LibraryWorker::jobFinished);
        worker.start();
        std::atomic<bool> ran{false};
        worker.runJob([&](LibraryCache &, const QString &) { ran = true; });
        worker.requestScan(QStringLiteral("start"));
        QTRY_COMPARE(finished.count(), 1);
        const auto result = finished.at(0).at(0).value<ScanResult>();
        QCOMPARE(result.outcome, ScanOutcome::Failed);
        QCOMPARE(result.error, QStringLiteral("folder-missing"));
        QCOMPARE(job.count(), 1);
        QVERIFY(!job.at(0).at(1).toBool());
        QVERIFY(!ran);
        QCOMPARE(missing.count(), 1);
        QVERIFY(!QFileInfo::exists(gone));
        QVERIFY(!QFileInfo::exists(m_cacheFile));

        // The folder comes back: the next scan notes it and works.
        writeFile(gone, QStringLiteral("Music/a.mp3"));
        worker.requestScan(QStringLiteral("window"));
        QTRY_COMPARE(finished.count(), 2);
        QCOMPARE(finished.at(1).at(0).value<ScanResult>().outcome, ScanOutcome::Done);
        QCOMPARE(back.count(), 1);
    }

    void stopDropsTheQueuedScan()
    {
        makeFiles(4);
        WorkerOptions opts = options();
        LibraryWorker *workerPtr = nullptr;
        std::atomic<int> reads{0};
        opts.read = [&](const QString &path) {
            if (++reads == 1) {
                workerPtr->requestScan(QStringLiteral("again"));
                workerPtr->stopScan();
            }
            return fakeRead(path);
        };
        LibraryWorker worker(opts);
        workerPtr = &worker;
        QSignalSpy finished(&worker, &LibraryWorker::scanFinished);
        worker.start();
        worker.requestScan(QStringLiteral("start"));
        QTRY_COMPARE(finished.count(), 1);
        QTest::qWait(50);
        QCOMPARE(finished.count(), 1);
        QCOMPARE(finished.at(0).at(0).value<ScanResult>().outcome, ScanOutcome::Stopped);
    }

    void destructorStopsALongScan()
    {
        makeFiles(20);
        WorkerOptions opts = options();
        std::atomic<int> reads{0};
        opts.read = [&](const QString &path) {
            ++reads;
            QThread::msleep(20);
            return fakeRead(path);
        };
        {
            LibraryWorker worker(opts);
            worker.start();
            worker.requestScan(QStringLiteral("start"));
            QTRY_VERIFY(reads.load() >= 1);
        }
        QVERIFY(reads.load() < 20);
    }
};

QTEST_GUILESS_MAIN(TestLibraryWorker)
#include "tst_library_worker.moc"
