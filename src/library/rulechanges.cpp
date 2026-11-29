// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "rulechanges.h"

#include "libraryconstants.h"
#include "walk.h"

#include <QDir>

namespace tacetos::library {

namespace {

// The folders that hold genres in the root: `To Add` and `Music`.
QStringList genreParents()
{
    return {areaFolder(Area::Inbox), areaFolder(Area::Music)};
}

// The names of the folders in `path` (relative to `root`), as the disk gives them.
QStringList folderNames(const QString &root, const QString &path)
{
    return QDir(QDir(root).filePath(path)).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
}

} // namespace

NameUses usesOf(PlacePart part, const QString &name, const QStringList &trackPaths,
                const ArtistFile &table)
{
    NameUses uses;
    const QStringList parents = genreParents();
    const int index = part == PlacePart::Genre ? 1 : 2; // the component that holds the name
    for (const QString &path : trackPaths) {
        const QStringList components = path.split(QLatin1Char('/'));
        // A file has at least the folder, the name and itself under the genre or language.
        if (components.size() <= index + 1 || !parents.contains(components.at(0)))
            continue;
        if (components.at(index) == name)
            ++uses.tracks;
    }
    const int placeIndex = part == PlacePart::Genre ? 0 : 1;
    for (const ArtistEntry &entry : table.entries()) {
        const QStringList parts = entry.place.split(QLatin1Char('/'));
        if (parts.size() == 2 && parts.at(placeIndex) == name)
            ++uses.artists;
    }
    return uses;
}

RemoveCheck checkRemove(PlacePart part, const QString &name, const LibrarySettings &settings,
                        const QStringList &trackPaths, const ArtistFile &table)
{
    RemoveCheck check;
    check.uses = usesOf(part, name, trackPaths, table);
    const QStringList &list = part == PlacePart::Genre ? settings.genres : settings.languages;
    check.lastOfList = list.size() <= 1;
    return check;
}

RenamePlan planRename(const QString &root, PlacePart part, const QString &oldName,
                      const QString &newName, const LibrarySettings &settings,
                      const ArtistFile &table)
{
    RenamePlan plan;
    plan.settings = settings;
    QStringList &list = part == PlacePart::Genre ? plan.settings.genres : plan.settings.languages;
    const int position = int(list.indexOf(oldName));
    if (position < 0) {
        plan.refusal = RenameRefusal::UnknownName;
        return plan;
    }
    if (oldName == newName) {
        plan.refusal = RenameRefusal::SameName;
        return plan;
    }
    list[position] = newName;
    if (const auto problem = LibrarySettings::validate(plan.settings)) {
        plan.refusal = RenameRefusal::InvalidName;
        plan.problem = *problem;
        plan.settings = settings;
        return plan;
    }

    // The folders that hold the name: `<parent>/<Genre>` for a genre, and
    // `<parent>/<Genre>/<Language>` for each genre of the list for a language.
    QStringList holders;
    for (const QString &parent : genreParents()) {
        if (part == PlacePart::Genre) {
            holders.append(parent);
        } else {
            for (const QString &genre : settings.genres)
                holders.append(parent + QLatin1Char('/') + genre);
        }
    }
    const bool caseOnly = oldName.compare(newName, Qt::CaseInsensitive) == 0;
    const QString temporary = oldName + kRenameTemporarySuffix;
    for (const QString &holder : holders) {
        const QStringList names = folderNames(root, holder);
        const QString base = holder + QLatin1Char('/');
        const bool hasOld = names.contains(oldName);
        const bool hasNew = names.contains(newName);
        if (hasOld) {
            for (const QString &other : names) {
                if (other != oldName && other.compare(newName, Qt::CaseInsensitive) == 0) {
                    plan.refusal = RenameRefusal::FolderTaken;
                    plan.takenFolder = base + other;
                    plan.folders.clear();
                    plan.foldersDone = 0;
                    plan.lines.clear();
                    plan.settings = settings;
                    return plan;
                }
            }
            plan.folders.append({base + oldName, base + newName, caseOnly, false});
        } else if (hasNew) {
            ++plan.foldersDone;
        } else if (caseOnly && names.contains(temporary)) {
            plan.folders.append({base + temporary, base + newName, false, true});
        }
    }

    const int placeIndex = part == PlacePart::Genre ? 0 : 1;
    for (const ArtistEntry &entry : table.entries()) {
        const QStringList parts = entry.place.split(QLatin1Char('/'));
        if (parts.size() == 2 && parts.at(placeIndex) == oldName)
            plan.lines.append(entry.line);
    }
    return plan;
}

} // namespace tacetos::library
