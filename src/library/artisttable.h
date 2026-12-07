// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

// The artist table, `Artists.tsv` in the library (docs/specs/library-rules.md section 6.2)
// and the search in it (section 6.3). Pure: nothing here touches the disk but `load`.

namespace tacetos::library {

// A place, `Genre/Language`, with both parts in the lists of the library.
struct Place
{
    QString genre;
    QString language;

    bool operator==(const Place &other) const
    {
        return genre == other.genre && language == other.language;
    }
};

// Section 6.2: the text of the second field as it is, and the name with the
// normalisation of `normalizeName` applied, to compare names.
struct ArtistLine
{
    QString name;
    QString place;
    QString key;
};

enum class LookupStatus {
    Found,
    NoArtist,     // the artist tag is empty: nothing to look up
    NotInTable,   // no line has the full name or the first name
    InvalidPlace, // a line wins, but its place is not `Genre/Language` of the lists (Q15)
};

struct LookupResult
{
    LookupStatus status = LookupStatus::NoArtist;
    Place place; // set when `Found`
};

class ArtistTable
{
public:
    // Section 6.2 with Q14: UTF-8 text, both line endings, each field trimmed. A line
    // starting with `#`, a line with fewer than two TAB-separated fields and a line with
    // an empty name are ignored, and so are the fields after the second.
    static ArtistTable parse(const QByteArray &text);

    // Reads `Artists.tsv` in `root`. A missing or unreadable file gives an empty table, and
    // `readable` (when given) tells whether the file could be read.
    static ArtistTable load(const QString &root, bool *readable = nullptr);

    // The lines in the order of the file.
    const QList<ArtistLine> &lines() const { return m_lines; }

    // Whether a line has this name, compared after normalisation (section 6.3).
    bool hasName(const QString &name) const;

    // The position in `lines()` of the line `lookup` uses for this artist, -1 when none.
    int lookupLine(const QString &artist) const;

    // Section 6.3: the line whose name equals the full artist tag (the first one wins),
    // else the line whose name equals the first name (the last one wins), then the check of
    // its place against `genres` and `languages`.
    LookupResult lookup(const QString &artist, const QStringList &genres,
                        const QStringList &languages) const;

    // `Genre/Language` with exactly two parts, both exactly in the lists (letter case
    // matters). Nothing otherwise.
    static std::optional<Place> parsePlace(const QString &text, const QStringList &genres,
                                           const QStringList &languages);

private:
    QList<ArtistLine> m_lines;
};

} // namespace tacetos::library
