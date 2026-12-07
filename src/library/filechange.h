// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "rulesjobs.h"
#include "sorting.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <functional>
#include <optional>

// The change made in the library when the same one is made on the iPod
// (docs/specs/ipod-files.md sections 7.4 to 7.6).

namespace tacetos::library {

enum class FileStepKind {
    MakeFolder, // `target`, with its missing parents
    Rename,     // `source` becomes `target` (a move too)
    Trash,      // `source`
    Copy,       // the file or folder `source` (absolute) is copied to `target`
};

// The paths are relative to the library, but the source of a copy.
struct FileStep
{
    FileStepKind kind = FileStepKind::MakeFolder;
    QString source;
    QString target;
};

struct LibraryFileChange
{
    enum class Kind {
        None,
        Files,
        Artist,
    };
    Kind kind = Kind::None;
    QString operation; // `new-folder`, `rename`, `move`, `delete`, `copy-in`
    int entries = 0;   // of the operation
    QList<FileStep> steps;

    // An artist move (section 7.5).
    int artistLine = -1; // the position among the artist lines of `Artists.tsv`
    Place artistPlace;
    QString artistName; // the name of the moved folder
    QStringList artistTracks;
    // `Library.json` and `Artists.tsv` as the check read them. Not set: not compared.
    std::optional<FileStamp> settingsStamp;
    std::optional<FileStamp> artistsStamp;
};

struct FileChangeReport
{
    // Nothing was written: `sync-running`, `gone`, `exists`, `convert-name`,
    // `artist-table-changed` or `broken-settings`. `name` is the entry it is about.
    QString refusal;
    QString name;
    // The job failed in the middle: `folder`, `rename`, `trash`, `copy`, `artists-file` or
    // `placing`. What was done stays.
    QString stopped;
    int entries = 0;
    int failed = 0;

    // The iPod is changed only when this is true (section 7.6).
    bool done() const { return refusal.isEmpty() && stopped.isEmpty(); }
};

// The places a test can reach. All optional.
struct FileChangeHooks
{
    // Called before each step with the name of `stopped`. False makes the step fail.
    std::function<bool(const QString &)> step;
    // The trash of the system. `QFile::moveToTrash` when empty.
    std::function<bool(const QString &)> trash;
    SortHooks placing;
};

// The job, in the worker thread with its cache. It checks every step before the first write.
FileChangeReport runFileChange(const QString &root, LibraryCache &cache,
                               const LibraryFileChange &change, const FileChangeHooks &hooks = {});

} // namespace tacetos::library
