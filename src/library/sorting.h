// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "artisttable.h"
#include "cache.h"
#include "settings.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <functional>
#include <optional>

// The sort of the inbox (docs/specs/library-rules.md sections 2, 6.1, 8, 10 and 11, with
// the choices of D66): a plan that only reads, then the moves, the cover art and the
// cleanup of the inbox.

namespace tacetos::library {

// Section 6.3 with Q15: why a file cannot be placed.
enum class UnsortedReason {
    NoArtist,     // no album artist and no artist: nothing to look up
    NotInTable,   // no line of the artist table fits
    InvalidPlace, // a line fits, but its place is not `Genre/Language` of the lists
};

// `no-artist`, `not-in-table`, `invalid-place`.
QString unsortedReasonName(UnsortedReason reason);

// A file of the inbox with its destination. Both paths are relative to the root, with `/`.
struct SortMove
{
    QString from;
    QString to;
    bool audiobook = false; // an `m4b`, which goes to `Audiobooks/` (Q19)
};

// A file that stays in the inbox because no place is known for it.
struct SortLeft
{
    QString path;
    UnsortedReason reason = UnsortedReason::NoArtist;
};

// A file that stays in the inbox because its destination is taken (section 8, Q9).
struct SortDuplicate
{
    QString path;
    QString existing; // the path it would have had, as the file that holds it is written
};

struct SortPlan
{
    QList<SortMove> moves;
    QList<SortLeft> unsorted;
    QList<SortDuplicate> duplicates;
};

// The plan for the tracks of the inbox (the rows of the cache with the area `inbox`), met in
// the order of their path (Q5). Only reads: the folders on the disk give the letter case to
// reuse (Q8) and the names that are taken (Q9), and what the plan adds counts too, so two
// files of one run that fit the same destination give one move and one duplicate.
SortPlan planSort(const QString &root, const QList<CachedTrack> &inbox,
                  const LibrarySettings &settings, const ArtistTable &table);

// Section 11: what a sort did.
struct SortReport
{
    // The sort did not start: `settings` (`Library.json` cannot be used, `problem` says why),
    // `root-missing`, or `skeleton` (the folders could not be made).
    QString refusal;
    QString problem;

    int sorted = 0;
    int unsorted = 0;
    int duplicates = 0;
    int failed = 0; // moves that could not be made: the file stays where it was
    int coversCopied = 0;
    int picturesRemoved = 0;
    int foldersRemoved = 0;
    qint64 elapsedMs = 0;

    QList<SortLeft> unsortedFiles;
    QList<SortDuplicate> duplicateFiles;
    QStringList failedFiles;

    bool refused() const { return !refusal.isEmpty(); }
};

struct SortHooks
{
    // Lines for the journal, in order: `level` is `info` or `warning`. Never a file name.
    std::function<void(bool warning, const QString &text)> log;
    // Reads one file (absolute path) when the cache is brought up to date. `readTrack` when
    // empty. For the tests.
    std::function<TrackInfo(const QString &)> read;
};

// The whole sort of `root`, in the worker thread with its cache: the skeleton, the cache
// brought up to date, the plan, the moves, the cover art, the cleanup of the inbox and the
// skeleton again. The caller asks for the scan that follows (reason `own`). A broken
// `Library.json` or a root that is not a folder refuses the sort and changes nothing.
//
// With `only` (screens section 8.3), the plan is made for the inbox tracks whose path is in
// the list, those only: the rest of the inbox is not touched by the moves. The cover art, the
// cleanup of the inbox and the skeleton are the same.
SortReport runSort(const QString &root, LibraryCache &cache, const SortHooks &hooks = {},
                   const std::optional<QStringList> &only = std::nullopt);

} // namespace tacetos::library
