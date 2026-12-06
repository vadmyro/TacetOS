// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "convertcache.h"
#include "listing.h"

#include <QSet>
#include <QString>

// The list of sources of a sync (docs/specs/sync.md sections 3.3 and 17.4).

namespace tacetos::sync {

struct SourceOptions
{
    bool saveSpace = false;
    bool converterFound = false;
};

// Changes the library side in place: a file to convert gets its iPod name, its key, the
// copy of the cache to read and the size of that copy, known or estimated. The probes are
// kept in `cache`. Returns the keys of every file a sync could convert (section 17.6).
QSet<QString> applyConversion(SyncListing &library, const QString &root, ConvertCache &cache,
                              const SourceOptions &options);

} // namespace tacetos::sync
