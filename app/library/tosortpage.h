// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "artistfile.h"
#include "artisttable.h"
#include "cache.h"
#include "rulesjobs.h"
#include "settings.h"
#include "sorting.h"

#include <QHash>
#include <QList>
#include <QPointer>
#include <QStringList>
#include <QWidget>
#include <functional>

class QAction;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;

namespace tacetos {

class LibraryController;

// The page of the files left in the inbox (docs/specs/library-screens.md section 8): the plan
// of the sort, one line per artist that the table does not place, the files without an artist
// tag, the duplicates and the files that cannot be read. The plan is made by the worker.
class ToSortPage : public QWidget
{
    Q_OBJECT

public:
    // The question of a removal: its text and the buttons that go on (a "Cancel" is added at
    // the end). Gives the index of the button chosen, -1 for Cancel.
    using Asker = std::function<int(const QString &text, const QStringList &buttons)>;
    // A message with an OK button.
    using Notifier = std::function<void(const QString &text)>;
    // Moves a file (absolute path) to the trash of the system. Gives false, and the reason in
    // `error`, when the system refuses.
    using Trasher = std::function<bool(const QString &path, QString *error)>;
    using FolderOpener = std::function<void(const QString &folder)>;

    // One line of "Not in the artist table".
    struct NameLine
    {
        QString key;       // the first name after normalisation
        QString lookedUp;  // the looked-up name of its first file
        QStringList paths; // the files of the group, in the order of the plan
        library::UnsortedReason reason = library::UnsortedReason::NotInTable;
        QString firstName;  // as written in the first file
        int tableLine = -1; // the line of the table found, for `invalid-place`
        QString tableName;  // the name of that line
        QLabel *title = nullptr;
        QLabel *count = nullptr;
        QLineEdit *name = nullptr;
        QComboBox *genre = nullptr;
        QComboBox *language = nullptr;
        QLabel *note = nullptr;
        QPushButton *sort = nullptr;
    };

    // One line of "Already in the library".
    struct DuplicateLine
    {
        library::SortDuplicate duplicate;
        QPushButton *showBoth = nullptr;
        QPushButton *remove = nullptr;
    };

    explicit ToSortPage(LibraryController *controller, QWidget *parent = nullptr);

    // A test gives its own, so no dialog opens and no window shows.
    void setAsker(Asker asker) { asker_ = std::move(asker); }
    void setNotifier(Notifier notifier) { notifier_ = std::move(notifier); }
    void setTrasher(Trasher trasher) { trasher_ = std::move(trasher); }
    void setFolderOpener(FolderOpener opener) { folderOpener_ = std::move(opener); }

    // Asks the worker for the plan again (section 8.1).
    void reload();

    // The plan was read and the page built from it.
    bool planned() const { return planned_; }
    // A plan was asked and its answer, or the one asked after it, has not come yet.
    bool planPending() const { return planAsked_ || planAgain_; }
    // The inbox holds nothing: the page shows "Nothing to sort.".
    bool inboxEmpty() const { return planned_ && inboxFiles_ == 0; }
    // A sort runs: both kinds of Sort are off.
    bool sorting() const { return sorting_; }
    const library::SortPlan &plan() const { return plan_; }

    // The actions of the buttons.
    void sortInbox();
    void sortLine(int index);
    void removeDuplicate(int index);
    void showBoth(int index);
    void showUnreadable(int index);
    void editTags(int index);
    void showInbox();

    QLabel *holds() const { return holds_; }
    QLabel *canSort() const { return canSort_; }
    QPushButton *sortInboxButton() const { return sortAll_; }
    QPushButton *importButton() const { return importMusic_; }
    QAction *chooseFilesAction() const { return chooseFiles_; }
    QAction *chooseFolderAction() const { return chooseFolder_; }
    QLabel *emptyDropLabel() const { return emptyDrop_; }
    QLabel *summary() const { return summary_; }
    QLabel *failed() const { return failed_; }
    QLabel *reading() const { return reading_; }
    QLabel *emptyTitle() const { return emptyTitle_; }
    QLabel *emptyText() const { return emptyText_; }
    QPushButton *showInboxButton() const { return showInbox_; }

