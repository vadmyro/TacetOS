// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "journallevel.h"
#include "m3u.h"
#include "resolve.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

namespace tacetos::journal {
class Journal;
}

// The playlist folder of the library (docs/specs/playlists.md section 5). Every path given or
// returned is relative to the root, with '/' (`Playlists/Sport/Run.m3u8`).

namespace tacetos::playlists {

// The folder of the root that holds the playlists.
inline constexpr QLatin1String kPlaylistFolder{"Playlists"};

struct PlaylistInfo
{
    QString path;
    QString folder; // the folder of the file
    QString name;   // the file name without the extension
    bool smart = false;
    bool showExtension = false; // a second playlist with the same name in the folder
};

// A plain playlist as it was read, the starting point of a change of its entries.
struct LoadedPlaylist
{
    QString path;
    QList<LibraryEntry> entries; // `track` is empty for a missing entry
    qint64 size = -1;
    QDateTime modified;
};

// `error` is `empty`, `too-long`, `bad-character`, `bad-edge`, `taken` for a refused name,
// otherwise a text for the message. `path` is the new path of what was changed.
struct StoreResult
{
    bool ok = false;
    QString error;
    QString path;
};

// Section 5.2, the rules of a name on its own: empty when the name is allowed.
QString playlistNameRuleError(const QString &name);

// True for the extensions of a plain playlist, `m3u` and `m3u8`, any letter case.
bool isPlainPlaylistName(const QString &fileName);

// The names of the playlists (without extension) and folders of an absolute folder, case folded.
// `ignore` is a file name left out.
QStringList takenNames(const QString &folder, const QString &ignore = {});

class PlaylistStore : public QObject
{
    Q_OBJECT

public:
    explicit PlaylistStore(const QString &root, QObject *parent = nullptr);

    // Reads the tree again (5.1). Also done after each change.
    void read();
    QStringList folders() const { return m_folders; } // below `Playlists/`
    QList<PlaylistInfo> playlists() const { return m_playlists; }
    int playlistCount(const QString &folder) const; // with those of its subfolders

    // `taken` included. `ignorePath` is the item being renamed or moved.
    QString nameError(const QString &folder, const QString &name,
                      const QString &ignorePath = {}) const;

    bool load(const QString &path, const TrackIndex &index, LoadedPlaylist *out) const;

    // The changes of section 5.3. Those of entries update `playlist` when they succeed (a
    // `.m3u` becomes a `.m3u8`, so its path may change) and leave it alone otherwise.
    StoreResult createPlaylist(const QString &folder, const QString &name);
    StoreResult addTracks(LoadedPlaylist &playlist, qsizetype position, const QStringList &tracks);
    // `position` is the row before which the entries go, counted before the move.
    StoreResult moveEntries(LoadedPlaylist &playlist, const QList<qsizetype> &rows,
                            qsizetype position);
    StoreResult removeEntries(LoadedPlaylist &playlist, const QList<qsizetype> &rows);
    StoreResult removeMissing(LoadedPlaylist &playlist);
    StoreResult renamePlaylist(const QString &path, const QString &name);
    StoreResult movePlaylist(const QString &path, const QString &folder);
    StoreResult deletePlaylist(const QString &path);
    StoreResult createFolder(const QString &parent, const QString &name);
    StoreResult moveFolder(const QString &path, const QString &folder);
    StoreResult renameFolder(const QString &path, const QString &name);
    StoreResult deleteFolder(const QString &path);

signals:
    void changed();
    void logLine(tacetos::journal::Level level, const QString &text);

private:
    QString absolute(const QString &path) const;
    void walk(const QString &folder);
    StoreResult write(LoadedPlaylist &playlist, const QList<LibraryEntry> &entries);
    StoreResult rename(const QString &from, const QString &to);
    StoreResult trash(const QString &path);
    StoreResult done(const QString &path);
    StoreResult failed(const QString &error);
    StoreResult refused(const QString &error) const { return {false, error, {}}; }

    QString m_root;
    QStringList m_folders;
    QList<PlaylistInfo> m_playlists;
    QString m_counts; // the last line of the journal about the tree
};

// The lines of section 10, in the domain `library`.
void connectToJournal(PlaylistStore *store, journal::Journal *journal);

} // namespace tacetos::playlists
