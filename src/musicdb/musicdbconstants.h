// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QLatin1String>
#include <QString>
#include <QtGlobal>

// The constants of the music database (docs/specs/music-database.md sections 2, 3.2 and 17).

namespace tacetos::musicdb {

// Section 3.1: the number that opens every file.
inline constexpr qint32 DB_MAGIC = 0x54434810;

// Sections 7.1 and 7.2: the longest text or path kept, in bytes of UTF-8.
inline constexpr int DB_TEXT_MAX_BYTES = 520;

// Section 7.1: the text of an empty field, never translated.
inline constexpr QLatin1String DB_UNTAGGED("<Untagged>");

// Section 7.2: the volume prefix of the models with an `ata` storage interface.
inline constexpr QLatin1String DB_VOLUME_PREFIX("/<HDD0>");

// Section 9.2: how far apart two lengths may be for the same track.
inline constexpr qint32 DB_MATCH_LENGTH_MS = 1000;

// Section 6.2: the flags of a master entry.
inline constexpr qint32 DB_FLAG_DELETED = 0x1;
inline constexpr qint32 DB_FLAG_STATS_CHANGED = 0x4;
inline constexpr qint32 DB_FLAG_STATS_MOVED = 0x10;

// Section 2: the names of the files.
inline constexpr QLatin1String DB_MASTER_FILE("database_idx.tcd");
inline constexpr QLatin1String DB_TMP_FILE("database_tmp.tcd");

// Section 3.2: the numbers of the fields.
enum DbField {
    FieldArtist = 0,
    FieldAlbum = 1,
    FieldGenre = 2,
    FieldTitle = 3,
    FieldFileName = 4,
    FieldComposer = 5,
    FieldComment = 6,
    FieldAlbumArtist = 7,
    FieldGrouping = 8,
    FieldYear = 9,
    FieldDisc = 10,
    FieldTrack = 11,
    FieldCanonicalArtist = 12,
    FieldBitrate = 13,
    FieldLength = 14,
    FieldPlayCount = 15,
    FieldRating = 16,
    FieldPlayTime = 17,
    FieldLastPlayed = 18,
    FieldCommitId = 19,
    FieldModified = 20,
    FieldLastElapsed = 21,
    FieldLastOffset = 22,
};

inline constexpr int DB_FIELD_COUNT = 23;
inline constexpr int DB_MASTER_HEADER_BYTES = 24;
inline constexpr int DB_MASTER_ENTRY_BYTES = 96;
inline constexpr int DB_TEXT_HEADER_BYTES = 12;

// Section 2: `database_<n>.tcd` for a text field.
inline QString dbTextFileName(int field)
{
    return QStringLiteral("database_%1.tcd").arg(field);
}

} // namespace tacetos::musicdb
