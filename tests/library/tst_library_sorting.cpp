// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Sorting" of docs/specs/library-rules.md sections 2, 6.1, 8, 10 and 11 with D66: the plan
// (explicit folders, the artist table, audiobooks, the letter case of folders and file names,
// duplicates in the order of the paths) and the sort itself (moves, cover art, cleanup of
// the inbox, refusals, the worker job). Everything is made in a QTemporaryDir.

#include "cache.h"
#include "libraryconstants.h"
#include "settings.h"
#include "skeleton.h"
#include "sorting.h"
#include "worker.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <atomic>

using namespace tacetos::library;

namespace {

void writeFile(const QString &root, const QString &relative, const QByteArray &content = "x")
{
    const QString path = QDir(root).filePath(relative);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
}

QByteArray readFile(const QString &root, const QString &relative)
{
    QFile file(QDir(root).filePath(relative));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

bool exists(const QString &root, const QString &relative)
{
    return QFileInfo::exists(QDir(root).filePath(relative));
}

TrackInfo tags(const QString &artist, const QString &album, const QString &title,
               const QString &track = {}, const QString &disc = {}, const QString &albumArtist = {})
{
    TrackInfo info;
    info.status = ReadStatus::Ok;
    info.artist = artist;
    info.albumArtist = albumArtist;
    info.album = album;
    info.title = title;
    info.track = track;
    info.disc = disc;
    return info;
}

CachedTrack cached(const QString &path, const TrackInfo &info)
{
    CachedTrack track;
    track.path = path;
    track.area = QStringLiteral("inbox");
    track.format = path.mid(path.lastIndexOf(QLatin1Char('.')) + 1).toLower();
    track.info = info;
    return track;
}

// The table of `library-rules.md` section 6.3, plus a line with a place that is not one.
ArtistTable sectionSixTable()
{
    return ArtistTable::parse("Duo A & Duo B\tPop/FR\nDuo A\tRap/US\nDup\tRock/UK\nDup\tPop/US\n"
                              "Nova\tPop/US\n1PLIKE140\tRap/FR\nJazz Cat\tJazz/FR\n");
}

SortPlan plan(const QString &root, const QList<CachedTrack> &tracks,
              const ArtistTable &table = ArtistTable())
{
    return planSort(root, tracks, LibrarySettings::defaults(), table);
}

QStringList destinations(const SortPlan &plan)
{
    QStringList result;
    for (const SortMove &move : plan.moves)
        result.append(move.to);
    return result;
}

} // namespace

class TestLibrarySorting : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    QString m_root;
    QString m_cacheFile;
    QHash<QString, TrackInfo> m_tags; // by file name
    QStringList m_log;

    SortHooks hooks()
    {
        SortHooks result;
        result.log = [this](bool, const QString &text) { m_log.append(text); };
        result.read = [this](const QString &path) {
            const QString name = QFileInfo(path).fileName();
            TrackInfo info = m_tags.value(name, tags({}, {}, {}));
            info.size = QFileInfo(path).size();
            info.modified = QFileInfo(path).lastModified().toMSecsSinceEpoch();
            return info;
        };
        return result;
    }

    SortReport sort()
    {
        LibraryCache cache;
        if (!cache.openWriter(m_cacheFile, m_root)) {
            QTest::qFail("cache not opened", __FILE__, __LINE__);
            return {};
        }
        return runSort(m_root, cache, hooks());
    }

private slots:
    void init()
    {
        m_dir.remove();
        m_dir = QTemporaryDir();
        QVERIFY(m_dir.isValid());
        m_root = m_dir.filePath("library");
        m_cacheFile = m_dir.filePath("data/library/cache.sqlite");
        QVERIFY(QDir().mkpath(m_root));
        m_tags.clear();
        m_log.clear();
    }

