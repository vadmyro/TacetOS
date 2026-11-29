// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Artist file" of docs/specs/library-screens.md section 15: `Artists.tsv` as bytes and lines
// (10.6), the rows of 10.5 with their notes, and the import plan of 10.7.

#include "artistfile.h"

#include <QTest>

using namespace tacetos::library;

namespace {

const QStringList kGenres = {"Rap", "Pop", "Rock"};
const QStringList kLanguages = {"FR", "US", "UK"};

QByteArray bytes(const char *text)
{
    return QByteArray(text);
}

} // namespace

class TestLibraryArtistFile : public QObject
{
    Q_OBJECT

private slots:
    void sameBytes_data();
    void sameBytes();
    void linesAreCut();
    void rowsAndOtherLines();
    void rowsAgreeWithTheRules();
    void notes();
    void editKeepsTheRest();
    void editRefusals();
    void addUsesTheLineEnd_data();
    void addUsesTheLineEnd();
    void addRefusals();
    void removeTakesTheWholeLine();
    void removeRefusals();
    void emptyFileStaysEmpty();
    void renamePlacePart();
    void importPlan();
    void importNameTwice();
    void importMissingPlaces();
    void importApply();
};

void TestLibraryArtistFile::sameBytes_data()
{
    QTest::addColumn<QByteArray>("text");
    QTest::newRow("empty") << QByteArray();
    QTest::newRow("unix") << bytes("Nova\tPop/US\nDup\tRock/UK\n");
    QTest::newRow("windows") << bytes("Nova\tPop/US\r\nDup\tRock/UK\r\n");
    QTest::newRow("mixed") << bytes("Nova\tPop/US\r\nDup\tRock/UK\nOld\tPop/FR\r\n");
    QTest::newRow("no last end") << bytes("Nova\tPop/US\nDup\tRock/UK");
    QTest::newRow("comments") << bytes("# comment\n\n   \nNova\tPop/US\n#x\ty\n");
    QTest::newRow("no tab") << bytes("Nova Pop/US\nNova\n");
    QTest::newRow("third field") << bytes("Nova\tPop/US\tnote\tmore\n");
    QTest::newRow("not utf8") << bytes("No\xE9\tPop/US\n\xFF\xFE\tRock/UK\r\nA\tPop/\xC3\n");
    QTest::newRow("lone cr") << bytes("Nova\tPop/US\rDup\tRock/UK\r");
    QTest::newRow("blank lines") << bytes("\n\n\r\n\n");
}

void TestLibraryArtistFile::sameBytes()
{
    QFETCH(QByteArray, text);
    QCOMPARE(ArtistFile::fromBytes(text).toBytes(), text);
}

void TestLibraryArtistFile::linesAreCut()
{
    QCOMPARE(ArtistFile::fromBytes({}).lineCount(), 0);
    QCOMPARE(ArtistFile::fromBytes(bytes("a\tb\n")).lineCount(), 1);
    QCOMPARE(ArtistFile::fromBytes(bytes("a\tb\nc\td")).lineCount(), 2);
    QCOMPARE(ArtistFile::fromBytes(bytes("a\tb\r\n\r\n")).lineCount(), 2);
    QCOMPARE(ArtistFile::fromBytes(bytes("\n")).lineCount(), 1);
}

void TestLibraryArtistFile::rowsAndOtherLines()
{
    const ArtistFile file = ArtistFile::fromBytes(
        bytes("# comment\nNova\tPop/US\n\nno tab\n\tPop/US\r\nDup\tRock/UK\tnote\r\n"));
    const QList<ArtistRow> rows = file.rows(kGenres, kLanguages);
    QCOMPARE(rows.size(), 2);
    QCOMPARE(rows.at(0).line, 1);
    QCOMPARE(rows.at(0).name, QString("Nova"));
    QCOMPARE(rows.at(0).genre, QString("Pop"));
    QCOMPARE(rows.at(0).language, QString("US"));
    QVERIFY(rows.at(0).notes.isEmpty());
    QCOMPARE(rows.at(1).line, 5);
    QCOMPARE(rows.at(1).name, QString("Dup"));
    QCOMPARE(rows.at(1).language, QString("UK"));
    QCOMPARE(file.otherLineCount(), 4);
}

