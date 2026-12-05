// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "tagwriter.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QWidget>
#include <functional>

class QComboBox;
class QEvent;
class QLabel;
class QLineEdit;
class QMenu;
class QPushButton;
class QStackedWidget;
class QTableView;
class QTimer;

namespace tacetos {

class LibraryController;
class ThumbnailCache;
class TrackFilterModel;
class TrackModel;

// Docs/specs/library-screens.md section 16: the list follows the search this long after the
// last key.
inline constexpr int SEARCH_DELAY_MS = 150;
// Section 5.2: the row height of the list.
inline constexpr int ROW_HEIGHT = 40;

// Sections 7.3 and 12: the refusal of a tag write as a sentence.
QString writeRefusalText(const library::WriteResult &result);

// The list of the library (section 5): the search, the three filters, the tracks, the footer
// and the menu of a right click.
class LibraryPage : public QWidget
{
    Q_OBJECT

public:
    using FolderOpener = std::function<void(const QString &folder)>;
    // Shows the tracks a write of categories could not change (section 7.3).
    using FailureReporter = std::function<void(const QString &text)>;

    explicit LibraryPage(LibraryController *controller, QWidget *parent = nullptr);

    // A test gives its own, so no window opens.
    void setFolderOpener(FolderOpener opener) { folderOpener_ = std::move(opener); }
    void setFailureReporter(FailureReporter reporter) { failureReporter_ = std::move(reporter); }

    // Reads `Library.json` and the cache again, keeping the selection, the current row and the
    // scroll position (section 5.1).
    void reload();

    TrackModel *model() const { return model_; }
    ThumbnailCache *thumbnails() const { return thumbs_; }
    TrackFilterModel *proxy() const { return proxy_; }
    QTableView *table() const { return table_; }
    QLineEdit *search() const { return search_; }
    QComboBox *genreFilter() const { return genre_; }
    QComboBox *languageFilter() const { return language_; }
    QComboBox *categoryFilter() const { return category_; }
    QLabel *footer() const { return footer_; }
    QWidget *noMatch() const { return noMatch_; }
    QPushButton *clearFiltersButton() const { return clearFilters_; }

    // The paths (relative to the root) of the selected rows, in the order of the screen.
    QStringList selectedPaths() const;
    // The path of the current row, empty for none.
    QString currentPath() const;
    void selectPaths(const QStringList &paths);

    // Puts the focus in the search (Ctrl+F).
    void focusSearch();
    // Applies the search text now, without waiting for the delay.
    void applySearchNow();
    // Section 5.5: the four go back to nothing.
    void clearAll();

    // Section 5.2: shows or hides a column (Title is always shown). Kept in the settings of the
    // app, group `library/list`.
    void setColumnShown(int column, bool shown);
    bool columnShown(int column) const;

    // The menu of the header of the columns, and the menu of a right click on the selection
    // (null with no selection). The page owns them.
    QMenu *makeHeaderMenu();
    QMenu *makeRowMenu();
    // The same menu for these tracks, also used by the page of a playlist.
    QMenu *makeRowMenu(const QStringList &paths);
    // Adds the entries of the playlists to that menu (playlists.md 9.4).
    void setRowMenuExtender(std::function<void(QMenu *, const QStringList &)> extender)
    {
        menuExtender_ = std::move(extender);
    }

    // Section 5.7: the same writes as the editor of section 7.4. Adds or removes `category`
    // to every selected track, one write per track.
    void setCategoryOfSelection(const QString &category, bool on);
    // Opens the folder of the first selected track.
    void showFirstInFileManager();

signals:
    // Double click, Enter or "Edit tags...": the paths of the tracks to edit (section 7).
    void editRequested(const QStringList &paths);
    // The writes of a change of categories are all done.
    void categoriesWritten();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void setCategory(const QStringList &paths, const QString &category, bool on);
    void showInFileManager(const QStringList &paths);
    std::function<void(QMenu *, const QStringList &)> menuExtender_;
    void buildFilters();
    void applyFilters();
    void updateFooter();
    void saveColumns();
    void restoreColumns();
    void retainVisibleThumbnails();
    void showRowMenu(const QPoint &pos);
    void showHeaderMenu(const QPoint &pos);

    LibraryController *controller_;
    TrackModel *model_;
    ThumbnailCache *thumbs_;
    TrackFilterModel *proxy_;
    QLineEdit *search_;
    QComboBox *genre_;
    QComboBox *language_;
    QComboBox *category_;
    QStackedWidget *stack_;
    QTableView *table_;
    QWidget *noMatch_;
    QPushButton *clearFilters_;
    QLabel *footer_;
    QTimer *searchTimer_;
    QPointer<QMenu> menu_;
    FolderOpener folderOpener_;
    FailureReporter failureReporter_;
    bool restoring_ = false;
    // The writes of a change of categories: job number to path, the result each one gave.
    QHash<quint64, QString> writeJobs_;
    QHash<QString, library::WriteResult> writeResults_;
    int writesTotal_ = 0;
    int writesDone_ = 0;
    QStringList failures_;
    QMetaObject::Connection writeConnections_[2];
};

} // namespace tacetos
