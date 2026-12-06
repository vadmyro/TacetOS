// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "cache.h"
#include "listreader.h"

#include <QList>
#include <QSet>
#include <QString>
#include <functional>

namespace tacetos::library {
class ArtistTable;
}

// Finding a track of a list in the library (docs/specs/import.md section 13). Pure: nothing
// is read from a file here.
namespace tacetos::import {

enum class FindState {
    Found,
    ToCheck,
    Missing,
};

// Section 13.4, the reason shown for a track to check.
enum class FindReason {
    None,
    OtherDuration, // `other-duration`
    OtherVersion,  // `other-version`
    NoArtist,      // `no-artist`
};

QString findReasonName(FindReason reason);

// The title key of section 13.2: empty when the title is signs only. `version` (when given)
// gets the version words of the title, sorted and joined with a space; `guests` the guest
// parts of the title (without `feat.`).
QString titleKey(const QString &title, QString *version = nullptr, QStringList *guests = nullptr);

// Section 13.3. `split` is false for the names of an Exportify list (the names are single
// artists already). `table` (may be null) keeps a name of the artist table whole at the comma.
QSet<QString> artistKeys(const QStringList &names, bool split, const library::ArtistTable *table);

// Steps 1 and 4 of 13.2 on any text (an album).
QString plainKey(const QString &text);

struct FindResult
{
    FindState state = FindState::Missing;
    FindReason reason = FindReason::None;
    QString path;               // the track found, or the one to check (relative to the root)
    QString trackTitle;         // for `other-version`
    qint64 trackDurationMs = 0; // for `other-duration`
};

struct FindOptions
{
    // The names of the entries are single artists (Exportify).
    bool exactNames = false;
    const library::ArtistTable *table = nullptr;
    // Called after each entry with the number done; false stops the work (the result is
    // then cut short).
    std::function<bool(int)> progress;
};

// One result per entry, in the order of the entries. Only the tracks with the status `ok`
// are looked at.
QList<FindResult> findTracks(const QList<ListEntry> &entries,
                             const QList<library::CachedTrack> &tracks,
                             const FindOptions &options = {});

} // namespace tacetos::import