    // Section 6.1, one case per row of the table.
    void explicitFolders_data()
    {
        QTest::addColumn<QString>("path");
        QTest::addColumn<QString>("destination"); // empty: left in the inbox

        QTest::newRow("genre and language") << "To Add/Rap/FR/song.mp3"
                                            << "Music/Rap/FR/Unknown Artist/Unknown Album/song.mp3";
        QTest::newRow("below an album folder")
            << "To Add/Rap/FR/Some Album/song.mp3"
            << "Music/Rap/FR/Unknown Artist/Unknown Album/song.mp3";
        QTest::newRow("no language folder") << "To Add/Rap/song.mp3" << "";
        QTest::newRow("wrong case") << "To Add/rap/fr/song.mp3" << "";
        QTest::newRow("unknown language") << "To Add/Pop/XX/song.mp3" << "";
        QTest::newRow("directly in the inbox") << "To Add/song.mp3" << "";
        QTest::newRow("language of the lists, genre not") << "To Add/Jazz/FR/song.mp3" << "";
    }

    void explicitFolders()
    {
        QFETCH(QString, path);
        QFETCH(QString, destination);
        const SortPlan result = plan(m_root, {cached(path, tags({}, {}, {}))});
        if (destination.isEmpty()) {
            QCOMPARE(result.moves.size(), 0);
            QCOMPARE(result.unsorted.size(), 1);
            QCOMPARE(result.unsorted.at(0).reason, UnsortedReason::NoArtist);
        } else {
            QCOMPARE(destinations(result), QStringList{destination});
            QCOMPARE(result.unsorted.size(), 0);
        }
    }

    void explicitFoldersDoNotUseTheTable()
    {
        const SortPlan result =
            plan(m_root, {cached("To Add/Rock/IT/a.mp3", tags("Nova", "Alb", "One"))},
                 sectionSixTable());
        QCOMPARE(destinations(result), QStringList{"Music/Rock/IT/Nova/Alb/One.mp3"});
    }

    // Section 6.3 and Q15: the table, and why a file is left.
    void tableLookup_data()
    {
        QTest::addColumn<QString>("artist");
        QTest::addColumn<QString>("place"); // empty: left in the inbox
        QTest::addColumn<int>("reason");

        const int none = -1;
        QTest::newRow("letter case") << "NOVA" << "Pop/US" << none;
        QTest::newRow("accents") << "1plike140" << "Rap/FR" << none;
        QTest::newRow("full name wins") << "Duo A & Duo B" << "Pop/FR" << none;
        QTest::newRow("first name") << "Duo A feat. Zed" << "Rap/US" << none;
        QTest::newRow("upper case X")
            << "Duo A X Duo C" << "" << static_cast<int>(UnsortedReason::NotInTable);
        QTest::newRow("not in the table")
            << "Nobody Known" << "" << static_cast<int>(UnsortedReason::NotInTable);
        QTest::newRow("no artist") << "" << "" << static_cast<int>(UnsortedReason::NoArtist);
        QTest::newRow("invalid place (Q15)")
            << "Jazz Cat" << "" << static_cast<int>(UnsortedReason::InvalidPlace);
    }

    void tableLookup()
    {
        QFETCH(QString, artist);
        QFETCH(QString, place);
        QFETCH(int, reason);
        const SortPlan result =
            plan(m_root, {cached("To Add/a.mp3", tags(artist, "Alb", "One"))}, sectionSixTable());
        if (place.isEmpty()) {
            QCOMPARE(result.moves.size(), 0);
            QCOMPARE(result.unsorted.size(), 1);
            QCOMPARE(result.unsorted.at(0).path, QStringLiteral("To Add/a.mp3"));
            QCOMPARE(static_cast<int>(result.unsorted.at(0).reason), reason);
        } else {
            QCOMPARE(result.moves.size(), 1);
            QVERIFY2(result.moves.at(0).to.startsWith("Music/" + place + "/"),
                     qPrintable(result.moves.at(0).to));
        }
    }

    void albumArtistIsLookedUpAlone()
    {
        // The artist is in the table, the album artist is not: nothing is looked up for it.
        const SortPlan result =
            plan(m_root, {cached("To Add/a.mp3", tags("Nova", "Alb", "One", {}, {}, "Somebody"))},
                 sectionSixTable());
        QCOMPARE(result.unsorted.size(), 1);
        QCOMPARE(result.unsorted.at(0).reason, UnsortedReason::NotInTable);
    }

