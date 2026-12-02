// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Differences" of docs/specs/sync.md section 15: the plan, on lists written by hand.

#include "plan.h"
#include "syncconstants.h"

#include <QTest>

using namespace tacetos::sync;

namespace {

constexpr qint64 kSec = 1000;
constexpr qint64 kHour = 3600 * 1000;
constexpr qint64 kBase = Q_INT64_C(1700000000000);

SyncEntry file(const QString &path, qint64 size = 100, qint64 time = kBase)
{
    SyncEntry entry;
    entry.path = path;
    entry.size = size;
    entry.modified = time;
    entry.sourcePath = QStringLiteral("/lib/") + path;
    return entry;
}

SyncEntry folder(const QString &path)
{
    SyncEntry entry;
    entry.path = path;
    entry.isFolder = true;
    return entry;
}

SyncListing side(const QList<SyncEntry> &entries)
{
    SyncListing listing;
    listing.entries = entries;
    return listing;
}

QList<SyncEntry> areas()
{
    return {folder("Music"), folder("Podcasts"), folder("Audiobooks"), folder("Playlists")};
}

SyncListing withAreas(const QList<SyncEntry> &more)
{
    return side(areas() + more);
}

QStringList paths(const QList<PlannedFile> &files)
{
    QStringList list;
    for (const PlannedFile &f : files)
        list.append(f.path);
    return list;
}

QStringList removed(const SyncPlan &plan)
{
    QStringList list;
    for (const PlannedRemoval &r : plan.removals)
        list.append(r.path);
    return list;
}

SyncPlan plan(const QList<SyncEntry> &lib, const QList<SyncEntry> &ipod, bool mirror = false)
{
    return planSync(withAreas(lib), withAreas(ipod), mirror);
}

} // namespace

class TestSyncDifferences : public QObject
{
    Q_OBJECT

private slots:
    void tableRows_data()
    {
        QTest::addColumn<qint64>("libSize");
        QTest::addColumn<qint64>("ipodSize");
        QTest::addColumn<qint64>("shift"); // library time minus iPod time, ms
        QTest::addColumn<bool>("sent");
        QTest::newRow("2 same, 1 s") << 10LL << 10LL << 1 * kSec << false;
        QTest::newRow("2 same, 2 s") << 10LL << 10LL << 2 * kSec << false;
        QTest::newRow("2 same, minus 2 s") << 10LL << 10LL << -2 * kSec << false;
        QTest::newRow("3 replace, 3 s") << 10LL << 10LL << 3 * kSec << true;
        QTest::newRow("4 same time") << 10LL << 10LL << 0LL << false;
        QTest::newRow("5 other size") << 10LL << 11LL << 0LL << true;
        QTest::newRow("6 iPod changed, other time") << 10LL << 10LL << -60 * kSec << true;
        QTest::newRow("7 one hour") << 10LL << 10LL << 1 * kHour << false;
        QTest::newRow("7 two hours") << 10LL << 10LL << -2 * kHour << false;
        QTest::newRow("7 fourteen hours") << 10LL << 10LL << 14 * kHour << false;
        QTest::newRow("7 one hour and 2 s") << 10LL << 10LL << kHour + 2 * kSec << false;
        QTest::newRow("8 one hour and 3 s") << 10LL << 10LL << kHour + 3 * kSec << true;
        QTest::newRow("9 fifteen hours") << 10LL << 10LL << 15 * kHour << true;
        QTest::newRow("big, same")
            << (Q_INT64_C(4294967295)) << (Q_INT64_C(4294967295)) << 0LL << false;
    }
    void tableRows()
    {
        QFETCH(qint64, libSize);
        QFETCH(qint64, ipodSize);
        QFETCH(qint64, shift);
        QFETCH(bool, sent);
        const SyncPlan p = plan({file("Music/a.mp3", libSize, kBase + shift)},
                                {file("Music/a.mp3", ipodSize, kBase)});
        QCOMPARE(p.replaces.size(), sent ? 1 : 0);
        QCOMPARE(p.same, sent ? 0 : 1);
        QVERIFY(p.copies.isEmpty());
        QVERIFY(p.renames.isEmpty());
        if (sent) {
            QCOMPARE(p.replaces.first().oldSize, ipodSize);
            QCOMPARE(p.bytesToSend, libSize);
        }
    }

    void newFile()
    {
        const SyncPlan p = plan({file("Music/a.mp3", 5)}, {});
        QCOMPARE(paths(p.copies), QStringList{"Music/a.mp3"});
        QCOMPARE(p.copies.first().sourcePath, QString("/lib/Music/a.mp3"));
        QCOMPARE(p.bytesToSend, 5);
    }

