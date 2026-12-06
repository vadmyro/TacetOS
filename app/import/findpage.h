// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "findjob.h"
#include "findstore.h"

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <QWidget>
#include <functional>

class QComboBox;
class QLabel;
class QMenu;
class QProgressBar;
class QPushButton;
class QStackedWidget;
class QTableWidget;

namespace tacetos::playlists {
class PlaylistStore;
}

namespace tacetos {

class LibraryController;

// The filters of the table (docs/specs/import.md section 17.5).
enum class FindFilter {
    All,
    ToCheck,
    Missing,
    Found,
};

// The To find page: the lists kept, their states and the choices of the user (import section
// 17.5). It owns the store of the lists and the check job; the states are worked out again
// after every change of the library.
class FindPage : public QWidget
{
    Q_OBJECT

public:
    // The files of the dialog; empty when the user cancels.
    using Picker = std::function<QStringList()>;
    // True when the user agrees; `button` is the name of the action.
    using Confirmer = std::function<bool(const QString &text, const QString &button)>;
    // The new name; empty when the user cancels.
    using NameAsker = std::function<QString(const QString &current)>;
    using Reporter = std::function<void(const QString &text)>;

    explicit FindPage(LibraryController *controller, QWidget *parent = nullptr);
    ~FindPage() override;

    // The store of the playlists of the library, asked when a playlist is made.
    using StoreProvider = std::function<playlists::PlaylistStore *()>;
    void setPlaylistStore(StoreProvider provider) { playlistStore_ = std::move(provider); }
    void setPicker(Picker picker) { pick_ = std::move(picker); }
    void setConfirmer(Confirmer confirmer) { confirm_ = std::move(confirmer); }
    void setNameAsker(NameAsker asker) { askName_ = std::move(asker); }
    void setReporter(Reporter reporter) { report_ = std::move(reporter); }
    void setFolderOpener(Reporter opener) { open_ = std::move(opener); }

    // Section 17.1: adds the files (CSV, TSV, text, and zips of CSV files) as lists.
    void addFiles(const QStringList &paths);
    // Works the states out again, in the thread of the job.
    void check();

    // Entries missing or to check in every list, for the sidebar.
    int attentionCount() const { return attention_; }
    const import::FindStore *store() const { return store_; }
    QString currentId() const { return currentId_; }
    void showList(const QString &id);
    FindFilter filter() const { return filter_; }
    void setFilter(FindFilter filter);

    // The actions of the table and of the buttons, for the page and for the tests. `entry` is
    // the row of the entry in its list.
    void choose(int entry);
    void notThis(int entry);
    void undoChoice(int entry);
    void copyMissing();
    void makePlaylist();
    void renameList();
    void deleteList();
    // The right click menu of an entry; the caller owns it.
    QMenu *entryMenu(int entry);

    QStackedWidget *stack() const { return stack_; }
    QWidget *emptyView() const { return empty_; }
    QPushButton *emptyAddButton() const { return emptyAdd_; }
    QComboBox *combo() const { return combo_; }
    QLabel *countsLabel() const { return counts_; }
    QLabel *messageLabel() const { return message_; }
    QPushButton *playlistButton() const { return playlist_; }
    QPushButton *copyButton() const { return copy_; }
    QPushButton *renameButton() const { return rename_; }
    QPushButton *deleteButton() const { return delete_; }
    QPushButton *filterButton(FindFilter filter) const { return filters_[int(filter)]; }
    QTableWidget *table() const { return table_; }
    QProgressBar *bar() const { return bar_; }
    // The entry shown in a row of the table.
    int entryOfRow(int row) const;
    // The two buttons of a row to check, null for another state.
    QPushButton *thisOneButton(int row) const;
    QPushButton *notThisButton(int row) const;

signals:
    void attentionChanged(int count);
    // A double click on a found entry: show the track in the Library page.
    void showInLibraryRequested(const QString &path);
    // A playlist was made or updated: the sidebar reads the folder again.
    void playlistWritten();

protected:
    void showEvent(QShowEvent *event) override;

private:
    const import::FindList *current() const;
    QList<import::FindResult> resultsOf(const QString &id) const;
    void rebuildCombo();
    void refreshView();
    void fillTable(const import::FindList &list, const QList<import::FindResult> &results);
    void onFinished(const import::FindReport &report);
    void onComboActivated(int index);
    void addFromDialog();
    bool confirm(const QString &text, const QString &button);
    void report(const QString &text);
    QString entryText(const import::ListEntry &entry) const;
    QString stateText(const import::ListEntry &entry, const import::FindResult &result) const;
    void updateAttention();

    LibraryController *controller_;
    import::FindStore *store_;
    import::FindJob *job_;
    StoreProvider playlistStore_;
    Picker pick_;
    Confirmer confirm_;
    NameAsker askName_;
    Reporter report_;
    Reporter open_;

    QHash<QString, QList<import::FindResult>> results_;
    QString currentId_;
    FindFilter filter_ = FindFilter::All;
    bool filterAuto_ = true;
    int attention_ = 0;
    QList<int> rowEntries_;

    QStackedWidget *stack_;
    QWidget *empty_;
    QPushButton *emptyAdd_;
    QComboBox *combo_;
    QLabel *counts_;
    QLabel *message_;
    QPushButton *playlist_;
    QPushButton *copy_;
    QPushButton *rename_;
    QPushButton *delete_;
    QPushButton *filters_[4] = {};
    QTableWidget *table_;
    QProgressBar *bar_;
};

} // namespace tacetos
