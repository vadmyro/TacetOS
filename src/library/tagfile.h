// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QString>
#include <memory>
#include <tfile.h>

namespace tacetos::library {

// Opens a file with the TagLib class of its extension (docs/specs/library.md section 4.1),
// for the code that needs more than readTrack(). Null when there is no reader. The file may
// not be valid, and TagLib may throw.
std::unique_ptr<TagLib::File> openTagFile(const QString &absolutePath);

} // namespace tacetos::library
