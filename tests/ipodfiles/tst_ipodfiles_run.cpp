// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "fakevolume.h"

#include <QSignalSpy>
#include <QtTest>
#include <worker.h>

using namespace tacetos;
using namespace tacetos::ipodfiles;
using fake::op;
using Kind = OperationKind;
using sync::SyncOutcome;

class TestIpodFilesRun : public QObject
{
    Q_OBJECT

    QStringList m_lines; // every journal line of these tests

    FilesResult run(const FilesRequest &request)
    {
        FilesWorker worker;
        QSignalSpy finished(&worker, &FilesWorker::filesFinished);
        QSignalSpy lines(&worker, &FilesWorker::logLine);
        if (!worker.start(request))
            qFatal("not started");
        worker.wait();
        for (const QList<QVariant> &line : lines)
            m_lines << line.at(1).toString();
        if (finished.size() != 1)
            qFatal("not finished");
        // No temporary QVariant here: GCC 13 reports a false array-bounds error on it.
        return finished.at(0).at(0).value<FilesResult>();
    }

    static FilesRequest request(const fake::Volume &v, const FilesOperation &operation)
    {
        FilesRequest out;
        out.mountPoint = v.ipod.path();
        out.check = checkOperation(operation, v.volume());
        if (!out.check.ok())
            qFatal("refused");
        return out;
    }

    // `count` files of `size` bytes in the folder `Quux` of the computer.
    static FilesOperation copyOf(const fake::Volume &v, int count, int size = 10)
    {
        for (int i = 0; i < count; ++i)
            fake::write(v.pc(QStringLiteral("Quux/f%1.mp3").arg(i, 2, 10, QLatin1Char('0'))),
                        QByteArray(size, 'x'));
        return op(Kind::CopyIn, {v.pc("Quux")}, "Notes");
    }

private slots:
    void changes()
    {
        fake::Volume v;
        QCOMPARE(run(request(v, op(Kind::NewFolder, {}, "Notes", "Zorglub"))).outcome,
                 SyncOutcome::Done);
        QVERIFY(QFileInfo(v.at("Notes/Zorglub")).isDir());
        const FilesRequest rename =
            request(v, op(Kind::Rename, {"Notes/readme.txt"}, "", "ReadMe.txt"));
        QCOMPARE(run(rename).done, 1);
        QCOMPARE(QDir(v.at("Notes")).entryList(QDir::Files), QStringList{"ReadMe.txt"});
        QCOMPARE(
            run(request(v, op(Kind::Move, {"Music/Zorglub", "Notes/ReadMe.txt"}, "Podcasts"))).done,
            2);
        QVERIFY(QFile::exists(v.at("Podcasts/Zorglub/Quux/one.mp3")));
        QVERIFY(QFile::exists(v.at("Podcasts/ReadMe.txt")));
        const FilesResult removed = run(request(v, op(Kind::Delete, {"Podcasts/Zorglub"})));
        QCOMPARE(removed.outcome, SyncOutcome::Done);
        QCOMPARE(removed.done, 4);
        QVERIFY(!QFile::exists(v.at("Podcasts/Zorglub")));
    }

    void caseRenameGoesThroughItsOwnName()
    {
        // A folder already under the name in between makes the first step fail.
        fake::Volume v;
        const FilesRequest rename = request(v, op(Kind::Rename, {"Notes"}, "", "NOTES"));
        fake::write(v.at("NOTES.tacetos-case/x"));
        const FilesResult result = run(rename);
        QCOMPARE(result.failures.value(0).step, QStringLiteral("rename"));
        QVERIFY(QFile::exists(v.at("Notes/readme.txt")));
    }

    void copyKeepsTimesAndReplaces()
    {
        fake::Volume v;
        FilesOperation copy = copyOf(v, 2);
        const QDateTime time = QDateTime::currentDateTime().addDays(-30);
        QFile source(v.pc("Quux/f00.mp3"));
        QVERIFY(source.open(QIODevice::ReadWrite));
        QVERIFY(source.setFileTime(time, QFileDevice::FileModificationTime));
        source.close();
        const FilesResult result = run(request(v, copy));
        QCOMPARE(result.outcome, SyncOutcome::Done);
        QCOMPARE(result.done, 2);
        QCOMPARE(result.bytesWritten, 20);
        const QDateTime written = QFileInfo(v.at("Notes/Quux/f00.mp3")).lastModified();
        QVERIFY(qAbs(written.msecsTo(time)) <= 2000);
        fake::write(v.pc("Quux/f00.mp3"), "new");
        copy.replace = true;
        QCOMPARE(run(request(v, copy)).done, 2);
        QCOMPARE(QFileInfo(v.at("Notes/Quux/f00.mp3")).size(), 3);
    }

