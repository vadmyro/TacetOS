// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QLatin1String>
#include <QStringList>
#include <QtGlobal>

// The constants of the sync (docs/specs/sync.md section 16).

namespace tacetos::sync {

// Section 4.2: two times are the same within this many milliseconds (FAT32 keeps 2 s).
inline constexpr qint64 kTimeSlackMs = 2000;

// Section 4.2: or when they differ by a whole number of hours, from 1 to this many.
inline constexpr int kHourShiftMax = 14;

// Section 4.5: a file of this size or more cannot be held by FAT32.
inline constexpr qint64 kFat32FileMax = Q_INT64_C(4294967296);

// Section 5: the cluster size when the volume does not tell it.
inline constexpr qint64 kClusterDefault = 32 * 1024;

// Section 5: what is kept free beyond the plan (the database of P7.8 is part of it).
inline constexpr qint64 kSpaceMargin = 64 * 1024 * 1024;

// Section 6.2: the size of one read and write.
inline constexpr qint64 kCopyChunk = 1024 * 1024;

// Section 6.5: this many failed writes in a row end the run.
inline constexpr int kFailStreak = 5;

// Section 6.3: the remaining time is shown after this many seconds.
inline constexpr int kEtaAfterSeconds = 10;

// Section 13: the failures written one by one to the journal.
inline constexpr int kLogFailures = 20;

// Section 7.1: files the firmware writes beside the music, never removed by a mirror.
inline const QStringList &mirrorKeepSuffixes()
{
    static const QStringList list = {QStringLiteral(".bmark"), QStringLiteral(".m3u"),
                                     QStringLiteral(".m3u8")};
    return list;
}

// Section 6.2: `.<name>.tacetos-part`, in the target folder.
inline constexpr QLatin1String kPartPrefix(".");
inline constexpr QLatin1String kPartSuffix(".tacetos-part");

// Section 4.4: `<name>.tacetos-case`, next to the entry.
inline constexpr QLatin1String kCaseSuffix(".tacetos-case");

// Section 9.4: the check boxes kept per iPod, in `QSettings` group `sync/<serial>`.
inline constexpr QLatin1String kSettingsGroup("sync");
inline constexpr QLatin1String kMirrorKey("mirror");
inline constexpr QLatin1String kEjectKey("eject");

// Section 17.6: a new value converts everything again.
inline constexpr QLatin1String kConvertProfile("mp3-v2-1");

// Section 17.4: the size of a copy that was never made.
inline constexpr qint64 kConvertEstimateKbps = 200;
inline constexpr qint64 kConvertEstimateExtra = 256 * 1024;

// Section 17.5: the longest conversion, and the quality of a cover written again.
inline constexpr int kConvertTimeoutSeconds = 600;
inline constexpr int kConvertArtQuality = 90;

// Section 17.8: the files converted at the same time are half of the threads, at most this.
inline constexpr int kConvertJobsMax = 4;

// Section 17.6: the most the files of the cache take, and its index.
inline constexpr qint64 kConvertCacheMax = Q_INT64_C(2147483648);
inline constexpr QLatin1String kConvertIndexName("index.json");

} // namespace tacetos::sync
