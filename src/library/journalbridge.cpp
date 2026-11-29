// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "journalbridge.h"

namespace tacetos::library {

void connectToJournal(LibraryWorker *worker, journal::Journal *journal)
{
    QObject::connect(worker, &LibraryWorker::logLine, journal,
                     [journal](journal::Level level, const QString &text) {
                         journal->add(level, journal::Domain::Library, QString(), text);
                     });
}

void connectToJournal(LibraryWatcher *watcher, journal::Journal *journal)
{
    QObject::connect(watcher, &LibraryWatcher::logLine, journal,
                     [journal](journal::Level level, const QString &text) {
                         journal->add(level, journal::Domain::Library, QString(), text);
                     });
}

} // namespace tacetos::library
