// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "artistfile.h"
#include "rulesjobs.h"
#include "settings.h"

#include <QList>
#include <QPointer>
#include <QStringList>
#include <QWidget>
#include <functional>
#include <optional>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTableView;

namespace tacetos {

class ArtistTableModel;
class ImportSettingsView;
class LibraryController;

// The editor of the rules (docs/specs/library-screens.md section 10): the library folder, the
// genres, the languages, the categories and the artist table. Every change is a job of the
// worker; the buttons are off while one runs, and the page reads the files again after it.
class RulesPage : public QWidget
{
    Q_OBJECT

public:
    // The question of a change: its text and the buttons that go on (a "Cancel" is added at the
    // end). Gives the index of the button chosen, -1 for Cancel.
    using Asker = std::function<int(const QString &text, const QStringList &buttons)>;
    // The name asked for an Add or a Rename: gives the name, empty for Cancel. `check` gives the
    // message of a name that cannot be used (empty when it can), shown under the field.
    using NamePrompt = std::function<QString(const QString &title, const QString &initial,
                                             const std::function<QString(const QString &)> &check)>;
    // The file of an import, empty for Cancel.
    using FilePicker = std::function<QString()>;
    // The dialog of section 10.7: `useImportedPlaces` when the box is checked; nothing for
    // Cancel.
    using ImportChoice = std::function<std::optional<bool>(const library::ImportPlan &plan)>;
    using FolderOpener = std::function<void(const QString &folder)>;

    enum class Section { Genres, Languages, Categories };

    RulesPage(LibraryController *controller, QWidget *parent = nullptr);

    // A test gives its own, so no dialog opens.
    void setAsker(Asker asker) { asker_ = std::move(asker); }
    void setNamePrompt(NamePrompt prompt) { namePrompt_ = std::move(prompt); }
    void setFilePicker(FilePicker picker) { filePicker_ = std::move(picker); }
    void setImportChoice(ImportChoice choice) { importChoice_ = std::move(choice); }
    void setFolderOpener(FolderOpener opener) { folderOpener_ = std::move(opener); }
    // The file manager is not opened and the folder dialog not shown: Change folder runs this.
    void setFolderChanger(std::function<void()> changer) { folderChanger_ = std::move(changer); }

    // Reads `Library.json`, `Artists.tsv` and the cache again.
    void reload();

    // A rules job or a placing runs, or the settings are broken (everything off).
    bool busy() const { return pending_ != Pending::None; }
    bool readOnly() const { return readOnly_; }
    const library::LibrarySettings &settings() const { return settings_; }

    // The actions of the buttons, with the name given (Add, Rename) or the selected one.
    // A Rename and a Remove ask their question first.
    void addName(Section section, const QString &name);
    void renameName(Section section, const QString &name, const QString &newName);
    void removeName(Section section, const QString &name);
    void moveName(Section section, const QString &name, int position);
    void addFoundCategory(const QString &name);
    // The table: Remove takes the lines of the rows selected, Import asks for a file.
    void removeSelectedArtists();
    void importArtists();

    QLabel *message() const { return message_; }
    QLabel *folderLabel() const { return folderLabel_; }
    ImportSettingsView *importSettings() const { return importSettings_; }
    QPushButton *showButton() const { return show_; }
    QPushButton *changeButton() const { return change_; }
    QListWidget *list(Section section) const;
    QListWidget *foundList() const { return found_; }
    QPushButton *addButton(Section section) const;
    QPushButton *renameButton(Section section) const;
    QPushButton *removeButton(Section section) const;
    QPushButton *upButton(Section section) const;
    QPushButton *downButton(Section section) const;
    QPushButton *addToListButton() const { return addToList_; }
    QLineEdit *search() const { return search_; }
    QTableView *table() const { return table_; }
    ArtistTableModel *model() const { return model_; }
    QPushButton *addArtistButton() const { return addArtist_; }
    QPushButton *removeArtistButton() const { return removeArtist_; }
    QPushButton *importButton() const { return import_; }
    QLabel *otherLines() const { return otherLines_; }

signals:
    // A change ended (done or refused) and the page read the files again.
    void changeFinished();

private:
    enum class Pending { None, Preview, Job, Table, Placing };

    struct Block
    {
        QListWidget *list = nullptr;
        QPushButton *add = nullptr;
        QPushButton *rename = nullptr;
        QPushButton *remove = nullptr;
        QPushButton *up = nullptr;
        QPushButton *down = nullptr;
    };

    struct TableJob;

    Block buildBlock(const QString &title, Section section, QWidget *parent);
    QStringList namesOf(Section section) const;
    bool isCategory(Section section) const { return section == Section::Categories; }
    library::PlacePart partOf(Section section) const;
    QString check(Section section, const QString &candidate, const QString &old) const;
    void bindWorker();
    void updateButtons();
    void say(const QString &text);

    void startChange(library::RulesChange change);
    void sendJob(const library::RulesChange &change);
    void onRulesFinished(const library::RulesReport &report);
    void finishChange();

    void runTableJob(const TableJob &job);
    void onTableDone(const QString &refusal, const QString &problem,
                     const library::FileStamp &stamp);
    void placeAgain(const QStringList &paths);

    int ask(const QString &text, const QStringList &buttons);
    QStringList tracksOfLine(int line) const;
    void editArtist(int line, const QString &name, const QString &genre, const QString &language);
    void addArtist(const QString &name, const QString &genre, const QString &language);
    QString changedOutsideFile() const;
    void showFolder();
    void changeFolder();

    LibraryController *controller_;
    QPointer<QObject> boundWorker_;
    QList<QMetaObject::Connection> connections_;
    Asker asker_;
    NamePrompt namePrompt_;
    FilePicker filePicker_;
    ImportChoice importChoice_;
    FolderOpener folderOpener_;
    std::function<void()> folderChanger_;

    // What the page read.
    library::LibrarySettings settings_;
    library::ArtistFile artists_;
    QByteArray artistBytes_;
    library::FileStamp settingsStamp_;
    library::FileStamp artistsStamp_;
    QList<library::CachedTrack> tracks_;
    bool readOnly_ = false;

    Pending pending_ = Pending::None;
    library::RulesChange pendingChange_; // the change asked, for the question after a preview
    quint64 tableJobId_ = 0;
    // The tracks to place again once Artists.tsv is written, one list per new place.
    QList<QStringList> movesAfter_;
    QStringList movesPlaces_;
    bool askBeforePlacing_ = false; // an import asks after the write, an edit asked before

    QLabel *message_ = nullptr;
    QLabel *folderLabel_ = nullptr;
    ImportSettingsView *importSettings_ = nullptr;
    QPushButton *show_ = nullptr;
    QPushButton *change_ = nullptr;
    Block blocks_[3];
    QListWidget *found_ = nullptr;
    QPushButton *addToList_ = nullptr;
    QLineEdit *search_ = nullptr;
    QTableView *table_ = nullptr;
    ArtistTableModel *model_ = nullptr;
    QPushButton *addArtist_ = nullptr;
    QPushButton *removeArtist_ = nullptr;
    QPushButton *import_ = nullptr;
    QLabel *otherLines_ = nullptr;
};

} // namespace tacetos
