// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "playlists/importdialog.h"

#include <QDialogButtonBox>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

namespace tacetos {

namespace pl = playlists;

ImportDialog::ImportDialog(QWidget *parent) : QDialog(parent), job_(new pl::ImportJob(this))
{
    setWindowTitle(tr("Import playlists..."));
    setMinimumWidth(440);
    auto *layout = new QVBoxLayout(this);
    text_ = new QLabel(this);
    text_->setWordWrap(true);
    layout->addWidget(text_);
    bar_ = new QProgressBar(this);
    bar_->setTextVisible(false);
    layout->addWidget(bar_);
    list_ = new QPlainTextEdit(this);
    list_->setReadOnly(true);
    list_->hide();
    layout->addWidget(list_);
    auto *buttons = new QDialogButtonBox(this);
    show_ = buttons->addButton(tr("Show the missing"), QDialogButtonBox::ActionRole);
    show_->hide();
    close_ = buttons->addButton(tr("Cancel"), QDialogButtonBox::RejectRole);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &ImportDialog::reject);
    connect(show_, &QPushButton::clicked, this, [this] {
        list_->show();
        show_->hide();
    });
    connect(job_, &pl::ImportJob::progress, this, [this](int number, int total) {
        text_->setText(tr("Importing playlists... %1 of %2").arg(number).arg(total));
        bar_->setRange(0, total);
        bar_->setValue(number);
    });
    connect(job_, &pl::ImportJob::finished, this, [this](const pl::ImportReport &report) {
        running_ = false;
        emit imported();
        showReport(report);
    });
}

void ImportDialog::start(const QStringList &sources, const QString &root,
                         const pl::TrackIndex &index, journal::Journal *journal)
{
    if (journal)
        pl::connectToJournal(job_, journal);
    text_->setText(tr("Importing playlists... %1 of %2").arg(0).arg(sources.size()));
    running_ = job_->start(sources, root, index);
}

void ImportDialog::reject()
{
    // Cancel stops the job; the dialog stays for the report.
    if (running_)
        job_->cancel();
    else
        QDialog::reject();
}

void ImportDialog::showReport(const pl::ImportReport &report)
{
    bar_->hide();
    close_->setText(tr("OK"));
    const qsizetype count = report.playlists.size();
    if (count == 0) {
        text_->setText(tr("No playlist found there."));
        return;
    }
    const QString first =
        count == 1 ? tr("1 playlist imported.") : tr("%1 playlists imported.").arg(count);
    const QString second = report.found() == 1
                               ? tr("1 track found, %1 not in your library.").arg(report.missing())
                               : tr("%1 tracks found, %2 not in your library.")
                                     .arg(report.found())
                                     .arg(report.missing());
    text_->setText(first + QLatin1Char(' ') + second);
    QStringList lines;
    for (const pl::ImportedPlaylist &playlist : report.playlists) {
        if (playlist.missing.isEmpty())
            continue;
        lines << playlist.path;
        for (const QString &entry : playlist.missing)
            lines << QStringLiteral("    ") + entry;
    }
    list_->setPlainText(lines.join(QLatin1Char('\n')));
    show_->setVisible(report.missing() > 0);
}

} // namespace tacetos
