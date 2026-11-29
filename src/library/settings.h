// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "libraryconstants.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <optional>

// The settings of the library, in `Library.json` in its root (docs/specs/library.md
// section 9): the genres, the languages and the known categories.

namespace tacetos::library {

// The first rule a setting breaks, or the reason the file cannot be used. It never holds a
// name of the user (a category could be one), only the key and the position of the entry,
// counted from 1, so it can go to the journal as it is.
struct SettingsProblem
{
    QString key;      // `genres`, `languages`, `categories`, `format`, or empty for the file
    int position = 0; // the entry in the list, 0 when the problem is not about one entry
    QString reason;   // `not-json`, `not-object`, `unreadable`, `unsupported-format`,
                      // `wrong-type`, `none`, `empty`, `too-long`, `bad-character`,
                      // `bad-edge`, `duplicate`

    // `genres entry 2: bad-character`, `format: unsupported-format`, `not-json`.
    QString text() const;
};

class LibrarySettings
{
public:
    QStringList genres;
    QStringList languages;
    QStringList categories;
    // The keys the app does not know, kept as they were read and written back (Qt sorts
    // the keys of an object, so they come back in key order).
    QJsonObject unknown;

    // The two lists of `library-rules.md` section 2 and no category.
    static LibrarySettings defaults();

    enum class Status {
        Defaults, // no file: the defaults, and nothing is written
        Loaded,
        Broken, // the file cannot be used and is left as it is
    };

    struct LoadResult;

    // Reads `Library.json` of `root`. A file that cannot be used is never rewritten,
    // renamed or set aside; the caller writes the warning of section 10 once per read.
    static LoadResult load(const QString &root);

    // Writes the whole file through `QSaveFile`. Refuses settings `validate` rejects, and
    // creates nothing when `root` is not a folder. Gives false with `error` otherwise.
    static bool save(const QString &root, const LibrarySettings &settings,
                     QString *error = nullptr);

    // The first broken rule of the names (section 9), nothing when all hold.
    static std::optional<SettingsProblem> validate(const LibrarySettings &settings);
};

struct LibrarySettings::LoadResult
{
    Status status = Status::Defaults;
    LibrarySettings settings; // the defaults when `Broken`
    SettingsProblem problem;  // set when `Broken`
};

} // namespace tacetos::library
