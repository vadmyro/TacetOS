// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "rulesjobs.h"

#include "skeleton.h"
#include "tags.h"
#include "walk.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

namespace tacetos::library {

namespace {

const QDir::Filters kEverything =
    QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;

class Job
{
public:
    Job(const QString &root, LibraryCache &cache, const RulesChange &change,
        const RulesHooks &hooks)
        : m_root(root), m_cache(cache), m_change(change), m_hooks(hooks)
    {
        m_report.kind = change.kind;
        m_report.part = change.part;
        m_report.previewOnly = change.previewOnly;
    }

    RulesReport run()
    {
        execute();
        m_report.settingsStamp = stampOf(m_root, kSettingsFile);
        m_report.artistsStamp = stampOf(m_root, QStringLiteral("Artists.tsv"));
        if (m_report.refused())
            log(true, QStringLiteral("rules change refused: ") + m_report.refusal);
        return m_report;
    }

private:
    void log(bool warning, const QString &text)
    {
        if (m_hooks.log)
            m_hooks.log(warning, text);
    }

    bool step(const QString &name) const { return !m_hooks.step || m_hooks.step(name); }

    bool refuse(const QString &reason)
    {
        m_report.refusal = reason;
        return false;
    }

    bool isCategory() const { return m_change.kind >= RulesKind::AddCategory; }

    QString artistsPath() const { return QDir(m_root).filePath(QStringLiteral("Artists.tsv")); }

    ArtistFile readTable() const
    {
        QFile file(artistsPath());
        if (!file.open(QIODevice::ReadOnly))
            return ArtistFile::fromBytes({});
        return ArtistFile::fromBytes(file.readAll());
    }

    // Section 10.1: the same files as the page read, and `Library.json` usable.
    bool check()
    {
        const LibrarySettings::LoadResult loaded = LibrarySettings::load(m_root);
        if (loaded.status == LibrarySettings::Status::Broken) {
            m_report.problem = loaded.problem.text();
            return refuse(QStringLiteral("settings"));
        }
        m_settings = loaded.settings;
        if (m_change.settingsStamp && *m_change.settingsStamp != stampOf(m_root, kSettingsFile))
            return refuse(QStringLiteral("changed-outside"));
        if (m_change.artistsStamp &&
            *m_change.artistsStamp != stampOf(m_root, QStringLiteral("Artists.tsv"))) {
            return refuse(QStringLiteral("changed-outside"));
        }
        return true;
    }

    QStringList &listOf(LibrarySettings &settings) const
    {
        if (isCategory())
            return settings.categories;
        return m_change.part == PlacePart::Genre ? settings.genres : settings.languages;
    }

    bool saveSettings(const LibrarySettings &settings)
    {
        if (!step(QStringLiteral("settings")) || !LibrarySettings::save(m_root, settings))
            return false;
        m_settings = settings;
        return true;
    }

    bool validated(const LibrarySettings &settings)
    {
        if (const auto problem = LibrarySettings::validate(settings)) {
            m_report.problem = problem->text();
            return refuse(QStringLiteral("invalid-name"));
        }
        return true;
    }

    QString kindWord() const
    {
        return m_change.part == PlacePart::Genre ? QStringLiteral("genre")
                                                 : QStringLiteral("language");
    }

    void execute()
    {
        if (!check())
            return;
        switch (m_change.kind) {
        case RulesKind::Add:
        case RulesKind::AddCategory:
            return add();
        case RulesKind::Move:
        case RulesKind::MoveCategory:
            return move();
        case RulesKind::Rename:
            return rename();
        case RulesKind::Remove:
            return remove();
        case RulesKind::RenameCategory:
        case RulesKind::RemoveCategory:
            return changeCategory();
        }
    }

    void add()
    {
        LibrarySettings next = m_settings;
        listOf(next).append(m_change.name);
        if (!validated(next) || m_change.previewOnly)
            return;
        if (!saveSettings(next))
            return fail(QStringLiteral("settings"));
        if (isCategory()) {
            log(false, QStringLiteral("rules: category added: 0 tracks written, 0 read only"));
            return;
        }
        // Section 10.3: the skeleton is made again for the new pairs.
        if (!createSkeleton(m_root, m_settings).ok)
            log(true, QStringLiteral("rules: folder skeleton not made"));
        log(false, QStringLiteral("rules: %1 added").arg(kindWord()));
    }

    void move()
    {
        LibrarySettings next = m_settings;
        QStringList &list = listOf(next);
        const int from = int(list.indexOf(m_change.name));
        if (from < 0)
            return void(refuse(QStringLiteral("unknown-name")));
        const int to = qBound(0, m_change.position, int(list.size()) - 1);
        if (m_change.previewOnly)
            return;
        list.move(from, to);
        if (!saveSettings(next))
            return fail(QStringLiteral("settings"));
        if (isCategory())
            log(false, QStringLiteral("rules: category moved: 0 tracks written, 0 read only"));
        else
            log(false, QStringLiteral("rules: %1 moved").arg(kindWord()));
    }

