// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "cache.h"
#include "settings.h"

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>

// The smart playlists (docs/specs/playlists.md section 6).

namespace tacetos::playlists {

enum class SmartMatch { All, Any };

enum class SmartField { Genre, Language, Category, Artist, Year, Added, Folder };

enum class SmartOp {
    Is,
    IsNot,
    Has,
    HasNot,
    Contains,
    Before,
    After,
    Between,
    InLastDays,
    NotInLastDays,
    In,
};

enum class SmartOrder {
    Library,
    Path,
    Title,
    AddedNewest,
    AddedOldest,
    YearNewest,
    YearOldest,
    Random,
};

struct SmartRule
{
    SmartField field = SmartField::Genre;
    SmartOp op = SmartOp::Is;
    QString text;        // genre, language, category, artist, folder
    qint64 number = 0;   // year, or days for `added`
    qint64 numberTo = 0; // the second year of `between`
    QJsonObject unknown; // the keys the app does not know, written back
};

struct SmartDefinition
{
    SmartMatch match = SmartMatch::All;
    QList<SmartRule> rules;
    int limit = 0; // 0: no limit
    SmartOrder order = SmartOrder::Library;
    qint64 seed = 0;     // used by `random` only
    QJsonObject unknown; // the keys the app does not know, written back
};

struct SmartParseResult
{
    SmartDefinition definition; // meaningful only when `ok()`
    // Why the file cannot be used: `cannot-read`, `not-json`, `format: unsupported-format`,
    // `<key>: wrong-type`, `<key>: unknown-value`, `rules entry <n>: <reason>`.
    QString problem;

    bool ok() const { return problem.isEmpty(); }
};

// Section 6.1.
SmartParseResult parseSmart(const QByteArray &bytes);
QByteArray writeSmart(const SmartDefinition &definition);

// The same on a file. `saveSmart` writes it whole through `QSaveFile`.
SmartParseResult loadSmart(const QString &filePath);
bool saveSmart(const QString &filePath, const SmartDefinition &definition);

// Sections 6.2 to 6.4: the tracks of the three areas with the status `ok` that pass the
// rules, in order, cut to the limit. `now` is in milliseconds since 1970 UTC. Reads no file.
QList<library::CachedTrack> evaluate(const SmartDefinition &definition,
                                     const QList<library::CachedTrack> &tracks,
                                     const library::LibrarySettings &settings, qint64 now);

// Section 6.6: the smart playlist that follows a folder (relative to the root), and its name.
SmartDefinition folderDefinition(const QString &folder);
QString folderPlaylistName(const QString &folder);

} // namespace tacetos::playlists
