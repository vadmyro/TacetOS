// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "The step in the sync" of docs/specs/music-database.md section 14.3, on a fake iPod (a
// temporary folder).

#include "dbstats.h"
#include "runner.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

using namespace tacetos::sync;
using namespace tacetos::musicdb;

namespace {

const QDateTime kTime = QDateTime(QDate(2021, 3, 4), QTime(10, 20, 30), QTimeZone::UTC);
const QString kFirmware = QStringLiteral(".fw");

void le(QByteArray &out, quint32 value, int bytes)
{
    for (int i = 0; i < bytes; ++i)
        out.append(char((value >> (8 * i)) & 0xff));
}

// A valid WAV file of `seconds` seconds: the length tells the files apart.
QByteArray wav(int seconds)
{
    const quint32 data = 8000u * quint32(seconds);
    QByteArray out("RIFF");
    le(out, 36 + data, 4);
    out += "WAVEfmt ";
    le(out, 16, 4);
    le(out, 1, 2);
    le(out, 1, 2);
    le(out, 8000, 4);
    le(out, 8000, 4);
    le(out, 1, 2);
    le(out, 8, 2);
    out += "data";
    le(out, data, 4);
    out += QByteArray(int(data), char(128));
    return out;
}

void put(const QString &root, const QString &relative, const QByteArray &content)
{
    const QString path = QDir(root).filePath(relative);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
    QVERIFY(file.flush());
    QVERIFY(file.setFileTime(kTime, QFileDevice::FileModificationTime));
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

DbFiles readFiles(const QString &ipod)
{
    DbFiles files;
    for (const QString &name : buildDatabase({}).keys()) {
        QFile file(QDir(ipod).filePath(kFirmware + QLatin1Char('/') + name));
        if (file.open(QIODevice::ReadOnly))
            files.insert(name, file.readAll());
    }
    return files;
}

QStringList databasePaths(const QString &ipod)
{
    const ReadResult read = readDatabase(readFiles(ipod));
    QStringList paths;
    if (!read.ok)
        return paths;
    for (const DbTrack &track : read.database.tracks)
        paths.append(QString::fromUtf8(track.path()));
    return paths;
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
    QStringList logs;
};

} // namespace

class TestSyncDatabase : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(m_library.isValid());
        QVERIFY(m_ipod.isValid());
        lib = m_library.path();
        ipod = m_ipod.path();
        QDir().mkpath(QDir(ipod).filePath(kFirmware));
    }
    void cleanup()
    {
        QDir(lib).removeRecursively();
        QDir(ipod).removeRecursively();
        QDir().mkpath(lib);
        QDir().mkpath(ipod);
    }

    void writtenAfterTheRun()
    {
        put(lib, "Music/B/two.wav", wav(3));
        put(lib, "Music/A/one.wav", wav(1));
        put(lib, "Podcasts/p.wav", wav(2));
        const Outcome out = run(request());
        QCOMPARE(out.result.outcome, SyncOutcome::Done);
        QCOMPARE(out.result.database.state, DatabaseState::Written);
        QCOMPARE(out.result.database.tracks, 3);
        QCOMPARE(readFiles(ipod).size(), 11);
        QCOMPARE(databasePaths(ipod),
                 (QStringList{"/<HDD0>/Music/A/one.wav", "/<HDD0>/Music/B/two.wav",
                              "/<HDD0>/Podcasts/p.wav"}));
        QVERIFY(out.logs.filter(QStringLiteral("database: 3 tracks")).size() == 1);
        QVERIFY(partFiles(ipod).isEmpty());
    }

    void noPrefixOnTheNano2g()
    {
        put(lib, "Music/A/one.wav", wav(1));
        SyncRequest req = request();
        req.database.volumePrefix = false;
        QCOMPARE(run(req).result.database.state, DatabaseState::Written);
        QCOMPARE(databasePaths(ipod), (QStringList{"/Music/A/one.wav"}));
    }

    void secondRunWritesNothing()
    {
        put(lib, "Music/A/one.wav", wav(1));
        QCOMPARE(run(request()).result.database.state, DatabaseState::Written);
        const DbFiles before = readFiles(ipod);
        QMap<QString, QDateTime> times;
        for (const QString &name : before.keys())
            times.insert(name,
                         QFileInfo(QDir(ipod).filePath(kFirmware + "/" + name)).lastModified());
        QTest::qSleep(30);
        const Outcome out = run(request());
        QVERIFY(out.result.plan.isEmpty());
        QCOMPARE(out.result.database.state, DatabaseState::Unchanged);
        QCOMPARE(readFiles(ipod), before);
        for (const QString &name : before.keys())
            QCOMPARE(QFileInfo(QDir(ipod).filePath(kFirmware + "/" + name)).lastModified(),
                     times.value(name));
    }

    void removedDatabaseIsTheOnlyItem()
    {
        put(lib, "Music/A/one.wav", wav(1));
        QCOMPARE(run(request()).result.database.state, DatabaseState::Written);
        QVERIFY(QFile::remove(QDir(ipod).filePath(kFirmware + "/" + QString(DB_MASTER_FILE))));
        QStringList steps;
        SyncRequest req = request();
        req.hooks.step = [&steps](const QString &step) { steps.append(step); };
        const Outcome out = run(req);
        QVERIFY(out.result.plan.database);
        QVERIFY(!out.result.plan.isEmpty());
        QCOMPARE(out.result.copied + out.result.replaced + out.result.removed, 0);
        QCOMPARE(out.result.database.state, DatabaseState::Written);
        QCOMPARE(readFiles(ipod).size(), 11);
    }

    void statisticsAreKept()
    {
        put(lib, "Music/A/one.wav", wav(1));
        put(lib, "Music/A/two.wav", wav(4));
        SyncRequest req = request();
        req.mirror = true;
        QCOMPARE(run(req).result.database.state, DatabaseState::Written);
        // Statistics written into the old master, for the track of 4 seconds.
        ReadResult read = readDatabase(readFiles(ipod));
        QVERIFY(read.ok);
        for (DbTrack &track : read.database.tracks) {
            if (track.numbers[FieldLength] > 2000)
                track.numbers[FieldPlayCount] = 7;
        }
        const DbFiles edited = buildDatabase(read.database.tracks, read.database.header);
        for (auto it = edited.constBegin(); it != edited.constEnd(); ++it) {
            QFile file(QDir(ipod).filePath(kFirmware + "/" + it.key()));
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            file.write(it.value());
        }
        // A run that changed nothing keeps them.
        Outcome out = run(req);
        QCOMPARE(out.result.database.state, DatabaseState::Unchanged);
        QCOMPARE(readFiles(ipod), edited);
        // A run that renamed the file keeps them (artist, album, title and length).
        QVERIFY(QFile::rename(QDir(lib).filePath("Music/A/two.wav"),
                              QDir(lib).filePath("Music/A/deux.wav")));
        out = run(req);
        QCOMPARE(out.result.database.state, DatabaseState::Written);
        QCOMPARE(out.result.database.statisticsKept, 1);
        read = readDatabase(readFiles(ipod));
        QVERIFY(read.ok);
        int played = 0;
        for (const DbTrack &track : read.database.tracks) {
            if (track.path().endsWith("deux.wav")) {
                QCOMPARE(track.numbers[FieldPlayCount], 7);
                ++played;
            }
        }
        QCOMPARE(played, 1);
    }

    void temporaryFileGoneChangelogKept()
    {
        put(lib, "Music/A/one.wav", wav(1));
        put(ipod, kFirmware + "/" + QString(DB_TMP_FILE), "tmp");
        put(ipod, kFirmware + "/database_changelog.txt", "log");
        QCOMPARE(run(request()).result.database.state, DatabaseState::Written);
        QVERIFY(!exists(ipod, kFirmware + "/" + QString(DB_TMP_FILE)));
        QCOMPARE(content(ipod, kFirmware + "/database_changelog.txt"), QByteArray("log"));
    }

    void otherFilesAreReadThenTakenFromTheOldDatabase()
    {
        put(lib, "Music/A/one.wav", wav(1));
        put(ipod, "Music/Other/extra.wav", wav(2));
        Outcome out = run(request());
        QCOMPARE(out.result.database.readOnIpod, 1);
        QCOMPARE(out.result.database.fromOld, 0);
        QVERIFY(databasePaths(ipod).contains("/<HDD0>/Music/Other/extra.wav"));
        put(lib, "Music/A/new.wav", wav(3));
        out = run(request());
        QCOMPARE(out.result.database.state, DatabaseState::Written);
        QCOMPARE(out.result.database.fromOld, 1);
        QCOMPARE(out.result.database.readOnIpod, 0);
        QCOMPARE(databasePaths(ipod).size(), 3);
    }

    void ignoreAndUnignore()
    {
        put(ipod, "Music/Skip/x.wav", wav(1));
        put(ipod, "Music/Skip/database.ignore", "");
        put(ipod, "Music/Skip/Back/y.wav", wav(2));
        put(ipod, "Music/Skip/Back/database.unignore", "");
        put(ipod, "Music/Keep/z.wav", wav(3));
        const Outcome out = run(request());
        QCOMPARE(databasePaths(ipod),
                 (QStringList{"/<HDD0>/Music/Keep/z.wav", "/<HDD0>/Music/Skip/Back/y.wav"}));
        QVERIFY(!out.logs.filter(QStringLiteral("database left out: 1 ignored")).isEmpty());
    }

    void failedWriteLeavesNoMasterFile()
    {
        put(lib, "Music/A/one.wav", wav(1));
        SyncRequest req = request();
        // The copy is write 1: the third file of the database fails.
        req.hooks.failWrite = [](int n) { return n == 4 ? QStringLiteral("injected") : QString(); };
        const Outcome out = run(req);
        QCOMPARE(out.result.outcome, SyncOutcome::DoneWithErrors);
        QCOMPARE(out.result.database.state, DatabaseState::Failed);
        QVERIFY(out.result.database.reason.startsWith("write-failed"));
        QVERIFY(!exists(ipod, kFirmware + "/" + QString(DB_MASTER_FILE)));
        QVERIFY(partFiles(ipod).isEmpty());
        QCOMPARE(out.result.copied, 1);
        // The next run writes the whole database.
        const Outcome again = run(request());
        QCOMPARE(again.result.outcome, SyncOutcome::Done);
        QCOMPARE(again.result.database.state, DatabaseState::Written);
        QCOMPARE(readFiles(ipod).size(), 11);
    }

    void noSpaceWritesNothing()
    {
        put(lib, "Music/A/one.wav", wav(1));
        QCOMPARE(run(request()).result.database.state, DatabaseState::Written);
        const QString master = kFirmware + "/" + QString(DB_MASTER_FILE);
        const QByteArray text = content(ipod, kFirmware + "/" + dbTextFileName(FieldTitle));
        QVERIFY(QFile::remove(QDir(ipod).filePath(master)));
        SyncRequest req = request();
        req.target.freeBytes = [] { return qint64(1000); };
        const Outcome out = run(req);
        QCOMPARE(out.result.outcome, SyncOutcome::DoneWithErrors);
        QCOMPARE(out.result.database.state, DatabaseState::Failed);
        QVERIFY(out.result.database.reason.startsWith("no-space"));
        QVERIFY(!exists(ipod, master));
        QCOMPARE(content(ipod, kFirmware + "/" + dbTextFileName(FieldTitle)), text);
    }

    void noFirmwareFolderSkips()
    {
        put(lib, "Music/A/one.wav", wav(1));
        QVERIFY(QDir(QDir(ipod).filePath(kFirmware)).removeRecursively());
        const Outcome out = run(request());
        QCOMPARE(out.result.outcome, SyncOutcome::Done);
        QCOMPARE(out.result.database.state, DatabaseState::Skipped);
        QCOMPARE(out.result.database.reason, QStringLiteral("no-firmware-folder"));
        QVERIFY(!exists(ipod, kFirmware));
    }

private:
    SyncRequest request() const
    {
        SyncRequest req;
        req.libraryRoot = lib;
        req.mountPoint = ipod;
        req.hooks.clock = nullptr;
        req.target.freeBytes = [] { return Q_INT64_C(1) << 40; };
        req.database.firmwareFolder = kFirmware;
        req.database.modelKnown = true;
        req.database.volumePrefix = true;
        return req;
    }

    Outcome run(const SyncRequest &req)
    {
        SyncWorker worker;
        Outcome out;
        connect(&worker, &SyncWorker::logLine, this,
                [&out](tacetos::journal::Level, const QString &text) { out.logs.append(text); });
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

QTEST_GUILESS_MAIN(TestSyncDatabase)
#include "tst_sync_database.moc"
