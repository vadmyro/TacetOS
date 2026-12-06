// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "musicdb.h"

#include <QtTest>

using namespace tacetos::musicdb;

namespace {

DbTrack track(const char *title, const char *artist = "", const char *path = "/Music/a.mp3")
{
    DbTrack t;
    t.texts[FieldTitle] = title;
    t.texts[FieldArtist] = artist;
    t.texts[FieldFileName] = path;
    return t;
}

qint32 le(const QByteArray &d, int offset)
{
    quint32 v = 0;
    for (int i = 3; i >= 0; --i)
        v = (v << 8) | static_cast<uchar>(d[offset + i]);
    return static_cast<qint32>(v);
}

QByteArray bytes(std::initializer_list<int> values)
{
    QByteArray out;
    for (int v : values)
        out.append(static_cast<char>(v));
    return out;
}

// Turns every number of a file into big endian, as a big-endian writer would have written it.
QByteArray swapTextFile(const QByteArray &file, bool padded)
{
    QByteArray out = file;
    auto swap4 = [&](int at) { std::reverse(out.begin() + at, out.begin() + at + 4); };
    swap4(0);
    swap4(4);
    swap4(8);
    int pos = 12;
    while (pos + 8 <= file.size()) {
        const qint32 length = le(file, pos);
        swap4(pos);
        swap4(pos + 4);
        pos += 8 + length;
        Q_UNUSED(padded)
    }
    return out;
}

QByteArray swapMaster(const QByteArray &file)
{
    QByteArray out = file;
    for (int at = 0; at + 4 <= out.size(); at += 4)
        std::reverse(out.begin() + at, out.begin() + at + 4);
    return out;
}

} // namespace

class TestMusicDbBuild : public QObject
{
    Q_OBJECT

private slots:
    void filesAndHeaders();
    void masterDataSize();
    void spec44Example();
    void padding_data();
    void padding();
    void fileNameFile();
    void trackIndexes();
    void order();
    void merging();
    void emptyTextIsUntagged();
    void roundTrip();
    void bigEndian();
    void reasons();
};

void TestMusicDbBuild::filesAndHeaders()
{
    const QVector<DbTrack> tracks = {track("A", "x", "/Music/1.mp3"),
                                     track("B", "y", "/Music/2.mp3"),
                                     track("C", "x", "/Music/3.mp3")};
    const DbFiles files = buildDatabase(tracks);
    QCOMPARE(files.size(), 11);
    QStringList expected = {"database_idx.tcd"};
    for (int n : {0, 1, 2, 3, 4, 5, 6, 7, 8, 12})
        expected << QStringLiteral("database_%1.tcd").arg(n);
    expected.sort();
    QCOMPARE(files.keys(), expected);

    for (auto it = files.begin(); it != files.end(); ++it) {
        QCOMPARE(le(it.value(), 0), qint32(0x54434810));
        if (it.key() == "database_idx.tcd")
            continue;
        QCOMPARE(le(it.value(), 4), qint32(it.value().size() - 12));
    }
    // artist: Untagged is not there (all have one), x merged
    QCOMPARE(le(files["database_0.tcd"], 8), 2);
    QCOMPARE(le(files["database_3.tcd"], 8), 3);
    QCOMPARE(le(files["database_4.tcd"], 8), 3);
    QCOMPARE(le(files["database_1.tcd"], 8), 1); // all albums are <Untagged>
    const QByteArray master = files["database_idx.tcd"];
    QCOMPARE(le(master, 8), 3);
    QCOMPARE(le(master, 12), 0); // serial
    QCOMPARE(le(master, 16), 1); // commit id
    QCOMPARE(le(master, 20), 0); // dirty
    QCOMPARE(master.size(), 24 + 3 * 96);
}

