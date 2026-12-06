// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "library/librarysidebar.h"

#include "style/appfont.h"

#include <QCoreApplication>
#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QProgressBar>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

namespace tacetos {

namespace {

constexpr int kWidth = 200;
constexpr int kMargin = 12;
constexpr int kItemHeight = 36;

QString ltr(const char *text)
{
    return QCoreApplication::translate("library", text);
}

QString number(int value)
{
    return QLocale().toString(value);
}

} // namespace

LibrarySidebar::LibrarySidebar(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("librarySidebar"));
    setProperty("role", QStringLiteral("sidebar"));
    setAttribute(Qt::WA_StyledBackground);
    setFixedWidth(kWidth);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(kMargin, kMargin, kMargin, kMargin);
    layout->setSpacing(2);

    const QString texts[5] = {ltr("iPods"), ltr("Library"), ltr("To sort"), ltr("Rules"),
                              ltr("To find")};
    const char *objectNames[5] = {"itemIpods", "itemLibrary", "itemToSort", "itemRules",
                                  "itemToFind"};
    // To find comes after To sort, before Rules.
    const int order[5] = {0, 1, 2, 4, 3};
    for (int k = 0; k < 5; ++k) {
        const int i = order[k];
        auto *button = new QPushButton(this);
        button->setObjectName(QString::fromLatin1(objectNames[i]));
        button->setProperty("role", QStringLiteral("sidebar-item"));
        button->setCheckable(true);
        button->setFlat(true);
        button->setFixedHeight(kItemHeight);
        button->setFocusPolicy(Qt::StrongFocus);
        auto *row = new QHBoxLayout(button);
        row->setContentsMargins(12, 0, 12, 0);
        names_[i] = new QLabel(texts[i], button);
        names_[i]->setFont(fontFor(TextStyle::Body));
        names_[i]->setAttribute(Qt::WA_TransparentForMouseEvents);
        row->addWidget(names_[i], 1);
        counts_[i] = new QLabel(button);
        counts_[i]->setFont(fontFor(TextStyle::Secondary));
        counts_[i]->setProperty("role", QStringLiteral("secondary"));
        counts_[i]->setAttribute(Qt::WA_TransparentForMouseEvents);
        counts_[i]->hide();
        row->addWidget(counts_[i]);
        items_[i] = button;
        layout->addWidget(button);
        const MainPage page = MainPage(i);
        connect(button, &QPushButton::clicked, this, [this, page] {
            // A click never unchecks the item of the page shown.
            setCurrent(page);
            emit pageRequested(page);
        });
        updateAccessibleName(page);
    }
    items_[0]->setChecked(true);
    layout->addStretch(1);

    // Section 4: the status of the scan.
    status_ = new QWidget(this);
    status_->setObjectName(QStringLiteral("scanStatus"));
    auto *statusLayout = new QVBoxLayout(status_);
    statusLayout->setContentsMargins(0, 0, 0, 0);
    statusLayout->setSpacing(4);
    first_ = new QLabel(status_);
    first_->setObjectName(QStringLiteral("scanFirstLine"));
    first_->setFont(fontFor(TextStyle::Secondary));
    first_->setProperty("role", QStringLiteral("secondary"));
    statusLayout->addWidget(first_);
    second_ = new QLabel(status_);
    second_->setObjectName(QStringLiteral("scanSecondLine"));
    second_->setFont(fontFor(TextStyle::Secondary));
    second_->setProperty("role", QStringLiteral("secondary"));
    second_->setWordWrap(true);
    statusLayout->addWidget(second_);
    auto *barRow = new QHBoxLayout;
    barRow->setSpacing(8);
    bar_ = new QProgressBar(status_);
    bar_->setObjectName(QStringLiteral("scanBar"));
    bar_->setTextVisible(false);
    bar_->setFixedHeight(4);
    bar_->setRange(0, 1);
    barRow->addWidget(bar_, 1);
    stop_ = new QPushButton(ltr("Stop"), status_);
    stop_->setObjectName(QStringLiteral("stopButton"));
    stop_->setFlat(true);
    stop_->setProperty("role", QStringLiteral("link"));
    stop_->setFont(fontFor(TextStyle::Secondary));
    stop_->setFocusPolicy(Qt::StrongFocus);
    barRow->addWidget(stop_);
    statusLayout->addLayout(barRow);
    layout->addWidget(status_);
    connect(stop_, &QPushButton::clicked, this, &LibrarySidebar::stopRequested);
    setStatus(ScanStatus());
}

