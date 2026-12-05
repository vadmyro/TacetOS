// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Cache" of docs/specs/library.md section 12: the schema, each case of the update of 6.3
// and of the opening of 6.4, and a stopped scan that kept its batches. The tracks are files
// of one byte made in a QTemporaryDir, read by a reader given by the test.

#include "cache.h"
#include "libraryconstants.h"
#include "walk.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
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

void setModified(const QString &path, const QDateTime &time)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadWrite));
    QVERIFY(file.setFileTime(time, QFileDevice::FileModificationTime));
}

// Runs a statement on the cache file with a connection of its own.
QVariant sql(const QString &file, const QString &statement)
{
    static int counter = 0;
    const QString name = QStringLiteral("test-%1").arg(++counter);
    QVariant value;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        db.setDatabaseName(file);
        if (!db.open())
            return QStringLiteral("cannot open");
        QSqlQuery query(db);
        if (!query.exec(statement))
            value = QStringLiteral("error: ") + query.lastError().text();
        else if (query.next())
            value = query.value(0);
    }
    QSqlDatabase::removeDatabase(name);
    return value;
}

} // namespace

class TestLibraryCache : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    QString m_root;
    QString m_data;
    QString m_file;
    int m_reads = 0;

    UpdateHooks counting()
    {
        UpdateHooks hooks;
        hooks.read = [this](const QString &path) {
            ++m_reads;
            TrackInfo info;
            info.status = ReadStatus::Ok;
            info.title = QFileInfo(path).completeBaseName();
            info.artist = QStringLiteral("Artist");
            info.durationMs = 1234;
            info.year = 1999;
            return info;
        };
        return hooks;
    }

    UpdateResult scan(LibraryCache &cache, const UpdateHooks &hooks)
    {
        return cache.update(walkLibrary(m_root), hooks);
    }

    UpdateResult scan(LibraryCache &cache) { return scan(cache, counting()); }

    LibraryCache *open(const QString &root = QString())
    {
        auto *cache = new LibraryCache();
        if (!cache->openWriter(m_file, root.isEmpty() ? m_root : root)) {
            qWarning() << cache->lastError();
            delete cache;
            return nullptr;
        }
        return cache;
    }

