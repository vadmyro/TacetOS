// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "smart.h"

#include <QTemporaryDir>
#include <QTest>

using namespace tacetos::library;
using namespace tacetos::playlists;

namespace {

constexpr qint64 kDay = 24 * 60 * 60 * 1000;
constexpr qint64 kNow = 1000 * kDay;

CachedTrack track(const QString &path, const QString &artist = {}, int year = 0, qint64 added = 0)
{
    CachedTrack row;
    row.path = path;
    row.area = path.section(QLatin1Char('/'), 0, 0).toLower();
    row.info.status = ReadStatus::Ok;
    row.info.artist = artist;
    row.info.year = year;
    row.added = added;
    return row;
}

LibrarySettings settings()
{
    LibrarySettings result;
    result.genres = {QStringLiteral("Pop"), QStringLiteral("Rap")};
    result.languages = {QStringLiteral("US"), QStringLiteral("FR")};
    return result;
}

// `a` has every value, `b` has none.
QList<CachedTrack> pair()
{
    CachedTrack a = track("Music/Pop/US/a.mp3", "Beyoncé", 2000, kNow - 2 * kDay);
    a.info.grouping = {QStringLiteral("Chill")};
    const CachedTrack b = track("Podcasts/b.mp3", {}, 0, kNow - 100 * kDay);
    return {a, b};
}

QString names(const QList<CachedTrack> &tracks)
{
    QStringList result;
    for (const CachedTrack &row : tracks)
        result.append(row.path.section(QLatin1Char('/'), -1).section(QLatin1Char('.'), 0, 0));
    return result.join(QLatin1Char(' '));
}

QByteArray json(const QByteArray &rest)
{
    return "{\"format\": 1" + rest + "}";
}

QByteArray oneRule(const QByteArray &field, const QByteArray &op, const QByteArray &value)
{
    return json(", \"rules\": [{\"field\": \"" + field + "\", \"op\": \"" + op +
                "\", \"value\": " + value + "}]");
}

} // namespace

class TestPlaylistsSmart : public QObject
{
    Q_OBJECT

private slots:
    void writesTheBytesOfTheSpec();
    void defaultsAndUnknownKeys();
    void brokenFiles_data();
    void brokenFiles();
    void savesAndLoads();
    void fields_data();
    void fields();
    void allAnyNoneAndLimit();
    void onlyOkTracksOutOfTheInbox();
    void orders_data();
    void orders();
    void libraryOrder();
    void randomIsStable();
    void folderPlaylist();
};

void TestPlaylistsSmart::writesTheBytesOfTheSpec()
{
    const QByteArray bytes =
        "{\n"
        "  \"format\": 1,\n"
        "  \"match\": \"all\",\n"
        "  \"rules\": [\n"
        "    { \"field\": \"genre\", \"op\": \"is\", \"value\": \"Rap\" },\n"
        "    { \"field\": \"added\", \"op\": \"in-last-days\", \"value\": 30 }\n"
        "  ],\n"
        "  \"limit\": 50,\n"
        "  \"order\": \"added-newest\",\n"
        "  \"seed\": 0\n"
        "}\n";
    const SmartParseResult parsed = parseSmart(bytes);
    QVERIFY(parsed.ok());
    QCOMPARE(parsed.definition.rules.size(), 2);
    QCOMPARE(parsed.definition.limit, 50);
    QCOMPARE(writeSmart(parsed.definition), bytes);
}

void TestPlaylistsSmart::defaultsAndUnknownKeys()
{
    const SmartParseResult empty = parseSmart(json(""));
    QVERIFY(empty.ok());
    QVERIFY(empty.definition.match == SmartMatch::All);
    QVERIFY(empty.definition.order == SmartOrder::Library);
    QVERIFY(empty.definition.rules.isEmpty());
    QCOMPARE(empty.definition.limit, 0);
    QCOMPARE(empty.definition.seed, 0);

    const SmartParseResult parsed = parseSmart(
        json(", \"color\": \"red\", \"rules\": [{\"field\": \"year\", \"op\": \"between\", "
             "\"value\": [1990, 1999], \"note\": 1}]"));
    QVERIFY(parsed.ok());
    const QByteArray written = writeSmart(parsed.definition);
    QVERIFY(written.contains("\"value\": [1990, 1999], \"note\": 1 }"));
    QVERIFY(written.endsWith("\"seed\": 0,\n  \"color\": \"red\"\n}\n"));
    QCOMPARE(writeSmart(parseSmart(written).definition), written);
}