    // A change that stopped: what was done stays.
    void fail(const QString &what)
    {
        m_report.stopped = what;
        log(true, QStringLiteral("rules: rename stopped: ") + what);
    }

    // Section 10.3.1.
    void rename()
    {
        const ArtistFile table = readTable();
        RenamePlan plan =
            planRename(m_root, m_change.part, m_change.name, m_change.newName, m_settings, table);
        switch (plan.refusal) {
        case RenameRefusal::None:
            break;
        case RenameRefusal::UnknownName:
            return void(refuse(QStringLiteral("unknown-name")));
        case RenameRefusal::SameName:
            return void(refuse(QStringLiteral("same-name")));
        case RenameRefusal::InvalidName:
            m_report.problem = plan.problem.text();
            return void(refuse(QStringLiteral("invalid-name")));
        case RenameRefusal::FolderTaken:
            m_report.takenFolder = plan.takenFolder;
            return void(refuse(QStringLiteral("name-taken")));
        }
        m_report.folders = int(plan.folders.size());
        m_report.foldersDone = plan.foldersDone;
        m_report.lines = int(plan.lines.size());
        if (m_change.previewOnly)
            return;

        QDir rootDir(m_root);
        for (const FolderRename &folder : std::as_const(plan.folders)) {
            QString from = folder.from;
            if (folder.viaTemp) {
                // A change of letter case only goes through the temporary name.
                const QString temporary = from + kRenameTemporarySuffix;
                if (!step(QStringLiteral("folder")) || !rootDir.rename(from, temporary))
                    return fail(QStringLiteral("folder"));
                from = temporary;
            }
            if (!step(QStringLiteral("folder")) || !rootDir.rename(from, folder.to))
                return fail(QStringLiteral("folder"));
        }

        ArtistFile edited = table;
        const QList<int> changed =
            edited.renamePlacePart(m_change.part, m_change.name, m_change.newName);
        m_report.lines = int(changed.size());
        if (!changed.isEmpty()) {
            QSaveFile file(artistsPath());
            if (!step(QStringLiteral("artists-file")) || !file.open(QIODevice::WriteOnly) ||
                file.write(edited.toBytes()) < 0 || !file.commit()) {
                return fail(QStringLiteral("artists-file"));
            }
        }

        if (!saveSettings(plan.settings))
            return fail(QStringLiteral("settings"));
        log(false, QStringLiteral("rules: %1 renamed: %2 folders, %3 lines")
                       .arg(kindWord())
                       .arg(m_report.folders + m_report.foldersDone)
                       .arg(m_report.lines));
    }

    // Removes the folder when nothing but empty folders is under it. False when a file stays.
    bool removeEmptyTree(const QString &relative)
    {
        const QString absolute = QDir(m_root).filePath(relative);
        if (!QFileInfo(absolute).isDir())
            return true;
        const QDir dir(absolute);
        bool empty = true;
        const QStringList entries = dir.entryList(kEverything);
        for (const QString &entry : entries) {
            const QFileInfo info(dir.filePath(entry));
            if (info.isDir() && !info.isSymLink() &&
                removeEmptyTree(relative + QLatin1Char('/') + entry))
                continue;
            empty = false;
        }
        if (!empty || !QDir().rmdir(absolute))
            return false;
        ++m_report.foldersRemoved;
        return true;
    }

    // Section 10.3.2.
    void remove()
    {
        const QStringList &list =
            m_change.part == PlacePart::Genre ? m_settings.genres : m_settings.languages;
        if (!list.contains(m_change.name))
            return void(refuse(QStringLiteral("unknown-name")));
        QStringList paths;
        const QList<CachedTrack> tracks = m_cache.tracks();
        for (const CachedTrack &track : tracks)
            paths.append(track.path);
        const RemoveCheck check =
            checkRemove(m_change.part, m_change.name, m_settings, paths, readTable());
        m_report.uses = check.uses;
        if (check.uses.any())
            return void(refuse(QStringLiteral("in-use")));
        if (check.lastOfList)
            return void(refuse(QStringLiteral("last-name")));
        if (m_change.previewOnly)
            return;

        QStringList folders;
        for (const QString &parent : {areaFolder(Area::Inbox), areaFolder(Area::Music)}) {
            if (m_change.part == PlacePart::Genre) {
                folders.append(parent + QLatin1Char('/') + m_change.name);
            } else {
                for (const QString &genre : std::as_const(m_settings.genres)) {
                    folders.append(parent + QLatin1Char('/') + genre + QLatin1Char('/') +
                                   m_change.name);
                }
            }
        }
        for (const QString &folder : std::as_const(folders)) {
            if (!removeEmptyTree(folder)) {
                m_report.foldersKept.append(folder);
                log(false, QStringLiteral("rules: a folder still holds files and was kept"));
            }
        }

        LibrarySettings next = m_settings;
        listOf(next).removeAll(m_change.name);
        if (!saveSettings(next))
            return fail(QStringLiteral("settings"));
        log(false, QStringLiteral("rules: %1 removed").arg(kindWord()));
    }

