// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "sync/plan.h"
#include "sync/runner.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QString>
#include <QWidget>
#include <functional>

class QCheckBox;
class QLabel;
class QListWidget;
class QProgressBar;
class QPushButton;
class QStackedWidget;
class QThread;

namespace tacetos {

class SyncManager;

// The window of a sync (docs/specs/sync.md section 9), one per iPod: the pages of the library that
// is not ready, of the preview, of the run, of the end, and of the iPod that left. It moves on by
// itself.
class SyncWindow : public QWidget
{
    Q_OBJECT

public:
    enum class Page {
        Comparing,
        LibraryNotReady,
        Preview,
        Running,
        End,
        Unplugged,
    };

    // `name` is the name of the card, `key` the serial of the iPod (its port when it has none).
    SyncWindow(SyncManager &manager, const QString &port, const QString &name, const QString &key,
               QWidget *parent = nullptr);
    ~SyncWindow() override;

    QString key() const { return key_; }
    QString port() const { return port_; }
    Page page() const { return page_; }
    // The plan the preview shows (empty before the first one).
    const sync::SyncPlan &plan() const { return plan_; }

    // Brings the window to the front.
    void bringToFront();

    // Makes a new plan (section 9.2): the pages follow by themselves.
    void refresh();

    // Section 7.3: the question before a run with removals; true for "Remove and sync". A
    // message box when not set.
    void setRemovalAsker(std::function<bool(int files)> asker) { removalAsker_ = std::move(asker); }
    // Section 6.4: the question when the window is closed during a run; true for "Stop". A
    // message box when not set.
    void setStopAsker(std::function<bool()> asker) { stopAsker_ = std::move(asker); }

    // Section 6.3: "About 4 minutes left" or "Less than a minute left", empty before
    // `kEtaAfterSeconds` of copying.
    static QString timeLeftText(qint64 copyingMs, qint64 bytesDone, qint64 bytesTotal);
    // Decimal units with one digit after the point (home section 4).
    static QString sizeText(qint64 bytes);

signals:
    void closed(const QString &key);

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    struct Row
    {
        QWidget *widget = nullptr;
        QLabel *name = nullptr;
        QLabel *value = nullptr;
        QPushButton *show = nullptr;
        QListWidget *list = nullptr;
    };

    void buildPages(QStackedWidget *pages);
    Row makeRow(const QString &objectName, const QString &title, bool withShow, QWidget *parent);
    void showPage(Page page);
    void showLibraryNotReady(bool unavailable);
    void showPlan(const sync::SyncPlan &plan);
    void fillRows();
    void fillSpace();
    void fillConverter();
    void checkAgain();
    void onSyncClicked();
    void startRun();
    void onProgress(const QString &port, const sync::SyncProgress &progress);
    void onFinished(const QString &port, const sync::SyncResult &result);
    void onEject(const QString &port);
    void onIpodGone(const QString &port);
    void showEnd(const sync::SyncResult &result);
    void showEjectLine();
    void toggleList(Row &row);

    SyncManager &manager_;
    QString port_;
    QString key_;
    Page page_ = Page::Comparing;
    sync::SyncPlan plan_;
    bool planned_ = false;
    // Section 17.7: ffmpeg was found when the plan was asked.
    bool converterFound_ = false;
    // The plan has to be made again with the mirror box as it is.
    int generation_ = 0;
    QPointer<QThread> thread_;
    QElapsedTimer copying_;
    bool copyingStarted_ = false;
    QElapsedTimer converting_;
    bool convertingStarted_ = false;
    bool closeAfterRun_ = false;
    bool ejectedByUser_ = false;
    sync::SyncResult lastResult_;
    std::function<bool(int)> removalAsker_;
    std::function<bool()> stopAsker_;

    QStackedWidget *pages_ = nullptr;
    // Library not ready.
    QLabel *libraryText_ = nullptr;
    // Comparing.
    QLabel *comparing_ = nullptr;
    // Preview.
    QLabel *changed_ = nullptr;
    Row copyRow_, replaceRow_, removeRow_, skippedRow_, sameRow_, playlistsRow_;
    QLabel *after_ = nullptr;
    QLabel *noSpace_ = nullptr;
    QLabel *upToDate_ = nullptr;
    QLabel *databaseLine_ = nullptr;
    QLabel *endDatabase_ = nullptr;
    QCheckBox *mirror_ = nullptr;
    QCheckBox *eject_ = nullptr;
    Row convertRow_;
    QCheckBox *saveSpace_ = nullptr;
    // ffmpeg is missing (section 17.7).
    QLabel *spaceNeedsFfmpeg_ = nullptr;
    QLabel *needFfmpeg_ = nullptr;
    QWidget *install_ = nullptr;
    QLabel *command_ = nullptr;
    QPushButton *copyCommand_ = nullptr;
    QPushButton *checkAgain_ = nullptr;
    QLabel *toSortText_ = nullptr;
    QPushButton *toSortShow_ = nullptr;
    // Run.
    QLabel *phase_ = nullptr;
    QProgressBar *bar_ = nullptr;
    QLabel *counts_ = nullptr;
    QLabel *timeLeft_ = nullptr;
    QLabel *current_ = nullptr;
    // End.
    QLabel *endFirst_ = nullptr;
    QLabel *endCounts_ = nullptr;
    QLabel *endSpace_ = nullptr;
    QLabel *endEject_ = nullptr;
    QListWidget *endFailures_ = nullptr;
    // Footer.
    QPushButton *close_ = nullptr;
    QPushButton *stop_ = nullptr;
    QPushButton *sync_ = nullptr;
    QPushButton *syncAgain_ = nullptr;
    QPushButton *ejectButton_ = nullptr;
    QPushButton *goToLibrary_ = nullptr;
};

} // namespace tacetos
