// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "placing.h"

#include "rules.h"
#include "skeleton.h"
#include "sortlayout.h"
#include "walk.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <algorithm>
#include <optional>

namespace tacetos::library {

namespace {

constexpr QDir::Filters kEverything =
    QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;

const QString kNoPlace = QStringLiteral("no-place");

// Section 1: the place of a track today, both parts exactly as in the lists. Nothing for a
// track that has only a genre, or whose folders are not in the lists.
std::optional<Place> placeToday(const QStringList &parts, const LibrarySettings &settings)
{
    if (parts.size() < 4 || parts.at(0) != areaFolder(Area::Music))
        return std::nullopt;
    if (!settings.genres.contains(parts.at(1)) || !settings.languages.contains(parts.at(2)))
        return std::nullopt;
    return Place{parts.at(1), parts.at(2)};
}

// A folder that the moves left empty, or holding only a `cover.jpg`, goes, then its parents
// the same way. Never an area, never `Music/<Genre>/`.
int removeEmptyFolders(const QString &root, const QStringList &folders)
{
    int removed = 0;
    const QDir rootDir(root);
    QStringList pending = folders;
    std::sort(pending.begin(), pending.end(),
              [](const QString &a, const QString &b) { return a.size() > b.size(); });
    QSet<QString> seen;
    for (QString folder : std::as_const(pending)) {
        while (!folder.isEmpty() && !seen.contains(folder)) {
            seen.insert(folder);
            const QStringList parts = folder.split(QLatin1Char('/'));
            const bool music = parts.at(0) == areaFolder(Area::Music);
            if (parts.size() < (music ? 3 : 2))
                break;
            const QString absolute = rootDir.filePath(folder);
            const QStringList entries = QDir(absolute).entryList(kEverything);
            const QString cover = QStringLiteral("cover.jpg");
            if (entries.size() > 1 || (entries.size() == 1 && entries.first() != cover))
                break;
            if (entries.size() == 1 && !QFile::remove(absolute + QLatin1Char('/') + cover))
                break;
            if (!QDir().rmdir(absolute))
                break;
            ++removed;
            folder = parts.mid(0, parts.size() - 1).join(QLatin1Char('/'));
        }
    }
    return removed;
}

} // namespace

PlacingPlan planPlacing(const QString &root, const QList<CachedTrack> &tracks,
                        const LibrarySettings &settings, const ArtistTable &table)
{
    PlacingPlan plan;
    QList<CachedTrack> sorted = tracks;
    std::sort(sorted.begin(), sorted.end(),
              [](const CachedTrack &a, const CachedTrack &b) { return a.path < b.path; });

    Layout layout(root);
    for (const CachedTrack &track : std::as_const(sorted)) {
        if (track.info.status != ReadStatus::Ok)
            continue;
        const bool music = track.area == areaName(Area::Music);
        const bool audiobook =
            track.area == areaName(Area::Audiobooks) && track.format == QLatin1String("m4b");
        if (!music && !audiobook)
            continue;

        const TrackInfo &info = track.info;
        const QStringList parts = track.path.split(QLatin1Char('/'));
        QString base;
        const ArtistTable *namingTable = &table;
        if (audiobook) {
            base = areaFolder(Area::Audiobooks);
            namingTable = nullptr;
        } else {
            std::optional<Place> place;
            const LookupResult found = table.lookup(sortingArtist(info.albumArtist, info.artist),
                                                    settings.genres, settings.languages);
            if (found.status == LookupStatus::Found)
                place = found.place;
            else
                place = placeToday(parts, settings);
            if (!place) {
                plan.stayed.append({track.path, kNoPlace});
                continue;
            }
            base = joinPath({areaFolder(Area::Music), place->genre, place->language});
        }

        const QString artist =
            layout.folder(base, artistFolder(info.albumArtist, info.artist, namingTable));
        const QString artistPath = joinPath({base, artist});
        const QString album = layout.folder(artistPath, albumFolder(info.album));
        const QString albumPath = joinPath({artistPath, album});
        const QString name = trackFileName(info.title, info.track, info.disc, parts.last());

        const QString taken = layout.takenFile(albumPath, name);
        if (!taken.isEmpty()) {
            const QString existing = joinPath({albumPath, taken});
            if (existing != track.path)
                plan.duplicates.append({track.path, existing});
            continue;
        }
        layout.addFile(albumPath, name);
        plan.moves.append({track.path, joinPath({albumPath, name}), audiobook});
    }
    return plan;
}

PlacingReport runPlacing(const QString &root, LibraryCache &cache, const QStringList &paths,
                         const SortHooks &hooks)
{
    QElapsedTimer timer;
    timer.start();
    PlacingReport report;
    const auto log = [&hooks](bool warning, const QString &text) {
        if (hooks.log)
            hooks.log(warning, text);
    };
    const auto refuse = [&](const QString &refusal, const QString &problem) {
        report.refusal = refusal;
        report.problem = problem;
        report.elapsedMs = timer.elapsed();
        log(true, QStringLiteral("placing refused: ") + refusal);
        return report;
    };

    if (!QFileInfo(root).isDir())
        return refuse(QStringLiteral("root-missing"), {});

    const LibrarySettings::LoadResult loaded = LibrarySettings::load(root);
    if (loaded.status == LibrarySettings::Status::Broken) {
        const QString problem = loaded.problem.text();
        log(true, QStringLiteral("Library.json cannot be used: ") + problem);
        return refuse(QStringLiteral("settings"), problem);
    }
    const LibrarySettings &settings = loaded.settings;

    const SkeletonResult before = createSkeleton(root, settings);
    if (!before.ok)
        return refuse(QStringLiteral("skeleton"), before.error);

    UpdateHooks updateHooks;
    updateHooks.read = hooks.read;
    const UpdateResult updated = cache.update(walkLibrary(root), updateHooks);
    if (updated.outcome == UpdateOutcome::Failed)
        return refuse(QStringLiteral("cache"), updated.error);

    const QSet<QString> wanted(paths.begin(), paths.end());
    QList<CachedTrack> tracks;
    for (const QString &area : {areaName(Area::Music), areaName(Area::Audiobooks)}) {
        for (const CachedTrack &track : cache.tracks(area)) {
            if (wanted.contains(track.path))
                tracks.append(track);
        }
    }

    const ArtistTable table = ArtistTable::load(root);
    const PlacingPlan plan = planPlacing(root, tracks, settings, table);

    const QDir rootDir(root);
    QStringList oldFolders;
    for (const SortMove &move : plan.moves) {
        const QString source = rootDir.filePath(move.from);
        const QString destination = rootDir.filePath(move.to);
        const QString albumFolder = QFileInfo(destination).absolutePath();
        const bool possible = QFileInfo(source).isFile() && !QFileInfo::exists(destination) &&
                              QDir().mkpath(albumFolder);
        if (!possible || !QFile::rename(source, destination)) {
            report.failedFiles.append(move.from);
            continue;
        }
        report.moved.append(move);
        if (copyCover(QFileInfo(source).absolutePath(), albumFolder))
            ++report.coversCopied;
        const int slash = move.from.lastIndexOf(QLatin1Char('/'));
        oldFolders.append(move.from.left(slash));
    }
    report.stayed = plan.stayed;
    report.duplicates = plan.duplicates;

    report.foldersRemoved = removeEmptyFolders(root, oldFolders);

    // The cleanup can remove a language folder of the skeleton: it is made again.
    if (!createSkeleton(root, settings).ok)
        log(true, QStringLiteral("placing: folder skeleton not made again"));

    report.elapsedMs = timer.elapsed();
    log(false, QStringLiteral("placing done: %1 moved, %2 stayed, %3 duplicates, %4 failed, %5 ms")
                   .arg(report.moved.size())
                   .arg(report.stayed.size())
                   .arg(report.duplicates.size())
                   .arg(report.failedFiles.size())
                   .arg(report.elapsedMs));
    return report;
}

} // namespace tacetos::library