void TestPlaylistsSmart::brokenFiles_data()
{
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<QString>("problem");
    QTest::newRow("not json") << QByteArray("{") << "not-json";
    QTest::newRow("no format") << QByteArray("{}") << "format: unsupported-format";
    QTest::newRow("format 2") << QByteArray("{\"format\": 2}") << "format: unsupported-format";
    QTest::newRow("match type") << json(", \"match\": 1") << "match: wrong-type";
    QTest::newRow("match value") << json(", \"match\": \"one\"") << "match: unknown-value";
    QTest::newRow("rules type") << json(", \"rules\": {}") << "rules: wrong-type";
    QTest::newRow("rule type") << json(", \"rules\": [1]") << "rules entry 1: wrong-type";
    QTest::newRow("field") << oneRule("mood", "is", "\"x\"") << "rules entry 1: unknown-field";
    QTest::newRow("operator") << oneRule("genre", "like", "\"x\"")
                              << "rules entry 1: unknown-operator";
    QTest::newRow("operator of another field")
        << oneRule("genre", "has", "\"x\"") << "rules entry 1: unknown-operator";
    QTest::newRow("text value") << oneRule("genre", "is", "1") << "rules entry 1: wrong-type";
    QTest::newRow("year value") << oneRule("year", "is", "\"x\"") << "rules entry 1: wrong-type";
    QTest::newRow("between") << oneRule("year", "between", "[1]") << "rules entry 1: wrong-type";
    QTest::newRow("days") << oneRule("added", "in-last-days", "0") << "rules entry 1: wrong-type";
    QTest::newRow("limit") << json(", \"limit\": 32001") << "limit: wrong-type";
    QTest::newRow("order type") << json(", \"order\": 2") << "order: wrong-type";
    QTest::newRow("order value") << json(", \"order\": \"size\"") << "order: unknown-value";
    QTest::newRow("seed") << json(", \"seed\": 1.5") << "seed: wrong-type";
}

void TestPlaylistsSmart::brokenFiles()
{
    QFETCH(QByteArray, bytes);
    QFETCH(QString, problem);
    QCOMPARE(parseSmart(bytes).problem, problem);
}

void TestPlaylistsSmart::savesAndLoads()
{
    QTemporaryDir dir;
    const QString path = dir.filePath("Blue.tacetos-smart");
    QCOMPARE(loadSmart(path).problem, "cannot-read");
    QVERIFY(saveSmart(path, folderDefinition("Music/Blue")));
    const SmartParseResult loaded = loadSmart(path);
    QVERIFY(loaded.ok());
    QCOMPARE(loaded.definition.rules.at(0).text, "Music/Blue");
}

void TestPlaylistsSmart::fields_data()
{
    QTest::addColumn<QByteArray>("field");
    QTest::addColumn<QByteArray>("op");
    QTest::addColumn<QByteArray>("value");
    QTest::addColumn<QString>("kept");
    const auto row = [](const char *field, const char *op, const char *value, const char *kept) {
        QTest::addRow("%s %s %s", field, op, value)
            << QByteArray(field) << QByteArray(op) << QByteArray(value) << QString(kept);
    };
    row("genre", "is", "\"pop\"", "a");
    row("genre", "is-not", "\"Pop\"", "b");
    row("genre", "is", "\"Gone\"", "");
    row("language", "is", "\"US\"", "a");
    row("language", "is-not", "\"US\"", "b");
    row("category", "has", "\"CHILL\"", "a");
    row("category", "has-not", "\"chill\"", "b");
    row("artist", "is", "\"beyonce\"", "a");
    row("artist", "is-not", "\"beyonce\"", "b");
    row("artist", "contains", "\"yon\"", "a");
    row("artist", "contains", "\"\"", "a");
    row("year", "is", "2000", "a");
    row("year", "before", "2000", "");
    row("year", "before", "2001", "a");
    row("year", "after", "2000", "");
    row("year", "after", "1999", "a");
    row("year", "between", "[2000, 2000]", "a");
    row("year", "between", "[1990, 1999]", "");
    row("added", "in-last-days", "2", "a");
    row("added", "not-in-last-days", "2", "b");
    row("folder", "in", "\"Music\"", "a");
    row("folder", "in", "\"Music/Pop/US\"", "a");
    row("folder", "in", "\"Music/Po\"", "");
}

void TestPlaylistsSmart::fields()
{
    QFETCH(QByteArray, field);
    QFETCH(QByteArray, op);
    QFETCH(QByteArray, value);
    QFETCH(QString, kept);
    const SmartParseResult parsed = parseSmart(oneRule(field, op, value));
    QVERIFY(parsed.ok());
    QCOMPARE(names(evaluate(parsed.definition, pair(), settings(), kNow)), kept);
}

void TestPlaylistsSmart::allAnyNoneAndLimit()
{
    // The album artist counts too.
    QList<CachedTrack> tracks = pair();
    tracks[1].info.albumArtist = QStringLiteral("Nova");

    SmartDefinition definition;
    definition.order = SmartOrder::Path;
    QCOMPARE(names(evaluate(definition, tracks, settings(), kNow)), "a b");
    definition.match = SmartMatch::Any;
    QCOMPARE(names(evaluate(definition, tracks, settings(), kNow)), "a b");

    SmartRule year;
    year.field = SmartField::Year;
    year.number = 2000;
    SmartRule artist;
    artist.field = SmartField::Artist;
    artist.text = QStringLiteral("nova");
    definition.rules = {year, artist};
    QCOMPARE(names(evaluate(definition, tracks, settings(), kNow)), "a b");
    definition.match = SmartMatch::All;
    QCOMPARE(names(evaluate(definition, tracks, settings(), kNow)), "");

    definition.rules.clear();
    definition.limit = 1;
    QCOMPARE(names(evaluate(definition, tracks, settings(), kNow)), "a");
}

