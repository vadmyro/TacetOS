// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "library/libraryframe.h"

#include "style/appfont.h"

#include <QCoreApplication>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSvgRenderer>
#include <QVBoxLayout>

namespace tacetos {

namespace {

QString ltr(const char *text)
{
    return QCoreApplication::translate("library", text);
}

} // namespace

QPixmap libraryMark(const QWidget *widget, int height)
{
    const bool onDark = widget->palette().color(QPalette::Window).lightness() < 128;
    QSvgRenderer renderer(onDark ? QStringLiteral(":/logo/mark-white.svg")
                                 : QStringLiteral(":/logo/mark.svg"));
    if (!renderer.isValid())
        return QPixmap();
    const QSizeF view = renderer.viewBoxF().size();
    const int width = view.height() > 0 ? qRound(height * view.width() / view.height()) : height;
    const qreal ratio = widget->devicePixelRatioF();
    QPixmap pixmap(QSize(width, height) * ratio);
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    renderer.render(&painter, QRectF(0, 0, width, height));
    return pixmap;
}

LibraryFrame::LibraryFrame(bool withBanner, QWidget *parent) : QWidget(parent)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    if (withBanner) {
        banner_ = new QFrame(this);
        banner_->setObjectName(QStringLiteral("settingsBanner"));
        banner_->setProperty("role", QStringLiteral("banner-failed"));
        banner_->setAttribute(Qt::WA_StyledBackground);
        auto *bannerLayout = new QHBoxLayout(banner_);
        bannerLayout->setContentsMargins(20, 10, 20, 10);
        bannerText_ = new QLabel(banner_);
        bannerText_->setObjectName(QStringLiteral("settingsBannerText"));
        bannerText_->setFont(fontFor(TextStyle::Body));
        bannerText_->setWordWrap(true);
        bannerLayout->addWidget(bannerText_, 1);
        bannerButton_ = new QPushButton(ltr("Try again"), banner_);
        bannerButton_->setObjectName(QStringLiteral("settingsTryAgain"));
        bannerButton_->setFont(fontFor(TextStyle::Button));
        bannerLayout->addWidget(bannerButton_);
        banner_->hide();
        root->addWidget(banner_);
        connect(bannerButton_, &QPushButton::clicked, this, &LibraryFrame::tryAgainClicked);
    }

    body_ = new QWidget(this);
    body_->setObjectName(QStringLiteral("body"));
    auto *bodyLayout = new QVBoxLayout(body_);
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    root->addWidget(body_, 1);
}

void LibraryFrame::setSettingsProblem(const QString &problem)
{
    if (!banner_)
        return;
    banner_->setVisible(!problem.isEmpty());
    bannerText_->setText(
        problem.isEmpty()
            ? QString()
            : ltr("Library.json cannot be used: %1. Fix the file, then press Try again.")
                  .arg(problem));
}

} // namespace tacetos
