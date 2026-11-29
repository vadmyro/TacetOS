// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "settings.h"

#include <QString>
#include <QStringList>

// The entries and the folder skeleton of the library (docs/specs/library.md section 2 and
// `library-rules.md` section 2). The same functions run when a folder is chosen and before
// and after a sort.

namespace tacetos::library {

// The folders of the root that hold audio, in this order: `To Add`, `Music`, `Podcasts`,
// `Audiobooks`.
QStringList areaNames();

// All the entries of the root: the four areas, `Playlists` and `Artists.tsv`.
QStringList entryNames();

struct SkeletonResult
{
    bool ok = true;
    QString error;   // `root-missing`, or what Qt says about the first path that failed
    int created = 0; // folders and files made by this call
};

// Creates the entries when missing, `Artists.tsv` empty. Nothing that exists is changed.
// Nothing at all is created when `root` is not a folder: a missing mount point would
// otherwise be filled on the system disk.
SkeletonResult createEntries(const QString &root);

// The entries, then `To Add/<Genre>/<Language>/` for every pair and `Music/<Genre>/` for
// every genre of `settings`. The names are written as they are (`R&B` stays `R&B`).
SkeletonResult createSkeleton(const QString &root, const LibrarySettings &settings);

} // namespace tacetos::library
