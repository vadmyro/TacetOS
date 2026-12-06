// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// docs/specs/import.md section 21, "Sources": the walk and the kinds of section 3, the names
// of section 6.2.

#include "importsources.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace tacetos::import;

namespace {

void touch(const QString &root, const QString &relative, const QByteArray &data = "x")
{
    const QString path = QDir(root).filePath(relative);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
}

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
    QString root() const { return library.path(); }
    QString out(const QString &relative) const { return QDir(outside.path()).filePath(relative); }
    ImportContext context(ImportOrigin origin = ImportOrigin::Drop) const
    {
        ImportContext context;
        context.root = root();
        context.origin = origin;
        return context;
    }
};

} // namespace

class TestImportSources : public QObject
{
    Q_OBJECT

private slots:
    void kindsOfNames()
    {
        QCOMPARE(fileKind("a.MP3"), FileKind::Audio);
        QCOMPARE(fileKind("book.m4b"), FileKind::Audio);
        QCOMPARE(fileKind("dir/a.Flac"), FileKind::Audio);
        QCOMPARE(fileKind("x.ZIP"), FileKind::Zip);
        QCOMPARE(fileKind("cover.JPG"), FileKind::Picture);
        QCOMPARE(fileKind("f.jpeg"), FileKind::Picture);
        QCOMPARE(fileKind("f.png"), FileKind::Picture);
        QCOMPARE(fileKind("list.csv"), FileKind::List);
        QCOMPARE(fileKind("list.TSV"), FileKind::List);
        QCOMPARE(fileKind("list.txt"), FileKind::List);
        QCOMPARE(fileKind("p.m3u"), FileKind::Playlist);
        QCOMPARE(fileKind("p.m3u8"), FileKind::Playlist);
        QCOMPARE(fileKind("a.mp3.part"), FileKind::Other);
        QCOMPARE(fileKind("a.cue"), FileKind::Other);
        QCOMPARE(fileKind("video.mp4"), FileKind::Other);
        QCOMPARE(fileKind("noext"), FileKind::Other);
        QCOMPARE(importOriginName(ImportOrigin::Watched), QStringLiteral("watched"));
    }

    void aFolderIsWalkedInPathOrder()
    {
        Fixture f;
        touch(f.outside.path(), "Album/02 b.flac");
        touch(f.outside.path(), "Album/01 a.flac");
        touch(f.outside.path(), "Album/CD2/01 c.mp3");
        touch(f.outside.path(), "Album/cover.jpg");
        touch(f.outside.path(), "Album/notes.txt");
        touch(f.outside.path(), "Album/rip.cue");
        const ImportPlan plan = planImport({f.out("Album")}, f.context());
        QVERIFY(plan.refusal.isEmpty());
        QCOMPARE(plan.sources.size(), 1);
        const PlannedSource &source = plan.sources.first();
        QCOMPARE(source.inboxEntry, QStringLiteral("To Add/Album"));
        QVERIFY(source.folder);
        QCOMPARE(targets(plan),
                 (QStringList{"To Add/Album/01 a.flac", "To Add/Album/02 b.flac",
                              "To Add/Album/CD2/01 c.mp3", "To Add/Album/cover.jpg"}));
        QCOMPARE(source.files.first().source, f.out("Album/01 a.flac"));
        QVERIFY(source.files.first().entry.isEmpty());
        QVERIFY(source.files.first().modified > 0);
        // A list inside a folder is not handed on: only a list given itself is.
        QVERIFY(plan.lists.isEmpty());
        QCOMPARE(plan.skipped, 2);
        QCOMPARE(source.skipped, 2);
        QCOMPARE(plan.fileCount(), 4);
        QCOMPARE(plan.bytes(), qint64(4));
        QCOMPARE(source.folders, (QStringList{f.out("Album"), f.out("Album/CD2")}));
    }

    void hiddenFilesAndFoldersAreSkipped()
    {
        Fixture f;
        touch(f.outside.path(), "Album/01.mp3");
        touch(f.outside.path(), "Album/._01.mp3");
        touch(f.outside.path(), "Album/.DS_Store");
        touch(f.outside.path(), "Album/.hidden/02.mp3");
        const ImportPlan plan = planImport({f.out("Album")}, f.context());
        QCOMPARE(targets(plan), (QStringList{"To Add/Album/01.mp3"}));
        QCOMPARE(plan.skipped, 0);
    }

