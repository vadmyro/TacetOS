// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QWidget>
#include <functional>

class QLabel;
class QPushButton;
class QRadioButton;

namespace tacetos {

class LibraryController;

// The Import section of the Rules page (docs/specs/import.md section 17.4).
class ImportSettingsView : public QWidget
{
    Q_OBJECT

public:
    explicit ImportSettingsView(LibraryController *controller, QWidget *parent = nullptr);

    // The folder dialog of Choose... and Change...; a test gives its own. Empty for Cancel.
    void setFolderPicker(std::function<QString()> picker) { picker_ = std::move(picker); }

    // Reads the settings again.
    void reload();

    QRadioButton *copyButton() const { return copy_; }
    QRadioButton *moveButton() const { return move_; }
    QLabel *watchedLabel() const { return path_; }
    QLabel *messageLabel() const { return message_; }
    QPushButton *chooseButton() const { return choose_; }
    QPushButton *stopButton() const { return stop_; }
    QPushButton *checkButton() const { return check_; }
    QLabel *noteLabel() const { return note_; }

private:
    void pick();

    LibraryController *controller_;
    std::function<QString()> picker_;
    QRadioButton *copy_;
    QRadioButton *move_;
    QLabel *path_;
    QLabel *note_;
    QLabel *message_;
    QPushButton *choose_;
    QPushButton *stop_;
    QPushButton *check_;
};

} // namespace tacetos
