// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QString>
#include <QStringList>

// The settings of the import and the checks of a watched folder (docs/specs/import.md
// sections 10 and 11). They belong to this computer: `import/settings.json` of the data folder.
namespace tacetos::import {

enum class ImportMode {
    Copy,
    Move,
};

// `copy`, `move`.
QString importModeName(ImportMode mode);

struct ImportSettings
{
    ImportMode mode = ImportMode::Copy; // for drops and the dialog; the watched folder moves
    QString watched;                    // absolute, cleaned, with '/'; empty for none

    bool operator==(const ImportSettings &other) const
    {
        return mode == other.mode && watched == other.watched;
    }
};

// `import/settings.json` of the data folder.
QString importSettingsPath(const QString &dataFolder);

struct ImportSettingsLoad
{
    ImportSettings settings; // the defaults when there is no usable file
    QString reason;          // set when a file exists and cannot be used, for the warning line
};

// A file that is not JSON, has another `format` or a value of the wrong type counts as
// missing: the defaults, with `reason`.
ImportSettingsLoad loadImportSettings(const QString &dataFolder);

// Writes the whole file through `QSaveFile`. `watched` is cleaned first.
bool saveImportSettings(const QString &dataFolder, const ImportSettings &settings,
                        QString *error = nullptr);

// Section 10: the first check that fails, in this order.
enum class WatchedRefusal {
    None,
    Missing,
    ReadOnly,
    TooBroad,
    AppData,
    InsideLibrary,
    OnIpod,
};

// `none`, `missing`, `read-only`, `too-broad`, `app-data`, `inside-library`, `on-ipod`.
QString watchedRefusalName(WatchedRefusal refusal);

struct WatchedContext
{
    QString dataFolder;
    QString root; // the root of the library, empty when none is set
    QStringList ipodMounts;
    QString homeFolder; // the home folder of the user when empty
};

// The six checks of section 10. Creates nothing: the test of writing is a temporary file
// removed at once.
WatchedRefusal checkWatchedFolder(const WatchedContext &context, const QString &path);

// `path` is `other`, inside it, or a parent of it. Both absolute; compared without regard to
// letter case on Windows and macOS.
bool pathsOverlap(const QString &path, const QString &other);

// `path` is `parent` or inside it.
bool isSameOrInside(const QString &path, const QString &parent);

} // namespace tacetos::import
