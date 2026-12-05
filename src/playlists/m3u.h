// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

// Plain playlist files (docs/specs/playlists.md sections 3 and 7.3).

namespace tacetos::playlists {

// One line kept from a file: a comment, or an entry that names a file.
struct PlaylistLine
{
    bool comment = false;
    QString text;
};

struct PlaylistFile
{
    QList<PlaylistLine> lines; // in the order of the file, empty lines left out

    QStringList entries() const;
    QStringList comments() const;
};

// Section 3.1: never fails, any content gives a list, maybe empty. Nothing is resolved.
PlaylistFile readPlaylistFile(const QByteArray &bytes);

// One entry of a playlist of the library, ready to be written.
struct LibraryEntry
{
    QString track; // path of the track from the root, with '/'; empty when missing
    QString text;  // the line as it was read, written back when the entry is missing
};

// Section 3.2: the bytes of a playlist of the library. `playlistFolder` is the folder of
// the file from the root, with '/' (`Playlists/Sport`).
QByteArray writeLibraryPlaylist(const QList<LibraryEntry> &entries, const QString &playlistFolder);

// Section 7.3: the bytes of an iPod playlist. `paths` are paths from the root of the volume;
// each is written absolute. What is left out is decided by the caller.
QByteArray writeIpodPlaylist(const QStringList &paths);

// Section 7.4 step 1: true when the first or the second line of `head`, the first bytes of
// a file, is exactly the mark.
bool hasAppMark(const QByteArray &head);

} // namespace tacetos::playlists
