// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "watcher.h"
#include "worker.h"

#include <journal.h>

// Sends the `logLine` signals of the worker and of the watcher to the journal, in the domain
// `library` and with no port (docs/specs/library.md section 10). The lines come across
// threads by queued signals, so the journal is only touched in its own thread.

namespace tacetos::library {

void connectToJournal(LibraryWorker *worker, journal::Journal *journal);
void connectToJournal(LibraryWatcher *watcher, journal::Journal *journal);

} // namespace tacetos::library
