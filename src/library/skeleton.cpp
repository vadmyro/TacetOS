// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "skeleton.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace tacetos::library {

namespace {

const QString kInbox = QStringLiteral("To Add");
const QString kMusic = QStringLiteral("Music");
const QString kArtistTable = QStringLiteral("Artists.tsv");

// A folder at `path` made when missing. Gives false when something that is not a folder is
// there, or it cannot be made.
bool ensureFolder(const QString &path, SkeletonResult *result)
{
    if (QFileInfo(path).isDir())
        return true;
    if (QFileInfo::exists(path) || !QDir().mkpath(path)) {
        result->ok = false;
        result->error = QStringLiteral("cannot create folder");
        return false;
    }
    ++result->created;
    return true;
}

bool rootIsFolder(const QString &root, SkeletonResult *result)
{
    if (QFileInfo(root).isDir())
        return true;
    result->ok = false;
    result->error = QStringLiteral("root-missing");
    return false;
}

SkeletonResult makeEntries(const QString &root)
{
    SkeletonResult result;
    if (!rootIsFolder(root, &result))
        return result;
    const QDir dir(root);
    for (const QString &name : entryNames()) {
        const QString path = dir.filePath(name);
        if (name == kArtistTable) {
            if (QFileInfo::exists(path))
                continue;
            QFile file(path);
            if (!file.open(QIODevice::WriteOnly)) {
                result.ok = false;
                result.error = file.errorString();
                return result;
            }
            ++result.created;
        } else if (!ensureFolder(path, &result)) {
            return result;
        }
    }
    return result;
}

} // namespace

QStringList areaNames()
{
    return {kInbox, kMusic, QStringLiteral("Podcasts"), QStringLiteral("Audiobooks")};
}

QStringList entryNames()
{
    return areaNames() + QStringList{QStringLiteral("Playlists"), kArtistTable};
}

SkeletonResult createEntries(const QString &root)
{
    return makeEntries(root);
}

SkeletonResult createSkeleton(const QString &root, const LibrarySettings &settings)
{
    SkeletonResult result = makeEntries(root);
    if (!result.ok)
        return result;
    const QDir dir(root);
    for (const QString &genre : settings.genres) {
        if (!ensureFolder(dir.filePath(kMusic + QLatin1Char('/') + genre), &result))
            return result;
        for (const QString &language : settings.languages) {
            const QString path =
                dir.filePath(kInbox + QLatin1Char('/') + genre + QLatin1Char('/') + language);
            if (!ensureFolder(path, &result))
                return result;
        }
    }
    return result;
}

} // namespace tacetos::library
