// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "findmatch.h"
#include "journallevel.h"

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

namespace tacetos::playlists {
class PlaylistStore;
}
namespace tacetos::journal {
class Journal;
}

// A playlist of the library from the found entries of a list (docs/specs/import.md 16).
namespace tacetos::import {

struct FindPlaylistResult
{
    bool ok = false;
    // The playlist was changed since it was made: ask, then call again with `replaceChanged`.
    bool needsQuestion = false;
    QString error;
    QString path;   // relative to the root
    QString sha256; // of the bytes written
    int tracks = 0;
};

// The paths of the found entries, in the order of the list.
QStringList foundPaths(const QList<FindResult> &results);

// The name of a playlist for a list (section 16): the refused characters turned into `_`.
QString playlistNameFor(const QString &listName);

// The hash of the bytes of a file of the library (relative path), empty when it is not there.
QString playlistHash(const QString &root, const QString &path);

class FindPlaylist : public QObject
{
    Q_OBJECT

public:
    FindPlaylist(playlists::PlaylistStore *store, const QString &root, QObject *parent = nullptr);

    // "Make a playlist": `Playlists/<name>.m3u8`, a name taken getting ` (2)`.
    FindPlaylistResult make(const QString &listName, const QStringList &tracks);
    // "Update the playlist": `path` and `sha256` are those kept by the list.
    FindPlaylistResult update(const QString &listName, const QString &path, const QString &sha256,
                              const QStringList &tracks, bool replaceChanged = false);

signals:
    void logLine(tacetos::journal::Level level, const QString &text);

private:
    FindPlaylistResult write(const QString &name, const QStringList &tracks);

    playlists::PlaylistStore *m_store;
    QString m_root;
};

void connectToJournal(FindPlaylist *playlist, journal::Journal *journal);

} // namespace tacetos::import