    const QList<NameLine> &artistLines() const { return lines_; }
    // The headings of the sections shown, in order.
    QStringList sectionTitles() const { return sectionTitles_; }
    // "No artist tag": the paths, and their Edit tags buttons.
    QStringList noArtistPaths() const { return noArtist_; }
    QList<QPushButton *> editButtons() const { return editButtons_; }
    const QList<DuplicateLine> &duplicateLines() const { return duplicates_; }
    QStringList unreadablePaths() const { return unreadable_; }
    QList<QPushButton *> showButtons() const { return showButtons_; }

signals:
    // Edit tags: the tracks (rows of the cache, paths relative to the library folder).
    void editRequested(const QList<library::CachedTrack> &tracks);
    // The page was rebuilt from a plan.
    void planShown();
    // A sort ended and its summary is shown.
    void sortDone();

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    struct Typed
    {
        QString name;
        QString genre;
        QString language;
    };

    void bindWorker();
    void onPlanReady(const library::SortPlan &plan);
    void onSortFinished(const library::SortReport &report);
    void build();
    void clearContent();
    void buildNameLine(NameLine &line, QWidget *parent);
    void updateLine(int index);
    void updateButtons();
    static bool nameValid(const QString &name);
    void startSort(const QStringList &paths, bool whole);
    void runTableChange(const NameLine &line, const QString &name, const library::Place &place);
    void onTableDone(const QString &refusal, const QString &problem, const QStringList &paths);
    void setRole(QLabel *label, const char *role);
    QString inboxName(const QString &path) const;
    QString absolute(const QString &relative) const;
    void openFolder(const QString &folder);
    int ask(const QString &text, const QStringList &buttons);

    LibraryController *controller_;
    QPointer<QObject> boundWorker_;
    QList<QMetaObject::Connection> connections_;
    Asker asker_;
    Notifier notifier_;
    Trasher trasher_;
    FolderOpener folderOpener_;

    // What the page read with the plan.
    library::SortPlan plan_;
    library::LibrarySettings settings_;
    library::ArtistFile artists_;
    library::ArtistTable table_;
    library::FileStamp artistsStamp_;
    QHash<QString, library::CachedTrack> tracks_; // the inbox, by path
    int inboxFiles_ = 0;
    bool planned_ = false;
    bool planAsked_ = false;
    bool planAgain_ = false;
    bool sorting_ = false;
    bool tableJobRuns_ = false;
    quint64 tableJobId_ = 0;
    quint64 sortJobId_ = 0;
    QHash<QString, QString> invalidPlaces_; // the place text of the line found, by key
    QHash<QString, Typed> typed_; // what the user typed, by key of a line, kept across plans

    QList<NameLine> lines_;
    QStringList sectionTitles_;
    QStringList noArtist_;
    QList<QPushButton *> editButtons_;
    QList<DuplicateLine> duplicates_;
    QStringList unreadable_;
    QList<QPushButton *> showButtons_;

    QLabel *holds_ = nullptr;
    QLabel *canSort_ = nullptr;
    QPushButton *sortAll_ = nullptr;
    QPushButton *importMusic_ = nullptr;
    QAction *chooseFiles_ = nullptr;
    QAction *chooseFolder_ = nullptr;
    QLabel *emptyDrop_ = nullptr;
    QLabel *summary_ = nullptr;
    QLabel *failed_ = nullptr;
    QLabel *reading_ = nullptr;
    QWidget *top_ = nullptr;
    QScrollArea *scroll_ = nullptr;
    QWidget *content_ = nullptr;
    QWidget *empty_ = nullptr;
    QLabel *emptyTitle_ = nullptr;
    QLabel *emptyText_ = nullptr;
    QPushButton *showInbox_ = nullptr;
};

} // namespace tacetos
