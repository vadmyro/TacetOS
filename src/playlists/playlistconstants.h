// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QLatin1String>
#include <QtGlobal>

// The constants of the playlists (docs/specs/playlists.md section 13).

namespace tacetos::playlists {

// Sections 2 and 7.3: the longest absolute path the firmware plays, in bytes of UTF-8.
inline constexpr int kIpodPathMax = 259;

// Section 7.2: UTF-16 units of the name of an iPod playlist, before ` (n)` and `.m3u8`.
inline constexpr int kIpodPlaylistNameMax = 200;

// Section 7.3: the comment line that says the app wrote an iPod playlist.
inline constexpr QLatin1String kPlaylistMark{"#TACETOS"};

// Section 7.4: the bytes read from the start of an iPod playlist to find the mark.
inline constexpr qint64 kPlaylistMarkBytes = 512;

// The first line of every playlist the app writes.
inline constexpr QLatin1String kPlaylistHeader{"#EXTM3U"};

// Section 2: the tracks loaded by default on the older iPods (tooltip of a count).
inline constexpr int kPlaylistLoadDefaultOld = 2000;

// Section 6.1: the largest limit of a smart playlist.
inline constexpr int kSmartLimitMax = 32000;

// Section 9.3: the delay before the count of the rules editor.
inline constexpr int kSmartCountDelayMs = 300;

// Section 6.1: the extension of a smart playlist file.
inline constexpr QLatin1String kSmartExtension{"tacetos-smart"};

// Section 9.4: the MIME type of a drag of tracks.
inline constexpr QLatin1String kTrackMimeType{"application/x-tacetos-tracks"};

} // namespace tacetos::playlists
