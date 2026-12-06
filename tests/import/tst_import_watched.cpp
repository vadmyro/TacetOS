// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// docs/specs/import.md section 21, "Watched folder": the settle rule, the triggers and the
// folder gone then back. The refusals of a folder are in `tst_import_settings`.

#include "watchedfolder.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace tacetos::import;

namespace {

void write(const QString &path, const QByteArray &data, bool append = false)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(append ? QIODevice::WriteOnly | QIODevice::Append : QIODevice::WriteOnly));
    file.write(data);
}

struct Fixture
{
    QTemporaryDir library;
    QTemporaryDir outside;
    QString watched;
    WatchedFolder folder;

    Fixture()
    {
        watched = outside.filePath(QStringLiteral("Downloads"));
        QDir().mkpath(watched);
        folder.setSettleMs(300);
        folder.setDebounceMs(50);
        folder.setLibrary(library.path(), QString(), {});
        folder.setReady(true);
        folder.setFolder(watched);
    }
};

} // namespace

class TestWatchedFolder : public QObject
{
    Q_OBJECT

private slots:
    void aGrowingFileIsLeftThenTaken()
    {
        Fixture f;
        QSignalSpy wanted(&f.folder, &WatchedFolder::importWanted);
        const QString file = f.watched + QStringLiteral("/song.mp3");
        write(file, QByteArray(1000, 'a'));
        f.folder.trigger(WatchReason::Set);
        QCOMPARE(wanted.count(), 0); // first sight: nothing is known of it yet
        QTest::qWait(100);
        write(file, QByteArray(1000, 'b'), true); // it is still being written
        QTest::qWait(150);
        QCOMPARE(wanted.count(), 0);
        QTRY_COMPARE_WITH_TIMEOUT(wanted.count(), 1, 4000);
        const ImportRequest request = wanted.first().first().value<ImportRequest>();
        QCOMPARE(request.origin, ImportOrigin::Watched);
        QCOMPARE(request.effectiveMode(), ImportMode::Move);
        QCOMPARE(request.sources, QStringList{f.watched});
        QVERIFY(request.settled);
        QVERIFY(request.settled(QFileInfo(file)));
    }

    void otherFilesStayWhereTheyAre()
    {
        Fixture f;
        QSignalSpy wanted(&f.folder, &WatchedFolder::importWanted);
        write(f.watched + QStringLiteral("/a.mp3.part"), QByteArray(100, 'a'));
        write(f.watched + QStringLiteral("/b.crdownload"), QByteArray(100, 'a'));
        write(f.watched + QStringLiteral("/list.csv"), QByteArray("Artist,Title\n"));
        write(f.watched + QStringLiteral("/mix.m3u"), QByteArray("#EXTM3U\n"));
        write(f.watched + QStringLiteral("/notes.txt"), QByteArray("hello"));
        f.folder.trigger(WatchReason::Set);
        QTest::qWait(900);
        f.folder.trigger(WatchReason::Request);
        QTest::qWait(100);
        QCOMPARE(wanted.count(), 0);
        QVERIFY(QFile::exists(f.watched + QStringLiteral("/list.csv")));
    }

    void aLookWithNothingToTakeSaysNothing()
    {
        Fixture f;
        QSignalSpy wanted(&f.folder, &WatchedFolder::importWanted);
        QSignalSpy logged(&f.folder, &WatchedFolder::logLine);
        QSignalSpy availability(&f.folder, &WatchedFolder::availabilityChanged);
        f.folder.trigger(WatchReason::Request);
        f.folder.trigger(WatchReason::Start);
        QCOMPARE(wanted.count(), 0);
        QCOMPARE(logged.count(), 0);
        QCOMPARE(availability.count(), 0);
    }

    void theFolderGoneThenBack()
    {
        Fixture f;
        QSignalSpy availability(&f.folder, &WatchedFolder::availabilityChanged);
        QSignalSpy wanted(&f.folder, &WatchedFolder::importWanted);
        QVERIFY(QDir(f.watched).removeRecursively());
        f.folder.trigger(WatchReason::Request);
        QCOMPARE(availability.count(), 1);
        QCOMPARE(availability.last().first().toBool(), false);
        QVERIFY(!f.folder.available());
        f.folder.trigger(WatchReason::Request); // still gone: nothing new is said
        QCOMPARE(availability.count(), 1);
        QDir().mkpath(f.watched);
        f.folder.trigger(WatchReason::Request);
        QCOMPARE(availability.count(), 2);
        QCOMPARE(availability.last().first().toBool(), true);
        QVERIFY(f.folder.available());
        QCOMPARE(wanted.count(), 0);
    }

    void aChangeInTheFolderIsSeenByTheWatch()
    {
        Fixture f;
        QSignalSpy wanted(&f.folder, &WatchedFolder::importWanted);
        QVERIFY(f.folder.watchedFolders().contains(f.watched));
        write(f.watched + QStringLiteral("/Album/one.flac"), QByteArray(500, 'x'));
        QTRY_COMPARE_WITH_TIMEOUT(wanted.count(), 1, 6000);
    }

    void nothingIsLookedAtWhileBusyOrNotReady()
    {
        Fixture f;
        QSignalSpy wanted(&f.folder, &WatchedFolder::importWanted);
        f.folder.setBusy(true);
        write(f.watched + QStringLiteral("/song.mp3"), QByteArray(300, 'a'));
        f.folder.trigger(WatchReason::Request);
        QTest::qWait(600); // old enough, and the watch has spoken
        QCOMPARE(wanted.count(), 0);
        f.folder.setBusy(false); // the look wanted meanwhile is made now: first sight
        QTRY_COMPARE_WITH_TIMEOUT(wanted.count(), 1, 4000);
        wanted.clear();
        f.folder.setReady(false);
        f.folder.trigger(WatchReason::Request);
        QTest::qWait(500);
        QCOMPARE(wanted.count(), 0);
    }

    void theWindowLooksOnlyAfterAWhile()
    {
        Fixture f;
        qint64 clock = 1'000'000;
        f.folder.setClock([&clock] { return clock; });
        f.folder.setRescanAfterS(60);
        QSignalSpy availability(&f.folder, &WatchedFolder::availabilityChanged);
        QVERIFY(QDir(f.watched).removeRecursively());
        f.folder.trigger(WatchReason::Request); // a look, at `clock`
        QCOMPARE(availability.count(), 1);
        QDir().mkpath(f.watched);
        clock += 30'000;
        f.folder.windowActivated(); // too soon
        QCOMPARE(availability.count(), 1);
        clock += 40'000;
        f.folder.windowActivated();
        QCOMPARE(availability.count(), 2);
    }
};

QTEST_GUILESS_MAIN(TestWatchedFolder)
#include "tst_import_watched.moc"
