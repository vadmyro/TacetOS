// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// docs/specs/import.md section 21, "Zip": what a zip gives to the plan (section 4).

#include "importsources.h"
#include "zipmaker.h"

#include <QDateTime>
#include <QDir>
#include <QTemporaryDir>
#include <QTest>

using namespace tacetos::import;
using ziptest::Entry;

namespace {

QStringList targets(const ImportPlan &plan)
{
    QStringList out;
    for (const PlannedSource &source : plan.sources) {
        for (const PlannedFile &file : source.files)
            out << file.target;
    }
    return out;
}

struct Fixture
{
    QTemporaryDir library;
    QTemporaryDir outside;
    Fixture() { QDir(library.path()).mkpath(QStringLiteral("To Add")); }
    QString out(const QString &name) const { return QDir(outside.path()).filePath(name); }
    ImportPlan plan(const QString &zip) const
    {
        ImportContext context;
        context.root = library.path();
        return planImport({out(zip)}, context);
    }
};

} // namespace

class TestImportZip : public QObject
{
    Q_OBJECT

private slots:
    void theSharedFirstFolderIsLeftOut()
    {
        Fixture f;
        QVERIFY(ziptest::writeZip(f.out("Nova - Blue.zip"), {{"Blue/01 Song.flac", "aaaa", true},
                                                             {"Blue/02 Song.flac", "bbbb"},
                                                             {"Blue/cover.jpg", "jpg"},
                                                             {"Blue/booklet.pdf", "pdf"}}));
        const ImportPlan plan = f.plan("Nova - Blue.zip");
        QCOMPARE(plan.sources.size(), 1);
        const PlannedSource &source = plan.sources.first();
        QCOMPARE(source.kind, FileKind::Zip);
        QVERIFY(!source.folder);
        QCOMPARE(source.inboxEntry, QStringLiteral("To Add/Nova - Blue"));
        QCOMPARE(targets(plan),
                 (QStringList{"To Add/Nova - Blue/01 Song.flac", "To Add/Nova - Blue/02 Song.flac",
                              "To Add/Nova - Blue/cover.jpg"}));
        QCOMPARE(source.files.first().entry, QStringLiteral("Blue/01 Song.flac"));
        QCOMPARE(source.files.first().source, f.out("Nova - Blue.zip"));
        QCOMPARE(source.files.first().size, qint64(4));
        QVERIFY(source.files.first().audio);
        QVERIFY(!source.files.last().audio);
        QCOMPARE(plan.skipped, 1);
        QCOMPARE(plan.zipCount(), 1);
    }

    void twoFirstFoldersAreKept()
    {
        Fixture f;
        QVERIFY(ziptest::writeZip(f.out("Set.ZIP"),
                                  {{"CD1/01.mp3", "a"}, {"CD2/01.mp3", "b"}, {"top.mp3", "c"}}));
        QCOMPARE(
            targets(f.plan("Set.ZIP")),
            (QStringList{"To Add/Set/CD1/01.mp3", "To Add/Set/CD2/01.mp3", "To Add/Set/top.mp3"}));
    }

    void hiddenEntriesAndMacFoldersAreSkipped()
    {
        Fixture f;
        QVERIFY(ziptest::writeZip(f.out("a.zip"), {{"A/01.mp3", "a"},
                                                   {"__MACOSX/A/._01.mp3", "junk"},
                                                   {"A/.hidden.mp3", "h"},
                                                   {"A/inner.zip", "zip"},
                                                   {"A/list.csv", "csv"}}));
        const ImportPlan plan = f.plan("a.zip");
        QCOMPARE(targets(plan), (QStringList{"To Add/a/01.mp3"}));
        QCOMPARE(plan.skipped, 2); // the inner zip, and the csv next to audio
    }

    void picturesOnlyNextToAudio()
    {
        Fixture f;
        QVERIFY(ziptest::writeZip(
            f.out("p.zip"), {{"x/01.mp3", "a"}, {"x/front.png", "p"}, {"x/scans/back.jpg", "j"}}));
        const ImportPlan plan = f.plan("p.zip");
        QCOMPARE(targets(plan), (QStringList{"To Add/p/01.mp3", "To Add/p/front.png"}));
        QCOMPARE(plan.skipped, 1);
    }

