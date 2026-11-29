// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Placing" and "Sort of some paths" of docs/specs/library-screens.md sections 8 and 9 on
// files made in a QTemporaryDir: the plan, the moves, the cover art, the empty folders, the
// refusals, and the jobs of the worker.

#include "cache.h"
#include "libraryconstants.h"
#include "placing.h"
#include "settings.h"
#include "sorting.h"
#include "worker.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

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

bool exists(const QString &root, const QString &relative)
{
    return QFileInfo::exists(QDir(root).filePath(relative));
}

TrackInfo tags(const QString &artist, const QString &album, const QString &title,
               const QString &track = {})
{
    TrackInfo info;
    info.status = ReadStatus::Ok;
    info.artist = artist;
    info.album = album;
    info.title = title;
    info.track = track;
    return info;
}

CachedTrack cached(const QString &path, const TrackInfo &info)
{
    CachedTrack track;
    track.path = path;
    track.area = path.section(QLatin1Char('/'), 0, 0).toLower();
    track.format = path.mid(path.lastIndexOf(QLatin1Char('.')) + 1).toLower();
    track.info = info;
    return track;
}

PlacingPlan plan(const QString &root, const QList<CachedTrack> &tracks,
                 const ArtistTable &table = ArtistTable())
{
    return planPlacing(root, tracks, LibrarySettings::defaults(), table);
}

} // namespace

