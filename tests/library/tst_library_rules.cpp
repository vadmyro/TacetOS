// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// docs/specs/library-rules.md sections 5 to 9 with D66: one case per row of each table, with
// the TacetOS column of section 7 and the fixed result where section 13 says Fix.

#include "artisttable.h"
#include "rules.h"

#include <QTest>

using namespace tacetos::library;

namespace {

// The table of section 7: `Tyler, The Creator` is a line, `Earth, Wind & Fire` is not.
ArtistTable sectionSevenTable()
{
    return ArtistTable::parse("Tyler, The Creator\tRap/US\nNova\tPop/US\n");
}

QString repeated(QChar c, int count)
{
    return QString(count, c);
}

} // namespace

class TestLibraryRules : public QObject
{
    Q_OBJECT

private slots:
    void numbers_data();
    void numbers();
    void sortingArtistPrefersAlbumArtist();
    void normalisation_data();
    void normalisation();
    void mainArtist_data();
    void mainArtist();
    void mainArtistWithoutTable();
    void firstName_data();
    void firstName();
    void cleaning_data();
    void cleaning();
    void cutKeepsCharactersWhole();
    void folders_data();
    void folders();
    void fileName_data();
    void fileName();
};

void TestLibraryRules::numbers_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<int>("expected"); // -1 for absent

    QTest::newRow("5") << "5" << 5;
    QTest::newRow("3/12") << "3/12" << 3;
    QTest::newRow("07") << "07" << 7;
    QTest::newRow("0") << "0" << 0;
    QTest::newRow("A1") << "A1" << 1;
    QTest::newRow("abc") << "abc" << -1;
    QTest::newRow("1-2 (Q13)") << "1-2" << 1;
    QTest::newRow("full-width 2") << QString(QChar(0xFF12)) << -1;
    QTest::newRow("empty") << "" << -1;
    QTest::newRow("digits only after the slash") << "/5" << -1;
    QTest::newRow("too long") << "99999999999999999999" << std::numeric_limits<int>::max();
}

void TestLibraryRules::numbers()
{
    QFETCH(QString, text);
    QFETCH(int, expected);
    const std::optional<int> number = parseNumber(text);
    if (expected < 0)
        QVERIFY(!number);
    else
        QCOMPARE(number.value_or(-2), expected);
}

void TestLibraryRules::sortingArtistPrefersAlbumArtist()
{
    QCOMPARE(sortingArtist(QStringLiteral("Album Artist"), QStringLiteral("Artist")),
             QStringLiteral("Album Artist"));
    QCOMPARE(sortingArtist(QString(), QStringLiteral("Artist")), QStringLiteral("Artist"));
    QCOMPARE(sortingArtist(QString(), QString()), QString());
}

void TestLibraryRules::normalisation_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<QString>("expected");

    QTest::newRow("case") << "NOVA" << "nova";
    QTest::newRow("accents") << QString::fromUtf8("1PLIKÉ140") << "1plike140";
    QTest::newRow("decomposed accent") << QString::fromUtf8("E\xCC\x81") << "e";
    // Q2: a character with no ASCII form is kept, so two names do not become equal.
    QTest::newRow("Japanese kept") << QString::fromUtf8("日本語") << QString::fromUtf8("日本語");
    QTest::newRow("Japanese differ") << QString::fromUtf8("日本") << QString::fromUtf8("日本");
    QTest::newRow("voiced kana kept") << QString::fromUtf8("が") << QString::fromUtf8("が");
    // Q3: the result is the same whatever the locale.
    QTest::newRow("Turkish dotted I") << QString::fromUtf8("İ") << "i";
    QTest::newRow("empty") << "" << "";
}

void TestLibraryRules::normalisation()
{
    QFETCH(QString, text);
    QFETCH(QString, expected);
    QCOMPARE(normalizeName(text), expected);
    QVERIFY(normalizeName(QString::fromUtf8("日本")) != normalizeName(QString::fromUtf8("日本語")));
    QVERIFY(normalizeName(QString::fromUtf8("日本語")) !=
            normalizeName(QString::fromUtf8("中国語")));
}

