// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "settings.h"

#include <QString>

namespace tacetos::library {

// The place of a track (docs/specs/library-screens.md section 1): both names exactly as in the
// lists of the settings, the genre only, or nothing.
struct TrackPlace
{
    QString genre;
    QString language;
};

// A track under `Music/<Genre>/<Language>/` has that genre and that language; one under
// `Music/<Genre>/` whose next folder is not a language has the genre only; any other track has
// no place. `path` is relative to the root.
TrackPlace placeOfTrack(const QString &path, const LibrarySettings &settings);

} // namespace tacetos::library
