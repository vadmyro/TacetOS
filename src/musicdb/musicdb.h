// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "musicdbconstants.h"

#include <QByteArray>
#include <QMap>
#include <QString>
#include <QVector>

// The files of the music database, as bytes (docs/specs/music-database.md sections 3 to 6 and
// 9.1). No file is read or written here.

namespace tacetos::musicdb {

// Section 3.2: one track, the 23 fields numbered from 0. A text field (artist, album, genre,
// title, file name, composer, comment, album artist, grouping, canonical artist) lives in
// `texts` as UTF-8 and a number field in `numbers`; the other slots stay empty or 0. The
// statistics are the numbers of the fields 15 to 19, 21 and 22.
struct DbTrack
{
    QByteArray texts[DB_FIELD_COUNT];
    qint32 numbers[DB_FIELD_COUNT] = {};
    qint32 flags = 0; // section 6.2

    // The file name field: the full path as the firmware names it (section 7.2).
    const QByteArray &path() const { return texts[FieldFileName]; }

    bool operator==(const DbTrack &other) const;
    bool operator!=(const DbTrack &other) const { return !(*this == other); }
};

// Section 6.1: the two counters of the master header the app sets.
struct DbHeader
{
    qint32 serial = 0;
    qint32 commitId = 1;

    bool operator==(const DbHeader &other) const
    {
        return serial == other.serial && commitId == other.commitId;
    }
};

// Section 2: file name > bytes. The eleven files of a database.
using DbFiles = QMap<QString, QByteArray>;

// Section 4.3: the order of two texts, negative, 0 or positive. `<Untagged>` comes first, the
// ASCII capitals are small letters, the shorter of two texts that start alike comes first.
int compareDbTexts(const QByteArray &a, const QByteArray &b);

// Sections 3 to 6: the eleven files for these tracks, in the order given. An empty text is
// written as `<Untagged>`; the texts are not cut here (section 7.1 does that).
DbFiles buildDatabase(const QVector<DbTrack> &tracks, const DbHeader &header = DbHeader());

// Section 9.1: a database read back from its files.
struct OldDatabase
{
    DbHeader header;
    QVector<DbTrack> tracks;
};

struct ReadResult
{
    bool ok = false;
    // When not ok: `missing`, `bad-magic`, `dirty`, `too-short` or `bad-position`.
    QString reason;
    OldDatabase database;
};

// Section 9.1: reads the master file and the text files, either byte order. A database that
// is not usable gives `ok` false and the reason.
ReadResult readDatabase(const DbFiles &files);

} // namespace tacetos::musicdb
