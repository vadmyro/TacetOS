// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QFileInfo>
#include <QString>
#include <QStringList>

// What an entry of the iPod is (docs/specs/ipod-files.md section 4). Paths are relative to the
// mount point, with `/`; the empty one is the root.

namespace tacetos::ipodfiles {

enum class EntryKind {
    Normal,
    Firmware,   // a firmware folder or anything in it: never shown, never changed
    Protected,  // shown, nothing in it or about it can be changed
    AreaFolder, // the folder of an area itself: its content is normal
};

// `firmwareFolders` is the one of `device::firmwareFolders`.
EntryKind classify(const QString &relativePath, const QStringList &firmwareFolders);

bool isHidden(const QFileInfo &info);

// The folder of the mirrored area that holds `relativePath` or is it (`Music`, `Podcasts`,
// `Audiobooks`), empty elsewhere.
QString mirroredArea(const QString &relativePath);

} // namespace tacetos::ipodfiles
