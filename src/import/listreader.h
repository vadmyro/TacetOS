// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

// Reading a list of tracks to find (docs/specs/import.md section 12): the bytes of a file
// become entries, in the first format that fits (12.2).
namespace tacetos::import {

// Section 14: `exportify`, `csv`, `tsv`, `text`.
enum class ListKind {
    Exportify,
    Csv,
    Tsv,
    Text,
};

QString listKindName(ListKind kind);
// Nothing (Text) for a name that is not one of the four.
ListKind listKindFromName(const QString &name, bool *ok = nullptr);

// One track of a list (section 1). `artists` holds the names as the list gives them: one
// per artist for Exportify (the `\,` rule applied), the whole cell for the other formats
// (section 13.3 cuts it when the keys are made). `durationMs` is 0 when not known.
// `chosen` and `notThis` are the choices of the user (section 15.2), empty when read.
struct ListEntry
{
    QString title;
    QStringList artists;
    QString album;
    qint64 durationMs = 0;
    QString chosen;
    QStringList notThis;

    bool sameTrack(const ListEntry &other) const
    {
        return title == other.title && artists == other.artists && album == other.album &&
               durationMs == other.durationMs;
    }
};

// One list read from a file. A file with a playlist column (12.6) gives several.
struct ParsedList
{
    QString name;
    QString source; // the file name only
    ListKind kind = ListKind::Text;
    QList<ListEntry> entries;
};

struct ListReadResult
{
    QList<ParsedList> lists;
    // Empty when the file was read: `too-big`, `no-tracks`, `unknown-columns` or `unreadable`.
    QString refusal;
    // More than `kListMaxEntries` entries: the first ones are kept (section 12.1).
    bool truncated = false;

    bool ok() const { return refusal.isEmpty(); }
};

// The words shown for a refusal (section 12.2) and for a list cut short (section 12.1).
QString listRefusalText(const QString &refusal, const QString &fileName);
QString listTruncatedText(int kept);

// Section 12.1: the text of the bytes, as UTF-8, UTF-16 or Windows-1252.
QString decodeListBytes(const QByteArray &bytes);

// The whole of section 12. `fileName` gives the name of the list and the extension `.tsv`.
ListReadResult readListBytes(const QByteArray &bytes, const QString &fileName);
// Reads the file (refused as `too-big` before it is read when it is larger than the limit).
ListReadResult readListFile(const QString &path);

// Section 12.4: a cell of artists written by Exportify, cut at each `, ` not preceded by a
// backslash, then each `\,` turned into `,`.
QStringList splitExportifyArtists(const QString &cell);

} // namespace tacetos::import
