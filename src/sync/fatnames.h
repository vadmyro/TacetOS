// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QString>

// The names FAT32 refuses (docs/specs/sync.md section 4.5, ipod-files.md section 5), shared by
// the plan of the sync and the file tree.

namespace tacetos::sync {

enum class NameProblem {
    None,
    Empty, // also `.` and `..`
    BadCharacter,
    BadEnd, // a space or a dot
    TooLong,
};

// The first problem of `name`, in the order of the values.
NameProblem fatNameProblem(const QString &name);

// The characters of `name` FAT32 refuses, each once, in the order they are found.
QString badCharacters(const QString &name);

// A device name of Windows (`CON`, `COM1`...): the tree refuses it, the sync does not.
bool reservedName(const QString &name);

} // namespace tacetos::sync