    // Section 8 and 9: where the file goes and how it is called.
    void destinationNames()
    {
        const SortPlan result =
            plan(m_root, {cached("To Add/Rap/FR/a.mp3",
                                 tags("Artist feat. Guest", "Alb: One", "T?", "3/12", "2/2")),
                          cached("To Add/Rap/FR/b.flac", tags("Band", "", "", "", "")),
                          cached("To Add/Rap/FR/Plain Name.MP3", tags("...", "...", "..."))});
        // In the order of the paths: `Plain Name.MP3` comes before `a.mp3` (Q5).
        QCOMPARE(destinations(result),
                 (QStringList{// Q10: the defaults come after the cleaning.
                              "Music/Rap/FR/Unknown Artist/Unknown Album/Plain Name.mp3",
                              "Music/Rap/FR/Artist/Alb_ One/2-03 - T_.mp3",
                              "Music/Rap/FR/Band/Unknown Album/b.flac"}));
    }

    // Q19: an m4b goes to Audiobooks, with no genre, no language and no table.
    void audiobooks()
    {
        const SortPlan result =
            plan(m_root,
                 {cached("To Add/Book/one.m4b", tags("Nova", "Quiet Hours", "Chapter", "1")),
                  cached("To Add/Book/two.m4b", tags("", "", "")),
                  cached("To Add/Rap/FR/three.M4B", tags("Nova", "Quiet Hours", "Other", "2"))},
                 sectionSixTable());
        QCOMPARE(destinations(result),
                 (QStringList{"Audiobooks/Nova/Quiet Hours/01 - Chapter.m4b",
                              "Audiobooks/Unknown Artist/Unknown Album/two.m4b",
                              "Audiobooks/Nova/Quiet Hours/02 - Other.m4b"}));
        QVERIFY(result.moves.at(0).audiobook);
        QCOMPARE(result.unsorted.size(), 0);
    }

    // Q8: an existing folder is reused whatever its letter case.
    void existingFolderCaseIsReused()
    {
        writeFile(m_root, "Music/Rap/FR/NOVA/ALBUM/01 - Old.mp3");
        const SortPlan result =
            plan(m_root, {cached("To Add/Rap/FR/a.mp3", tags("Nova", "Album", "New", "2"))});
        QCOMPARE(destinations(result), QStringList{"Music/Rap/FR/NOVA/ALBUM/02 - New.mp3"});
    }

    void caseOfTheFirstFileOfARunIsReused()
    {
        const SortPlan result =
            plan(m_root, {cached("To Add/Rap/FR/b.mp3", tags("Nova", "Alb", "Two")),
                          cached("To Add/Rap/FR/a.mp3", tags("NOVA", "ALB", "One"))});
        // `a.mp3` comes first (Q5): its letters name the folders.
        QCOMPARE(destinations(result),
                 (QStringList{"Music/Rap/FR/NOVA/ALB/One.mp3", "Music/Rap/FR/NOVA/ALB/Two.mp3"}));
    }

    // Q9 and section 8: a name taken on the disk, with or without the same letter case.
    void duplicateOnTheDisk()
    {
        writeFile(m_root, "Music/Rap/FR/Nova/Alb/01 - Song.mp3");
        const SortPlan result =
            plan(m_root, {cached("To Add/Rap/FR/a.mp3", tags("Nova", "Alb", "SONG", "1")),
                          cached("To Add/Rap/FR/b.mp3", tags("Nova", "Alb", "Other", "1"))});
        QCOMPARE(destinations(result), QStringList{"Music/Rap/FR/Nova/Alb/01 - Other.mp3"});
        QCOMPARE(result.duplicates.size(), 1);
        QCOMPARE(result.duplicates.at(0).path, QStringLiteral("To Add/Rap/FR/a.mp3"));
        QCOMPARE(result.duplicates.at(0).existing,
                 QStringLiteral("Music/Rap/FR/Nova/Alb/01 - Song.mp3"));
    }

