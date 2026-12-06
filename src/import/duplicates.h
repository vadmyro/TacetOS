// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "importconstants.h"

#include <QHash>
#include <QIODevice>
#include <QString>
#include <QStringList>
#include <functional>

// Duplicates of the same content (docs/specs/import.md section 5.1): a file is compared byte
// by byte with the tracks of the same size, of every area of the library.
namespace tacetos::import {

// The bytes of `a` and `b` from where they are to their end are the same, read by blocks of
// `block` bytes. False when one cannot be read, or when `stop` says so between two blocks.
bool sameContent(QIODevice &a, QIODevice &b, qint64 block = kCompareBlock,
                 const std::function<bool()> &stop = {});

// The same for two files.
bool sameFileContent(const QString &a, const QString &b, qint64 block = kCompareBlock,
                     const std::function<bool()> &stop = {});

class DuplicateFinder
{
public:
    explicit DuplicateFinder(const QString &root);

    // Every track of the cache file, with its size as the cache has it. False with `error`
    // when the cache cannot be opened: the finder then knows only what `add` gives it.
    bool loadCache(const QString &cacheFile, QString *error = nullptr);

    // One file of the library, `path` relative to the root (a track of the cache, or a file
    // the run wrote: the second of two same files of one run is a duplicate of the first).
    void add(const QString &path, qint64 size);

    // The path, relative to the root, of a known file with the bytes of `file`, or empty. A
    // known file that is gone or cannot be read is not a candidate, with no error.
    QString findSame(const QString &file, const std::function<bool()> &stop = {}) const;

    int count() const { return m_count; }

private:
    QString m_root;
    QHash<qint64, QStringList> m_bySize;
    int m_count = 0;
};

} // namespace tacetos::import
