// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "trackplace.h"

#include "walk.h"

#include <QStringList>

namespace tacetos::library {

TrackPlace placeOfTrack(const QString &path, const LibrarySettings &settings)
{
    TrackPlace place;
    const QStringList parts = path.split(QLatin1Char('/'));
    // `Music/<Genre>/<file>` at least, and a language needs a folder of its own.
    if (parts.size() < 3 || parts.at(0) != areaFolder(Area::Music))
        return place;
    if (!settings.genres.contains(parts.at(1)))
        return place;
    place.genre = parts.at(1);
    if (parts.size() >= 4 && settings.languages.contains(parts.at(2)))
        place.language = parts.at(2);
    return place;
}

} // namespace tacetos::library
