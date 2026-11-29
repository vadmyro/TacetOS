// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "sorting.h"

#include "rules.h"
#include "skeleton.h"
#include "walk.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <algorithm>

namespace tacetos::library {

namespace {

// Section 10, in this order.
const QStringList &coverNames()
{
    static const QStringList names = {
        QStringLiteral("cover.jpg"),    QStringLiteral("folder.jpg"), QStringLiteral("Cover.jpg"),
        QStringLiteral("Folder.jpg"),   QStringLiteral("front.jpg"),  QStringLiteral("Front.jpg"),
        QStringLiteral("AlbumArt.jpg"),
    };
    return names;
}

const QString kCoverFile = QStringLiteral("cover.jpg");

QString join(const QStringList &parts)
{
    QStringList kept;
    for (const QString &part : parts) {
        if (!part.isEmpty())
            kept.append(part);
    }
    return kept.join(QLatin1Char('/'));
}

// What is in the folders of the destination, read once, plus what the plan adds. Folders are
// found again whatever their letter case (Q8) and file names too (Q9).
class Layout
{
public:
    explicit Layout(const QString &root) : m_root(root) {}

    // The name to use for the folder `name` under `parent` (relative, in its real case): the
    // one that exists with the same letters, the first in the order of the names when
    // several do, or `name` itself, remembered for the next file.
    QString folder(const QString &parent, const QString &name)
    {
        Listing &list = listing(parent);
        if (list.folders.contains(name))
            return name;
        const QString key = name.toCaseFolded();
        for (const QString &known : std::as_const(list.folders)) {
            if (known.toCaseFolded() == key)
                return known;
        }
        list.folders.append(name);
        return name;
    }

    // The name of the file under `dir` that `name` would collide with, empty when none.
    QString takenFile(const QString &dir, const QString &name)
    {
        const Listing &list = listing(dir);
        return list.files.value(name.toCaseFolded());
    }

    void addFile(const QString &dir, const QString &name)
    {
        Listing &list = listing(dir);
        const QString key = name.toCaseFolded();
        if (!list.files.contains(key))
            list.files.insert(key, name);
    }

private:
    struct Listing
    {
        QStringList folders;
        QHash<QString, QString> files; // case folded name > name
    };

    Listing &listing(const QString &dir)
    {
        auto found = m_listings.find(dir);
        if (found != m_listings.end())
            return found.value();
        Listing list;
        const QFileInfoList entries = QDir(m_root + QLatin1Char('/') + dir)
                                          .entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot |
                                                             QDir::Hidden | QDir::System,
                                                         QDir::NoSort);
        QStringList names;
        for (const QFileInfo &entry : entries)
            names.append(entry.fileName());
        std::sort(names.begin(), names.end());
        for (const QString &name : std::as_const(names)) {
            if (QFileInfo(m_root + QLatin1Char('/') + dir + QLatin1Char('/') + name).isDir()) {
                list.folders.append(name);
            } else {
                const QString key = name.toCaseFolded();
                if (!list.files.contains(key))
                    list.files.insert(key, name);
            }
        }
        return m_listings.insert(dir, list).value();
    }