    void progress()
    {
        fake::Volume v;
        FilesRequest r = request(v, copyOf(v, 1, 40));
        qint64 now = 0;
        r.hooks.clock = [&now] { return now; };
        r.hooks.chunk = 1;
        r.hooks.progressIntervalMs = 1000;
        r.hooks.failWrite = [&now](int) {
            now += 100;
            return QString();
        };
        FilesWorker worker;
        QList<qint64> times;
        connect(
            &worker, &FilesWorker::filesProgress, &worker, [&] { times << now; },
            Qt::DirectConnection);
        QVERIFY(worker.start(r));
        worker.wait();
        QCOMPARE(times, (QList<qint64>{500, 1500, 2500, 3500}));
    }

    void stopRemovesThePartFile()
    {
        fake::Volume v;
        FilesRequest r = request(v, copyOf(v, 2, 10));
        r.hooks.chunk = 2;
        FilesWorker worker;
        r.hooks.failWrite = [&worker](int n) {
            if (n == 7) // in the second file
                worker.stop();
            return QString();
        };
        QSignalSpy finished(&worker, &FilesWorker::filesFinished);
        QVERIFY(worker.start(r));
        worker.wait();
        QCOMPARE(finished.size(), 1);
        QCOMPARE(finished.at(0).at(0).value<FilesResult>().outcome, SyncOutcome::Stopped);
        QCOMPARE(fake::listing(v.at("Notes/Quux")), QStringList{"f00.mp3:10"});
    }

    void failures_data()
    {
        QTest::addColumn<int>("failing");
        QTest::addColumn<qint64>("free");
        QTest::addColumn<int>("outcome");
        QTest::addColumn<int>("failed");
        const qint64 room = Q_INT64_C(1) << 30;
        QTest::newRow("one") << 1 << room << int(SyncOutcome::DoneWithErrors) << 1;
        QTest::newRow("streak") << 99 << room << int(SyncOutcome::TooManyErrors)
                                << sync::kFailStreak;
        QTest::newRow("full") << 99 << qint64(0) << int(SyncOutcome::Full) << 1;
    }

    void failures()
    {
        QFETCH(int, failing);
        QFETCH(qint64, free);
        QFETCH(int, outcome);
        QFETCH(int, failed);
        fake::Volume v;
        FilesRequest r = request(v, copyOf(v, 8));
        r.target.freeBytes = [free] { return free; };
        r.hooks.failWrite = [failing](int n) {
            return n <= failing ? QStringLiteral("injected") : QString();
        };
        const FilesResult result = run(r);
        QCOMPARE(int(result.outcome), outcome);
        QCOMPARE(result.failed, failed);
        QCOMPARE(result.failures.first().step, QStringLiteral("write"));
        QCOMPARE(QDir(v.at("Notes/Quux")).entryList(QDir::Files | QDir::Hidden).size(),
                 outcome == int(SyncOutcome::DoneWithErrors) ? 7 : 0);
    }

    void deviceGone()
    {
        fake::Volume v;
        FilesRequest r = request(v, copyOf(v, 4));
        bool there = true;
        int writes = 0;
        r.target.stillThere = [&there] { return there; };
        r.hooks.failWrite = [&](int n) {
            writes = n;
            there = n < 2;
            return there ? QString() : QStringLiteral("injected");
        };
        const FilesResult result = run(r);
        QCOMPARE(result.outcome, SyncOutcome::DeviceGone);
        QCOMPARE(result.failed, 0);
        QCOMPARE(writes, 2);
    }

    void journalHoldsNoName()
    {
        fake::Volume v;
        FilesVolume volume = v.volume();
        const OperationCheck refused =
            checkOperation(op(Kind::Delete, {"iPod_Control/Music"}), volume);
        m_lines << refusalLogText(refused);
        QCOMPARE(m_lines.last(), QStringLiteral("delete refused: protected (apple-folder)"));
        QVERIFY(m_lines.contains("copy-in: 1 entries, 2 files, 20 bytes, library none"));
        for (const QString &line : std::as_const(m_lines)) {
            for (const char *name :
                 {"Zorglub", "Quux", "readme", "Notes", "f00", "iPod_Control", "Podcasts", "Music"})
                QVERIFY2(!line.contains(QLatin1String(name), Qt::CaseInsensitive),
                         qPrintable(line));
        }
    }
};

QTEST_GUILESS_MAIN(TestIpodFilesRun)
#include "tst_ipodfiles_run.moc"
