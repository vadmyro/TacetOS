// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "listing.h"

#include <QList>
#include <QString>
#include <QtGlobal>

// What a sync would do (docs/specs/sync.md sections 4, 5 and 7.3). Pure: nothing here reads
// or writes a file.

namespace tacetos::sync {

// Section 4.5.
enum class SkipReason {
    TooBig,
    BadName,
    NameClash,
    TypeClash,
    Link,
    Unreadable,
    ConvertClash,
    NoConverter,
};

// `too-big`, `bad-name`, `name-clash`, `type-clash`, `link`, `unreadable`, `convert-clash`,
// `no-converter`.
QString skipReasonName(SkipReason reason);

// A file to send. `path` is the name it gets on the iPod, after the renames of the plan.
struct PlannedFile
{
    QString path;
    QString sourcePath;
    qint64 size = 0;
    qint64 modified = 0;
    // Replaces only: the file that is there, as it is once the renames are done (it keeps
    // the letter case of its own name), and its size.
    QString oldPath;
    qint64 oldSize = 0;
    qint64 oldModified = 0;
    // A converted copy (section 17.4): its key, empty for a file sent as it is, and the name
    // of the original in the library.
    QString key;
    QString libraryPath;
    bool cached = false;    // the copy is in the cache: nothing to convert
    bool estimated = false; // `size` is an estimate

    bool operator==(const PlannedFile &other) const;
};

// Section 4.4. `from` is the path on the iPod when the rename is done, that is with the
// parents already renamed (and with the `.tacetos-case` of an entry cut in the middle).
struct PlannedRename
{
    QString from;
    QString newName;

    bool operator==(const PlannedRename &other) const;
};

struct PlannedRemoval
{
    QString path; // as it is on the iPod now (the removals come before the renames)
    bool isFolder = false;
    qint64 size = 0; // files only
    int files = 0;   // folders only: the files it holds
    bool operator==(const PlannedRemoval &other) const;
};

struct PlannedLeftover
{
    QString path;
    qint64 size = 0;
    bool operator==(const PlannedLeftover &other) const;
};

struct PlannedSkip
{
    QString path;
    SkipReason reason = SkipReason::TooBig;
    bool operator==(const PlannedSkip &other) const;
};

// Tracks left out of one iPod playlist (playlists.md section 7.3).
struct PlaylistLeftOut
{
    QString name; // the iPod name
    int missing = 0;
    int notSent = 0;
    int tooLong = 0;
    bool operator==(const PlaylistLeftOut &other) const;
};

struct SyncPlan
{
    QList<PlannedFile> copies;
    QList<PlannedFile> replaces;
    QList<PlannedRename> renames;
    QStringList folders;            // to create, parents first
    QList<PlannedRemoval> removals; // files, then folders deepest first
    QList<PlannedLeftover> leftovers;
    QList<PlannedSkip> skipped;
    int same = 0;
    QStringList sameKeys; // the converted copies found the same (section 17.6)
    // The playlists (playlists.md section 7). `playlistsError` is set when they could not be
    // staged: the plan is then refused and holds nothing else.
    QString playlistsError;
    int playlists = 0; // the iPod playlists of this run
    QList<PlaylistLeftOut> playlistsLeftOut;
    qint64 bytesToSend = 0;
    int ipodUnreadable = 0; // iPod folders that could not be read (nothing below is removed)
    // The item `database` (music-database.md section 11.1): the plan has nothing else to do, but
    // the database on the iPod is not the one the files give.
    bool database = false;

    bool operator==(const SyncPlan &other) const;
    bool operator!=(const SyncPlan &other) const { return !(*this == other); }
    // Nothing to write at all, the database included.
    bool isEmpty() const;
    int skippedCount(SkipReason reason) const;
    int removedFiles() const;
    int toConvert() const; // the files to send whose copy is not in the cache
    bool hasEstimate() const;
};

// Section 4.2: the same time, with the slack and the whole hours.
bool sameTime(qint64 a, qint64 b);

// Section 4: `library` and `ipod` are the two sides, `mirror` the choice of section 7.2.
SyncPlan planSync(const SyncListing &library, const SyncListing &ipod, bool mirror);

// Where the playlists of a sync come from. With an empty `stagingFolder` none is built.
struct PlaylistSources
{
    QString libraryRoot;
    QString cacheFile;
    QString stagingFolder;
};

// Builds and stages the iPod playlists, adds them to the library side, then plans.
SyncPlan planWithPlaylists(const SyncListing &library, const SyncListing &ipod, bool mirror,
                           const PlaylistSources &sources);

// The journal line of the playlists, empty when there is nothing to say.
QString playlistsLogText(const SyncPlan &plan);

// Section 5.
struct SpaceCheck
{
    qint64 needed = 0; // can be negative when the removals free more than the copies take
    qint64 peak = 0;
    qint64 margin = 0;
    qint64 free = 0;
    bool fits = false;
    qint64 missing = 0; // 0 when it fits
};

SpaceCheck checkSpace(const SyncPlan &plan, qint64 freeBytes, qint64 clusterSize);

// Section 7.3: the removals of both plans are the same ones (what was shown is what goes).
bool sameRemovals(const SyncPlan &a, const SyncPlan &b);

// Section 13: the journal lines of a plan. No name of a file or a folder, only counts.
QString planLogText(const SyncPlan &plan, bool mirror);
// The journal line of the conversion, empty when no source of the plan is converted.
QString convertLogText(const SyncPlan &plan);
// The warning about the skipped entries, empty when nothing was skipped.
QString skippedLogText(const SyncPlan &plan);

} // namespace tacetos::sync
