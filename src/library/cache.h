// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "libraryconstants.h"
#include "tags.h"
#include "walk.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <functional>
#include <optional>

// The cache of the tracks read, in one SQLite file (docs/specs/library.md section 6).

namespace tacetos::library {

// A line for the journal that the opening of the cache wants written (section 6.4). The
// worker turns it into a journal line, so the cache itself knows nothing of the journal.
struct CacheNote
{
    enum class Level { Info, Warning };
    Level level = Level::Info;
    QString text;
};

// Sections 3 and 6.3: what a scan did.
struct ScanCounts
{
    int listed = 0;
    int added = 0;
    int updated = 0;
    int removed = 0;
    int unchanged = 0;
    int unreadable = 0; // tracks read in this scan with the status `unreadable`
    int skippedFolders = 0;
};

enum class UpdateOutcome {
    Done,
    Stopped,
    Failed, // a SQL error: `error` is `cache`
};

struct UpdateResult
{
    UpdateOutcome outcome = UpdateOutcome::Done;
    QString error;
    ScanCounts counts;
};

struct UpdateHooks
{
    // Asked before each file is read: true ends the update, keeping what was committed.
    std::function<bool()> stop;
    // Reads one file, by its absolute path. `readTrack` when empty.
    std::function<TrackInfo(const QString &)> read;
    // Called after each file read, with the number read and the number to read.
    std::function<void(int, int)> readProgress;
};

// A row of the `tracks` table, with its categories.
struct CachedTrack
{
    QString path; // relative to the root, with '/'
    QString area; // inbox, music, podcasts, audiobooks
    QString format;
    TrackInfo info; // `grouping` split back into categories
    // When a scan first saw the file, in milliseconds since 1970 UTC (playlists.md 6.5).
    qint64 added = 0;
};

// One connection to the cache. A writer is made by the worker, a reader by a screen: each
// thread opens its own object. Not copyable.
class LibraryCache
{
public:
    // `readerVersion` is the version of the tag reader written to `meta.reader` (section 6.3).
    explicit LibraryCache(int readerVersion = kReaderVersion);
    ~LibraryCache();
    LibraryCache(const LibraryCache &) = delete;
    LibraryCache &operator=(const LibraryCache &) = delete;

    // Section 6.4: opens for writing with the checks of the table, and creates the schema.
    // The folder of the file is created when missing. False with `lastError()` otherwise.
    bool openWriter(const QString &filePath, const QString &root);

    // Section 6.1: opens read-only a cache a writer has made. No check and no repair.
    bool openReader(const QString &filePath);

    bool isOpen() const { return m_open; }
    QString lastError() const { return m_error; }

    // The journal lines of the last `openWriter`, in order.
    QList<CacheNote> notes() const { return m_notes; }

    // Section 6.3: brings the rows up to date with a walk. A walk that was stopped changes
    // nothing: the deletions only follow a complete walk.
    UpdateResult update(const WalkResult &walk, const UpdateHooks &hooks = {});

    // Section 5.3: puts the row of one track back after its tags were written (the same job
    // reads the file again). The row is replaced whole, with its categories, but keeps its
    // `added` time; a track that had no row gets the time of now.
    bool refreshTrack(const WalkedFile &file, const TrackInfo &info);

    // Reads for the screens.
    QString meta(const QString &key) const;
    int trackCount() const;
    // The rows of these areas (`inbox`, `music`, `podcasts`, `audiobooks`).
    int trackCount(const QStringList &areas) const;
    QList<CachedTrack> tracks(const QString &area = {}) const;
    std::optional<CachedTrack> track(const QString &path) const;
    QStringList categories(const QString &path) const;

private:
    bool connect(const QString &filePath, bool readOnly);
    void disconnect();
    bool createSchema();
    bool writeTrack(const WalkedFile &file, const TrackInfo &info, qint64 added);
    bool deleteTracks(const QStringList &paths);

    QString m_connection;
    QString m_root;
    QString m_error;
    QList<CacheNote> m_notes;
    int m_readerVersion;
    bool m_open = false;
};

} // namespace tacetos::library
