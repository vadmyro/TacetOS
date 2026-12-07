// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QLatin1String>
#include <QStringList>

// The constants of the file tree (docs/specs/ipod-files.md section 14).

namespace tacetos::ipodfiles {

inline constexpr int kProgressAfterMs = 500;
inline constexpr int kLogFailures = 20;

// Section 4.4: folders of the root that cannot be changed, without regard to letter case.
inline const QStringList &protectedRoot()
{
    static const QStringList list = {QStringLiteral("iPod_Control"),
                                     QStringLiteral("System Volume Information")};
    return list;
}

// Section 4.2.
inline constexpr QLatin1String kShowHiddenKey("ipodFiles/showHidden");

} // namespace tacetos::ipodfiles
