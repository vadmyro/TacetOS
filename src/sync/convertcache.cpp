// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "convertcache.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <algorithm>

namespace tacetos::sync {

namespace {

// The names of the codecs in the index, in the order of the enum.
const char *const kCodecNames[] = {"unknown", "aac",  "alac",    "vorbis",      "flac",
                                   "wma1",    "wma2", "wma9pro", "wma9lossless"};

QString codecName(Codec codec)
{
    return QString::fromLatin1(kCodecNames[static_cast<int>(codec)]);
}

Codec codecOf(const QString &name)
{
    int index = 0;
    for (const char *known : kCodecNames) {
        if (name == QLatin1String(known))
            return static_cast<Codec>(index);
        ++index;
    }
    return Codec::Unknown;
}

} // namespace

QString convertKey(const QString &relativePath, qint64 size, qint64 modifiedMs,
                   const QString &profile)
{
    const QString text = profile + QLatin1Char('\n') + relativePath + QLatin1Char('\n') +
                         QString::number(size) + QLatin1Char('\n') + QString::number(modifiedMs);
    const QByteArray hash = QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256);
    return QString::fromLatin1(hash.toHex().left(32));
}

ConvertCache::ConvertCache(const QString &folder) : m_folder(folder) {}

void ConvertCache::load()
{
    const QMutexLocker lock(&m_mutex);
    m_entries.clear();
    QFile file(QDir(m_folder).filePath(kConvertIndexName));
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    for (auto it = root.begin(); it != root.end(); ++it) {
        const QJsonObject object = it.value().toObject();
        CacheEntry entry;
        entry.size = object.value(QLatin1String("size")).toInteger(-1);
        entry.used = object.value(QLatin1String("used")).toInteger(0);
        if (object.contains(QLatin1String("codec"))) {
            const QString codec = object.value(QLatin1String("codec")).toString();
            Probe probe;
            // "none": TagLib could not open the file.
            probe.opened = codec != QLatin1String("none");
            probe.codec = codecOf(codec);
            probe.lossless = object.value(QLatin1String("lossless")).toBool();
            probe.durationMs = object.value(QLatin1String("durationMs")).toInteger(0);
            entry.probe = probe;
        }
        m_entries.insert(it.key(), entry);
    }
}

bool ConvertCache::save() const
{
    const QMutexLocker lock(&m_mutex);
    QJsonObject root;
    for (auto it = m_entries.begin(); it != m_entries.end(); ++it) {
        const CacheEntry &entry = it.value();
        QJsonObject object;
        if (entry.size >= 0)
            object.insert(QLatin1String("size"), entry.size);
        object.insert(QLatin1String("used"), entry.used);
        if (entry.probe) {
            object.insert(QLatin1String("codec"), entry.probe->opened
                                                      ? codecName(entry.probe->codec)
                                                      : QStringLiteral("none"));
            object.insert(QLatin1String("lossless"), entry.probe->lossless);
            object.insert(QLatin1String("durationMs"), entry.probe->durationMs);
        }
        root.insert(it.key(), object);
    }
    if (!QDir().mkpath(m_folder))
        return false;
    QSaveFile file(QDir(m_folder).filePath(kConvertIndexName));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    return file.commit();
}

QString ConvertCache::filePath(const QString &key) const
{
    return QDir(m_folder).absoluteFilePath(key + QStringLiteral(".mp3"));
}

QString ConvertCache::partPath(const QString &key) const
{
    return QDir(m_folder).absoluteFilePath(QLatin1Char('.') + key + QStringLiteral(".part"));
}

bool ConvertCache::hasFile(const QString &key) const
{
    return QFileInfo(filePath(key)).isFile();
}

CacheEntry ConvertCache::entry(const QString &key) const
{
    const QMutexLocker lock(&m_mutex);
    return m_entries.value(key);
}

void ConvertCache::setSize(const QString &key, qint64 size)
{
    const QMutexLocker lock(&m_mutex);
    m_entries[key].size = size;
}

void ConvertCache::setUsed(const QString &key, qint64 usedMs)
{
    const QMutexLocker lock(&m_mutex);
    m_entries[key].used = usedMs;
}

void ConvertCache::setProbe(const QString &key, const Probe &probe)
{
    const QMutexLocker lock(&m_mutex);
    m_entries[key].probe = probe;
}

void ConvertCache::clean(const QSet<QString> &liveKeys, qint64 maxBytes)
{
    {
        const QMutexLocker lock(&m_mutex);
        // 1. The originals that are gone or changed.
        m_entries.removeIf([&liveKeys](auto it) { return !liveKeys.contains(it.key()); });

        // 2. Files with no entry, and part files.
        const QFileInfoList files =
            QDir(m_folder).entryInfoList(QDir::Files | QDir::Hidden, QDir::Name);
        QList<QFileInfo> kept;
        qint64 total = 0;
        for (const QFileInfo &file : files) {
            const QString name = file.fileName();
            const bool copy = name.endsWith(QLatin1String(".mp3"));
            if (copy && m_entries.contains(file.completeBaseName())) {
                kept.append(file);
                total += file.size();
            } else if (copy || name.endsWith(QLatin1String(".part"))) {
                QFile::remove(file.absoluteFilePath());
            }
        }

        // 3. The least recently used first. The entry stays: its size is still known.
        std::stable_sort(kept.begin(), kept.end(), [this](const QFileInfo &a, const QFileInfo &b) {
            return m_entries.value(a.completeBaseName()).used <
                   m_entries.value(b.completeBaseName()).used;
        });
        for (const QFileInfo &file : std::as_const(kept)) {
            if (total <= maxBytes)
                break;
            if (QFile::remove(file.absoluteFilePath()))
                total -= file.size();
        }
    }
    save();
}

} // namespace tacetos::sync
