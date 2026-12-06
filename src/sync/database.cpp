// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "database.h"

#include "cache.h"
#include "dbstats.h"
#include "dbtracks.h"
#include "syncconstants.h"
#include "tags.h"
#include "walk.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <algorithm>
#include <memory>
#include <optional>

namespace tacetos::sync {

namespace {

using musicdb::DbFiles;
using musicdb::DbTrack;

qint64 roundUp(qint64 size, qint64 cluster)
{
    return (size + cluster - 1) / cluster * cluster;
}

QString partName(const QString &name)
{
    return QString(kPartPrefix) + name + QString(kPartSuffix);
}

bool isArea(const QString &path)
{
    const QString first = path.section(QLatin1Char('/'), 0, 0).toLower();
    return first == QLatin1String("music") || first == QLatin1String("podcasts") ||
           first == QLatin1String("audiobooks");
}

// Section 8: the folders that hold a marker file, and the state of a folder.
class IgnoreMarks
{
public:
    explicit IgnoreMarks(const SyncListing &ipod)
    {
        for (const SyncEntry &entry : ipod.entries) {
            if (entry.isFolder)
                continue;
            const QString name = entryName(entry.path).toLower();
            if (name == QLatin1String("database.ignore"))
                m_ignore.insert(parentPath(entry.path).toLower());
            else if (name == QLatin1String("database.unignore"))
                m_unignore.insert(parentPath(entry.path).toLower());
        }
    }

    bool ignored(const QString &folder)
    {
        const QString key = folder.toLower();
        const auto known = m_state.constFind(key);
        if (known != m_state.constEnd())
            return known.value();
        bool state = false;
        if (m_ignore.contains(key))
            state = true;
        else if (m_unignore.contains(key))
            state = false;
        else if (!key.isEmpty())
            state = ignored(parentPath(folder));
        m_state.insert(key, state);
        return state;
    }

private:
    QSet<QString> m_ignore;
    QSet<QString> m_unignore;
    QHash<QString, bool> m_state;
};

struct ReadFile
{
    bool ok = true;
    bool exists = false;
    QByteArray bytes;
    QString error;
};

ReadFile readWhole(const QString &path)
{
    ReadFile read;
    QFile file(path);
    if (!file.exists())
        return read;
    read.exists = true;
    if (!file.open(QIODevice::ReadOnly)) {
        read.ok = false;
        read.error = file.errorString();
        return read;
    }
    read.bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        read.ok = false;
        read.error = file.errorString();
    }
    return read;
}

QStringList databaseFileNames()
{
    return musicdb::buildDatabase({}).keys();
}

} // namespace

bool DatabaseSettings::operator==(const DatabaseSettings &other) const
{
    return firmwareFolder == other.firmwareFolder && modelKnown == other.modelKnown &&
           volumePrefix == other.volumePrefix && cacheFile == other.cacheFile;
}

QString databaseStateName(DatabaseState state)
{
    switch (state) {
    case DatabaseState::Skipped:
        return QStringLiteral("skipped");
    case DatabaseState::Written:
        return QStringLiteral("written");
    case DatabaseState::Unchanged:
        return QStringLiteral("unchanged");
    case DatabaseState::Failed:
        return QStringLiteral("failed");
    }
    return {};
}

