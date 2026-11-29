// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "library/librarycontroller.h"

#include <QWidget>
#include <functional>

class QEvent;
class QLabel;
class QPushButton;

namespace tacetos {

// The Library page when the library is not ready (docs/specs/library-screens.md section 3):
// `not-set` and `unavailable`, and the choice of a folder.
class LibraryEmpty : public QWidget
{
    Q_OBJECT

public:
    // Asks the user for a folder, empty for Cancel. The folder dialog of the system.
    using FolderPicker = std::function<QString()>;
    // The question of a folder that `needs-confirmation`: true for "Use this folder".
    using Confirmation = std::function<bool()>;

    LibraryEmpty(LibraryController *controller, QWidget *parent = nullptr);

    // A test gives its own, so no dialog opens.
    void setFolderPicker(FolderPicker picker) { picker_ = std::move(picker); }
    void setConfirmation(Confirmation confirmation) { confirmation_ = std::move(confirmation); }

    // Shows the text and the buttons of the state of the controller.
    void update();

    // The whole choice: the dialog, the checks, the question, the controller.
    void chooseFolder();

    QLabel *title() const { return title_; }
    QLabel *hint() const { return hint_; }
    QLabel *refusal() const { return refusal_; }
    QPushButton *chooseButton() const { return choose_; }
    QPushButton *tryAgainButton() const { return tryAgain_; }

protected:
    void changeEvent(QEvent *event) override;

private:
    LibraryController *controller_;
    FolderPicker picker_;
    Confirmation confirmation_;
    QLabel *mark_;
    QLabel *title_;
    QLabel *hint_;
    QLabel *refusal_;
    QPushButton *choose_;
    QPushButton *tryAgain_;
};

} // namespace tacetos