    // Q5 and section 8: the file met first in the order of the paths wins.
    void duplicateInOneRun()
    {
        const QList<CachedTrack> tracks = {
            cached("To Add/Rap/FR/z.mp3", tags("Nova", "Alb", "Song")),
            cached("To Add/Rap/FR/a.mp3", tags("Nova", "Alb", "song")),
            cached("To Add/Rap/FR/m.mp3", tags("Nova", "Alb", "SONG"))};
        const SortPlan result = plan(m_root, tracks);
        QCOMPARE(result.moves.size(), 1);
        QCOMPARE(result.moves.at(0).from, QStringLiteral("To Add/Rap/FR/a.mp3"));
        QCOMPARE(result.moves.at(0).to, QStringLiteral("Music/Rap/FR/Nova/Alb/song.mp3"));
        QCOMPARE(result.duplicates.size(), 2);
        QCOMPARE(result.duplicates.at(0).path, QStringLiteral("To Add/Rap/FR/m.mp3"));
        QCOMPARE(result.duplicates.at(1).path, QStringLiteral("To Add/Rap/FR/z.mp3"));
        QCOMPARE(result.duplicates.at(0).existing,
                 QStringLiteral("Music/Rap/FR/Nova/Alb/song.mp3"));
    }

    void onlyTheInboxIsPlanned()
    {
        const SortPlan result =
            plan(m_root, {cached("Music/Rap/FR/a.mp3", tags("Nova", "Alb", "One"))});
        QCOMPARE(result.moves.size(), 0);
        QCOMPARE(result.unsorted.size(), 0);
        QCOMPARE(result.duplicates.size(), 0);
    }

    void planChangesNothing()
    {
        writeFile(m_root, "To Add/Rap/FR/a.mp3");
        plan(m_root, {cached("To Add/Rap/FR/a.mp3", tags("Nova", "Alb", "One"))});
        QVERIFY(exists(m_root, "To Add/Rap/FR/a.mp3"));
        QVERIFY(!exists(m_root, "Music"));
    }

