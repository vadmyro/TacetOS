// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Import" and "Journal" of docs/specs/playlists.md section 12.

#include "import.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>
#include <journal.h>

using namespace tacetos::playlists;
using tacetos::library::CachedTrack;
namespace journal = tacetos::journal;

namespace {

void put(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

QByteArray get(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<none>");
}

TrackIndex makeIndex()
{
    CachedTrack track;
    track.path = "Music/Rap/a.mp3";
    track.area = "music";
    track.info.status = tacetos::library::ReadStatus::Ok;
    return TrackIndex({track});
}

} // namespace

class TestPlaylistsImport : public QObject
{
    Q_OBJECT

private slots:
    void folder()
    {
        QTemporaryDir root;
        QTemporaryDir backup;
        QDir().mkpath(root.path() + "/Playlists/sport");
        const QByteArray ipod = "/Music/Rap/a.mp3\n/Music/gone.mp3\n";
        put(backup.path() + "/Run.m3u", ipod);
        put(backup.path() + "/Sport/Gym.m3u8", "E:\\Music\\Rap\\a.mp3\r\n");
        put(backup.path() + "/Sport/Deep/x.m3u", "../../../Music/Rap/a.mp3\n");
        put(backup.path() + "/empty.m3u8", "#EXTM3U\n\n");
        put(backup.path() + "/.junk.m3u8", "a\n");
        put(backup.path() + "/notes.txt", "a\n");
        const QDateTime before = QFileInfo(backup.path() + "/Run.m3u").lastModified();

        const ImportReport report = importPlaylists({backup.path()}, root.path(), makeIndex());
        QCOMPARE(report.playlists.size(), 3);
        QCOMPARE(report.found(), 3);
        QCOMPARE(report.missing(), 1);
        QCOMPARE(report.empty, 1);
        QCOMPARE(report.failed, 0);
        QVERIFY(!report.cancelled);

        const QString top = root.path() + "/Playlists/";
        QCOMPARE(get(top + "Run.m3u8"),
                 QByteArray("#EXTM3U\n../Music/Rap/a.mp3\n/Music/gone.mp3\n"));
        // The folder there with another letter case is used.
        QCOMPARE(get(top + "sport/Gym.m3u8"), QByteArray("#EXTM3U\n../../Music/Rap/a.mp3\n"));
        QCOMPARE(get(top + "sport/Deep/x.m3u8"), QByteArray("#EXTM3U\n../../../Music/Rap/a.mp3\n"));
        QVERIFY(!QFileInfo::exists(top + "empty.m3u8"));
        QCOMPARE(get(backup.path() + "/Run.m3u"), ipod);
        QCOMPARE(QFileInfo(backup.path() + "/Run.m3u").lastModified(), before);
        for (const ImportedPlaylist &playlist : report.playlists) {
            if (playlist.path == "Playlists/Run.m3u8")
                QCOMPARE(playlist.missing, QStringList({"/Music/gone.mp3"}));
        }
    }

    void takenNames()
    {
        QTemporaryDir root;
        QTemporaryDir other;
        put(root.path() + "/Playlists/Mix/run.m3u8", "kept\n");
        put(other.path() + "/Run.m3u", "a.mp3\n");
        const QString source = other.path() + "/Run.m3u";
        const ImportReport report =
            importPlaylists({source, source}, root.path(), makeIndex(), "Playlists/Mix");
        QCOMPARE(report.playlists.size(), 2);
        QCOMPARE(report.playlists.at(0).path, QString("Playlists/Mix/Run (2).m3u8"));
        QCOMPARE(report.playlists.at(1).path, QString("Playlists/Mix/Run (3).m3u8"));
        QCOMPARE(get(root.path() + "/Playlists/Mix/run.m3u8"), QByteArray("kept\n"));
    }

    void refusedName()
    {
#ifdef Q_OS_WIN
        QSKIP("Windows refuses these file names");
#else
        QTemporaryDir root;
        QTemporaryDir other;
        QDir().mkpath(root.path() + "/Playlists");
        put(other.path() + "/a:b?.m3u", "a.mp3\n");
        put(other.path() + "/" + QString(60, 'n') + ".m3u", "a.mp3\n");
        const ImportReport report = importPlaylists({other.path()}, root.path(), makeIndex());
        QCOMPARE(report.playlists.size(), 2);
        QCOMPARE(report.playlists.at(0).path, QString("Playlists/a_b_.m3u8"));
        QCOMPARE(report.playlists.at(1).path, "Playlists/" + QString(50, 'n') + ".m3u8");
#endif
    }

    void cancelAndJournal()
    {
        QTemporaryDir root;
        QTemporaryDir other;
        QDir().mkpath(root.path() + "/Playlists");
        for (const char *name : {"one", "three", "two"})
            put(other.path() + "/" + name + ".m3u", "secret.mp3\n");

        QStringList lines;
        int started = 0;
        ImportHooks hooks;
        hooks.progress = [&](int number, int total) {
            started = number;
            QCOMPARE(total, 3);
        };
        hooks.cancelled = [&] { return started == 1; };
        hooks.log = [&](journal::Level, const QString &text) { lines.append(text); };
        const ImportReport report =
            importPlaylists({other.path()}, root.path(), makeIndex(), kPlaylistFolder, hooks);
        QVERIFY(report.cancelled);
        QCOMPARE(report.playlists.size(), 1);
        QVERIFY(QFileInfo::exists(root.path() + "/Playlists/one.m3u8"));
        QVERIFY(!QFileInfo::exists(root.path() + "/Playlists/two.m3u8"));
        QCOMPARE(lines, QStringList({"playlists imported: 1 playlists, 0 found, 1 missing, "
                                     "0 empty"}));
    }

    void thread()
    {
        QTemporaryDir root;
        QTemporaryDir other;
        put(other.path() + "/Secret.m3u", "/Music/Rap/a.mp3\n");
        journal::Journal journal;
        ImportJob job;
        connectToJournal(&job, &journal);
        // Queued to this thread, so a run that ends at once is not missed.
        int steps = 0;
        int done = 0;
        qsizetype found = 0;
        connect(&job, &ImportJob::progress, this, [&] { ++steps; });
        connect(&job, &ImportJob::finished, this, [&](const ImportReport &report) {
            found = report.found();
            ++done;
        });
        QVERIFY(job.start({other.path()}, root.path(), makeIndex()));
        QTRY_COMPARE(done, 1);
        QCOMPARE(steps, 1);
        QCOMPARE(found, 1);
        QTRY_COMPARE(journal.entries().size(), 1);
        QVERIFY(journal.entries().at(0).domain == journal::Domain::Library);
        QCOMPARE(journal.entries().at(0).text,
                 QString("playlists imported: 1 playlists, 1 found, 0 missing, 0 empty"));
    }
};

QTEST_GUILESS_MAIN(TestPlaylistsImport)
#include "tst_playlists_import.moc"