    void caseOnlySameIsRenamed() // row 10
    {
        const SyncPlan p = plan({file("Music/Song.mp3")}, {file("Music/song.mp3")});
        QCOMPARE(p.same, 1);
        QCOMPARE(p.renames.size(), 1);
        QCOMPARE(p.renames.first().from, QString("Music/song.mp3"));
        QCOMPARE(p.renames.first().newName, QString("Song.mp3"));
    }
    void caseOnlyDifferentSizeIsReplaced() // row 11
    {
        const SyncPlan p = plan({file("Music/Song.mp3", 9)}, {file("Music/song.mp3", 5)});
        QVERIFY(p.renames.isEmpty());
        QCOMPARE(p.replaces.size(), 1);
        QCOMPARE(p.replaces.first().path, QString("Music/Song.mp3"));
        QCOMPARE(p.replaces.first().oldPath, QString("Music/song.mp3"));
    }
    void caseRenameOfFolderAndArea()
    {
        const SyncPlan p =
            planSync(side({folder("Music"), folder("Music/Rap"), folder("Music/Rap/Fr"),
                           file("Music/Rap/Fr/a.mp3"), folder("Podcasts"), folder("Audiobooks"),
                           folder("Playlists")}),
                     side({folder("music"), folder("music/rap"), folder("music/rap/fr"),
                           file("music/rap/fr/a.mp3"), folder("Podcasts"), folder("Audiobooks"),
                           folder("Playlists")}),
                     false);
        QCOMPARE(p.same, 1);
        QCOMPARE(p.renames.size(), 3);
        QCOMPARE(p.renames.at(0).from, QString("music"));
        QCOMPARE(p.renames.at(0).newName, QString("Music"));
        QCOMPARE(p.renames.at(1).from, QString("Music/rap"));
        QCOMPARE(p.renames.at(1).newName, QString("Rap"));
        QCOMPARE(p.renames.at(2).from, QString("Music/Rap/fr"));
        QCOMPARE(p.renames.at(2).newName, QString("Fr"));
        QVERIFY(p.folders.isEmpty());
    }

    void foldersParentsFirstAndEmptyKept() // row 12, Q21
    {
        const SyncPlan p =
            plan({folder("Music/Rap"), folder("Music/Rap/FR"), folder("Music/Empty")}, {});
        QCOMPARE(p.folders, (QStringList{"Music/Empty", "Music/Rap", "Music/Rap/FR"}));
        const SyncPlan missingArea = planSync(withAreas({}), side({}), false);
        QCOMPARE(missingArea.folders.size(), 4);
    }

    void nameClashFirstPathWins()
    {
        const SyncPlan p = plan({file("Music/Song.mp3"), file("Music/song.mp3"),
                                 folder("Music/Dir"), folder("Music/dir"), file("Music/dir/x.mp3")},
                                {});
        QCOMPARE(paths(p.copies), QStringList{"Music/Song.mp3"});
        QCOMPARE(p.folders, QStringList{"Music/Dir"});
        QCOMPARE(p.skipped.size(), 2);
        QCOMPARE(p.skipped.at(0).path, QString("Music/dir"));
        QCOMPARE(p.skipped.at(0).reason, SkipReason::NameClash);
        QCOMPARE(p.skipped.at(1).path, QString("Music/song.mp3"));
    }

    void tooBigAtTheLimit()
    {
        const SyncPlan p =
            plan({file("Music/a.mp3", kFat32FileMax), file("Music/b.mp3", kFat32FileMax - 1)}, {});
        QCOMPARE(paths(p.copies), QStringList{"Music/b.mp3"});
        QCOMPARE(p.skipped.size(), 1);
        QCOMPARE(p.skipped.first().reason, SkipReason::TooBig);
        QCOMPARE(skipReasonName(SkipReason::TooBig), QString("too-big"));
    }