    // The whole sort: moves, cover art, counters, cleanup, skeleton, Q18.
    void sortsAndCleans()
    {
        const QString table = QStringLiteral("Nova\tRap/FR\n");
        writeFile(m_root, "Artists.tsv", table.toUtf8());
        // Sorted, with a picture next to it.
        writeFile(m_root, "To Add/Drop/a.mp3");
        m_tags["a.mp3"] = tags("Nova", "Alb", "One", "1");
        writeFile(m_root, "To Add/Drop/folder.jpg", "folder");
        writeFile(m_root, "To Add/Drop/AlbumArt.jpg", "art");
        // A duplicate of a file already in the library, and a file nobody knows.
        writeFile(m_root, "Music/Rap/FR/Nova/Alb/02 - Dup.mp3", "old");
        writeFile(m_root, "To Add/Drop/dup.mp3", "new");
        m_tags["dup.mp3"] = tags("Nova", "Alb", "DUP", "2");
        writeFile(m_root, "To Add/Drop/stranger.mp3");
        m_tags["stranger.mp3"] = tags("Nobody", "Alb", "Two");
        // A folder with only pictures and an empty one below it.
        writeFile(m_root, "To Add/Pictures/front.PNG");
        writeFile(m_root, "To Add/Pictures/Inner/scan.jpeg");
        // A note keeps its folder, a picture next to unsorted audio keeps its place (Q18).
        writeFile(m_root, "To Add/Notes/readme.txt");
        writeFile(m_root, "To Add/Parent/cover.png");
        writeFile(m_root, "To Add/Parent/Sub/lost.mp3");
        m_tags["lost.mp3"] = tags("Nobody", "Alb", "Three");

        const SortReport report = sort();
        QVERIFY2(!report.refused(), qPrintable(report.refusal));
        QCOMPARE(report.sorted, 1);
        QCOMPARE(report.unsorted, 2);
        QCOMPARE(report.duplicates, 1);
        QCOMPARE(report.failed, 0);
        QCOMPARE(report.coversCopied, 1);

        QVERIFY(exists(m_root, "Music/Rap/FR/Nova/Alb/01 - One.mp3"));
        QVERIFY(!exists(m_root, "To Add/Drop/a.mp3"));
        QCOMPARE(readFile(m_root, "Music/Rap/FR/Nova/Alb/02 - Dup.mp3"), QByteArray("old"));
        // Section 10: the first name of the list, copied as cover.jpg.
        QCOMPARE(readFile(m_root, "Music/Rap/FR/Nova/Alb/cover.jpg"), QByteArray("folder"));
        // The duplicate and the stranger stay, with their folder (no audio left means the
        // pictures go only from a folder with no audio below it).
        QVERIFY(exists(m_root, "To Add/Drop/dup.mp3"));
        QVERIFY(exists(m_root, "To Add/Drop/stranger.mp3"));
        QVERIFY(exists(m_root, "To Add/Drop/folder.jpg"));
        QVERIFY(!exists(m_root, "To Add/Pictures"));
        QVERIFY(exists(m_root, "To Add/Notes/readme.txt"));
        QVERIFY(exists(m_root, "To Add/Parent/cover.png"));
        QVERIFY(exists(m_root, "To Add/Parent/Sub/lost.mp3"));
        QCOMPARE(report.picturesRemoved, 2);
        QVERIFY(report.foldersRemoved >= 2);

        QCOMPARE(report.unsortedFiles.size(), 2);
        QCOMPARE(report.unsortedFiles.at(0).path, QStringLiteral("To Add/Drop/stranger.mp3"));
        QCOMPARE(report.unsortedFiles.at(1).path, QStringLiteral("To Add/Parent/Sub/lost.mp3"));
        QCOMPARE(report.unsortedFiles.at(0).reason, UnsortedReason::NotInTable);
        QCOMPARE(report.duplicateFiles.size(), 1);
        QCOMPARE(report.duplicateFiles.at(0).path, QStringLiteral("To Add/Drop/dup.mp3"));

        // The skeleton is made again after the cleanup, with R&B as it is (Q4).
        QVERIFY(QFileInfo(QDir(m_root).filePath("To Add/R&B/FR")).isDir());
        QVERIFY(QFileInfo(QDir(m_root).filePath("Music/Reggae")).isDir());
        QVERIFY(QFileInfo(QDir(m_root).filePath("Playlists")).isDir());
        QCOMPARE(readFile(m_root, "Artists.tsv"), table.toUtf8());
    }

    void coverIsNotReplacedAndOnlySevenNamesCount()
    {
        writeFile(m_root, "Artists.tsv", "Nova\tRap/FR\n");
        // The album already has a cover.jpg: a newer picture does not replace it.
        writeFile(m_root, "Music/Rap/FR/Nova/Alb/cover.jpg", "mine");
        writeFile(m_root, "To Add/One/a.mp3");
        m_tags["a.mp3"] = tags("Nova", "Alb", "One");
        writeFile(m_root, "To Add/One/front.jpg", "new");
        // Only the names of the list count, and the order of the list decides.
        writeFile(m_root, "To Add/Two/b.mp3");
        m_tags["b.mp3"] = tags("Nova", "Second", "Two");
        writeFile(m_root, "To Add/Two/Front.jpg", "capital");
        writeFile(m_root, "To Add/Two/AlbumArt.jpg", "art");
        writeFile(m_root, "To Add/Three/c.mp3");
        m_tags["c.mp3"] = tags("Nova", "Third", "Three");
        writeFile(m_root, "To Add/Three/art.jpg", "other name");
        writeFile(m_root, "To Add/Three/cover.png", "png");

        const SortReport report = sort();
        QVERIFY2(!report.refused(), qPrintable(report.refusal));
        QCOMPARE(report.sorted, 3);
        QCOMPARE(report.coversCopied, 1);
        QCOMPARE(readFile(m_root, "Music/Rap/FR/Nova/Alb/cover.jpg"), QByteArray("mine"));
        QCOMPARE(readFile(m_root, "Music/Rap/FR/Nova/Second/cover.jpg"), QByteArray("capital"));
        QVERIFY(!exists(m_root, "Music/Rap/FR/Nova/Third/cover.jpg"));
        // Nothing is left to keep the pictures, so they are cleaned with their folders.
        QVERIFY(!exists(m_root, "To Add/One"));
        QVERIFY(!exists(m_root, "To Add/Three"));
    }

