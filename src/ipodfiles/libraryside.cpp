// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "libraryside.h"

#include "entries.h"

#include <convertrule.h>
#include <rules.h>

namespace tacetos::ipodfiles {

using library::FileStep;
using library::FileStepKind;
using library::LibraryFileChange;

namespace {

bool same(const QString &a, const QString &b)
{
    return a.compare(b, Qt::CaseInsensitive) == 0;
}

QString join(const QString &folder, const QString &name)
{
    return folder.isEmpty() ? name : folder + QLatin1Char('/') + name;
}

// The first entry with this path in the order of the paths, without regard to letter case.
const sync::SyncEntry *find(const QString &path, const sync::SyncListing &listing)
{
    for (const sync::SyncEntry &entry : listing.entries) {
        if (same(entry.path, path))
            return &entry;
    }
    return nullptr;
}

// The folder of the library for a folder of the iPod: the names the library has keep their
// letter case, the missing ones are taken from the iPod.
QString libraryFolder(const QString &ipodFolder, const sync::SyncListing &listing)
{
    QString result;
    const QStringList parts = ipodFolder.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        const QString wanted = join(result, part);
        const sync::SyncEntry *entry = find(wanted, listing);
        result = entry ? entry->path : wanted;
    }
    return result;
}

bool isAudio(const QString &name)
{
    static const QStringList extensions =
        QStringLiteral("mp3 flac wav aif aiff ape wv m4a m4b aac ogg oga opus mpc wma")
            .split(QLatin1Char(' '));
    return extensions.contains(sync::entryName(name).section(QLatin1Char('.'), -1).toLower());
}

bool isArtistMoveShape(const FilesOperation &operation, const sync::SyncListing &listing)
{
    if (operation.kind != OperationKind::Move || outermost(operation.entries).size() != 1)
        return false;
    const QString moved = outermost(operation.entries).first();
    const QStringList from = moved.split(QLatin1Char('/'));
    const QStringList to = operation.target.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (from.size() != 4 || to.size() != 3 || !same(from.at(0), QLatin1String("Music")) ||
        !same(to.at(0), QLatin1String("Music"))) {
        return false;
    }
    const sync::SyncEntry *folder = find(moved, listing);
    return folder && folder->isFolder &&
           !(same(from.at(1), to.at(1)) && same(from.at(2), to.at(2)));
}

QString spelled(const QStringList &names, const QString &name)
{
    for (const QString &known : names) {
        if (same(known, name))
            return known;
    }
    return {};
}

// Section 7.5. True when `side` is decided: an artist move, or its refusal.
bool planArtistMove(const FilesOperation &operation, const LibrarySideInput &input,
                    LibrarySide &side)
{
    if (!isArtistMoveShape(operation, input.listing))
        return false;
    const QString moved = outermost(operation.entries).first();
    const QString folder = counterpart(moved, input.listing);
    if (input.settings.status == library::LibrarySettings::Status::Broken) {
        side.refusal = QStringLiteral("broken-settings");
        return true;
    }
    const QStringList from = moved.split(QLatin1Char('/'));
    const QStringList to = operation.target.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    const library::LibrarySettings &settings = input.settings.settings;
    const library::Place place{spelled(settings.genres, to.at(1)),
                               spelled(settings.languages, to.at(2))};
    if (place.genre.isEmpty() || place.language.isEmpty())
        return false;

    int line = -1;
    bool sameLine = true;
    QStringList tracks;
    for (const library::CachedTrack &track : input.tracks) {
        if (!track.path.startsWith(folder + QLatin1Char('/'), Qt::CaseInsensitive))
            continue;
        const int found = input.table.lookupLine(
            library::sortingArtist(track.info.albumArtist, track.info.artist));
        sameLine = sameLine && found >= 0 && (tracks.isEmpty() || found == line);
        line = found;
        tracks.append(track.path);
    }
    const QString oldPlace = from.at(1) + QLatin1Char('/') + from.at(2);
    if (!tracks.isEmpty() && sameLine && same(input.table.lines().at(line).place, oldPlace)) {
        side.change.kind = LibraryFileChange::Kind::Artist;
        side.change.artistLine = line;
        side.change.artistPlace = place;
        side.change.artistName = sync::entryName(folder);
        side.change.artistTracks = tracks;
        side.change.settingsStamp = input.settingsStamp;
        side.change.artistsStamp = input.artistsStamp;
        side.counterparts = 1;
        return true;
    }
    for (const library::ArtistLine &each : input.table.lines())
        side.tableNotChanged = side.tableNotChanged || same(each.place, oldPlace);
    return false;
}

} // namespace

QString counterpart(const QString &ipodPath, const sync::SyncListing &listing)
{
    if (const sync::SyncEntry *entry = find(ipodPath, listing))
        return entry->path;
    const QString folder = sync::parentPath(ipodPath);
    const QString name = sync::entryName(ipodPath);
    QStringList candidates;
    for (const sync::SyncEntry &entry : listing.entries) {
        if (!entry.isFolder && isAudio(entry.path) && same(sync::parentPath(entry.path), folder) &&
            same(sync::entryName(sync::ipodName(entry.path)), name)) {
            candidates.append(entry.path);
        }
    }
    return candidates.size() == 1 ? candidates.first() : QString();
}

