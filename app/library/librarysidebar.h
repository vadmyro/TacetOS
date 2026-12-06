// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "library/librarycontroller.h"

#include <QWidget>

class QLabel;
class QProgressBar;
class QPushButton;

namespace tacetos {

// The pages of the main window, in the order of the sidebar (docs/specs/library-screens.md
// section 2).
enum class MainPage {
    Ipods,
    Library,
    ToSort,
    Rules,
    // After To sort in the sidebar, Ctrl+5 (import.md 17.5).
    ToFind,
};

// The sidebar: five items with their counts, and the status of the scan at the bottom
// (sections 2 and 4). It shows what it is given and says which page the user asks for.
class LibrarySidebar : public QWidget
{
    Q_OBJECT

public:
    explicit LibrarySidebar(QWidget *parent = nullptr);

    QPushButton *item(MainPage page) const { return items_[int(page)]; }
    MainPage current() const { return current_; }
    void setCurrent(MainPage page);
    // No item of the four pages keeps its mark: a playlist is shown.
    void clearCurrent();
    // The Playlists section, under Rules (playlists.md 9.1).
    void setPlaylistSection(QWidget *section);

    // Without a library, only iPods is shown.
    void setLibraryShown(bool shown);
    // To sort and Rules are disabled when the library is not ready.
    void setLibraryReady(bool ready);
    // The count of an item, hidden when `visible` is false.
    void setCount(MainPage page, int count, bool visible = true);

    void setStatus(const ScanStatus &status);

    QPushButton *stopButton() const { return stop_; }
    QLabel *statusFirstLine() const { return first_; }
    QLabel *statusSecondLine() const { return second_; }
    QProgressBar *statusBar() const { return bar_; }
    QLabel *countLabel(MainPage page) const { return counts_[int(page)]; }

signals:
    void pageRequested(tacetos::MainPage page);
    void stopRequested();

private:
    void updateAccessibleName(MainPage page);

    QPushButton *items_[5] = {};
    QLabel *names_[5] = {};
    QLabel *counts_[5] = {};
    int numbers_[5] = {};
    bool numberShown_[5] = {};
    MainPage current_ = MainPage::Ipods;
    bool libraryShown_ = true;
    bool libraryReady_ = true;
    QWidget *playlists_ = nullptr;
    QWidget *status_;
    QLabel *first_;
    QLabel *second_;
    QProgressBar *bar_;
    QPushButton *stop_;
};

} // namespace tacetos
