// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QLatin1String>
#include <QtGlobal>

// The constants of docs/specs/import.md section 22.
namespace tacetos::import {

inline constexpr int kAlbumZipMaxEntries = 10000;              // section 4
inline constexpr qint64 kAlbumZipMaxBytes = qint64(32) << 30;  // section 4
inline constexpr qint64 kCompareBlock = qint64(1) << 20;       // section 5.1
inline constexpr qint64 kImportFreeMargin = qint64(256) << 20; // section 7.1
inline constexpr int kImportSettleMs = 5000;                   // section 10
inline constexpr qint64 kListMaxBytes = qint64(20) << 20;      // section 12.1
inline constexpr int kListMaxEntries = 20000;                  // section 12.1
inline constexpr int kFindDurationToleranceS = 5;              // section 13.4
inline constexpr int kFindMaxCandidates = 3;                   // section 13.4
inline constexpr int kFindQuietMs = 300;                       // section 15.1

// Section 11, in the data folder.
inline constexpr QLatin1String kImportSettingsFile("import/settings.json");
// Section 14, in the data folder.
inline constexpr QLatin1String kFindFolder("find");

} // namespace tacetos::import
