// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "convertcache.h"
#include "convertrule.h"
#include "syncconstants.h"

#include <QByteArray>
#include <QString>
#include <functional>

// The conversion of one file by the ffmpeg of the system (docs/specs/sync.md sections
// 17.2, 17.5 and 17.7). Nothing here writes outside the folder of the cache. Needs a
// QCoreApplication; every function can be called from any thread.

namespace tacetos::sync {

struct Converter
{
    QString program; // empty: no ffmpeg with the MP3 encoder
    QString version; // the first line of `ffmpeg -version`, for the journal

    bool found() const { return !program.isEmpty(); }
};

// Section 17.7: asks one program. Not found when it does not run or lacks libmp3lame.
Converter checkConverter(const QString &program);

// Section 17.7: looks for ffmpeg. A found answer is kept until the app quits; a missing
// one is looked for again at each call.
Converter findConverter();

// Section 17.2: what TagLib says of a file. Reads only.
Probe probeFile(const QString &absolutePath);

// Section 17.5 step 5: a JPEG with a `SOF0` frame, the only picture the firmware shows.
bool isBaselineJpeg(const QByteArray &bytes);

enum class ConvertStatus {
    Done,
    Failed,      // step `convert`
    Stopped,     // the caller asked to stop
    NoConverter, // `no-converter`
};

struct ConvertResult
{
    ConvertStatus status = ConvertStatus::Failed;
    QString key;
    qint64 size = 0;  // of the converted copy
    int exitCode = 0; // of ffmpeg, the only thing the journal gets
    QString error;    // the last line of ffmpeg, or "Timed out"; it may hold the path
};

struct ConvertOptions
{
    std::function<bool()> stop; // asked many times a second
    int timeoutMs = kConvertTimeoutSeconds * 1000;
};

// Section 17.5: converts `<root>/<relativePath>` into the cache and writes its entry.
ConvertResult convertFile(const Converter &converter, const QString &root,
                          const QString &relativePath, ConvertCache &cache,
                          const ConvertOptions &options = {});

} // namespace tacetos::sync
