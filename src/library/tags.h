// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QtGlobal>

// The tags of an audio file, read with TagLib (docs/specs/library.md section 4).

namespace tacetos::library {

// Section 4.1: what happened when the file was opened.
enum class ReadStatus {
    Ok,         // opened and valid, the tags may all be empty
    NoReader,   // `aac`: TagLib has no reader for raw AAC streams
    Unreadable, // TagLib could not open it, or says it is not valid
};

// Section 4.4: the kind of the embedded cover art.
enum class ArtKind {
    None,
    Jpeg,
    Png,
};

// The names kept in the cache (`status` and `art` columns).
QString statusName(ReadStatus status);
QString artName(ArtKind art);

// Section 4: one track, as read from its file. The text fields are the first line of the
// first value, cut to kTagValueMax characters, never trimmed. `track` and `disc` are the
// text as written (`3/12`): the rules work the numbers out.
struct TrackInfo
{
    ReadStatus status = ReadStatus::Unreadable;
    QString title;
    QString artist;
    QString albumArtist;
    QString album;
    QString track;
    QString disc;
    int year = 0;
    QString genre;
    QString composer;
    QStringList grouping;
    qint64 durationMs = 0;
    int bitrateKbps = 0;
    int sampleRate = 0;
    int channels = 0;
    ArtKind art = ArtKind::None;
    qint64 size = 0;     // bytes, 0 when the file does not exist
    qint64 modified = 0; // milliseconds since 1970 UTC, 0 when the file does not exist
};

// Section 4.4: the picture itself, when a screen asks for it. `kind` is None and `bytes`
// empty when there is no usable picture.
struct EmbeddedArt
{
    ArtKind kind = ArtKind::None;
    QByteArray bytes;
};

// Section 4: opens the file, reads it, never writes. Safe to call from any thread.
TrackInfo readTrack(const QString &absolutePath);

// Section 5.3: the same, with the TagLib class of `format` (an extension in lower case)
// instead of the one of the file name. The copy of a tag write has a name of its own.
TrackInfo readTrackAs(const QString &absolutePath, const QString &format);

// Section 4.4: the cover art of the file.
EmbeddedArt readEmbeddedArt(const QString &absolutePath);

// The bytes of the front cover of the file, or else of its first picture, whatever its
// kind (docs/specs/sync.md section 17.5). Empty without one.
QByteArray readEmbeddedPicture(const QString &absolutePath);

// Section 4.3: the categories of the raw values found in a file. Each value keeps its first
// line, is cut, split on `;` and trimmed; empty pieces go, and a piece that only differs by
// letter case from an earlier one is dropped.
QStringList groupingFromValues(const QStringList &values);

// Section 4.2 steps 2 and 3: the first line of the text, cut to kTagValueMax characters.
QString cleanTagText(const QString &text);

// Section 4.4: the kind of a picture, from its first bytes.
ArtKind artKindOf(const QByteArray &bytes);

} // namespace tacetos::library
