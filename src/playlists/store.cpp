// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "store.h"

#include "libraryconstants.h"
#include "playlistconstants.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <algorithm>
#include <journal.h>

namespace tacetos::playlists {

namespace {

constexpr auto kAllEntries = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;

QString parentOf(const QString &path)
{
    return path.left(path.lastIndexOf(u'/'));
}

QString fileNameOf(const QString &path)
{
    return path.mid(path.lastIndexOf(u'/') + 1);
}

bool isSmartName(const QString &fileName)
{
    return QFileInfo(fileName).suffix().compare(kSmartExtension, Qt::CaseInsensitive) == 0;
}

} // namespace

QString playlistNameRuleError(const QString &name)
{
    if (name.isEmpty())
        return QStringLiteral("empty");
    if (name.toUcs4().size() > library::kNameMax)
        return QStringLiteral("too-long");
    for (const QChar c : name) {
        if (c.unicode() < 32 || c.unicode() == 127 || QStringLiteral("/\\:*?\"<>|").contains(c))
            return QStringLiteral("bad-character");
    }
    const auto edge = [](QChar c) { return c == u' ' || c == u'.'; };
    if (edge(name.front()) || edge(name.back()))
        return QStringLiteral("bad-edge");
    return {};
}

bool isPlainPlaylistName(const QString &fileName)
{
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    return suffix == QLatin1String("m3u") || suffix == QLatin1String("m3u8");
}

QStringList takenNames(const QString &folder, const QString &ignore)
{
    QStringList names;
    const QFileInfoList entries = QDir(folder).entryInfoList(kAllEntries);
    for (const QFileInfo &entry : entries) {
        const QString file = entry.fileName();
        if (file == ignore)
            continue;
        if (entry.isDir())
            names.append(file.toCaseFolded());
        else if (isPlainPlaylistName(file) || isSmartName(file))
            names.append(entry.completeBaseName().toCaseFolded());
    }
    return names;
}

PlaylistStore::PlaylistStore(const QString &root, QObject *parent)
    : QObject(parent), m_root(QDir::cleanPath(root))
{
}

QString PlaylistStore::absolute(const QString &path) const
{
    return m_root + u'/' + path;
}

void PlaylistStore::walk(const QString &folder)
{
    const QFileInfoList entries =
        QDir(absolute(folder)).entryInfoList(kAllEntries, QDir::Name | QDir::IgnoreCase);
    QStringList seen; // names of the playlists of this folder
    for (const QFileInfo &entry : entries) {
        const QString file = entry.fileName();
        if (file.startsWith(u'.') || entry.isSymLink())
            continue;
        const QString path = folder + u'/' + file;
        if (entry.isDir()) {
            m_folders.append(path);
            walk(path);
        } else if (entry.isFile() && (isPlainPlaylistName(file) || isSmartName(file))) {
            const QString name = entry.completeBaseName();
            const QString folded = name.toCaseFolded();
            m_playlists.append({path, folder, name, isSmartName(file), seen.contains(folded)});
            seen.append(folded);
        }
    }
}

void PlaylistStore::read()
{
    m_folders.clear();
    m_playlists.clear();
    const QFileInfo top(absolute(kPlaylistFolder));
    if (top.isDir() && !top.isSymLink())
        walk(kPlaylistFolder);

    int smart = 0;
    int broken = 0;
    for (const PlaylistInfo &playlist : std::as_const(m_playlists)) {
        if (!QFileInfo(absolute(playlist.path)).isReadable())
            ++broken;
        else if (playlist.smart)
            ++smart;
    }
    const QString counts = QStringLiteral("playlists read: %1 plain, %2 smart, %3 folders, "
                                          "%4 broken")
                               .arg(m_playlists.size() - smart - broken)
                               .arg(smart)
                               .arg(m_folders.size())
                               .arg(broken);
    if (counts != m_counts) {
        m_counts = counts;
        emit logLine(journal::Level::Info, counts);
    }
    emit changed();
}

int PlaylistStore::playlistCount(const QString &folder) const
{
    return int(std::count_if(m_playlists.cbegin(), m_playlists.cend(), [&](const PlaylistInfo &p) {
        return p.path.startsWith(folder + u'/');
    }));
}

QString PlaylistStore::nameError(const QString &folder, const QString &name,
                                 const QString &ignorePath) const
{
    const QString rule = playlistNameRuleError(name);
    if (!rule.isEmpty())
        return rule;
    const bool here = !ignorePath.isEmpty() && parentOf(ignorePath) == folder;
    const QString ignore = here ? fileNameOf(ignorePath) : QString();
    if (takenNames(absolute(folder), ignore).contains(name.toCaseFolded()))
        return QStringLiteral("taken");
    return {};
}

bool PlaylistStore::load(const QString &path, const TrackIndex &index, LoadedPlaylist *out) const
{
    // The size and time are taken first: a write during the read is then seen as a change.
    const QFileInfo info(absolute(path));
    const qint64 size = info.size();
    const QDateTime modified = info.lastModified();
    QFile file(absolute(path));
    if (!file.open(QIODevice::ReadOnly))
        return false;
    *out = {path, {}, size, modified};
    const QStringList entries = readPlaylistFile(file.readAll()).entries();
    for (const QString &text : entries) {
        const Resolution found = resolveEntry(text, parentOf(path), m_root, index);
        out->entries.append({found.track, text});
    }
    return true;
}

StoreResult PlaylistStore::done(const QString &path)
{
    read();
    return {true, {}, path};
}

StoreResult PlaylistStore::failed(const QString &error)
{
    emit logLine(journal::Level::Error, QStringLiteral("playlist write failed: %1").arg(error));
    read();
    return {false, error, {}};
}

StoreResult PlaylistStore::write(LoadedPlaylist &playlist, const QList<LibraryEntry> &entries)
{
    const QFileInfo old(absolute(playlist.path));
    if (!old.isFile() || old.size() != playlist.size || old.lastModified() != playlist.modified)
        return failed(QStringLiteral("the file changed on the disk"));

    const QString folder = parentOf(playlist.path);
    QString path = playlist.path;
    const bool convert = old.suffix().compare(QLatin1String("m3u"), Qt::CaseInsensitive) == 0;
    if (convert) {
        // Never over another `.m3u8` of the same name.
        const QStringList files = QDir(absolute(folder)).entryList(kAllEntries);
        QString name = old.completeBaseName() + QLatin1String(".m3u8");
        for (int n = 2; files.contains(name, Qt::CaseInsensitive); ++n)
            name = QStringLiteral("%1 (%2).m3u8").arg(old.completeBaseName()).arg(n);
        path = folder + u'/' + name;
    }

    const QByteArray bytes = writeLibraryPlaylist(entries, folder);
    QSaveFile file(absolute(path));
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        return failed(file.errorString());
    if (convert) {
        QFile source(absolute(playlist.path));
        if (!source.remove()) {
            const QString error = source.errorString();
            QFile::remove(absolute(path));
            return failed(error);
        }
    }

    const QFileInfo written(absolute(path));
    playlist = {path, entries, written.size(), written.lastModified()};
    const auto missing = std::count_if(entries.cbegin(), entries.cend(),
                                       [](const LibraryEntry &e) { return e.track.isEmpty(); });
    emit logLine(journal::Level::Info, QStringLiteral("playlist written: %1 entries, %2 missing")
                                           .arg(entries.size())
                                           .arg(missing));
    return done(path);
}

StoreResult PlaylistStore::createPlaylist(const QString &folder, const QString &name)
{
    const QString error = nameError(folder, name);
    if (!error.isEmpty())
        return refused(error);
    const QString path = folder + u'/' + name + QLatin1String(".m3u8");
    const QByteArray bytes = writeLibraryPlaylist({}, folder);
    QSaveFile file(absolute(path));
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        return failed(file.errorString());
    emit logLine(journal::Level::Info, QStringLiteral("playlist written: 0 entries, 0 missing"));
    return done(path);
}

StoreResult PlaylistStore::addTracks(LoadedPlaylist &playlist, qsizetype position,
                                     const QStringList &tracks)
{
    QList<LibraryEntry> entries = playlist.entries;
    qsizetype at = std::clamp<qsizetype>(position, 0, entries.size());
    for (const QString &track : tracks)
        entries.insert(at++, {track, track});
    return write(playlist, entries);
}

StoreResult PlaylistStore::moveEntries(LoadedPlaylist &playlist, const QList<qsizetype> &rows,
                                       qsizetype position)
{
    QList<LibraryEntry> kept;
    QList<LibraryEntry> moved;
    qsizetype at = 0;
    for (qsizetype row = 0; row < playlist.entries.size(); ++row) {
        if (rows.contains(row)) {
            moved.append(playlist.entries.at(row));
        } else {
            kept.append(playlist.entries.at(row));
            if (row < position)
                ++at;
        }
    }
    for (const LibraryEntry &entry : std::as_const(moved))
        kept.insert(at++, entry);
    return write(playlist, kept);
}

StoreResult PlaylistStore::removeEntries(LoadedPlaylist &playlist, const QList<qsizetype> &rows)
{
    QList<LibraryEntry> kept;
    for (qsizetype row = 0; row < playlist.entries.size(); ++row) {
        if (!rows.contains(row))
            kept.append(playlist.entries.at(row));
    }
    return write(playlist, kept);
}

StoreResult PlaylistStore::removeMissing(LoadedPlaylist &playlist)
{
    QList<LibraryEntry> kept = playlist.entries;
    kept.removeIf([](const LibraryEntry &entry) { return entry.track.isEmpty(); });
    return write(playlist, kept);
}

// A change of letter case only goes through a temporary name.
StoreResult PlaylistStore::rename(const QString &from, const QString &to)
{
    if (from == to)
        return done(to);
    QString source = absolute(from);
    if (from.compare(to, Qt::CaseInsensitive) == 0) {
        const QString temporary = source + library::kRenameTemporarySuffix;
        if (!QDir().rename(source, temporary))
            return failed(QStringLiteral("the rename was refused"));
        if (!QDir().rename(temporary, absolute(to))) {
            QDir().rename(temporary, source);
            return failed(QStringLiteral("the rename was refused"));
        }
    } else if (QFileInfo::exists(absolute(to)) || !QDir().rename(source, absolute(to))) {
        return failed(QStringLiteral("the rename was refused"));
    }
    return done(to);
}

StoreResult PlaylistStore::renamePlaylist(const QString &path, const QString &name)
{
    const QString folder = parentOf(path);
    const QString error = nameError(folder, name, path);
    if (!error.isEmpty())
        return refused(error);
    return rename(path, folder + u'/' + name + u'.' + QFileInfo(path).suffix());
}

StoreResult PlaylistStore::movePlaylist(const QString &path, const QString &folder)
{
    if (folder == parentOf(path))
        return {true, {}, path};
    // The name is the one the file has, which may break the rules: only `taken` matters.
    const QString name = QFileInfo(path).completeBaseName();
    if (takenNames(absolute(folder)).contains(name.toCaseFolded()))
        return refused(QStringLiteral("taken"));
    return rename(path, folder + u'/' + fileNameOf(path));
}

StoreResult PlaylistStore::trash(const QString &path)
{
    QFile file(absolute(path));
    if (!file.moveToTrash())
        return failed(QStringLiteral("the system refused the trash"));
    return done(path);
}

StoreResult PlaylistStore::deletePlaylist(const QString &path)
{
    return trash(path);
}

StoreResult PlaylistStore::createFolder(const QString &parent, const QString &name)
{
    const QString error = nameError(parent, name);
    if (!error.isEmpty())
        return refused(error);
    const QString path = parent + u'/' + name;
    if (!QDir(absolute(parent)).mkdir(name))
        return failed(QStringLiteral("the folder could not be made"));
    return done(path);
}

StoreResult PlaylistStore::moveFolder(const QString &path, const QString &folder)
{
    if (folder == parentOf(path))
        return {true, {}, path};
    if (folder == path || folder.startsWith(path + u'/'))
        return refused(QStringLiteral("inside itself"));
    // A folder never takes the place of anything.
    return rename(path, folder + u'/' + fileNameOf(path));
}

StoreResult PlaylistStore::renameFolder(const QString &path, const QString &name)
{
    const QString parent = parentOf(path);
    const QString error = nameError(parent, name, path);
    if (!error.isEmpty())
        return refused(error);
    return rename(path, parent + u'/' + name);
}

StoreResult PlaylistStore::deleteFolder(const QString &path)
{
    if (path == kPlaylistFolder)
        return refused(QStringLiteral("the playlist folder stays"));
    return trash(path);
}

void connectToJournal(PlaylistStore *store, journal::Journal *journal)
{
    QObject::connect(store, &PlaylistStore::logLine, journal,
                     [journal](journal::Level level, const QString &text) {
                         journal->add(level, journal::Domain::Library, QString(), text);
                     });
}

} // namespace tacetos::playlists
