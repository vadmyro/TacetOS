// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "artisttable.h"

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

// `Artists.tsv` as the user's file (docs/specs/library-screens.md sections 10.5 to 10.7):
// bytes cut into lines, read again and written back byte for byte but for the lines a
// change touches. Pure: nothing here reads or writes a file (the job writes `toBytes`
// through `QSaveFile`).

namespace tacetos::library {

// The two parts of a place.
enum class PlacePart {
    Genre,
    Language,
};

// A line the rules read as an artist (`library-rules.md` section 6.2 with Q14).
struct ArtistEntry
{
    int line = 0;           // the position in the file, from 0
    QString name;           // trimmed
    QString place;          // the second field, trimmed
    QString key;            // the name after `normalizeName`
    bool edgeSpace = false; // the name or the place had white space at an end
};

enum class ArtistNote {
    NotInLists, // a part of the place is not in the lists
    NotUsed,    // an earlier line has the same name after normalisation
    EdgeSpace,  // white space at an end of the name or the place
};

// A row of the table of section 10.5.
struct ArtistRow
{
    int line = 0;
    QString name;
    QString genre;    // a place that is not `Genre/Language` shows its whole text here
    QString language; // and nothing here
    QList<ArtistNote> notes;
    QStringList notInLists; // the parts of the place missing from the lists, for the first note
};

// One name of an import that the table does not have as it is (section 10.7).
struct ImportEntry
{
    QString name;     // as written in the imported file, trimmed
    Place place;      // the imported place, in the lists
    int line = -1;    // the line of the table for `otherPlace`, -1 for a new artist
    QString oldPlace; // the place of that line, for `otherPlace`
};

// What an import would do, one group per row of the table of section 10.7.
struct ImportPlan
{
    QList<ImportEntry> added;      // not in the table: added at the end, in the order of the file
    int alreadyHere = 0;           // in the table with the same place
    QList<ImportEntry> otherPlace; // in the table with another place
    int notInLists = 0;            // names skipped because their place is not in the lists
    // The parts that are not in the lists, each once in the order of the file:
    QStringList missingGenres;
    QStringList missingLanguages;
    QStringList malformedPlaces; // places that are not `Genre/Language`
};

class ArtistFile
{
public:
    // Cuts after each `\n`. A `\r` before it belongs to the line end. Any byte is kept.
    static ArtistFile fromBytes(const QByteArray &bytes);

    // The bytes of the lines in order: the same as read when nothing was changed.
    QByteArray toBytes() const;

    // All the lines, artists or not.
    int lineCount() const { return m_lines.size(); }

    // The lines the rules read as an artist, in the order of the file.
    QList<ArtistEntry> entries() const;

    // The rows of section 10.5, with their notes against the lists.
    QList<ArtistRow> rows(const QStringList &genres, const QStringList &languages) const;

    // Lines that are not artists (comments, empty lines, lines without a TAB), kept as they are.
    int otherLineCount() const;

    // The line end used for a line added: the one of the first line that has one, else `\n`.
    QByteArray lineEnd() const;

    // Section 10.6. `line` is the position in the file of a row. All give false (or -1,
    // or 0) and change nothing when the line is not an artist or a value is not allowed:
    // a name must not be empty or start with `#`, and nothing may hold a TAB or a line
    // break.

    // Replaces the name and the place; the fields after the second and the line end stay.
    bool edit(int line, const QString &name, const Place &place);

    // Writes `name<TAB>Genre/Language` and the line end of the file at the end, after
    // giving a last line without one its line end. Gives the position of the new line.
    int add(const QString &name, const Place &place);

    // Takes out whole lines with their line ends. Gives the number removed.
    int remove(const QList<int> &lines);

    // Replaces `oldName` by `newName` in the genre or the language of every line whose place
    // is `Genre/Language` and has exactly `oldName` in that part. The rest of each line is
    // kept byte for byte. Gives the positions of the lines changed.
    QList<int> renamePlacePart(PlacePart part, const QString &oldName, const QString &newName);

    // Section 10.7: `imported` is the file the user chose, `*this` the table. A name is
    // compared after normalisation and counts once, its first line winning. A name that is
    // already in the table with exactly the same place text counts as `alreadyHere`, whatever
    // the lists say; any other place that is not in the lists is skipped.
    ImportPlan planImport(const ArtistFile &imported, const QStringList &genres,
                          const QStringList &languages) const;

    // Writes a plan: the new artists at the end, and the new place of the lines of
    // `otherPlace` when `useImportedPlaces`. Gives the number of lines added and changed.
    struct ImportApplied
    {
        int added = 0;
        int changed = 0;
    };
    ImportApplied applyImport(const ImportPlan &plan, bool useImportedPlaces);

private:
    struct Line
    {
        QByteArray text; // without its line end
        QByteArray end;  // `\n`, `\r\n`, or empty for a last line without one
    };

    // The bytes of the name, of the place, and of the rest from the second TAB on (with
    // that TAB) of an artist line. False for a line that is not an artist.
    bool fields(const Line &line, QByteArray *name, QByteArray *place, QByteArray *rest) const;
    void rewrite(int line, const QByteArray &name, const QByteArray &place);

    QList<Line> m_lines;
};

} // namespace tacetos::library