    void aRefusedArchiveIsListed()
    {
        Fixture f;
        Entry secret{"01.mp3", "a"};
        secret.flags = 1; // encrypted
        QVERIFY(ziptest::writeZip(f.out("locked.zip"), {secret}));
        QVERIFY(ziptest::writeZip(f.out("evil.zip"), {{"../01.mp3", "a"}}));
        for (const QString &name : {QStringLiteral("locked.zip"), QStringLiteral("evil.zip")}) {
            const ImportPlan plan = f.plan(name);
            QVERIFY(plan.sources.isEmpty());
            QCOMPARE(plan.skippedArchives.size(), 1);
            QCOMPARE(plan.skippedArchives.first().path, f.out(name));
            QVERIFY(!plan.skippedArchives.first().error.isEmpty());
            QCOMPARE(plan.skipped, 1);
        }
    }

    void aZipOfListsGoesToFind()
    {
        Fixture f;
        QVERIFY(ziptest::writeZip(
            f.out("spotify_playlists.zip"),
            {{"summer.csv", "\"Track Name\"\n"}, {"chill (1).csv", "x"}, {"readme.txt", "t"}}));
        const ImportPlan plan = f.plan("spotify_playlists.zip");
        QVERIFY(plan.sources.isEmpty());
        QVERIFY(plan.skippedArchives.isEmpty());
        QCOMPARE(plan.listArchives.size(), 1);
        QCOMPARE(plan.listArchives.first().path, f.out("spotify_playlists.zip"));
        QCOMPARE(plan.listArchives.first().entries, (QStringList{"summer.csv", "chill (1).csv"}));
    }

    void aZipWithNothingToTake()
    {
        Fixture f;
        QVERIFY(ziptest::writeZip(f.out("docs.zip"), {{"a.pdf", "p"}, {"b.jpg", "j"}}));
        const ImportPlan plan = f.plan("docs.zip");
        QVERIFY(plan.sources.isEmpty());
        QVERIFY(plan.listArchives.isEmpty());
        QCOMPARE(plan.skippedArchives.size(), 1);
        QVERIFY(plan.skippedArchives.first().error.isEmpty());
        QCOMPARE(plan.skipped, 1);
    }

    void theWatchedFolderSkipsAZipOfLists()
    {
        Fixture f;
        QVERIFY(ziptest::writeZip(f.out("lists.zip"), {{"a.csv", "x"}}));
        ImportContext context;
        context.root = f.library.path();
        context.origin = ImportOrigin::Watched;
        const ImportPlan plan = planImport({f.outside.path()}, context);
        QVERIFY(plan.listArchives.isEmpty());
        QCOMPARE(plan.skippedArchives.size(), 1);
    }

    void theTimeOfAnEntry()
    {
        Fixture f;
        Entry timed{"01.mp3", "a"};
        timed.date = quint16(((2024 - 1980) << 9) | (7 << 5) | 14);
        timed.time = quint16((9 << 11) | (30 << 5) | (20 / 2));
        Entry none{"02.mp3", "b"};
        none.date = 0;
        none.time = 0;
        QVERIFY(ziptest::writeZip(f.out("t.zip"), {timed, none}));
        const ImportPlan plan = f.plan("t.zip");
        QCOMPARE(plan.sources.first().files.size(), 2);
        const QDateTime expected(QDate(2024, 7, 14), QTime(9, 30, 20));
        QCOMPARE(plan.sources.first().files.at(0).modified, expected.toMSecsSinceEpoch());
        // No time in the archive: the time of the archive.
        QCOMPARE(plan.sources.first().files.at(1).modified,
                 QFileInfo(f.out("t.zip")).lastModified().toMSecsSinceEpoch());
    }
};

QTEST_GUILESS_MAIN(TestImportZip)
#include "tst_import_zip.moc"
