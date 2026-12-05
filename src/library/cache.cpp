// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "cache.h"

#include "libraryconstants.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <algorithm>
#include <atomic>

namespace tacetos::library {

namespace {

std::atomic<int> g_connectionCounter{0};

const QStringList &schemaStatements()
{
    static const QStringList statements = {
        QStringLiteral("CREATE TABLE meta (key TEXT PRIMARY KEY, value TEXT NOT NULL)"),
        QStringLiteral("CREATE TABLE tracks ("
                       "path TEXT PRIMARY KEY, area TEXT NOT NULL, format TEXT NOT NULL, "
                       "size INTEGER NOT NULL, modified INTEGER NOT NULL, status TEXT NOT NULL, "
                       "title TEXT NOT NULL, artist TEXT NOT NULL, album_artist TEXT NOT NULL, "
                       "album TEXT NOT NULL, track TEXT NOT NULL, disc TEXT NOT NULL, "
                       "year INTEGER NOT NULL, genre TEXT NOT NULL, composer TEXT NOT NULL, "
                       "grouping TEXT NOT NULL, duration_ms INTEGER NOT NULL, "
                       "bitrate_kbps INTEGER NOT NULL, sample_rate INTEGER NOT NULL, "
                       "channels INTEGER NOT NULL, art TEXT NOT NULL, "
                       "added INTEGER NOT NULL)"),
        QStringLiteral("CREATE INDEX tracks_area ON tracks(area)"),
        QStringLiteral("CREATE TABLE categories ("
                       "path TEXT NOT NULL, name TEXT NOT NULL, key TEXT NOT NULL, "
                       "PRIMARY KEY (path, key))"),
        QStringLiteral("CREATE INDEX categories_key ON categories(key)"),
    };
    return statements;
}

ReadStatus statusFromName(const QString &name)
{
    if (name == QLatin1String("ok"))
        return ReadStatus::Ok;
    if (name == QLatin1String("no-reader"))
        return ReadStatus::NoReader;
    return ReadStatus::Unreadable;
}

ArtKind artFromName(const QString &name)
{
    if (name == QLatin1String("jpeg"))
        return ArtKind::Jpeg;
    if (name == QLatin1String("png"))
        return ArtKind::Png;
    return ArtKind::None;
}

// SQLite gets an empty string, never NULL, for an empty text (the columns are NOT NULL).
QString text(const QString &value)
{
    return value.isNull() ? QStringLiteral("") : value;
}

QString joinGrouping(const QStringList &categories)
{
    return categories.join(kGroupingSeparator);
}

QStringList splitGrouping(const QString &text)
{
    return text.isEmpty() ? QStringList() : text.split(kGroupingSeparator);
}

void removeWithSidecars(const QString &filePath)
{
    QFile::remove(filePath);
    QFile::remove(filePath + QStringLiteral("-wal"));
    QFile::remove(filePath + QStringLiteral("-shm"));
}

const QString kTrackColumns = QStringLiteral(
    "path, area, format, size, modified, status, title, artist, album_artist, album, track, "
    "disc, year, genre, composer, grouping, duration_ms, bitrate_kbps, sample_rate, channels, "
    "art, added");

CachedTrack trackFromRow(const QSqlQuery &query)
{
    CachedTrack row;
    row.path = query.value(0).toString();
    row.area = query.value(1).toString();
    row.format = query.value(2).toString();
    TrackInfo &info = row.info;
    info.size = query.value(3).toLongLong();
    info.modified = query.value(4).toLongLong();
    info.status = statusFromName(query.value(5).toString());
    info.title = query.value(6).toString();
    info.artist = query.value(7).toString();
    info.albumArtist = query.value(8).toString();
    info.album = query.value(9).toString();
    info.track = query.value(10).toString();
    info.disc = query.value(11).toString();
    info.year = query.value(12).toInt();
    info.genre = query.value(13).toString();
    info.composer = query.value(14).toString();
    info.grouping = splitGrouping(query.value(15).toString());
    info.durationMs = query.value(16).toLongLong();
    info.bitrateKbps = query.value(17).toInt();
    info.sampleRate = query.value(18).toInt();
    info.channels = query.value(19).toInt();
    info.art = artFromName(query.value(20).toString());
    row.added = query.value(21).toLongLong();
    return row;
}

} // namespace

LibraryCache::LibraryCache(int readerVersion)
    : m_connection(QStringLiteral("tacetos-library-cache-%1").arg(++g_connectionCounter)),
      m_readerVersion(readerVersion)
{
}

LibraryCache::~LibraryCache()
{
    disconnect();
}

bool LibraryCache::connect(const QString &filePath, bool readOnly)
{
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connection);
    db.setDatabaseName(filePath);
    if (readOnly)
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
    if (!db.open()) {
        m_error = db.lastError().text();
        db = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_connection);
        return false;
    }
    return true;
}

