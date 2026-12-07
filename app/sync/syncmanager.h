// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "models.h"
#include "operations.h"
#include "screenstate.h"
#include "sync/runner.h"
#include "sync/syncwindow.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <atomic>
#include <functional>
#include <memory>

class QSettings;

namespace tacetos::journal {
class Journal;
}

namespace tacetos {

class LibraryController;

// The sync windows and the one run at a time (docs/specs/sync.md sections 6.1, 8, 9, 9.4, 11 and
// 14): one `SyncWindow` per iPod, the hold of the iPod during a run, the refusal of the library
// jobs that move files, the eject after a good run, and the two check boxes kept per serial.
class SyncManager : public QObject
{
    Q_OBJECT

public:
    // What the eject after the run (or the Eject button) ended with, section 8.
    struct EjectState
    {
        enum class Status { None, Running, Done, Failed };
        Status status = Status::None;
        // For `Failed`: the message of the state spec section 1.4.
        QString message;
    };

    // `hold` is `LiveTracker::setHeld`. `settings` keeps the check boxes: the settings of the
    // app when null. None of them is owned; all must outlive the manager.
    SyncManager(device::DeviceStateModel &model, device::OperationRunner &runner,
                LibraryController &library, std::function<void(const QString &, bool)> hold,
                QList<device::Model> models, QSettings *settings = nullptr,
                journal::Journal *journal = nullptr, QObject *parent = nullptr);
    ~SyncManager() override;

    // Section 8: where the system has no eject operation yet the check box is hidden. True on
    // Linux.
    bool ejectAvailable() const { return ejectAvailable_; }
    void setEjectAvailable(bool available) { ejectAvailable_ = available; }

    // Section 9.4. The key of an iPod is its serial; none gives the defaults each time and
    // nothing is written.
    bool mirrorFor(const QString &serial) const;
    bool ejectFor(const QString &serial) const;
    bool saveSpaceFor(const QString &serial) const;
    void setSaveSpace(const QString &serial, bool on);
    void setMirror(const QString &serial, bool on);
    void setEject(const QString &serial, bool on);

    // Section 9: opens the window of the iPod of this port, or brings it to the front. Null
    // when the iPod is not known.
    SyncWindow *open(const QString &port);
    SyncWindow *windowFor(const QString &port) const;
    bool windowOpen(const QString &port) const { return windowFor(port) != nullptr; }

    // What the window needs to know of the iPod and of the library (sections 5 and 9).
    struct VolumeSpace
    {
        qint64 free = 0;
        qint64 total = 0;
        qint64 cluster = 0;
    };
    using SpaceSource = std::function<VolumeSpace(const QString &mountPoint)>;
    // For the tests: the free space of a volume, instead of the one the system reports (the
    // run uses it too).
    void setSpaceSource(SpaceSource source) { spaceSource_ = std::move(source); }
    VolumeSpace volumeSpace(const QString &port) const;
    QString mountPointOf(const QString &port) const;
    bool ipodPresent(const QString &port) const;
    LibraryController &library() const { return library_; }
    // Section 9.4: the key of the iPod (its serial, its port when it has none).
    QString keyFor(const QString &port) const { return keyOf(port); }

    // Section 6.1: one run at a time.
    bool running() const { return !runningPort_.isEmpty(); }
    QString runningPort() const { return runningPort_; }
    // Another iPod than this port runs a sync: Sync is off on the card.
    bool anotherSyncing(const QString &port) const { return running() && runningPort_ != port; }

    // Starts a run with its own worker. False when one runs, the iPod is not `ready` or the
    // library folder is not set; the reason is a line of the journal.
    // Section 17.7: the ffmpeg of the system, looked for once, then again while it is missing
    // when `again` is set. Each look is a line of the journal.
    const sync::Converter &converter(bool again = false);
    // For the tests: instead of `sync::findConverter`.
    void setConverterSource(std::function<sync::Converter()> source);
    // The cache of the converted copies (section 17.6).
    QString convertFolder() const;
    // Where the playlists of a sync of this iPod come from (playlists.md section 7.4).
    sync::PlaylistSources playlistSources(const QString &port) const;
    // music-database.md section 11.1: the firmware folder and the model of this iPod.
    sync::DatabaseSettings databaseSettings(const QString &port) const;

    bool startRun(const QString &port, bool mirror,
                  const std::optional<sync::SyncPlan> &shown = {});
    // The ends of a run, for a window that drives its own worker (and the tests): the hold, the
    // library and the eject follow. `beginRun` is false when one runs already.
    bool beginRun(const QString &port);
    // True for an iPod no sync may start on: its files are being changed.
    void setRunBlocker(std::function<bool(const QString &)> blocked)
    {
        runBlocked_ = std::move(blocked);
    }
    void endRun(const QString &port, const sync::SyncResult &result);
    void stopRun();

    // Section 8: the `eject` operation, asked through the state model.
    bool eject(const QString &port);
    EjectState ejectState(const QString &port) const { return ejects_.value(port); }
    void clearEject(const QString &port);

    // Asked by the window: the main window comes to the front on one of its pages.
    void requestLibrary() { emit libraryRequested(); }
    void requestToSort() { emit toSortRequested(); }

    sync::SyncWorker *worker() const { return worker_.get(); }

signals:
    // A window opened or closed, or a run began or ended: the cards set their buttons again.
    void stateChanged(const QString &port);
    // The progress and the end of the run of `port`.
    void syncProgress(const QString &port, tacetos::sync::SyncProgress progress);
    void runFinished(const QString &port, tacetos::sync::SyncResult result);
    void ejectChanged(const QString &port);
    // The iPod of this port left the list of the state model (section 9).
    void ipodGone(const QString &port);
    // Section 9.1 and 9.2: the main window shows its Library page, or its To sort page.
    void libraryRequested();
    void toSortRequested();

private:
    QString keyOf(const QString &port) const;
    QString groupOf(const QString &serial) const;
    void onOperation(const device::Operation &operation);
    void onEntries();
    void log(journal::Level level, const QString &port, const QString &text);

    device::DeviceStateModel &model_;
    device::OperationRunner &runner_;
    LibraryController &library_;
    std::function<void(const QString &, bool)> hold_;
    QList<device::Model> models_;
    QSettings *settings_;
    journal::Journal *journal_;
    bool ejectAvailable_;
    SpaceSource spaceSource_;
    std::function<bool(const QString &)> runBlocked_;

    std::function<sync::Converter()> converterSource_;
    std::optional<sync::Converter> converter_;
    QHash<QString, QPointer<SyncWindow>> windows_;
    QString runningPort_;
    std::unique_ptr<sync::SyncWorker> worker_;
    // Read by the worker: the iPod of the run is still in the list of the state model.
    std::shared_ptr<std::atomic<bool>> present_;
    QHash<QString, EjectState> ejects_;
    QHash<QString, quint64> ejectIds_;
};

} // namespace tacetos
