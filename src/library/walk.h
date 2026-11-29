// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QtGlobal>
#include <functional>

// The walk over the areas of the library folder (docs/specs/library.md section 3).

namespace tacetos::library {

// Section 1: the four folders of the root that hold audio.
enum class Area {
    Inbox,
    Music,
    Podcasts,
    Audiobooks,
};

// The names kept in the cache (`area` column): inbox, music, podcasts, audiobooks.
QString areaName(Area area);

// The folder name of the area in the root (`To Add`, `Music`, `Podcasts`, `Audiobooks`).
QString areaFolder(Area area);

// Section 3: the extension of a file name in lower case when it is one of the 15 read
// (`mp3` and its 13 sisters, and `m4b`), empty otherwise.
QString trackFormat(const QString &fileName);

// One file found by the walk.
struct WalkedFile
{
    QString path; // relative to the root, with '/', as the file system gave it
    Area area = Area::Music;
    QString format; // the extension in lower case
    qint64 size = 0;
    qint64 modified = 0; // milliseconds since 1970 UTC
};

struct WalkResult
{
    bool rootReadable = false; // the root exists and can be listed
    bool stopped = false;      // the stop was asked: `files` is incomplete
    QList<WalkedFile> files;   // in the order of the path (Q5)
    QStringList skippedPaths;  // folders that could not be opened, relative to the root
    int skippedFolders() const { return static_cast<int>(skippedPaths.size()); }
};

struct WalkHooks
{
    // Asked between entries (every 100): true ends the walk early.
    std::function<bool()> stop;
    // Called with the number of tracks found so far, after each one.
    std::function<void(int)> found;
};

// Section 3: the tracks of the four areas in the order of their relative path, compared as
// Qt strings with no locale. Only reads: nothing is created, written or deleted.
WalkResult walkLibrary(const QString &root, const WalkHooks &hooks = {});

} // namespace tacetos::library
