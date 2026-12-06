// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "listing.h"

#include "libraryconstants.h"
#include "syncconstants.h"
#include "walk.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <m3u.h>
#include <playlistconstants.h>

namespace tacetos::sync {

namespace {

// The four areas of the sync: the inbox of the library is not one of them, `Playlists` is.
QStringList areaFolders()
{
    return {library::areaFolder(library::Area::Music), library::areaFolder(library::Area::Podcasts),
            library::areaFolder(library::Area::Audiobooks), QStringLiteral("Playlists")};
}

bool canList(const QFileInfo &folder)
{
    if (!folder.isReadable())
        return false;
#ifndef Q_OS_WIN
    if (!folder.isExecutable())
        return false;
#endif
    return true;
}

bool leftOutOfLibrary(const QString &name)
{
    if (name.startsWith(QLatin1Char('.')))
        return true;
    if (name.compare(QLatin1String("Thumbs.db"), Qt::CaseInsensitive) == 0 ||
        name.compare(QLatin1String("desktop.ini"), Qt::CaseInsensitive) == 0)
        return true;
    return name.endsWith(library::kRenameTemporarySuffix);
}

class LibraryWalker
{
public:
    explicit LibraryWalker(SyncListing &out) : m_out(out) {}

    void walk(const QString &absolute, const QString &relative)
    {
        const QFileInfo folder(absolute);
        if (!canList(folder)) {
            m_out.unreadable.append(relative);
            return;
        }
        const QFileInfoList entries = QDir(absolute).entryInfoList(
            QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::NoSort);
        for (const QFileInfo &entry : entries) {
            const QString name = entry.fileName();
            if (leftOutOfLibrary(name))
                continue;
            const QString childRelative = relative + QLatin1Char('/') + name;
            if (entry.isSymLink()) {
                m_out.links.append(childRelative);
                continue;
            }
            SyncEntry item;
            item.path = childRelative;
            if (entry.isDir()) {
                item.isFolder = true;
                m_out.entries.append(item);
                walk(entry.absoluteFilePath(), childRelative);
            } else if (entry.isFile()) {
                item.size = entry.size();
                item.modified = entry.lastModified().toMSecsSinceEpoch();
                item.sourcePath = entry.absoluteFilePath();
                m_out.entries.append(item);
            }
        }
    }

private:
    SyncListing &m_out;
};

// Playlists section 7.4 step 1. A file that cannot be read is not app-made.
bool isAppPlaylist(const QString &path, const QString &absolute)
{
    if (parentPath(path).compare(QLatin1String("Playlists"), Qt::CaseInsensitive) != 0 ||
        !path.endsWith(QLatin1String(".m3u8"), Qt::CaseInsensitive))
        return false;
    QFile file(absolute);
    return file.open(QIODevice::ReadOnly) &&
           playlists::hasAppMark(file.read(playlists::kPlaylistMarkBytes));
}

class IpodWalker
{
public:
    explicit IpodWalker(SyncListing &out) : m_out(out) {}

    // `path` and `real` are the relative paths of the folder: the same, except under a
    // `<name>.tacetos-case` folder, where `path` has no suffix.
    void walk(const QString &absolute, const QString &path, const QString &real)
    {
        const QFileInfo folder(absolute);
        if (!canList(folder)) {
            m_out.unreadable.append(path);
            return;
        }
        const QFileInfoList entries = QDir(absolute).entryInfoList(
            QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::NoSort);
        for (const QFileInfo &entry : entries) {
            const QString name = entry.fileName();
            if (entry.isSymLink()) {
                m_out.links.append(path + QLatin1Char('/') + name);
                continue;
            }
            add(entry, path, real, name);
        }
    }

