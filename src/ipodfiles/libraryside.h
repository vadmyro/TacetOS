// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "operation.h"

#include <artisttable.h>
#include <cache.h>
#include <filechange.h>
#include <listing.h>
#include <location.h>
#include <settings.h>

// The same change in the library (docs/specs/ipod-files.md sections 7.1 to 7.5). Pure: it
// reads only what it is given and writes nothing.

namespace tacetos::ipodfiles {

// What `planLibrarySide` is given.
struct LibrarySideInput
{
    // Sync is offered for this iPod (`sync.md` section 2.1, conditions 2 and 3).
    bool syncOffered = true;
    library::LibraryState state = library::LibraryState::Ready;
    QString mountPoint;
    sync::SyncListing listing; // `listLibrary`
    library::LibrarySettings::LoadResult settings;
    library::ArtistTable table;
    QList<library::CachedTrack> tracks;
    // `Library.json` and `Artists.tsv` as they were read for `settings` and `table`.
    std::optional<library::FileStamp> settingsStamp;
    std::optional<library::FileStamp> artistsStamp;
};

struct LibrarySide
{
    // `kind` is `None` when there is no library button. The stamps are for the caller to set.
    library::LibraryFileChange change;
    // Section 7.6: `exists`, `convert-name` or `broken-settings`, with the entry it is about.
    QString refusal;
    QString name;
    // The write is in a mirrored area of an iPod that is synced: a question is asked.
    bool asks = false;
    bool unavailable = false;     // the music folder cannot be found
    bool leavesAreas = false;     // a move out: the next sync copies the files again
    bool tableNotChanged = false; // section 7.5
    int counterparts = 0;         // entries of the operation the library has

    bool offered() const { return change.kind != library::LibraryFileChange::Kind::None; }
};

// Section 7.2: the library path of the counterpart of an iPod entry, empty when none.
QString counterpart(const QString &ipodPath, const sync::SyncListing &listing);

// The line of the journal, domain `files` (section 11), empty when there is no library side.
QString librarySideLogText(const LibrarySide &side);

// `check` is the one of `operation`, and it is `ok`.
LibrarySide planLibrarySide(const FilesOperation &operation, const OperationCheck &check,
                            const LibrarySideInput &input);

} // namespace tacetos::ipodfiles
