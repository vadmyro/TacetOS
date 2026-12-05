// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Sync" of docs/specs/playlists.md section 12: the names, the content and the staging.

#include "forsync.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace tacetos::playlists;

class TestPlaylistsForSync : public QObject
{
    Q_OBJECT

private slots:
    void flatNames()
    {
        QCOMPARE(
            ipodPlaylistNames({"Playlists/Run.m3u8", "Playlists/Sport/Cardio/Run.tacetos-smart",
                               "Playlists/v1.2.m3u"},
                              {}),
            (QStringList{"Run.m3u8", "Sport - Cardio - Run.m3u8", "v1.2.m3u8"}));
    }
    void refusedCharactersAndCut()
    {
        const QString longName = QString(250, QLatin1Char('a'));
        const QStringList names =
            ipodPlaylistNames({"Playlists/a:b?c|d.m3u8", "Playlists/end. . .m3u8",
                               "Playlists/...m3u8", "Playlists/" + longName + ".m3u8"},
                              {});
        QCOMPARE(names.at(0), QString("a_b_c_d.m3u8"));
        QCOMPARE(names.at(1), QString("end.m3u8"));
        QCOMPARE(names.at(2), QString("Playlist.m3u8"));
        QCOMPARE(names.at(3), QString(200, QLatin1Char('a')) + ".m3u8");
    }
    void takenByTheIpodAndClashes()
    {
        QCOMPARE(ipodPlaylistNames({"Playlists/Run.m3u8"}, {"RUN.m3u8", "run (2).M3U8"}),
                 (QStringList{"Run (3).m3u8"}));
        // The first in the order of the library paths keeps the name.
        QCOMPARE(ipodPlaylistNames({"Playlists/a - b.m3u8", "Playlists/a/b.m3u8"}, {}),
                 (QStringList{"a - b.m3u8", "a - b (2).m3u8"}));
        QCOMPARE(ipodPlaylistNames({"Playlists/mix.m3u8", "Playlists/Mix.tacetos-smart"}, {}),
                 (QStringList{"mix (2).m3u8", "Mix.m3u8"}));
    }
    void contentAndWhatIsLeftOut()
    {
        const QString longPath = "Music/" + QString(260, QLatin1Char('x')) + ".mp3";
        // `Music/c.flac` is sent under another name, as a converted track is.
        const QHash<QString, QString> sent{
            {"Music/a.mp3", "Music/a.mp3"}, {"Music/c.flac", "Music/c.m4a"}, {longPath, longPath}};
        const QList<IpodPlaylist> built = buildIpodPlaylists(
            {{"Playlists/P.m3u8", {"Music/c.flac", "", "Music/big.mp3", longPath, "Music/a.mp3"}},
             {"Playlists/Empty.m3u8", {}}},
            sent, {});
        QCOMPARE(built.size(), 2);
        QCOMPARE(built.at(0).bytes, QByteArray("#EXTM3U\n#TACETOS\n/Music/c.m4a\n/Music/a.mp3\n"));
        QCOMPARE(built.at(0).missing, 1);
        QCOMPARE(built.at(0).notSent, 1);
        QCOMPARE(built.at(0).tooLong, 1);
        QCOMPARE(built.at(1).bytes, QByteArray("#EXTM3U\n#TACETOS\n"));
        QCOMPARE(built.at(1).leftOut(), 0);
    }
    void stagedFilesKeepTheirTime()
    {
        QTemporaryDir dir;
        const QString folder = dir.filePath("sync/playlists/serial");
        const auto one = [](const QString &name, const QByteArray &bytes) {
            IpodPlaylist playlist;
            playlist.name = name;
            playlist.bytes = bytes;
            return playlist;
        };
        StageResult first = stagePlaylists(folder, {one("a.m3u8", "a"), one("b.m3u8", "b")});
        QVERIFY(first.ok);
        QCOMPARE(first.files.size(), 2);
        const QDateTime old = QDateTime::currentDateTimeUtc().addDays(-3);
        for (const StagedPlaylist &staged : std::as_const(first.files)) {
            QFile file(staged.file);
            QVERIFY(file.open(QIODevice::ReadWrite));
            QVERIFY(file.setFileTime(old, QFileDevice::FileModificationTime));
        }
        const StageResult second = stagePlaylists(folder, {one("a.m3u8", "a"), one("b.m3u8", "B")});
        QVERIFY(second.ok);
        QVERIFY(qAbs(second.files.at(0).modified - old.toMSecsSinceEpoch()) < 2000);
        QVERIFY(second.files.at(1).modified - old.toMSecsSinceEpoch() > 100000);

        QVERIFY(stagePlaylists(folder, {one("a.m3u8", "a")}).ok);
        QCOMPARE(QDir(folder).entryList(QDir::Files), QStringList{"a.m3u8"});
    }
    void stagingThatFails()
    {
        QTemporaryDir dir;
        QFile file(dir.filePath("taken"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        const StageResult result = stagePlaylists(dir.filePath("taken/serial"), {});
        QVERIFY(!result.ok);
        QVERIFY(!result.error.isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestPlaylistsForSync)
#include "tst_playlists_forsync.moc"
