// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "convertrule.h"
#include "syncconstants.h"

#include <QHash>
#include <QMutex>
#include <QSet>
#include <QString>
#include <optional>

// The cache of the converted copies (docs/specs/sync.md section 17.6): `<key>.mp3` files
// and `index.json` in one folder. Every method can be called from any thread.

namespace tacetos::sync {

struct CacheEntry
{
    qint64 size = -1; // bytes of the converted copy, -1 when it was never made
    qint64 used = 0;  // ms, the last run that sent it or found it the same
    std::optional<Probe> probe;
};

// The key of an original: 32 hex digits. A tag write, a move or a new profile changes it.
QString convertKey(const QString &relativePath, qint64 size, qint64 modifiedMs,
                   const QString &profile = kConvertProfile);

class ConvertCache
{
public:
    explicit ConvertCache(const QString &folder);

    // An index that cannot be read is started again empty.
    void load();
    // Written whole to a temporary file, then renamed.
    bool save() const;

    QString folder() const { return m_folder; }
    QString filePath(const QString &key) const; // <folder>/<key>.mp3
    QString partPath(const QString &key) const; // <folder>/.<key>.part
    bool hasFile(const QString &key) const;

    CacheEntry entry(const QString &key) const;
    void setSize(const QString &key, qint64 size);
    void setUsed(const QString &key, qint64 usedMs);
    void setProbe(const QString &key, const Probe &probe);

    // The cleaning of the end of a run. `liveKeys`: the keys of every file a sync could
    // convert. Saves the index.
    void clean(const QSet<QString> &liveKeys, qint64 maxBytes = kConvertCacheMax);

private:
    QString m_folder;
    mutable QMutex m_mutex;
    QHash<QString, CacheEntry> m_entries;
};

} // namespace tacetos::sync
