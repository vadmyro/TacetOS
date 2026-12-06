// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// docs/specs/import.md section 21: "Zip" (writing), "Duplicates" (5.2 and the run), "Copy and
// move", "Run" and "Summary". Everything is made in QTemporaryDir folders.

#include "cache.h"
#include "importconstants.h"
#include "importjob.h"
#include "walk.h"
#include "worker.h"
#include "zipmaker.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <cerrno>

using namespace tacetos::import;
namespace library = tacetos::library;
namespace journal = tacetos::journal;

namespace {

QByteArray pattern(int size, int seed)
{
    QByteArray out(size, 0);
    for (int i = 0; i < size; ++i)
        out[i] = char((i * 7 + seed) & 0xFF);
    return out;
}

void write(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
}

QStringList tempFiles(const QString &root)
{
    QStringList out;
    QDirIterator it(root, {QStringLiteral("*.tacetos-tmp")}, QDir::Files | QDir::Hidden,
                    QDirIterator::Subdirectories);
    while (it.hasNext())
        out << it.next();
    return out;
}

struct Fixture
{
    QTemporaryDir library;
    QTemporaryDir outside;
    QTemporaryDir data;
    QStringList log;
    QString path(const QString &name) const { return QDir(outside.path()).filePath(name); }
    QString inbox(const QString &name) const
    {
        return QDir(library.path()).filePath(QStringLiteral("To Add/") + name);
    }
    ImportRequest request(const QStringList &sources, ImportMode mode = ImportMode::Copy) const
    {
        ImportRequest r;
        r.sources = sources;
        r.mode = mode;
        r.root = library.path();
        r.cacheFile = QDir(data.path()).filePath("library/cache.sqlite");
        return r;
    }
    ImportHooks hooks()
    {
        ImportHooks h;
        h.freeSpace = [](const QString &) { return qint64(100) << 30; };
        h.log = [this](journal::Level, const QString &text) { log << text; };
        return h;
    }
    void fillCache()
    {
        library::LibraryCache cache;
        QVERIFY(cache.openWriter(request({}).cacheFile, library.path()));
        library::UpdateHooks hooks;
        hooks.read = [](const QString &p) {
            library::TrackInfo info;
            info.status = library::ReadStatus::Unreadable;
            info.size = QFileInfo(p).size();
            info.modified = QFileInfo(p).lastModified().toMSecsSinceEpoch();
            return info;
        };
        cache.update(library::walkLibrary(library.path()), hooks);
    }
};

} // namespace

class TestImportRun : public QObject
{
    Q_OBJECT

private slots:
    void copyKeepsTheTimeAndTheSource()
    {
        Fixture f;
        write(f.path("song.mp3"), pattern(3000, 1));
        const QDateTime when = QDateTime::fromSecsSinceEpoch(1577880000);
        QFile source(f.path("song.mp3"));
        QVERIFY(source.open(QIODevice::ReadWrite));
        QVERIFY(source.setFileTime(when, QFileDevice::FileModificationTime));
        source.close();
        QList<int> done;
        ImportHooks hooks = f.hooks();
        hooks.progress = [&done](int d, int) { done << d; };
        const ImportReport report = runImport(f.request({f.path("song.mp3")}), hooks);
        QVERIFY(!report.refused());
        QCOMPARE(report.written, QStringList{QStringLiteral("To Add/song.mp3")});
        QCOMPARE(report.taken, 1);
        QCOMPARE(QFileInfo(f.inbox("song.mp3")).lastModified().toSecsSinceEpoch(),
                 qint64(1577880000));
        QVERIFY(QFileInfo::exists(f.path("song.mp3")));
        QVERIFY(tempFiles(f.library.path()).isEmpty());
        QCOMPARE(done.last(), 1);
        QVERIFY(
            f.log.first().startsWith(QStringLiteral("import start: 1 files, 0 zips, mode copy")));
    }

    void takenNamesGetANumber()
    {
        Fixture f;
        write(f.inbox("song.mp3"), "old");
        write(f.inbox("Album/old.mp3"), "old");
        write(f.path("song.mp3"), "new");
        write(f.path("Album/a.mp3"), "a");
        write(f.path("Rap/b.mp3"), "b");
        const ImportReport report =
            runImport(f.request({f.path("song.mp3"), f.path("Album"), f.path("Rap")}), f.hooks());
        QVERIFY(QFileInfo::exists(f.inbox("song (2).mp3")));
        QVERIFY(QFileInfo::exists(f.inbox("Album (2)/a.mp3")));
        QVERIFY(QFileInfo::exists(f.inbox("Rap (2)/b.mp3")));
        QCOMPARE(QFile(f.inbox("song.mp3")).size(), 3);
        QCOMPARE(report.written.size(), 3);
    }

