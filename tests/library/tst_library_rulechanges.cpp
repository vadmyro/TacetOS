// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Rule changes" of docs/specs/library-screens.md section 15 (10.3): the uses of a name in
// the cache and the table, and the plan of a rename on folders made in a QTemporaryDir.

#include "rulechanges.h"

#include <QDir>
#include <QTemporaryDir>
#include <QTest>

using namespace tacetos::library;

namespace {

LibrarySettings sampleSettings()
{
    LibrarySettings settings;
    settings.genres = {"Rap", "Pop", "Rock"};
    settings.languages = {"FR", "US", "UK"};
    return settings;
}

const QStringList kPaths = {
    "Music/Pop/US/Nova/Album/01 - One.mp3",
    "Music/Pop/FR/Duo/Album/01 - Two.mp3",
    "To Add/Rock/UK/Dup/Three.mp3",
    "To Add/Rock/Four.mp3", // a file straight in the genre folder: no language
    "Podcasts/Pop/US/Show/Five.mp3",
    "Audiobooks/Rock/Six.m4b",
    "Music/Rap/Seven.mp3",
    "Music/popular/US/X/Eight.mp3",
};

ArtistFile sampleTable()
{
    return ArtistFile::fromBytes("# Pop/US\nNova\tPop/US\nDuo\tPop/FR\r\nDup\tRock/UK\tx\n"
                                 "Odd\tPop\nToo\tPop/US/more\nLow\tpop/us\n");
}

bool makeFolder(const QString &root, const QString &path)
{
    return QDir().mkpath(QDir(root).filePath(path));
}

} // namespace

class TestLibraryRuleChanges : public QObject
{
    Q_OBJECT

private slots:
    void usesOfAGenre();
    void usesOfALanguage();
    void usesNothing();
    void removeIsOffForEachUse();
    void renameAGenre();
    void renameALanguage();
    void renameCountsOnlyExactNames();
    void renameRefusedWhenTaken_data();
    void renameRefusedWhenTaken();
    void renameChangeOfCaseOnly();
    void renameDoneAgainFinishes();
    void renameRefusedByTheLists();
};

void TestLibraryRuleChanges::usesOfAGenre()
{
    const NameUses pop = usesOf(PlacePart::Genre, "Pop", kPaths, sampleTable());
    QCOMPARE(pop.tracks, 2);  // Podcasts/ and the folder `popular` do not count
    QCOMPARE(pop.artists, 2); // Nova and Duo; `Pop` alone, `Pop/US/more` and `pop/us` do not
    QCOMPARE(usesOf(PlacePart::Genre, "Rock", kPaths, sampleTable()).tracks, 2);
    QCOMPARE(usesOf(PlacePart::Genre, "Rap", kPaths, sampleTable()).tracks, 1);
    QCOMPARE(usesOf(PlacePart::Genre, "Rock", kPaths, sampleTable()).artists, 1);
}

void TestLibraryRuleChanges::usesOfALanguage()
{
    const NameUses us = usesOf(PlacePart::Language, "US", kPaths, sampleTable());
    QCOMPARE(us.tracks, 2); // under any genre folder, even `popular`, which is not in the list
    QCOMPARE(us.artists, 1);
    QCOMPARE(usesOf(PlacePart::Language, "FR", kPaths, sampleTable()).tracks, 1);
    QCOMPARE(usesOf(PlacePart::Language, "UK", kPaths, sampleTable()).tracks, 1);
    QCOMPARE(usesOf(PlacePart::Language, "UK", kPaths, sampleTable()).artists, 1);
    // A file name is not a language.
    QCOMPARE(usesOf(PlacePart::Language, "Four.mp3", kPaths, sampleTable()).tracks, 0);
}

void TestLibraryRuleChanges::usesNothing()
{
    const NameUses none = usesOf(PlacePart::Genre, "Jazz", kPaths, sampleTable());
    QVERIFY(!none.any());
    QVERIFY(!usesOf(PlacePart::Genre, "Pop", {}, ArtistFile()).any());
    // Letter case matters.
    QVERIFY(!usesOf(PlacePart::Language, "us", kPaths, ArtistFile()).any());
}