void LibraryCache::disconnect()
{
    m_open = false;
    if (!QSqlDatabase::contains(m_connection))
        return;
    {
        QSqlDatabase db = QSqlDatabase::database(m_connection, false);
        if (db.isOpen())
            db.close();
    }
    QSqlDatabase::removeDatabase(m_connection);
}

bool LibraryCache::createSchema()
{
    QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    if (!db.transaction()) {
        m_error = db.lastError().text();
        return false;
    }
    bool ok = true;
    {
        QSqlQuery query(db);
        for (const QString &statement : schemaStatements())
            ok = ok && query.exec(statement);
        const QList<QPair<QString, QString>> meta = {
            {QStringLiteral("schema"), QString::number(kLibrarySchema)},
            {QStringLiteral("reader"), QString::number(m_readerVersion)},
            {QStringLiteral("root"), m_root},
        };
        for (const auto &entry : meta) {
            query.prepare(QStringLiteral("INSERT INTO meta (key, value) VALUES (?, ?)"));
            query.addBindValue(entry.first);
            query.addBindValue(entry.second);
            ok = ok && query.exec();
        }
        if (!ok)
            m_error = query.lastError().text();
    }
    if (!ok) {
        db.rollback();
        return false;
    }
    if (!db.commit()) {
        m_error = db.lastError().text();
        return false;
    }
    QSqlQuery pragma(db);
    pragma.exec(QStringLiteral("PRAGMA user_version = %1").arg(kLibrarySchema));
    return true;
}

bool LibraryCache::openWriter(const QString &filePath, const QString &root)
{
    disconnect();
    m_notes.clear();
    m_error.clear();
    m_root = root;

    if (!QDir().mkpath(QFileInfo(filePath).absolutePath())) {
        m_error = QStringLiteral("cannot create the folder of the cache");
        return false;
    }

    bool create = true;
    if (QFileInfo::exists(filePath)) {
        // What is wrong with the file, if anything: `badReason` for a file that is set aside,
        // `rebuild` for one that is only replaced.
        QString badReason;
        QString rebuild;
        if (!connect(filePath, false)) {
            badReason = QStringLiteral("cannot open the file");
        } else {
            // The handle is dropped before the connection is.
            {
                QSqlDatabase db = QSqlDatabase::database(m_connection, false);
                QString schemaText;
                QString rootText;
                bool hasRoot = false;
                {
                    QSqlQuery query(db);
                    if (!query.exec(QStringLiteral("PRAGMA quick_check")) || !query.next()) {
                        badReason = QStringLiteral("cannot read the file");
                    } else if (query.value(0).toString() != QLatin1String("ok")) {
                        badReason = QStringLiteral("integrity check failed");
                    } else if (!query.exec(QStringLiteral(
                                   "SELECT name FROM sqlite_master WHERE type='table' AND "
                                   "name='meta'")) ||
                               !query.next()) {
                        badReason = QStringLiteral("no meta table");
                    } else {
                        query.exec(QStringLiteral("SELECT value FROM meta WHERE key='schema'"));
                        bool numeric = false;
                        if (query.next()) {
                            schemaText = query.value(0).toString();
                            schemaText.toInt(&numeric);
                        }
                        if (!numeric) {
                            badReason = QStringLiteral("schema missing");
                        } else {
                            query.exec(QStringLiteral("SELECT value FROM meta WHERE key='root'"));
                            if (query.next()) {
                                hasRoot = true;
                                rootText = query.value(0).toString();
                            }
                        }
                    }
                }
                if (badReason.isEmpty()) {
                    if (!hasRoot || rootText != root)
                        rebuild = QStringLiteral("other root");
                    else if (schemaText.toInt() != kLibrarySchema)
                        rebuild = QStringLiteral("schema %1").arg(schemaText.toInt());
                }
            }
            if (!badReason.isEmpty() || !rebuild.isEmpty())
                disconnect();
            else
                create = false;
        }

        if (!badReason.isEmpty()) {
            const QString bad = filePath + QStringLiteral(".bad");
            QFile::remove(bad);
            if (!QFile::rename(filePath, bad))
                QFile::remove(filePath);
            removeWithSidecars(filePath);
            m_notes.append(
                {CacheNote::Level::Warning, QStringLiteral("cache set aside: %1").arg(badReason)});
        } else if (!rebuild.isEmpty()) {
            removeWithSidecars(filePath);
            m_notes.append(
                {CacheNote::Level::Info, QStringLiteral("cache rebuilt: %1").arg(rebuild)});
        }
    }

    if (!QSqlDatabase::contains(m_connection) && !connect(filePath, false))
        return false;
    {
        QSqlDatabase db = QSqlDatabase::database(m_connection, false);
        QSqlQuery pragma(db);
        pragma.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
        pragma.exec(QStringLiteral("PRAGMA synchronous=NORMAL"));
    }
    if (create && !createSchema()) {
        disconnect();
        return false;
    }
    m_open = true;
    return true;
}