void TestLibraryRules::mainArtist_data()
{
    QTest::addColumn<QString>("artist");
    QTest::addColumn<QString>("expected");

    // The TacetOS column of the table of section 7.
    QTest::newRow("feat.") << "Artist feat. X" << "Artist";
    QTest::newRow("(ft. X)") << "Artist (ft. X)" << "Artist";
    QTest::newRow("[feat X]") << "Artist [feat X]" << "Artist";
    QTest::newRow("Featuring") << "Artist Featuring X" << "Artist";
    QTest::newRow("FT.") << "Artist FT. X" << "Artist";
    QTest::newRow("feat without a dot (Q7)") << "Artist feat X" << "Artist feat X";
    QTest::newRow("(feat. B) & C") << "Artist (feat. B) & C" << "Artist";
    QTest::newRow("two spaces") << "Artist  feat. Spaces" << "Artist";
    QTest::newRow("comma in a table line (Q6)") << "Tyler, The Creator" << "Tyler, The Creator";
    QTest::newRow("comma in a table line and feat (Q6)")
        << "Tyler, The Creator feat. X" << "Tyler, The Creator";
    QTest::newRow("comma not in the table") << "Earth, Wind & Fire" << "Earth";
    QTest::newRow("semicolon") << "A; B" << "A";
    QTest::newRow("Big Feat Band (Q7)") << "Big Feat Band" << "Big Feat Band";
    QTest::newRow("plain") << "Daft Punk" << "Daft Punk";
    QTest::newRow("ft at the end") << "Artist ft" << "Artist ft";
    QTest::newRow("ampersand stays") << "Artist & Bob" << "Artist & Bob";
    QTest::newRow("x stays") << "Artist x Bob" << "Artist x Bob";
    QTest::newRow("leading feat.") << "feat. Leading" << "feat. Leading";
    QTest::newRow("(Live) stays") << "Solo (Live)" << "Solo (Live)";
    QTest::newRow("empty") << "" << "";
    QTest::newRow("table line matched without case or accents")
        << "TYLER, THE CREATOR" << "TYLER, THE CREATOR";
}

void TestLibraryRules::mainArtist()
{
    QFETCH(QString, artist);
    QFETCH(QString, expected);
    const ArtistTable table = sectionSevenTable();
    QCOMPARE(tacetos::library::mainArtist(artist, &table), expected);
}

void TestLibraryRules::mainArtistWithoutTable()
{
    QCOMPARE(tacetos::library::mainArtist(QStringLiteral("Tyler, The Creator"), nullptr),
             QStringLiteral("Tyler"));
    QCOMPARE(tacetos::library::mainArtist(QStringLiteral("Earth, Wind & Fire"), nullptr),
             QStringLiteral("Earth"));
}

void TestLibraryRules::firstName_data()
{
    QTest::addColumn<QString>("main");
    QTest::addColumn<QString>("expected");

    QTest::newRow("ampersand") << "Duo A & Duo B" << "Duo A";
    QTest::newRow("x") << "Duo A x Duo C" << "Duo A";
    QTest::newRow("with") << "Duo A with Duo C" << "Duo A";
    QTest::newRow("upper-case X is not a separator") << "Duo A X Duo C" << "Duo A X Duo C";
    QTest::newRow("several spaces") << "Duo A   & Duo B" << "Duo A";
    QTest::newRow("no space after") << "Duo A &Duo B" << "Duo A &Duo B";
    QTest::newRow("plain") << "Nova" << "Nova";
    QTest::newRow("Big Feat Band") << "Big Feat Band" << "Big Feat Band";
}

void TestLibraryRules::firstName()
{
    QFETCH(QString, main);
    QFETCH(QString, expected);
    QCOMPARE(tacetos::library::firstName(main), expected);
}

void TestLibraryRules::cleaning_data()
{
    QTest::addColumn<QString>("input");
    QTest::addColumn<QString>("expected");

    QTest::newRow("forbidden characters") << "Alb: The Sequel?" << "Alb_ The Sequel_";
    QTest::newRow("colon") << "Colon:Artist" << "Colon_Artist";
    QTest::newRow("all nine") << "a/b\\c:d*e?f\"g<h>i|j" << "a_b_c_d_e_f_g_h_i_j";
    QTest::newRow("trim") << "  ..Lead and trail..  " << "Lead and trail";
    QTest::newRow("control characters")
        << QStringLiteral("tab\there\x01") + QStringLiteral("ctl") << "tabherectl";
    QTest::newRow("delete character (Q12)") << QStringLiteral("a\x7f"
                                                              "b")
                                            << "ab";
    QTest::newRow("unicode kept") << QString::fromUtf8("Éléphant Ünïcode ♥ 日本語")
                                  << QString::fromUtf8("Éléphant Ünïcode ♥ 日本語");
    QTest::newRow("120 x") << repeated(QLatin1Char('x'), 120) << repeated(QLatin1Char('x'), 100);
    QTest::newRow("only dots") << "..." << "";
    // Q11: the cut leaves no space or dot at the end.
    QTest::newRow("cut then trim (Q11)")
        << repeated(QLatin1Char('x'), 98) + QStringLiteral(" . tail")
        << repeated(QLatin1Char('x'), 98);
    QTest::newRow("empty") << "" << "";
}

void TestLibraryRules::cleaning()
{
    QFETCH(QString, input);
    QFETCH(QString, expected);
    QCOMPARE(cleanName(input), expected);
}

void TestLibraryRules::cutKeepsCharactersWhole()
{
    // 100 characters outside the BMP are 200 UTF-16 units: the cut counts characters (Q3).
    const QString emoji = QString::fromUtf8("\xF0\x9F\x8E\xB5");
    QString input;
    for (int i = 0; i < 120; ++i)
        input += emoji;
    const QString cut = cleanName(input);
    QCOMPARE(cut.toUcs4().size(), 100);
    QVERIFY(!cut.at(cut.size() - 1).isHighSurrogate());
}

