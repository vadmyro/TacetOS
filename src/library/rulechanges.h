// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "artistfile.h"
#include "settings.h"

#include <QList>
#include <QString>
#include <QStringList>

// What a change of the rules touches (docs/specs/library-screens.md sections 10.3 to
// 10.3.2): where a genre or a language is used, and the plan of a rename. The functions
// only look: the jobs of the worker write.

namespace tacetos::library {

// Section 10.3.2: what uses a name.
struct NameUses
{
    int tracks = 0;  // tracks of the cache under `Music/` or `To Add/` with this name
    int artists = 0; // lines of the artist table with this name in their place

    bool any() const { return tracks > 0 || artists > 0; }
};

// `trackPaths` are the paths of the cache, relative to the library, with `/`. A genre is
// used by a track under `Music/<Genre>/` or `To Add/<Genre>/`, a language by a track under
// `Music/<Genre>/<Language>/` or `To Add/<Genre>/<Language>/` for any genre (the names are
// compared exactly). `Podcasts/` and `Audiobooks/` never use a name. A line of the table
// uses a name when its place is `Genre/Language` and has it exactly in that part.
NameUses usesOf(PlacePart part, const QString &name, const QStringList &trackPaths,
                const ArtistFile &table);

// Whether Remove is on for a name (section 10.3.2): nothing uses it, and it is not the
// last name of its list.
struct RemoveCheck
{
    NameUses uses;
    bool lastOfList = false;

    bool allowed() const { return !uses.any() && !lastOfList; }
};

RemoveCheck checkRemove(PlacePart part, const QString &name, const LibrarySettings &settings,
                        const QStringList &trackPaths, const ArtistFile &table);

// One folder of a rename, relative to the library with `/`.
struct FolderRename
{
    QString from;
    QString to;
    // A change of letter case only goes through `<to>.tacetos-rename`, so that it works on
    // file systems that ignore case.
    bool viaTemp = false;
    // A folder left under the temporary name by a rename that stopped: only the second
    // step is left (`from` is the temporary name).
    bool fromTemp = false;
};

enum class RenameRefusal {
    None,
    UnknownName, // `oldName` is not in the list
    SameName,    // nothing to change
    InvalidName, // the lists would break a rule of the names: `problem`
    FolderTaken, // a folder with the new name exists: `takenFolder`
};

// Section 10.3.1: what a rename of a genre or a language would do, with what is on the disk
// read now. Nothing is written.
struct RenamePlan
{
    RenameRefusal refusal = RenameRefusal::None;
    SettingsProblem problem;     // for `InvalidName`
    QString takenFolder;         // for `FolderTaken`, as it is on the disk, relative to the library
    QList<FolderRename> folders; // the folders still to rename, in the order of the job
    int foldersDone = 0;         // folders already under the new name, with none under the old one
    QList<int> lines;            // the lines of the table that follow (positions in the file)
    LibrarySettings settings;    // the settings after the rename, for `Library.json`

    bool ok() const { return refusal == RenameRefusal::None; }
};

// `root` is the library, `settings` the lists now. The folders are the genre folders of
// `Music/` and `To Add/`, or for a language the language folders of every genre of the list
// in them. Only folders named exactly as `oldName` are renamed. A folder with the new name
// compared without regard to case, other than the one being renamed, refuses the plan.
RenamePlan planRename(const QString &root, PlacePart part, const QString &oldName,
                      const QString &newName, const LibrarySettings &settings,
                      const ArtistFile &table);

} // namespace tacetos::library