    QString m_root;
    QHash<QString, Listing> m_listings;
};

// Section 6.1: the place written in the path, relative to the inbox. The first folder is a
// genre and the second a language, both exactly as in the lists, and the file comes after.
std::optional<Place> explicitPlace(const QStringList &parts, const LibrarySettings &settings)
{
    if (parts.size() < 3)
        return std::nullopt;
    if (!settings.genres.contains(parts.at(0)) || !settings.languages.contains(parts.at(1)))
        return std::nullopt;
    return Place{parts.at(0), parts.at(1)};
}

// A picture of the inbox (section 10 step 1), whatever its letter case.
bool isPicture(const QFileInfo &entry)
{
    const QString suffix = entry.suffix().toLower();
    return suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg") ||
           suffix == QLatin1String("png");
}

constexpr QDir::Filters kEverything =
    QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;

struct Cleaning
{
    int picturesRemoved = 0;
    int foldersRemoved = 0;
};

// Section 10 with Q18, below the inbox. Pictures go from a folder with no audio anywhere
// below it, then the folder goes when it is empty, parents after their children. A symbolic
// link counts as a file that stays, and is never followed. Gives whether audio is below.
bool cleanFolder(const QString &path, bool top, Cleaning *cleaning)
{
    bool audio = false;
    const QFileInfoList entries = QDir(path).entryInfoList(kEverything, QDir::Name);
    for (const QFileInfo &entry : entries) {
        if (entry.isSymLink())
            continue;
        if (entry.isDir()) {
            if (cleanFolder(entry.absoluteFilePath(), false, cleaning))
                audio = true;
        } else if (entry.isFile() && !trackFormat(entry.fileName()).isEmpty()) {
            audio = true;
        }
    }
    if (top)
        return audio;
    if (!audio) {
        for (const QFileInfo &entry :
             QDir(path).entryInfoList(QDir::Files | QDir::Hidden | QDir::System)) {
            if (!entry.isSymLink() && isPicture(entry) && QFile::remove(entry.absoluteFilePath()))
                ++cleaning->picturesRemoved;
        }
    }
    if (QDir(path).entryList(kEverything).isEmpty() && QDir().rmdir(path))
        ++cleaning->foldersRemoved;
    return audio;
}

// Section 10: when the album folder has no `cover.jpg`, the first of the seven names found
// in the folder the file came from (letter case matters) is copied there.
bool copyCover(const QString &sourceFolder, const QString &albumFolder)
{
    if (QFileInfo::exists(albumFolder + QLatin1Char('/') + kCoverFile))
        return false;
    const QStringList present = QDir(sourceFolder).entryList(QDir::Files | QDir::Hidden);
    for (const QString &name : coverNames()) {
        if (present.contains(name)) {
            return QFile::copy(sourceFolder + QLatin1Char('/') + name,
                               albumFolder + QLatin1Char('/') + kCoverFile);
        }
    }
    return false;
}

} // namespace

QString unsortedReasonName(UnsortedReason reason)
{
    switch (reason) {
    case UnsortedReason::NoArtist:
        return QStringLiteral("no-artist");
    case UnsortedReason::NotInTable:
        return QStringLiteral("not-in-table");
    case UnsortedReason::InvalidPlace:
        return QStringLiteral("invalid-place");
    }
    return {};
}

SortPlan planSort(const QString &root, const QList<CachedTrack> &inbox,
                  const LibrarySettings &settings, const ArtistTable &table)
{
    SortPlan plan;
    QList<CachedTrack> tracks = inbox;
    std::sort(tracks.begin(), tracks.end(),
              [](const CachedTrack &a, const CachedTrack &b) { return a.path < b.path; });

    Layout layout(root);
    const QString prefix = areaFolder(Area::Inbox) + QLatin1Char('/');
    for (const CachedTrack &track : std::as_const(tracks)) {
        if (!track.path.startsWith(prefix))
            continue;
        const QStringList parts = track.path.mid(prefix.size()).split(QLatin1Char('/'));
        const TrackInfo &info = track.info;
        const bool audiobook = track.format == QLatin1String("m4b");

        // Where the artist folder goes, and the table that names it.
        QString base;
        const ArtistTable *namingTable = &table;
        if (audiobook) {
            // Q19: no genre, no language, and the artist table is not used.
            base = areaFolder(Area::Audiobooks);
            namingTable = nullptr;
        } else {
            std::optional<Place> place = explicitPlace(parts, settings);
            if (!place) {
                const LookupResult found =
                    table.lookup(sortingArtist(info.albumArtist, info.artist), settings.genres,
                                 settings.languages);
                if (found.status != LookupStatus::Found) {
                    UnsortedReason reason = UnsortedReason::NoArtist;
                    if (found.status == LookupStatus::NotInTable)
                        reason = UnsortedReason::NotInTable;
                    else if (found.status == LookupStatus::InvalidPlace)
                        reason = UnsortedReason::InvalidPlace;
                    plan.unsorted.append({track.path, reason});
                    continue;
                }
                place = found.place;
            }
            base = join({areaFolder(Area::Music), place->genre, place->language});
        }

        const QString artist =
            layout.folder(base, artistFolder(info.albumArtist, info.artist, namingTable));
        const QString artistPath = join({base, artist});
        const QString album = layout.folder(artistPath, albumFolder(info.album));
        const QString albumPath = join({artistPath, album});
        const QString name = trackFileName(info.title, info.track, info.disc, parts.last());

        const QString taken = layout.takenFile(albumPath, name);
        if (!taken.isEmpty()) {
            plan.duplicates.append({track.path, join({albumPath, taken})});
            continue;
        }
        layout.addFile(albumPath, name);
        plan.moves.append({track.path, join({albumPath, name}), audiobook});
    }
    return plan;
}

