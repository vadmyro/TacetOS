// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "import/dropframe.h"

#include "importsources.h"
#include "style/appfont.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QLabel>
#include <QMimeData>
#include <QPalette>
#include <QVBoxLayout>

namespace tacetos {

namespace {

QString ltr(const char *text)
{
    return QCoreApplication::translate("import", text);
}

} // namespace

bool isLocalDrop(const QMimeData *data)
{
    if (!data || !data->hasUrls())
        return false;
    const QList<QUrl> urls = data->urls();
    if (urls.isEmpty())
        return false;
    for (const QUrl &url : urls) {
        if (!url.isLocalFile())
            return false;
    }
    return true;
}

DropKind classifyDrop(const QStringList &paths)
{
    bool lists = false;
    bool others = false;
    for (const QString &path : paths) {
        if (!QFileInfo(path).isDir() &&
            import::fileKind(QFileInfo(path).fileName()) == import::FileKind::List)
            lists = true;
        else
            others = true;
    }
    if (lists && others)
        return DropKind::Both;
    if (lists)
        return DropKind::Lists;
    return paths.isEmpty() ? DropKind::None : DropKind::Import;
}

DropFrame::DropFrame(QWidget *parent) : QFrame(parent)
{
    setObjectName(QStringLiteral("dropFrame"));
    auto *layout = new QVBoxLayout(this);
    layout->setAlignment(Qt::AlignCenter);
    label_ = new QLabel(this);
    label_->setObjectName(QStringLiteral("dropFrameText"));
    label_->setFont(fontFor(TextStyle::Large));
    label_->setAlignment(Qt::AlignCenter);
    label_->setWordWrap(true);
    layout->addWidget(label_);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    hide();
}

QString DropFrame::text() const
{
    return label_->text();
}

void DropFrame::setKind(DropKind kind)
{
    kind_ = kind;
    QString text;
    switch (kind) {
    case DropKind::Import:
        text = ltr("Drop to import");
        break;
    case DropKind::Lists:
        text = ltr("Drop to add to To find");
        break;
    case DropKind::Both:
        text = ltr("Drop to import and add the lists");
        break;
    case DropKind::ChooseFirst:
        text = ltr("Choose your music folder first.");
        break;
    case DropKind::None:
        break;
    }
    label_->setText(text);
    setAccessibleName(text);
    setAccessibleDescription(text);
    QColor card = palette().color(QPalette::Base);
    card.setAlphaF(0.9);
    setStyleSheet(QStringLiteral("QFrame#dropFrame { border: 2px solid %1; border-radius: 8px; "
                                 "background-color: rgba(%2, %3, %4, %5); }")
                      .arg(palette().color(QPalette::Highlight).name())
                      .arg(card.red())
                      .arg(card.green())
                      .arg(card.blue())
                      .arg(card.alpha()));
}

} // namespace tacetos