    void audiobookIsMoved()
    {
        writeFile(m_root, "To Add/Book/quiet.m4b");
        m_tags["quiet.m4b"] = tags("Ada Quill", "Quiet Hours", "Quiet Hours", "1");
        const SortReport report = sort();
        QVERIFY2(!report.refused(), qPrintable(report.refusal));
        QCOMPARE(report.sorted, 1);
        QVERIFY(exists(m_root, "Audiobooks/Ada Quill/Quiet Hours/01 - Quiet Hours.m4b"));
        QVERIFY(!exists(m_root, "To Add/Book"));
    }

    void brokenSettingsRefuseTheSort()
    {
        writeFile(m_root, "Library.json", "{ not json");
        writeFile(m_root, "To Add/Rap/FR/a.mp3");
        const SortReport report = sort();
        QVERIFY(report.refused());
        QCOMPARE(report.refusal, QStringLiteral("settings"));
        QVERIFY(!report.problem.isEmpty());
        QCOMPARE(report.sorted, 0);
        // Nothing moved, nothing made, the file of the user is as it was.
        QVERIFY(exists(m_root, "To Add/Rap/FR/a.mp3"));
        QVERIFY(!exists(m_root, "Music"));
        QCOMPARE(readFile(m_root, "Library.json"), QByteArray("{ not json"));
        QVERIFY(m_log.join('\n').contains("Library.json cannot be used"));
        QVERIFY(m_log.join('\n').contains("sort refused: settings"));
    }

    void missingRootRefusesTheSort()
    {
        QDir(m_root).removeRecursively();
        const SortReport report = sort();
        QVERIFY(report.refused());
        QCOMPARE(report.refusal, QStringLiteral("root-missing"));
        QVERIFY(!QFileInfo::exists(m_root));
    }

    void settingsListsAreUsed()
    {
        // A genre and a language of the user's lists make explicit folders (section 6.1).
        LibrarySettings settings = LibrarySettings::defaults();
        settings.genres = {"Jazz"};
        settings.languages = {"PT"};
        QString error;
        QVERIFY(LibrarySettings::save(m_root, settings, &error));
        writeFile(m_root, "To Add/Jazz/PT/a.mp3");
        m_tags["a.mp3"] = tags("Nova", "Alb", "One");
        writeFile(m_root, "To Add/Rap/FR/b.mp3");
        m_tags["b.mp3"] = tags("Nova", "Alb", "Two");

        const SortReport report = sort();
        QVERIFY2(!report.refused(), qPrintable(report.refusal));
        QCOMPARE(report.sorted, 1);
        QCOMPARE(report.unsorted, 1);
        QVERIFY(exists(m_root, "Music/Jazz/PT/Nova/Alb/One.mp3"));
        QVERIFY(QFileInfo(QDir(m_root).filePath("To Add/Jazz/PT")).isDir());
        QVERIFY(!exists(m_root, "To Add/R&B"));
    }