DatabaseBuild buildForIpod(const SyncListing &library, const SyncListing &ipod,
                           const QString &mountPoint, const QString &libraryRoot,
                           const DatabaseSettings &settings)
{
    DatabaseBuild build;
    const QString folder = settings.firmwareFolder.isEmpty()
                               ? QString()
                               : QDir(mountPoint).filePath(settings.firmwareFolder);
    if (folder.isEmpty() || !QFileInfo(folder).isDir()) {
        build.result.reason = QStringLiteral("no-firmware-folder");
        return build;
    }
    if (!settings.modelKnown) {
        build.result.reason = QStringLiteral("model-unknown");
        return build;
    }

    // Section 11.3 step 1: the eleven files as they are, and the old database.
    const QStringList names = databaseFileNames();
    DbFiles current;
    for (const QString &name : names) {
        const ReadFile read = readWhole(QDir(folder).filePath(name));
        if (!read.ok) {
            build.result.state = DatabaseState::Failed;
            build.result.reason = QStringLiteral("read-failed ") + read.error;
            return build;
        }
        if (read.exists) {
            current.insert(name, read.bytes);
            build.oldBytes += read.bytes.size();
        }
    }
    build.current = current;
    const musicdb::ReadResult old = musicdb::readDatabase(current);
    if (!old.ok)
        build.oldReason = old.reason;

    // Section 8: the library files by their name on the iPod.
    QHash<QString, const SyncEntry *> fromLibrary;
    for (const SyncEntry &entry : library.entries) {
        if (!entry.isFolder)
            fromLibrary.insert(entry.path.toLower(), &entry);
    }
    QHash<QByteArray, const DbTrack *> oldByPath;
    if (old.ok) {
        for (const DbTrack &track : old.database.tracks)
            oldByPath.insert(musicdb::withoutVolumePrefix(track.path()), &track);
    }
    std::unique_ptr<library::LibraryCache> cache;
    if (!settings.cacheFile.isEmpty() && QFileInfo::exists(settings.cacheFile)) {
        cache = std::make_unique<library::LibraryCache>();
        if (!cache->openReader(settings.cacheFile))
            cache.reset();
    }

    QList<const SyncEntry *> files;
    for (const SyncEntry &entry : ipod.entries) {
        if (!entry.isFolder && isArea(entry.path))
            files.append(&entry);
    }
    std::stable_sort(files.begin(), files.end(), [](const SyncEntry *a, const SyncEntry *b) {
        return pathLess(a->path, b->path);
    });

    const QString prefix = settings.volumePrefix ? QString(musicdb::DB_VOLUME_PREFIX) : QString();
    IgnoreMarks marks(ipod);
    QVector<DbTrack> tracks;
    for (const SyncEntry *file : std::as_const(files)) {
        const QString name = entryName(file->path);
        const QString format = library::trackFormat(name);
        if (name.startsWith(QLatin1Char('.')) || format.isEmpty())
            continue;
        if (marks.ignored(parentPath(file->path))) {
            ++build.ignored;
            continue;
        }
        if ((prefix + QLatin1Char('/') + file->path).toUtf8().size() > musicdb::DB_TEXT_MAX_BYTES) {
            ++build.longPath;
            continue;
        }
        const QString onIpod =
            QDir(mountPoint).filePath(file->realPath.isEmpty() ? file->path : file->realPath);
        const QDateTime modified = QDateTime::fromMSecsSinceEpoch(file->modified, QTimeZone::UTC);

        library::TrackInfo info;
        int *counter = &build.result.fromLibrary;
        bool cached = false;
        const SyncEntry *source = fromLibrary.value(file->path.toLower(), nullptr);
        if (source && source->convertKey.isEmpty() && source->size == file->size) {
            // 1. Sent from the library as it is.
            const QString relative = QDir(libraryRoot).relativeFilePath(source->sourcePath);
            if (cache) {
                const auto row = cache->track(relative);
                if (row && row->info.size == source->size &&
                    row->info.modified == source->modified) {
                    info = row->info;
                    cached = true;
                }
            }
            if (!cached)
                info = library::readTrack(source->sourcePath);
        } else if (source && !source->convertKey.isEmpty()) {
            // 2. Converted: the copy in the cache, else the file on the iPod.
            if (!source->sourcePath.isEmpty() && QFileInfo::exists(source->sourcePath))
                info = library::readTrack(source->sourcePath);
            else
                info = library::readTrack(onIpod);
        } else {
            // 3. Any other file: the old database, else the file.
            const auto found = oldByPath.constFind(
                musicdb::withoutVolumePrefix((prefix + QLatin1Char('/') + file->path).toUtf8()));
            if (found != oldByPath.constEnd() &&
                found.value()->numbers[musicdb::FieldModified] == musicdb::fatTime(modified)) {
                DbTrack track = *found.value();
                track.texts[musicdb::FieldFileName] =
                    (prefix + QLatin1Char('/') + file->path).toUtf8();
                track.flags = 0;
                tracks.append(track);
                ++build.result.fromOld;
                continue;
            }
            info = library::readTrack(onIpod);
            counter = &build.result.readOnIpod;
        }
        if (info.status == library::ReadStatus::Unreadable) {
            ++build.unreadable;
            continue;
        }
        ++*counter;
        const std::optional<DbTrack> track =
            musicdb::dbTrackFrom(info, file->path, prefix, format, file->size, modified);
        if (!track) {
            ++build.longPath;
            continue;
        }
        tracks.append(*track);
    }

    std::optional<musicdb::OldDatabase> oldDatabase;
    if (old.ok)
        oldDatabase = old.database;
    const musicdb::KeptStatistics kept = musicdb::keepStatistics(tracks, oldDatabase);
    build.files = musicdb::buildDatabase(kept.tracks, kept.header);
    if (old.ok) {
        // Section 11.2: every new database has a larger commit id in its header, and gives
        // the tracks that match no statistics that id. A track the old database already
        // holds is not new: with the old header and the old commit ids, the files that come
        // out are the same ones when nothing else differs, and they stay as they are.
        QVector<DbTrack> same = kept.tracks;
        for (DbTrack &track : same) {
            const auto found = oldByPath.constFind(musicdb::withoutVolumePrefix(track.path()));
            if (found != oldByPath.constEnd())
                track.numbers[musicdb::FieldCommitId] =
                    found.value()->numbers[musicdb::FieldCommitId];
        }
        const DbFiles unchanged = musicdb::buildDatabase(same, old.database.header);
        if (unchanged == build.current)
            build.files = unchanged;
    }
    build.built = true;
    build.result.tracks = static_cast<int>(kept.tracks.size());
    build.result.statisticsKept = kept.kept;
    build.result.leftOut = build.unreadable + build.longPath + build.ignored;
    for (const QByteArray &bytes : std::as_const(build.files))
        build.result.bytes += bytes.size();
    for (const QString &name : names) {
        if (build.current.value(name) != build.files.value(name) || !build.current.contains(name))
            build.changed = true;
    }
    build.result.state = build.changed ? DatabaseState::Written : DatabaseState::Unchanged;
    return build;
}