// The rows are the lines the rules read: same names, same places, same order.
void TestLibraryArtistFile::rowsAgreeWithTheRules()
{
    const QByteArray text = bytes("# c\nNova\tPop/US\r\n  Spaced \t Rap/FR \n\xFF\tRock/UK\n"
                                  "NoPlace\n\t\nX\tPop/US\tmore\n#h\tPop/US\n");
    const ArtistTable table = ArtistTable::parse(text);
    const QList<ArtistEntry> entries = ArtistFile::fromBytes(text).entries();
    QCOMPARE(entries.size(), table.lines().size());
    for (int i = 0; i < entries.size(); ++i) {
        QCOMPARE(entries.at(i).name, table.lines().at(i).name);
        QCOMPARE(entries.at(i).place, table.lines().at(i).place);
        QCOMPARE(entries.at(i).key, table.lines().at(i).key);
    }
}

void TestLibraryArtistFile::notes()
{
    const ArtistFile file = ArtistFile::fromBytes(bytes("Nova\tPop/US\n"
                                                        "Dup\tRock/UK\n"
                                                        "dup\tPop/US\n"
                                                        "Old Line\tPop/XX\n"
                                                        "Soul Man\tSoul/XX\n"
                                                        "Odd\tPop\n"
                                                        " Space\tPop/US\n"
                                                        "Tail\tPop/US \r\n"));
    const QList<ArtistRow> rows = file.rows(kGenres, kLanguages);
    QCOMPARE(rows.size(), 8);
    QVERIFY(rows.at(0).notes.isEmpty());
    QVERIFY(rows.at(1).notes.isEmpty());
    QCOMPARE(rows.at(2).notes, QList<ArtistNote>{ArtistNote::NotUsed});
    QCOMPARE(rows.at(3).notes, QList<ArtistNote>{ArtistNote::NotInLists});
    QCOMPARE(rows.at(3).notInLists, QStringList{"XX"});
    QCOMPARE(rows.at(4).notInLists, (QStringList{"Soul", "XX"}));
    // A place that is not `Genre/Language` shows its whole text in Genre.
    QCOMPARE(rows.at(5).genre, QString("Pop"));
    QCOMPARE(rows.at(5).language, QString());
    QCOMPARE(rows.at(5).notes, QList<ArtistNote>{ArtistNote::NotInLists});
    QCOMPARE(rows.at(5).notInLists, QStringList{"Pop"});
    QCOMPARE(rows.at(6).name, QString("Space"));
    QCOMPARE(rows.at(6).notes, QList<ArtistNote>{ArtistNote::EdgeSpace});
    // The Windows line end is not white space of the place.
    QCOMPARE(rows.at(7).notes, QList<ArtistNote>{ArtistNote::EdgeSpace});
    QCOMPARE(ArtistFile::fromBytes(bytes("Tail\tPop/US\r\n"))
                 .rows(kGenres, kLanguages)
                 .at(0)
                 .notes.size(),
             0);
}

void TestLibraryArtistFile::editKeepsTheRest()
{
    ArtistFile file = ArtistFile::fromBytes(
        bytes("# top\nNova\tPop/US\tnote\tmore\r\nDup\tRock/UK\n\xFF\x01\tRap/FR\nLast\tPop/UK"));
    QVERIFY(file.edit(1, "Nova 2", {"Rap", "FR"}));
    QCOMPARE(
        file.toBytes(),
        bytes("# top\nNova 2\tRap/FR\tnote\tmore\r\nDup\tRock/UK\n\xFF\x01\tRap/FR\nLast\tPop/UK"));
    // The last line has no end and keeps none.
    QVERIFY(file.edit(4, "Last", {"Pop", "US"}));
    QVERIFY(file.toBytes().endsWith("Last\tPop/US"));
    // A name with other characters, UTF-8.
    QVERIFY(file.edit(2, QString::fromUtf8("1PLIK\xC3\x89"), {"Rock", "UK"}));
    QVERIFY(file.toBytes().contains("1PLIK\xC3\x89\tRock/UK\n"));
    // Only its line changed: the line with bytes that are not UTF-8 is as it was.
    QVERIFY(file.toBytes().contains("\n\xFF\x01\tRap/FR\n"));
}

