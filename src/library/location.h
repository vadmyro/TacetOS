// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "settings.h"

#include <QString>
#include <QStringList>

// The library folder and how it is chosen (docs/specs/library.md section 2). The code is
// always given the data folder of the app, it never looks for it.

namespace tacetos::library {

enum class LibraryState {
    NotSet,      // no `location.json`
    Unavailable, // the root is not a folder (an external disk unplugged)
    Ready,
};

// `not-set`, `unavailable`, `ready`.
QString libraryStateName(LibraryState state);

// `library/location.json` of the data folder.
QString locationFilePath(const QString &dataFolder);

// The root as kept: absolute, cleaned, with `/`, links not resolved. Empty stays empty.
QString cleanRoot(const QString &path);

struct LocationLoad
{
    QString folder; // empty when there is no usable file
    QString reason; // set when a file exists and cannot be used, for the warning line
};

// A file that cannot be parsed, has another `format` or no folder counts as missing.
LocationLoad loadLocation(const QString &dataFolder);

// Writes the whole file through `QSaveFile`. `folder` is cleaned first.
bool saveLocation(const QString &dataFolder, const QString &folder, QString *error = nullptr);

// Deletes the cache of the data folder with its `-wal` and `-shm` files.
void removeCacheFiles(const QString &dataFolder);

struct LibraryStatus
{
    LibraryState state = LibraryState::NotSet;
    QString folder;
    QString reason; // as in `LocationLoad`
};

// Read again before every job, so an unplugged disk moves the library to `unavailable`.
LibraryStatus libraryStatus(const QString &dataFolder);

// Section 2: the first check that fails, in this order.
enum class FolderRefusal {
    None,
    Missing,
    ReadOnly,
    TooBroad,
    AppData,
    OnIpod,
};

// `missing`, `read-only`, `too-broad`, `app-data`, `on-ipod`, and `none`.
QString folderRefusalName(FolderRefusal refusal);

enum class FolderVerdict {
    Accepted,
    NeedsConfirmation, // not empty and none of the entries of the library inside
    Refused,
};

struct FolderCheck
{
    FolderVerdict verdict = FolderVerdict::Accepted;
    FolderRefusal refusal = FolderRefusal::None;
};

// What the checks need that the folder does not say.
struct FolderContext
{
    QString dataFolder;
    // The mount points of the iPods the caller knows: a folder on one of them is refused.
    QStringList ipodMounts;
    // The home folder, which is refused itself. The default is the one of the user.
    QString homeFolder;
};

// The five checks of the table, then the confirmation. Creates nothing and keeps nothing:
// the test of writing is a temporary file removed at once.
FolderCheck checkFolder(const FolderContext &context, const QString &path);

struct ChooseResult
{
    FolderCheck check;
    bool applied = false;   // the folder is now the library
    QString root;           // the cleaned root when applied
    QString error;          // why nothing was applied after an accepted check
    QString settingsReason; // `Library.json` cannot be used: only the entries were made
};

// Checks the folder and, when accepted (or `NeedsConfirmation` with `confirmed`), applies
// steps 1 to 3 of section 2: the skeleton, `location.json`, the cache of the old root
// deleted when the root changes. The scan of step 4 is for the caller. Never moves, copies
// or deletes music, and leaves the old folder as it was.
ChooseResult chooseFolder(const FolderContext &context, const QString &path, bool confirmed);

} // namespace tacetos::library
