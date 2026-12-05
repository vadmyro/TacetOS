// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Sync" of docs/specs/playlists.md section 12: the listing and the plan.

#include "listing.h"
#include "plan.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>
#include <cache.h>
#include <walk.h>

using namespace tacetos;
using namespace tacetos::sync;

namespace {

void put(const QString &root, const QString &relative, const QByteArray &content)
{
    const QString path = QDir(root).filePath(relative);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
}

QByteArray read(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QStringList removed(const SyncPlan &plan)
{
    QStringList list;
    for (const PlannedRemoval &removal : plan.removals)
        list.append(removal.path);
    return list;
}

QStringList copied(const SyncPlan &plan)
{
    QStringList list;
    for (const PlannedFile &file : plan.copies)
        list.append(file.path);
    return list;
}

// A library of one track, its cache, and the folders of the iPod and of the staging.
struct Setup
{
    QTemporaryDir dir;
    QString library = dir.filePath("library");
    QString ipod = dir.filePath("ipod");
    PlaylistSources sources{library, dir.filePath("cache.sqlite"), dir.filePath("staged")};

    Setup()
    {
        QDir().mkpath(ipod);
        put(library, "Music/Rap/a.mp3", "abc");
        library::LibraryCache cache;
        library::UpdateHooks hooks;
        hooks.read = [](const QString &) {
            library::TrackInfo info;
            info.status = library::ReadStatus::Ok;
            return info;
        };
        if (cache.openWriter(sources.cacheFile, library))
            cache.update(library::walkLibrary(library), hooks);
    }

    SyncPlan plan(bool mirror) const
    {
        return planWithPlaylists(listLibrary(library), listIpod(ipod), mirror, sources);
    }
};

} // namespace

class TestSyncPlaylists : public QObject
{
    Q_OBJECT

private slots:
    void listingMarksAppPlaylists()
    {
        QTemporaryDir ipod;
        put(ipod.path(), "Playlists/app.M3U8", "#EXTM3U\r\n#TACETOS\r\n/Music/a.mp3\r\n");
        put(ipod.path(), "Playlists/user.m3u8", "/Music/a.mp3\n");
        put(ipod.path(), "Playlists/late.m3u8", "#EXTM3U\n\n#TACETOS\n");
        put(ipod.path(), "Playlists/old.m3u", "#TACETOS\n");
        put(ipod.path(), "Playlists/Sub/deep.m3u8", "#TACETOS\n");
        QStringList marked;
        for (const SyncEntry &entry : listIpod(ipod.path()).entries) {
            if (entry.appMade)
                marked.append(entry.path);
        }
        QCOMPARE(marked, QStringList{"Playlists/app.M3U8"});
    }
    void librarySideHoldsTheStagedPlaylists()
    {
        Setup s;
        put(s.library, "Playlists/Sport/Run.m3u8", "../../Music/Rap/a.mp3\nnowhere.mp3\n");
        put(s.library, "Playlists/notes.txt", "x");
        put(s.ipod, "Playlists/Sport - Run.m3u8", "/Music/b.mp3\n"); // made on the iPod

        const SyncPlan plan = s.plan(true);
        QVERIFY2(plan.playlistsError.isEmpty(), qPrintable(plan.playlistsError));
        QCOMPARE(copied(plan), (QStringList{"Music/Rap/a.mp3", "Playlists/Sport - Run (2).m3u8"}));
        QVERIFY(plan.removals.isEmpty());
        QCOMPARE(plan.playlists, 1);
        QCOMPARE(plan.playlistsLeftOut.size(), 1);
        QCOMPARE(plan.playlistsLeftOut.at(0).missing, 1);
        QCOMPARE(read(QDir(s.sources.stagingFolder).filePath("Sport - Run (2).m3u8")),
                 QByteArray("#EXTM3U\n#TACETOS\n/Music/Rap/a.mp3\n"));
        QCOMPARE(playlistsLogText(plan),
                 QString("playlists: 1 sent, 0 unchanged, 0 removed, 1 missing, 0 not sent, "
                         "0 too long"));
    }
    void mirrorRemovesOnlyAppPlaylistsOfTheFolder()
    {
        Setup s;
        put(s.ipod, "Playlists/gone.m3u8", "#EXTM3U\n#TACETOS\n");
        put(s.ipod, "Playlists/user.m3u8", "/Music/a.mp3\n");
        put(s.ipod, "Playlists/Sub/deep.m3u8", "#EXTM3U\n#TACETOS\n");

        const SyncPlan with = s.plan(true);
        QCOMPARE(removed(with), QStringList{"Playlists/gone.m3u8"});
        QCOMPARE(playlistsLogText(with),
                 QString("playlists: 0 sent, 0 unchanged, 1 removed, 0 missing, 0 not sent, "
                         "0 too long"));
        QVERIFY(s.plan(false).removals.isEmpty());
    }
    void stagingFailureStopsThePlan()
    {
        Setup s;
        put(s.library, "Playlists/Run.m3u8", "../Music/Rap/a.mp3\n");
        put(s.dir.path(), "taken", "x");
        s.sources.stagingFolder = s.dir.filePath("taken/serial");
        const SyncPlan plan = s.plan(true);
        QVERIFY(!plan.playlistsError.isEmpty());
        QVERIFY(plan.isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestSyncPlaylists)
#include "tst_sync_playlists.moc"
