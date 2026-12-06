// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QString>
#include <QStringList>
#include <QtGlobal>
#include <atomic>
#include <optional>

namespace tacetos::device {

// The space of a volume by type (docs/specs/home-screen.md section 4.3). The four parts always
// add up to `total`.
struct SpaceUsage
{
    qint64 total = 0;
    qint64 music = 0;
    qint64 photos = 0;
    qint64 other = 0;
    qint64 free = 0;

    qint64 used() const { return total - free; }
    bool operator==(const SpaceUsage &o) const
    {
        return total == o.total && music == o.music && photos == o.photos && other == o.other &&
               free == o.free;
    }
};

// What a walk of the volume found: sums of file sizes.
struct WalkedSizes
{
    qint64 music = 0;
    qint64 photos = 0;
};

// Pure arithmetic of section 4.3: `free` is cut to 0..total, Other is what is left of the used
// space (never negative), and music and photos bigger than the used space are cut to fit,
// Photos first, then Music.
SpaceUsage combineSpace(qint64 total, qint64 free, const WalkedSizes &walked);

// Walks the volume at `mountPoint`: Music counts every file inside `Music/`, `Podcasts/`,
// `Audiobooks/` and `Playlists/` at the root, Photos the jpg, jpeg, png, bmp and gif files
// anywhere else except in a folder of `firmwareFolders` and in `iPod_Control/`. Folder names
// are compared without regard to case. A symbolic link is not followed and a folder that cannot
// be read counts as nothing. Returns nothing when `cancel` became true during the walk.
std::optional<WalkedSizes> walkVolume(const QString &mountPoint, const QStringList &firmwareFolders,
                                      const std::atomic_bool *cancel = nullptr);

// walkVolume then combineSpace.
std::optional<SpaceUsage> computeSpace(const QString &mountPoint, qint64 total, qint64 free,
                                       const QStringList &firmwareFolders,
                                       const std::atomic_bool *cancel = nullptr);

} // namespace tacetos::device