bool LibraryCache::openReader(const QString &filePath)
{
    disconnect();
    m_notes.clear();
    m_error.clear();
    if (!QFileInfo::exists(filePath)) {
        m_error = QStringLiteral("no cache file");
        return false;
    }
    if (!connect(filePath, true))
        return false;
    m_open = true;
    return true;
}

QString LibraryCache::meta(const QString &key) const
{
    if (!m_open)
        return {};
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral("SELECT value FROM meta WHERE key = ?"));
    query.addBindValue(key);
    if (query.exec() && query.next())
        return query.value(0).toString();
    return {};
}

int LibraryCache::trackCount() const
{
    if (!m_open)
        return 0;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    if (query.exec(QStringLiteral("SELECT COUNT(*) FROM tracks")) && query.next())
        return query.value(0).toInt();
    return 0;
}

int LibraryCache::trackCount(const QStringList &areas) const
{
    if (!m_open || areas.isEmpty())
        return 0;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    const QString marks = QStringList(areas.size(), QStringLiteral("?")).join(QLatin1Char(','));
    query.prepare(QStringLiteral("SELECT COUNT(*) FROM tracks WHERE area IN (%1)").arg(marks));
    for (const QString &area : areas)
        query.addBindValue(area);
    if (query.exec() && query.next())
        return query.value(0).toInt();
    return 0;
}

QList<CachedTrack> LibraryCache::tracks(const QString &area) const
{
    QList<CachedTrack> rows;
    if (!m_open)
        return rows;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    QString sql = QStringLiteral("SELECT %1 FROM tracks").arg(kTrackColumns);
    if (!area.isEmpty())
        sql += QStringLiteral(" WHERE area = ?");
    query.prepare(sql);
    if (!area.isEmpty())
        query.addBindValue(area);
    if (!query.exec())
        return rows;
    while (query.next())
        rows.append(trackFromRow(query));
    std::sort(rows.begin(), rows.end(),
              [](const CachedTrack &a, const CachedTrack &b) { return a.path < b.path; });
    return rows;
}

std::optional<CachedTrack> LibraryCache::track(const QString &path) const
{
    if (!m_open)
        return std::nullopt;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral("SELECT %1 FROM tracks WHERE path = ?").arg(kTrackColumns));
    query.addBindValue(path);
    if (query.exec() && query.next())
        return trackFromRow(query);
    return std::nullopt;
}

