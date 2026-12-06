// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "dbtracks.h"

#include <QStringList>
#include <limits>

namespace tacetos::musicdb {

namespace {

// Section 7.1: an empty text, or `<Untagged>` in any letter case, is empty.
bool isEmptyText(const QString &text)
{
    return text.isEmpty() || text.compare(DB_UNTAGGED, Qt::CaseInsensitive) == 0;
}

// The text as stored: `<Untagged>` when empty, cut to length.
QByteArray storedText(const QString &text)
{
    if (isEmptyText(text))
        return QByteArray(DB_UNTAGGED.data(), DB_UNTAGGED.size());
    return cutText(text.toUtf8());
}

// Section 7.3: the formats whose year the firmware reads from a tag that can say less than 1900.
bool yearBelow1900IsZero(const QString &format)
{
    static const QStringList formats = {QStringLiteral("flac"), QStringLiteral("ogg"),
                                        QStringLiteral("oga"),  QStringLiteral("opus"),
                                        QStringLiteral("ape"),  QStringLiteral("wv"),
                                        QStringLiteral("mpc")};
    return formats.contains(format);
}

qint32 clampTo32(qint64 value)
{
    const qint64 high = std::numeric_limits<qint32>::max();
    const qint64 low = std::numeric_limits<qint32>::min();
    return static_cast<qint32>(qBound(low, value, high));
}

} // namespace

qint32 leadingNumber(const QString &text)
{
    int i = 0;
    while (i < text.size() && (text[i] == QLatin1Char(' ') || text[i] == QLatin1Char('\t')))
        ++i;
    bool negative = false;
    if (i < text.size() && (text[i] == QLatin1Char('+') || text[i] == QLatin1Char('-'))) {
        negative = text[i] == QLatin1Char('-');
        ++i;
    }
    qint64 value = 0;
    while (i < text.size() && text[i] >= QLatin1Char('0') && text[i] <= QLatin1Char('9')) {
        if (value < (qint64(1) << 40))
            value = value * 10 + (text[i].unicode() - '0');
        ++i;
    }
    return clampTo32(negative ? -value : value);
}

QByteArray cutText(const QByteArray &utf8)
{
    if (utf8.size() <= DB_TEXT_MAX_BYTES)
        return utf8;
    int end = DB_TEXT_MAX_BYTES;
    // A continuation byte (10xxxxxx) at `end` means the character started before it.
    while (end > 0 && (static_cast<uchar>(utf8[end]) & 0xC0) == 0x80)
        --end;
    return utf8.left(end);
}

qint32 fatTime(const QDateTime &modified, const QTimeZone &zone)
{
    const QDateTime local = modified.toTimeZone(zone);
    QTime time = local.time();
    time.setHMS(time.hour(), time.minute(), time.second() & ~1);
    return clampTo32(QDateTime(local.date(), time, QTimeZone::UTC).toSecsSinceEpoch());
}

std::optional<DbTrack> dbTrackFrom(const library::TrackInfo &info, const QString &relativePath,
                                   const QString &volumePrefix, const QString &format, qint64 size,
                                   const QDateTime &modified, const QTimeZone &zone)
{
    QString path = volumePrefix + QLatin1Char('/') + relativePath;
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    const QByteArray pathBytes = path.toUtf8();
    if (pathBytes.size() > DB_TEXT_MAX_BYTES)
        return std::nullopt;

    DbTrack t;
    t.texts[FieldFileName] = pathBytes;
    t.texts[FieldTitle] = storedText(info.title);
    t.texts[FieldArtist] = storedText(info.artist);
    t.texts[FieldAlbum] = storedText(info.album);
    t.texts[FieldGenre] = storedText(info.genre);
    t.texts[FieldComposer] = storedText(info.composer);
    t.texts[FieldAlbumArtist] = storedText(info.albumArtist);
    t.texts[FieldComment] = storedText(QString());

    const QString grouping = info.grouping.join(QStringLiteral("; "));
    t.texts[FieldGrouping] = !isEmptyText(grouping) ? storedText(grouping) : storedText(info.title);
    t.texts[FieldCanonicalArtist] =
        !isEmptyText(info.artist) ? storedText(info.artist) : storedText(info.albumArtist);

    qint32 year = info.year;
    if (year < 1900 && yearBelow1900IsZero(format))
        year = 0;
    t.numbers[FieldYear] = year;
    t.numbers[FieldDisc] = leadingNumber(info.disc);
    const qint32 track = leadingNumber(info.track);
    t.numbers[FieldTrack] = track <= 0 ? -1 : track;
    t.numbers[FieldLength] = clampTo32(info.durationMs);
    if (format == QLatin1String("flac")) {
        t.numbers[FieldBitrate] = info.durationMs > 0 ? clampTo32(size * 8 / info.durationMs) : 0;
    } else {
        t.numbers[FieldBitrate] = info.bitrateKbps;
    }
    t.numbers[FieldModified] = fatTime(modified, zone);
    return t;
}

} // namespace tacetos::musicdb
