// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "dbstats.h"

#include <QHash>
#include <algorithm>

namespace tacetos::musicdb {

namespace {

const int kStatFields[] = {FieldPlayCount, FieldRating,      FieldPlayTime,  FieldLastPlayed,
                           FieldCommitId,  FieldLastElapsed, FieldLastOffset};

// Section 9.2: an old entry whose seven statistics are all 0 has nothing to give.
bool hasStatistics(const DbTrack &t)
{
    for (int f : kStatFields) {
        if (t.numbers[f] != 0)
            return true;
    }
    return false;
}

QByteArray titleKey(const DbTrack &t)
{
    QByteArray key = t.texts[FieldArtist];
    key.append('\0');
    key.append(t.texts[FieldAlbum]);
    key.append('\0');
    key.append(t.texts[FieldTitle]);
    return key;
}

} // namespace

QByteArray withoutVolumePrefix(const QByteArray &path)
{
    // `/<HDD` + digits + `>`
    if (!path.startsWith("/<HDD"))
        return path;
    int i = 5;
    while (i < path.size() && path[i] >= '0' && path[i] <= '9')
        ++i;
    if (i == 5 || i >= path.size() || path[i] != '>')
        return path;
    return path.mid(i + 1);
}

KeptStatistics keepStatistics(const QVector<DbTrack> &tracks, const std::optional<OldDatabase> &old)
{
    KeptStatistics result;
    result.tracks = tracks;
    if (!old) {
        result.header = DbHeader{0, 1};
        return result;
    }

    const QVector<DbTrack> &olds = old->tracks;
    // Live entries before deleted ones, each in its order in the old file.
    QVector<int> order;
    order.reserve(olds.size());
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < olds.size(); ++i) {
            const bool deleted = (olds[i].flags & DB_FLAG_DELETED) != 0;
            if (deleted == (pass == 1) && hasStatistics(olds[i]))
                order.append(i);
        }
    }
    QHash<QByteArray, QVector<int>> byPath;
    QHash<QByteArray, QVector<int>> byTitle;
    for (int i : order) {
        byPath[withoutVolumePrefix(olds[i].path())].append(i);
        byTitle[titleKey(olds[i])].append(i);
    }
    QVector<bool> used(olds.size(), false);

    auto firstFree = [&](const QVector<int> &candidates, const DbTrack *length) {
        for (int i : candidates) {
            if (used[i])
                continue;
            if (length && qAbs(static_cast<qint64>(olds[i].numbers[FieldLength]) -
                               length->numbers[FieldLength]) > DB_MATCH_LENGTH_MS)
                continue;
            return i;
        }
        return -1;
    };

    qint32 maxLastPlayed = 0;
    for (DbTrack &t : result.tracks) {
        int match = firstFree(byPath.value(withoutVolumePrefix(t.path())), nullptr);
        if (match < 0)
            match = firstFree(byTitle.value(titleKey(t)), &t);
        if (match < 0) {
            for (int f : kStatFields)
                t.numbers[f] = 0;
            t.numbers[FieldCommitId] = old->header.commitId;
            continue;
        }
        used[match] = true;
        const DbTrack &o = olds[match];
        for (int f : kStatFields)
            t.numbers[f] = o.numbers[f];
        t.flags = (t.flags & ~DB_FLAG_STATS_CHANGED) | (o.flags & DB_FLAG_STATS_CHANGED);
        maxLastPlayed = std::max(maxLastPlayed, o.numbers[FieldLastPlayed]);
        ++result.kept;
    }

    result.header.serial = old->header.serial;
    if (result.kept > 0 && maxLastPlayed + 1 > result.header.serial)
        result.header.serial = maxLastPlayed + 1;
    result.header.commitId = old->header.commitId + 1;
    return result;
}

} // namespace tacetos::musicdb
