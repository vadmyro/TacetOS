// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// The music database written at the end of a sync (docs/specs/music-database.md sections 8, 11
// and 13): the list of the tracks, where their values come from, the old database, the
// comparison with the files on the iPod, and the writes in the order of section 11.4.

#pragma once

#include "listing.h"
#include "musicdb.h"

#include <QList>
#include <QString>
#include <functional>

namespace tacetos::sync {

// What the step needs to know about the iPod (section 11.1).
struct DatabaseSettings
{
    // The hidden folder of the firmware at the root of the volume. Empty: the iPod has none,
    // and the step is skipped.
    QString firmwareFolder;
    // Detection gave the card a model.
    bool modelKnown = false;
    // The model's storage interface is `ata`: the paths start with `/<HDD0>` (section 7.2).
    bool volumePrefix = false;
    // The library cache (library.md section 6), to read the values from; empty: read the files.
    QString cacheFile;

    bool operator==(const DatabaseSettings &other) const;
};

enum class DatabaseState {
    Skipped,
    Written,
    Unchanged,
    Failed,
};

QString databaseStateName(DatabaseState state);

struct DatabaseResult
{
    DatabaseState state = DatabaseState::Skipped;
    // `Skipped`: `no-firmware-folder`, `model-unknown`. `Failed`: `no-space <bytes>`,
    // `write-failed <step>, <error>`, `read-failed <error>`.
    QString reason;
    int tracks = 0;
    int fromLibrary = 0;
    int readOnIpod = 0;
    int fromOld = 0;
    int leftOut = 0;
    int statisticsKept = 0;
    qint64 bytes = 0;
};

struct DatabaseBuild
{
    DatabaseResult result; // `Skipped` or `Failed` when nothing was built
    musicdb::DbFiles files;
    // The files on the iPod now: the ones that exist.
    musicdb::DbFiles current;
    bool changed = false; // `files` differ from `current`
    // Section 13.
    int unreadable = 0;
    int longPath = 0;
    int ignored = 0;
    // Reason the old database was not usable, empty when it was. `missing` is not a warning.
    QString oldReason;
    qint64 oldBytes = 0;

    // The files were built: not skipped, no read failure.
    bool built = false;
};

// Sections 8 and 9: builds the eleven files in memory from the files that are on the iPod now
// (`ipod`, as `listIpod` gives them) and the library side (`library`, the entries a sync sends,
// with `sourcePath`). Reads the old database. Nothing is written.
DatabaseBuild buildForIpod(const SyncListing &library, const SyncListing &ipod,
                           const QString &mountPoint, const QString &libraryRoot,
                           const DatabaseSettings &settings);

// Section 11.1: the plan has nothing else to do, and the database must be written.
bool databaseNeedsUpdate(const DatabaseBuild &build);

struct DatabaseWriteHooks
{
    // Called before each file is written; a text that is not empty makes that write fail.
    std::function<QString()> failWrite;
    // False when the iPod is gone.
    std::function<bool()> stillThere;
};

// Section 11.3 steps 3 and 4, section 11.4. `build` must be built and changed. Fills `result`.
DatabaseResult writeDatabase(const DatabaseBuild &build, const QString &mountPoint,
                             const QString &firmwareFolder, qint64 freeBytes, qint64 clusterSize,
                             const DatabaseWriteHooks &hooks);

struct DatabaseLine
{
    bool warning = false;
    QString text;
};

// Section 13: the lines of the journal for a build and its result.
QList<DatabaseLine> databaseLogLines(const DatabaseBuild &build, const DatabaseResult &result);

} // namespace tacetos::sync