void TestMusicDbBuild::masterDataSize()
{
    // One track whose ten texts are all `<Untagged>` but the title and the path: each merged
    // file is 12 + 24 bytes (data 24), nine texts other than the path.
    DbTrack t = track("abcdefg", "", "/a"); // title 7 bytes + zero = 8: no padding
    const DbFiles files = buildDatabase({t});
    qint64 sum = 24 + 96;
    for (int n : {0, 1, 2, 3, 5, 6, 7, 8, 12})
        sum += files[QStringLiteral("database_%1.tcd").arg(n)].size() - 12;
    QCOMPARE(le(files["database_idx.tcd"], 4), qint32(sum));
    // eight merged files at 24 bytes of data (one Untagged entry), the title file at 16.
    QCOMPARE(sum, qint64(24 + 96 + 8 * 24 + 16));
}

void TestMusicDbBuild::spec44Example()
{
    DbTrack t0 = track("Mid", "", "/Music/0.mp3");
    DbTrack t1 = track("alpha", "Beta", "/Music/1.mp3");
    DbTrack t2 = track("Zeta", "beta", "/Music/2.mp3");
    const DbFiles files = buildDatabase({t0, t1, t2});

    QByteArray expected;
    expected += bytes({0x10, 0x48, 0x43, 0x54, 0x28, 0, 0, 0, 0x02, 0, 0, 0});
    expected += bytes({0x10, 0, 0, 0, 0xff, 0xff, 0xff, 0xff});
    expected += "<Untagged>";
    expected += QByteArray(1, '\0');
    expected += "XXXXX";
    expected += bytes({0x08, 0, 0, 0, 0xff, 0xff, 0xff, 0xff});
    expected += "Beta";
    expected += QByteArray(1, '\0');
    expected += "XXX";
    QCOMPARE(expected.size(), 52);
    QCOMPARE(files["database_0.tcd"], expected);

    // The title file: alpha (track 1), Mid (track 0), Zeta (track 2).
    const QByteArray titles = files["database_3.tcd"];
    QCOMPARE(le(titles, 8), 3);
    QCOMPARE(le(titles, 12 + 4), 1);
    QVERIFY(titles.mid(12 + 8, 5) == "alpha");
    QCOMPARE(le(titles, 12 + 16 + 4), 0);
    QCOMPARE(le(titles, 12 + 32 + 4), 2);
}

void TestMusicDbBuild::padding_data()
{
    QTest::addColumn<int>("length");
    for (int n = 1; n <= 9; ++n)
        QTest::newRow(qPrintable(QString::number(n))) << n;
}

void TestMusicDbBuild::padding()
{
    QFETCH(int, length);
    const QByteArray text(length, 'q');
    const DbFiles files = buildDatabase({track(text)});
    const QByteArray titles = files["database_3.tcd"];
    const qint32 l = le(titles, 12);
    QCOMPARE((8 + l) % 8, 0);
    QCOMPARE(l, (length + 1 + 7) / 8 * 8);
    QCOMPARE(titles.size(), 12 + 8 + l);
    QCOMPARE(titles.mid(12 + 8, length), text);
    QCOMPARE(titles[12 + 8 + length], '\0');
    for (int i = length + 1; i < l; ++i)
        QCOMPARE(titles[12 + 8 + i], 'X');
    // 4 bytes: 3 padding (section 4.2); 7 bytes: none.
    if (length == 4)
        QCOMPARE(l, 8);
    if (length == 7)
        QCOMPARE(l, 8);
}

void TestMusicDbBuild::fileNameFile()
{
    const DbFiles files = buildDatabase({track("t", "", "/Music/abc.mp3"), track("u", "", "/x")});
    const QByteArray f = files["database_4.tcd"];
    QCOMPARE(le(f, 8), 2);
    // L = path bytes + zero, no padding
    QCOMPARE(le(f, 12), 15);
    QCOMPARE(le(f, 16), 0);
    QCOMPARE(f.mid(20, 14), QByteArray("/Music/abc.mp3"));
    QCOMPARE(f[34], '\0');
    QCOMPARE(le(f, 35), 3);
    QCOMPARE(le(f, 39), 1);
    QCOMPARE(f.mid(43, 2), QByteArray("/x"));
    QCOMPARE(f.size(), 46);
    QCOMPARE(le(f, 4), 34);
}

