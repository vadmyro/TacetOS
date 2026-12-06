// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "plan.h"

#include "syncconstants.h"

#include <QFile>
#include <QHash>
#include <QSet>
#include <algorithm>
#include <forsync.h>

namespace tacetos::sync {

namespace {

QString foldKey(const QString &path)
{
    return path.toCaseFolded();
}

QString joinPath(const QString &parent, const QString &name)
{
    return parent.isEmpty() ? name : parent + QLatin1Char('/') + name;
}

QString firstComponent(const QString &path)
{
    const qsizetype slash = path.indexOf(QLatin1Char('/'));
    return slash < 0 ? path : path.left(slash);
}

int depth(const QString &path)
{
    return static_cast<int>(path.count(QLatin1Char('/')));
}

// Section 4.5: a name FAT32 refuses.
bool badName(const QString &name)
{
    if (name.isEmpty() || name.size() > 255)
        return true;
    if (name.endsWith(QLatin1Char(' ')) || name.endsWith(QLatin1Char('.')))
        return true;
    static const QString forbidden = QStringLiteral("\"*/:<>?\\|");
    for (const QChar c : name) {
        if (c.unicode() < 32 || forbidden.contains(c))
            return true;
    }
    return false;
}

bool isPartFile(const SyncEntry &entry)
{
    const QString name = entryName(entry.path);
    return !entry.isFolder && name.startsWith(kPartPrefix) && name.endsWith(kPartSuffix) &&
           name.size() > kPartPrefix.size() + kPartSuffix.size();
}

bool isKept(const QString &name)
{
    for (const QString &suffix : mirrorKeepSuffixes()) {
        if (name.endsWith(suffix, Qt::CaseInsensitive))
            return true;
    }
    return false;
}

// True when `key` or one of its parents is in `set`.
bool isUnder(const QString &key, const QSet<QString> &set)
{
    if (set.isEmpty())
        return false;
    if (set.contains(key))
        return true;
    qsizetype slash = key.lastIndexOf(QLatin1Char('/'));
    while (slash > 0) {
        if (set.contains(key.left(slash)))
            return true;
        slash = key.lastIndexOf(QLatin1Char('/'), slash - 1);
    }
    return false;
}

QList<SyncEntry> sorted(const QList<SyncEntry> &entries)
{
    QList<SyncEntry> list = entries;
    std::stable_sort(list.begin(), list.end(), [](const SyncEntry &a, const SyncEntry &b) {
        return pathLess(a.path, b.path);
    });
    return list;
}

qint64 roundUp(qint64 size, qint64 cluster)
{
    return size <= 0 ? 0 : (size + cluster - 1) / cluster * cluster;
}

} // namespace

// Section 4.2.
bool sameTime(qint64 a, qint64 b)
{
    const qint64 diff = a > b ? a - b : b - a;
    if (diff <= kTimeSlackMs)
        return true;
    const qint64 hour = 3600 * 1000;
    const qint64 hours = (diff + hour / 2) / hour;
    if (hours < 1 || hours > kHourShiftMax)
        return false;
    const qint64 rest = diff - hours * hour;
    return (rest < 0 ? -rest : rest) <= kTimeSlackMs;
}

QString skipReasonName(SkipReason reason)
{
    switch (reason) {
    case SkipReason::TooBig:
        return QStringLiteral("too-big");
    case SkipReason::BadName:
        return QStringLiteral("bad-name");
    case SkipReason::NameClash:
        return QStringLiteral("name-clash");
    case SkipReason::TypeClash:
        return QStringLiteral("type-clash");
    case SkipReason::Link:
        return QStringLiteral("link");
    case SkipReason::Unreadable:
        return QStringLiteral("unreadable");
    case SkipReason::ConvertClash:
        return QStringLiteral("convert-clash");
    case SkipReason::NoConverter:
        return QStringLiteral("no-converter");
    }
    return QStringLiteral("unreadable");
}

bool PlannedFile::operator==(const PlannedFile &other) const
{
    return path == other.path && sourcePath == other.sourcePath && size == other.size &&
           modified == other.modified && oldPath == other.oldPath && oldSize == other.oldSize &&
           oldModified == other.oldModified && key == other.key &&
           libraryPath == other.libraryPath && cached == other.cached &&
           estimated == other.estimated;
}

bool PlannedRename::operator==(const PlannedRename &other) const
{
    return from == other.from && newName == other.newName;
}

bool PlannedRemoval::operator==(const PlannedRemoval &other) const
{
    return path == other.path && isFolder == other.isFolder && size == other.size &&
           files == other.files;
}

bool PlannedLeftover::operator==(const PlannedLeftover &other) const
{
    return path == other.path && size == other.size;
}

bool PlannedSkip::operator==(const PlannedSkip &other) const
{
    return path == other.path && reason == other.reason;
}

bool SyncPlan::operator==(const SyncPlan &other) const
{
    return playlists == other.playlists && playlistsError == other.playlistsError &&
           playlistsLeftOut == other.playlistsLeftOut && copies == other.copies &&
           replaces == other.replaces && renames == other.renames && folders == other.folders &&
           removals == other.removals && leftovers == other.leftovers && skipped == other.skipped &&
           same == other.same && bytesToSend == other.bytesToSend &&
           ipodUnreadable == other.ipodUnreadable && database == other.database;
}

bool SyncPlan::isEmpty() const
{
    return copies.isEmpty() && replaces.isEmpty() && renames.isEmpty() && folders.isEmpty() &&
           removals.isEmpty() && leftovers.isEmpty() && !database;
}

int SyncPlan::skippedCount(SkipReason reason) const
{
    int count = 0;
    for (const PlannedSkip &skip : skipped) {
        if (skip.reason == reason)
            ++count;
    }
    return count;
}

int SyncPlan::toConvert() const
{
    int count = 0;
    for (const QList<PlannedFile> &list : {copies, replaces}) {
        for (const PlannedFile &file : list)
            count += !file.key.isEmpty() && !file.cached;
    }
    return count;
}

bool SyncPlan::hasEstimate() const
{
    for (const QList<PlannedFile> &list : {copies, replaces}) {
        for (const PlannedFile &file : list) {
            if (file.estimated)
                return true;
        }
    }
    return false;
}

int SyncPlan::removedFiles() const
{
    int count = 0;
    for (const PlannedRemoval &removal : removals) {
        if (!removal.isFolder)
            ++count;
    }
    return count;
}

namespace {

PlannedFile planned(const SyncEntry &entry)
{
    PlannedFile file;
    file.path = entry.path;
    file.sourcePath = entry.sourcePath;
    file.size = entry.size;
    file.modified = entry.modified;
    file.key = entry.convertKey;
    file.libraryPath = entry.libraryPath;
    if (!file.key.isEmpty()) {
        file.cached = QFile::exists(entry.sourcePath);
        file.estimated = !entry.sizeKnown;
    }
    return file;
}

} // namespace

SyncPlan planSync(const SyncListing &library, const SyncListing &ipod, bool mirror)
{
    SyncPlan plan;
    // A library that could not be read says nothing about what to remove.
    if (!library.readable)
        mirror = false;
    plan.ipodUnreadable = static_cast<int>(ipod.unreadable.size());

    const QList<SyncEntry> libEntries = sorted(library.entries);
    const QList<SyncEntry> ipodEntries = sorted(ipod.entries);

    // The iPod side: part files apart, `<name>.tacetos-case` entries only when no regular
    // entry has their name.
    QHash<QString, int> ipodIndex;
    QList<int> ipodUsed; // indexes, in the order of the paths
    QSet<int> caseLeftover;
    for (int i = 0; i < ipodEntries.size(); ++i) {
        const SyncEntry &entry = ipodEntries.at(i);
        const QString real = entry.realPath.isEmpty() ? entry.path : entry.realPath;
        if (isPartFile(entry)) {
            plan.leftovers.append({real, entry.size});
            continue;
        }
        if (entryName(real).endsWith(kCaseSuffix))
            caseLeftover.insert(i);
        else
            ipodIndex.insert(foldKey(entry.path), i);
    }
    for (int i = 0; i < ipodEntries.size(); ++i) {
        if (!caseLeftover.contains(i))
            continue;
        const QString key = foldKey(ipodEntries.at(i).path);
        if (ipodIndex.contains(key))
            caseLeftover.remove(i); // would clash with the regular entry: left alone
        else
            ipodIndex.insert(key, i);
    }
    for (int i = 0; i < ipodEntries.size(); ++i) {
        if (!isPartFile(ipodEntries.at(i)) &&
            ipodIndex.value(foldKey(ipodEntries.at(i).path), -1) == i)
            ipodUsed.append(i);
    }
    std::sort(plan.leftovers.begin(), plan.leftovers.end(),
              [](const PlannedLeftover &a, const PlannedLeftover &b) {
                  return pathLess(a.path, b.path);
              });

    QHash<QString, const SyncEntry *> libByKey;
    for (const SyncEntry &entry : libEntries)
        libByKey.insert(foldKey(entry.path), &entry);

    // Section 4: what is sent.
    QSet<QString> skippedFolders;
    QSet<QString> seen;
    QHash<QString, const SyncEntry *> accepted; // library entries that have a match
    QSet<QString> replacedKeys;
    for (const SyncEntry &entry : libEntries) {
        const QString key = foldKey(entry.path);
        if (isUnder(key, skippedFolders))
            continue;
        const QString name = entryName(entry.path);
        const bool playlists = foldKey(firstComponent(entry.path)) == QLatin1String("playlists");
        const auto skip = [&](SkipReason reason) {
            plan.skipped.append({entry.path, reason});
            if (entry.isFolder)
                skippedFolders.insert(key);
        };
        // The file that wins has the same iPod name: this one does not take it.
        if (entry.convertClash) {
            plan.skipped.append({entry.libraryPath, SkipReason::ConvertClash});
            continue;
        }
        // Not sent, and its copy of an earlier sync is not removed (it stays in `libByKey`).
        if (entry.noConverter) {
            plan.skipped.append({entry.libraryPath, SkipReason::NoConverter});
            continue;
        }
        if (badName(name)) {
            skip(SkipReason::BadName);
            continue;
        }
        if (!entry.isFolder && entry.size >= kFat32FileMax) {
            skip(SkipReason::TooBig);
            continue;
        }
        if (seen.contains(key)) {
            skip(SkipReason::NameClash);
            continue;
        }
        int match = ipodIndex.value(key, -1);
        if (match >= 0 && ipodEntries.at(match).isFolder != entry.isFolder) {
            if (!mirror || playlists) {
                skip(SkipReason::TypeClash);
                continue;
            }
            match = -1; // the mirror removes the other one
        }
        seen.insert(key);
        if (match < 0) {
            if (entry.isFolder) {
                plan.folders.append(entry.path);
            } else {
                plan.copies.append(planned(entry));
                plan.bytesToSend += entry.size;
            }
            continue;
        }
        accepted.insert(key, &entry);
        if (entry.isFolder)
            continue;
        const SyncEntry &old = ipodEntries.at(match);
        // The size of a copy never made is not known: the times alone decide (section 17.4).
        if ((!entry.sizeKnown || old.size == entry.size) &&
            sameTime(old.modified, entry.modified)) {
            ++plan.same;
            if (!entry.convertKey.isEmpty())
                plan.sameKeys.append(entry.convertKey);
            continue;
        }
        const QString oldName = caseLeftover.contains(match) ? name : entryName(old.path);
        PlannedFile file = planned(entry);
        file.oldPath = joinPath(parentPath(entry.path), oldName);
        file.oldSize = old.size;
        file.oldModified = old.modified;
        plan.replaces.append(file);
        plan.bytesToSend += entry.size;
        if (!caseLeftover.contains(match))
            replacedKeys.insert(key);
    }

    // Skipped for what the walk of the library could not follow or read.
    for (const QString &path : library.links) {
        if (!isUnder(foldKey(path), skippedFolders))
            plan.skipped.append({path, SkipReason::Link});
    }
    for (const QString &path : library.unreadable) {
        if (!isUnder(foldKey(path), skippedFolders))
            plan.skipped.append({path, SkipReason::Unreadable});
    }
    std::stable_sort(
        plan.skipped.begin(), plan.skipped.end(),
        [](const PlannedSkip &a, const PlannedSkip &b) { return pathLess(a.path, b.path); });

    // Section 4.4 and 4.6: the renames, parents first, each one with its parents renamed.
    {
        QHash<QString, QString> finalPath;
        QList<QPair<QString, PlannedRename>> renames;
        for (const int i : ipodUsed) {
            const SyncEntry &entry = ipodEntries.at(i);
            const QString key = foldKey(entry.path);
            const QString parent = parentPath(entry.path);
            const QString parentFinal = finalPath.value(foldKey(parent), parent);
            const QString real = entry.realPath.isEmpty() ? entry.path : entry.realPath;
            const QString realName = entryName(real);
            QString finalName = entryName(entry.path);
            const auto libMatch = accepted.constFind(key);
            if (libMatch != accepted.constEnd() && !replacedKeys.contains(key))
                finalName = entryName((*libMatch)->path);
            finalPath.insert(key, joinPath(parentFinal, finalName));
            if (finalName != realName)
                renames.append({joinPath(parentFinal, finalName),
                                {joinPath(parentFinal, realName), finalName}});
        }
        std::stable_sort(renames.begin(), renames.end(),
                         [](const auto &a, const auto &b) { return pathLess(a.first, b.first); });
        for (const auto &rename : renames)
            plan.renames.append(rename.second);
    }

    // Section 4.6 and 7.1: the removals of the mirror.
    if (mirror) {
        QSet<QString> libraryProtected; // links and unreadable folders of the library
        for (const QString &path : library.links)
            libraryProtected.insert(foldKey(path));
        for (const QString &path : library.unreadable)
            libraryProtected.insert(foldKey(path));
        QSet<QString> keptFolders; // the unreadable iPod folders and every folder above them
        for (const QString &path : ipod.unreadable) {
            QString key = foldKey(path);
            keptFolders.insert(key);
            while (key.contains(QLatin1Char('/'))) {
                key = key.left(key.lastIndexOf(QLatin1Char('/')));
                keptFolders.insert(key);
            }
        }
        QList<PlannedRemoval> files;
        QList<const SyncEntry *> folderCandidates;
        for (const int i : ipodUsed) {
            const SyncEntry &entry = ipodEntries.at(i);
            if (!entry.path.contains(QLatin1Char('/')) || caseLeftover.contains(i))
                continue;
            // Of `Playlists/`, only a playlist the app wrote is ever removed.
            const bool playlists =
                foldKey(firstComponent(entry.path)) == QLatin1String("playlists");
            if (playlists && (entry.isFolder || !entry.appMade))
                continue;
            const QString key = foldKey(entry.path);
            const auto lib = libByKey.constFind(key);
            if (lib != libByKey.constEnd() && (*lib)->isFolder == entry.isFolder)
                continue;
            if (isUnder(key, libraryProtected))
                continue;
            const QString real = entry.realPath.isEmpty() ? entry.path : entry.realPath;
            if (entry.isFolder) {
                folderCandidates.append(&entry);
                continue;
            }
            if (!playlists && isKept(entryName(entry.path))) {
                QString up = key;
                while (up.contains(QLatin1Char('/'))) {
                    up = up.left(up.lastIndexOf(QLatin1Char('/')));
                    keptFolders.insert(up);
                }
                continue;
            }
            files.append({real, false, entry.size, 0});
        }
        std::stable_sort(files.begin(), files.end(),
                         [](const PlannedRemoval &a, const PlannedRemoval &b) {
                             return pathLess(a.path, b.path);
                         });
        QList<PlannedRemoval> folders;
        for (const SyncEntry *entry : folderCandidates) {
            const QString key = foldKey(entry->path);
            if (keptFolders.contains(key))
                continue;
            const QString real = entry->realPath.isEmpty() ? entry->path : entry->realPath;
            int count = 0;
            for (const PlannedRemoval &file : files) {
                if (file.path.startsWith(real + QLatin1Char('/'), Qt::CaseInsensitive))
                    ++count;
            }
            folders.append({real, true, 0, count});
        }
        std::stable_sort(folders.begin(), folders.end(),
                         [](const PlannedRemoval &a, const PlannedRemoval &b) {
                             const int da = depth(a.path);
                             const int db = depth(b.path);
                             return da != db ? da > db : pathLess(a.path, b.path);
                         });
        plan.removals = files + folders;
    }
    return plan;
}

bool PlaylistLeftOut::operator==(const PlaylistLeftOut &other) const
{
    return name == other.name && missing == other.missing && notSent == other.notSent &&
           tooLong == other.tooLong;
}

namespace {

bool isIpodPlaylist(const QString &path)
{
    return foldKey(parentPath(path)) == QLatin1String("playlists") &&
           path.endsWith(QLatin1String(".m3u8"), Qt::CaseInsensitive);
}

} // namespace

SyncPlan planWithPlaylists(const SyncListing &library, const SyncListing &ipod, bool mirror,
                           const PlaylistSources &sources)
{
    if (sources.stagingFolder.isEmpty() || !library.readable)
        return planSync(library, ipod, mirror);
    const auto failed = [](const QString &error) {
        SyncPlan plan;
        plan.playlistsError = error.isEmpty() ? QStringLiteral("unknown error") : error;
        return plan;
    };
    const playlists::CollectResult collected =
        playlists::collectPlaylists(sources.libraryRoot, sources.cacheFile);
    if (!collected.ok)
        return failed(collected.error);

    // The tracks the sync sends: every file of the library side that is not skipped.
    QSet<QString> skipped;
    const SyncPlan first = planSync(library, ipod, mirror);
    for (const PlannedSkip &skip : first.skipped) {
        // Those two are told by their entry: the name of a clash is the one of the winner.
        if (skip.reason != SkipReason::ConvertClash && skip.reason != SkipReason::NoConverter)
            skipped.insert(foldKey(skip.path));
    }
    QHash<QString, QString> ipodPaths;
    for (const SyncEntry &entry : library.entries) {
        const QString key = foldKey(entry.path);
        // The playlists name the tracks as the library does, and use the iPod names.
        if (!entry.isFolder && !entry.convertClash && !entry.noConverter &&
            !skipped.contains(key) && !isUnder(key, skipped))
            ipodPaths.insert(entry.libraryPath.isEmpty() ? entry.path : entry.libraryPath,
                             entry.path);
    }

    QStringList taken;
    for (const SyncEntry &entry : ipod.entries) {
        if (!entry.appMade && foldKey(parentPath(entry.path)) == QLatin1String("playlists"))
            taken.append(entryName(entry.path));
    }

    const QList<playlists::IpodPlaylist> built =
        playlists::buildIpodPlaylists(collected.playlists, ipodPaths, taken);
    const playlists::StageResult staged = playlists::stagePlaylists(sources.stagingFolder, built);
    if (!staged.ok)
        return failed(staged.error);

    SyncListing full = library;
    for (const playlists::StagedPlaylist &file : staged.files) {
        SyncEntry entry;
        entry.path = QStringLiteral("Playlists/") + file.name;
        entry.size = file.size;
        entry.modified = file.modified;
        entry.sourcePath = file.file;
        full.entries.append(entry);
    }
    SyncPlan plan = planSync(full, ipod, mirror);
    plan.playlists = static_cast<int>(built.size());
    for (const playlists::IpodPlaylist &playlist : built) {
        if (playlist.leftOut() > 0)
            plan.playlistsLeftOut.append(
                {playlist.name, playlist.missing, playlist.notSent, playlist.tooLong});
    }
    return plan;
}

QString playlistsLogText(const SyncPlan &plan)
{
    int sent = 0, removed = 0, missing = 0, notSent = 0, tooLong = 0;
    for (const QList<PlannedFile> &list : {plan.copies, plan.replaces}) {
        for (const PlannedFile &file : list)
            sent += isIpodPlaylist(file.path);
    }
    for (const PlannedRemoval &removal : plan.removals)
        removed += !removal.isFolder && isIpodPlaylist(removal.path);
    for (const PlaylistLeftOut &left : plan.playlistsLeftOut) {
        missing += left.missing;
        notSent += left.notSent;
        tooLong += left.tooLong;
    }
    if (plan.playlists == 0 && removed == 0)
        return {};
    return QStringLiteral("playlists: %1 sent, %2 unchanged, %3 removed, %4 missing, "
                          "%5 not sent, %6 too long")
        .arg(sent)
        .arg(qMax(0, plan.playlists - sent))
        .arg(removed)
        .arg(missing)
        .arg(notSent)
        .arg(tooLong);
}

SpaceCheck checkSpace(const SyncPlan &plan, qint64 freeBytes, qint64 clusterSize)
{
    const qint64 cluster = clusterSize > 0 ? clusterSize : kClusterDefault;
    SpaceCheck check;
    check.free = freeBytes;
    // A plan that writes nothing always fits: a full iPod that is up to date is not `no-space`.
    if (plan.copies.isEmpty() && plan.replaces.isEmpty() && plan.folders.isEmpty()) {
        check.fits = true;
        return check;
    }
    check.margin = kSpaceMargin;
    for (const PlannedFile &file : plan.copies)
        check.needed += roundUp(file.size, cluster);
    for (const PlannedFile &file : plan.replaces) {
        const qint64 size = roundUp(file.size, cluster);
        const qint64 oldSize = roundUp(file.oldSize, cluster);
        check.needed += size - oldSize;
        // The new file and the old one are both there for a moment: the larger of the two.
        check.peak = std::max(check.peak, std::max(size, oldSize));
    }
    check.needed += cluster * plan.folders.size();
    for (const PlannedRemoval &removal : plan.removals)
        check.needed -= roundUp(removal.size, cluster);
    for (const PlannedLeftover &leftover : plan.leftovers)
        check.needed -= roundUp(leftover.size, cluster);
    const qint64 total = check.needed + check.peak + check.margin;
    check.fits = total <= freeBytes;
    check.missing = check.fits ? 0 : total - freeBytes;
    return check;
}

bool sameRemovals(const SyncPlan &a, const SyncPlan &b)
{
    if (a.removals.size() != b.removals.size())
        return false;
    for (qsizetype i = 0; i < a.removals.size(); ++i) {
        if (a.removals.at(i).path != b.removals.at(i).path ||
            a.removals.at(i).isFolder != b.removals.at(i).isFolder)
            return false;
    }
    return true;
}

QString planLogText(const SyncPlan &plan, bool mirror)
{
    return QStringLiteral("plan: %1 to copy, %2 to replace, %3 to remove, %4 renamed, %5 folders, "
                          "%6 skipped, %7 same, %8 bytes, mirror %9")
        .arg(plan.copies.size())
        .arg(plan.replaces.size())
        .arg(plan.removedFiles())
        .arg(plan.renames.size())
        .arg(plan.folders.size())
        .arg(plan.skipped.size())
        .arg(plan.same)
        .arg(plan.bytesToSend)
        .arg(mirror ? QStringLiteral("on") : QStringLiteral("off"));
}

QString convertLogText(const SyncPlan &plan)
{
    int toConvert = 0, cached = 0;
    qint64 estimated = 0;
    bool any = !plan.sameKeys.isEmpty();
    for (const QList<PlannedFile> &list : {plan.copies, plan.replaces}) {
        for (const PlannedFile &file : list) {
            if (file.key.isEmpty())
                continue;
            any = true;
            file.cached ? ++cached : ++toConvert;
            if (file.estimated)
                estimated += file.size;
        }
    }
    if (!any)
        return {};
    return QStringLiteral("convert: %1 to convert, %2 in cache, %3 bytes estimated")
        .arg(toConvert)
        .arg(cached)
        .arg(estimated);
}

QString skippedLogText(const SyncPlan &plan)
{
    QStringList parts;
    for (const SkipReason reason : {SkipReason::TooBig, SkipReason::BadName, SkipReason::NameClash,
                                    SkipReason::TypeClash, SkipReason::Link, SkipReason::Unreadable,
                                    SkipReason::ConvertClash, SkipReason::NoConverter}) {
        const int count = plan.skippedCount(reason);
        if (count > 0)
            parts.append(QStringLiteral("%1 %2").arg(count).arg(skipReasonName(reason)));
    }
    return parts.isEmpty() ? QString()
                           : QStringLiteral("skipped: ") + parts.join(QStringLiteral(", "));
}

} // namespace tacetos::sync