QStringList LibraryCache::categories(const QString &path) const
{
    QStringList names;
    if (!m_open)
        return names;
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(QStringLiteral("SELECT name FROM categories WHERE path = ? ORDER BY key"));
    query.addBindValue(path);
    if (query.exec())
        while (query.next())
            names.append(query.value(0).toString());
    return names;
}

bool LibraryCache::writeTrack(const WalkedFile &file, const TrackInfo &info, qint64 added)
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare(
        QStringLiteral("INSERT OR REPLACE INTO tracks (%1) VALUES (%2)")
            .arg(kTrackColumns, QStringList(22, QStringLiteral("?")).join(QLatin1Char(','))));
    query.addBindValue(file.path);
    query.addBindValue(areaName(file.area));
    query.addBindValue(file.format);
    query.addBindValue(file.size);
    query.addBindValue(file.modified);
    query.addBindValue(statusName(info.status));
    query.addBindValue(text(info.title));
    query.addBindValue(text(info.artist));
    query.addBindValue(text(info.albumArtist));
    query.addBindValue(text(info.album));
    query.addBindValue(text(info.track));
    query.addBindValue(text(info.disc));
    query.addBindValue(info.year);
    query.addBindValue(text(info.genre));
    query.addBindValue(text(info.composer));
    query.addBindValue(text(joinGrouping(info.grouping)));
    query.addBindValue(info.durationMs);
    query.addBindValue(info.bitrateKbps);
    query.addBindValue(info.sampleRate);
    query.addBindValue(info.channels);
    query.addBindValue(artName(info.art));
    query.addBindValue(added);
    if (!query.exec()) {
        m_error = query.lastError().text();
        return false;
    }
    query.prepare(QStringLiteral("DELETE FROM categories WHERE path = ?"));
    query.addBindValue(file.path);
    if (!query.exec()) {
        m_error = query.lastError().text();
        return false;
    }
    for (const QString &name : info.grouping) {
        query.prepare(
            QStringLiteral("INSERT OR IGNORE INTO categories (path, name, key) VALUES (?, ?, ?)"));
        query.addBindValue(file.path);
        query.addBindValue(name);
        query.addBindValue(name.toCaseFolded());
        if (!query.exec()) {
            m_error = query.lastError().text();
            return false;
        }
    }
    return true;
}

bool LibraryCache::refreshTrack(const WalkedFile &file, const TrackInfo &info)
{
    if (!m_open)
        return false;
    const std::optional<CachedTrack> before = track(file.path);
    return writeTrack(file, info, before ? before->added : QDateTime::currentMSecsSinceEpoch());
}

bool LibraryCache::deleteTracks(const QStringList &paths)
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    for (const QString &path : paths) {
        for (const char *table : {"tracks", "categories"}) {
            query.prepare(
                QStringLiteral("DELETE FROM %1 WHERE path = ?").arg(QLatin1String(table)));
            query.addBindValue(path);
            if (!query.exec()) {
                m_error = query.lastError().text();
                return false;
            }
        }
    }
    return true;
}

