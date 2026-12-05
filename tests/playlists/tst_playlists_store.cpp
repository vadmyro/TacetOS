// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Store" and "Journal" of docs/specs/playlists.md section 12.

#include "store.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <journal.h>

using namespace tacetos::playlists;
using tacetos::library::CachedTrack;
namespace journal = tacetos::journal;

namespace {

const QString kA = "Music/Rap/a.mp3";
const QString kB = "Music/Rap/b.mp3";

void put(const QString &path, const QByteArray &bytes = "#EXTM3U\n")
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
    QList<CachedTrack> tracks;
    for (const QString &path : {kA, kB}) {
        CachedTrack track;
        track.path = path;
        track.area = "music";
        track.info.status = tacetos::library::ReadStatus::Ok;
        tracks.append(track);
    }
    return TrackIndex(tracks);
}

QStringList paths(const PlaylistStore &store)
{
    QStringList out;
    const auto playlists = store.playlists();
    for (const PlaylistInfo &playlist : playlists)
        out.append(playlist.path);
    return out;
}

QStringList tracksOf(const LoadedPlaylist &playlist)
{
    QStringList out;
    for (const LibraryEntry &entry : playlist.entries)
        out.append(entry.track.isEmpty() ? "?" + entry.text : entry.track);
    return out;
}

} // namespace

