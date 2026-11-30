// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QLatin1String>
#include <QtGlobal>

// The constants of the library (docs/specs/library.md section 13).

namespace tacetos::library {

// Section 6.2: the version of the cache schema, in `PRAGMA user_version`.
inline constexpr int kLibrarySchema = 1;

// Section 6.3: the version of the tag reader. A row read by an older one is read again.
inline constexpr int kReaderVersion = 1;

// Section 2: where the chosen folder is kept, in the data folder of the app.
inline constexpr QLatin1String kLocationFile("library/location.json");

// Section 6.1: the cache, in the data folder of the app.
inline constexpr QLatin1String kCacheFile("library/cache.sqlite");

// Section 9: the settings of the library, in its root.
inline constexpr QLatin1String kSettingsFile("Library.json");

// Section 5.3: a tag write goes to `.<name>.tacetos-tmp`, next to the file.
inline constexpr QLatin1String kTemporaryWritePrefix(".");
inline constexpr QLatin1String kTemporaryWriteSuffix(".tacetos-tmp");

// Sections 4.2 and 5.1: a tag value is cut to this many characters when read and
// refused over it when written.
inline constexpr int kTagValueMax = 1024;

// Section 4.4: embedded cover art over this size counts as `none`.
inline constexpr qint64 kArtMaxBytes = 16 * 1024 * 1024;

// Library screens section 10.3.1: a folder renamed with a change of letter case only goes
// through `<name>.tacetos-rename`, next to the folder.
inline constexpr QLatin1String kRenameTemporarySuffix(".tacetos-rename");

// Library screens section 6.2: the sizes of the thumbnails, in pixels (twice the 32 px of the
// list and the 96 px of the tag editor).
inline constexpr int kThumbListPx = 64;
inline constexpr int kThumbEditorPx = 192;

// Library screens section 6.2: the folder of the thumbnails, in the data folder of the app.
inline constexpr QLatin1String kThumbnailsFolder("library/thumbnails");

// Library screens section 6.2: when the folder of the thumbnails holds more than this at
// start, it is emptied.
inline constexpr qint64 kThumbCacheMax = 200LL * 1024 * 1024;

// Library screens section 6.2: pixmaps kept in memory, and threads that make thumbnails.
inline constexpr int kThumbMemoryItems = 500;
inline constexpr int kThumbThreads = 2;

// Library screens section 6.1: the names of a picture in the folder of a track (letter case
// ignored), in this order, and its extensions, in this order.
inline const QLatin1String kFolderPictureNames[] = {QLatin1String("cover"), QLatin1String("folder"),
                                                    QLatin1String("front"),
                                                    QLatin1String("albumart")};
inline const QLatin1String kFolderPictureExtensions[] = {
    QLatin1String("jpg"), QLatin1String("jpeg"), QLatin1String("png")};

// Sections 4.3 and 5.1: between the values of Grouping in one field.
inline constexpr QLatin1String kGroupingSeparator("; ");

// Section 9: the longest name in `Library.json`, in characters.
inline constexpr int kNameMax = 50;

// Section 6.3: files written to the cache in one transaction.
inline constexpr int kScanBatch = 200;

// Section 7.2: at most one progress signal in this time.
inline constexpr int kProgressIntervalMs = 100;

// Section 8: folders watched at most.
inline constexpr int kWatchMaxFolders = 1000;

// Section 8: the quiet time after a change before a scan.
inline constexpr int kWatchDebounceMs = 2000;

// Section 8: the window becoming active starts a scan when the last one ended
// longer ago than this.
inline constexpr int kRescanAfterS = 60;

} // namespace tacetos::library