void TestLibraryRuleChanges::removeIsOffForEachUse()
{
    const LibrarySettings settings = sampleSettings();
    // A track only.
    RemoveCheck check = checkRemove(PlacePart::Genre, "Rap", settings, kPaths, ArtistFile());
    QVERIFY(!check.allowed());
    QCOMPARE(check.uses.tracks, 1);
    QCOMPARE(check.uses.artists, 0);
    // A line of the table only.
    check =
        checkRemove(PlacePart::Genre, "Rap", settings, {}, ArtistFile::fromBytes("A\tRap/FR\n"));
    QVERIFY(!check.allowed());
    QCOMPARE(check.uses.artists, 1);
    // Nothing uses it.
    check = checkRemove(PlacePart::Genre, "Rap", settings, {}, ArtistFile());
    QVERIFY(check.allowed());
    // The last name of the list.
    LibrarySettings one;
    one.genres = {"Rap"};
    one.languages = {"FR"};
    check = checkRemove(PlacePart::Genre, "Rap", one, {}, ArtistFile());
    QVERIFY(check.lastOfList);
    QVERIFY(!check.allowed());
    check = checkRemove(PlacePart::Language, "FR", one, {}, ArtistFile());
    QVERIFY(!check.allowed());
}

void TestLibraryRuleChanges::renameAGenre()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    for (const QString path : {"Music/Pop/US", "To Add/Pop/FR", "To Add/Pop/US", "Music/Rock/UK"})
        QVERIFY(makeFolder(dir.path(), path));
    const RenamePlan plan = planRename(dir.path(), PlacePart::Genre, "Pop", "Pop Music",
                                       sampleSettings(), sampleTable());
    QVERIFY(plan.ok());
    QCOMPARE(plan.folders.size(), 2);
    QCOMPARE(plan.folders.at(0).from, QString("To Add/Pop"));
    QCOMPARE(plan.folders.at(0).to, QString("To Add/Pop Music"));
    QCOMPARE(plan.folders.at(1).from, QString("Music/Pop"));
    QVERIFY(!plan.folders.at(0).viaTemp);
    QCOMPARE(plan.lines, (QList<int>{1, 2}));
    QCOMPARE(plan.settings.genres, (QStringList{"Rap", "Pop Music", "Rock"}));
    QCOMPARE(plan.settings.languages, sampleSettings().languages);
    QCOMPARE(plan.foldersDone, 0);
}

void TestLibraryRuleChanges::renameALanguage()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    for (const QString path : {"Music/Pop/US", "Music/Rock/US", "To Add/Pop/US", "To Add/Rap/FR",
                               "Music/Other/US"}) // a folder of no genre of the list
        QVERIFY(makeFolder(dir.path(), path));
    const RenamePlan plan =
        planRename(dir.path(), PlacePart::Language, "US", "USA", sampleSettings(), sampleTable());
    QVERIFY(plan.ok());
    QStringList from;
    for (const FolderRename &folder : plan.folders)
        from.append(folder.from);
    from.sort();
    QCOMPARE(from, (QStringList{"Music/Pop/US", "Music/Rock/US", "To Add/Pop/US"}));
    QCOMPARE(plan.folders.at(0).to, plan.folders.at(0).from.chopped(2) + "USA");
    QCOMPARE(plan.lines, (QList<int>{1}));
    QCOMPARE(plan.settings.languages, (QStringList{"FR", "USA", "UK"}));
}

void TestLibraryRuleChanges::renameCountsOnlyExactNames()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    for (const QString path : {"Music/pop", "Music/Popular", "Music/Pop"})
        QVERIFY(makeFolder(dir.path(), path));
    // `pop` is not `Pop`: only the exact name is renamed, and `pop` is not "taken" by the
    // new name `Hits`.
    const RenamePlan plan =
        planRename(dir.path(), PlacePart::Genre, "Pop", "Hits", sampleSettings(), sampleTable());
    QVERIFY(plan.ok());
    QCOMPARE(plan.folders.size(), 1);
    QCOMPARE(plan.folders.at(0).from, QString("Music/Pop"));
    // No folder at all: nothing to rename, but the lines and the lists still follow.
    QTemporaryDir empty;
    const RenamePlan bare =
        planRename(empty.path(), PlacePart::Genre, "Pop", "Hits", sampleSettings(), sampleTable());
    QVERIFY(bare.ok());
    QVERIFY(bare.folders.isEmpty());
    QCOMPARE(bare.lines.size(), 2);
}

void TestLibraryRuleChanges::renameRefusedWhenTaken_data()
{
    QTest::addColumn<QString>("existing");
    QTest::addColumn<QString>("taken");
    QTest::newRow("same name") << "Music/Hits" << "Music/Hits";
    QTest::newRow("other case") << "To Add/HITS" << "To Add/HITS";
    QTest::newRow("lower case") << "Music/hits" << "Music/hits";
}

