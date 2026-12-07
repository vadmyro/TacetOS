// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "ipodfiles/libraryside.h"
#include "ipodfiles/worker.h"

#include <QPointer>
#include <QWidget>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>

class QAction;
class QCheckBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QStackedWidget;
class QTreeView;

namespace tacetos {

class FilesManager;
class FilesModel;

// A question or a message of the window. The last button cancels.
struct FilesQuestion
{
    QString title;
    QString text;
    QString note; // a line above the buttons
    QStringList buttons;
    bool danger = false; // the main button
    bool hasField = false;
    QString field;
    std::function<QString(const QString &)> problem; // of the field, empty when it is fine
    std::function<QString(const QString &)> textFor; // the text follows the field
};

// The window of `ipod-files.md` section 3, with the dialogs of sections 6 and 7.
class FilesWindow : public QWidget
{
    Q_OBJECT

public:
    // Returns the position of the button. The dialog of the window when not set.
    using Asker = std::function<int(FilesQuestion &)>;

    FilesWindow(FilesManager &manager, const QString &port, const QString &name);
    ~FilesWindow() override;

    void setAsker(Asker asker) { asker_ = std::move(asker); }
    void setHooks(const ipodfiles::FilesHooks &hooks) { hooks_ = hooks; }

    FilesModel *model() const { return model_; }
    QTreeView *view() const { return view_; }
    bool unplugged() const { return unplugged_; }

    void newFolder();
    void renameSelected();
    void deleteSelected();
    void cutSelected();
    void paste();
    // `folder` is relative to the volume, empty for the root.
    bool acceptsDrop(const QString &folder) const;
    void dropPaths(const QStringList &paths, const QString &folder);

    static QString libraryRefusalText(const QString &code, const QString &name);
    static QString libraryFailureText(const QString &step, const QString &name);

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    QStringList selected() const;
    QString targetFolder() const;
    bool canWrite() const;
    bool libraryPossible() const;
    // `path` is mirrored, but the music folder cannot be found.
    bool libraryMissing(const QString &path) const;
    ipodfiles::LibrarySide librarySide(const ipodfiles::FilesOperation &operation,
                                       const ipodfiles::OperationCheck &check) const;
    // `both` is the answer of a name dialog that carried the buttons of section 7.3.
    void perform(ipodfiles::FilesOperation operation, std::optional<bool> both = {});
    bool confirm(const ipodfiles::FilesOperation &operation, const ipodfiles::OperationCheck &check,
                 const ipodfiles::LibrarySide &side, std::optional<bool> &both);
    bool appPlaylist(const QStringList &paths) const;
    void startWrite(const ipodfiles::OperationCheck &check, const QString &library);
    void finishWrite(const ipodfiles::FilesResult &result);
    void showProgress(const ipodfiles::FilesProgress &progress);
    void reload();
    void checkPresent();
    void updateActions();
    void updateStatus();
    int ask(FilesQuestion &question);
    int askButtons(const QString &text, const QStringList &buttons, const QString &note = {});
    void message(const QString &text);
    void refuse(const ipodfiles::OperationCheck &check);
    static QString skippedLines(const QList<ipodfiles::SkippedSource> &skipped);

    FilesManager &manager_;
    QString port_;
    QString mount_;
    Asker asker_;
    ipodfiles::FilesHooks hooks_;
    std::unique_ptr<ipodfiles::FilesWorker> worker_;
    std::shared_ptr<std::atomic<bool>> present_;
    FilesModel *model_ = nullptr;
    QStringList cut_;
    QList<ipodfiles::SkippedSource> skipped_; // of the running copy
    bool unplugged_ = false;
    bool mirroredWrite_ = false;

    QTreeView *view_;
    QStackedWidget *body_;
    QPushButton *newFolder_;
    QPushButton *addFiles_;
    QPushButton *addFolder_;
    QCheckBox *hidden_;
    QLabel *syncLine_;
    QLabel *menuLine_;
    QWidget *status_;
    QLabel *free_;
    QLabel *selection_;
    QProgressBar *progress_;
    QPushButton *stop_;
    QAction *newAction_;
    QAction *renameAction_;
    QAction *deleteAction_;
    QAction *cutAction_;
    QAction *pasteAction_;
};

} // namespace tacetos
