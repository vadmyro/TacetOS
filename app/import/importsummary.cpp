// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "import/importsummary.h"

#include "style/appfont.h"

#include <QAccessible>
#include <QApplication>
#include <QClipboard>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStyle>
#include <QTextEdit>
#include <QVBoxLayout>

namespace tacetos {

namespace {

QString ltr(const char *text)
{
    return QCoreApplication::translate("import", text);
}

QString sectionText(const QString &title, const QStringList &lines)
{
    return lines.isEmpty() ? QString() : title + QLatin1Char('\n') + lines.join(QLatin1Char('\n'));
}

} // namespace

QString importRefusalText(const import::ImportReport &report)
{
    if (report.refusal == QLatin1String("root-missing"))
        return ltr("The music folder is gone.");
    if (report.refusal == QLatin1String("inside-library"))
        return ltr("This is already in your library.");
    if (report.refusal == QLatin1String("no-space")) {
        return ltr("Not enough space: %1 needed, %2 free on the disk of your library.")
            .arg(QLocale().formattedDataSize(report.needed),
                 QLocale().formattedDataSize(report.available));
    }
    return QString();
}

bool importHasDetails(const import::ImportReport &report)
{
    return !report.duplicateFiles.isEmpty() || !report.failedFiles.isEmpty() ||
           !report.skippedArchives.isEmpty();
}

QString importDetailsText(const import::ImportReport &report)
{
    QStringList duplicates;
    for (const import::ImportDuplicate &duplicate : report.duplicateFiles)
        duplicates << duplicate.source + QLatin1Char('\t') + duplicate.existing;
    QStringList failed;
    for (const import::ImportFailure &failure : report.failedFiles)
        failed << failure.path + QLatin1Char('\t') + failure.error;
    QStringList archives;
    for (const import::SkippedArchive &archive : report.skippedArchives)
        archives << archive.path + QLatin1Char('\t') + archive.error;
    QStringList blocks;
    for (const QString &block : {sectionText(ltr("Already in your library"), duplicates),
                                 sectionText(ltr("Could not be imported"), failed),
                                 sectionText(ltr("Archives skipped"), archives)}) {
        if (!block.isEmpty())
            blocks << block;
    }
    return blocks.join(QStringLiteral("\n\n"));
}

ImportSummaryBar::ImportSummaryBar(QWidget *parent) : QFrame(parent)
{
    setObjectName(QStringLiteral("importSummary"));
    setProperty("role", QStringLiteral("card"));
    setStyleSheet(QStringLiteral("QFrame#importSummary { background-color: palette(base); "
                                 "border-bottom: 1px solid palette(mid); }"));
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(12, 12, 12, 12);
    text_ = new QLabel(this);
    text_->setObjectName(QStringLiteral("importSummaryText"));
    text_->setFont(fontFor(TextStyle::Body));
    text_->setWordWrap(true);
    layout->addWidget(text_, 1);
    auto button = [&](const QString &text, const char *name) {
        auto *b = new QPushButton(text, this);
        b->setObjectName(QLatin1String(name));
        b->setProperty("role", QStringLiteral("secondary"));
        b->setFont(fontFor(TextStyle::Button));
        b->setFocusPolicy(Qt::StrongFocus);
        layout->addWidget(b, 0, Qt::AlignTop);
        return b;
    };
    toSort_ = button(ltr("Show To sort"), "importShowToSort");
    details_ = button(ltr("Show details"), "importShowDetails");
    close_ = button(QStringLiteral("×"), "importClose");
    close_->setAccessibleName(ltr("Close"));
    connect(toSort_, &QPushButton::clicked, this, &ImportSummaryBar::showToSortRequested);
    connect(details_, &QPushButton::clicked, this, [this] { emit showDetailsRequested(report_); });
    connect(close_, &QPushButton::clicked, this, &ImportSummaryBar::dismiss);
    hide();
}

void ImportSummaryBar::dismiss()
{
    hide();
}

QString ImportSummaryBar::text() const
{
    return text_->text();
}

void ImportSummaryBar::showReport(const import::ImportReport &report, bool ffmpegMissing)
{
    report_ = report;
    QString text;
    bool danger = false;
    if (report.refused()) {
        text = importRefusalText(report);
        danger = true;
    } else {
        text = import::summaryLines(report, ffmpegMissing).join(QLatin1Char('\n'));
    }
    text_->setText(text);
    text_->setProperty("role", danger ? QStringLiteral("danger") : QString());
    text_->style()->unpolish(text_);
    text_->style()->polish(text_);
    toSort_->setVisible(!report.refused() &&
                        (report.toSort > 0 || !report.sortDuplicates.isEmpty()));
    details_->setVisible(!report.refused() && importHasDetails(report));
    text_->setAccessibleName(text);
    show();
    // Read when it appears: an alert.
    QAccessibleEvent event(this, QAccessible::Alert);
    QAccessible::updateAccessibility(&event);
}

ImportDetailsDialog::ImportDetailsDialog(const import::ImportReport &report, QWidget *parent)
    : QDialog(parent), report_(report)
{
    setObjectName(QStringLiteral("importDetails"));
    setWindowTitle(ltr("Show details"));
    auto *layout = new QVBoxLayout(this);
    auto *view = new QTextEdit(this);
    view->setObjectName(QStringLiteral("importDetailsText"));
    view->setReadOnly(true);
    view->setPlainText(importDetailsText(report));
    layout->addWidget(view);
    auto *row = new QHBoxLayout;
    copy_ = new QPushButton(ltr("Copy"), this);
    copy_->setObjectName(QStringLiteral("importDetailsCopy"));
    auto *close = new QPushButton(ltr("Close"), this);
    row->addStretch(1);
    row->addWidget(copy_);
    row->addWidget(close);
    layout->addLayout(row);
    connect(copy_, &QPushButton::clicked, this,
            [this] { QApplication::clipboard()->setText(importDetailsText(report_)); });
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    resize(640, 420);
}

} // namespace tacetos