    void moveRenamesAndRemovesEmptyFolders()
    {
        Fixture f;
        write(f.path("Box/Album/a.mp3"), "aaa");
        write(f.path("Box/Album/cover.jpg"), "jpg");
        write(f.path("Box/Other/b.mp3"), "bbb");
        write(f.path("Box/Other/b.cue"), "cue");
        int renames = 0;
        ImportHooks hooks = f.hooks();
        hooks.rename = [&renames](const QString &from, const QString &to) {
            ++renames;
            return QFile::rename(from, to);
        };
        const ImportReport report = runImport(f.request({f.path("Box")}, ImportMode::Move), hooks);
        QCOMPARE(renames, 3);
        QCOMPARE(report.written.size(), 2);
        QVERIFY(QFileInfo::exists(f.inbox("Box/Album/cover.jpg")));
        QVERIFY(!QFileInfo::exists(f.path("Box/Album")));
        QVERIFY(QFileInfo::exists(f.path("Box/Other/b.cue")));
        QVERIFY(!QFileInfo::exists(f.path("Box/Other/b.mp3")));
        QVERIFY(QFileInfo::exists(f.path("Box")));
    }

    void moveThroughACopy()
    {
        Fixture f;
        write(f.path("song.mp3"), pattern(2000, 2));
        const QDateTime when = QDateTime::fromSecsSinceEpoch(1500000000);
        QFile source(f.path("song.mp3"));
        QVERIFY(source.open(QIODevice::ReadWrite));
        source.setFileTime(when, QFileDevice::FileModificationTime);
        source.close();
        ImportHooks hooks = f.hooks();
        hooks.rename = [](const QString &, const QString &) { return false; };
        const ImportReport report =
            runImport(f.request({f.path("song.mp3")}, ImportMode::Move), hooks);
        QCOMPARE(report.written.size(), 1);
        QVERIFY(!QFileInfo::exists(f.path("song.mp3")));
        QCOMPARE(QFile(f.inbox("song.mp3")).size(), 2000);
        QCOMPARE(QFileInfo(f.inbox("song.mp3")).lastModified().toSecsSinceEpoch(),
                 qint64(1500000000));
    }

    void aSourceThatCannotBeDeleted()
    {
        Fixture f;
        write(f.path("song.mp3"), "abc");
        ImportHooks hooks = f.hooks();
        hooks.rename = [](const QString &, const QString &) { return false; };
        hooks.remove = [](const QString &) { return false; };
        const ImportReport report =
            runImport(f.request({f.path("song.mp3")}, ImportMode::Move), hooks);
        QCOMPARE(report.notRemoved, 1);
        QCOMPARE(report.written.size(), 1);
        QVERIFY(QFileInfo::exists(f.path("song.mp3")));
        QVERIFY(QFileInfo::exists(f.inbox("song.mp3")));
    }

    void theWatchedFolderIsNeverRemoved()
    {
        Fixture f;
        write(f.path("Watch/A/x.mp3"), "xxx");
        ImportRequest request = f.request({f.path("Watch")});
        request.origin = ImportOrigin::Watched;
        const ImportReport report = runImport(request, f.hooks());
        QCOMPARE(report.written.size(), 1);
        QVERIFY(QFileInfo(f.path("Watch")).isDir());
        QVERIFY(!QFileInfo::exists(f.path("Watch/A")));
        QVERIFY(QFileInfo::exists(f.inbox("A/x.mp3")));
    }

    void sameBytesAreNotCopied()
    {
        Fixture f;
        write(QDir(f.library.path()).filePath("Music/a.mp3"), pattern(900, 3));
        f.fillCache();
        write(f.path("a.mp3"), pattern(900, 3));
        write(f.path("b.mp3"), pattern(900, 4)); // the same size, other bytes
        write(f.path("c.mp3"), pattern(500, 5));
        write(f.path("d.mp3"), pattern(500, 5)); // the same as c.mp3 in one run
        const ImportReport report = runImport(
            f.request({f.path("a.mp3"), f.path("b.mp3"), f.path("c.mp3"), f.path("d.mp3")},
                      ImportMode::Move),
            f.hooks());
        QCOMPARE(report.duplicates, 2);
        QCOMPARE(report.duplicateFiles.size(), 2);
        QCOMPARE(report.duplicateFiles.first().existing, QStringLiteral("Music/a.mp3"));
        QCOMPARE(report.duplicateFiles.last().existing, QStringLiteral("To Add/c.mp3"));
        QCOMPARE(report.written.size(), 2);
        QVERIFY(QFileInfo::exists(f.path("a.mp3"))); // a duplicate stays where it was
        QVERIFY(QFileInfo::exists(f.path("d.mp3")));
        QVERIFY(!QFileInfo::exists(f.path("b.mp3")));
    }