    // Section 10.4: rename and remove of a category.
    void changeCategory()
    {
        const bool renaming = m_change.kind == RulesKind::RenameCategory;
        LibrarySettings next = m_settings;
        QStringList &list = next.categories;
        const int position = int(list.indexOf(m_change.name));
        if (position < 0)
            return void(refuse(QStringLiteral("unknown-name")));
        if (renaming) {
            if (m_change.name == m_change.newName)
                return void(refuse(QStringLiteral("same-name")));
            list[position] = m_change.newName;
            if (!validated(next))
                return;
        } else {
            list.removeAt(position);
        }

        // The tracks that have the category, names compared with case folding.
        struct Target
        {
            CachedTrack track;
            QStringList grouping;
        };
        QList<Target> targets;
        const bool tracksToo = renaming || m_change.alsoFromTracks;
        if (tracksToo) {
            const QList<CachedTrack> tracks = m_cache.tracks();
            for (const CachedTrack &track : tracks) {
                const QStringList &old = track.info.grouping;
                bool has = false;
                for (const QString &name : old)
                    has = has || name.compare(m_change.name, Qt::CaseInsensitive) == 0;
                if (!has)
                    continue;
                QStringList grouping;
                for (const QString &name : old) {
                    const bool same = name.compare(m_change.name, Qt::CaseInsensitive) == 0;
                    const QString kept = same ? (renaming ? m_change.newName : QString()) : name;
                    if (kept.isEmpty())
                        continue;
                    bool seen = false;
                    for (const QString &other : std::as_const(grouping))
                        seen = seen || other.compare(kept, Qt::CaseInsensitive) == 0;
                    if (!seen)
                        grouping.append(kept);
                }
                targets.append({track, grouping});
            }
        }
        for (const Target &target : std::as_const(targets)) {
            if (isWritableFormat(target.track.format))
                ++m_report.tracksWritten;
            else
                ++m_report.tracksReadOnly;
        }
        if (m_change.previewOnly)
            return;
        m_report.tracksWritten = 0;

        // `Library.json` first, then the tags.
        if (!saveSettings(next))
            return fail(QStringLiteral("settings"));
        for (const Target &target : std::as_const(targets)) {
            if (!isWritableFormat(target.track.format))
                continue;
            writeTrack(target.track, target.grouping);
        }
        log(false, QStringLiteral("rules: category %1: %2 tracks written, %3 read only")
                       .arg(renaming ? QStringLiteral("renamed") : QStringLiteral("removed"))
                       .arg(m_report.tracksWritten)
                       .arg(m_report.tracksReadOnly));
        if (m_report.tracksFailed > 0) {
            log(true, QStringLiteral("rules: category: %1 tracks could not be written")
                          .arg(m_report.tracksFailed));
        }
    }

    void writeTrack(const CachedTrack &track, const QStringList &grouping)
    {
        const QString absolute = QDir(m_root).filePath(track.path);
        TagChanges changes;
        changes.grouping = grouping;
        const WriteResult result = m_hooks.write ? m_hooks.write(m_root, absolute, changes)
                                                 : writeTags(m_root, absolute, changes);
        if (!result.ok()) {
            ++m_report.tracksFailed;
            return;
        }
        ++m_report.tracksWritten;
        // Section 5.3: the row of the track is read again by the same job.
        std::optional<WalkedFile> file = locateTrack(m_root, absolute);
        const TrackInfo info = m_hooks.read ? m_hooks.read(absolute) : readTrack(absolute);
        if (file) {
            file->size = info.size;
            file->modified = info.modified;
        }
        if (!file || !m_cache.refreshTrack(*file, info))
            log(true, QStringLiteral("rules: cache row not updated"));
    }

    QString m_root;
    LibraryCache &m_cache;
    RulesChange m_change;
    RulesHooks m_hooks;
    RulesReport m_report;
    LibrarySettings m_settings;
};

} // namespace

FileStamp stampOf(const QString &root, const QString &fileName)
{
    const QFileInfo info(QDir(root).filePath(fileName));
    FileStamp stamp;
    if (info.isFile()) {
        stamp.exists = true;
        stamp.size = info.size();
        stamp.modified = info.lastModified().toMSecsSinceEpoch();
    }
    return stamp;
}

RulesReport runRulesChange(const QString &root, LibraryCache &cache, const RulesChange &change,
                           const RulesHooks &hooks)
{
    return Job(root, cache, change, hooks).run();
}

} // namespace tacetos::library