void LibrarySidebar::setCurrent(MainPage page)
{
    current_ = page;
    for (int i = 0; i < 5; ++i) {
        const bool on = MainPage(i) == page;
        items_[i]->setChecked(on);
        QFont font = fontFor(TextStyle::Body);
        if (on)
            font.setWeight(QFont::DemiBold);
        names_[i]->setFont(font);
    }
}

void LibrarySidebar::clearCurrent()
{
    for (int i = 0; i < 5; ++i) {
        items_[i]->setChecked(false);
        names_[i]->setFont(fontFor(TextStyle::Body));
    }
}

void LibrarySidebar::setPlaylistSection(QWidget *section)
{
    auto *column = static_cast<QVBoxLayout *>(layout());
    // It takes the room between Rules and the status of the scan, in place of the stretch.
    const int at = column->indexOf(status_);
    delete column->takeAt(at - 1);
    column->insertWidget(at - 1, section, 1);
    playlists_ = section;
    section->setVisible(libraryShown_);
    section->setEnabled(libraryReady_);
}

void LibrarySidebar::setLibraryShown(bool shown)
{
    if (playlists_)
        playlists_->setVisible(shown);
    libraryShown_ = shown;
    for (int i = 1; i < 5; ++i)
        items_[i]->setVisible(shown);
    status_->setVisible(shown);
}

void LibrarySidebar::setLibraryReady(bool ready)
{
    libraryReady_ = ready;
    if (playlists_)
        playlists_->setEnabled(ready);
    items_[int(MainPage::ToSort)]->setEnabled(ready);
    items_[int(MainPage::Rules)]->setEnabled(ready);
    items_[int(MainPage::ToFind)]->setEnabled(ready);
    for (int i = 2; i < 5; ++i)
        names_[i]->setProperty("role", ready ? QVariant() : QStringLiteral("secondary"));
    for (int i = 2; i < 5; ++i) {
        names_[i]->style()->unpolish(names_[i]);
        names_[i]->style()->polish(names_[i]);
    }
    if (!ready) {
        // The counts are hidden while the library is not ready.
        for (int i = 1; i < 5; ++i)
            counts_[i]->hide();
    } else {
        for (int i = 1; i < 5; ++i)
            counts_[i]->setVisible(numberShown_[i]);
    }
}

void LibrarySidebar::setCount(MainPage page, int count, bool visible)
{
    const int i = int(page);
    numbers_[i] = count;
    numberShown_[i] = visible;
    counts_[i]->setText(number(count));
    counts_[i]->setVisible(visible && (i == 0 || libraryReady_));
    updateAccessibleName(page);
}

void LibrarySidebar::updateAccessibleName(MainPage page)
{
    const int i = int(page);
    QString name = names_[i]->text();
    if (numberShown_[i]) {
        if (page == MainPage::ToSort)
            name = ltr("%1, %2 files").arg(name, number(numbers_[i]));
        else
            name = ltr("%1, %2").arg(name, number(numbers_[i]));
    }
    items_[i]->setAccessibleName(name);
}

void LibrarySidebar::setStatus(const ScanStatus &status)
{
    QString first;
    QString second;
    bool danger = false;
    bool showBar = false;
    switch (status.state) {
    case ScanState::Idle:
        break;
    case ScanState::Listing:
        first = ltr("Looking for files");
        second = ltr("%1 found").arg(number(status.done));
        break;
    case ScanState::Reading:
        first = ltr("Reading");
        second = ltr("%1 of %2").arg(number(status.done), number(status.total));
        showBar = true;
        break;
    case ScanState::Job:
        first = status.job;
        if (!status.detail.isEmpty()) {
            second = status.detail;
        } else if (status.total > 0) {
            second = ltr("%1 of %2").arg(number(status.done), number(status.total));
            showBar = true;
        }
        break;
    case ScanState::Done:
        first = ltr("Up to date");
        break;
    case ScanState::Stopped:
        first = ltr("Scan stopped");
        break;
    case ScanState::Failed:
        first = ltr("Scan failed");
        second = scanErrorText(status.error);
        danger = true;
        break;
    }
    first_->setText(first);
    second_->setText(second);
    second_->setProperty("role", danger ? QStringLiteral("danger") : QStringLiteral("secondary"));
    second_->style()->unpolish(second_);
    second_->style()->polish(second_);
    first_->setVisible(!first.isEmpty());
    second_->setVisible(!second.isEmpty());
    bar_->setVisible(showBar);
    if (showBar) {
        bar_->setRange(0, status.total);
        bar_->setValue(status.done);
    }
    stop_->setVisible(status.scanning() || status.stoppable);
    status_->setAccessibleName(second.isEmpty() ? first : first + QStringLiteral(". ") + second);
}

} // namespace tacetos
