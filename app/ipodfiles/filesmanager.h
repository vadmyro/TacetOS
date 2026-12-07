// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "ipodfiles/libraryside.h"
#include "models.h"
#include "screenstate.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <functional>

class QSettings;

namespace tacetos::journal {
class Journal;
}

namespace tacetos {

class FilesWindow;
class SyncManager;

// One window per iPod, the hold of a write and the library side (`ipod-files.md` sections 3,
// 6.9 and 12). The sync manager knows the iPods, their volumes and the running sync.
class FilesManager : public QObject
{
    Q_OBJECT

public:
    FilesManager(device::DeviceStateModel &model, SyncManager &sync,
                 std::function<void(const QString &, bool)> hold, QList<device::Model> models,
                 QSettings *settings = nullptr, journal::Journal *journal = nullptr,
                 QObject *parent = nullptr);
    ~FilesManager() override;

    FilesWindow *open(const QString &port);
    FilesWindow *windowFor(const QString &port) const;

    bool writing(const QString &port) const { return writing_.contains(port); }
    // True while an operation or the wizard has this iPod (section 6.7, `busy`).
    void setBusyCheck(std::function<bool(const QString &)> busy) { busy_ = std::move(busy); }
    bool busy(const QString &port) const { return busy_ && busy_(port); }
    // The start and the end of a write: the hold, and the Sync of the card.
    bool beginWrite(const QString &port);
    void endWrite(const QString &port);

    // Section 7.6: the library job, then `done` with an empty text, or the reason it stopped.
    void changeLibrary(const library::LibraryFileChange &change,
                       std::function<void(const QString &)> done);

    QStringList firmwareFolders() const;
    SyncManager &sync() const { return sync_; }
    device::DeviceStateModel &model() const { return model_; }
    QSettings *settings() const { return settings_; }
    journal::Journal *journal() const { return journal_; }

signals:
    void writingChanged(const QString &port);

private:
    device::DeviceStateModel &model_;
    SyncManager &sync_;
    std::function<void(const QString &, bool)> hold_;
    QList<device::Model> models_;
    QSettings *settings_;
    journal::Journal *journal_;
    QHash<QString, QPointer<FilesWindow>> windows_; // by serial, by port without one
    QSet<QString> writing_;
    std::function<bool(const QString &)> busy_;
    bool libraryBusy_ = false;
};

} // namespace tacetos
