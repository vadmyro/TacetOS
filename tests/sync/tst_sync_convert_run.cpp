// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Sync" of docs/specs/sync.md section 17.9, on a fake iPod (a temporary folder). The runs
// that convert need ffmpeg and are skipped without it.

#include "plan.h"
#include "runner.h"
#include "sources.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>
#include <memory>

using namespace tacetos::sync;

namespace {

const QDateTime kTime = QDateTime(QDate(2021, 3, 4), QTime(10, 20, 30), QTimeZone::UTC);

void put(const QString &path, const QByteArray &content, const QDateTime &time = kTime)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
    QVERIFY(file.flush());
    QVERIFY(file.setFileTime(time, QFileDevice::FileModificationTime));
}

struct Outcome
{
    SyncResult result;
    QList<SyncPhase> phases;
};

} // namespace

class TestSyncConvertRun : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_folder = std::make_unique<QTemporaryDir>();
        QVERIFY(m_folder->isValid());
        QVERIFY(QDir().mkpath(lib()));
        QVERIFY(QDir().mkpath(ipod()));
    }

    void unknownSizeIsComparedByTimesAlone()
    {
        put(lib("Music/a.flac"), QByteArray(5000, 'f'));
        put(ipod("Music/a.mp3"), QByteArray(10, 'm'));
        SyncPlan plan = planned({true, true}, false);
        QCOMPARE(plan.same, 1);
        QCOMPARE(plan.sameKeys.size(), 1);
        QVERIFY(plan.replaces.isEmpty());

        put(ipod("Music/a.mp3"), QByteArray(10, 'm'), kTime.addDays(-3));
        plan = planned({true, true}, false);
        QCOMPARE(plan.replaces.size(), 1);
        QVERIFY(plan.replaces.first().estimated);
        QVERIFY(plan.hasEstimate());
        QCOMPARE(plan.toConvert(), 1);
        QCOMPARE(plan.bytesToSend, qint64(5000)); // no duration: the size of the original
    }

    void clashAndNoConverterAreSkippedAndNothingOfThemIsRemoved()
    {
        put(lib("Music/a.flac"), QByteArray(50, 'f'));
        put(lib("Music/a.mp3"), QByteArray(40, 'm'));
        put(lib("Music/b.flac"), QByteArray(50, 'f'));
        put(ipod("Music/b.mp3"), QByteArray(10, 'm'));
        const SyncPlan plan = planned({true, false}, true);
        QCOMPARE(plan.skippedCount(SkipReason::ConvertClash), 1);
        QCOMPARE(plan.skippedCount(SkipReason::NoConverter), 1);
        QCOMPARE(plan.copies.size(), 1);
        QCOMPARE(plan.copies.first().path, QStringLiteral("Music/a.mp3"));
        QVERIFY(plan.copies.first().key.isEmpty());
        QVERIFY(plan.removals.isEmpty());
        QCOMPARE(skippedLogText(plan), QStringLiteral("skipped: 1 convert-clash, 1 no-converter"));
    }

    void convertsBeforeAnyWriteThenMovesTheNamesBack()
    {
        if (!makeFlac("Music/a.flac"))
            QSKIP("no ffmpeg with libmp3lame");
        QStringList steps;
        SyncRequest req = request();
        req.hooks.step = [&](const QString &step) {
            if (step == QLatin1String("convert"))
                QVERIFY(!QFileInfo::exists(ipod("Music")));
            steps.append(step);
        };
        Outcome out = run(req);
        QCOMPARE(out.result.outcome, SyncOutcome::Done);
        QCOMPARE(steps.first(), QStringLiteral("convert"));
        QVERIFY(out.phases.contains(SyncPhase::Converting));
        QVERIFY(out.phases.indexOf(SyncPhase::Converting) <
                out.phases.indexOf(SyncPhase::Cleaning));
        QCOMPARE(out.result.converted, 1);
        QCOMPARE(out.result.copied, 1);
        QVERIFY(QFileInfo::exists(ipod("Music/a.mp3")));
        QVERIFY(!QFileInfo::exists(ipod("Music/a.flac")));

        // The same again: nothing to convert, nothing to send.
        out = run(request());
        QCOMPARE(out.result.outcome, SyncOutcome::Done);
        QCOMPARE(out.result.converted + out.result.copied + out.result.replaced, 0);
        QCOMPARE(out.result.plan.same, 1);
    }

    void aReplaceIsDroppedOnceItsSizeIsKnown()
    {
        if (!makeFlac("Music/a.flac"))
            QSKIP("no ffmpeg with libmp3lame");
        QCOMPARE(run(request()).result.outcome, SyncOutcome::Done);

        // The index holds a wrong size and the copy is gone: a replace is planned.
        const SyncPlan first = planned({true, true}, true);
        QCOMPARE(first.sameKeys.size(), 1);
        const QString key = first.sameKeys.first();
        ConvertCache cache(convertFolder());
        cache.load();
        cache.setSize(key, 12);
        QVERIFY(cache.save());
        QVERIFY(QFile::remove(cache.filePath(key)));
        Outcome out = run(request());
        QCOMPARE(out.result.outcome, SyncOutcome::Done);
        QCOMPARE(out.result.converted, 1);
        QCOMPARE(out.result.replaced, 0);
        QCOMPARE(out.result.plan.same, 1);

        // Save space off, with the mirror: the names move back.
        SyncRequest off = request();
        off.saveSpace = false;
        out = run(off);
        QCOMPARE(out.result.outcome, SyncOutcome::Done);
        QVERIFY(QFileInfo::exists(ipod("Music/a.flac")));
        QVERIFY(!QFileInfo::exists(ipod("Music/a.mp3")));
    }

    void noSpaceOrNoIpodAfterTheConversionWritesNothing()
    {
        if (!makeFlac("Music/a.flac"))
            QSKIP("no ffmpeg with libmp3lame");
        SyncRequest req = request();
        bool converted = false;
        req.hooks.step = [&converted](const QString &) { converted = true; };
        req.target.freeBytes = [&converted] { return converted ? qint64(0) : Q_INT64_C(1) << 40; };
        Outcome out = run(req);
        QCOMPARE(out.result.outcome, SyncOutcome::Refused);
        QCOMPARE(out.result.reason, QStringLiteral("no-space"));
        QVERIFY(!QFileInfo::exists(ipod("Music")));
        // The copy stays in the cache.
        QCOMPARE(planned({true, true}, true).toConvert(), 0);

        QVERIFY(QDir(convertFolder()).removeRecursively());
        converted = false;
        req.target.freeBytes = {};
        req.target.stillThere = [&converted] { return !converted; };
        out = run(req);
        QCOMPARE(out.result.outcome, SyncOutcome::DeviceGone);
        QVERIFY(!QFileInfo::exists(ipod("Music")));
    }

    void aFailedConversionIsAFailedFile()
    {
        if (!makeFlac("Music/a.flac"))
            QSKIP("no ffmpeg with libmp3lame");
        put(lib("Music/broken.flac"), QByteArray(100, 'x'));
        const Outcome out = run(request());
        QCOMPARE(out.result.outcome, SyncOutcome::DoneWithErrors);
        QCOMPARE(out.result.failed, 1);
        QCOMPARE(out.result.failures.first().step, QStringLiteral("convert"));
        QCOMPARE(out.result.copied, 1);
        QVERIFY(!QFileInfo::exists(ipod("Music/broken.mp3")));
    }

