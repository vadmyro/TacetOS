// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "duplicates.h"

#include "cache.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace tacetos::import {

bool sameContent(QIODevice &a, QIODevice &b, qint64 block, const std::function<bool()> &stop)
{
    for (;;) {
        if (stop && stop())
            return false;
        const QByteArray left = a.read(block);
        const QByteArray right = b.read(block);
        if (left != right)
            return false;
        if (left.isEmpty())
            return a.atEnd() && b.atEnd();
    }
}

bool sameFileContent(const QString &a, const QString &b, qint64 block,
                     const std::function<bool()> &stop)
{
    QFile left(a);
    QFile right(b);
    if (!left.open(QIODevice::ReadOnly) || !right.open(QIODevice::ReadOnly))
        return false;
    if (left.size() != right.size())
        return false;
    return sameContent(left, right, block, stop);
}

DuplicateFinder::DuplicateFinder(const QString &root) : m_root(root) {}

bool DuplicateFinder::loadCache(const QString &cacheFile, QString *error)
{
    if (!QFileInfo::exists(cacheFile)) {
        if (error)
            *error = QStringLiteral("no cache");
        return false;
    }
    library::LibraryCache cache;
    if (!cache.openReader(cacheFile)) {
        if (error)
            *error = cache.lastError();
        return false;
    }
    const QList<library::CachedTrack> tracks = cache.tracks();
    for (const library::CachedTrack &track : tracks)
        add(track.path, track.info.size);
    return true;
}

void DuplicateFinder::add(const QString &path, qint64 size)
{
    m_bySize[size] << path;
    ++m_count;
}

QString DuplicateFinder::findSame(const QString &file, const std::function<bool()> &stop) const
{
    const QFileInfo info(file);
    if (!info.isFile())
        return {};
    const auto it = m_bySize.constFind(info.size());
    if (it == m_bySize.cend())
        return {};
    const QDir root(m_root);
    for (const QString &candidate : it.value()) {
        const QString absolute = root.filePath(candidate);
        if (QFileInfo(absolute) == info)
            continue;
        if (sameFileContent(file, absolute, kCompareBlock, stop))
            return candidate;
        if (stop && stop())
            return {};
    }
    return {};
}

} // namespace tacetos::import
