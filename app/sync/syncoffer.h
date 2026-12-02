// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "screenstate.h"

#include <QString>

namespace tacetos {

// docs/specs/sync.md section 2.1: the card of an iPod offers Sync when it is `ready`, its volume
// is FAT32, its firmware line is `tacetos` or `custom`, and no progress file of the wizard exists
// for it. The state of the library does not matter here.
inline bool syncOffered(const device::ScreenEntry &entry, bool hasProgress)
{
    if (hasProgress || entry.state.kind != device::ScreenKind::Ready || !entry.ipod ||
        !entry.ipod->volume)
        return false;
    const QString fs = entry.ipod->volume->filesystem.toLower();
    if (fs != QLatin1String("vfat") && fs != QLatin1String("msdos") && fs != QLatin1String("fat32"))
        return false;
    const device::FirmwareKind line = entry.ipod->firmwareLine.kind;
    return line == device::FirmwareKind::Tacetos || line == device::FirmwareKind::Custom;
}

} // namespace tacetos