    void badNames_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("bad");
        QTest::newRow("plain") << "a b.mp3" << false;
        QTest::newRow("colon") << "a:b.mp3" << true;
        QTest::newRow("star") << "a*.mp3" << true;
        QTest::newRow("question") << "a?.mp3" << true;
        QTest::newRow("quote") << "a\".mp3" << true;
        QTest::newRow("less") << "a<.mp3" << true;
        QTest::newRow("greater") << "a>.mp3" << true;
        QTest::newRow("pipe") << "a|.mp3" << true;
        QTest::newRow("backslash") << "a\\b.mp3" << true;
        QTest::newRow("control") << QString("a") + QChar(7) + ".mp3" << true;
        QTest::newRow("trailing space") << "a.mp3 " << true;
        QTest::newRow("trailing dot") << "a." << true;
        QTest::newRow("255") << QString(251, 'a') + ".mp3" << false;
        QTest::newRow("256") << QString(252, 'a') + ".mp3" << true;
    }
    void badNames()
    {
        QFETCH(QString, name);
        QFETCH(bool, bad);
        const SyncPlan p = plan({file("Music/" + name)}, {});
        QCOMPARE(p.skipped.size(), bad ? 1 : 0);
        QCOMPARE(p.copies.size(), bad ? 0 : 1);
        if (bad)
            QCOMPARE(p.skipped.first().reason, SkipReason::BadName);
    }
    void badFolderSkipsEverythingBelowAsOne()
    {
        const SyncPlan p =
            plan({folder("Music/A:B"), file("Music/A:B/x.mp3"), folder("Music/A:B/c")}, {});
        QCOMPARE(p.skipped.size(), 1);
        QVERIFY(p.copies.isEmpty());
        QCOMPARE(p.folders.size(), 0);
    }

    void typeClash()
    {
        const QList<SyncEntry> lib = {folder("Music/X"), file("Music/X/a.mp3"), file("Music/Y")};
        const QList<SyncEntry> ipod = {file("Music/X"), folder("Music/Y"), file("Music/Y/old.mp3")};
        const SyncPlan off = plan(lib, ipod, false);
        QCOMPARE(off.skipped.size(), 2);
        QCOMPARE(off.skipped.first().reason, SkipReason::TypeClash);
        QVERIFY(off.copies.isEmpty());
        QVERIFY(off.removals.isEmpty());
        const SyncPlan on = plan(lib, ipod, true);
        QVERIFY(on.skipped.isEmpty());
        QCOMPARE(on.folders, QStringList{"Music/X"});
        QCOMPARE(paths(on.copies), (QStringList{"Music/X/a.mp3", "Music/Y"}));
        QCOMPARE(removed(on), (QStringList{"Music/X", "Music/Y/old.mp3", "Music/Y"}));
    }

    void linksAndUnreadableAreSkipped()
    {
        SyncListing lib = withAreas({file("Music/a.mp3")});
        lib.links = {"Music/link"};
        lib.unreadable = {"Music/locked"};
        SyncListing ipod = withAreas({file("Music/link/old.mp3"), file("Music/locked/old.mp3")});
        const SyncPlan p = planSync(lib, ipod, true);
        QCOMPARE(p.skipped.size(), 2);
        QCOMPARE(p.skipped.at(0).reason, SkipReason::Link);
        QCOMPARE(p.skipped.at(1).reason, SkipReason::Unreadable);
        QVERIFY(p.removals.isEmpty()); // what the library could not show is never removed
    }

    void mirrorRemovesAndOffKeeps()
    {
        const QList<SyncEntry> ipod = {file("Music/old.mp3", 7),        folder("Music/Gone"),
                                       file("Music/Gone/b.mp3", 3),     folder("Music/Gone/Sub"),
                                       file("Music/Gone/Sub/c.mp3", 1), file("Podcasts/p.mp3"),
                                       file("Audiobooks/q.m4b")};
        const SyncPlan off = plan({}, ipod, false);
        QVERIFY(off.removals.isEmpty());
        const SyncPlan on = plan({}, ipod, true);
        QCOMPARE(removed(on),
                 (QStringList{"Audiobooks/q.m4b", "Music/Gone/Sub/c.mp3", "Music/Gone/b.mp3",
                              "Music/old.mp3", "Podcasts/p.mp3", "Music/Gone/Sub", "Music/Gone"}));
        QCOMPARE(on.removals.at(5).isFolder, true);
        QCOMPARE(on.removals.at(6).files, 2);
        QCOMPARE(on.removals.at(3).size, 7);
    }
    void playlistsNeverRemoved()
    {
        const SyncPlan p = plan(
            {}, {file("Playlists/a.m3u8"), folder("Playlists/Sub"), file("Playlists/Sub/b.m3u")},
            true);
        QVERIFY(p.removals.isEmpty());
    }
    void mirrorKeep()
    {
        const SyncPlan p = plan({},
                                {folder("Audiobooks/Book"), file("Audiobooks/Book/ch1.m4b"),
                                 file("Audiobooks/Book/ch1.BMARK"), file("Music/list.M3U8"),
                                 file("Music/x.m3u"), file("Music/y.mp3"), folder("Music/Empty"),
                                 folder("Music/Keep"), file("Music/Keep/z.Bmark")},
                                true);
        QCOMPARE(removed(p),
                 (QStringList{"Audiobooks/Book/ch1.m4b", "Music/y.mp3", "Music/Empty"}));
    }
    void unreadableIpodFolderAndParentsKept()
    {
        SyncListing ipod = withAreas({folder("Music/A"), folder("Music/A/B"), folder("Music/C")});
        ipod.unreadable = {"Music/A/B"};
        const SyncPlan p = planSync(withAreas({}), ipod, true);
        QCOMPARE(removed(p), QStringList{"Music/C"});
        QCOMPARE(p.ipodUnreadable, 1);
    }
    void unreadableLibraryNeverMirrors()
    {
        SyncListing lib;
        lib.readable = false;
        const SyncPlan p = planSync(lib, withAreas({file("Music/a.mp3")}), true);
        QVERIFY(p.removals.isEmpty());
    }

    void leftoversRemovedMirrorOffAndOn()
    {
        const QList<SyncEntry> ipod = {file("Music/.a.mp3.tacetos-part", 4),
                                       file("Playlists/.p.m3u.tacetos-part", 2)};
        for (const bool mirror : {false, true}) {
            const SyncPlan p = plan({}, ipod, mirror);
            QCOMPARE(p.leftovers.size(), 2);
            QCOMPARE(p.leftovers.first().path, QString("Music/.a.mp3.tacetos-part"));
            QVERIFY(p.removals.isEmpty());
        }
    }
    void caseLeftoverRenamedNeverRemoved()
    {
        SyncEntry cut = folder("Music/Rap");
        cut.realPath = "Music/Rap.tacetos-case";
        SyncEntry child = file("Music/Rap/a.mp3");
        child.realPath = "Music/Rap.tacetos-case/a.mp3";
        SyncEntry orphan = folder("Music/Orphan");
        orphan.realPath = "Music/Orphan.tacetos-case";
        // To the name of the library, or back to its own name; children listed under the plain
        // name.
        const SyncPlan p =
            plan({folder("Music/rap"), file("Music/rap/a.mp3")}, {cut, child, orphan}, true);
        QCOMPARE(p.same, 1);
        QCOMPARE(p.renames.size(), 2);
        QCOMPARE(p.renames.at(0).from, QString("Music/Orphan.tacetos-case"));
        QCOMPARE(p.renames.at(0).newName, QString("Orphan"));
        QCOMPARE(p.renames.at(1).from, QString("Music/Rap.tacetos-case"));
        QCOMPARE(p.renames.at(1).newName, QString("rap"));
        QCOMPARE(removed(p), QStringList{}); // the orphan folder is not removed
    }

    void listsInTheOrderOfThePathsAndPlansEqual()
    {
        const QList<SyncEntry> lib = {file("Music/b.mp3"), file("Music/a.mp3"),
                                      file("Music/c.mp3", 9), folder("Music/z"), folder("Music/y")};
        const QList<SyncEntry> ipod = {file("Music/c.mp3", 1), file("Music/old2.mp3"),
                                       file("Music/old1.mp3")};
        const SyncPlan one = plan(lib, ipod, true);
        QCOMPARE(paths(one.copies), (QStringList{"Music/a.mp3", "Music/b.mp3"}));
        QCOMPARE(one.folders, (QStringList{"Music/y", "Music/z"}));
        QCOMPARE(removed(one), (QStringList{"Music/old1.mp3", "Music/old2.mp3"}));
        QCOMPARE(one, plan(lib, ipod, true));
        QVERIFY(one != plan(lib, ipod, false));
    }

    void sameRemovalsComparesWhatIsRemoved()
    {
        const SyncPlan a = plan({}, {file("Music/x.mp3")}, true);
        SyncPlan b = a;
        b.copies.append(PlannedFile{});
        QVERIFY(sameRemovals(a, b));
        QVERIFY(!sameRemovals(a, plan({}, {file("Music/x.mp3"), file("Music/y.mp3")}, true)));
        QVERIFY(!sameRemovals(a, plan({}, {file("Music/z.mp3")}, true)));
    }

    void logLinesHaveNoNames()
    {
        const SyncPlan p =
            plan({file("Music/Secret Artist.mp3"), file("Music/Big.mp3", kFat32FileMax)},
                 {file("Music/gone.mp3")}, true);
        QCOMPARE(
            planLogText(p, true),
            QString("plan: 1 to copy, 0 to replace, 1 to remove, 0 renamed, 0 folders, 1 skipped, "
                    "0 same, 100 bytes, mirror on"));
        QCOMPARE(skippedLogText(p), QString("skipped: 1 too-big"));
        QVERIFY(!planLogText(p, true).contains("Secret"));
        QVERIFY(skippedLogText(plan({}, {})).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestSyncDifferences)
#include "tst_sync_differences.moc"
