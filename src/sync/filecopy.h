// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "syncconstants.h"

#include <QString>
#include <atomic>
#include <functional>

// The copy of one file to the iPod (docs/specs/sync.md section 6.2), shared by the run of the
// sync and by the file tree: a part file, chunks, the time of the source, the old file removed,
// the rename, the size checked.

namespace tacetos::sync {

enum class CopyEnd {
    Ok,
    Failed,
    Stopped,
};

// The step that failed (`read`, `write`, `time`, `remove`, `rename`, `size`) and the error of
// the system.
struct CopyFailure
{
    QString step;
    QString error;
};

struct FileCopy
{
    QString source;
    QString target;
    // The file the copy replaces, empty for a new one.
    QString replaced;
    qint64 chunk = kCopyChunk;
    // Every hook is optional. `stop` is read between two chunks.
    const std::atomic<bool> *stop = nullptr;
    // For the tests: a text that is not empty makes the next write fail with it.
    std::function<QString()> failWrite;
    // The part file of a copy that ends early is removed only while this says yes.
    std::function<bool()> stillThere;
    // Called after each chunk with its size.
    std::function<void(qint64)> written;
};

CopyEnd copyFile(const FileCopy &copy, CopyFailure &failure);

} // namespace tacetos::sync