    void aPictureWithoutAudioIsSkipped()
    {
        Fixture f;
        touch(f.outside.path(), "Album/Disc 1/01.mp3");
        touch(f.outside.path(), "Album/Disc 1/cover.jpg");
        touch(f.outside.path(), "Album/Scans/back.png");
        touch(f.outside.path(), "lone.jpg");
        const ImportPlan plan = planImport({f.out("Album"), f.out("lone.jpg")}, f.context());
        QCOMPARE(targets(plan),
                 (QStringList{"To Add/Album/Disc 1/01.mp3", "To Add/Album/Disc 1/cover.jpg"}));
        QCOMPARE(plan.skipped, 2);
    }

    void aFolderWithNoAudioGivesNoSource()
    {
        Fixture f;
        touch(f.outside.path(), "Docs/readme.txt");
        touch(f.outside.path(), "Docs/cover.jpg");
        const ImportPlan plan = planImport({f.out("Docs")}, f.context());
        QVERIFY(plan.sources.isEmpty());
        QCOMPARE(plan.skipped, 2);
        QCOMPARE(plan.fileCount(), 0);
        QVERIFY(!QFileInfo::exists(QDir(f.root()).filePath("To Add/Docs")));
    }

    void filesGivenAlone()
    {
        Fixture f;
        touch(f.outside.path(), "song.flac");
        touch(f.outside.path(), "summer.csv");
        touch(f.outside.path(), "names.txt");
        touch(f.outside.path(), "run.m3u8");
        touch(f.outside.path(), "clip.mp4");
        const ImportPlan plan =
            planImport({f.out("song.flac"), f.out("summer.csv"), f.out("names.txt"),
                        f.out("run.m3u8"), f.out("clip.mp4"), f.out("gone.mp3")},
                       f.context());
        QCOMPARE(targets(plan), (QStringList{"To Add/song.flac"}));
        QCOMPARE(plan.sources.first().kind, FileKind::Audio);
        QVERIFY(!plan.sources.first().folder);
        QVERIFY(plan.sources.first().files.first().audio);
        QCOMPARE(plan.lists, (QStringList{f.out("summer.csv"), f.out("names.txt")}));
        QCOMPARE(plan.playlists, (QStringList{f.out("run.m3u8")}));
        QCOMPARE(plan.gone, (QStringList{f.out("gone.mp3")}));
        QCOMPARE(plan.skipped, 1);
    }

    void namesTakenGetANumber()
    {
        Fixture f;
        touch(f.root(), "To Add/song.flac");
        touch(f.root(), "To Add/Album/x.mp3");
        QDir(f.root()).mkpath("To Add/Rap/FR");
        touch(f.outside.path(), "song.flac");
        touch(f.outside.path(), "x/SONG.flac");
        touch(f.outside.path(), "Album/01.mp3");
        touch(f.outside.path(), "Rap/01.mp3");
        const ImportPlan plan = planImport(
            {f.out("song.flac"), f.out("x/SONG.flac"), f.out("Album"), f.out("Rap")}, f.context());
        QCOMPARE(targets(plan), (QStringList{"To Add/song (2).flac", "To Add/SONG (3).flac",
                                             "To Add/Album (2)/01.mp3", "To Add/Rap (2)/01.mp3"}));
    }

    void uniqueNames()
    {
        QSet<QString> taken{QStringLiteral("a.mp3"), QStringLiteral("b"), QStringLiteral("b (2)")};
        QCOMPARE(uniqueName("A.mp3", false, taken), QStringLiteral("A (2).mp3"));
        QCOMPARE(uniqueName("a.mp3", false, taken), QStringLiteral("a (3).mp3"));
        QCOMPARE(uniqueName("b", true, taken), QStringLiteral("b (3)"));
        QCOMPARE(uniqueName("v1.0", true, taken), QStringLiteral("v1.0"));
        QCOMPARE(uniqueName("v1.0", true, taken), QStringLiteral("v1.0 (2)"));
        QCOMPARE(uniqueName(".mp3", false, taken), QStringLiteral(".mp3"));
        QCOMPARE(uniqueName(".mp3", false, taken), QStringLiteral(".mp3 (2)"));
        QCOMPARE(uniqueName("new", false, taken), QStringLiteral("new"));
    }