void TestLibraryRuleChanges::renameRefusedWhenTaken()
{
    QFETCH(QString, existing);
    QFETCH(QString, taken);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(makeFolder(dir.path(), "Music/Pop"));
    QVERIFY(makeFolder(dir.path(), "To Add/Pop"));
    QVERIFY(makeFolder(dir.path(), existing));
    const RenamePlan plan =
        planRename(dir.path(), PlacePart::Genre, "Pop", "Hits", sampleSettings(), sampleTable());
    QVERIFY(!plan.ok());
    QCOMPARE(plan.refusal, RenameRefusal::FolderTaken);
    QCOMPARE(plan.takenFolder, taken);
    QVERIFY(plan.folders.isEmpty());
    QVERIFY(plan.lines.isEmpty());
    QCOMPARE(plan.settings.genres, sampleSettings().genres);
}

void TestLibraryRuleChanges::renameChangeOfCaseOnly()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(makeFolder(dir.path(), "Music/Rock/UK"));
    QVERIFY(makeFolder(dir.path(), "Music/Rock/US"));
    LibrarySettings settings = sampleSettings();
    settings.languages = {"FR", "US", "Uk"};
    const RenamePlan plan = planRename(dir.path(), PlacePart::Language, "Uk", "UK", settings,
                                       ArtistFile::fromBytes("A\tRock/Uk\n"));
    QVERIFY(plan.ok()); // the folder is named UK here: not the old name, nothing to rename
    QVERIFY(plan.folders.isEmpty());
    QCOMPARE(plan.settings.languages, (QStringList{"FR", "US", "UK"}));
    QCOMPARE(plan.lines, (QList<int>{0}));

    QVERIFY(makeFolder(dir.path(), "Music/Pop/Uk"));
    const RenamePlan again = planRename(dir.path(), PlacePart::Language, "Uk", "UK", settings, {});
    QVERIFY(again.ok());
    QCOMPARE(again.folders.size(), 1);
    QCOMPARE(again.folders.at(0).from, QString("Music/Pop/Uk"));
    QCOMPARE(again.folders.at(0).to, QString("Music/Pop/UK"));
    QVERIFY(again.folders.at(0).viaTemp);
    QVERIFY(!again.folders.at(0).fromTemp);
    // A rename that is not a case change does not go through the temporary name.
    const RenamePlan other = planRename(dir.path(), PlacePart::Language, "Uk", "GB", settings, {});
    QVERIFY(!other.folders.at(0).viaTemp);
}

void TestLibraryRuleChanges::renameDoneAgainFinishes()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    // The job renamed Music/Pop and stopped before To Add/Pop.
    QVERIFY(makeFolder(dir.path(), "Music/Hits"));
    QVERIFY(makeFolder(dir.path(), "To Add/Pop"));
    const RenamePlan plan =
        planRename(dir.path(), PlacePart::Genre, "Pop", "Hits", sampleSettings(), sampleTable());
    QVERIFY(plan.ok());
    QCOMPARE(plan.foldersDone, 1);
    QCOMPARE(plan.folders.size(), 1);
    QCOMPARE(plan.folders.at(0).from, QString("To Add/Pop"));

    // A case change that stopped between its two steps.
    QTemporaryDir other;
    QVERIFY(makeFolder(other.path(), "Music/Pop.tacetos-rename"));
    const RenamePlan temp =
        planRename(other.path(), PlacePart::Genre, "Pop", "POP", sampleSettings(), sampleTable());
    QVERIFY(temp.ok());
    QCOMPARE(temp.folders.size(), 1);
    QVERIFY(temp.folders.at(0).fromTemp);
    QCOMPARE(temp.folders.at(0).from, QString("Music/Pop.tacetos-rename"));
    QCOMPARE(temp.folders.at(0).to, QString("Music/POP"));
}

void TestLibraryRuleChanges::renameRefusedByTheLists()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const LibrarySettings settings = sampleSettings();
    RenamePlan plan = planRename(dir.path(), PlacePart::Genre, "Jazz", "Soul", settings, {});
    QCOMPARE(plan.refusal, RenameRefusal::UnknownName);
    plan = planRename(dir.path(), PlacePart::Genre, "Pop", "Pop", settings, {});
    QCOMPARE(plan.refusal, RenameRefusal::SameName);
    // Another name of the list, even in another case.
    plan = planRename(dir.path(), PlacePart::Genre, "Pop", "rock", settings, {});
    QCOMPARE(plan.refusal, RenameRefusal::InvalidName);
    QCOMPARE(plan.problem.reason, QString("duplicate"));
    plan = planRename(dir.path(), PlacePart::Genre, "Pop", "Po/p", settings, {});
    QCOMPARE(plan.refusal, RenameRefusal::InvalidName);
    QCOMPARE(plan.settings.genres, settings.genres);
}

QTEST_GUILESS_MAIN(TestLibraryRuleChanges)
#include "tst_library_rulechanges.moc"
