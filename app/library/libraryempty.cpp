// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "library/libraryempty.h"

#include "library/libraryframe.h"
#include "style/appfont.h"

#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

namespace tacetos {

using namespace library;

namespace {

QString ltr(const char *text)
{
    return QCoreApplication::translate("library", text);
}

// The path with the home folder as `~`.
QString shortPath(const QString &path)
{
    const QString home = QDir::cleanPath(QDir::homePath());
    if (!home.isEmpty() && (path == home || path.startsWith(home + QLatin1Char('/'))))
        return QStringLiteral("~") + path.mid(home.size());
    return path;
}

} // namespace

LibraryEmpty::LibraryEmpty(LibraryController *controller, QWidget *parent)
    : QWidget(parent), controller_(controller)
{
    setObjectName(QStringLiteral("libraryEmpty"));
    picker_ = [this] {
        return QFileDialog::getExistingDirectory(this, QString(), QDir::homePath());
    };
    confirmation_ = [this] {
        QMessageBox box(QMessageBox::Question, QString(),
                        ltr("This folder already has files. TacetOS adds its own folders next to "
                            "them (To Add, Music, Podcasts, Audiobooks, Playlists) and never "
                            "touches the files already there."),
                        QMessageBox::NoButton, this);
        QPushButton *use = box.addButton(ltr("Use this folder"), QMessageBox::AcceptRole);
        box.addButton(ltr("Cancel"), QMessageBox::RejectRole);
        box.exec();
        return box.clickedButton() == use;
    };

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(0);
    layout->addStretch(1);
    mark_ = new QLabel(this);
    mark_->setObjectName(QStringLiteral("emptyMark"));
    mark_->setPixmap(libraryMark(this, 64));
    layout->addWidget(mark_, 0, Qt::AlignHCenter);
    layout->addSpacing(20);
    title_ = new QLabel(this);
    title_->setObjectName(QStringLiteral("emptyTitle"));
    title_->setFont(fontFor(TextStyle::Large));
    title_->setAlignment(Qt::AlignHCenter);
    title_->setWordWrap(true);
    layout->addWidget(title_);
    layout->addSpacing(8);
    hint_ = new QLabel(this);
    hint_->setObjectName(QStringLiteral("emptyHint"));
    hint_->setFont(fontFor(TextStyle::Secondary));
    hint_->setProperty("role", QStringLiteral("secondary"));
    hint_->setAlignment(Qt::AlignHCenter);
    hint_->setWordWrap(true);
    layout->addWidget(hint_);
    layout->addSpacing(20);

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(12);
    buttons->addStretch(1);
    choose_ = new QPushButton(this);
    choose_->setObjectName(QStringLiteral("chooseButton"));
    choose_->setFont(fontFor(TextStyle::Button));
    buttons->addWidget(choose_);
    tryAgain_ = new QPushButton(ltr("Try again"), this);
    tryAgain_->setObjectName(QStringLiteral("tryAgainButton"));
    tryAgain_->setProperty("role", QStringLiteral("primary"));
    tryAgain_->setFont(fontFor(TextStyle::Button));
    buttons->addWidget(tryAgain_);
    buttons->addStretch(1);
    layout->addLayout(buttons);
    layout->addSpacing(12);

    refusal_ = new QLabel(this);
    refusal_->setObjectName(QStringLiteral("refusalText"));
    refusal_->setFont(fontFor(TextStyle::Secondary));
    refusal_->setProperty("role", QStringLiteral("danger"));
    refusal_->setAlignment(Qt::AlignHCenter);
    refusal_->setWordWrap(true);
    refusal_->hide();
    layout->addWidget(refusal_);
    layout->addStretch(1);

    connect(choose_, &QPushButton::clicked, this, &LibraryEmpty::chooseFolder);
    connect(tryAgain_, &QPushButton::clicked, this, [this] { controller_->retry(); });
    connect(controller_, &LibraryController::stateChanged, this, &LibraryEmpty::update);
    update();
}

void LibraryEmpty::update()
{
    if (controller_->state() == LibraryState::Unavailable) {
        title_->setText(ltr("Your music folder cannot be found."));
        hint_->setText(ltr("%1. Plug in its disk, or choose another folder.")
                           .arg(shortPath(controller_->folder())));
        choose_->setText(ltr("Choose another folder"));
        choose_->setProperty("role", QStringLiteral("secondary"));
        tryAgain_->show();
    } else {
        title_->setText(ltr("Choose your music folder."));
        hint_->setText(ltr("TacetOS sorts it in folders of its own and copies it to your iPods. "
                           "Your files stay on this computer."));
        choose_->setText(ltr("Choose a folder"));
        choose_->setProperty("role", QStringLiteral("primary"));
        tryAgain_->hide();
    }
    // The role changed: the style sheet is applied again.
    choose_->style()->unpolish(choose_);
    choose_->style()->polish(choose_);
}

void LibraryEmpty::chooseFolder()
{
    const QString path = picker_();
    if (path.isEmpty())
        return;
    ChooseResult result = controller_->chooseFolder(path, false);
    if (result.check.verdict == FolderVerdict::NeedsConfirmation) {
        if (!confirmation_())
            return;
        result = controller_->chooseFolder(path, true);
    }
    if (result.check.verdict == FolderVerdict::Refused) {
        refusal_->setText(folderRefusalText(result.check.refusal));
        refusal_->show();
        return;
    }
    refusal_->hide();
    if (!result.applied && !result.error.isEmpty()) {
        refusal_->setText(result.error);
        refusal_->show();
    }
}

// The mark follows the look in use, as the one of the home screen.
void LibraryEmpty::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange)
        mark_->setPixmap(libraryMark(this, 64));
}

} // namespace tacetos
