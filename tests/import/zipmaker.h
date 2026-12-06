// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

// Small zips made by the tests of the import: stored and deflate entries, a time, flags.

#include "crc32.h"

#include <QByteArray>
#include <QFile>
#include <QList>
#include <QString>

namespace ziptest {

struct Entry
{
    QByteArray name;
    QByteArray data;
    bool deflate = false;
    int flags = 0;
    quint16 time = 0x6000; // 12:00:00
    quint16 date = 0x5A21; // 2025-01-01
    quint32 crcOffBy = 0;
};

inline void put(QByteArray &out, quint64 value, int size)
{
    for (int i = 0; i < size; ++i)
        out.append(char((value >> (8 * i)) & 0xFF));
}

// Raw deflate data: qCompress gives 4 bytes of size, a 2-byte header, the data and a 4-byte
// sum.
inline QByteArray deflated(const QByteArray &data)
{
    if (data.isEmpty())
        return QByteArray("\x03\x00", 2);
    const QByteArray packed = qCompress(data, 9);
    return packed.mid(6, packed.size() - 10);
}

inline QByteArray makeZip(const QList<Entry> &entries)
{
    QByteArray out;
    QByteArray directory;
    for (const Entry &entry : entries) {
        const QByteArray packed = entry.deflate ? deflated(entry.data) : entry.data;
        const int method = entry.deflate ? 8 : 0;
        const quint32 crc = tacetos::archive::crc32(entry.data) + entry.crcOffBy;
        const quint64 offset = quint64(out.size());
        put(out, 0x04034b50, 4);
        put(out, 20, 2);
        put(out, entry.flags, 2);
        put(out, method, 2);
        put(out, entry.time, 2);
        put(out, entry.date, 2);
        put(out, crc, 4);
        put(out, quint64(packed.size()), 4);
        put(out, quint64(entry.data.size()), 4);
        put(out, entry.name.size(), 2);
        put(out, 0, 2);
        out += entry.name + packed;

        put(directory, 0x02014b50, 4);
        put(directory, 20, 2);
        put(directory, 20, 2);
        put(directory, entry.flags, 2);
        put(directory, method, 2);
        put(directory, entry.time, 2);
        put(directory, entry.date, 2);
        put(directory, crc, 4);
        put(directory, quint64(packed.size()), 4);
        put(directory, quint64(entry.data.size()), 4);
        put(directory, entry.name.size(), 2);
        put(directory, 0, 2);
        put(directory, 0, 2);
        put(directory, 0, 2);
        put(directory, 0, 2);
        put(directory, 0, 4);
        put(directory, offset, 4);
        directory += entry.name;
    }
    const quint64 directoryOffset = quint64(out.size());
    out += directory;
    put(out, 0x06054b50, 4);
    put(out, 0, 2);
    put(out, 0, 2);
    put(out, entries.size(), 2);
    put(out, entries.size(), 2);
    put(out, quint64(directory.size()), 4);
    put(out, directoryOffset, 4);
    put(out, 0, 2);
    return out;
}

inline bool writeZip(const QString &path, const QList<Entry> &entries)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(makeZip(entries)) >= 0;
}

} // namespace ziptest