UpdateResult LibraryCache::update(const WalkResult &walk, const UpdateHooks &hooks)
{
    // The `added` time of the files first seen by this scan (playlists.md section 6.5).
    const qint64 startedAt = QDateTime::currentMSecsSinceEpoch();
    UpdateResult result;
    ScanCounts &counts = result.counts;
    counts.listed = static_cast<int>(walk.files.size());
    counts.skippedFolders = walk.skippedFolders();

    const auto fail = [&result, this](const QString &) {
        if (m_error.isEmpty())
            m_error = QSqlDatabase::database(m_connection, false).lastError().text();
        result.outcome = UpdateOutcome::Failed;
        result.error = QStringLiteral("cache");
        return result;
    };
    if (!m_open)
        return fail({});
    if (walk.stopped) {
        result.outcome = UpdateOutcome::Stopped;
        return result;
    }

    QSqlDatabase db = QSqlDatabase::database(m_connection, false);

    struct Known
    {
        qint64 size;
        qint64 modified;
        qint64 added;
    };
    QHash<QString, Known> known;
    {
        QSqlQuery query(db);
        if (!query.exec(QStringLiteral("SELECT path, size, modified, added FROM tracks")))
            return fail({});
        while (query.next())
            known.insert(query.value(0).toString(),
                         {query.value(1).toLongLong(), query.value(2).toLongLong(),
                          query.value(3).toLongLong()});
    }
    const bool readerChanged = meta(QStringLiteral("reader")) != QString::number(m_readerVersion);

    QSet<QString> listed;
    QList<WalkedFile> toRead;
    for (const WalkedFile &file : walk.files) {
        listed.insert(file.path);
        const auto it = known.constFind(file.path);
        if (it == known.constEnd()) {
            toRead.append(file);
            ++counts.added;
        } else if (readerChanged || it->size != file.size || it->modified != file.modified) {
            toRead.append(file);
            ++counts.updated;
        } else {
            ++counts.unchanged;
        }
    }

    QStringList gone;
    for (auto it = known.constBegin(); it != known.constEnd(); ++it) {
        if (listed.contains(it.key()))
            continue;
        bool underSkipped = false;
        for (const QString &skipped : walk.skippedPaths) {
            if (it.key().startsWith(skipped + QLatin1Char('/'))) {
                underSkipped = true;
                break;
            }
        }
        if (!underSkipped)
            gone.append(it.key());
    }
    // The `added` times of the deleted rows, by size and modification time: a new row that
    // matches only one of them is that file, moved.
    QMultiHash<QPair<qint64, qint64>, qint64> goneAdded;
    for (const QString &path : std::as_const(gone)) {
        const Known row = known.value(path);
        goneAdded.insert({row.size, row.modified}, row.added);
    }
    const auto addedOf = [&](const WalkedFile &file) {
        const auto it = known.constFind(file.path);
        if (it != known.constEnd())
            return it->added;
        // A new or rebuilt cache: the library exists already.
        if (known.isEmpty())
            return file.modified;
        const QList<qint64> moved = goneAdded.values({file.size, file.modified});
        return moved.size() == 1 ? moved.first() : startedAt;
    };
    if (!gone.isEmpty()) {
        if (!db.transaction())
            return fail({});
        if (!deleteTracks(gone)) {
            db.rollback();
            return fail({});
        }
        if (!db.commit())
            return fail({});
        counts.removed = static_cast<int>(gone.size());
    }

    // The counts of `added` and `updated` become those of what was really read when the
    // update is stopped.
    const int total = static_cast<int>(toRead.size());
    const auto readFile =
        hooks.read ? hooks.read : [](const QString &path) { return readTrack(path); };
    int done = 0;
    int added = 0;
    int updated = 0;
    bool inBatch = false;
    bool stopped = false;
    for (const WalkedFile &file : toRead) {
        if (hooks.stop && hooks.stop()) {
            stopped = true;
            break;
        }
        if (!inBatch) {
            if (!db.transaction())
                return fail({});
            inBatch = true;
        }
        const TrackInfo info = readFile(QDir(m_root).filePath(file.path));
        if (!writeTrack(file, info, addedOf(file))) {
            db.rollback();
            return fail({});
        }
        ++done;
        if (info.status == ReadStatus::Unreadable)
            ++counts.unreadable;
        if (known.contains(file.path))
            ++updated;
        else
            ++added;
        if (done % kScanBatch == 0) {
            if (!db.commit())
                return fail({});
            inBatch = false;
        }
        if (hooks.readProgress)
            hooks.readProgress(done, total);
    }
    if (inBatch && !db.commit())
        return fail({});

    if (stopped) {
        counts.added = added;
        counts.updated = updated;
        counts.unchanged = counts.listed - added - updated;
        result.outcome = UpdateOutcome::Stopped;
        return result;
    }
    if (readerChanged) {
        QSqlQuery query(db);
        query.prepare(
            QStringLiteral("INSERT OR REPLACE INTO meta (key, value) VALUES ('reader', ?)"));
        query.addBindValue(QString::number(m_readerVersion));
        if (!query.exec())
            return fail({});
    }
    return result;
}

} // namespace tacetos::library