class TestPlaylistsStore : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        // The trash of the tests stays in a temporary folder.
        QVERIFY(m_data.isValid());
        qputenv("XDG_DATA_HOME", m_data.path().toUtf8());
    }

    void tree()
    {
        QTemporaryDir root;
        const QString top = root.path() + "/Playlists/";
        put(top + "Run.m3u8");
        put(top + "run.tacetos-smart", "{}");
        put(top + "Sport/Gym.M3U");
        put(top + "Sport/Deep/x.m3u8");
        put(top + ".hidden.m3u8");
        put(top + ".dir/in.m3u8");
        put(top + "notes.txt");
        PlaylistStore store(root.path());
        store.read();
        QCOMPARE(store.folders(), QStringList({"Playlists/Sport", "Playlists/Sport/Deep"}));
        QStringList found = paths(store);
        found.sort();
        QCOMPARE(found, QStringList({"Playlists/Run.m3u8", "Playlists/Sport/Deep/x.m3u8",
                                     "Playlists/Sport/Gym.M3U", "Playlists/run.tacetos-smart"}));
        const auto all = store.playlists();
        int grey = 0;
        for (const PlaylistInfo &playlist : all)
            grey += playlist.showExtension ? 1 : 0;
        QCOMPARE(grey, 1);
        QCOMPARE(store.playlistCount("Playlists/Sport"), 2);
        QCOMPARE(get(top + "notes.txt"), QByteArray("#EXTM3U\n"));
    }

    void links()
    {
#ifdef Q_OS_WIN
        QSKIP("no symbolic links");
#else
        QTemporaryDir root;
        QTemporaryDir other;
        put(other.path() + "/out.m3u8");
        QDir().mkpath(root.path() + "/Playlists");
        QVERIFY(QFile::link(other.path(), root.path() + "/Playlists/folder"));
        QVERIFY(QFile::link(other.path() + "/out.m3u8", root.path() + "/Playlists/l.m3u8"));
        PlaylistStore store(root.path());
        store.read();
        QVERIFY(store.folders().isEmpty());
        QVERIFY(store.playlists().isEmpty());
#endif
    }

    void names()
    {
        QCOMPARE(playlistNameRuleError("Run"), QString());
        QCOMPARE(playlistNameRuleError(""), QString("empty"));
        QCOMPARE(playlistNameRuleError(QString(51, 'a')), QString("too-long"));
        QCOMPARE(playlistNameRuleError(QString(50, 'a')), QString());
        for (const char c : {'/', '\\', ':', '*', '?', '"', '<', '>', '|', '\t'})
            QCOMPARE(playlistNameRuleError(QString("a%1b").arg(QChar(c))),
                     QString("bad-character"));
        for (const char *name : {" a", "a ", ".a", "a."})
            QCOMPARE(playlistNameRuleError(name), QString("bad-edge"));

        QTemporaryDir root;
        put(root.path() + "/Playlists/Run.m3u8");
        QDir().mkpath(root.path() + "/Playlists/Sport");
        PlaylistStore store(root.path());
        QCOMPARE(store.nameError("Playlists", "RUN"), QString("taken"));
        QCOMPARE(store.nameError("Playlists", "sport"), QString("taken"));
        QCOMPARE(store.nameError("Playlists", "RUN", "Playlists/Run.m3u8"), QString());
        QCOMPARE(store.createPlaylist("Playlists", "run").error, QString("taken"));
        QCOMPARE(store.createFolder("Playlists", "a:b").error, QString("bad-character"));
    }

    void entries()
    {
        QTemporaryDir root;
        const TrackIndex index = makeIndex();
        QDir().mkpath(root.path() + "/Playlists");
        PlaylistStore store(root.path());
        const StoreResult made = store.createPlaylist("Playlists", "Run");
        QVERIFY(made.ok);
        const QString file = root.path() + "/Playlists/Run.m3u8";
        QCOMPARE(get(file), QByteArray("#EXTM3U\n"));

        LoadedPlaylist playlist;
        QVERIFY(store.load(made.path, index, &playlist));
        QVERIFY(store.addTracks(playlist, 0, {kA, kB}).ok);
        QVERIFY(store.addTracks(playlist, 99, {kA}).ok); // twice is allowed
        QCOMPARE(tracksOf(playlist), QStringList({kA, kB, kA}));
        QCOMPARE(get(file), QByteArray("#EXTM3U\n../Music/Rap/a.mp3\n../Music/Rap/b.mp3\n"
                                       "../Music/Rap/a.mp3\n"));
        QVERIFY(store.moveEntries(playlist, {0, 2}, 2).ok);
        QCOMPARE(tracksOf(playlist), QStringList({kB, kA, kA}));
        QVERIFY(store.moveEntries(playlist, {1, 2}, 0).ok);
        QCOMPARE(tracksOf(playlist), QStringList({kA, kA, kB}));
        QVERIFY(store.removeEntries(playlist, {0, 1}).ok);
        QCOMPARE(tracksOf(playlist), QStringList({kB}));

        put(file, "../Music/gone.mp3\n../Music/Rap/a.mp3\n");
        QVERIFY(store.load(made.path, index, &playlist));
        QCOMPARE(tracksOf(playlist), QStringList({"?../Music/gone.mp3", kA}));
        QVERIFY(store.removeMissing(playlist).ok);
        QCOMPARE(get(file), QByteArray("#EXTM3U\n../Music/Rap/a.mp3\n"));
    }

    void m3uBecomesM3u8()
    {
        QTemporaryDir root;
        const QString top = root.path() + "/Playlists/";
        put(top + "Old.m3u", "gone.mp3\n");
        put(top + "Both.m3u", "gone.mp3\n");
        put(top + "Both.m3u8", "other.mp3\n");
        PlaylistStore store(root.path());
        LoadedPlaylist playlist;
        QVERIFY(store.load("Playlists/Old.m3u", makeIndex(), &playlist));
        const StoreResult result = store.addTracks(playlist, 1, {kA});
        QVERIFY(result.ok);
        QCOMPARE(playlist.path, QString("Playlists/Old.m3u8"));
        QVERIFY(!QFileInfo::exists(top + "Old.m3u"));
        QCOMPARE(get(top + "Old.m3u8"), QByteArray("#EXTM3U\ngone.mp3\n../Music/Rap/a.mp3\n"));

        QVERIFY(store.load("Playlists/Both.m3u", makeIndex(), &playlist));
        QVERIFY(store.addTracks(playlist, 1, {kA}).ok);
        QCOMPARE(playlist.path, QString("Playlists/Both (2).m3u8"));
        QCOMPARE(get(top + "Both.m3u8"), QByteArray("other.mp3\n"));
    }

    void changedOnTheDisk()
    {
        QTemporaryDir root;
        const QString file = root.path() + "/Playlists/Run.m3u";
        put(file, "a.mp3\n");
        PlaylistStore store(root.path());
        LoadedPlaylist playlist;
        QVERIFY(store.load("Playlists/Run.m3u", makeIndex(), &playlist));
        put(file, "a.mp3\nb.mp3\n");
        QSignalSpy read(&store, &PlaylistStore::changed);
        const StoreResult result = store.removeEntries(playlist, {0});
        QVERIFY(!result.ok);
        QVERIFY(!result.error.isEmpty());
        QCOMPARE(read.size(), 1);
        QCOMPARE(playlist.entries.size(), 1);
        QCOMPARE(get(file), QByteArray("a.mp3\nb.mp3\n"));
        QVERIFY(!QFileInfo::exists(file + "8"));
    }

    void renameAndMove()
    {
        QTemporaryDir root;
        const QString top = root.path() + "/Playlists/";
        put(top + "run.m3u8", "x\n");
        put(top + "Other.m3u8");
        PlaylistStore store(root.path());
        QCOMPARE(store.renamePlaylist("Playlists/run.m3u8", "other").error, QString("taken"));
        const StoreResult renamed = store.renamePlaylist("Playlists/run.m3u8", "Run");
        QVERIFY(renamed.ok);
        QCOMPARE(renamed.path, QString("Playlists/Run.m3u8"));
        QCOMPARE(QDir(top).entryList(QDir::Files, QDir::Name | QDir::IgnoreCase),
                 QStringList({"Other.m3u8", "Run.m3u8"}));

        QVERIFY(store.createFolder("Playlists", "sport").ok);
        QVERIFY(store.renameFolder("Playlists/sport", "Sport").ok);
        QCOMPARE(store.folders(), QStringList({"Playlists/Sport"}));
        QVERIFY(store.movePlaylist(renamed.path, "Playlists/Sport").ok);
        QCOMPARE(get(top + "Sport/Run.m3u8"), QByteArray("x\n"));
        put(top + "Run.tacetos-smart", "{}");
        QCOMPARE(store.movePlaylist("Playlists/Run.tacetos-smart", "Playlists/Sport").error,
                 QString("taken"));
    }

    void trash()
    {
        QTemporaryDir root;
        const QString top = root.path() + "/Playlists/";
        put(top + "Run.m3u8");
        put(top + "Sport/Gym.m3u8");
        QFile probe(root.path() + "/probe");
        put(probe.fileName());
        if (!probe.moveToTrash())
            QSKIP("no trash on this system");
        PlaylistStore store(root.path());
        QVERIFY(store.deletePlaylist("Playlists/Run.m3u8").ok);
        QVERIFY(!QFileInfo::exists(top + "Run.m3u8"));
        QVERIFY(store.deleteFolder("Playlists/Sport").ok);
        QVERIFY(!QFileInfo::exists(top + "Sport"));
        QVERIFY(!store.deleteFolder("Playlists").ok);
        QVERIFY(!store.deletePlaylist("Playlists/none.m3u8").ok);
    }

    void journalLines()
    {
        QTemporaryDir root;
        put(root.path() + "/Playlists/Secret.m3u8", "hidden-track.mp3\n");
        journal::Journal journal;
        PlaylistStore store(root.path());
        connectToJournal(&store, &journal);
        store.read();
        store.read(); // same counts: no second line
        LoadedPlaylist playlist;
        QVERIFY(store.load("Playlists/Secret.m3u8", makeIndex(), &playlist));
        QVERIFY(store.addTracks(playlist, 1, {kA}).ok);
        put(root.path() + "/Playlists/Secret.m3u8", "changed\n");
        QVERIFY(!store.removeMissing(playlist).ok);

        QStringList lines;
        const auto entries = journal.entries();
        for (const journal::Entry &entry : entries) {
            QVERIFY(entry.domain == journal::Domain::Library);
            lines.append(entry.text);
        }
        QCOMPARE(lines, QStringList({"playlists read: 1 plain, 0 smart, 0 folders, 0 broken",
                                     "playlist written: 2 entries, 1 missing",
                                     "playlist write failed: the file changed on the disk"}));
        QVERIFY(entries.at(1).level == journal::Level::Info);
        QVERIFY(entries.at(2).level == journal::Level::Error);
    }

private:
    QTemporaryDir m_data;
};

QTEST_GUILESS_MAIN(TestPlaylistsStore)
#include "tst_playlists_store.moc"