    void add(const QFileInfo &entry, const QString &parent, const QString &realParent,
             const QString &realName)
    {
        QString name = realName;
        if (name.size() > kCaseSuffix.size() && name.endsWith(kCaseSuffix))
            name.chop(kCaseSuffix.size());
        SyncEntry item;
        item.path = parent.isEmpty() ? name : parent + QLatin1Char('/') + name;
        const QString real =
            realParent.isEmpty() ? realName : realParent + QLatin1Char('/') + realName;
        if (real != item.path)
            item.realPath = real;
        if (entry.isDir()) {
            item.isFolder = true;
            m_out.entries.append(item);
            walk(entry.absoluteFilePath(), item.path, real);
        } else if (entry.isFile()) {
            item.size = entry.size();
            item.modified = entry.lastModified().toMSecsSinceEpoch();
            item.appMade = isAppPlaylist(item.path, entry.absoluteFilePath());
            m_out.entries.append(item);
        }
    }

private:
    SyncListing &m_out;
};

void sortListing(SyncListing &listing)
{
    std::sort(listing.entries.begin(), listing.entries.end(),
              [](const SyncEntry &a, const SyncEntry &b) { return pathLess(a.path, b.path); });
    std::sort(listing.links.begin(), listing.links.end(), pathLess);
    std::sort(listing.unreadable.begin(), listing.unreadable.end(), pathLess);
}

} // namespace

bool SyncEntry::operator==(const SyncEntry &other) const
{
    return path == other.path && isFolder == other.isFolder && size == other.size &&
           modified == other.modified && sourcePath == other.sourcePath &&
           realPath == other.realPath && appMade == other.appMade &&
           convertKey == other.convertKey && libraryPath == other.libraryPath &&
           sizeKnown == other.sizeKnown && convertClash == other.convertClash &&
           noConverter == other.noConverter;
}

int comparePaths(const QString &a, const QString &b)
{
    const QList<uint> left = a.toUcs4();
    const QList<uint> right = b.toUcs4();
    const auto mismatch = std::mismatch(left.begin(), left.end(), right.begin(), right.end());
    if (mismatch.first == left.end())
        return mismatch.second == right.end() ? 0 : -1;
    if (mismatch.second == right.end())
        return 1;
    return *mismatch.first < *mismatch.second ? -1 : 1;
}

QString entryName(const QString &path)
{
    return path.mid(path.lastIndexOf(QLatin1Char('/')) + 1);
}

QString parentPath(const QString &path)
{
    const qsizetype slash = path.lastIndexOf(QLatin1Char('/'));
    return slash < 0 ? QString() : path.left(slash);
}

SyncListing listLibrary(const QString &root)
{
    SyncListing listing;
    const QFileInfo rootInfo(root);
    if (!rootInfo.isDir() || !canList(rootInfo)) {
        listing.readable = false;
        return listing;
    }
    LibraryWalker walker(listing);
    for (const QString &area : areaFolders()) {
        SyncEntry entry;
        entry.path = area;
        entry.isFolder = true;
        listing.entries.append(entry);
        // The playlist folder is not sent as it is: the sync builds the iPod playlists
        // (playlists.md section 7.4).
        if (area == QLatin1String("Playlists"))
            continue;
        const QFileInfo info(QDir(root).filePath(area));
        if (info.isSymLink())
            listing.links.append(area);
        else if (info.isDir())
            walker.walk(info.absoluteFilePath(), area);
    }
    sortListing(listing);
    return listing;
}

SyncListing listIpod(const QString &mountPoint)
{
    SyncListing listing;
    const QFileInfo rootInfo(mountPoint);
    if (!rootInfo.isDir() || !canList(rootInfo)) {
        listing.readable = false;
        return listing;
    }
    // The names at the root, nothing else: a file or a folder that is not an area is never
    // opened (section 2.3).
    const QStringList names =
        QDir(mountPoint)
            .entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                       QDir::NoSort);
    IpodWalker walker(listing);
    for (const QString &area : areaFolders()) {
        QString found;
        for (const QString &name : names) {
            if (name == area) {
                found = name;
                break;
            }
            QString bare = name;
            if (bare.endsWith(kCaseSuffix))
                bare.chop(kCaseSuffix.size());
            if (found.isEmpty() && bare.compare(area, Qt::CaseInsensitive) == 0)
                found = name;
        }
        if (found.isEmpty())
            continue;
        const QFileInfo info(QDir(mountPoint).filePath(found));
        if (info.isSymLink())
            continue;
        walker.add(info, QString(), QString(), found);
    }
    sortListing(listing);
    return listing;
}

} // namespace tacetos::sync