private slots:
    void init()
    {
        m_dir.remove();
        m_dir = QTemporaryDir();
        QVERIFY(m_dir.isValid());
        m_root = m_dir.filePath("library");
        m_data = m_dir.filePath("data");
        m_file = QDir(m_data).filePath(QString(kCacheFile));
        QVERIFY(QDir().mkpath(m_root));
        m_reads = 0;
    }

    void schemaIsCreated()
    {
        {
            LibraryCache cache;
            QVERIFY(cache.openWriter(m_file, m_root));
            QVERIFY(cache.isOpen());
            QVERIFY(cache.notes().isEmpty());
            QCOMPARE(cache.meta("schema"), QString::number(kLibrarySchema));
            QCOMPARE(cache.meta("reader"), QString::number(kReaderVersion));
            QCOMPARE(cache.meta("root"), m_root);
            QCOMPARE(cache.trackCount(), 0);
        }
        QVERIFY(QFileInfo::exists(m_file));
        const QStringList tables = {"meta", "tracks", "categories"};
        for (const QString &table : tables)
            QCOMPARE(sql(m_file, "SELECT name FROM sqlite_master WHERE type='table' AND name='" +
                                     table + "'")
                         .toString(),
                     table);
        QCOMPARE(sql(m_file, "SELECT COUNT(*) FROM pragma_table_info('tracks')").toInt(), 22);
        QCOMPARE(sql(m_file, "SELECT COUNT(*) FROM sqlite_master WHERE type='index' AND "
                             "name IN ('tracks_area', 'categories_key')")
                     .toInt(),
                 2);
        QCOMPARE(sql(m_file, "PRAGMA journal_mode").toString(), QStringLiteral("wal"));
    }

    void addedUpdatedUnchangedRemoved()
    {
        writeFile(m_root, "Music/a.mp3");
        writeFile(m_root, "Music/b.flac");
        writeFile(m_root, "To Add/c.ogg");
        std::unique_ptr<LibraryCache> cache(open());
        QVERIFY(cache);

        UpdateResult result = scan(*cache);
        QVERIFY2(result.outcome == UpdateOutcome::Done, qPrintable(cache->lastError()));
        QCOMPARE(result.counts.listed, 3);
        QCOMPARE(result.counts.added, 3);
        QCOMPARE(result.counts.updated, 0);
        QCOMPARE(m_reads, 3);
        QCOMPARE(cache->trackCount(), 3);
        const auto row = cache->track("To Add/c.ogg");
        QVERIFY(row.has_value());
        QCOMPARE(row->area, QStringLiteral("inbox"));
        QCOMPARE(row->format, QStringLiteral("ogg"));
        QCOMPARE(row->info.title, QStringLiteral("c"));
        QCOMPARE(row->info.status, ReadStatus::Ok);
        QCOMPARE(row->info.durationMs, qint64(1234));
        QCOMPARE(row->info.year, 1999);
        QCOMPARE(row->info.size, qint64(1));

        // Nothing changed: nothing read.
        m_reads = 0;
        result = scan(*cache);
        QCOMPARE(result.counts.unchanged, 3);
        QCOMPARE(result.counts.added + result.counts.updated + result.counts.removed, 0);
        QCOMPARE(m_reads, 0);

        // Another size, another time, a new file and a file gone.
        writeFile(m_root, "Music/a.mp3", "xx");
        setModified(QDir(m_root).filePath("Music/b.flac"),
                    QDateTime::currentDateTimeUtc().addDays(-3));
        writeFile(m_root, "Music/d.wav");
        QVERIFY(QFile::remove(QDir(m_root).filePath("To Add/c.ogg")));
        result = scan(*cache);
        QCOMPARE(result.counts.listed, 3);
        QCOMPARE(result.counts.updated, 2);
        QCOMPARE(result.counts.added, 1);
        QCOMPARE(result.counts.removed, 1);
        QCOMPARE(result.counts.unchanged, 0);
        QCOMPARE(m_reads, 3);
        QCOMPARE(cache->trackCount(), 3);
        QVERIFY(!cache->track("To Add/c.ogg").has_value());
        QCOMPARE(cache->track("Music/a.mp3")->info.size, qint64(2));
        QCOMPARE(cache->tracks("music").size(), 3);
        QVERIFY(cache->tracks("inbox").isEmpty());
    }

    void unreadableCountsOnce()
    {
        writeFile(m_root, "Music/not audio.flac", "text, not audio");
        writeFile(m_root, "Music/raw.aac");
        std::unique_ptr<LibraryCache> cache(open());
        QVERIFY(cache);
        UpdateResult result = cache->update(walkLibrary(m_root));
        QCOMPARE(result.counts.added, 2);
        QCOMPARE(result.counts.unreadable, 1);
        QCOMPARE(cache->track("Music/not audio.flac")->info.status, ReadStatus::Unreadable);
        QCOMPARE(cache->track("Music/raw.aac")->info.status, ReadStatus::NoReader);
        // Not read again, so not counted again.
        result = cache->update(walkLibrary(m_root));
        QCOMPARE(result.counts.unchanged, 2);
        QCOMPARE(result.counts.unreadable, 0);
    }

    void rowsUnderAFolderThatCannotBeReadAreKept()
    {
        writeFile(m_root, "Music/open/a.mp3");
        writeFile(m_root, "Music/closed/b.mp3");
        writeFile(m_root, "Podcasts/c.mp3");
        std::unique_ptr<LibraryCache> cache(open());
        QVERIFY(cache);
        QCOMPARE(scan(*cache).counts.added, 3);

        // The walk of a scan that could not open `Music/closed`.
        WalkResult walk = walkLibrary(m_root);
        QList<WalkedFile> files;
        for (const WalkedFile &file : walk.files)
            if (!file.path.startsWith("Music/closed/"))
                files.append(file);
        walk.files = files;
        walk.skippedPaths = {"Music/closed"};
        QVERIFY(QFile::remove(QDir(m_root).filePath("Podcasts/c.mp3")));
        walk.files.removeIf([](const WalkedFile &file) { return file.path == "Podcasts/c.mp3"; });

        const UpdateResult result = cache->update(walk, counting());
        QCOMPARE(result.counts.skippedFolders, 1);
        QCOMPARE(result.counts.removed, 1);
        QCOMPARE(result.counts.listed, 1);
        QVERIFY(cache->track("Music/closed/b.mp3").has_value());
        QVERIFY(!cache->track("Podcasts/c.mp3").has_value());
        QVERIFY(cache->track("Music/open/a.mp3").has_value());
    }

    void readerVersionChangedReadsEverythingAgain()
    {
        writeFile(m_root, "Music/a.mp3");
        writeFile(m_root, "Music/b.mp3");
        {
            std::unique_ptr<LibraryCache> cache(open());
            QVERIFY(cache);
            scan(*cache);
        }
        QCOMPARE(m_reads, 2);
        {
            LibraryCache newer(kReaderVersion + 1);
            QVERIFY(newer.openWriter(m_file, m_root));
            QCOMPARE(newer.meta("reader"), QString::number(kReaderVersion));
            const UpdateResult result = scan(newer);
            QCOMPARE(result.counts.updated, 2);
            QCOMPARE(result.counts.added, 0);
            QCOMPARE(m_reads, 4);
            QCOMPARE(newer.meta("reader"), QString::number(kReaderVersion + 1));
            // Done once: the next scan has nothing to read.
            QCOMPARE(scan(newer).counts.unchanged, 2);
            QCOMPARE(m_reads, 4);
        }
    }

    void categoriesFollowTheirTrack()
    {
        writeFile(m_root, "Music/a.mp3");
        writeFile(m_root, "Music/b.mp3");
        std::unique_ptr<LibraryCache> cache(open());
        QVERIFY(cache);
        UpdateHooks hooks = counting();
        hooks.read = [](const QString &) {
            TrackInfo info;
            info.status = ReadStatus::Ok;
            info.grouping = {"Chill", "Night"};
            return info;
        };
        scan(*cache, hooks);
        QCOMPARE(cache->categories("Music/a.mp3"), (QStringList{"Chill", "Night"}));
        QCOMPARE(cache->track("Music/a.mp3")->info.grouping, (QStringList{"Chill", "Night"}));
        QCOMPARE(sql(m_file, "SELECT COUNT(*) FROM tracks WHERE grouping = 'Chill; Night'").toInt(),
                 2);
        QCOMPARE(sql(m_file, "SELECT key FROM categories WHERE name = 'Night' LIMIT 1").toString(),
                 QStringLiteral("night"));

        writeFile(m_root, "Music/a.mp3", "xx");
        hooks.read = [](const QString &) {
            TrackInfo info;
            info.status = ReadStatus::Ok;
            info.grouping = {"Party"};
            return info;
        };
        scan(*cache, hooks);
        QCOMPARE(cache->categories("Music/a.mp3"), (QStringList{"Party"}));
        QCOMPARE(cache->categories("Music/b.mp3"), (QStringList{"Chill", "Night"}));

        QVERIFY(QFile::remove(QDir(m_root).filePath("Music/b.mp3")));
        scan(*cache, hooks);
        QVERIFY(cache->categories("Music/b.mp3").isEmpty());
        QCOMPARE(sql(m_file, "SELECT COUNT(*) FROM categories").toInt(), 1);
    }

    void stoppedWalkChangesNothing()
    {
        writeFile(m_root, "Music/a.mp3");
        std::unique_ptr<LibraryCache> cache(open());
        QVERIFY(cache);
        scan(*cache);
        WalkResult walk;
        walk.rootReadable = true;
        walk.stopped = true;
        const UpdateResult result = cache->update(walk, counting());
        QCOMPARE(result.outcome, UpdateOutcome::Stopped);
        QCOMPARE(result.counts.removed, 0);
        QCOMPARE(cache->trackCount(), 1);
    }

    void stoppedScanKeepsItsBatches()
    {
        const int total = 2 * kScanBatch + 50;
        for (int i = 0; i < total; ++i)
            writeFile(m_root, QStringLiteral("Music/t%1.mp3").arg(i, 4, 10, QLatin1Char('0')));
        std::unique_ptr<LibraryCache> cache(open());
        QVERIFY(cache);

        UpdateHooks hooks = counting();
        int reads = 0;
        hooks.read = [&reads](const QString &) {
            ++reads;
            TrackInfo info;
            info.status = ReadStatus::Ok;
            return info;
        };
        hooks.stop = [&reads] { return reads >= kScanBatch + 10; };
        int lastDone = 0;
        int lastTotal = 0;
        hooks.readProgress = [&](int done, int count) {
            lastDone = done;
            lastTotal = count;
        };
        UpdateResult result = scan(*cache, hooks);
        QCOMPARE(result.outcome, UpdateOutcome::Stopped);
        QCOMPARE(result.counts.added, kScanBatch + 10);
        QCOMPARE(lastDone, kScanBatch + 10);
        QCOMPARE(lastTotal, total);
        QCOMPARE(cache->trackCount(), kScanBatch + 10);
        // The files in path order came first.
        QVERIFY(cache->track("Music/t0000.mp3").has_value());
        QVERIFY(
            !cache->track(QStringLiteral("Music/t%1.mp3").arg(total - 1, 4, 10, QLatin1Char('0')))
                 .has_value());

        // The next scan reads only what is missing.
        reads = 0;
        hooks.stop = {};
        result = scan(*cache, hooks);
        QVERIFY2(result.outcome == UpdateOutcome::Done, qPrintable(cache->lastError()));
        QCOMPARE(result.counts.added, total - (kScanBatch + 10));
        QCOMPARE(result.counts.unchanged, kScanBatch + 10);
        QCOMPARE(reads, total - (kScanBatch + 10));
        QCOMPARE(cache->trackCount(), total);
    }

    void aReaderConnectionSeesTheWriter()
    {
        writeFile(m_root, "Music/a.mp3");
        std::unique_ptr<LibraryCache> writer(open());
        QVERIFY(writer);
        LibraryCache reader;
        QVERIFY(reader.openReader(m_file));
        QCOMPARE(reader.trackCount(), 0);
        scan(*writer);
        QCOMPARE(reader.trackCount(), 1);
        QCOMPARE(reader.tracks().first().path, QStringLiteral("Music/a.mp3"));
        QCOMPARE(reader.meta("root"), m_root);
        // The reader opens nothing that is missing.
        LibraryCache none;
        QVERIFY(!none.openReader(m_dir.filePath("nothing.sqlite")));
        QVERIFY(!none.isOpen());
    }

    void otherRootRebuilds()
    {
        writeFile(m_root, "Music/a.mp3");
        {
            std::unique_ptr<LibraryCache> cache(open());
            QVERIFY(cache);
            scan(*cache);
            QCOMPARE(cache->trackCount(), 1);
        }
        const QString other = m_dir.filePath("other");
        QVERIFY(QDir().mkpath(other));
        LibraryCache cache;
        QVERIFY(cache.openWriter(m_file, other));
        QCOMPARE(cache.notes().size(), 1);
        QCOMPARE(cache.notes().first().level, CacheNote::Level::Info);
        QCOMPARE(cache.notes().first().text, QStringLiteral("cache rebuilt: other root"));
        QCOMPARE(cache.trackCount(), 0);
        QCOMPARE(cache.meta("root"), other);
        QVERIFY(!QFileInfo::exists(m_file + ".bad"));
    }

    void otherSchemaRebuilds()
    {
        {
            std::unique_ptr<LibraryCache> cache(open());
            QVERIFY(cache);
        }
        QCOMPARE(sql(m_file, "UPDATE meta SET value = '7' WHERE key = 'schema'").toString(),
                 QString());
        LibraryCache cache;
        QVERIFY(cache.openWriter(m_file, m_root));
        QCOMPARE(cache.notes().size(), 1);
        QCOMPARE(cache.notes().first().text, QStringLiteral("cache rebuilt: schema 7"));
        QCOMPARE(cache.meta("schema"), QString::number(kLibrarySchema));
        QVERIFY(!QFileInfo::exists(m_file + ".bad"));
    }

    void damagedFilesAreSetAside_data()
    {
        QTest::addColumn<QString>("kind");
        QTest::addColumn<QString>("reason");
        QTest::newRow("not a database") << "garbage" << "cannot read the file";
        QTest::newRow("empty file") << "empty" << "no meta table";
        QTest::newRow("no meta table") << "nometa" << "no meta table";
        QTest::newRow("schema missing") << "noschema" << "schema missing";
        QTest::newRow("schema not a number") << "badschema" << "schema missing";
    }

    void damagedFilesAreSetAside()
    {
        QFETCH(QString, kind);
        QFETCH(QString, reason);
        QDir().mkpath(m_data + "/library");
        const QString bad = m_file + ".bad";
        // An older `.bad` is replaced.
        QFile old(bad);
        QVERIFY(old.open(QIODevice::WriteOnly));
        old.write("old");
        old.close();

        if (kind == "garbage") {
            QFile file(m_file);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(QByteArray(4096, 'z'));
        } else if (kind == "empty") {
            QFile file(m_file);
            QVERIFY(file.open(QIODevice::WriteOnly));
        } else {
            {
                std::unique_ptr<LibraryCache> cache(open());
                QVERIFY(cache);
            }
            if (kind == "nometa")
                sql(m_file, "DROP TABLE meta");
            else if (kind == "noschema")
                sql(m_file, "DELETE FROM meta WHERE key = 'schema'");
            else
                sql(m_file, "UPDATE meta SET value = 'x' WHERE key = 'schema'");
        }
        const qint64 badSize = QFileInfo(m_file).size();

        LibraryCache cache;
        QVERIFY2(cache.openWriter(m_file, m_root), qPrintable(cache.lastError()));
        QCOMPARE(cache.notes().size(), 1);
        QCOMPARE(cache.notes().first().level, CacheNote::Level::Warning);
        QCOMPARE(cache.notes().first().text, "cache set aside: " + reason);
        QVERIFY(QFileInfo::exists(bad));
        QVERIFY(QFileInfo(bad).size() != 3);
        QCOMPARE(cache.meta("schema"), QString::number(kLibrarySchema));
        QCOMPARE(cache.trackCount(), 0);
        Q_UNUSED(badSize);
    }

    void aGoodCacheIsKept()
    {
        writeFile(m_root, "Music/a.mp3");
        {
            std::unique_ptr<LibraryCache> cache(open());
            QVERIFY(cache);
            scan(*cache);
        }
        m_reads = 0;
        std::unique_ptr<LibraryCache> cache(open());
        QVERIFY(cache);
        QVERIFY(cache->notes().isEmpty());
        QCOMPARE(cache->trackCount(), 1);
        QCOMPARE(scan(*cache).counts.unchanged, 1);
        QCOMPARE(m_reads, 0);
        QVERIFY(!QFileInfo::exists(m_file + ".bad"));
    }

    // The `added` times (docs/specs/playlists.md section 6.5).
    void addedTimes()
    {
        const auto at = [](qint64 seconds) {
            return QDateTime::fromSecsSinceEpoch(1600000000 + seconds);
        };
        const QDir root(m_root);
        writeFile(m_root, "Music/a.mp3", "a");
        writeFile(m_root, "Music/b.mp3", "bb");
        setModified(root.filePath("Music/a.mp3"), at(0));
        setModified(root.filePath("Music/b.mp3"), at(10));
        std::unique_ptr<LibraryCache> cache(open());
        QVERIFY(cache);
        const auto added = [&cache](const QString &path) {
            const auto row = cache->track(path);
            return row ? row->added : qint64(-1);
        };

        // A new cache: the modification times.
        scan(*cache);
        QCOMPARE(added("Music/a.mp3"), at(0).toMSecsSinceEpoch());
        QCOMPARE(added("Music/b.mp3"), at(10).toMSecsSinceEpoch());

        // A later file: the time of the scan. A moved file and a changed one keep theirs.
        writeFile(m_root, "Music/c.mp3", "ccc");
        setModified(root.filePath("Music/c.mp3"), at(20));
        QVERIFY(root.mkpath("Music/moved"));
        QVERIFY(QFile::rename(root.filePath("Music/a.mp3"), root.filePath("Music/moved/a.mp3")));
        writeFile(m_root, "Music/b.mp3", "bbbb");
        const qint64 before = QDateTime::currentMSecsSinceEpoch();
        scan(*cache);
        QVERIFY(added("Music/c.mp3") >= before);
        QVERIFY(added("Music/c.mp3") <= QDateTime::currentMSecsSinceEpoch());
        QCOMPARE(added("Music/moved/a.mp3"), at(0).toMSecsSinceEpoch());
        QCOMPARE(added("Music/b.mp3"), at(10).toMSecsSinceEpoch());

        // A tag write reads the row again and keeps it.
        const WalkResult walk = walkLibrary(m_root);
        for (const WalkedFile &file : walk.files)
            QVERIFY(cache->refreshTrack(file, TrackInfo()));
        QCOMPARE(added("Music/b.mp3"), at(10).toMSecsSinceEpoch());

        // Two deleted rows of one size and time: which one moved is not known.
        writeFile(m_root, "Music/d.mp3", "dddddd");
        writeFile(m_root, "Music/e.mp3", "eeeeee");
        setModified(root.filePath("Music/d.mp3"), at(30));
        setModified(root.filePath("Music/e.mp3"), at(30));
        scan(*cache);
        QVERIFY(QFile::remove(root.filePath("Music/d.mp3")));
        QVERIFY(QFile::rename(root.filePath("Music/e.mp3"), root.filePath("Music/f.mp3")));
        const qint64 later = QDateTime::currentMSecsSinceEpoch();
        scan(*cache);
        QVERIFY(added("Music/f.mp3") >= later);
    }
};

QTEST_GUILESS_MAIN(TestLibraryCache)
#include "tst_library_cache.moc"