void TestMusicDbBuild::trackIndexes()
{
    const DbFiles files = buildDatabase({track("b", "a1", "/p0"), track("a", "a2", "/p1")});
    const QByteArray artists = files["database_0.tcd"];
    QCOMPARE(le(artists, 16), -1);
    QCOMPARE(le(artists, 12 + 16 + 4), -1);
    // title file: a (track 1), b (track 0)
    const QByteArray titles = files["database_3.tcd"];
    QCOMPARE(le(titles, 16), 1);
    QCOMPARE(le(titles, 12 + 16 + 4), 0);
    const QByteArray names = files["database_4.tcd"];
    QCOMPARE(le(names, 16), 0);
    // position of the second path entry
    const QByteArray master = files["database_idx.tcd"];
    const int second = 24 + 96;
    QCOMPARE(le(master, second + 4 * FieldFileName), 12 + 8 + 4);
    QCOMPARE(le(names, le(master, second + 4 * FieldFileName) + 4), 1);
}

void TestMusicDbBuild::order()
{
    // <Untagged> first; capitals of ASCII only; a text that starts another comes first.
    QCOMPARE(compareDbTexts("<Untagged>", "a"), -1);
    QCOMPARE(compareDbTexts("a", "<Untagged>"), 1);
    QCOMPARE(compareDbTexts("<Untagged>", "<Untagged>"), 0);
    QCOMPARE(compareDbTexts("B", "a"), 1);
    QCOMPARE(compareDbTexts("a", "B"), -1);
    QCOMPARE(compareDbTexts("Beta", "beta"), 0);
    QCOMPARE(compareDbTexts("\xC3\x89", "z"), 1);        // É after z
    QCOMPARE(compareDbTexts("\xC3\xA9", "\xC3\x89"), 1); // é and É apart
    QCOMPARE(compareDbTexts("ab", "abc"), -1);
    QCOMPARE(compareDbTexts("abc", "ab"), 1);

    const DbFiles files = buildDatabase({track("m", "z"), track("m2", "\xC3\x89"), track("m3", "Z"),
                                         track("m4", ""), track("m5", "ab"), track("m6", "a")});
    const QByteArray artists = files["database_0.tcd"];
    QList<QByteArray> seen;
    int pos = 12;
    while (pos < artists.size()) {
        const qint32 l = le(artists, pos);
        seen << QByteArray(artists.constData() + pos + 8);
        pos += 8 + l;
    }
    QCOMPARE(seen, (QList<QByteArray>{"<Untagged>", "a", "ab", "z", "\xC3\x89"}));

    // Equal titles keep the order of their track indexes.
    const DbFiles t = buildDatabase({track("same", "", "/0"), track("Same", "", "/1"),
                                     track("A", "", "/2"), track("same", "", "/3")});
    const QByteArray titles = t["database_3.tcd"];
    QList<int> indexes;
    pos = 12;
    while (pos < titles.size()) {
        indexes << le(titles, pos + 4);
        pos += 8 + le(titles, pos);
    }
    QCOMPARE(indexes, (QList<int>{2, 0, 1, 3}));
}

void TestMusicDbBuild::merging()
{
    const DbFiles files =
        buildDatabase({track("t1", "Beta"), track("t2", "beta"), track("t3", "Gamma")});
    const QByteArray artists = files["database_0.tcd"];
    QCOMPARE(le(artists, 8), 2);
    QCOMPARE(QByteArray(artists.constData() + 12 + 8), QByteArray("Beta"));
    const QByteArray master = files["database_idx.tcd"];
    QCOMPARE(le(master, 24), le(master, 24 + 96));
    QVERIFY(le(master, 24) != le(master, 24 + 192));
    QCOMPARE(le(master, 24), 12);
}

void TestMusicDbBuild::emptyTextIsUntagged()
{
    const DbFiles files = buildDatabase({track("t")});
    QCOMPARE(QByteArray(files["database_1.tcd"].constData() + 20), QByteArray("<Untagged>"));
}

