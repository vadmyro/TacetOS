// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "cache.h"

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

// Finding the track of a playlist entry (docs/specs/playlists.md section 4).

namespace tacetos::playlists {

// The step of section 4 that found the track.
enum class ResolveStep {
    Missing,
    Exact,     // step 2
    End,       // step 3
    Extension, // step 4
};

struct Resolution
{
    ResolveStep step = ResolveStep::Missing;
    QString track; // path from the root as the cache has it; empty when missing

    bool found() const { return step != ResolveStep::Missing; }
};

// The tracks an entry may lead to: those of `music`, `podcasts` and `audiobooks` with the
// status `ok`. Built once, then asked for every entry.
class TrackIndex
{
public:
    TrackIndex() = default;
    explicit TrackIndex(const QList<library::CachedTrack> &tracks);

    qsizetype size() const { return m_tracks.size(); }

private:
    // The tracks under two keys, with the whole names or with the extension left out.
    struct View
    {
        QList<QStringList> parts; // case folded, one list per track
        QHash<QString, QList<qsizetype>> byPath;
        QHash<QString, QList<qsizetype>> byLastTwo;

        void add(const QStringList &folded);
    };

    friend Resolution resolveEntry(const QString &, const QString &, const QString &,
                                   const TrackIndex &);

    QStringList m_tracks;
    View m_whole;
    View m_stems;
};

// `playlistFolder` is the folder of the playlist from the root (`Playlists/Sport`), or the
// absolute folder of the file for an import. `root` is the absolute folder of the library.
Resolution resolveEntry(const QString &text, const QString &playlistFolder, const QString &root,
                        const TrackIndex &index);

} // namespace tacetos::playlists
