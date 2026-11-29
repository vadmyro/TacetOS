// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// docs/specs/library-rules.md sections 6.2 and 6.3: reading `Artists.tsv` (Q14) and the
// search in it (Q15), one case per row of the table of section 6.3.

#include "artisttable.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace tacetos::library;

namespace {

const QStringList kGenres = {"Rap", "R&B", "Pop", "Rock", "Other"};
const QStringList kLanguages = {"FR", "US", "UK", "Other"};

// The table of section 6.3, with a few lines that break the rules of the place.
ArtistTable sampleTable()
{
    return ArtistTable::parse("# comment\n"
                              "Nova\tPop/US\n"
                              "1PLIK\xC3\x89"
                              "140\tRap/FR\n"
                              "Duo A & Duo B\tPop/FR\n"
                              "Duo A\tRap/US\n"
                              "Dup\tRock/UK\n"
                              "Dup\tPop/US\n"
                              "Jazzman\tJazz/FR\n"
                              "NoLang\tRap\n"
                              "TooLong\tRock/UK/more\n"
                              "Lower\trap/fr\n");
}

} // namespace

class TestLibraryArtistTable : public QObject
{
    Q_OBJECT

private slots:
    void reading();
    void readingIgnoresBadLines();
    void readingAcceptsWindowsAndSpaces();
    void readingKeepsFirstTwoFields();
    void loadFromFolder();
    void loadMissingFile();
    void hasName();
    void places_data();
    void places();
    void lookup_data();
    void lookup();
    void aTagWithoutArtistIsNotLookedUp();
};

void TestLibraryArtistTable::reading()
{
    const ArtistTable table = ArtistTable::parse("Nova\tPop/US\n1PLIK\xC3\x89"
                                                 "140\tRap/FR\n");
    QCOMPARE(table.lines().size(), 2);
    QCOMPARE(table.lines().at(0).name, QStringLiteral("Nova"));
    QCOMPARE(table.lines().at(0).place, QStringLiteral("Pop/US"));
    QCOMPARE(table.lines().at(1).name, QString::fromUtf8("1PLIKÉ140"));
    QCOMPARE(table.lines().at(1).key, QStringLiteral("1plike140"));
}

void TestLibraryArtistTable::readingIgnoresBadLines()
{
    const ArtistTable table = ArtistTable::parse("# Comment\tPop/US\n"
                                                 "Spaces Only  Pop/US\n"
                                                 "No Place\n"
                                                 "\n"
                                                 "\tPop/US\n"
                                                 "Good\tPop/US\n");
    QCOMPARE(table.lines().size(), 1);
    QCOMPARE(table.lines().at(0).name, QStringLiteral("Good"));
}

void TestLibraryArtistTable::readingAcceptsWindowsAndSpaces()
{
    // Q14: a Windows line ending or spaces around a field do not break the line.
    const ArtistTable table = ArtistTable::parse("  Nova  \t Pop/US \r\nRoxy\tRock/UK\r\n");
    QCOMPARE(table.lines().size(), 2);
    QCOMPARE(table.lines().at(0).name, QStringLiteral("Nova"));
    QCOMPARE(table.lines().at(0).place, QStringLiteral("Pop/US"));
    QCOMPARE(table.lines().at(1).place, QStringLiteral("Rock/UK"));
}

void TestLibraryArtistTable::readingKeepsFirstTwoFields()
{
    const ArtistTable table = ArtistTable::parse("Nova\tPop/US\tignored\tmore\n");
    QCOMPARE(table.lines().size(), 1);
    QCOMPARE(table.lines().at(0).place, QStringLiteral("Pop/US"));
}

void TestLibraryArtistTable::loadFromFolder()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile file(QDir(dir.path()).filePath(QStringLiteral("Artists.tsv")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("Nova\tPop/US\n");
    file.close();
    bool readable = false;
    const ArtistTable table = ArtistTable::load(dir.path(), &readable);
    QVERIFY(readable);
    QCOMPARE(table.lines().size(), 1);
}

void TestLibraryArtistTable::loadMissingFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    bool readable = true;
    const ArtistTable table = ArtistTable::load(dir.path(), &readable);
    QVERIFY(!readable);
    QVERIFY(table.lines().isEmpty());
}

