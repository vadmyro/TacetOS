// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "artisttable.h"
#include "cache.h"
#include "settings.h"
#include "sorting.h"

#include <QList>
#include <QString>
#include <QStringList>

// Placing again (docs/specs/library-screens.md section 9): the tracks already in `Music/`
// (and the `m4b` of `Audiobooks/`) go where the rules put them now, after a tag edit or a
// change of the artist table.

namespace tacetos::library {

// A track that stays where it is, with the reason. The only reason today is `no-place`: the
// table gives no valid place and the track has none today.
struct PlacingStay
{
    QString path;
    QString reason;
};

struct PlacingPlan
{
    QList<SortMove> moves;
    QList<PlacingStay> stayed;
    QList<SortDuplicate> duplicates;
};

// Section 9. The tracks that are not `Music/` or an `m4b` of `Audiobooks/`, or whose status is
// not `ok`, are left out of the plan. A track whose new path is its path is left out too (it
// is not counted). The tracks are met in the order of their path. Only reads, but for the
// listing of folders.
PlacingPlan planPlacing(const QString &root, const QList<CachedTrack> &tracks,
                        const LibrarySettings &settings, const ArtistTable &table);

struct PlacingReport
{
    // The placing did not start: `settings` (`Library.json` cannot be used, `problem` says
    // why), `root-missing`, `skeleton` or `cache`.
    QString refusal;
    QString problem;

    QList<SortMove> moved;
    QList<PlacingStay> stayed;
    QList<SortDuplicate> duplicates;
    QStringList failedFiles; // moves that could not be made: the file stays where it was
    int coversCopied = 0;
    int foldersRemoved = 0;
    qint64 elapsedMs = 0;

    bool refused() const { return !refusal.isEmpty(); }
};

// The placing of the tracks of `paths` (paths relative to the root; the others are not
// looked at, and an empty list places nothing), in the worker thread with its cache: the
// skeleton, the cache brought up to date, the plan, the moves, the cover art, the empty
// folders and the skeleton again. The caller asks for the scan that follows (reason `own`).
// A broken `Library.json` or a root that is not a folder refuses it and changes nothing.
PlacingReport runPlacing(const QString &root, LibraryCache &cache, const QStringList &paths,
                         const SortHooks &hooks = {});

} // namespace tacetos::library
