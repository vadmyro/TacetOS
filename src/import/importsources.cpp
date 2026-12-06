// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "importsources.h"

#include "importconstants.h"
#include "importsettings.h"
#include "walk.h"
#include "zipreader.h"

#include <QDateTime>
#include <QDir>
#include <QHash>
#include <algorithm>

namespace tacetos::import {

namespace {

const QString kInbox = QStringLiteral("To Add");

QString extensionOf(const QString &fileName)
{
    const qsizetype dot = fileName.lastIndexOf(QLatin1Char('.'));
    return dot < 0 ? QString() : fileName.mid(dot + 1).toLower();
}

QString parentOf(const QString &relative)
{
    const qsizetype slash = relative.lastIndexOf(QLatin1Char('/'));
    return slash < 0 ? QString() : relative.left(slash);
}

bool onIpod(const QString &path, const QStringList &mounts)
{
    return std::any_of(mounts.cbegin(), mounts.cend(), [&path](const QString &mount) {
        return !mount.isEmpty() && isSameOrInside(path, mount);
    });
}

QDir::Filters listFilters()
{
    return QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;
}

// The names of a folder in the order of Q5 (Qt strings, no locale).
QStringList sortedNames(const QDir &dir)
{
    QStringList names = dir.entryList(listFilters(), QDir::NoSort);
    std::sort(names.begin(), names.end());
    return names;
}

qint64 timeOf(const QFileInfo &info)
{
    return info.lastModified().toMSecsSinceEpoch();
}

class Planner
{
public:
    Planner(const ImportContext &context, ImportPlan &plan) : m_context(context), m_plan(plan)
    {
        const QDir inbox(QDir(context.root).filePath(kInbox));
        for (const QString &name : inbox.entryList(listFilters(), QDir::NoSort))
            m_taken.insert(name.toCaseFolded());
    }

    bool stopped() const { return m_context.stop && m_context.stop(); }

    void source(const QString &path)
    {
        const QFileInfo info(path);
        if (info.isSymLink()) {
            ++m_plan.skipped;
            return;
        }
        if (!info.exists()) {
            m_plan.gone << path;
            return;
        }
        if (info.isDir()) {
            folder(path);
            return;
        }
        if (!info.isFile()) {
            ++m_plan.skipped;
            return;
        }
        const bool watched = m_context.origin == ImportOrigin::Watched;
        switch (fileKind(info.fileName())) {
        case FileKind::Audio:
            if (settled(info))
                fileAlone(info);
            return;
        case FileKind::Zip:
            if (settled(info))
                zip(info);
            return;
        case FileKind::List:
            if (watched)
                ++m_plan.skipped;
            else
                m_plan.lists << path;
            return;
        case FileKind::Playlist:
            if (watched)
                ++m_plan.skipped;
            else
                m_plan.playlists << path;
            return;
        case FileKind::Picture:
        case FileKind::Other:
            break;
        }
        ++m_plan.skipped;
    }

private:
    struct Found
    {
        QString relative;
        QFileInfo info;
    };

    bool settled(const QFileInfo &info)
    {
        if (!m_context.settled || m_context.settled(info))
            return true;
        ++m_plan.waiting;
        return false;
    }

    PlannedSource start(const QString &path, FileKind kind, bool isFolder) const
    {
        PlannedSource source;
        source.path = path;
        source.kind = kind;
        source.folder = isFolder;
        source.onIpod = onIpod(path, m_context.ipodMounts);
        return source;
    }

    void fileAlone(const QFileInfo &info)
    {
        PlannedSource source = start(info.absoluteFilePath(), FileKind::Audio, false);
        source.inboxEntry = kInbox + QLatin1Char('/') + uniqueName(info.fileName(), false, m_taken);
        PlannedFile file;
        file.source = source.path;
        file.target = source.inboxEntry;
        file.size = info.size();
        file.modified = timeOf(info);
        file.audio = true;
        source.files << file;
        m_plan.sources << source;
    }

