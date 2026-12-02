// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "home/healthwindow.h"
#include "home/homeaction.h"
#include "messages.h"
#include "screenstate.h"

#include <QFrame>
#include <QList>

class QLabel;
class QProgressBar;
class QPushButton;

namespace tacetos {

// The card of one iPod (docs/specs/home-screen.md section 4): the drawing of its model, its
// name, the state, the firmware line, the space, and the buttons that the state offers
// (section 6). It only shows what it is given and says what the user asked for.
class IpodCard : public QFrame
{
    Q_OBJECT

public:
    explicit IpodCard(QWidget *parent = nullptr);

    void setEntry(const device::ScreenEntry &entry, const QList<device::Model> &models,
                  device::HostSystem host = device::currentHostSystem());

    // With several iPods the buttons say which one ("Eject iPod Classic 120 GB").
    void setNameInButtons(bool on);

    // Screens section 1.1: a progress file exists for the iPod, and a wizard window is open.
    // `uninstalled`: the last install record of the iPod is an uninstall (wizard section 9.3), so
    // a Classic under Apple's firmware is not offered Uninstall again.
    void setWizardState(bool hasProgress, bool windowOpen, bool uninstalled = false);

    // Update section 8: the version the channel has for this iPod, empty when there is none. The
    // card shows it on `ready` with a `tacetos` firmware line, unless a progress file exists.
    void setUpdate(const QString &version);

    // Health section 9: a usable health file was read, and the line for its most serious verdict
    // (empty for none). The card shows them on `ready` with a `tacetos` firmware line.
    void setHealth(bool usable, const HealthLine &line = {});

    // Sync section 10: the sync window of the iPod is open, and another iPod runs a sync.
    void setSyncState(bool windowOpen, bool otherSyncing);

    QString portPath() const { return portPath_; }
    QPushButton *wizardButton() const { return wizard_; }
    QPushButton *uninstallButton() const { return uninstall_; }
    QPushButton *syncButton() const { return sync_; }
    QPushButton *ejectButton() const { return eject_; }
    QPushButton *openButton() const { return open_; }
    QPushButton *bootLogoButton() const { return bootLogo_; }
    QPushButton *healthButton() const { return health_; }
    QLabel *updateLabel() const { return update_; }
    QLabel *healthLabel() const { return healthLine_; }

signals:
    void actionRequested(tacetos::HomeAction action);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void drawModel();
    void updateButtonNames();
    void updateWizardButtons();

    QString portPath_;
    QString name_;
    QString drawingId_;
    bool nameInButtons_ = false;
    // What the open button asks for when it is pressed.
    HomeAction openAction_ = HomeAction::Open;

    QLabel *drawing_;
    QLabel *nameLabel_;
    QFrame *dot_;
    QLabel *state_;
    QLabel *firmware_;
    QLabel *update_;
    QLabel *healthLine_;
    QProgressBar *spaceBar_;
    QProgressBar *busyBar_;
    QLabel *spaceLabel_;
    QFrame *banner_;
    QLabel *bannerText_;
    QPushButton *eject_;
    QPushButton *open_;
    QPushButton *bootLogo_;
    QPushButton *health_;
    QPushButton *uninstall_;
    QPushButton *sync_;
    QPushButton *wizard_;
    // What the state of the card lets the wizard offer.
    bool wizardShown_ = false;
    bool firmwareIsOurs_ = false;
    bool isClassic_ = false;
    // Update section 8: `ready` with a `tacetos` firmware line, and the version of the channel.
    bool updatable_ = false;
    QString updateVersion_;
    bool hasProgress_ = false;
    bool uninstalled_ = false;
    bool windowOpen_ = false;
    // Sync section 2.1: a state that offers Sync, with its firmware line and volume.
    bool syncAllowed_ = false;
    bool syncWindowOpen_ = false;
    bool otherSyncing_ = false;
    bool busy_ = false;
    bool ejectShown_ = false;
    bool openShown_ = false;
    // Boot screen section 8.1.
    bool bootLogoShown_ = false;
    // Health section 9: `ready` (or busy from it) with a `tacetos` firmware line, and what was
    // read.
    bool healthAllowed_ = false;
    bool healthUsable_ = false;
    HealthLine healthText_;
    HomeAction wizardAction_ = HomeAction::InstallWizard;
};

} // namespace tacetos
