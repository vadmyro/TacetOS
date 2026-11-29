// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "watcher.h"

#include "walk.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <algorithm>

namespace tacetos::library {

namespace {

// `folder` and the folders below it, as absolute paths.
void collect(const QString &folder, QStringList &out)
{
    out.append(folder);
    const QFileInfoList children =
        QDir(folder).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &child : children) {
        if (child.isSymLink() || child.fileName().startsWith(QLatin1Char('.')))
            continue;
        collect(child.absoluteFilePath(), out);
    }
}

} // namespace

QString scanReasonName(ScanReason reason)
{
    switch (reason) {
    case ScanReason::Start:
        return QStringLiteral("start");
    case ScanReason::Folder:
        return QStringLiteral("folder");
    case ScanReason::Watch:
        return QStringLiteral("watch");
    case ScanReason::Window:
        return QStringLiteral("window");
    case ScanReason::Own:
        return QStringLiteral("own");
    case ScanReason::Request:
        return QStringLiteral("request");
    }
    return QStringLiteral("request");
}

LibraryWatcher::LibraryWatcher(QObject *parent)
    : QObject(parent), m_clock([] { return QDateTime::currentMSecsSinceEpoch(); })
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(kWatchDebounceMs);
    connect(&m_debounce, &QTimer::timeout, this, [this] { ask(ScanReason::Watch); });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { changed(); });
}

QStringList LibraryWatcher::foldersFor(const QString &root, int maxFolders, bool *cut)
{
    QStringList folders;
    if (!QFileInfo(root).isDir())
        return folders;
    const QDir dir(root);
    folders.append(dir.absolutePath());
    for (const Area area : {Area::Inbox, Area::Music, Area::Podcasts, Area::Audiobooks}) {
        const QFileInfo info(dir.filePath(areaFolder(area)));
        if (info.isSymLink() || !info.isDir())
            continue;
        // Only the inbox is watched below its first level.
        if (area == Area::Inbox)
            collect(info.absoluteFilePath(), folders);
        else
            folders.append(info.absoluteFilePath());
    }
    std::sort(folders.begin(), folders.end());
    const bool tooMany = folders.size() > maxFolders;
    if (tooMany)
        folders = folders.mid(0, maxFolders);
    if (cut)
        *cut = tooMany;
    return folders;
}

void LibraryWatcher::setRoot(const QString &root)
{
    m_root = root;
    m_debounce.stop();
    m_lastScanEnd = -1;
    rebuild();
}

void LibraryWatcher::rebuild()
{
    if (!m_watched.isEmpty())
        m_watcher.removePaths(m_watched);
    m_watched.clear();
    if (m_root.isEmpty())
        return;

    bool cut = false;
    const QStringList wanted = foldersFor(m_root, m_maxFolders, &cut);
    if (cut) {
        emit logLine(journal::Level::Warning,
                     QStringLiteral("watch: limit of %1 folders reached").arg(m_maxFolders));
    }
    const QStringList refused = m_watcher.addPaths(wanted);
    for (const QString &folder : wanted) {
        if (!refused.contains(folder))
            m_watched.append(folder);
    }
    if (!refused.isEmpty()) {
        emit logLine(journal::Level::Warning,
                     QStringLiteral("watch: %1 folders could not be watched").arg(refused.size()));
    }
}

// Each change restarts the timer: a copy of 500 files gives one scan.
void LibraryWatcher::changed()
{
    if (!m_root.isEmpty())
        m_debounce.start();
}

void LibraryWatcher::ask(ScanReason reason)
{
    emit scanWanted(scanReasonName(reason));
}

// For an `unavailable` library, `window` and `request` look at the root again.
bool LibraryWatcher::rootBack()
{
    if (!QFileInfo(m_root).isDir())
        return false;
    m_unavailable = false;
    rebuild();
    emit folderBack();
    return true;
}

void LibraryWatcher::trigger(ScanReason reason)
{
    if (m_root.isEmpty())
        return;
    if (reason == ScanReason::Request && m_unavailable && !rootBack())
        return;
    ask(reason);
}

void LibraryWatcher::windowActivated()
{
    if (m_root.isEmpty())
        return;
    if (m_unavailable) {
        if (rootBack())
            ask(ScanReason::Window);
        return;
    }
    if (m_lastScanEnd < 0 || m_clock() - m_lastScanEnd > qint64(m_rescanAfterS) * 1000)
        ask(ScanReason::Window);
}

void LibraryWatcher::scanEnded()
{
    m_lastScanEnd = m_clock();
    if (!m_unavailable)
        rebuild();
}

} // namespace tacetos::library
