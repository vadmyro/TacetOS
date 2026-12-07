// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "home/homeaction.h"
#include "home/ipodcard.h"
#include "messages.h"
#include "screenstate.h"

#include <QHash>
#include <QList>
#include <QSet>
#include <QWidget>

class QBoxLayout;
class QFrame;
class QLabel;
class QPushButton;
class QStackedWidget;

namespace tacetos {

// The first screen of the app (docs/specs/home-screen.md): a header, and one card per iPod, or
// the empty state when there is none. It shows the list it is given and reports what the user
// asks for; it starts nothing itself.
class HomeScreen : public QWidget
{
    Q_OBJECT

public:
    explicit HomeScreen(QWidget *parent = nullptr);

    // Cards in the order of `entries`. A card is kept while its port stays in the list.
    void setEntries(const QList<device::ScreenEntry> &entries, const QList<device::Model> &models,
                    device::HostSystem host = device::currentHostSystem());

    // The header button, for the keyboard (F5) and the tests.
    QPushButton *refreshButton() const { return refresh_; }
    // The header of section 1. The main window puts it over its whole width, above the sidebar
    // (library screens section 2), and adds the buttons of the other pages to it.
    QFrame *header() const { return header_; }

    // False on a system where the app does not detect iPods yet (section 3).
    void setDetectionAvailable(bool available);

    // The cards, top to bottom.
    QList<IpodCard *> cards() const { return cards_; }

    // Screens section 1.1: which iPods have a progress file, and which have a wizard window.
    // `uninstalled`: the last install record of the iPod is an uninstall.
    void setWizardState(const QString &port, bool hasProgress, bool windowOpen,
                        bool uninstalled = false);

    // Sync section 10: the sync window of this iPod is open, and another iPod runs a sync.
    void setFilesWriting(const QString &port, bool writing);
    void setSyncState(const QString &port, bool windowOpen, bool otherSyncing);

    // Update section 8: the version the channel has for the iPod of this port, empty for none.
    void setUpdate(const QString &port, const QString &version);

    // Health section 9: whether a usable health file was read for this port, and the line of the
    // card.
    void setHealth(const QString &port, bool usable, const HealthLine &line = {});

signals:
    void actionRequested(const QString &port, tacetos::HomeAction action);
    void refreshRequested();

protected:
    void changeEvent(QEvent *event) override;

private:
    void updateMarks();
    void updateTabOrder();

    QFrame *header_;
    QLabel *headerMark_;
    QPushButton *refresh_;
    QStackedWidget *pages_;
    QWidget *empty_;
    QLabel *emptyMark_;
    QLabel *emptyTitle_;
    QLabel *emptyHint_;
    QWidget *column_;
    QBoxLayout *columnLayout_;
    QList<IpodCard *> cards_;
    struct WizardFlags
    {
        bool hasProgress = false;
        bool windowOpen = false;
        bool uninstalled = false;
    };
    QHash<QString, WizardFlags> wizardState_;
    struct SyncFlags
    {
        bool windowOpen = false;
        bool otherSyncing = false;
    };
    QHash<QString, SyncFlags> syncState_;
    QSet<QString> filesWriting_;
    QHash<QString, QString> updates_;
    struct HealthFlags
    {
        bool usable = false;
        HealthLine line;
    };
    QHash<QString, HealthFlags> health_;
    bool detectionAvailable_ = true;
};

} // namespace tacetos
