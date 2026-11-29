// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "journallevel.h"
#include "libraryconstants.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <functional>

// The watch of the library folder (docs/specs/library.md section 8). It lives in the thread
// of the screens and only asks for scans: the worker runs them.

namespace tacetos::library {

// Section 8: why a scan is asked, as the worker and the journal write it.
enum class ScanReason {
    Start,
    Folder,
    Watch,
    Window,
    Own,
    Request,
};

// `start`, `folder`, `watch`, `window`, `own`, `request`.
QString scanReasonName(ScanReason reason);

class LibraryWatcher : public QObject
{
    Q_OBJECT

public:
    explicit LibraryWatcher(QObject *parent = nullptr);

    // The folders to watch for a root, in path order, cut to `maxFolders` (section 8): the
    // root, `To Add/` and every folder below it, `Music/`, `Podcasts/` and `Audiobooks/`.
    // Hidden folders and links are left out, as in the walk.
    static QStringList foldersFor(const QString &root, int maxFolders, bool *cut = nullptr);

    // The library folder, empty for none. Watches its folders. Starts no scan.
    void setRoot(const QString &root);
    QString root() const { return m_root; }

    // The delays and the limit; the tests give short ones. The clock gives milliseconds since
    // 1970 and is only used for `RESCAN_AFTER_S`.
    void setDebounceMs(int ms) { m_debounce.setInterval(ms); }
    void setRescanAfterS(int seconds) { m_rescanAfterS = seconds; }
    void setMaxFolders(int count) { m_maxFolders = count; }
    void setClock(std::function<qint64()> clock) { m_clock = std::move(clock); }

    // The folders now watched.
    QStringList watchedFolders() const { return m_watched; }

    // The triggers of section 8 that the screens and the app give. `watch` comes from the
    // folders themselves.
    void trigger(ScanReason reason);
    // The window of the app became active (`window`).
    void windowActivated();
    // A scan ended (any reason): the time is kept and the folders are listed again.
    void scanEnded();
    // The library became `unavailable` or is `ready` again, as the worker tells it.
    void setUnavailable(bool unavailable) { m_unavailable = unavailable; }

signals:
    // A scan should run, for this reason (`scanReasonName`).
    void scanWanted(const QString &reason);
    // `window` or `request` found the root of an `unavailable` library back.
    void folderBack();
    // One line for the journal, domain `library` (section 10).
    void logLine(tacetos::journal::Level level, const QString &text);

private:
    void rebuild();
    void changed();
    void ask(ScanReason reason);
    bool rootBack();

    QString m_root;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
    QStringList m_watched;
    int m_maxFolders = kWatchMaxFolders;
    int m_rescanAfterS = kRescanAfterS;
    std::function<qint64()> m_clock;
    qint64 m_lastScanEnd = -1;
    bool m_unavailable = false;
};

} // namespace tacetos::library