void TestLibraryArtistFile::editRefusals()
{
    const QByteArray text = bytes("# c\nNova\tPop/US\n");
    ArtistFile file = ArtistFile::fromBytes(text);
    QVERIFY(!file.edit(0, "Nova", {"Pop", "US"})); // a comment
    QVERIFY(!file.edit(5, "Nova", {"Pop", "US"}));
    QVERIFY(!file.edit(-1, "Nova", {"Pop", "US"}));
    QVERIFY(!file.edit(1, "", {"Pop", "US"}));
    QVERIFY(!file.edit(1, "   ", {"Pop", "US"}));
    QVERIFY(!file.edit(1, "#Nova", {"Pop", "US"}));
    QVERIFY(!file.edit(1, "No\tva", {"Pop", "US"}));
    QVERIFY(!file.edit(1, "No\nva", {"Pop", "US"}));
    QVERIFY(!file.edit(1, "Nova", {"", "US"}));
    QVERIFY(!file.edit(1, "Nova", {"Pop", ""}));
    QVERIFY(!file.edit(1, "Nova", {"P/op", "US"}));
    QVERIFY(!file.edit(1, "Nova", {"Pop", "U\tS"}));
    QCOMPARE(file.toBytes(), text);
    // The name is written trimmed.
    QVERIFY(file.edit(1, "  Nova 3 ", {"Pop", "US"}));
    QCOMPARE(file.toBytes(), bytes("# c\nNova 3\tPop/US\n"));
}

void TestLibraryArtistFile::addUsesTheLineEnd_data()
{
    QTest::addColumn<QByteArray>("before");
    QTest::addColumn<QByteArray>("after");
    QTest::newRow("unix") << bytes("A\tPop/US\n") << bytes("A\tPop/US\nNew\tRap/FR\n");
    QTest::newRow("windows") << bytes("A\tPop/US\r\n") << bytes("A\tPop/US\r\nNew\tRap/FR\r\n");
    QTest::newRow("no last end") << bytes("A\tPop/US\r\nB\tPop/US")
                                 << bytes("A\tPop/US\r\nB\tPop/US\r\nNew\tRap/FR\r\n");
    QTest::newRow("only line without end")
        << bytes("A\tPop/US") << bytes("A\tPop/US\nNew\tRap/FR\n");
    QTest::newRow("first end wins") << bytes("# c\r\nA\tPop/US\nB\tPop/US\n")
                                    << bytes("# c\r\nA\tPop/US\nB\tPop/US\nNew\tRap/FR\r\n");
    QTest::newRow("empty") << QByteArray() << bytes("New\tRap/FR\n");
}

void TestLibraryArtistFile::addUsesTheLineEnd()
{
    QFETCH(QByteArray, before);
    QFETCH(QByteArray, after);
    ArtistFile file = ArtistFile::fromBytes(before);
    const int lines = file.lineCount();
    QCOMPARE(file.add("New", {"Rap", "FR"}), lines);
    QCOMPARE(file.toBytes(), after);
}

void TestLibraryArtistFile::addRefusals()
{
    ArtistFile file = ArtistFile::fromBytes(bytes("A\tPop/US"));
    QCOMPARE(file.add("", {"Pop", "US"}), -1);
    QCOMPARE(file.add("#x", {"Pop", "US"}), -1);
    QCOMPARE(file.add("a\tb", {"Pop", "US"}), -1);
    QCOMPARE(file.add("x", {"Pop", ""}), -1);
    QCOMPARE(file.toBytes(), bytes("A\tPop/US")); // not even the line end was added
}