void TestMusicDbBuild::roundTrip()
{
    DbTrack a = track("T 1", "Art", "/<HDD0>/Music/a.mp3");
    a.texts[FieldAlbum] = "Alb";
    a.texts[FieldGenre] = "Rock";
    a.texts[FieldComposer] = "C";
    a.texts[FieldComment] = "<Untagged>";
    a.texts[FieldAlbumArtist] = "AA";
    a.texts[FieldGrouping] = "G";
    a.texts[FieldCanonicalArtist] = "Art";
    for (int f : {FieldYear, FieldDisc, FieldTrack, FieldBitrate, FieldLength, FieldPlayCount,
                  FieldRating, FieldPlayTime, FieldLastPlayed, FieldCommitId, FieldModified,
                  FieldLastElapsed, FieldLastOffset})
        a.numbers[f] = 100 + f;
    a.flags = DB_FLAG_STATS_CHANGED;
    DbTrack b = track("T 0", "", "/<HDD0>/Music/b.mp3");
    DbTrack expectedB = b;
    for (int f : {FieldAlbum, FieldGenre, FieldComposer, FieldComment, FieldAlbumArtist,
                  FieldGrouping, FieldCanonicalArtist, FieldArtist})
        expectedB.texts[f] = "<Untagged>";

    const DbHeader header{7, 3};
    const ReadResult read = readDatabase(buildDatabase({a, b}, header));
    QVERIFY2(read.ok, qPrintable(read.reason));
    QCOMPARE(read.database.header, header);
    QCOMPARE(read.database.tracks.size(), 2);
    QVERIFY(read.database.tracks[0] == a);
    QVERIFY(read.database.tracks[1] == expectedB);
}

void TestMusicDbBuild::bigEndian()
{
    DbTrack a = track("T 1", "Art", "/Music/a.mp3");
    a.numbers[FieldLength] = 123456;
    a.numbers[FieldPlayCount] = 4;
    const DbFiles little = buildDatabase({a, track("x", "y", "/Music/b.mp3")}, DbHeader{5, 2});
    DbFiles big;
    for (auto it = little.begin(); it != little.end(); ++it) {
        big.insert(it.key(), it.key() == "database_idx.tcd" ? swapMaster(it.value())
                                                            : swapTextFile(it.value(), true));
    }
    // The file-name entries have no padding: the walk of swapTextFile uses their own length.
    QVERIFY(big["database_idx.tcd"] != little["database_idx.tcd"]);
    const ReadResult a1 = readDatabase(little);
    const ReadResult a2 = readDatabase(big);
    QVERIFY2(a2.ok, qPrintable(a2.reason));
    QCOMPARE(a2.database.header, a1.database.header);
    QCOMPARE(a2.database.tracks, a1.database.tracks);
}

void TestMusicDbBuild::reasons()
{
    DbTrack a = track("T", "A", "/Music/a.mp3");
    const DbFiles good = buildDatabase({a});
    QVERIFY(readDatabase(good).ok);

    DbFiles f = good;
    f.remove("database_idx.tcd");
    QCOMPARE(readDatabase(f).reason, QString("missing"));
    f = good;
    f.remove("database_4.tcd");
    QCOMPARE(readDatabase(f).reason, QString("missing"));
    QCOMPARE(readDatabase(DbFiles()).reason, QString("missing"));

    f = good;
    f["database_idx.tcd"][0] = 0;
    QCOMPARE(readDatabase(f).reason, QString("bad-magic"));
    f = good;
    f["database_4.tcd"][1] = 0;
    QCOMPARE(readDatabase(f).reason, QString("bad-magic"));

    f = good;
    f["database_idx.tcd"][20] = 1;
    QCOMPARE(readDatabase(f).reason, QString("dirty"));

    f = good;
    f["database_idx.tcd"].chop(1);
    QCOMPARE(readDatabase(f).reason, QString("too-short"));

    // a position outside its file
    f = good;
    f["database_idx.tcd"][24 + 4 * FieldArtist] = 0x7f;
    QCOMPARE(readDatabase(f).reason, QString("bad-position"));
    // the file-name entry belongs to another track
    f = good;
    f["database_4.tcd"][16] = 5;
    QCOMPARE(readDatabase(f).reason, QString("bad-position"));
    // a text file shorter than the master says
    f = good;
    f["database_3.tcd"].truncate(14);
    QCOMPARE(readDatabase(f).reason, QString("bad-position"));
}

QTEST_GUILESS_MAIN(TestMusicDbBuild)
#include "tst_musicdb_build.moc"
