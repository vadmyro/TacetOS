// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "artistfile.h"
#include "cache.h"
#include "rulechanges.h"
#include "settings.h"
#include "tagwriter.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <functional>
#include <optional>

// The rules jobs (docs/specs/library-screens.md sections 10.1, 10.3 and 10.4): a change of the
// genres, the languages or the categories, run in the worker thread. The files are read
// again and compared with what the page read before anything is written.

namespace tacetos::library {

// The size and time of a file, as the page read it. A file that does not exist has `exists`
// false and zeros.
struct FileStamp
{
    bool exists = false;
    qint64 size = 0;
    qint64 modified = 0; // milliseconds since 1970 UTC

    bool operator==(const FileStamp &other) const
    {
        return exists == other.exists && size == other.size && modified == other.modified;
    }
    bool operator!=(const FileStamp &other) const { return !(*this == other); }
};

// The stamp of a file of the root (`Library.json`, `Artists.tsv`).
FileStamp stampOf(const QString &root, const QString &fileName);

enum class RulesKind {
    Add,    // a genre or a language (`part`), `name` joins the end of its list
    Move,   // a genre or a language, `name` goes to `position`
    Rename, // a genre or a language, `name` becomes `newName`
    Remove, // a genre or a language
    AddCategory,
    MoveCategory,
    RenameCategory,
    RemoveCategory, // `alsoFromTracks` writes the tracks too
};

struct RulesChange
{
    RulesKind kind = RulesKind::Add;
    PlacePart part = PlacePart::Genre; // for the first four kinds
    QString name;
    QString newName;  // for the renames
    int position = 0; // for the moves: the index the name ends at, from 0
    bool alsoFromTracks = false;
    // Only count what the change would do (the numbers of the question of section 10.3.1 and
    // 10.4), write nothing.
    bool previewOnly = false;
    // What the page read. The change is refused with `changed-outside` when a file is no
    // longer the same. Not set: not compared.
    std::optional<FileStamp> settingsStamp;
    std::optional<FileStamp> artistsStamp;
};

struct RulesReport
{
    RulesKind kind = RulesKind::Add;
    PlacePart part = PlacePart::Genre;
    bool previewOnly = false;

    // The change was refused and nothing was written: `settings` (`Library.json` cannot be
    // used, `problem` says why), `changed-outside`, `name-taken` (`takenFolder`), `in-use`
    // (`uses`), `last-name` (the last of its list), `invalid-name` (`problem`),
    // `unknown-name`, `same-name`.
    QString refusal;
    QString problem;
    QString takenFolder; // relative to the library, as it is on the disk
    NameUses uses;

    // A rename that stopped: `folder`, `artists-file` or `settings`. What was done stays.
    QString stopped;

    int folders = 0;     // folders renamed (with `foldersDone` for the ones found renamed)
    int foldersDone = 0; // folders already under the new name
    int lines = 0;       // lines of the artist table changed
    int foldersRemoved = 0;
    QStringList
        foldersKept; // folders a Remove kept because they hold files, relative to the library
    int tracksWritten = 0;
    int tracksReadOnly = 0; // tracks of formats whose tags are not written
    int tracksFailed = 0;

    // The files after the job, for the next change of the page.
    FileStamp settingsStamp;
    FileStamp artistsStamp;

    bool refused() const { return !refusal.isEmpty(); }
    bool done() const { return !refused() && stopped.isEmpty(); }
};

// The places a test can reach. All optional.
struct RulesHooks
{
    // Called before each folder rename (`folder`), the write of `Artists.tsv`
    // (`artists-file`) and of `Library.json` (`settings`). False makes the step fail.
    std::function<bool(const QString &)> step;
    // The writer of tags. `writeTags` when empty.
    std::function<WriteResult(const QString &root, const QString &path, const TagChanges &)> write;
    // The reader of a file after a write. `readTrack` when empty.
    std::function<TrackInfo(const QString &)> read;
    // One line of the journal, `warning` or not.
    std::function<void(bool warning, const QString &)> log;
};

// The job, in the worker thread with its cache. A broken `Library.json` refuses every change.
RulesReport runRulesChange(const QString &root, LibraryCache &cache, const RulesChange &change,
                           const RulesHooks &hooks = {});

} // namespace tacetos::library
