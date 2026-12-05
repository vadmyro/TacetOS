// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <QtGlobal>

// The playlists the sync sends (docs/specs/playlists.md section 7).
namespace tacetos::playlists {

// One playlist of the library with its tracks.
struct PlaylistToSend
{
    QString path;       // path from the root, with '/' (`Playlists/Sport/Run.m3u8`)
    QStringList tracks; // paths from the root, in order; empty for a missing entry
};

struct CollectResult
{
    bool ok = true;
    QString error;
    QList<PlaylistToSend> playlists;
};

// Reads the playlist folder of `root`, finds the tracks of the plain playlists and works out
// those of the smart ones with the cache. A smart file that cannot be used gives no
// playlist. The cache is opened only when there is at least one playlist.
CollectResult collectPlaylists(const QString &root, const QString &cacheFile);

// Section 7.2: the file name (with `.m3u8`) of each playlist, in the order given. `taken` are
// the names directly in `Playlists/` of the iPod that the app did not write.
QStringList ipodPlaylistNames(const QStringList &libraryPaths, const QStringList &taken);

// One iPod playlist and what was left out of it.
struct IpodPlaylist
{
    QString name; // file name in `Playlists/` of the iPod
    QByteArray bytes;
    int missing = 0;
    int notSent = 0;
    int tooLong = 0;

    int leftOut() const { return missing + notSent + tooLong; }
};

// Section 7.3, pure. `ipodPaths` gives, for each track the sync sends, its path from the
// root of the iPod; a track that is not in it is not sent.
QList<IpodPlaylist> buildIpodPlaylists(const QList<PlaylistToSend> &playlists,
                                       const QHash<QString, QString> &ipodPaths,
                                       const QStringList &taken);

struct StagedPlaylist
{
    QString name; // as in IpodPlaylist
    QString file; // the staged file to read
    qint64 size = 0;
    qint64 modified = 0; // milliseconds since 1970 UTC
};

struct StageResult
{
    bool ok = true;
    QString error;
    QList<StagedPlaylist> files; // in the order of the playlists
};

// Section 7.4 step 2: a file is written only when its bytes differ, and the files that are no
// longer built are removed.
StageResult stagePlaylists(const QString &folder, const QList<IpodPlaylist> &playlists);

} // namespace tacetos::playlists