SortReport runSort(const QString &root, LibraryCache &cache, const SortHooks &hooks)
{
    QElapsedTimer timer;
    timer.start();
    SortReport report;
    const auto log = [&hooks](bool warning, const QString &text) {
        if (hooks.log)
            hooks.log(warning, text);
    };
    const auto refuse = [&](const QString &refusal, const QString &problem) {
        report.refusal = refusal;
        report.problem = problem;
        report.elapsedMs = timer.elapsed();
        log(true, QStringLiteral("sort refused: ") + refusal);
        return report;
    };

    if (!QFileInfo(root).isDir())
        return refuse(QStringLiteral("root-missing"), {});

    // Library.json that cannot be used refuses the sort (library.md section 9): it is never
    // rewritten, and no folder is made from lists that cannot be trusted.
    const LibrarySettings::LoadResult loaded = LibrarySettings::load(root);
    if (loaded.status == LibrarySettings::Status::Broken) {
        const QString problem = loaded.problem.text();
        log(true, QStringLiteral("Library.json cannot be used: ") + problem);
        return refuse(QStringLiteral("settings"), problem);
    }
    const LibrarySettings &settings = loaded.settings;

    log(false, QStringLiteral("sort start"));
    const SkeletonResult before = createSkeleton(root, settings);
    if (!before.ok)
        return refuse(QStringLiteral("skeleton"), before.error);

    // The plan starts from the cache, so the cache must match the disk first.
    UpdateHooks updateHooks;
    updateHooks.read = hooks.read;
    const UpdateResult updated = cache.update(walkLibrary(root), updateHooks);
    if (updated.outcome == UpdateOutcome::Failed)
        return refuse(QStringLiteral("cache"), updated.error);

    const ArtistTable table = ArtistTable::load(root);
    const SortPlan plan = planSort(root, cache.tracks(areaName(Area::Inbox)), settings, table);

    const QDir rootDir(root);
    for (const SortMove &move : plan.moves) {
        const QString source = rootDir.filePath(move.from);
        const QString destination = rootDir.filePath(move.to);
        const QString albumFolder = QFileInfo(destination).absolutePath();
        // The cache can be older than the disk: a file gone, or a name taken since the plan.
        const bool possible = QFileInfo(source).isFile() && !QFileInfo::exists(destination) &&
                              QDir().mkpath(albumFolder);
        if (!possible || !QFile::rename(source, destination)) {
            ++report.failed;
            report.failedFiles.append(move.from);
            continue;
        }
        ++report.sorted;
        if (copyCover(QFileInfo(source).absolutePath(), albumFolder))
            ++report.coversCopied;
    }
    report.unsorted = static_cast<int>(plan.unsorted.size());
    report.duplicates = static_cast<int>(plan.duplicates.size());
    report.unsortedFiles = plan.unsorted;
    report.duplicateFiles = plan.duplicates;

    Cleaning cleaning;
    cleanFolder(rootDir.filePath(areaFolder(Area::Inbox)), true, &cleaning);
    report.picturesRemoved = cleaning.picturesRemoved;
    report.foldersRemoved = cleaning.foldersRemoved;

    // The cleanup removes empty folders of the skeleton too: they are made again.
    if (!createSkeleton(root, settings).ok)
        log(true, QStringLiteral("sort: folder skeleton not made again"));

    report.elapsedMs = timer.elapsed();
    log(false, QStringLiteral("sort done: %1 sorted, %2 unsorted, %3 duplicates, %4 failed, %5 ms")
                   .arg(report.sorted)
                   .arg(report.unsorted)
                   .arg(report.duplicates)
                   .arg(report.failed)
                   .arg(report.elapsedMs));
    return report;
}

} // namespace tacetos::library