void TestPlaylistsSmart::onlyOkTracksOutOfTheInbox()
{
    CachedTrack unreadable = track("Music/u.mp3");
    unreadable.info.status = ReadStatus::Unreadable;
    CachedTrack noReader = track("Music/n.mp3");
    noReader.info.status = ReadStatus::NoReader;
    CachedTrack inbox = track("To Add/i.mp3");
    inbox.area = QStringLiteral("inbox");
    const QList<CachedTrack> tracks = {unreadable, noReader, inbox, track("Audiobooks/k.m4b")};
    QCOMPARE(names(evaluate({}, tracks, settings(), kNow)), "k");
}

void TestPlaylistsSmart::orders_data()
{
    QTest::addColumn<int>("order");
    QTest::addColumn<QString>("expected");
    QTest::newRow("path") << int(SmartOrder::Path) << "t2 t10 x y z";
    QTest::newRow("title") << int(SmartOrder::Title) << "z t2 t10 x y";
    QTest::newRow("added newest") << int(SmartOrder::AddedNewest) << "y x t2 t10 z";
    QTest::newRow("added oldest") << int(SmartOrder::AddedOldest) << "z t2 t10 x y";
    QTest::newRow("year newest") << int(SmartOrder::YearNewest) << "x t2 t10 y z";
    QTest::newRow("year oldest") << int(SmartOrder::YearOldest) << "t2 t10 x y z";
}

void TestPlaylistsSmart::orders()
{
    QFETCH(int, order);
    QFETCH(QString, expected);
    // `t2` and `t10` tie on everything but the path; `y` and `z` have no year.
    QList<CachedTrack> tracks = {track("Music/z.mp3", {}, 0, 1),
                                 track("Music/t10.mp3", {}, 1990, 2),
                                 track("Music/y.mp3", {}, 0, 4), track("Music/x.mp3", {}, 2000, 3),
                                 track("Music/t2.mp3", {}, 1990, 2)};
    tracks[0].info.title = QStringLiteral("Écho"); // before `t`, accent ignored
    SmartDefinition definition;
    definition.order = static_cast<SmartOrder>(order);
    QCOMPARE(names(evaluate(definition, tracks, settings(), kNow)), expected);
}

void TestPlaylistsSmart::libraryOrder()
{
    const auto row = [](const QString &path, const QString &artist, const QString &album,
                        const QString &disc, const QString &number) {
        CachedTrack result = track(path, artist);
        result.info.album = album;
        result.info.disc = disc;
        result.info.track = number;
        return result;
    };
    QList<CachedTrack> tracks = {
        row("Music/none.mp3", {}, "A", "1", "1"),   row("Music/g.mp3", "zed", "A", "1", "1"),
        row("Music/f.mp3", "Abel", "B", "1", "1"),  row("Music/e.mp3", "abel", "A", "2", "1"),
        row("Music/d.mp3", "abel", "A", "1", "10"), row("Music/c.mp3", "abel", "A", "1", "2"),
        row("Music/b.mp3", "abel", "A", "1", "2")};
    // The album artist is looked up before the artist.
    tracks[1].info.albumArtist = QStringLiteral("Aaron");
    QCOMPARE(names(evaluate({}, tracks, settings(), kNow)), "g b c d e f none");
}

void TestPlaylistsSmart::randomIsStable()
{
    QList<CachedTrack> tracks;
    for (int i = 0; i < 40; ++i)
        tracks.append(track(QStringLiteral("Music/%1.mp3").arg(i)));
    SmartDefinition definition;
    definition.order = SmartOrder::Random;
    definition.seed = 7;
    const QString first = names(evaluate(definition, tracks, settings(), kNow));
    std::reverse(tracks.begin(), tracks.end());
    QCOMPARE(names(evaluate(definition, tracks, settings(), kNow)), first);
    definition.seed = 8;
    QVERIFY(names(evaluate(definition, tracks, settings(), kNow)) != first);
}

void TestPlaylistsSmart::folderPlaylist()
{
    const QString folder = QStringLiteral("Music/Pop/US/Nova/Blue");
    QCOMPARE(folderPlaylistName(folder), "Blue");
    const SmartDefinition definition = folderDefinition(folder);
    QVERIFY(definition.order == SmartOrder::Path);
    QCOMPARE(definition.limit, 0);
    const QList<CachedTrack> tracks = {track(folder + "/CD 2/c.mp3"), track(folder + "/b.mp3"),
                                       track(folder + " Deluxe/d.mp3"),
                                       track(folder + "/CD 1/a.mp3")};
    QCOMPARE(names(evaluate(definition, tracks, settings(), kNow)), "b a c");
}

QTEST_GUILESS_MAIN(TestPlaylistsSmart)
#include "tst_playlists_smart.moc"
