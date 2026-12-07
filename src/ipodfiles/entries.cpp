// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "entries.h"

#include "filesconstants.h"

#include <walk.h>

namespace tacetos::ipodfiles {

namespace {

QStringList areaFolders()
{
    return {library::areaFolder(library::Area::Music), library::areaFolder(library::Area::Podcasts),
            library::areaFolder(library::Area::Audiobooks)};
}

} // namespace

EntryKind classify(const QString &relativePath, const QStringList &firmwareFolders)
{
    const QStringList parts = relativePath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.isEmpty())
        return EntryKind::Normal;
    const QString &top = parts.first();
    if (firmwareFolders.contains(top, Qt::CaseInsensitive))
        return EntryKind::Firmware;
    if (protectedRoot().contains(top, Qt::CaseInsensitive))
        return EntryKind::Protected;
    if (parts.size() == 1 && (areaFolders().contains(top, Qt::CaseInsensitive) ||
                              top.compare(QLatin1String("Playlists"), Qt::CaseInsensitive) == 0))
        return EntryKind::AreaFolder;
    return EntryKind::Normal;
}

bool isHidden(const QFileInfo &info)
{
    return info.fileName().startsWith(QLatin1Char('.')) || info.isHidden();
}

QString mirroredArea(const QString &relativePath)
{
    const QString top = relativePath.section(QLatin1Char('/'), 0, 0);
    for (const QString &area : areaFolders()) {
        if (area.compare(top, Qt::CaseInsensitive) == 0)
            return area;
    }
    return {};
}

} // namespace tacetos::ipodfiles