    void folder(const QString &path)
    {
        PlannedSource source = start(path, FileKind::Other, true);
        QList<Found> audio;
        QHash<QString, QList<Found>> pictures; // by the folder they are in
        QList<QFileInfo> zips;
        QSet<QString> audioFolders;
        int skipped = 0;

        QStringList pending{QString()};
        while (!pending.isEmpty()) {
            if (stopped())
                break;
            const QString relative = pending.takeFirst();
            const QString absolute = relative.isEmpty() ? path : path + QLatin1Char('/') + relative;
            const QDir dir(absolute);
            if (!dir.isReadable()) {
                ++m_plan.skippedFolders;
                continue;
            }
            source.folders << absolute;
            QStringList subfolders;
            for (const QString &name : sortedNames(dir)) {
                if (isHiddenName(name))
                    continue;
                const QFileInfo info(dir.filePath(name));
                if (info.isSymLink())
                    continue;
                const QString child =
                    relative.isEmpty() ? name : relative + QLatin1Char('/') + name;
                if (info.isDir()) {
                    subfolders << child;
                    continue;
                }
                if (!info.isFile())
                    continue;
                switch (fileKind(name)) {
                case FileKind::Audio:
                    if (settled(info)) {
                        audio << Found{child, info};
                        audioFolders.insert(relative);
                    }
                    break;
                case FileKind::Picture:
                    pictures[relative] << Found{child, info};
                    break;
                case FileKind::Zip:
                    if (settled(info))
                        zips << info;
                    break;
                default:
                    ++skipped;
                    break;
                }
            }
            pending = subfolders + pending;
        }

        QList<Found> taken = audio;
        for (auto it = pictures.cbegin(); it != pictures.cend(); ++it) {
            if (audioFolders.contains(it.key()))
                taken += it.value();
            else
                skipped += int(it.value().size());
        }
        std::sort(taken.begin(), taken.end(),
                  [](const Found &a, const Found &b) { return a.relative < b.relative; });
        source.skipped = skipped;
        m_plan.skipped += skipped;

        if (!audio.isEmpty()) {
            source.inboxEntry =
                kInbox + QLatin1Char('/') + uniqueName(QFileInfo(path).fileName(), true, m_taken);
            for (const Found &found : std::as_const(taken)) {
                PlannedFile file;
                file.source = found.info.absoluteFilePath();
                file.target = source.inboxEntry + QLatin1Char('/') + found.relative;
                file.size = found.info.size();
                file.modified = timeOf(found.info);
                file.audio = fileKind(found.info.fileName()) == FileKind::Audio;
                source.files << file;
            }
            m_plan.sources << source;
        }
        for (const QFileInfo &info : std::as_const(zips))
            zip(info);
    }

    void zip(const QFileInfo &info)
    {
        const QString path = info.absoluteFilePath();
        archive::ZipReader reader(path);
        if (!reader.open({kAlbumZipMaxEntries, kAlbumZipMaxBytes})) {
            m_plan.skippedArchives << SkippedArchive{path, reader.error()};
            ++m_plan.skipped;
            return;
        }
        QList<archive::ZipEntry> audio;
        QList<archive::ZipEntry> pictures;
        QStringList lists;
        QSet<QString> audioFolders;
        int skipped = 0;
        const QList<archive::ZipEntry> entries = reader.entries();
        for (const archive::ZipEntry &entry : entries) {
            if (entry.folder)
                continue;
            const QStringList parts = entry.name.split(QLatin1Char('/'));
            if (parts.first() == QLatin1String("__MACOSX") ||
                std::any_of(parts.cbegin(), parts.cend(), isHiddenName))
                continue;
            switch (fileKind(parts.last())) {
            case FileKind::Audio:
                audio << entry;
                audioFolders.insert(parentOf(entry.name));
                break;
            case FileKind::Picture:
                pictures << entry;
                break;
            case FileKind::List:
                if (extensionOf(parts.last()) == QLatin1String("csv"))
                    lists << entry.name;
                else
                    ++skipped;
                break;
            default:
                ++skipped;
                break;
            }
        }

        if (audio.isEmpty()) {
            if (!lists.isEmpty() && m_context.origin != ImportOrigin::Watched) {
                m_plan.listArchives << ListArchive{path, lists};
            } else {
                m_plan.skippedArchives << SkippedArchive{path, QString()};
                ++m_plan.skipped;
            }
            return;
        }

        QList<archive::ZipEntry> taken = audio;
        for (const archive::ZipEntry &entry : std::as_const(pictures)) {
            if (audioFolders.contains(parentOf(entry.name)))
                taken << entry;
            else
                ++skipped;
        }
        skipped += int(lists.size());
        std::sort(
            taken.begin(), taken.end(),
            [](const archive::ZipEntry &a, const archive::ZipEntry &b) { return a.name < b.name; });

        // One first folder shared by every entry taken is left out.
        QString common;
        bool shared = true;
        for (const archive::ZipEntry &entry : std::as_const(taken)) {
            const qsizetype slash = entry.name.indexOf(QLatin1Char('/'));
            const QString first = slash < 0 ? QString() : entry.name.left(slash);
            if (first.isEmpty() || (!common.isEmpty() && first != common)) {
                shared = false;
                break;
            }
            common = first;
        }
        const qsizetype cut = shared ? common.size() + 1 : 0;

        QString base = info.fileName();
        if (base.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive))
            base.chop(4);
        if (base.isEmpty())
            base = info.fileName();