void TestLibraryArtistFile::removeTakesTheWholeLine()
{
    ArtistFile file =
        ArtistFile::fromBytes(bytes("# c\nA\tPop/US\r\nB\tRap/FR\nC\tRock/UK\n\xFF\n"));
    QCOMPARE(file.remove({1}), 1);
    QCOMPARE(file.toBytes(), bytes("# c\nB\tRap/FR\nC\tRock/UK\n\xFF\n"));
    QCOMPARE(file.remove({2, 1, 2}), 2);
    QCOMPARE(file.toBytes(), bytes("# c\n\xFF\n"));

    ArtistFile last = ArtistFile::fromBytes(bytes("A\tPop/US\nB\tRap/FR"));
    QCOMPARE(last.remove({1}), 1);
    QCOMPARE(last.toBytes(), bytes("A\tPop/US\n"));
}

void TestLibraryArtistFile::removeRefusals()
{
    const QByteArray text = bytes("# c\nA\tPop/US\n");
    ArtistFile file = ArtistFile::fromBytes(text);
    QCOMPARE(file.remove({0}), 0);
    QCOMPARE(file.remove({1, 0}), 0); // nothing is removed when one line is not an artist
    QCOMPARE(file.remove({7}), 0);
    QCOMPARE(file.remove({}), 0);
    QCOMPARE(file.toBytes(), text);
}

void TestLibraryArtistFile::emptyFileStaysEmpty()
{
    ArtistFile file = ArtistFile::fromBytes({});
    QCOMPARE(file.toBytes(), QByteArray());
    QCOMPARE(file.rows(kGenres, kLanguages).size(), 0);
    QCOMPARE(file.otherLineCount(), 0);
    QCOMPARE(file.lineEnd(), QByteArray("\n"));
    QCOMPARE(file.remove({0}), 0);
    QCOMPARE(file.toBytes(), QByteArray());
}

void TestLibraryArtistFile::renamePlacePart()
{
    ArtistFile file =
        ArtistFile::fromBytes(bytes("# Pop/US\nA\tPop/US\tnote\r\nB\tpop/US\n"
                                    "C\tPop/FR \nD\tRock/Pop\nE\tPop\n"
                                    "F\t Pop/US\n\xFF\tPop/US\nG\tPop/US/x\nH\tPop/US"));
    QCOMPARE(file.renamePlacePart(PlacePart::Genre, "Pop", "Pop Music"),
             (QList<int>{1, 3, 6, 7, 9}));
    QCOMPARE(file.toBytes(),
             bytes("# Pop/US\nA\tPop Music/US\tnote\r\nB\tpop/US\n"
                   "C\tPop Music/FR \nD\tRock/Pop\nE\tPop\n"
                   "F\t Pop Music/US\n\xFF\tPop Music/US\nG\tPop/US/x\nH\tPop Music/US"));
    QCOMPARE(file.renamePlacePart(PlacePart::Language, "Pop", "X"), (QList<int>{4}));
    QVERIFY(file.toBytes().contains("D\tRock/X\n"));
    QCOMPARE(file.renamePlacePart(PlacePart::Language, "None", "X"), QList<int>());
}

// One case per row of the table of section 10.7.
void TestLibraryArtistFile::importPlan()
{
    const ArtistFile table =
        ArtistFile::fromBytes(bytes("Nova\tPop/US\nOld\tRock/UK\nSame\tRap/FR\n"));
    const ArtistFile imported =
        ArtistFile::fromBytes(bytes("# comment\n\nno tab line\n"
                                    "Fresh\tPop/FR\n"   // not in the table
                                    "FRESH 2\tRap/US\n" // not in the table
                                    "nova\tPop/US\n"    // same name (case), same place
                                    "Old\tPop/US\n"     // another place
                                    "Same\tPop/XX\n"    // another place that is not in the lists
                                    "Lost\tSoul/FR\n"   // not in the lists
                                    "Odd\tPop\n"));     // not Genre/Language
    const ImportPlan plan = table.planImport(imported, kGenres, kLanguages);
    QCOMPARE(plan.added.size(), 2);
    QCOMPARE(plan.added.at(0).name, QString("Fresh"));
    QCOMPARE(plan.added.at(0).place, (Place{"Pop", "FR"}));
    QCOMPARE(plan.added.at(1).name, QString("FRESH 2"));
    QCOMPARE(plan.alreadyHere, 1);
    QCOMPARE(plan.otherPlace.size(), 1);
    QCOMPARE(plan.otherPlace.at(0).name, QString("Old"));
    QCOMPARE(plan.otherPlace.at(0).line, 1);
    QCOMPARE(plan.otherPlace.at(0).oldPlace, QString("Rock/UK"));
    QCOMPARE(plan.otherPlace.at(0).place, (Place{"Pop", "US"}));
    QCOMPARE(plan.notInLists, 3);
    QCOMPARE(plan.missingGenres, QStringList{"Soul"});
    QCOMPARE(plan.missingLanguages, QStringList{"XX"});
    QCOMPARE(plan.malformedPlaces, QStringList{"Pop"});
}

