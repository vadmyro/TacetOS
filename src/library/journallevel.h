// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "entry.h"

#include <QMetaType>

// The journal lines of the library (docs/specs/library.md section 10) travel as signals
// `logLine(level, text)` so that a worker thread never touches the journal, which lives in
// the thread of the screens.

Q_DECLARE_METATYPE(tacetos::journal::Level)
