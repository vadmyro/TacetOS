// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "walk.h"

#include <QDir>
#include <QFileInfo>
#include <algorithm>

namespace tacetos::library {

namespace {

constexpr int kStopCheckEvery = 100;

const QStringList &formats()
{
    static const QStringList list = {
        QStringLiteral("mp3"),  QStringLiteral("flac"), QStringLiteral("m4a"),
        QStringLiteral("aac"),  QStringLiteral("ogg"),  QStringLiteral("oga"),
        QStringLiteral("opus"), QStringLiteral("wav"),  QStringLiteral("wma"),
        QStringLiteral("ape"),  QStringLiteral("wv"),   QStringLiteral("mpc"),
        QStringLiteral("aif"),  QStringLiteral("aiff"), QStringLiteral("m4b"),
    };
    return list;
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

class Walker
{
public:
    Walker(const WalkHooks &hooks, WalkResult &result) : m_hooks(hooks), m_result(result) {}

    void walk(const QString &absolute, const QString &relative, Area area)
    {
        if (m_result.stopped)
            return;
        const QFileInfo folder(absolute);
        if (!canList(folder)) {
            m_result.skippedPaths.append(relative);
            return;
        }
        const QDir dir(absolute);
        const QFileInfoList entries = dir.entryInfoList(
            QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::NoSort);
        for (const QFileInfo &entry : entries) {
            if (shouldStop())
                return;
            if (entry.isSymLink())
                continue;
            const QString name = entry.fileName();
            const QString childRelative = relative + QLatin1Char('/') + name;
            if (entry.isDir()) {
                walk(entry.absoluteFilePath(), childRelative, area);
                if (m_result.stopped)
                    return;
            } else if (entry.isFile()) {
                const QString format = trackFormat(name);
                if (format.isEmpty())
                    continue;
                WalkedFile file;
                file.path = childRelative;
                file.area = area;
                file.format = format;
                file.size = entry.size();
                file.modified = entry.lastModified().toMSecsSinceEpoch();
                m_result.files.append(file);
                if (m_hooks.found)
                    m_hooks.found(static_cast<int>(m_result.files.size()));
            }
        }
    }

private:
    bool shouldStop()
    {
        if (++m_entries % kStopCheckEvery == 0 && m_hooks.stop && m_hooks.stop())
            m_result.stopped = true;
        return m_result.stopped;
    }

    const WalkHooks &m_hooks;
    WalkResult &m_result;
    int m_entries = 0;
};

} // namespace

QString areaName(Area area)
{
    switch (area) {
    case Area::Inbox:
        return QStringLiteral("inbox");
    case Area::Music:
        return QStringLiteral("music");
    case Area::Podcasts:
        return QStringLiteral("podcasts");
    case Area::Audiobooks:
        return QStringLiteral("audiobooks");
    }
    return QStringLiteral("music");
}

QString areaFolder(Area area)
{
    switch (area) {
    case Area::Inbox:
        return QStringLiteral("To Add");
    case Area::Music:
        return QStringLiteral("Music");
    case Area::Podcasts:
        return QStringLiteral("Podcasts");
    case Area::Audiobooks:
        return QStringLiteral("Audiobooks");
    }
    return QStringLiteral("Music");
}

QString trackFormat(const QString &fileName)
{
    const qsizetype dot = fileName.lastIndexOf(QLatin1Char('.'));
    if (dot < 0)
        return {};
    const QString extension = fileName.mid(dot + 1).toLower();
    return formats().contains(extension) ? extension : QString();
}

WalkResult walkLibrary(const QString &root, const WalkHooks &hooks)
{
    WalkResult result;
    const QFileInfo rootInfo(root);
    if (!rootInfo.isDir() || !canList(rootInfo))
        return result;
    result.rootReadable = true;

    Walker walker(hooks, result);
    for (const Area area : {Area::Inbox, Area::Music, Area::Podcasts, Area::Audiobooks}) {
        const QString folder = areaFolder(area);
        const QFileInfo info(QDir(root).filePath(folder));
        if (info.isSymLink() || !info.isDir())
            continue;
        walker.walk(info.absoluteFilePath(), folder, area);
        if (result.stopped)
            break;
    }
    std::sort(result.files.begin(), result.files.end(),
              [](const WalkedFile &a, const WalkedFile &b) { return a.path < b.path; });
    return result;
}

} // namespace tacetos::library
