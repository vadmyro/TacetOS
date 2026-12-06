// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QtGlobal>

// The rules of the conversion (docs/specs/sync.md sections 17.1 to 17.5 and 17.7). Pure:
// nothing here reads a file or starts a program.

namespace tacetos::sync {

// In the order of the names of the cache index.
enum class Codec { Unknown, Aac, Alac, Vorbis, Flac, Wma1, Wma2, Wma9Pro, Wma9Lossless };

// Section 17.2: what TagLib says of a file.
struct Probe
{
    bool opened = false; // false: TagLib cannot open the file
    Codec codec = Codec::Unknown;
    bool lossless = false; // WavPack only
    qint64 durationMs = 0;
};

enum class ConvertReason {
    None,      // sent as it is
    NotRead,   // the firmware cannot read it
    SaveSpace, // lossless, and the box is on
};

// Section 17.2: the file must be probed to know its reason. `extension` has no dot, in
// any letter case.
bool needsProbe(const QString &extension, bool saveSpace);

// Sections 17.1 and 17.2. `probe` is only read when needsProbe() says so.
ConvertReason convertReason(const QString &extension, const Probe &probe, bool saveSpace);

// Section 17.3: the path with its extension replaced by `.mp3`.
QString ipodName(const QString &path);

// One file of the library side, for the clashes.
struct NamedFile
{
    QString path; // relative, with '/'
    bool converted = false;
};

// Section 17.3: the paths of the converted files to skip (`convert-clash`).
QSet<QString> convertClashes(const QList<NamedFile> &files);

// Section 17.5 step 2: the arguments of ffmpeg. 0 for a rate or a count not known.
QStringList ffmpegArguments(const QString &source, const QString &output, int sampleRate,
                            int channels);

// Section 17.4: the size to count for a copy that was never made.
qint64 estimateSize(qint64 durationMs, qint64 originalSize);

enum class HostSystem { Linux, MacOs, Windows };

// Section 17.7: the command that installs ffmpeg, empty when there is none to give.
// `osRelease` is the text of /etc/os-release, read on Linux only.
QString installCommand(HostSystem system, const QString &osRelease);

} // namespace tacetos::sync