private:
    QString lib(const QString &name = {}) const { return m_folder->filePath("library/" + name); }
    QString ipod(const QString &name = {}) const { return m_folder->filePath("ipod/" + name); }
    QString convertFolder() const { return m_folder->filePath(QStringLiteral("converted")); }

    SyncPlan planned(const SourceOptions &options, bool mirror) const
    {
        SyncListing library = listLibrary(lib());
        ConvertCache cache(convertFolder());
        cache.load();
        applyConversion(library, lib(), cache, options);
        return planSync(library, listIpod(ipod()), mirror);
    }

    bool makeFlac(const QString &name)
    {
        m_converter = findConverter();
        if (!m_converter.found())
            return false;
        QDir().mkpath(QFileInfo(lib(name)).absolutePath());
        QProcess process;
        process.start(m_converter.program,
                      {"-nostdin", "-loglevel", "error", "-f", "lavfi", "-i",
                       "sine=frequency=440:duration=1", "-c:a", "flac", lib(name)});
        return process.waitForFinished() && process.exitCode() == 0;
    }

    SyncRequest request() const
    {
        SyncRequest req;
        req.libraryRoot = lib();
        req.mountPoint = ipod();
        req.mirror = true;
        req.convertFolder = convertFolder();
        req.converter = m_converter;
        req.saveSpace = true;
        return req;
    }

    static Outcome run(const SyncRequest &request)
    {
        Outcome out;
        SyncWorker worker;
        QSignalSpy finished(&worker, &SyncWorker::syncFinished);
        connect(&worker, &SyncWorker::syncProgress, &worker,
                [&out](const SyncProgress &progress) { out.phases.append(progress.phase); });
        worker.start(request);
        if (finished.isEmpty())
            finished.wait(30000);
        if (!finished.isEmpty())
            out.result = finished.first().first().value<SyncResult>();
        return out;
    }

    std::unique_ptr<QTemporaryDir> m_folder;
    Converter m_converter;
};

QTEST_GUILESS_MAIN(TestSyncConvertRun)
#include "tst_sync_convert_run.moc"
