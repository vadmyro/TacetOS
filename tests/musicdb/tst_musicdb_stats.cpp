// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "dbstats.h"

#include <QtTest>

using namespace tacetos::musicdb;

namespace {

DbTrack make(const char *path, const char *artist = "A", const char *album = "B",
             const char *title = "T", qint32 length = 200000)
{
    DbTrack t;
    t.texts[FieldFileName] = path;
    t.texts[FieldArtist] = artist;
    t.texts[FieldAlbum] = album;
    t.texts[FieldTitle] = title;
    t.numbers[FieldLength] = length;
    return t;
}

DbTrack played(DbTrack t, qint32 count, qint32 lastPlayed = 0, qint32 flags = 0)
{
    t.numbers[FieldPlayCount] = count;
    t.numbers[FieldRating] = 8;
    t.numbers[FieldPlayTime] = 1234;
    t.numbers[FieldLastPlayed] = lastPlayed;
    t.numbers[FieldCommitId] = 2;
    t.numbers[FieldLastElapsed] = 55;
    t.numbers[FieldLastOffset] = 66;
    t.flags = flags;
    return t;
}

std::optional<OldDatabase> oldOf(const QVector<DbTrack> &tracks, qint32 serial = 10,
                                 qint32 commit = 4)
{
    OldDatabase o;
    o.header = DbHeader{serial, commit};
    o.tracks = tracks;
    return o;
}

} // namespace

class TestMusicDbStats : public QObject
{
    Q_OBJECT

private slots:
    void byPath();
    void byPathWithAndWithoutPrefix();
    void byTitleAndLength();
    void lengthLimit();
    void liveBeforeDeleted();
    void oneEntryOneTrack();
    void emptyEntrySkipped();
    void flagKept();
    void commitIdOfNewTracks();
    void headers();
    void noOldDatabase();
    void prefixStrip();
};

void TestMusicDbStats::byPath()
{
    const auto old = oldOf({played(make("/Music/a.mp3"), 3)});
    const KeptStatistics r = keepStatistics({make("/Music/a.mp3", "X", "Y", "Z", 5)}, old);
    QCOMPARE(r.kept, 1);
    QCOMPARE(r.tracks[0].numbers[FieldPlayCount], 3);
    QCOMPARE(r.tracks[0].numbers[FieldRating], 8);
    QCOMPARE(r.tracks[0].numbers[FieldPlayTime], 1234);
    QCOMPARE(r.tracks[0].numbers[FieldCommitId], 2);
    QCOMPARE(r.tracks[0].numbers[FieldLastElapsed], 55);
    QCOMPARE(r.tracks[0].numbers[FieldLastOffset], 66);
    // the other values are the new ones
    QCOMPARE(r.tracks[0].numbers[FieldLength], 5);
}

void TestMusicDbStats::byPathWithAndWithoutPrefix()
{
    auto r = keepStatistics({make("/Music/a.mp3", "X", "Y", "Z")},
                            oldOf({played(make("/<HDD0>/Music/a.mp3"), 3)}));
    QCOMPARE(r.tracks[0].numbers[FieldPlayCount], 3);
    r = keepStatistics({make("/<HDD0>/Music/a.mp3", "X", "Y", "Z")},
                       oldOf({played(make("/Music/a.mp3"), 4)}));
    QCOMPARE(r.tracks[0].numbers[FieldPlayCount], 4);
}

void TestMusicDbStats::byTitleAndLength()
{
    const auto old = oldOf({played(make("/Music/old.mp3", "A", "B", "T", 200000), 5)});
    const KeptStatistics r = keepStatistics({make("/Music/moved.mp3", "A", "B", "T", 200800)}, old);
    QCOMPARE(r.tracks[0].numbers[FieldPlayCount], 5);
}

void TestMusicDbStats::lengthLimit()
{
    const auto old = oldOf({played(make("/Music/old.mp3", "A", "B", "T", 200000), 5)});
    QCOMPARE(keepStatistics({make("/Music/n.mp3", "A", "B", "T", 201000)}, old).kept, 1);
    QCOMPARE(keepStatistics({make("/Music/n.mp3", "A", "B", "T", 201001)}, old).kept, 0);
    QCOMPARE(keepStatistics({make("/Music/n.mp3", "A", "B", "T", 199000)}, old).kept, 1);
    QCOMPARE(keepStatistics({make("/Music/n.mp3", "A", "B", "T", 198999)}, old).kept, 0);
    // another title never matches
    QCOMPARE(keepStatistics({make("/Music/n.mp3", "A", "B", "U", 200000)}, old).kept, 0);
}

void TestMusicDbStats::liveBeforeDeleted()
{
    DbTrack deleted = played(make("/Music/d.mp3", "A", "B", "T"), 9, 0, DB_FLAG_DELETED);
    DbTrack live = played(make("/Music/l.mp3", "A", "B", "T"), 2);
    const auto old = oldOf({deleted, live});
    const KeptStatistics r = keepStatistics({make("/Music/new.mp3", "A", "B", "T")}, old);
    QCOMPARE(r.tracks[0].numbers[FieldPlayCount], 2);
    // with only a deleted one, it is used
    const KeptStatistics r2 =
        keepStatistics({make("/Music/new.mp3", "A", "B", "T")}, oldOf({deleted}));
    QCOMPARE(r2.tracks[0].numbers[FieldPlayCount], 9);
}