    void aDuplicateOfTheSortIsCounted()
    {
        ImportReport report;
        report.written = {QStringLiteral("To Add/a.mp3"), QStringLiteral("To Add/b.mp3"),
                          QStringLiteral("To Add/c.mp3")};
        report.duplicates = 1;
        library::SortReport sort;
        sort.sorted = 1;
        sort.duplicates = 1;
        sort.unsorted = 1;
        sort.duplicateFiles.append({QStringLiteral("To Add/b.mp3"), QStringLiteral("Music/b.mp3")});
        addSort(report, &sort);
        QCOMPARE(report.imported, 1);
        QCOMPARE(report.toSort, 1);
        QCOMPARE(report.duplicates, 2);
        QCOMPARE(report.sortDuplicates.size(), 1);
        ImportReport refused = report;
        refused.imported = refused.toSort = 0;
        library::SortReport no;
        no.refusal = QStringLiteral("settings");
        addSort(refused, &no);
        QCOMPARE(refused.toSort, 3);
    }

    void noSpaceWritesNothing()
    {
        Fixture f;
        write(f.path("a.mp3"), pattern(1000, 1));
        ImportHooks hooks = f.hooks();
        hooks.freeSpace = [](const QString &) { return qint64(1000); };
        const ImportReport report = runImport(f.request({f.path("a.mp3")}), hooks);
        QCOMPARE(report.refusal, QStringLiteral("no-space"));
        QCOMPARE(report.available, 1000);
        QCOMPARE(report.needed, 1000 + kImportFreeMargin);
        QVERIFY(!QFileInfo::exists(f.inbox("a.mp3")));
        QVERIFY(!report.sortAllowed);
        QVERIFY(f.log.last().startsWith(QStringLiteral("import refused: no-space")));
    }

    void aMissingRootAndASourceInTheLibrary()
    {
        Fixture f;
        ImportRequest request = f.request({f.path("a.mp3")});
        request.root = f.path("nothing");
        QCOMPARE(runImport(request, f.hooks()).refusal, QStringLiteral("root-missing"));
        write(QDir(f.library.path()).filePath("Music/a.mp3"), "a");
        const ImportReport inside =
            runImport(f.request({QDir(f.library.path()).filePath("Music")}), f.hooks());
        QCOMPARE(inside.refusal, QStringLiteral("inside-library"));
        QCOMPARE(inside.taken, 0);
    }

    void stopInTheMiddleOfAFile()
    {
        Fixture f;
        write(f.path("a.mp3"), pattern(1000, 1));
        write(f.path("b.mp3"), pattern(3 << 20, 2));
        write(f.path("c.mp3"), pattern(1000, 3));
        bool stop = false;
        int blocks = 0;
        ImportHooks hooks = f.hooks();
        hooks.stop = [&stop] { return stop; };
        hooks.write = [&](const QString &) {
            if (++blocks == 3)
                stop = true; // after the first block of b.mp3
            return 0;
        };
        const ImportReport report =
            runImport(f.request({f.path("a.mp3"), f.path("b.mp3"), f.path("c.mp3")}), hooks);
        QVERIFY(report.stopped);
        QCOMPARE(report.stopReason, QStringLiteral("stop"));
        QCOMPARE(report.written, QStringList{QStringLiteral("To Add/a.mp3")});
        QVERIFY(!QFileInfo::exists(f.inbox("b.mp3")));
        QVERIFY(tempFiles(f.library.path()).isEmpty());
        QVERIFY(summaryLines(report).first().startsWith(QStringLiteral("Import stopped.")));
    }

    void aFullDiskStopsTheRun()
    {
        Fixture f;
        write(f.path("a.mp3"), pattern(1000, 1));
        write(f.path("b.mp3"), pattern(1000, 2));
        ImportHooks hooks = f.hooks();
        hooks.write = [](const QString &) { return ENOSPC; };
        const ImportReport report = runImport(f.request({f.path("a.mp3"), f.path("b.mp3")}), hooks);
        QVERIFY(report.stopped);
        QCOMPARE(report.stopReason, QStringLiteral("disk-full"));
        QCOMPARE(report.failed, 0);
        QVERIFY(tempFiles(f.library.path()).isEmpty());
        QVERIFY(
            summaryLines(report).first().startsWith(QStringLiteral("The disk of your library")));
    }

