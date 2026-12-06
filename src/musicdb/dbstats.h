// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "musicdb.h"

#include <optional>

// The statistics the firmware keeps in its database (docs/specs/music-database.md section 9).

namespace tacetos::musicdb {

struct KeptStatistics
{
    QVector<DbTrack> tracks;
    DbHeader header;
    int kept = 0; // tracks that got the statistics of an old entry
};

// Section 9.2: a path without its volume prefix (`/<HDD0>/Music/a.mp3` and `/Music/a.mp3` are
// the same place).
QByteArray withoutVolumePrefix(const QByteArray &path);

// Sections 9.2 and 9.3: moves the statistics of the old database to the new tracks. Without a
// usable old database (`old` empty) the tracks keep 0 and the header is serial 0, commit id 1.
KeptStatistics keepStatistics(const QVector<DbTrack> &tracks,
                              const std::optional<OldDatabase> &old);

} // namespace tacetos::musicdb
