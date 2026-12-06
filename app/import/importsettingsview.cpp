// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "import/importsettingsview.h"

#include "library/librarycontroller.h"
#include "style/appfont.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QStyle>
#include <QVBoxLayout>

namespace tacetos {

namespace {

QString ltr(const char *text)
{
    return QCoreApplication::translate("import", text);
}

void setRole(QLabel *label, const QString &role)
{
    label->setProperty("role", role);
    label->style()->unpolish(label);
    label->style()->polish(label);
}

} // namespace

ImportSettingsView::ImportSettingsView(LibraryController *controller, QWidget *parent)
    : QWidget(parent), controller_(controller)
{
    setObjectName(QStringLiteral("importSettings"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    auto *modeRow = new QHBoxLayout;
    auto *when = new QLabel(ltr("When you drop music on the window:"), this);
    when->setFont(fontFor(TextStyle::Body));
    copy_ = new QRadioButton(ltr("Copy it"), this);
    copy_->setObjectName(QStringLiteral("importCopy"));
    move_ = new QRadioButton(ltr("Move it"), this);
    move_->setObjectName(QStringLiteral("importMove"));
    modeRow->addWidget(when);
    modeRow->addWidget(copy_);
    modeRow->addWidget(move_);
    modeRow->addStretch(1);
    layout->addLayout(modeRow);

    auto *watchedRow = new QHBoxLayout;
    auto *name = new QLabel(ltr("Watched folder:"), this);
    name->setFont(fontFor(TextStyle::Body));
    path_ = new QLabel(this);
    path_->setObjectName(QStringLiteral("importWatchedPath"));
    path_->setFont(fontFor(TextStyle::Body));
    choose_ = new QPushButton(this);
    choose_->setObjectName(QStringLiteral("importChoose"));
    stop_ = new QPushButton(ltr("Stop watching"), this);
    stop_->setObjectName(QStringLiteral("importStopWatching"));
    watchedRow->addWidget(name);
    watchedRow->addWidget(path_, 1);
    watchedRow->addWidget(choose_);
    watchedRow->addWidget(stop_);
    layout->addLayout(watchedRow);

    message_ = new QLabel(this);
    message_->setObjectName(QStringLiteral("importWatchedMessage"));
    message_->setFont(fontFor(TextStyle::Secondary));
    message_->setWordWrap(true);
    layout->addWidget(message_);

    auto *noteRow = new QHBoxLayout;
    note_ = new QLabel(ltr("Music put there is moved into your library."), this);
    note_->setObjectName(QStringLiteral("importWatchedNote"));
    note_->setFont(fontFor(TextStyle::Secondary));
    setRole(note_, QStringLiteral("secondary"));
    check_ = new QPushButton(ltr("Check now"), this);
    check_->setObjectName(QStringLiteral("importCheckNow"));
    noteRow->addWidget(note_, 1);
    noteRow->addWidget(check_);
    layout->addLayout(noteRow);

    connect(copy_, &QRadioButton::clicked, this,
            [this] { controller_->setImportMode(import::ImportMode::Copy); });
    connect(move_, &QRadioButton::clicked, this,
            [this] { controller_->setImportMode(import::ImportMode::Move); });
    connect(choose_, &QPushButton::clicked, this, &ImportSettingsView::pick);
    connect(stop_, &QPushButton::clicked, this, [this] {
        controller_->clearWatchedFolder();
        reload();
    });
    connect(check_, &QPushButton::clicked, controller_, &LibraryController::checkWatchedNow);
    connect(controller_, &LibraryController::importSettingsChanged, this,
            &ImportSettingsView::reload);
    reload();
}

void ImportSettingsView::pick()
{
    const QString chosen =
        picker_ ? picker_()
                : QFileDialog::getExistingDirectory(this, ltr("Watched folder:"),
                                                    controller_->importSettings().watched);
    if (chosen.isEmpty())
        return;
    const import::WatchedRefusal refusal = controller_->setWatchedFolder(chosen);
    reload();
    if (refusal != import::WatchedRefusal::None) {
        message_->setText(watchedRefusalText(refusal));
        setRole(message_, QStringLiteral("danger"));
        message_->show();
    }
}

void ImportSettingsView::reload()
{
    const import::ImportSettings settings = controller_->importSettings();
    copy_->setChecked(settings.mode == import::ImportMode::Copy);
    move_->setChecked(settings.mode == import::ImportMode::Move);
    const bool none = settings.watched.isEmpty();
    QString shown = settings.watched;
    const QString home = QDir::homePath();
    if (!none && (shown == home || shown.startsWith(home + QLatin1Char('/'))))
        shown = QStringLiteral("~") + shown.mid(home.size());
    path_->setText(none ? ltr("None") : shown);
    choose_->setText(none ? ltr("Choose...") : ltr("Change..."));
    stop_->setVisible(!none);
    check_->setVisible(!none);
    note_->setVisible(!none);
    message_->clear();
    message_->hide();
    if (!none && !controller_->watchedAvailable()) {
        message_->setText(ltr("This folder cannot be found."));
        setRole(message_, QStringLiteral("secondary"));
        message_->show();
    }
}

} // namespace tacetos
