// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "dbtracks.h"

#include <QtTest>

using namespace tacetos::musicdb;
using tacetos::library::ReadStatus;
using tacetos::library::TrackInfo;

namespace {

TrackInfo info()
{
    TrackInfo i;
    i.status = ReadStatus::Ok;
    i.title = QStringLiteral("Title");
    i.artist = QStringLiteral("Artist");
    i.album = QStringLiteral("Album");
    i.year = 2001;
    i.durationMs = 200000;
    i.bitrateKbps = 192;
    return i;
}

DbTrack make(const TrackInfo &i, const QString &format = QStringLiteral("mp3"),
             const QString &prefix = QString(), qint64 size = 1000)
{
    const auto t =
        dbTrackFrom(i, QStringLiteral("Music/a.mp3"), prefix, format, size,
                    QDateTime::fromSecsSinceEpoch(1000000, QTimeZone::UTC), QTimeZone::UTC);
    return t.value();
}

} // namespace

class TestMusicDbTracks : public QObject
{
    Q_OBJECT

private slots:
    void emptyTexts();
    void untaggedTypedByHand();
    void grouping();
    void canonicalArtist();
    void comment();
    void cutAtWholeCharacter();
    void paths();
    void longPath();
    void leadingNumbers_data();
    void leadingNumbers();
    void trackNumber();
    void year();
    void flacBitrate();
    void otherBitrate();
    void fatTimes();
};

void TestMusicDbTracks::emptyTexts()
{
    TrackInfo i;
    const DbTrack t = make(i);
    for (int f : {FieldTitle, FieldArtist, FieldAlbum, FieldGenre, FieldComposer, FieldAlbumArtist,
                  FieldComment, FieldGrouping, FieldCanonicalArtist})
        QCOMPARE(t.texts[f], QByteArray("<Untagged>"));
    QCOMPARE(t.path(), QByteArray("/Music/a.mp3"));
    QCOMPARE(t.flags, 0);
    for (int f : {FieldPlayCount, FieldRating, FieldPlayTime, FieldLastPlayed, FieldCommitId,
                  FieldLastElapsed, FieldLastOffset})
        QCOMPARE(t.numbers[f], 0);
}

void TestMusicDbTracks::untaggedTypedByHand()
{
    TrackInfo i = info();
    i.artist = QStringLiteral("<untagged>");
    i.albumArtist = QStringLiteral("AA");
    i.album = QStringLiteral("<UNTAGGED>");
    const DbTrack t = make(i);
    QCOMPARE(t.texts[FieldArtist], QByteArray("<Untagged>"));
    QCOMPARE(t.texts[FieldAlbum], QByteArray("<Untagged>"));
    // an empty artist falls back on the album artist
    QCOMPARE(t.texts[FieldCanonicalArtist], QByteArray("AA"));
}

void TestMusicDbTracks::grouping()
{
    TrackInfo i = info();
    i.grouping = {QStringLiteral("Jazz"), QStringLiteral("Live")};
    QCOMPARE(make(i).texts[FieldGrouping], QByteArray("Jazz; Live"));
    i.grouping.clear();
    QCOMPARE(make(i).texts[FieldGrouping], QByteArray("Title"));
    i.title.clear();
    QCOMPARE(make(i).texts[FieldGrouping], QByteArray("<Untagged>"));
}

void TestMusicDbTracks::canonicalArtist()
{
    TrackInfo i = info();
    i.albumArtist = QStringLiteral("AA");
    QCOMPARE(make(i).texts[FieldCanonicalArtist], QByteArray("Artist"));
    i.artist.clear();
    QCOMPARE(make(i).texts[FieldCanonicalArtist], QByteArray("AA"));
    i.albumArtist.clear();
    QCOMPARE(make(i).texts[FieldCanonicalArtist], QByteArray("<Untagged>"));
}

void TestMusicDbTracks::comment()
{
    QCOMPARE(make(info()).texts[FieldComment], QByteArray("<Untagged>"));
}

void TestMusicDbTracks::cutAtWholeCharacter()
{
    TrackInfo i = info();
    i.title = QString(300, QChar(0x00E9)); // 600 bytes of é
    const QByteArray cut = make(i).texts[FieldTitle];
    QCOMPARE(cut.size(), 520);
    QCOMPARE(QString::fromUtf8(cut), QString(260, QChar(0x00E9)));

    // a three-byte character straddling the limit goes whole
    i.title = QString(519, QLatin1Char('a')) + QChar(0x20AC);
    QCOMPARE(make(i).texts[FieldTitle].size(), 519);
    i.title = QString(520, QLatin1Char('a')) + QChar(0x20AC);
    QCOMPARE(make(i).texts[FieldTitle].size(), 520);
    // 520 bytes exactly stay
    i.title = QString(520, QLatin1Char('a'));
    QCOMPARE(make(i).texts[FieldTitle].size(), 520);
}

void TestMusicDbTracks::paths()
{
    QCOMPARE(make(info(), "mp3", "/<HDD0>").path(), QByteArray("/<HDD0>/Music/a.mp3"));
    QCOMPARE(make(info()).path(), QByteArray("/Music/a.mp3"));
}

