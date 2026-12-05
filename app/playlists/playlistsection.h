// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// The Playlists section of the sidebar (docs/specs/playlists.md 9.1 and 9.4).
#pragma once

#include <QWidget>
#include <cache.h>
#include <functional>
#include <memory>
#include <settings.h>
#include <store.h>

class QLabel;
class QMenu;
class QMimeData;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace tacetos {

class LibraryController;
class RulesEditor;
class TrackModel;

QString trackCountText(qsizetype count);

class PlaylistSection : public QWidget
{
    Q_OBJECT

public:
    // True when the user agrees; `button` is the name of the action.
    using Confirmer = std::function<bool(const QString &text, const QString &button)>;
    // Empty when the user cancels.
    using NameAsker = std::function<QString()>;
    using Reporter = std::function<void(const QString &text)>;
    // Shows the rules editor; true when the user saves.
    using EditorRunner = std::function<bool(RulesEditor &editor)>;

    PlaylistSection(LibraryController *controller, const TrackModel *model,
                    QWidget *parent = nullptr);

    void setConfirmer(Confirmer confirmer) { confirm_ = std::move(confirmer); }
    void setNameAsker(NameAsker asker) { askName_ = std::move(asker); }
    void setErrorReporter(Reporter reporter) { report_ = std::move(reporter); }
    void setEditorRunner(EditorRunner runner) { runEditor_ = std::move(runner); }
    void setFolderOpener(Reporter opener) { open_ = std::move(opener); }

    // Reads the cache and the playlist folder again.
    void refresh();

    playlists::PlaylistStore *store() const { return store_.get(); }
    const playlists::TrackIndex &index() const { return index_; }
    const QList<library::CachedTrack> &tracks() const { return tracks_; }
    const library::CachedTrack *track(const QString &path) const;
    const TrackModel *model() const { return model_; }
    QString root() const { return root_; }
    bool confirm(const QString &text, const QString &button) { return confirm_(text, button); }
    void report(const QString &text) { report_(text); }
    // The text of section 9.7 for an error of the store.
    static QString errorText(const QString &error);
    void openFolderOf(const QString &path);

    QTreeWidget *tree() const { return tree_; }
    QToolButton *addButton() const { return add_; }
    QLabel *emptyLine() const { return empty_; }
    QTreeWidgetItem *item(const QString &path) const;
    // Empty when no playlist is selected.
    QString selected() const;
    void select(const QString &path);
    void clearSelection();

    // The menu of a right click on `item`, owned by the section; null for none.
    QMenu *makeMenu(QTreeWidgetItem *item);
    // `target` null is the title line.
    bool canDrop(const QMimeData *data, const QTreeWidgetItem *target) const;
    bool drop(const QMimeData *data, const QTreeWidgetItem *target);
    QMimeData *dragData(const QTreeWidgetItem *item) const;

    void newPlaylist(const QString &folder);
    void newFolder(const QString &parent);
    void remove(const QTreeWidgetItem *item);
    // The rules editor (9.3): a new playlist in `folder`, or the rules of `path`.
    void newSmartPlaylist(const QString &folder);
    void editRules(const QString &path);
    void addTracks(const QString &playlist, const QStringList &tracks);
    // The two entries of the list of the library (9.4).
    void extendTrackMenu(QMenu *menu, const QStringList &tracks);

signals:
    void playlistSelected(const QString &path);
    void refreshed();
    void importRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void rebuild();
    void editLater(const QString &path);
    void renamed(QTreeWidgetItem *item);
    void fillAddMenu(QMenu *menu, const QString &folder, const QStringList &tracks);
    void createFromFolder(const QString &folder);
    bool succeeded(const playlists::StoreResult &result);
    QString freeName(const QString &folder, const QString &base) const;

    LibraryController *controller_;
    const TrackModel *model_;
    std::unique_ptr<playlists::PlaylistStore> store_;
    QString root_;
    QList<library::CachedTrack> tracks_;
    QHash<QString, qsizetype> byPath_;
    playlists::TrackIndex index_;
    QWidget *title_;
    QToolButton *add_;
    QTreeWidget *tree_;
    QLabel *empty_;
    QMenu *menu_ = nullptr;
    bool building_ = false;
    Confirmer confirm_;
    NameAsker askName_;
    Reporter report_;
    Reporter open_;
    EditorRunner runEditor_;
};

} // namespace tacetos