class TestLibraryPlacing : public QObject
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
            TrackInfo info = m_tags.value(QFileInfo(path).fileName(), tags({}, {}, {}));
            info.size = QFileInfo(path).size();
            info.modified = QFileInfo(path).lastModified().toMSecsSinceEpoch();
            return info;
        };
        return result;
    }

    PlacingReport place(const QStringList &paths)
    {
        LibraryCache cache;
        if (!cache.openWriter(m_cacheFile, m_root)) {
            QTest::qFail("cache not opened", __FILE__, __LINE__);
            return {};
        }
        return runPlacing(m_root, cache, paths, hooks());
    }

    WorkerOptions workerOptions()
    {
        WorkerOptions options;
        options.root = m_root;
        options.cacheFile = m_cacheFile;
        const SortHooks h = hooks();
        options.read = h.read;
        return options;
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

    // Placing, the plan.
    void tagChangeMovesATrack()
    {
        const QString path = "Music/Pop/US/Nova/Old Album/01 - Song.mp3";
        const PlacingPlan result =
            plan(m_root, {cached(path, tags("Nova", "New Album", "Song", "1"))});
        QCOMPARE(result.moves.size(), 1);
        QCOMPARE(result.moves.at(0).to,
                 QStringLiteral("Music/Pop/US/Nova/New Album/01 - Song.mp3"));
        QCOMPARE(result.stayed.size(), 0);
    }

    void tableLineMovesATrack()
    {
        const ArtistTable table = ArtistTable::parse("Nova\tRock/UK\n");
        const PlacingPlan result = plan(
            m_root,
            {cached("Music/Pop/US/Nova/Blue/01 - Song.mp3", tags("Nova", "Blue", "Song", "1"))},
            table);
        QCOMPARE(result.moves.size(), 1);
        QCOMPARE(result.moves.at(0).to, QStringLiteral("Music/Rock/UK/Nova/Blue/01 - Song.mp3"));
    }

    void placeToday()
    {
        // The table says nothing: the folders of today are kept, the album follows the tags.
        const PlacingPlan result =
            plan(m_root,
                 {cached("Music/Pop/US/Somebody/Blue/song.mp3", tags("Somebody", "Red", "Song"))});
        QCOMPARE(result.moves.size(), 1);
        QCOMPARE(result.moves.at(0).to, QStringLiteral("Music/Pop/US/Somebody/Red/Song.mp3"));
    }

    void noPlace()
    {
        const PlacingPlan result =
            plan(m_root, {cached("Music/Pop/song.mp3", tags("Somebody", "Red", "Song")),
                          cached("Music/Nope/XX/song2.mp3", tags("Somebody", "Red", "Song 2"))});
        QCOMPARE(result.moves.size(), 0);
        QCOMPARE(result.stayed.size(), 2);
        QCOMPARE(result.stayed.at(0).reason, QStringLiteral("no-place"));
    }

    void invalidPlaceInTableFallsBackToToday()
    {
        const ArtistTable table = ArtistTable::parse("Nova\tPop/XX\n");
        const PlacingPlan result = plan(
            m_root, {cached("Music/Pop/US/Nova/Old/a.mp3", tags("Nova", "New", "Song"))}, table);
        QCOMPARE(result.moves.size(), 1);
        QCOMPARE(result.moves.at(0).to, QStringLiteral("Music/Pop/US/Nova/New/Song.mp3"));
    }

    void takenNameIsADuplicate()
    {
        writeFile(m_root, "Music/Pop/US/Nova/Blue/Song.mp3");
        const PlacingPlan result =
            plan(m_root, {cached("Music/Pop/US/Nova/Old/a.mp3", tags("Nova", "Blue", "Song"))});
        QCOMPARE(result.moves.size(), 0);
        QCOMPARE(result.duplicates.size(), 1);
        QCOMPARE(result.duplicates.at(0).existing,
                 QStringLiteral("Music/Pop/US/Nova/Blue/Song.mp3"));
    }

    void trackAlreadyPlacedIsNotCounted()
    {
        writeFile(m_root, "Music/Pop/US/Nova/Blue/Song.mp3");
        const PlacingPlan result =
            plan(m_root, {cached("Music/Pop/US/Nova/Blue/Song.mp3", tags("Nova", "Blue", "Song"))});
        QCOMPARE(result.moves.size(), 0);
        QCOMPARE(result.duplicates.size(), 0);
        QCOMPARE(result.stayed.size(), 0);
    }

    void letterCaseIsReused()
    {
        writeFile(m_root, "Music/Pop/US/NOVA/Blue/other.mp3");
        const PlacingPlan result = plan(
            m_root, {cached("Music/Pop/US/Elsewhere/Old/a.mp3", tags("Nova", "blue", "Song"))});
        QCOMPARE(result.moves.size(), 1);
        QCOMPARE(result.moves.at(0).to, QStringLiteral("Music/Pop/US/NOVA/Blue/Song.mp3"));
    }

    void audiobookAndPodcasts()
    {
        const PlacingPlan result =
            plan(m_root, {cached("Audiobooks/misc/book.m4b", tags("Author", "Book", "Chapter")),
                          cached("Audiobooks/misc/other.mp3", tags("Author", "Book", "Other")),
                          cached("Podcasts/Show/ep.mp3", tags("Host", "Show", "Episode"))});
        QCOMPARE(result.moves.size(), 1);
        QVERIFY(result.moves.at(0).audiobook);
        QCOMPARE(result.moves.at(0).to, QStringLiteral("Audiobooks/Author/Book/Chapter.m4b"));
        QCOMPARE(result.stayed.size(), 0);
        QCOMPARE(result.duplicates.size(), 0);
    }

    void unreadableTrackIsLeftOut()
    {
        TrackInfo info = tags("Nova", "Blue", "Song");
        info.status = ReadStatus::Unreadable;
        const PlacingPlan result = plan(m_root, {cached("Music/Pop/US/Elsewhere/a.mp3", info)});
        QCOMPARE(result.moves.size(), 0);
        QCOMPARE(result.stayed.size(), 0);
    }

    // Placing, the run.
    void runMovesCopiesCoverAndCleans()
    {
        m_tags.insert("a.mp3", tags("Nova", "Blue", "Song", "1"));
        writeFile(m_root, "Music/Pop/US/Old/Old Album/a.mp3");
        writeFile(m_root, "Music/Pop/US/Old/Old Album/cover.jpg", "picture");
        writeFile(m_root, "Music/Pop/US/Old/Keep/other.mp3");
        const PlacingReport report = place({"Music/Pop/US/Old/Old Album/a.mp3"});
        QVERIFY2(!report.refused(), qPrintable(report.refusal));
        QCOMPARE(report.moved.size(), 1);
        QCOMPARE(report.failedFiles.size(), 0);
        QCOMPARE(report.coversCopied, 1);
        QVERIFY(exists(m_root, "Music/Pop/US/Nova/Blue/01 - Song.mp3"));
        QVERIFY(exists(m_root, "Music/Pop/US/Nova/Blue/cover.jpg"));
        QVERIFY(!exists(m_root, "Music/Pop/US/Old/Old Album"));
        // `Old` still holds `Keep`.
        QVERIFY(exists(m_root, "Music/Pop/US/Old/Keep/other.mp3"));
        QVERIFY(m_log.last().startsWith("placing done: 1 moved, 0 stayed, 0 duplicates, 0 failed"));
    }

    void runKeepsTheGenreFolder()
    {
        m_tags.insert("a.mp3", tags("Nova", "Blue", "Song"));
        writeFile(m_root, "Music/Rap/FR/Old/Old Album/a.mp3");
        writeFile(m_root, "Artists.tsv", "Nova\tPop/US\n");
        const PlacingReport report = place({"Music/Rap/FR/Old/Old Album/a.mp3"});
        QCOMPARE(report.moved.size(), 1);
        QVERIFY(exists(m_root, "Music/Pop/US/Nova/Blue/Song.mp3"));
        QVERIFY(!exists(m_root, "Music/Rap/FR/Old"));
        // The genre folder stays.
        QVERIFY(QFileInfo(QDir(m_root).filePath("Music/Rap")).isDir());
    }

    void runOnlyCoverLeftIsRemoved()
    {
        m_tags.insert("a.mp3", tags("Nova", "Blue", "Song"));
        writeFile(m_root, "Audiobooks/x/y/a.m4b");
        m_tags.insert("a.m4b", tags("Author", "Book", "Chapter"));
        writeFile(m_root, "Audiobooks/x/y/cover.jpg");
        const PlacingReport report = place({"Audiobooks/x/y/a.m4b"});
        QCOMPARE(report.moved.size(), 1);
        QVERIFY(exists(m_root, "Audiobooks/Author/Book/Chapter.m4b"));
        QVERIFY(!exists(m_root, "Audiobooks/x"));
        QVERIFY(QFileInfo(QDir(m_root).filePath("Audiobooks")).isDir());
        QCOMPARE(report.foldersRemoved, 2);
    }

    void runOnlyAskedPathsAndNoInbox()
    {
        m_tags.insert("a.mp3", tags("Nova", "Blue", "Song"));
        m_tags.insert("b.mp3", tags("Nova", "Blue", "Other"));
        writeFile(m_root, "Music/Pop/US/Old/a.mp3");
        writeFile(m_root, "Music/Pop/US/Old/b.mp3");
        writeFile(m_root, "To Add/Pop/US/c.mp3");
        const PlacingReport report = place({"Music/Pop/US/Old/a.mp3", "To Add/Pop/US/c.mp3"});
        QCOMPARE(report.moved.size(), 1);
        QVERIFY(exists(m_root, "Music/Pop/US/Old/b.mp3"));
        QVERIFY(exists(m_root, "To Add/Pop/US/c.mp3"));
        QCOMPARE(place({}).moved.size(), 0);
    }

    void runDuplicateStays()
    {
        m_tags.insert("a.mp3", tags("Nova", "Blue", "Song"));
        m_tags.insert("Song.mp3", tags("Nova", "Blue", "Song"));
        writeFile(m_root, "Music/Pop/US/Nova/Blue/Song.mp3");
        writeFile(m_root, "Music/Pop/US/Old/a.mp3");
        const PlacingReport report = place({"Music/Pop/US/Old/a.mp3"});
        QCOMPARE(report.moved.size(), 0);
        QCOMPARE(report.duplicates.size(), 1);
        QVERIFY(exists(m_root, "Music/Pop/US/Old/a.mp3"));
        QVERIFY(m_log.last().startsWith("placing done: 0 moved, 0 stayed, 1 duplicates"));
    }

    void brokenSettingsRefuse()
    {
        m_tags.insert("a.mp3", tags("Nova", "Blue", "Song"));
        writeFile(m_root, "Music/Pop/US/Old/a.mp3");
        writeFile(m_root, "Library.json", "{ not json");
        const PlacingReport report = place({"Music/Pop/US/Old/a.mp3"});
        QVERIFY(report.refused());
        QCOMPARE(report.refusal, QStringLiteral("settings"));
        QVERIFY(exists(m_root, "Music/Pop/US/Old/a.mp3"));
        QCOMPARE(QFileInfo(QDir(m_root).filePath("Library.json")).size(), qint64(10));
        QVERIFY(m_log.join('\n').contains("Library.json cannot be used"));
    }

    void journalHasNoNames()
    {
        m_tags.insert("a.mp3", tags("Secret Artist", "Secret Album", "Secret Song"));
        writeFile(m_root, "Music/Pop/US/Old/a.mp3");
        place({"Music/Pop/US/Old/a.mp3"});
        QVERIFY(!m_log.isEmpty());
        for (const QString &line : std::as_const(m_log)) {
            QVERIFY(!line.contains("Secret"));
            QVERIFY(!line.contains("Pop"));
        }
    }

    // The job of the worker: a report, then a scan with the reason `own`.
    void workerPlacingJob()
    {
        m_tags.insert("a.mp3", tags("Nova", "Blue", "Song"));
        writeFile(m_root, "Music/Pop/US/Old/a.mp3");
        LibraryWorker worker(workerOptions());
        QSignalSpy placed(&worker, &LibraryWorker::placingFinished);
        QSignalSpy started(&worker, &LibraryWorker::scanStarted);
        QSignalSpy scans(&worker, &LibraryWorker::scanFinished);
        QSignalSpy logs(&worker, &LibraryWorker::logLine);
        worker.start();
        worker.requestPlacing({"Music/Pop/US/Old/a.mp3"});
        QTRY_COMPARE(placed.count(), 1);
        const auto report = placed.at(0).at(0).value<PlacingReport>();
        QCOMPARE(report.moved.size(), 1);
        QTRY_COMPARE(scans.count(), 1);
        QCOMPARE(started.at(0).at(0).toString(), QStringLiteral("own"));
        bool journaled = false;
        for (const auto &args : logs)
            journaled = journaled || args.at(1).toString().startsWith("placing done: 1 moved");
        QVERIFY(journaled);
        LibraryCache cache;
        QVERIFY(cache.openReader(m_cacheFile));
        QVERIFY(cache.track("Music/Pop/US/Nova/Blue/Song.mp3").has_value());
    }

    void workerPlacingRefused()
    {
        writeFile(m_root, "Library.json", "{ not json");
        LibraryWorker worker(workerOptions());
        QSignalSpy placed(&worker, &LibraryWorker::placingFinished);
        QSignalSpy started(&worker, &LibraryWorker::scanStarted);
        worker.start();
        worker.requestPlacing({"Music/Pop/US/Old/a.mp3"});
        QTRY_COMPARE(placed.count(), 1);
        QVERIFY(placed.at(0).at(0).value<PlacingReport>().refused());
        QTest::qWait(200);
        QCOMPARE(started.count(), 0);
    }

    // Sort of some paths.
    void sortOfSomePaths()
    {
        m_tags.insert("a.mp3", tags("Nova", "Blue", "Song"));
        m_tags.insert("b.mp3", tags("Nova", "Blue", "Other"));
        writeFile(m_root, "Artists.tsv", "Nova\tPop/US\n");
        writeFile(m_root, "To Add/Album/a.mp3");
        writeFile(m_root, "To Add/Album/b.mp3");
        writeFile(m_root, "To Add/Album/cover.jpg");
        writeFile(m_root, "To Add/Gone/pic.png");
        LibraryWorker worker(workerOptions());
        QSignalSpy sorted(&worker, &LibraryWorker::sortFinished);
        QSignalSpy scans(&worker, &LibraryWorker::scanFinished);
        worker.start();
        worker.requestSort({"To Add/Album/a.mp3"});
        QTRY_COMPARE(sorted.count(), 1);
        const auto report = sorted.at(0).at(0).value<SortReport>();
        QVERIFY2(!report.refused(), qPrintable(report.refusal));
        QVERIFY2(report.sorted == 1,
                 qPrintable(QStringLiteral("%1 sorted, %2 unsorted, %3 dup, %4 failed")
                                .arg(report.sorted)
                                .arg(report.unsorted)
                                .arg(report.duplicates)
                                .arg(report.failed)));
        QCOMPARE(report.unsorted, 0);
        QVERIFY(exists(m_root, "Music/Pop/US/Nova/Blue/Song.mp3"));
        QVERIFY(exists(m_root, "Music/Pop/US/Nova/Blue/cover.jpg"));
        // The other file is not touched, and the cleanup and the skeleton ran.
        QVERIFY(exists(m_root, "To Add/Album/b.mp3"));
        QVERIFY(!exists(m_root, "To Add/Gone"));
        QVERIFY(QFileInfo(QDir(m_root).filePath("Music/Rap")).isDir());
        QTRY_COMPARE(scans.count(), 1);
    }

    void planJobGivesThePlanOfPlanSort()
    {
        m_tags.insert("a.mp3", tags("Nova", "Blue", "Song"));
        m_tags.insert("b.mp3", tags("Zed", "Red", "Other"));
        writeFile(m_root, "Artists.tsv", "Nova\tPop/US\n");
        writeFile(m_root, "To Add/a.mp3");
        writeFile(m_root, "To Add/b.mp3");
        LibraryWorker worker(workerOptions());
        QSignalSpy planned(&worker, &LibraryWorker::planReady);
        QSignalSpy scans(&worker, &LibraryWorker::scanFinished);
        worker.start();
        worker.requestScan(QStringLiteral("start"));
        worker.requestPlan();
        QTRY_COMPARE(planned.count(), 1);
        QTRY_COMPARE(scans.count(), 1);
        // The plan job does not wait for a scan: ask again once the cache is full.
        worker.requestPlan();
        QTRY_COMPARE(planned.count(), 2);
        const auto answer = planned.at(1).at(0).value<SortPlan>();
        LibraryCache cache;
        QVERIFY(cache.openReader(m_cacheFile));
        const SortPlan expected = planSort(m_root, cache.tracks("inbox"),
                                           LibrarySettings::defaults(), ArtistTable::load(m_root));
        QCOMPARE(answer.moves.size(), expected.moves.size());
        QCOMPARE(answer.moves.size(), 1);
        QCOMPARE(answer.moves.at(0).to, expected.moves.at(0).to);
        QCOMPARE(answer.unsorted.size(), 1);
        QCOMPARE(answer.unsorted.at(0).reason, UnsortedReason::NotInTable);
        // Nothing moved: the plan only reads.
        QVERIFY(exists(m_root, "To Add/a.mp3"));
    }
};

QTEST_GUILESS_MAIN(TestLibraryPlacing)
#include "tst_library_placing.moc"