void TestLibraryRules::folders_data()
{
    QTest::addColumn<QString>("albumArtist");
    QTest::addColumn<QString>("artist");
    QTest::addColumn<QString>("album");
    QTest::addColumn<QString>("expectedArtist");
    QTest::addColumn<QString>("expectedAlbum");

    QTest::newRow("plain") << "" << "Daft Punk" << "Discovery" << "Daft Punk" << "Discovery";
    QTest::newRow("album artist first") << "Main" << "Other feat. X" << "A" << "Main" << "A";
    QTest::newRow("no artist") << "" << "" << "Album" << "Unknown Artist" << "Album";
    QTest::newRow("no album") << "" << "Artist" << "" << "Artist" << "Unknown Album";
    // Q10: the defaults are applied after the cleaning.
    QTest::newRow("artist cleans to nothing (Q10)")
        << "" << "..." << "x" << "Unknown Artist" << "x";
    QTest::newRow("album cleans to nothing (Q10)") << "" << "x" << " . " << "x" << "Unknown Album";
    QTest::newRow("guest has no folder") << "" << "Artist (feat. B)" << "A" << "Artist" << "A";
    QTest::newRow("forbidden characters")
        << "" << "AC/DC" << "Who: Made?" << "AC_DC" << "Who_ Made_";
    QTest::newRow("Tyler (Q6)") << "" << "Tyler, The Creator" << "Igor" << "Tyler, The Creator"
                                << "Igor";
    QTest::newRow("Earth") << "" << "Earth, Wind & Fire" << "Best" << "Earth" << "Best";
}

void TestLibraryRules::folders()
{
    QFETCH(QString, albumArtist);
    QFETCH(QString, artist);
    QFETCH(QString, album);
    QFETCH(QString, expectedArtist);
    QFETCH(QString, expectedAlbum);
    const ArtistTable table = sectionSevenTable();
    QCOMPARE(artistFolder(albumArtist, artist, &table), expectedArtist);
    QCOMPARE(albumFolder(album), expectedAlbum);
}

void TestLibraryRules::fileName_data()
{
    QTest::addColumn<QString>("title");
    QTest::addColumn<QString>("track");
    QTest::addColumn<QString>("disc");
    QTest::addColumn<QString>("file");
    QTest::addColumn<QString>("expected");

    QTest::newRow("one") << "One" << "1" << "" << "a.mp3" << "01 - One.mp3";
    QTest::newRow("two") << "Two" << "3/12" << "" << "a.mp3" << "03 - Two.mp3";
    QTest::newRow("zero") << "Zero" << "0" << "" << "a.mp3" << "00 - Zero.mp3";
    QTest::newRow("disc 2/2") << "T" << "3" << "2/2" << "a.mp3" << "2-03 - T.mp3";
    QTest::newRow("disc 02") << "T" << "3" << "02" << "a.mp3" << "2-03 - T.mp3";
    QTest::newRow("disc 10/12") << "T" << "3" << "10/12" << "a.mp3" << "10-03 - T.mp3";
    QTest::newRow("disc 1/2") << "T" << "3" << "1/2" << "a.mp3" << "03 - T.mp3";
    QTest::newRow("disc 0") << "T" << "3" << "0" << "a.mp3" << "03 - T.mp3";
    QTest::newRow("disc without track (Q16)") << "T" << "" << "2" << "a.mp3" << "T.mp3";
    QTest::newRow("no title") << "" << "4" << "" << "My Song.mp3" << "04 - My Song.mp3";
    QTest::newRow("no tags") << "" << "" << "" << "Plain Name.MP3" << "Plain Name.mp3";
    QTest::newRow("three digits") << "T" << "100" << "" << "a.mp3" << "100 - T.mp3";
    QTest::newRow("track 1-2 (Q13)") << "T" << "1-2" << "" << "a.mp3" << "01 - T.mp3";
    QTest::newRow("forbidden characters") << "A/B" << "1" << "" << "a.flac" << "01 - A_B.flac";
    // Q10: a title that cleans to nothing falls back to the file name.
    QTest::newRow("title cleans to nothing (Q10)")
        << "..." << "8" << "" << "Song.mp3" << "08 - Song.mp3";
    QTest::newRow("long title") << repeated(QLatin1Char('x'), 120) << "" << "" << "a.ogg"
                                << repeated(QLatin1Char('x'), 100) + QStringLiteral(".ogg");
    QTest::newRow("file name with dots") << "" << "" << "" << "a.b.M4A" << "a.b.m4a";
}

void TestLibraryRules::fileName()
{
    QFETCH(QString, title);
    QFETCH(QString, track);
    QFETCH(QString, disc);
    QFETCH(QString, file);
    QFETCH(QString, expected);
    QCOMPARE(trackFileName(title, track, disc, file), expected);
}

QTEST_GUILESS_MAIN(TestLibraryRules)
#include "tst_library_rules.moc"