        PlannedSource source = start(path, FileKind::Zip, false);
        source.inboxEntry = kInbox + QLatin1Char('/') + uniqueName(base, true, m_taken);
        source.skipped = skipped;
        m_plan.skipped += skipped;
        const qint64 zipTime = timeOf(info);
        for (const archive::ZipEntry &entry : std::as_const(taken)) {
            PlannedFile file;
            file.source = path;
            file.entry = entry.name;
            file.target = source.inboxEntry + QLatin1Char('/') + entry.name.mid(cut);
            file.size = entry.size;
            const qint64 time = archive::zipEntryTime(entry);
            file.modified = time != 0 ? time : zipTime;
            file.audio = fileKind(entry.name) == FileKind::Audio;
            source.files << file;
        }
        m_plan.sources << source;
    }

    const ImportContext &m_context;
    ImportPlan &m_plan;
    QSet<QString> m_taken;
};

} // namespace

FileKind fileKind(const QString &fileName)
{
    const qsizetype slash = fileName.lastIndexOf(QLatin1Char('/'));
    const QString name = slash < 0 ? fileName : fileName.mid(slash + 1);
    if (!library::trackFormat(name).isEmpty())
        return FileKind::Audio;
    const QString extension = extensionOf(name);
    if (extension == QLatin1String("zip"))
        return FileKind::Zip;
    if (extension == QLatin1String("jpg") || extension == QLatin1String("jpeg") ||
        extension == QLatin1String("png"))
        return FileKind::Picture;
    if (extension == QLatin1String("csv") || extension == QLatin1String("tsv") ||
        extension == QLatin1String("txt"))
        return FileKind::List;
    if (extension == QLatin1String("m3u") || extension == QLatin1String("m3u8"))
        return FileKind::Playlist;
    return FileKind::Other;
}

bool isHiddenName(const QString &name)
{
    return name.startsWith(QLatin1Char('.'));
}

QString importOriginName(ImportOrigin origin)
{
    switch (origin) {
    case ImportOrigin::Drop:
        return QStringLiteral("drop");
    case ImportOrigin::Dialog:
        return QStringLiteral("dialog");
    case ImportOrigin::Watched:
        break;
    }
    return QStringLiteral("watched");
}

int ImportPlan::fileCount() const
{
    int count = 0;
    for (const PlannedSource &source : sources)
        count += int(source.files.size());
    return count;
}

int ImportPlan::zipCount() const
{
    return int(std::count_if(sources.cbegin(), sources.cend(), [](const PlannedSource &source) {
        return source.kind == FileKind::Zip;
    }));
}

qint64 ImportPlan::bytes() const
{
    qint64 total = 0;
    for (const PlannedSource &source : sources) {
        for (const PlannedFile &file : source.files)
            total += file.size;
    }
    return total;
}

QString uniqueName(const QString &name, bool folder, QSet<QString> &taken)
{
    QString candidate = name;
    if (taken.contains(candidate.toCaseFolded())) {
        const qsizetype dot = folder ? -1 : name.lastIndexOf(QLatin1Char('.'));
        const bool split = dot > 0;
        const QString stem = split ? name.left(dot) : name;
        const QString tail = split ? name.mid(dot) : QString();
        for (int n = 2;; ++n) {
            candidate = stem + QStringLiteral(" (%1)").arg(n) + tail;
            if (!taken.contains(candidate.toCaseFolded()))
                break;
        }
    }
    taken.insert(candidate.toCaseFolded());
    return candidate;
}

ImportPlan planImport(const QStringList &sources, const ImportContext &context)
{
    ImportPlan plan;
    QStringList given;
    if (context.origin == ImportOrigin::Watched) {
        if (!sources.isEmpty()) {
            const QDir dir(sources.first());
            for (const QString &name : sortedNames(dir)) {
                if (!isHiddenName(name))
                    given << QDir::cleanPath(dir.absoluteFilePath(name));
            }
        }
    } else {
        for (const QString &source : sources)
            given << QDir::cleanPath(QFileInfo(source).absoluteFilePath());
    }

    // The library itself is never a source (section 3).
    for (const QString &path : std::as_const(given)) {
        if (!context.root.isEmpty() && pathsOverlap(path, context.root)) {
            plan.refusal = QStringLiteral("inside-library");
            return plan;
        }
    }

    Planner planner(context, plan);
    for (const QString &path : std::as_const(given)) {
        if (planner.stopped())
            break;
        planner.source(path);
    }
    return plan;
}

} // namespace tacetos::import