void TestMusicDbTracks::longPath()
{
    const QString name = QString(520, QLatin1Char('x'));
    auto t = dbTrackFrom(info(), QStringLiteral("Music/") + name, QString(), QStringLiteral("mp3"),
                         1, QDateTime::fromSecsSinceEpoch(0, QTimeZone::UTC), QTimeZone::UTC);
    QVERIFY(!t.has_value());
    // 520 bytes with the slash: kept
    t = dbTrackFrom(info(), QString(519, QLatin1Char('x')), QString(), QStringLiteral("mp3"), 1,
                    QDateTime::fromSecsSinceEpoch(0, QTimeZone::UTC), QTimeZone::UTC);
    QVERIFY(t.has_value());
    // the prefix counts
    t = dbTrackFrom(info(), QString(519, QLatin1Char('x')), QStringLiteral("/<HDD0>"),
                    QStringLiteral("mp3"), 1, QDateTime::fromSecsSinceEpoch(0, QTimeZone::UTC),
                    QTimeZone::UTC);
    QVERIFY(!t.has_value());
}

void TestMusicDbTracks::leadingNumbers_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<int>("expected");
    QTest::newRow("slash") << "3/12" << 3;
    QTest::newRow("spaces and zero") << " 07" << 7;
    QTest::newRow("letter first") << "A1" << 0;
    QTest::newRow("negative") << "-2" << -2;
    QTest::newRow("plus") << "+5x" << 5;
    QTest::newRow("tab") << "\t9" << 9;
    QTest::newRow("empty") << "" << 0;
    QTest::newRow("sign only") << "-" << 0;
    QTest::newRow("huge") << "99999999999999999999" << 2147483647;
}

void TestMusicDbTracks::leadingNumbers()
{
    QFETCH(QString, text);
    QFETCH(int, expected);
    QCOMPARE(leadingNumber(text), expected);
    TrackInfo i = info();
    i.disc = text;
    QCOMPARE(make(i).numbers[FieldDisc], expected);
}

void TestMusicDbTracks::trackNumber()
{
    TrackInfo i = info();
    i.track = QStringLiteral("3/12");
    QCOMPARE(make(i).numbers[FieldTrack], 3);
    i.track = QStringLiteral("0");
    QCOMPARE(make(i).numbers[FieldTrack], -1);
    i.track = QString();
    QCOMPARE(make(i).numbers[FieldTrack], -1);
    i.track = QStringLiteral("-4");
    QCOMPARE(make(i).numbers[FieldTrack], -1);
}

void TestMusicDbTracks::year()
{
    TrackInfo i = info();
    i.year = 1800;
    QCOMPARE(make(i, "flac").numbers[FieldYear], 0);
    QCOMPARE(make(i, "opus").numbers[FieldYear], 0);
    QCOMPARE(make(i, "mp3").numbers[FieldYear], 1800);
    i.year = 1999;
    QCOMPARE(make(i, "flac").numbers[FieldYear], 1999);
}

void TestMusicDbTracks::flacBitrate()
{
    TrackInfo i = info();
    i.durationMs = 3000;
    i.bitrateKbps = 999;
    // 10000 bytes * 8 / 3000 ms = 26.67, rounded down
    QCOMPARE(make(i, "flac", QString(), 10000).numbers[FieldBitrate], 26);
    i.durationMs = 0;
    QCOMPARE(make(i, "flac", QString(), 10000).numbers[FieldBitrate], 0);
}

void TestMusicDbTracks::otherBitrate()
{
    QCOMPARE(make(info()).numbers[FieldBitrate], 192);
    QCOMPARE(make(info()).numbers[FieldLength], 200000);
}

void TestMusicDbTracks::fatTimes()
{
    // 2026-01-01 10:00:03 UTC, in a zone one hour ahead: local 11:00:03, rounded to 11:00:02,
    // counted as UTC.
    const QDateTime utc(QDate(2026, 1, 1), QTime(10, 0, 3), QTimeZone::UTC);
    const QTimeZone ahead = QTimeZone::fromSecondsAheadOfUtc(3600);
    const qint64 expected =
        QDateTime(QDate(2026, 1, 1), QTime(11, 0, 2), QTimeZone::UTC).toSecsSinceEpoch();
    QCOMPARE(qint64(fatTime(utc, ahead)), expected);
    // In UTC the time is the file time with an even second.
    QCOMPARE(qint64(fatTime(utc, QTimeZone::UTC)),
             QDateTime(QDate(2026, 1, 1), QTime(10, 0, 2), QTimeZone::UTC).toSecsSinceEpoch());
    const QDateTime even(QDate(2026, 1, 1), QTime(10, 0, 4), QTimeZone::UTC);
    QCOMPARE(qint64(fatTime(even, QTimeZone::UTC)), even.toSecsSinceEpoch());
    // Through dbTrackFrom
    const auto t = dbTrackFrom(info(), QStringLiteral("Music/a.mp3"), QString(),
                               QStringLiteral("mp3"), 1, utc, ahead);
    QCOMPARE(qint64(t->numbers[FieldModified]), expected);
}

QTEST_GUILESS_MAIN(TestMusicDbTracks)
#include "tst_musicdb_tracks.moc"
