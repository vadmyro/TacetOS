// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "importconstants.h"
#include "importjob.h"
#include "journallevel.h"
#include "libraryconstants.h"

#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QHash>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <functional>

// The watched folder (docs/specs/import.md section 10): the triggers, the rule of a file that
// is still being written, and the request of a run that always moves. It lives in the thread
// of the screens, as `LibraryWatcher`, and only asks: the `ImportJob` runs.
namespace tacetos::import {

// Section 10: why the folder is looked at.
enum class WatchReason {
    Start,
    Watch,
    Window,
    Set,
    Request,
};

// `start`, `watch`, `window`, `set`, `request`.
QString watchReasonName(WatchReason reason);

class WatchedFolder : public QObject
{
    Q_OBJECT

public:
    explicit WatchedFolder(QObject *parent = nullptr);

    // The folder looked at, empty for none. Starts no look: the caller triggers `Set`.
    void setFolder(const QString &folder);
    QString folder() const { return m_folder; }

    // What a request holds: the root of the library, the cache and the iPod mounts.
    void setLibrary(const QString &root, const QString &cacheFile, const QStringList &mounts);
    // Only a library `ready` is looked after.
    void setReady(bool ready);
    // A run is going: nothing is looked at, and the look wanted meanwhile is made at its end.
    void setBusy(bool busy);

    // The delays and the clock (milliseconds since 1970); the tests give short ones.
    void setSettleMs(int ms) { m_settleMs = ms; }
    void setDebounceMs(int ms) { m_debounce.setInterval(ms); }
    void setRescanAfterS(int seconds) { m_rescanAfterS = seconds; }
    void setClock(std::function<qint64()> clock) { m_clock = std::move(clock); }

    // False while the folder cannot be found (section 17.4).
    bool available() const { return m_available; }
    QStringList watchedFolders() const { return m_watched; }

    void trigger(WatchReason reason);
    void windowActivated();

    // The rule of section 10: size and time unchanged between two looks `settleMs` apart, and a
    // time at least `settleMs` old. Records what it sees; `isSettled` only reads.
    bool observe(const QFileInfo &info);
    bool isSettled(const QFileInfo &info) const;

signals:
    // The folder holds files to take: run an import of it.
    void importWanted(const tacetos::import::ImportRequest &request);
    // The folder was found gone, or back.
    void availabilityChanged(bool available);
    void logLine(tacetos::journal::Level level, const QString &text);

private:
    struct Seen
    {
        qint64 size = -1;
        qint64 modified = 0;
        qint64 firstSeen = 0;
    };

    qint64 now() const;
    void rebuild();
    void look(WatchReason reason);
    void setAvailable(bool available);

    QString m_folder;
    QString m_root;
    QString m_cacheFile;
    QStringList m_mounts;
    bool m_ready = false;
    bool m_busy = false;
    bool m_wanted = false;
    bool m_available = true;
    int m_settleMs = kImportSettleMs;
    int m_rescanAfterS = library::kRescanAfterS;
    qint64 m_lastLook = -1;
    std::function<qint64()> m_clock;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
    QTimer m_again;
    QStringList m_watched;
    mutable QMutex m_mutex;
    QHash<QString, Seen> m_seen;
};

} // namespace tacetos::import