void TestLibraryArtistTable::hasName()
{
    const ArtistTable table = sampleTable();
    QVERIFY(table.hasName(QStringLiteral("nova")));
    QVERIFY(table.hasName(QString::fromUtf8("1plike140")));
    QVERIFY(!table.hasName(QStringLiteral("Nobody")));
    QVERIFY(!table.hasName(QString()));
}

void TestLibraryArtistTable::places_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<bool>("valid");

    QTest::newRow("valid") << "Rap/FR" << true;
    QTest::newRow("genre with ampersand") << "R&B/US" << true;
    QTest::newRow("unknown genre") << "Jazz/FR" << false;
    QTest::newRow("unknown language") << "Pop/XX" << false;
    QTest::newRow("no language") << "Rap" << false;
    QTest::newRow("three parts") << "Rock/UK/more" << false;
    QTest::newRow("wrong case") << "rap/fr" << false;
    QTest::newRow("empty") << "" << false;
}

void TestLibraryArtistTable::places()
{
    QFETCH(QString, text);
    QFETCH(bool, valid);
    const std::optional<Place> place = ArtistTable::parsePlace(text, kGenres, kLanguages);
    QCOMPARE(place.has_value(), valid);
    if (valid) {
        QCOMPARE(place->genre + QLatin1Char('/') + place->language, text);
    }
}

void TestLibraryArtistTable::lookup_data()
{
    QTest::addColumn<QString>("artist");
    QTest::addColumn<int>("status");
    QTest::addColumn<QString>("place");

    const int found = static_cast<int>(LookupStatus::Found);
    const int missing = static_cast<int>(LookupStatus::NotInTable);
    const int invalid = static_cast<int>(LookupStatus::InvalidPlace);

    // The table of section 6.3.
    QTest::newRow("NOVA") << "NOVA" << found << "Pop/US";
    QTest::newRow("1plike140") << "1plike140" << found << "Rap/FR";
    QTest::newRow("full name wins") << "Duo A & Duo B" << found << "Pop/FR";
    QTest::newRow("feat. then first name") << "Duo A feat. Zed" << found << "Rap/US";
    QTest::newRow("x") << "Duo A x Duo C" << found << "Rap/US";
    QTest::newRow("with") << "Duo A with Duo C" << found << "Rap/US";
    QTest::newRow("upper-case X") << "Duo A X Duo C" << missing << "";
    QTest::newRow("exact, first line wins") << "Dup" << found << "Rock/UK";
    QTest::newRow("first name, last line wins") << "Dup feat. Q" << found << "Pop/US";
    QTest::newRow("not in the table") << "Nobody Known" << missing << "";
    // Q15: a distinct result for a line whose place is not usable.
    QTest::newRow("unknown genre (Q15)") << "Jazzman" << invalid << "";
    QTest::newRow("no language (Q15)") << "NoLang" << invalid << "";
    QTest::newRow("three parts (Q15)") << "TooLong" << invalid << "";
    QTest::newRow("wrong case place (Q15)") << "Lower" << invalid << "";
    // Q2: names in a script with no ASCII form are told apart.
    QTest::newRow("Japanese not in the table") << QString::fromUtf8("日本語") << missing << "";
}

void TestLibraryArtistTable::lookup()
{
    QFETCH(QString, artist);
    QFETCH(int, status);
    QFETCH(QString, place);
    const LookupResult result = sampleTable().lookup(artist, kGenres, kLanguages);
    QCOMPARE(static_cast<int>(result.status), status);
    if (result.status == LookupStatus::Found)
        QCOMPARE(result.place.genre + QLatin1Char('/') + result.place.language, place);
}

void TestLibraryArtistTable::aTagWithoutArtistIsNotLookedUp()
{
    const LookupResult result = sampleTable().lookup(QString(), kGenres, kLanguages);
    QCOMPARE(result.status, LookupStatus::NoArtist);
    // Even a line with an empty name cannot match: such lines are not kept.
    const LookupResult empty =
        ArtistTable::parse("\tPop/US\n").lookup(QString(), kGenres, kLanguages);
    QCOMPARE(empty.status, LookupStatus::NoArtist);
}

QTEST_GUILESS_MAIN(TestLibraryArtistTable)
#include "tst_library_artisttable.moc"
