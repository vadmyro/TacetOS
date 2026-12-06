// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QtGlobal>

// The two sides of a sync, read from the disk (docs/specs/sync.md sections 3.1 and 3.2).

namespace tacetos::sync {

// One file or folder. `path` is relative to the root of the library or of the volume,
// with '/', starting with the area (`Music/Rap/01 Title.mp3`).
struct SyncEntry
{
    QString path;
    bool isFolder = false;
    qint64 size = 0;     // files only, in bytes
    qint64 modified = 0; // files only, milliseconds since 1970 UTC
    // Library side (section 3.3): the file to read. Empty on the iPod side.
    QString sourcePath;
    // iPod side: the path as it is on the disk, only when it is not `path`, that is when
    // a `<name>.tacetos-case` is on it (section 4.6, the entry is listed under `<name>`).
    QString realPath;
    // iPod side: a playlist directly in `Playlists/` that the app wrote (it has the mark,
    // playlists.md section 7.4).
    bool appMade = false;
    // Library side, a file to convert (section 17.4). `path` and `size` are then those of the
    // copy, `libraryPath` the name in the library. All empty for a file sent as it is.
    QString convertKey;
    QString libraryPath;
    bool sizeKnown = true; // false: `size` is an estimate
    bool convertClash = false;
    bool noConverter = false;

    bool operator==(const SyncEntry &other) const;
};

// One side. The entries are in the order of the paths.
struct SyncListing
{
    // The root could be read. A library that cannot be read is never mirrored.
    bool readable = true;
    QList<SyncEntry> entries;
    // Library side: symbolic links and folders that could not be read (skipped, section 4.5).
    // iPod side: `unreadable` only; a mirror removes nothing in or above those folders.
    QStringList links;
    QStringList unreadable;
};

// Order of the paths (library-rules Q5): the code points, which is the byte order of UTF-8.
int comparePaths(const QString &a, const QString &b);
inline bool pathLess(const QString &a, const QString &b)
{
    return comparePaths(a, b) < 0;
}

// Section 3.1: the four areas of the library, in the order of their paths. The four area
// folders are always entries, so that the iPod gets them even when they are empty.
SyncListing listLibrary(const QString &root);

// Section 3.2: the four area folders of the volume, found without regard to letter case.
// Only the names at the root are listed; no file or folder of the root outside the areas is
// opened. Nothing is left out.
SyncListing listIpod(const QString &mountPoint);

// The last component of a relative path.
QString entryName(const QString &path);
// The part before the last component, empty for an area.
QString parentPath(const QString &path);

} // namespace tacetos::sync
