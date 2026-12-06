// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "convertrule.h"

#include "listing.h"
#include "syncconstants.h"

#include <algorithm>

namespace tacetos::sync {

namespace {

bool isOneOf(const QString &text, std::initializer_list<const char *> values)
{
    return std::any_of(values.begin(), values.end(),
                       [&text](const char *value) { return text == QLatin1String(value); });
}

// Section 17.1: false only when the probe knows the firmware cannot read the file.
bool isRead(const QString &ext, const Probe &probe)
{
    if (!probe.opened)
        return true;
    if (isOneOf(ext, {"m4a", "m4b"}))
        return probe.codec == Codec::Aac || probe.codec == Codec::Alac;
    if (isOneOf(ext, {"ogg", "oga"}))
        return probe.codec != Codec::Flac;
    if (ext == QLatin1String("wma"))
        return probe.codec == Codec::Wma1 || probe.codec == Codec::Wma2 ||
               probe.codec == Codec::Wma9Pro;
    return true;
}

bool isLossless(const QString &ext, const Probe &probe)
{
    if (isOneOf(ext, {"flac", "wav", "aif", "aiff", "ape"}))
        return true;
    if (ext == QLatin1String("wv"))
        return probe.opened && probe.lossless;
    if (isOneOf(ext, {"m4a", "m4b"}))
        return probe.opened && probe.codec == Codec::Alac;
    return false;
}

} // namespace

bool needsProbe(const QString &extension, bool saveSpace)
{
    const QString ext = extension.toLower();
    if (isOneOf(ext, {"m4a", "m4b", "ogg", "oga", "wma"}))
        return true;
    return saveSpace && ext == QLatin1String("wv");
}

ConvertReason convertReason(const QString &extension, const Probe &probe, bool saveSpace)
{
    const QString ext = extension.toLower();
    if (!isRead(ext, probe))
        return ConvertReason::NotRead;
    if (saveSpace && isLossless(ext, probe))
        return ConvertReason::SaveSpace;
    return ConvertReason::None;
}

QString ipodName(const QString &path)
{
    const qsizetype slash = path.lastIndexOf(QLatin1Char('/'));
    qsizetype dot = path.lastIndexOf(QLatin1Char('.'));
    if (dot <= slash)
        dot = path.size();
    return path.left(dot) + QStringLiteral(".mp3");
}

QSet<QString> convertClashes(const QList<NamedFile> &files)
{
    QSet<QString> taken;
    QStringList converted;
    for (const NamedFile &file : files) {
        if (file.converted)
            converted.append(file.path);
        else
            taken.insert(file.path.toCaseFolded());
    }
    std::sort(converted.begin(), converted.end(),
              [](const QString &a, const QString &b) { return comparePaths(a, b) < 0; });

    QSet<QString> skipped;
    for (const QString &path : std::as_const(converted)) {
        const QString name = ipodName(path).toCaseFolded();
        if (taken.contains(name))
            skipped.insert(path);
        else
            taken.insert(name);
    }
    return skipped;
}

QStringList ffmpegArguments(const QString &source, const QString &output, int sampleRate,
                            int channels)
{
    const auto words = [](const char *text) {
        return QString::fromLatin1(text).split(QLatin1Char(' '));
    };
    QStringList arguments = words("-nostdin -hide_banner -loglevel error -y -i");
    arguments << source;
    arguments << words("-map 0:a:0 -map_metadata -1 -map_chapters -1 -vn -sn -dn "
                       "-c:a libmp3lame -q:a 2");
    // MP3 stops at 48 000 Hz.
    if (sampleRate > 48000)
        arguments << QStringLiteral("-ar")
                  << QString::number(sampleRate % 48000 == 0 ? 48000 : 44100);
    if (channels > 2)
        arguments << words("-ac 2");
    arguments << words("-id3v2_version 0 -write_xing 1 -f mp3") << output;
    return arguments;
}

qint64 estimateSize(qint64 durationMs, qint64 originalSize)
{
    if (durationMs <= 0)
        return originalSize;
    // kbit/s times ms gives bits.
    return durationMs * kConvertEstimateKbps / 8 + kConvertEstimateExtra;
}

QString installCommand(HostSystem system, const QString &osRelease)
{
    if (system == HostSystem::MacOs)
        return QStringLiteral("brew install ffmpeg");
    if (system == HostSystem::Windows)
        return QStringLiteral("winget install --id Gyan.FFmpeg");

    QString id;
    QString like;
    const QStringList lines = osRelease.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        const qsizetype equals = line.indexOf(QLatin1Char('='));
        if (equals <= 0)
            continue;
        const QString key = line.left(equals).trimmed();
        QString value = line.mid(equals + 1).trimmed();
        value.remove(QLatin1Char('"'));
        value.remove(QLatin1Char('\''));
        if (key == QLatin1String("ID"))
            id = value;
        else if (key == QLatin1String("ID_LIKE"))
            like = value;
    }
    QStringList names{id};
    names << like.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (const QString &name : std::as_const(names)) {
        const QString n = name.toLower();
        if (n == QLatin1String("fedora"))
            return QStringLiteral("sudo dnf install ffmpeg-free");
        if (n == QLatin1String("debian") || n == QLatin1String("ubuntu"))
            return QStringLiteral("sudo apt install ffmpeg");
        if (n == QLatin1String("arch"))
            return QStringLiteral("sudo pacman -S ffmpeg");
    }
    return {};
}

} // namespace tacetos::sync
