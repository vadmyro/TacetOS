// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "sources.h"

#include "converter.h"

#include <QDir>
#include <QFileInfo>
#include <algorithm>

namespace tacetos::sync {

namespace {

Probe probeOf(const QString &key, const QString &file, ConvertCache &cache)
{
    if (const std::optional<Probe> kept = cache.entry(key).probe)
        return *kept;
    const Probe probe = probeFile(file);
    cache.setProbe(key, probe);
    return probe;
}

} // namespace

QSet<QString> applyConversion(SyncListing &library, const QString &root, ConvertCache &cache,
                              const SourceOptions &options)
{
    QSet<QString> live;
    QList<NamedFile> named;
    QList<qsizetype> converted;
    for (qsizetype i = 0; i < library.entries.size(); ++i) {
        SyncEntry &entry = library.entries[i];
        if (entry.isFolder || entry.path.startsWith(QLatin1String("Playlists/")))
            continue;
        const QString extension = QFileInfo(entry.path).suffix();
        const QString file = QDir(root).filePath(entry.path);
        const QString key = convertKey(entry.path, entry.size, entry.modified);

        // What a sync with the box on would convert: its copies stay in the cache.
        Probe probe;
        if (needsProbe(extension, true))
            probe = probeOf(key, file, cache);
        if (convertReason(extension, probe, true) != ConvertReason::None)
            live.insert(key);

        if (!needsProbe(extension, options.saveSpace))
            probe = {};
        const bool convert =
            convertReason(extension, probe, options.saveSpace) != ConvertReason::None;
        named.append({entry.path, convert});
        if (!convert)
            continue;

        const qint64 known = cache.entry(key).size;
        entry.sizeKnown = known >= 0;
        if (entry.sizeKnown) {
            entry.size = known;
        } else {
            const Probe duration = probeOf(key, file, cache);
            entry.size = estimateSize(duration.durationMs, entry.size);
        }
        entry.convertKey = key;
        entry.libraryPath = entry.path;
        entry.path = ipodName(entry.path);
        entry.sourcePath = cache.filePath(key);
        converted.append(i);
    }

    const QSet<QString> clashes = convertClashes(named);
    for (const qsizetype i : std::as_const(converted)) {
        SyncEntry &entry = library.entries[i];
        entry.convertClash = clashes.contains(entry.libraryPath);
        entry.noConverter = !entry.convertClash && !options.converterFound;
    }
    std::stable_sort(
        library.entries.begin(), library.entries.end(),
        [](const SyncEntry &a, const SyncEntry &b) { return pathLess(a.path, b.path); });
    return live;
}

} // namespace tacetos::sync