QString librarySideLogText(const LibrarySide &side)
{
    if (!side.refusal.isEmpty())
        return QStringLiteral("library side refused: %1").arg(side.refusal);
    if (!side.offered())
        return {};
    return QStringLiteral("library side: %1, %2 counterparts")
        .arg(side.change.operation)
        .arg(side.counterparts);
}

LibrarySide planLibrarySide(const FilesOperation &operation, const OperationCheck &check,
                            const LibrarySideInput &input)
{
    LibrarySide side;
    side.change.operation = operationKindName(operation.kind);
    side.change.entries = check.entries;

    const bool targetMirrored = !mirroredArea(operation.target).isEmpty();
    bool touches =
        (operation.kind == OperationKind::NewFolder || operation.kind == OperationKind::Move ||
         operation.kind == OperationKind::CopyIn) &&
        targetMirrored;
    for (const QString &entry : operation.entries)
        touches = touches || !mirroredArea(entry).isEmpty();
    // Section 7.1 points 1 to 3.
    if (!input.syncOffered || !touches || input.state == library::LibraryState::NotSet)
        return side;
    side.asks = true;
    if (input.state == library::LibraryState::Unavailable) {
        side.unavailable = true;
        return side;
    }
    if (planArtistMove(operation, input, side))
        return side;

    const sync::SyncListing &listing = input.listing;
    QList<FileStep> &steps = side.change.steps;
    const auto refuse = [&side, &steps](const char *reason, const QString &path) {
        side.refusal = QLatin1String(reason);
        side.name = sync::entryName(path);
        steps.clear();
        return side;
    };
    // A step that writes `target`: false when the library has that name already.
    const auto add = [&steps, &listing](FileStepKind kind, const QString &source,
                                        const QString &target) {
        const sync::SyncEntry *there = find(target, listing);
        if (there && !same(there->path, source))
            return false;
        steps.append({kind, source, target});
        return true;
    };

    switch (operation.kind) {
    case OperationKind::NewFolder: {
        const QString folder = join(libraryFolder(operation.target, listing), operation.name);
        if (!add(FileStepKind::MakeFolder, {}, folder))
            return refuse("exists", folder);
        break;
    }
    case OperationKind::Rename: {
        const QString &entry = operation.entries.first();
        const QString found = counterpart(entry, listing);
        if (found.isEmpty())
            break;
        ++side.counterparts;
        QString name = operation.name;
        // A converted file keeps its own extension.
        if (!same(sync::entryName(found), sync::entryName(entry))) {
            if (!name.endsWith(QLatin1String(".mp3"), Qt::CaseInsensitive))
                return refuse("convert-name", found);
            name = name.chopped(3) + found.section(QLatin1Char('.'), -1);
        }
        const QString target = join(sync::parentPath(found), name);
        if (target != found && !add(FileStepKind::Rename, found, target))
            return refuse("exists", target);
        break;
    }
    case OperationKind::Move:
    case OperationKind::Delete:
        for (const QString &entry : outermost(operation.entries)) {
            // Already in the target: the iPod does not move it either.
            if (operation.kind == OperationKind::Move &&
                same(sync::parentPath(entry), operation.target))
                continue;
            const bool mirrored = !mirroredArea(entry).isEmpty();
            const QString found = mirrored ? counterpart(entry, listing) : QString();
            if (!found.isEmpty())
                ++side.counterparts;
            if (operation.kind == OperationKind::Delete) {
                if (!found.isEmpty())
                    steps.append({FileStepKind::Trash, found, {}});
                continue;
            }
            if (!targetMirrored) {
                side.leavesAreas = side.leavesAreas || mirrored;
                continue;
            }
            if (mirrored && found.isEmpty())
                continue;
            const QString target = join(libraryFolder(operation.target, listing),
                                        sync::entryName(mirrored ? found : entry));
            const bool added = mirrored
                                   ? add(FileStepKind::Rename, found, target)
                                   : add(FileStepKind::Copy, join(input.mountPoint, entry), target);
            if (!added)
                return refuse("exists", target);
        }
        break;
    case OperationKind::CopyIn: {
        for (const QString &folder : check.plan.folders) {
            if (!find(folder, listing))
                steps.append({FileStepKind::MakeFolder, {}, libraryFolder(folder, listing)});
        }
        QList<sync::PlannedFile> files = check.plan.copies;
        files += check.plan.replaces;
        for (const sync::PlannedFile &file : std::as_const(files)) {
            const QString target = join(libraryFolder(sync::parentPath(file.path), listing),
                                        sync::entryName(file.path));
            if (!add(FileStepKind::Copy, file.sourcePath, target))
                return refuse("exists", target);
        }
        break;
    }
    }
    if (!steps.isEmpty())
        side.change.kind = LibraryFileChange::Kind::Files;
    return side;
}

} // namespace tacetos::ipodfiles
