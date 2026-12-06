// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "importjob.h"

#include <QDialog>
#include <QFrame>
#include <QStringList>

class QLabel;
class QPushButton;
class QTreeWidget;

namespace tacetos {

// The text of a refusal of a run (import section 17.2), empty for none.
QString importRefusalText(const import::ImportReport &report);

// Section 17.2, "Show details": a list per kind, as plain text for Copy.
QString importDetailsText(const import::ImportReport &report);
bool importHasDetails(const import::ImportReport &report);

// The bar at the top of the page shown: the lines of section 9 and the buttons that apply.
class ImportSummaryBar : public QFrame
{
    Q_OBJECT

public:
    explicit ImportSummaryBar(QWidget *parent = nullptr);

    // Replaces what the bar shows. `ffmpegMissing` adds the line of the sync window.
    void showReport(const import::ImportReport &report, bool ffmpegMissing = false);
    // Stays until dismissed, replaced or the end of the app.
    void dismiss();

    QString text() const;
    QPushButton *showToSortButton() const { return toSort_; }
    QPushButton *showDetailsButton() const { return details_; }
    QPushButton *closeButton() const { return close_; }
    QLabel *textLabel() const { return text_; }
    import::ImportReport report() const { return report_; }

signals:
    void showToSortRequested();
    void showDetailsRequested(const tacetos::import::ImportReport &report);

private:
    import::ImportReport report_;
    QLabel *text_;
    QPushButton *toSort_;
    QPushButton *details_;
    QPushButton *close_;
};

// The dialog of the details: Already in your library / Could not be imported / Archives skipped.
class ImportDetailsDialog : public QDialog
{
    Q_OBJECT

public:
    ImportDetailsDialog(const import::ImportReport &report, QWidget *parent = nullptr);

    QString copiedText() const { return importDetailsText(report_); }
    QPushButton *copyButton() const { return copy_; }

private:
    import::ImportReport report_;
    QPushButton *copy_;
};

} // namespace tacetos