    void journalHasNoNames()
    {
        writeFile(m_root, "Artists.tsv", "Zebulon\tRap/FR\n");
        writeFile(m_root, "To Add/Drop/secretfile.mp3");
        m_tags["secretfile.mp3"] = tags("Zebulon", "Hidden Album", "Hidden Title", "1");
        writeFile(m_root, "To Add/Drop/nobody.mp3");
        m_tags["nobody.mp3"] = tags("Quentin", "Other Album", "Other Title");
        const SortReport report = sort();
        QCOMPARE(report.sorted, 1);
        const QString text = m_log.join('\n');
        QVERIFY(text.contains("sort start"));
        QVERIFY(text.contains("sort done: 1 sorted, 1 unsorted, 0 duplicates, 0 failed"));
        for (const char *name : {"Zebulon", "Hidden", "Quentin", "Other", "secretfile", "nobody"})
            QVERIFY2(!text.contains(QLatin1String(name)), name);
    }

    // The job of the worker: a report, then a scan with the reason `own`, and no sort between
    // two files of a scan.
    void workerJob()
    {
        writeFile(m_root, "To Add/Rap/FR/a.mp3");
        WorkerOptions options;
        options.root = m_root;
        options.cacheFile = m_cacheFile;
        options.read = [](const QString &path) {
            TrackInfo info;
            info.status = ReadStatus::Ok;
            info.title = QFileInfo(path).completeBaseName();
            info.size = QFileInfo(path).size();
            info.modified = QFileInfo(path).lastModified().toMSecsSinceEpoch();
            return info;
        };
        LibraryWorker worker(options);
        QSignalSpy started(&worker, &LibraryWorker::scanStarted);
        QSignalSpy sorted(&worker, &LibraryWorker::sortFinished);
        QSignalSpy scans(&worker, &LibraryWorker::scanFinished);
        QSignalSpy jobs(&worker, &LibraryWorker::jobFinished);
        worker.start();
        const quint64 id = worker.requestSort();
        QTRY_COMPARE(sorted.count(), 1);
        const auto report = sorted.at(0).at(0).value<SortReport>();
        QVERIFY2(!report.refused(), qPrintable(report.refusal));
        QCOMPARE(report.sorted, 1);
        QTRY_COMPARE(scans.count(), 1);
        QCOMPARE(started.at(0).at(0).toString(), QStringLiteral("own"));
        QTRY_COMPARE(jobs.count(), 1);
        QCOMPARE(jobs.at(0).at(0).toULongLong(), id);
        QVERIFY(exists(m_root, "Music/Rap/FR/Unknown Artist/Unknown Album/a.mp3"));
        // The scan that followed has the file in the music area of the cache.
        LibraryCache cache;
        QVERIFY(cache.openReader(m_cacheFile));
        QCOMPARE(cache.tracks("music").size(), 1);
        QCOMPARE(cache.tracks("inbox").size(), 0);
    }

    void workerSortWaitsForTheEndOfAScan()
    {
        for (int i = 1; i <= 4; ++i)
            writeFile(m_root, QStringLiteral("Podcasts/Show/%1.mp3").arg(i));
        writeFile(m_root, "To Add/Rap/FR/a.mp3");
        WorkerOptions options;
        options.root = m_root;
        options.cacheFile = m_cacheFile;
        options.read = [](const QString &path) {
            TrackInfo info;
            info.status = ReadStatus::Ok;
            info.title = QFileInfo(path).completeBaseName();
            return info;
        };
        LibraryWorker *workerPointer = nullptr;
        std::atomic<bool> asked{false};
        // The sort is asked while the scan lists its files: it must wait for the scan to end.
        options.found = [&workerPointer, &asked](int) {
            if (!asked.exchange(true))
                workerPointer->requestSort();
        };
        LibraryWorker worker(options);
        workerPointer = &worker;
        QStringList order;
        connect(&worker, &LibraryWorker::scanFinished, this,
                [&order](const ScanResult &) { order.append("scan"); });
        connect(&worker, &LibraryWorker::sortFinished, this,
                [&order](const SortReport &) { order.append("sort"); });
        worker.start();
        worker.requestScan(QStringLiteral("start"));
        QTRY_COMPARE(order.size(), 3);
        QCOMPARE(order, (QStringList{"scan", "sort", "scan"}));
    }
};

QTEST_GUILESS_MAIN(TestLibrarySorting)
#include "tst_library_sorting.moc"
