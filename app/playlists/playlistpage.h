// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// The page of one playlist (docs/specs/playlists.md 9.2).
#pragma once

#include <QWidget>
#include <store.h>

class QFileSystemWatcher;
class QLabel;
class QMenu;
class QPushButton;
class QTableWidget;

namespace tacetos {

class PlaylistSection;

class PlaylistPage : public QWidget
{
    Q_OBJECT

public:
    explicit PlaylistPage(PlaylistSection *section, QWidget *parent = nullptr);

    void showPlaylist(const QString &path);
    void reload();
    QString path() const { return path_; }

    QTableWidget *table() const { return table_; }
    QLabel *nameLabel() const { return name_; }
    QLabel *countLine() const { return count_; }
    QLabel *rulesLine() const { return rules_; }
    QLabel *missingLine() const { return missing_; }
    QPushButton *removeMissingButton() const { return removeMissing_; }
    QPushButton *shuffleButton() const { return shuffle_; }
    QPushButton *editButton() const { return edit_; }

    // Only for a plain playlist. `row` is the row before which they go.
    bool editable() const { return editable_; }
    void insertTracks(int row, const QStringList &tracks);
    void moveRows(int row);
    void moveSelection(int step); // Alt+Up and Alt+Down
    void removeSelection();
    // The paths of the found tracks selected.
    QStringList selectedTracks() const;

signals:
    // A right click on found tracks: the window fills the menu and shows it.
    void trackMenuRequested(const QStringList &tracks, const QPoint &position);

private:
    QList<qsizetype> selectedRows() const;
    void selectRows(qsizetype first, qsizetype count);
    void addRow(const QString &track, const QString &text);
    void apply(const playlists::StoreResult &result);
    void shuffle();

    PlaylistSection *section_;
    QString path_;
    bool editable_ = false;
    playlists::LoadedPlaylist loaded_;
    QFileSystemWatcher *watcher_;
    QLabel *name_;
    QLabel *count_;
    QLabel *rules_;
    QPushButton *edit_;
    QPushButton *shuffle_;
    QTableWidget *table_;
    QWidget *footer_;
    QLabel *missing_;
    QPushButton *removeMissing_;
};

} // namespace tacetos