    void theRootDisappears()
    {
        Fixture f;
        write(f.path("a.mp3"), "a");
        write(f.path("b.mp3"), "b");
        ImportHooks hooks = f.hooks();
        hooks.progress = [&f](int done, int) {
            if (done == 1)
                QDir(f.library.path()).removeRecursively();
        };
        const ImportReport report = runImport(f.request({f.path("a.mp3"), f.path("b.mp3")}), hooks);
        QVERIFY(report.stopped);
        QCOMPARE(report.stopReason, QStringLiteral("root-missing"));
        QVERIFY(!report.sortAllowed);
    }

    void aFileThatFailsIsListed()
    {
        Fixture f;
        write(f.path("a.mp3"), "a");
        write(f.path("b.mp3"), "b");
        ImportHooks hooks = f.hooks();
        hooks.write = [](const QString &target) { return target.endsWith("a.mp3") ? EIO : 0; };
        const ImportReport report = runImport(f.request({f.path("a.mp3"), f.path("b.mp3")}), hooks);
        QCOMPARE(report.failed, 1);
        QCOMPARE(report.failedFiles.first().path, f.path("a.mp3"));
        QCOMPARE(report.written.size(), 1);
        QVERIFY(!report.stopped);
        QVERIFY(f.log.contains(QStringLiteral("import: 1 files failed")));
        for (const QString &line : std::as_const(f.log))
            QVERIFY(!line.contains(QStringLiteral("a.mp3")));
    }

    void aZipIsUnpacked()
    {
        Fixture f;
        using ziptest::Entry;
        QVERIFY(ziptest::writeZip(f.path("Blue.zip"),
                                  {{"Blue/01.flac", "aaaa", true, 0, 0x6000, 0x5A21},
                                   {"Blue/02.flac", "bbbb"},
                                   {"Blue/cover.jpg", "jpg"},
                                   {"Blue/bad.flac", "cccc", false, 0, 0x6000, 0x5A21, 1}}));
        QList<QString> trashed;
        ImportHooks hooks = f.hooks();
        hooks.trash = [&trashed](const QString &p) {
            trashed << p;
            return true;
        };
        ImportReport report = runImport(f.request({f.path("Blue.zip")}, ImportMode::Move), hooks);
        QCOMPARE(report.written.size(), 2);
        QCOMPARE(report.failed, 1);
        QVERIFY(QFileInfo::exists(f.inbox("Blue/01.flac")));
        QVERIFY(QFileInfo::exists(f.inbox("Blue/cover.jpg")));
        QVERIFY(!QFileInfo::exists(f.inbox("Blue/bad.flac")));
        QVERIFY(tempFiles(f.library.path()).isEmpty());
        QCOMPARE(QFileInfo(f.inbox("Blue/01.flac")).lastModified().date(), QDate(2025, 1, 1));
        QVERIFY(trashed.isEmpty()); // a failed entry keeps the archive
        QVERIFY(report.failedFiles.first().path.endsWith("Blue.zip/Blue/bad.flac"));

        QVERIFY(ziptest::writeZip(f.path("Red.zip"), {{"Red/01.flac", "rrrr"}}));
        report = runImport(f.request({f.path("Red.zip")}, ImportMode::Move), hooks);
        QCOMPARE(report.failed, 0);
        QCOMPARE(trashed, QList<QString>{f.path("Red.zip")});
        trashed.clear();
        QVERIFY(ziptest::writeZip(f.path("Green.zip"), {{"Green/01.flac", "gggg"}}));
        report = runImport(f.request({f.path("Green.zip")}, ImportMode::Copy), hooks);
        QVERIFY(trashed.isEmpty());
        QVERIFY(QFileInfo::exists(f.path("Green.zip")));
        hooks.trash = [](const QString &) { return false; };
        QVERIFY(ziptest::writeZip(f.path("Pink.zip"), {{"Pink/01.flac", "pppp"}}));
        report = runImport(f.request({f.path("Pink.zip")}, ImportMode::Move), hooks);
        QCOMPARE(report.notRemoved, 1);
    }

