// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "library/tags.h"
#include "musicdb.h"

#include <QDateTime>
#include <QTimeZone>
#include <optional>

// The values of a database track (docs/specs/music-database.md section 7).

namespace tacetos::musicdb {

// Section 7.3: the leading number of a text: spaces and tabs, an optional sign, then the ASCII
// digits; no digit gives 0.
qint32 leadingNumber(const QString &text);

// Section 7.1: a text cut to at most DB_TEXT_MAX_BYTES bytes of UTF-8, at the end of a whole
// character.
QByteArray cutText(const QByteArray &utf8);

// Section 7.4: the time of the file on the iPod as the firmware keeps it: the local date and
// time in `zone`, the seconds rounded down to even, counted as UTC seconds since 1970.
qint32 fatTime(const QDateTime &modified, const QTimeZone &zone = QTimeZone::systemTimeZone());

// Section 7: a database track from a track record. `relativePath` is the path of the file on
// the iPod, `format` its extension in lower case, `size` its size in bytes on the iPod and
// `modified` its time there. `volumePrefix` is empty, or DB_VOLUME_PREFIX (section 7.2).
// Nothing when the path is longer than DB_TEXT_MAX_BYTES (`long-path`).
std::optional<DbTrack> dbTrackFrom(const library::TrackInfo &info, const QString &relativePath,
                                   const QString &volumePrefix, const QString &format, qint64 size,
                                   const QDateTime &modified,
                                   const QTimeZone &zone = QTimeZone::systemTimeZone());

} // namespace tacetos::musicdb