bool databaseNeedsUpdate(const DatabaseBuild &build)
{
    return build.built && build.changed;
}

DatabaseResult writeDatabase(const DatabaseBuild &build, const QString &mountPoint,
                             const QString &firmwareFolder, qint64 freeBytes, qint64 clusterSize,
                             const DatabaseWriteHooks &hooks)
{
    DatabaseResult result = build.result;
    const qint64 cluster = clusterSize > 0 ? clusterSize : kClusterDefault;
    const QDir folder(QDir(mountPoint).filePath(firmwareFolder));

    // Section 11.3 step 3.
    qint64 needed = 0;
    for (const QByteArray &bytes : build.files)
        needed += roundUp(bytes.size(), cluster);
    for (const QByteArray &bytes : build.current)
        needed -= roundUp(bytes.size(), cluster);
    const qint64 total = needed + kSpaceMargin;
    if (total > freeBytes) {
        result.state = DatabaseState::Failed;
        result.reason = QStringLiteral("no-space %1").arg(total - freeBytes);
        return result;
    }

    const auto fail = [&result](const QString &step, const QString &error) {
        result.state = DatabaseState::Failed;
        result.reason = QStringLiteral("write-failed %1, %2").arg(step, error);
        return result;
    };

    // Section 11.3 step 1: the part files a cut left.
    const QStringList leftovers = folder.entryList(
        {QStringLiteral(".database_*") + QString(kPartSuffix)}, QDir::Files | QDir::Hidden);
    for (const QString &name : leftovers)
        QFile::remove(folder.filePath(name));

    // Section 11.4 steps 1 and 2.
    const QString master = folder.filePath(musicdb::DB_MASTER_FILE);
    if (QFileInfo::exists(master) && !QFile::remove(master))
        return fail(QStringLiteral("remove"), QStringLiteral("cannot remove the master file"));
    const QString tmp = folder.filePath(musicdb::DB_TMP_FILE);
    if (QFileInfo::exists(tmp) && !QFile::remove(tmp))
        return fail(QStringLiteral("remove"), QStringLiteral("cannot remove the temporary file"));

    // Steps 3 and 4: the ten text files, then the master file.
    QStringList order;
    for (auto it = build.files.constBegin(); it != build.files.constEnd(); ++it) {
        if (it.key() != QLatin1String(musicdb::DB_MASTER_FILE))
            order.append(it.key());
    }
    order.append(QString(musicdb::DB_MASTER_FILE));
    for (const QString &name : std::as_const(order)) {
        const QString target = folder.filePath(name);
        const QString partPath = folder.filePath(partName(name));
        const QString injected = hooks.failWrite ? hooks.failWrite() : QString();
        if (!injected.isEmpty())
            return fail(QStringLiteral("write"), injected);
        QFile part(partPath);
        if (!part.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return fail(QStringLiteral("write"), part.errorString());
        const QByteArray &bytes = build.files[name];
        const bool written = part.write(bytes) == bytes.size() && part.flush();
        const QString error = part.errorString();
        part.close();
        if (!written) {
            QFile::remove(partPath);
            return fail(QStringLiteral("write"), error);
        }
        if (QFileInfo::exists(target) && !QFile::remove(target)) {
            QFile::remove(partPath);
            return fail(QStringLiteral("remove"), QStringLiteral("cannot remove the old file"));
        }
        if (!QFile::rename(partPath, target)) {
            QFile::remove(partPath);
            return fail(QStringLiteral("rename"), QStringLiteral("cannot rename"));
        }
        if (QFileInfo(target).size() != bytes.size())
            return fail(QStringLiteral("size"), QStringLiteral("the size is not the expected one"));
    }
    result.state = DatabaseState::Written;
    result.reason.clear();
    return result;
}

QList<DatabaseLine> databaseLogLines(const DatabaseBuild &build, const DatabaseResult &result)
{
    QList<DatabaseLine> lines;
    if (result.state == DatabaseState::Skipped) {
        lines.append({false, QStringLiteral("database skipped: ") + result.reason});
        return lines;
    }
    if (!build.oldReason.isEmpty())
        lines.append({build.oldReason != QLatin1String("missing"),
                      QStringLiteral("old database: ") + build.oldReason});
    if (build.built) {
        if (build.result.leftOut > 0) {
            QStringList parts;
            if (build.unreadable > 0)
                parts.append(QStringLiteral("%1 unreadable").arg(build.unreadable));
            if (build.longPath > 0)
                parts.append(QStringLiteral("%1 long-path").arg(build.longPath));
            if (build.ignored > 0)
                parts.append(QStringLiteral("%1 ignored").arg(build.ignored));
            lines.append(
                {true, QStringLiteral("database left out: ") + parts.join(QLatin1String(", "))});
        }
    }
    if (result.state == DatabaseState::Failed) {
        lines.append({true, QStringLiteral("database failed: ") + result.reason});
        return lines;
    }
    lines.append({false, QStringLiteral("database: %1 tracks, %2 from the library, %3 read on the "
                                        "iPod, %4 from the old database, %5 left out, statistics "
                                        "kept for %6, %7 bytes, %8")
                             .arg(build.result.tracks)
                             .arg(build.result.fromLibrary)
                             .arg(build.result.readOnIpod)
                             .arg(build.result.fromOld)
                             .arg(build.result.leftOut)
                             .arg(build.result.statisticsKept)
                             .arg(build.result.bytes)
                             .arg(databaseStateName(result.state))});
    return lines;
}

} // namespace tacetos::sync
