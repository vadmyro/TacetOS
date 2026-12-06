// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "findplaylist.h"

#include "libraryconstants.h"
#include "store.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <journal.h>

namespace tacetos::import {

QStringList foundPaths(const QList<FindResult> &results)
{
    QStringList paths;
    for (const FindResult &r : results) {
        if (r.state == FindState::Found && !r.path.isEmpty())
            paths.append(r.path);
    }
    return paths;
}

QString playlistNameFor(const QString &listName)
{
    QString out = listName;
    out.truncate(library::kNameMax - 5); // room for ` (99)`
    if (!out.isEmpty() && out.back().isHighSurrogate())
        out.chop(1);
    for (QChar &c : out) {
        if (c.unicode() < 32 || c.unicode() == 127 || QStringLiteral("/\\:*?\"<>|").contains(c))
            c = u'_';
    }
    for (qsizetype i = 0; i < out.size() && (out.at(i) == u' ' || out.at(i) == u'.'); ++i)
        out[i] = u'_';
    for (qsizetype i = out.size() - 1; i >= 0 && (out.at(i) == u' ' || out.at(i) == u'.'); --i)
        out[i] = u'_';
    return out.isEmpty() ? QStringLiteral("_") : out;
}

QString playlistHash(const QString &root, const QString &path)
{
    QFile file(root + u'/' + path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QString::fromLatin1(
        QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256).toHex());
}

FindPlaylist::FindPlaylist(playlists::PlaylistStore *store, const QString &root, QObject *parent)
    : QObject(parent), m_store(store), m_root(root)
{
}

FindPlaylistResult FindPlaylist::write(const QString &name, const QStringList &tracks)
{
    FindPlaylistResult result;
    const QString folder(playlists::kPlaylistFolder);
    if (!QDir().mkpath(m_root + u'/' + folder)) {
        result.error = QStringLiteral("cannot make the Playlists folder");
        return result;
    }
    QString chosen = playlistNameFor(name);
    for (int n = 2; !m_store->nameError(folder, chosen).isEmpty(); ++n) {
        if (n > 999) {
            result.error = QStringLiteral("no free name");
            return result;
        }
        chosen = QStringLiteral("%1 (%2)").arg(playlistNameFor(name)).arg(n);
    }
    const playlists::StoreResult created = m_store->createPlaylist(folder, chosen);
    if (!created.ok) {
        result.error = created.error;
        return result;
    }
    result.path = created.path;
    if (!tracks.isEmpty()) {
        playlists::LoadedPlaylist loaded;
        if (!m_store->load(created.path, playlists::TrackIndex(), &loaded)) {
            result.error = QStringLiteral("cannot read the playlist");
            return result;
        }
        const playlists::StoreResult added = m_store->addTracks(loaded, 0, tracks);
        if (!added.ok) {
            result.error = added.error;
            return result;
        }
        result.path = added.path;
    }
    result.ok = true;
    result.tracks = int(tracks.size());
    result.sha256 = playlistHash(m_root, result.path);
    emit logLine(journal::Level::Info,
                 QStringLiteral("find playlist written: %1 tracks").arg(tracks.size()));
    return result;
}

FindPlaylistResult FindPlaylist::make(const QString &listName, const QStringList &tracks)
{
    return write(listName, tracks);
}

FindPlaylistResult FindPlaylist::update(const QString &listName, const QString &path,
                                        const QString &sha256, const QStringList &tracks,
                                        bool replaceChanged)
{
    FindPlaylistResult result;
    if (path.isEmpty() || !QFileInfo(m_root + u'/' + path).isFile()) {
        // Gone: made again, with the same name when it is free.
        const QString base = path.isEmpty() ? listName : QFileInfo(path).completeBaseName();
        return write(base, tracks);
    }
    if (!replaceChanged && playlistHash(m_root, path) != sha256) {
        result.needsQuestion = true;
        result.path = path;
        return result;
    }
    playlists::LoadedPlaylist loaded;
    if (!m_store->load(path, playlists::TrackIndex(), &loaded)) {
        result.error = QStringLiteral("cannot read the playlist");
        return result;
    }
    loaded.entries.clear();
    const playlists::StoreResult written = m_store->addTracks(loaded, 0, tracks);
    if (!written.ok) {
        result.error = written.error;
        return result;
    }
    result.ok = true;
    result.path = written.path;
    result.tracks = int(tracks.size());
    result.sha256 = playlistHash(m_root, result.path);
    emit logLine(journal::Level::Info,
                 QStringLiteral("find playlist written: %1 tracks").arg(tracks.size()));
    return result;
}

void connectToJournal(FindPlaylist *playlist, journal::Journal *journal)
{
    QObject::connect(playlist, &FindPlaylist::logLine, journal,
                     [journal](journal::Level level, const QString &text) {
                         journal->add(level, journal::Domain::Library, QString(), text);
                     });
}

} // namespace tacetos::import