void TestLibraryArtistFile::importNameTwice()
{
    const ArtistFile table = ArtistFile::fromBytes(bytes("Nova\tPop/US\n"));
    const ArtistFile imported = ArtistFile::fromBytes(bytes(
        "Fresh\tPop/FR\nfresh\tRap/US\nNova\tRap/FR\nnova\tPop/US\nLost\tSoul/FR\nLost\tPop/FR\n"));
    const ImportPlan plan = table.planImport(imported, kGenres, kLanguages);
    // The first line of a name wins: Fresh once, with Pop/FR; Nova with another place; the
    // second Lost never counts, so Lost stays out.
    QCOMPARE(plan.added.size(), 1);
    QCOMPARE(plan.added.at(0).place, (Place{"Pop", "FR"}));
    QCOMPARE(plan.otherPlace.size(), 1);
    QCOMPARE(plan.otherPlace.at(0).place, (Place{"Rap", "FR"}));
    QCOMPARE(plan.alreadyHere, 0);
    QCOMPARE(plan.notInLists, 1);
}

void TestLibraryArtistFile::importMissingPlaces()
{
    const ArtistFile table = ArtistFile::fromBytes({});
    const ArtistFile imported = ArtistFile::fromBytes(
        bytes("A\tSoul/FR\nB\tSoul/US\nC\tPop/DE\nD\tJazz/DE\nE\tx/y/z\nF\tx/y/z\n"));
    const ImportPlan plan = table.planImport(imported, kGenres, kLanguages);
    QCOMPARE(plan.notInLists, 6);
    QCOMPARE(plan.missingGenres, (QStringList{"Soul", "Jazz"}));
    QCOMPARE(plan.missingLanguages, QStringList{"DE"});
    QCOMPARE(plan.malformedPlaces, QStringList{"x/y/z"});
    QVERIFY(plan.added.isEmpty());
}

void TestLibraryArtistFile::importApply()
{
    const QByteArray text = bytes("Nova\tPop/US\r\nOld\tRock/UK\tnote\r\n");
    const ArtistFile imported = ArtistFile::fromBytes(bytes("Old\tPop/FR\nFresh\tRap/FR\n"));

    ArtistFile keep = ArtistFile::fromBytes(text);
    const ImportPlan plan = keep.planImport(imported, kGenres, kLanguages);
    const ArtistFile::ImportApplied first = keep.applyImport(plan, false);
    QCOMPARE(first.added, 1);
    QCOMPARE(first.changed, 0);
    QCOMPARE(keep.toBytes(), bytes("Nova\tPop/US\r\nOld\tRock/UK\tnote\r\nFresh\tRap/FR\r\n"));

    ArtistFile use = ArtistFile::fromBytes(text);
    const ArtistFile::ImportApplied second = use.applyImport(plan, true);
    QCOMPARE(second.added, 1);
    QCOMPARE(second.changed, 1);
    QCOMPARE(use.toBytes(), bytes("Nova\tPop/US\r\nOld\tPop/FR\tnote\r\nFresh\tRap/FR\r\n"));

    // The imported file is only read.
    QCOMPARE(imported.toBytes(), bytes("Old\tPop/FR\nFresh\tRap/FR\n"));
}

QTEST_GUILESS_MAIN(TestLibraryArtistFile)
#include "tst_library_artistfile.moc"
