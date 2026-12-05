// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// The import of playlist files (docs/specs/playlists.md 9.5).
#pragma once

#include <QDialog>
#include <import.h>

class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;

namespace tacetos {

class ImportDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ImportDialog(QWidget *parent = nullptr);

    void start(const QStringList &sources, const QString &root, const playlists::TrackIndex &index,
               journal::Journal *journal);
    void showReport(const playlists::ImportReport &report);
    void reject() override;

    QLabel *text() const { return text_; }
    QPushButton *missingButton() const { return show_; }
    QPlainTextEdit *missingList() const { return list_; }

signals:
    void imported();

private:
    playlists::ImportJob *job_;
    bool running_ = false;
    QLabel *text_;
    QProgressBar *bar_;
    QPlainTextEdit *list_;
    QPushButton *show_;
    QPushButton *close_;
};

} // namespace tacetos
