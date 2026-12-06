// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "spaceusage.h"

#include <QDir>
#include <QFileInfo>
#include <algorithm>

namespace tacetos::device {

namespace {

bool cancelled(const std::atomic_bool *cancel)
{
    return cancel && cancel->load();
}

bool isMusicFolder(const QString &name)
{
    static const QStringList names = {QStringLiteral("music"), QStringLiteral("podcasts"),
                                      QStringLiteral("audiobooks"), QStringLiteral("playlists")};
    return names.contains(name.toLower());
}

bool isPhoto(const QString &fileName)
{
    static const QStringList extensions = {QStringLiteral("jpg"), QStringLiteral("jpeg"),
                                           QStringLiteral("png"), QStringLiteral("bmp"),
                                           QStringLiteral("gif")};
    return extensions.contains(QFileInfo(fileName).suffix().toLower());
}

constexpr QDir::Filters kFilters =
    QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden | QDir::NoSymLinks;

// Adds the files under `path` to `into`. `asMusic`: every file counts as music. Returns false
// when the walk was cancelled.
bool walk(const QString &path, bool asMusic, const std::atomic_bool *cancel, qint64 &music,
          qint64 &photos)
{
    const QFileInfoList entries = QDir(path).entryInfoList(kFilters);
    for (const QFileInfo &entry : entries) {
        if (cancelled(cancel))
            return false;
        if (entry.isDir()) {
            if (!walk(entry.absoluteFilePath(), asMusic, cancel, music, photos))
                return false;
        } else if (asMusic) {
            music += entry.size();
        } else if (isPhoto(entry.fileName())) {
            photos += entry.size();
        }
    }
    return true;
}

} // namespace

SpaceUsage combineSpace(qint64 total, qint64 free, const WalkedSizes &walked)
{
    SpaceUsage usage;
    usage.total = std::max<qint64>(0, total);
    usage.free = std::clamp<qint64>(free, 0, usage.total);
    const qint64 used = usage.total - usage.free;
    qint64 music = std::max<qint64>(0, walked.music);
    qint64 photos = std::max<qint64>(0, walked.photos);
    if (music + photos > used) {
        photos = std::max<qint64>(0, used - music);
        music = std::min(music, used);
    }
    usage.music = music;
    usage.photos = photos;
    usage.other = std::max<qint64>(0, used - music - photos);
    return usage;
}

std::optional<WalkedSizes> walkVolume(const QString &mountPoint, const QStringList &firmwareFolders,
                                      const std::atomic_bool *cancel)
{
    QStringList skipped = {QStringLiteral("ipod_control")};
    for (const QString &folder : firmwareFolders)
        skipped << folder.toLower();

    WalkedSizes sizes;
    const QFileInfoList entries = QDir(mountPoint).entryInfoList(kFilters);
    for (const QFileInfo &entry : entries) {
        if (cancelled(cancel))
            return std::nullopt;
        const QString name = entry.fileName();
        if (entry.isDir()) {
            if (skipped.contains(name.toLower()))
                continue;
            if (!walk(entry.absoluteFilePath(), isMusicFolder(name), cancel, sizes.music,
                      sizes.photos))
                return std::nullopt;
        } else if (isPhoto(name)) {
            sizes.photos += entry.size();
        }
    }
    if (cancelled(cancel))
        return std::nullopt;
    return sizes;
}

std::optional<SpaceUsage> computeSpace(const QString &mountPoint, qint64 total, qint64 free,
                                       const QStringList &firmwareFolders,
                                       const std::atomic_bool *cancel)
{
    const std::optional<WalkedSizes> walked = walkVolume(mountPoint, firmwareFolders, cancel);
    if (!walked)
        return std::nullopt;
    return combineSpace(total, free, *walked);
}

} // namespace tacetos::device
