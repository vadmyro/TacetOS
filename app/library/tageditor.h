// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "artisttable.h"
#include "cache.h"
#include "placing.h"
#include "settings.h"
#include "sorting.h"
#include "tagwriter.h"

#include <QCheckBox>
#include <QDialog>
#include <QHash>
#include <QList>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <functional>

class QLabel;
class QLineEdit;
class QPushButton;

namespace tacetos {

class CoverView;
class LibraryController;
class ThumbnailCache;

// Docs/specs/library-screens.md section 7.2: where the tracks go when Save is pressed, from
// the tags as they will be and the rules functions only (no disk read). The text of the line
// under the fields, empty when nothing is to be shown. `changes` is applied to every track
// (only the fields that make the path matter).
QString placementLine(const QList<library::CachedTrack> &tracks, const library::TagChanges &changes,
                      const library::LibrarySettings &settings, const library::ArtistTable &table);

// Section 7.1: the message under the field of a new category, for the rule of `library.md`
// section 9 that the name breaks.
QString categoryProblemText(const library::SettingsProblem &problem);

// What Save does (section 7.3), alive after the dialog is closed: the new category is saved,
// then one tag write per track, then the placing again of the tracks of `Music/` and the sort of
// the tracks of the inbox that were written. The failures are listed at the end.
class TagSaver : public QObject
{
    Q_OBJECT

public:
    struct Edit
    {
        library::CachedTrack track;
        library::TagChanges changes;
    };
    // Shows the text of the failures (a message box when not set).
    using FailureReporter = std::function<void(const QString &text)>;

    explicit TagSaver(LibraryController *controller, QObject *parent = nullptr);

    void setFailureReporter(FailureReporter reporter) { failureReporter_ = std::move(reporter); }
    // `newCategories` is empty for none. Does nothing while a save runs.
    void start(const QList<Edit> &edits, const QStringList &newCategories);
    bool busy() const { return running_; }

signals:
    // Everything is done, the failures are shown.
    void finished();

private:
    void startWrites();
    void onJobFinished(quint64 id, bool ran);
    void finishWrites();
    void finishAll();
    void sayFailure(const QString &path, const QString &text);

    LibraryController *controller_;
    FailureReporter failureReporter_;
    bool running_ = false;
    QList<Edit> edits_;
    QSet<quint64> categoryJobs_;
    QStringList placePaths_;
    QStringList sortPaths_;
    QString categoryRefusal_;
    QHash<quint64, QString> writeJobs_; // job > absolute path
    QHash<QString, library::WriteResult> results_;
    QHash<quint64, int> finalJobs_; // the placing and the sort that follow
    int writesDone_ = 0;
    int writesTotal_ = 0;
    QStringList failures_;
    QMetaObject::Connection connections_[5];
    library::PlacingReport placing_;
    bool placingAsked_ = false;
    library::SortReport sort_;
    bool sortAsked_ = false;
};

// A check box whose click goes from partly checked to checked to empty (section 7.1).
class CategoryBox : public QCheckBox
{
    Q_OBJECT

public:
    using QCheckBox::QCheckBox;

protected:
    void nextCheckState() override;
};

// The dialog of section 7, modal to its parent, for the tracks of the list or of To sort.
class TagEditor : public QDialog
{
    Q_OBJECT

public:
    enum Field { Title, Artist, AlbumArtist, Album, Track, Disc, FieldCount };

    // `tracks` are the rows of the cache (paths relative to the library folder).
    TagEditor(LibraryController *controller, ThumbnailCache *thumbnails,
              const QList<library::CachedTrack> &tracks, QWidget *parent = nullptr);

    void setFailureReporter(TagSaver::FailureReporter reporter);

    QLineEdit *edit(Field field) const { return edits_[field]; }
    QLabel *fieldMessage(Field field) const { return messages_[field]; }
    QLabel *notice() const { return notice_; }
    QLabel *placement() const { return placement_; }
    QLabel *newCategoryMessage() const { return newMessage_; }
    QPushButton *saveButton() const { return save_; }
    QPushButton *cancelButton() const { return cancel_; }
    QPushButton *newCategoryButton() const { return newButton_; }
    QLineEdit *newCategoryEdit() const { return newEdit_; }
    CoverView *cover() const { return cover_; }
    // The check boxes, in the order of the screen: the known categories, then the unknown ones.
    QList<CategoryBox *> categoryBoxes() const { return boxes_; }
    CategoryBox *categoryBox(const QString &name) const;

    // The tracks that can be written (the other formats are left out) and what Save writes.
    int writableCount() const { return int(writable_.size()); }
    library::TagChanges changes() const;
    // One edit per writable track that changes: the fields, and its own list of categories.
    QList<TagSaver::Edit> edits() const;
    // Enter in the line of the new category: adds the category, checked, when its name is right.
    bool addNewCategory();
    // Save: the same as the button. The dialog closes at once.
    void save();

private:
    void build();
    void fillFields();
    void fillCategories();
    void addCategoryBox(const QString &name, Qt::CheckState state, bool known);
    void refresh();
    QString fieldProblem(Field field) const;
    bool fieldChanged(Field field) const;
    QString checkNewName(const QString &name) const;

    LibraryController *controller_;
    ThumbnailCache *thumbnails_;
    QList<library::CachedTrack> all_;
    QList<library::CachedTrack> writable_;
    QStringList readOnlyFormats_;
    library::LibrarySettings settings_;
    library::ArtistTable table_;
    bool settingsBroken_ = false;
    QString originals_[FieldCount];
    QLineEdit *edits_[FieldCount] = {};
    QLabel *messages_[FieldCount] = {};
    QLabel *notice_ = nullptr;
    QLabel *placement_ = nullptr;
    QLabel *newMessage_ = nullptr;
    QLineEdit *newEdit_ = nullptr;
    QPushButton *newButton_ = nullptr;
    QPushButton *save_ = nullptr;
    QPushButton *cancel_ = nullptr;
    CoverView *cover_ = nullptr;
    QWidget *categoryHost_ = nullptr;
    QList<CategoryBox *> boxes_;
    QStringList knownNames_;
    QMap<QString, Qt::CheckState> initial_;
    QStringList added_; // new categories of this dialog, not yet in the settings
    TagSaver::FailureReporter failureReporter_;
    bool saved_ = false;
};

} // namespace tacetos