    void aSourceInsideTheLibraryIsRefusedWhole()
    {
        Fixture f;
        touch(f.outside.path(), "song.flac");
        touch(f.root(), "Music/Pop/US/A/B/01.mp3");
        const QStringList bad{f.root(), QDir(f.root()).filePath("Music"),
                              QFileInfo(f.root()).absolutePath()};
        for (const QString &path : bad) {
            const ImportPlan plan = planImport({f.out("song.flac"), path}, f.context());
            QCOMPARE(plan.refusal, QStringLiteral("inside-library"));
            QVERIFY(plan.sources.isEmpty());
        }
    }

    void aSourceOnAnIpodIsMarked()
    {
        Fixture f;
        touch(f.outside.path(), "ipod/Music/01.mp3");
        ImportContext context = f.context();
        context.ipodMounts = {f.out("ipod")};
        const ImportPlan plan = planImport({f.out("ipod/Music")}, context);
        QCOMPARE(plan.sources.size(), 1);
        QVERIFY(plan.sources.first().onIpod);
        context.ipodMounts.clear();
        QVERIFY(!planImport({f.out("ipod/Music")}, context).sources.first().onIpod);
    }

    void symbolicLinksAreNeverFollowed()
    {
#ifdef Q_OS_WIN
        QSKIP("symbolic links need rights on Windows");
#else
        Fixture f;
        QTemporaryDir far;
        touch(far.path(), "far.mp3");
        touch(far.path(), "dir/far2.mp3");
        touch(f.outside.path(), "Album/01.mp3");
        QVERIFY(QFile::link(QDir(far.path()).filePath("far.mp3"), f.out("Album/link.mp3")));
        QVERIFY(QFile::link(QDir(far.path()).filePath("dir"), f.out("Album/linked")));
        QVERIFY(QFile::link(QDir(far.path()).filePath("far.mp3"), f.out("alone.mp3")));
        const ImportPlan plan = planImport({f.out("Album"), f.out("alone.mp3")}, f.context());
        QCOMPARE(targets(plan), (QStringList{"To Add/Album/01.mp3"}));
#endif
    }

    void aZipInAFolderIsASourceOfItsOwn()
    {
        Fixture f;
        touch(f.outside.path(), "Downloads/01.mp3");
        touch(f.outside.path(), "Downloads/broken.zip", "not a zip");
        const ImportPlan plan = planImport({f.out("Downloads")}, f.context());
        QCOMPARE(plan.sources.size(), 1);
        QCOMPARE(plan.skippedArchives.size(), 1);
        QCOMPARE(plan.skippedArchives.first().path, f.out("Downloads/broken.zip"));
        QVERIFY(!plan.skippedArchives.first().error.isEmpty());
    }

    void theWatchedFolderGivesItsEntries()
    {
        Fixture f;
        touch(f.outside.path(), "loose.mp3");
        touch(f.outside.path(), "Album/01.flac");
        touch(f.outside.path(), "list.csv");
        touch(f.outside.path(), "run.m3u");
        touch(f.outside.path(), "photo.jpg");
        touch(f.outside.path(), "growing.mp3");
        touch(f.outside.path(), "Album/growing.mp3");
        touch(f.outside.path(), "song.mp3.part");
        touch(f.outside.path(), ".cache/hidden.mp3");
        ImportContext context = f.context(ImportOrigin::Watched);
        context.settled = [](const QFileInfo &info) {
            return info.fileName() != QLatin1String("growing.mp3");
        };
        const ImportPlan plan = planImport({f.outside.path()}, context);
        QCOMPARE(targets(plan), (QStringList{"To Add/Album/01.flac", "To Add/loose.mp3"}));
        QCOMPARE(plan.sources.first().inboxEntry, QStringLiteral("To Add/Album"));
        QVERIFY(plan.lists.isEmpty());
        QVERIFY(plan.playlists.isEmpty());
        QCOMPARE(plan.waiting, 2);
        QCOMPARE(plan.skipped, 4); // the list, the playlist, the photo, the part
    }

    void stopEndsThePlan()
    {
        Fixture f;
        touch(f.outside.path(), "a.mp3");
        touch(f.outside.path(), "b.mp3");
        ImportContext context = f.context();
        int asked = 0;
        context.stop = [&asked] { return ++asked > 1; };
        const ImportPlan plan = planImport({f.out("a.mp3"), f.out("b.mp3")}, context);
        QCOMPARE(targets(plan), (QStringList{"To Add/a.mp3"}));
    }
};

QTEST_GUILESS_MAIN(TestImportSources)
#include "tst_import_sources.moc"
