// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QPixmap>
#include <QWidget>

class QFrame;
class QLabel;
class QPushButton;
class QVBoxLayout;

namespace tacetos {

// The mark of the logo, drawn at this height for the screen of `widget`: the white one when the
// window colour of `widget` is dark.
QPixmap libraryMark(const QWidget *widget, int height);

// A page of the library and, for To sort and Rules, the banner of a broken `Library.json`
// (docs/specs/library-screens.md sections 2 and 3). The header is the one of the main window.
// The page puts its own widget in `body()`.
class LibraryFrame : public QWidget
{
    Q_OBJECT

public:
    explicit LibraryFrame(bool withBanner, QWidget *parent = nullptr);

    QWidget *body() const { return body_; }

    // The banner says why `Library.json` cannot be used, hidden when `problem` is empty.
    void setSettingsProblem(const QString &problem);
    QFrame *banner() const { return banner_; }
    QLabel *bannerText() const { return bannerText_; }
    QPushButton *bannerButton() const { return bannerButton_; }

signals:
    void tryAgainClicked();

private:
    QFrame *banner_ = nullptr;
    QLabel *bannerText_ = nullptr;
    QPushButton *bannerButton_ = nullptr;
    QWidget *body_;
};

} // namespace tacetos
