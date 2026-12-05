// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "forsync.h"

#include "m3u.h"
#include "playlistconstants.h"
#include "resolve.h"
#include "smart.h"
#include "store.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QSaveFile>
#include <QSet>
#include <algorithm>
#include <cache.h>
#include <numeric>
#include <settings.h>

namespace tacetos::playlists {
namespace {

constexpr QLatin1String kExtension(".m3u8");
// A longer name, in UTF-8, is staged under its hash: the computer may refuse it.
constexpr qsizetype kStagedNameMax = 200;

QString flatName(const QString &libraryPath)
{
    QString name = libraryPath.section(QLatin1Char('/'), 1);
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot > name.lastIndexOf(QLatin1Char('/')))
        name.truncate(dot);
    name.replace(QLatin1Char('/'), QLatin1String(" - "));

    static const QString refused = QStringLiteral("\"*:<>?\\|");
    for (QChar &c : name) {
        if (c.unicode() < 0x20 || c.unicode() == 0x7f || refused.contains(c))
            c = QLatin1Char('_');
    }
    const auto trimEnd = [&name] {
        while (name.endsWith(QLatin1Char(' ')) || name.endsWith(QLatin1Char('.')))
            name.chop(1);
    };
    trimEnd();
    if (name.size() > kIpodPlaylistNameMax) {
        qsizetype cut = kIpodPlaylistNameMax;
        if (name.at(cut - 1).isHighSurrogate())
            --cut;
        name.truncate(cut);
        trimEnd();
    }
    return name.isEmpty() ? QStringLiteral("Playlist") : name;
}

// The order of the paths of the sync: by code point.
bool codePointLess(const QString &a, const QString &b)
{
    const QList<uint> left = a.toUcs4();
    const QList<uint> right = b.toUcs4();
    return std::lexicographical_compare(left.begin(), left.end(), right.begin(), right.end());
}

QString stagedFileName(const QString &name)
{
    if (name.toUtf8().size() <= kStagedNameMax)
        return name;
    return QString::fromLatin1(
               QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha1).toHex()) +
           kExtension;
}

} // namespace

CollectResult collectPlaylists(const QString &root, const QString &cacheFile)
{
    CollectResult result;
    const QFileInfo folder(QDir(root).filePath(kPlaylistFolder));
    if (folder.isDir() && !folder.isReadable())
        return {false, QStringLiteral("the playlist folder cannot be read"), {}};

    PlaylistStore store(root);
    store.read();
    const QList<PlaylistInfo> infos = store.playlists();
    if (infos.isEmpty())
        return result;

    // Without the cache every entry would count as missing and empty the iPod playlists.
    library::LibraryCache cache;
    if (!cache.openReader(cacheFile))
        return {false, cache.lastError(), {}};
    const QList<library::CachedTrack> tracks = cache.tracks();
    const TrackIndex index(tracks);
    const library::LibrarySettings settings = library::LibrarySettings::load(root).settings;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();

    for (const PlaylistInfo &info : infos) {
        PlaylistToSend playlist{info.path, {}};
        if (info.smart) {
            const SmartParseResult parsed = loadSmart(QDir(root).filePath(info.path));
            if (!parsed.ok())
                continue;
            const auto chosen = evaluate(parsed.definition, tracks, settings, now);
            for (const library::CachedTrack &track : chosen)
                playlist.tracks.append(track.path);
        } else {
            LoadedPlaylist loaded;
            if (!store.load(info.path, index, &loaded))
                return {false, QStringLiteral("a playlist file cannot be read"), {}};
            for (const LibraryEntry &entry : std::as_const(loaded.entries))
                playlist.tracks.append(entry.track);
        }
        result.playlists.append(playlist);
    }
    return result;
}

QStringList ipodPlaylistNames(const QStringList &libraryPaths, const QStringList &taken)
{
    QSet<QString> used;
    for (const QString &name : taken)
        used.insert(name.toCaseFolded());

    QList<qsizetype> order(libraryPaths.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](qsizetype a, qsizetype b) {
        return codePointLess(libraryPaths.at(a), libraryPaths.at(b));
    });

    QStringList names(libraryPaths.size());
    for (const qsizetype i : std::as_const(order)) {
        const QString base = flatName(libraryPaths.at(i));
        QString name = base + kExtension;
        for (int n = 2; used.contains(name.toCaseFolded()); ++n)
            name = base + QStringLiteral(" (%1)").arg(n) + kExtension;
        used.insert(name.toCaseFolded());
        names[i] = name;
    }
    return names;
}

QList<IpodPlaylist> buildIpodPlaylists(const QList<PlaylistToSend> &playlists,
                                       const QHash<QString, QString> &ipodPaths,
                                       const QStringList &taken)
{
    QStringList libraryPaths;
    for (const PlaylistToSend &playlist : playlists)
        libraryPaths.append(playlist.path);
    const QStringList names = ipodPlaylistNames(libraryPaths, taken);

    QList<IpodPlaylist> built;
    for (qsizetype i = 0; i < playlists.size(); ++i) {
        IpodPlaylist out;
        out.name = names.at(i);
        QStringList lines;
        for (const QString &track : playlists.at(i).tracks) {
            if (track.isEmpty()) {
                ++out.missing;
                continue;
            }
            const auto sent = ipodPaths.constFind(track);
            if (sent == ipodPaths.constEnd())
                ++out.notSent;
            else if (sent->toUtf8().size() + 1 > kIpodPathMax) // the leading '/'
                ++out.tooLong;
            else
                lines.append(*sent);
        }
        out.bytes = writeIpodPlaylist(lines);
        built.append(out);
    }
    return built;
}

StageResult stagePlaylists(const QString &folder, const QList<IpodPlaylist> &playlists)
{
    // The preview and a run may stage at the same time, each from its own thread.
    static QMutex mutex;
    const QMutexLocker lock(&mutex);

    StageResult result;
    const auto failed = [](const QString &error) { return StageResult{false, error, {}}; };
    if (!QDir().mkpath(folder))
        return failed(QStringLiteral("the staging folder cannot be made"));
    const QDir dir(folder);

    QSet<QString> wanted;
    for (const IpodPlaylist &playlist : playlists)
        wanted.insert(stagedFileName(playlist.name));
    // Removed first: a name that only changes its letter case may be the same file.
    const QStringList present = dir.entryList(QDir::Files | QDir::Hidden, QDir::NoSort);
    for (const QString &name : present) {
        if (!wanted.contains(name) && !QFile::remove(dir.filePath(name)))
            return failed(QStringLiteral("an old staged file cannot be removed"));
    }

    for (const IpodPlaylist &playlist : playlists) {
        const QString path = dir.filePath(stagedFileName(playlist.name));
        QFile old(path);
        const bool same = old.open(QIODevice::ReadOnly) && old.readAll() == playlist.bytes;
        old.close();
        if (!same) {
            QSaveFile file(path);
            if (!file.open(QIODevice::WriteOnly) ||
                file.write(playlist.bytes) != playlist.bytes.size() || !file.commit())
                return failed(file.errorString());
        }
        const QFileInfo info(path);
        result.files.append(
            {playlist.name, path, info.size(), info.lastModified().toMSecsSinceEpoch()});
    }
    return result;
}

} // namespace tacetos::playlists
