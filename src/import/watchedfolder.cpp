// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "watchedfolder.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QMutexLocker>
#include <algorithm>

namespace tacetos::import {

QString watchReasonName(WatchReason reason)
{
    switch (reason) {
    case WatchReason::Start:
        return QStringLiteral("start");
    case WatchReason::Watch:
        return QStringLiteral("watch");
    case WatchReason::Window:
        return QStringLiteral("window");
    case WatchReason::Set:
        return QStringLiteral("set");
    case WatchReason::Request:
        return QStringLiteral("request");
    }
    return QString();
}

WatchedFolder::WatchedFolder(QObject *parent) : QObject(parent)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(library::kWatchDebounceMs);
    m_again.setSingleShot(true);
    connect(&m_debounce, &QTimer::timeout, this, [this] { trigger(WatchReason::Watch); });
    connect(&m_again, &QTimer::timeout, this, [this] { look(WatchReason::Watch); });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this,
            [this] { m_debounce.start(); });
}

qint64 WatchedFolder::now() const
{
    return m_clock ? m_clock() : QDateTime::currentMSecsSinceEpoch();
}

void WatchedFolder::setFolder(const QString &folder)
{
    m_folder = folder.isEmpty() ? QString() : QDir::cleanPath(folder);
    QMutexLocker lock(&m_mutex);
    m_seen.clear();
    lock.unlock();
    m_again.stop();
    m_debounce.stop();
    m_wanted = false;
    m_available = true;
    rebuild();
}

void WatchedFolder::setLibrary(const QString &root, const QString &cacheFile,
                               const QStringList &mounts)
{
    m_root = root;
    m_cacheFile = cacheFile;
    m_mounts = mounts;
}

void WatchedFolder::setReady(bool ready)
{
    m_ready = ready;
    if (!ready) {
        m_again.stop();
        m_debounce.stop();
    }
}

void WatchedFolder::setBusy(bool busy)
{
    m_busy = busy;
    if (!busy && m_wanted) {
        m_wanted = false;
        trigger(WatchReason::Watch);
    }
}

// The folder and every folder below it, hidden ones left out, cut to the limit of section 8.
void WatchedFolder::rebuild()
{
    if (!m_watched.isEmpty())
        m_watcher.removePaths(m_watched);
    m_watched.clear();
    if (m_folder.isEmpty() || !QFileInfo(m_folder).isDir())
        return;
    QStringList folders{m_folder};
    QDirIterator it(m_folder, QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks,
                    QDirIterator::Subdirectories);
    while (it.hasNext() && folders.size() < library::kWatchMaxFolders) {
        const QString path = it.next();
        const QString relative = QDir(m_folder).relativeFilePath(path);
        if (std::any_of(relative.split(QLatin1Char('/')).cbegin(),
                        relative.split(QLatin1Char('/')).cend(),
                        [](const QString &part) { return part.startsWith(QLatin1Char('.')); }))
            continue;
        folders << path;
    }
    m_watched = folders;
    m_watcher.addPaths(m_watched);
}

void WatchedFolder::windowActivated()
{
    trigger(WatchReason::Window);
}

void WatchedFolder::trigger(WatchReason reason)
{
    if (m_folder.isEmpty() || !m_ready)
        return;
    if (m_busy) {
        m_wanted = true;
        return;
    }
    if (reason == WatchReason::Window && m_lastLook >= 0 &&
        now() - m_lastLook <= qint64(m_rescanAfterS) * 1000)
        return;
    look(reason);
}

void WatchedFolder::setAvailable(bool available)
{
    if (m_available == available)
        return;
    m_available = available;
    emit availabilityChanged(available);
}

bool WatchedFolder::observe(const QFileInfo &info)
{
    const qint64 size = info.size();
    const qint64 modified = info.lastModified().toMSecsSinceEpoch();
    const qint64 current = now();
    QMutexLocker lock(&m_mutex);
    Seen &seen = m_seen[info.absoluteFilePath()];
    if (seen.size != size || seen.modified != modified) {
        seen.size = size;
        seen.modified = modified;
        seen.firstSeen = current;
        return false;
    }
    return current - seen.firstSeen >= m_settleMs && current - modified >= m_settleMs;
}

bool WatchedFolder::isSettled(const QFileInfo &info) const
{
    const qint64 modified = info.lastModified().toMSecsSinceEpoch();
    const qint64 current = now();
    QMutexLocker lock(&m_mutex);
    const auto found = m_seen.constFind(info.absoluteFilePath());
    if (found == m_seen.cend() || found->size != info.size() || found->modified != modified)
        return false;
    return current - found->firstSeen >= m_settleMs && current - modified >= m_settleMs;
}

// A look that finds nothing to take writes nothing and shows nothing.
void WatchedFolder::look(WatchReason reason)
{
    Q_UNUSED(reason)
    m_lastLook = now();
    // Each look checks that the folder is there again.
    if (!QFileInfo(m_folder).isDir()) {
        setAvailable(false);
        return;
    }
    if (!m_available) {
        setAvailable(true);
        rebuild();
    }
    if (m_root.isEmpty())
        return;

    ImportContext context;
    context.root = m_root;
    context.ipodMounts = m_mounts;
    context.origin = ImportOrigin::Watched;
    context.settled = [this](const QFileInfo &info) { return observe(info); };
    const ImportPlan plan = planImport({m_folder}, context);
    if (plan.waiting > 0)
        m_again.start(m_settleMs);
    if (!plan.refusal.isEmpty() || plan.fileCount() == 0)
        return;

    ImportRequest request;
    request.sources = {m_folder};
    request.origin = ImportOrigin::Watched;
    request.mode = ImportMode::Move;
    request.root = m_root;
    request.cacheFile = m_cacheFile;
    request.ipodMounts = m_mounts;
    request.settled = [this](const QFileInfo &info) { return isSettled(info); };
    emit importWanted(request);
}

} // namespace tacetos::import