void TestMusicDbStats::oneEntryOneTrack()
{
    const auto old = oldOf({played(make("/Music/o.mp3", "A", "B", "T"), 6)});
    const KeptStatistics r = keepStatistics(
        {make("/Music/1.mp3", "A", "B", "T"), make("/Music/2.mp3", "A", "B", "T")}, old);
    QCOMPARE(r.kept, 1);
    QCOMPARE(r.tracks[0].numbers[FieldPlayCount], 6);
    QCOMPARE(r.tracks[1].numbers[FieldPlayCount], 0);
    // the same path can feed only one track as well
    const KeptStatistics r2 = keepStatistics(
        {make("/Music/o.mp3", "A", "B", "T"), make("/Music/o.mp3", "A", "B", "T")}, old);
    QCOMPARE(r2.kept, 1);
}

void TestMusicDbStats::emptyEntrySkipped()
{
    DbTrack empty = make("/Music/a.mp3", "A", "B", "T");
    const DbTrack second = played(make("/Music/b.mp3", "A", "B", "T"), 7);
    const KeptStatistics r =
        keepStatistics({make("/Music/a.mp3", "A", "B", "T")}, oldOf({empty, second}));
    // the entry of the same path has nothing to give: the title match is used
    QCOMPARE(r.tracks[0].numbers[FieldPlayCount], 7);
    QCOMPARE(keepStatistics({make("/Music/a.mp3", "A", "B", "T")}, oldOf({empty})).kept, 0);
}

void TestMusicDbStats::flagKept()
{
    const auto old = oldOf({played(make("/Music/a.mp3"), 1, 0, DB_FLAG_STATS_CHANGED),
                            played(make("/Music/b.mp3", "C", "D", "E"), 1)});
    const KeptStatistics r =
        keepStatistics({make("/Music/a.mp3"), make("/Music/b.mp3", "C", "D", "E")}, old);
    QCOMPARE(r.tracks[0].flags, DB_FLAG_STATS_CHANGED);
    QCOMPARE(r.tracks[1].flags, 0);
}

void TestMusicDbStats::commitIdOfNewTracks()
{
    const auto old = oldOf({played(make("/Music/a.mp3"), 1)}, 10, 4);
    const KeptStatistics r =
        keepStatistics({make("/Music/a.mp3"), make("/Music/new.mp3", "Q", "R", "S")}, old);
    QCOMPARE(r.tracks[0].numbers[FieldCommitId], 2); // kept
    QCOMPARE(r.tracks[1].numbers[FieldCommitId], 4); // the old header's
    QCOMPARE(r.tracks[1].numbers[FieldPlayCount], 0);
}

void TestMusicDbStats::headers()
{
    // serial of the old header, commit id plus one
    auto r =
        keepStatistics({make("/Music/a.mp3")}, oldOf({played(make("/Music/a.mp3"), 1, 5)}, 10, 4));
    QCOMPARE(r.header, (DbHeader{10, 5}));
    // a last played above the serial
    r = keepStatistics({make("/Music/a.mp3")}, oldOf({played(make("/Music/a.mp3"), 1, 20)}, 10, 4));
    QCOMPARE(r.header.serial, 21);
    QCOMPARE(r.header.commitId, 5);
    // an old database with nothing kept: serial unchanged
    r = keepStatistics({make("/Music/z.mp3", "Q", "Q", "Q")},
                       oldOf({played(make("/Music/a.mp3"), 1, 20)}, 10, 4));
    QCOMPARE(r.header, (DbHeader{10, 5}));
}

void TestMusicDbStats::noOldDatabase()
{
    DbTrack t = make("/Music/a.mp3");
    t.numbers[FieldPlayCount] = 3;
    const KeptStatistics r = keepStatistics({t}, std::nullopt);
    QCOMPARE(r.header, (DbHeader{0, 1}));
    QCOMPARE(r.tracks[0].numbers[FieldPlayCount], 3); // untouched
    QCOMPARE(r.tracks[0].numbers[FieldCommitId], 0);
    QCOMPARE(r.kept, 0);
}

void TestMusicDbStats::prefixStrip()
{
    QCOMPARE(withoutVolumePrefix("/<HDD0>/Music/a"), QByteArray("/Music/a"));
    QCOMPARE(withoutVolumePrefix("/<HDD12>/Music/a"), QByteArray("/Music/a"));
    QCOMPARE(withoutVolumePrefix("/Music/a"), QByteArray("/Music/a"));
    QCOMPARE(withoutVolumePrefix("/<HDD>/Music/a"), QByteArray("/<HDD>/Music/a"));
}

QTEST_GUILESS_MAIN(TestMusicDbStats)
#include "tst_musicdb_stats.moc"