    void aRefusedZipWritesNothing()
    {
        Fixture f;
        QVERIFY(ziptest::writeZip(f.path("Bad.zip"), {{"../x.flac", "aaaa"}}));
        const ImportReport report = runImport(f.request({f.path("Bad.zip")}), f.hooks());
        QCOMPARE(report.skippedArchives.size(), 1);
        QCOMPARE(report.taken, 0);
        QVERIFY(report.written.isEmpty());
        QVERIFY(f.log.last().startsWith(QStringLiteral("import: zip refused")));
    }

    void theSummary()
    {
        Fixture f;
        write(f.path("a.mp3"), "a");
        write(f.path("b.wma"), "b");
        write(f.path("cover.jpg"), "j");
        write(f.path("notes.pdf"), "p");
        write(f.path("tracks.csv"), "Track Name,Artist Name(s)\nA,B\n");
        write(f.path("mix.m3u"), "a.mp3\n");
        ImportHooks hooks = f.hooks();
        hooks.probe = [](const QString &) {
            tacetos::sync::Probe probe;
            probe.opened = true;
            probe.codec = tacetos::sync::Codec::Wma9Lossless;
            return probe;
        };
        ImportReport report =
            runImport(f.request({f.path("a.mp3"), f.path("b.wma"), f.path("cover.jpg"),
                                 f.path("notes.pdf"), f.path("tracks.csv"), f.path("mix.m3u")}),
                      hooks);
        QCOMPARE(report.written.size(), 2);
        QCOMPARE(report.toConvert, 1);
        QCOMPARE(report.lists, 1);
        QCOMPARE(report.playlists, 1);
        QVERIFY(report.skipped >= 1);
        report.imported = 12;
        report.toSort = 2;
        report.duplicates = 1;
        report.skipped = 4;
        report.failed = 0;
        report.notRemoved = 1;
        report.lists = 1;
        QCOMPARE(summaryLines(report, true),
                 (QStringList{
                     QStringLiteral("12 imported, 2 to sort, 1 duplicate."),
                     QStringLiteral("1 will be converted when sent to the iPod."),
                     QStringLiteral("Install ffmpeg before the next sync: see the sync window."),
                     QStringLiteral("4 files skipped: not music."),
                     QStringLiteral("1 could not be removed from where it was."),
                     QStringLiteral("1 list added to To find.")}));
        QCOMPARE(summaryLines(ImportReport()),
                 QStringList{QStringLiteral("Nothing to import here.")});
        QVERIFY(doneLine(report).startsWith(
            QStringLiteral("import done: 12 imported, 2 to sort, 1 duplicates")));
    }

    void theJobQueuesAndSorts()
    {
        qRegisterMetaType<ImportReport>();
        qRegisterMetaType<ImportOrigin>();
        qRegisterMetaType<journal::Level>();
        Fixture f;
        write(f.inbox("waiting.mp3"), "left alone");
        write(f.path("one/a.mp3"), pattern(300, 1));
        write(f.path("two/b.mp3"), pattern(300, 2));
        library::WorkerOptions options;
        options.root = f.library.path();
        options.cacheFile = f.request({}).cacheFile;
        options.read = [](const QString &p) {
            library::TrackInfo info;
            info.status = library::ReadStatus::Ok;
            info.title = QFileInfo(p).completeBaseName();
            info.size = QFileInfo(p).size();
            info.modified = QFileInfo(p).lastModified().toMSecsSinceEpoch();
            return info;
        };
        library::LibraryWorker worker(options);
        worker.start();
        ImportJob job;
        job.setWorker(&worker);
        job.setHooks(f.hooks());
        QSignalSpy finished(&job, &ImportJob::importFinished);
        QStringList lines;
        connect(&job, &ImportJob::logLine, this,
                [&lines](journal::Level, const QString &t) { lines << t; });
        job.start(f.request({f.path("one")}));
        job.start(f.request({f.path("two")}));
        QVERIFY(job.isBusy());
        QCOMPARE(job.queued(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 2, 20000);
        for (int i = 0; i < 2; ++i) {
            const ImportReport report = finished.at(i).at(0).value<ImportReport>();
            QCOMPARE(report.written.size(), 1);
            QCOMPARE(report.imported + report.toSort + report.duplicates, 1);
        }
        QVERIFY(QFileInfo::exists(f.inbox("waiting.mp3")));
        QVERIFY(!job.isBusy());
        QVERIFY(!lines.filter(QStringLiteral("import done")).isEmpty());
        QVERIFY(tempFiles(f.library.path()).isEmpty());
        worker.shutdown();
    }
};

QTEST_GUILESS_MAIN(TestImportRun)
#include "tst_import_run.moc"
