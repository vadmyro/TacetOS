// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "m3u.h"

#include "playlistconstants.h"

#include <QStringDecoder>

namespace tacetos::playlists {

namespace {

constexpr char kByteOrderMark[] = "\xEF\xBB\xBF";

// The characters of Windows-1252 from 0x80 to 0x9F; the rest of the page is Latin-1. The
// five bytes the page leaves free keep their own value.
constexpr char16_t kWindows1252High[32] = {
    0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
    0x2039, 0x0152, 0x008D, 0x017D, 0x008F, 0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
    0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178};

QString fromWindows1252(const QByteArray &bytes)
{
    QString text(bytes.size(), Qt::Uninitialized);
    for (qsizetype i = 0; i < bytes.size(); ++i) {
        const auto byte = static_cast<unsigned char>(bytes.at(i));
        text[i] = QChar(byte >= 0x80 && byte < 0xA0 ? kWindows1252High[byte - 0x80]
                                                    : static_cast<char16_t>(byte));
    }
    return text;
}

// Section 3.1 point 1.
QString decode(const QByteArray &bytes)
{
    if (bytes.startsWith(kByteOrderMark))
        return QString::fromUtf8(bytes.sliced(3));
    QStringDecoder utf8(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString text = utf8.decode(bytes);
    return utf8.hasError() ? fromWindows1252(bytes) : text;
}

// The path of `track`, from the root, as seen from the folder of parts `from`.
QString relativePath(const QStringList &from, const QString &track)
{
    const QStringList to = track.split(u'/', Qt::SkipEmptyParts);
    qsizetype common = 0;
    while (common < from.size() && common + 1 < to.size() && from.at(common) == to.at(common))
        ++common;
    QStringList parts(from.size() - common, QStringLiteral(".."));
    parts += to.mid(common);
    return parts.join(u'/');
}

QByteArray joinLines(const QStringList &lines)
{
    QByteArray bytes;
    for (const QString &line : lines) {
        bytes += line.toUtf8();
        bytes += '\n';
    }
    return bytes;
}

} // namespace

QStringList PlaylistFile::entries() const
{
    QStringList result;
    for (const PlaylistLine &line : lines) {
        if (!line.comment)
            result.append(line.text);
    }
    return result;
}

QStringList PlaylistFile::comments() const
{
    QStringList result;
    for (const PlaylistLine &line : lines) {
        if (line.comment)
            result.append(line.text);
    }
    return result;
}

PlaylistFile readPlaylistFile(const QByteArray &bytes)
{
    const QString text = decode(bytes);
    PlaylistFile file;
    qsizetype start = 0;
    // One step past the end, so that a last line without a line end is read too. The
    // empty line between `\r` and `\n` is skipped like any other.
    for (qsizetype i = 0; i <= text.size(); ++i) {
        if (i < text.size() && text.at(i) != u'\n' && text.at(i) != u'\r')
            continue;
        qsizetype end = i;
        while (end > start && (text.at(end - 1) == u' ' || text.at(end - 1) == u'\t'))
            --end;
        if (end > start)
            file.lines.append({text.at(start) == u'#', text.mid(start, end - start)});
        start = i + 1;
    }
    return file;
}

QByteArray writeLibraryPlaylist(const QList<LibraryEntry> &entries, const QString &playlistFolder)
{
    const QStringList from = playlistFolder.split(u'/', Qt::SkipEmptyParts);
    QStringList lines{kPlaylistHeader};
    for (const LibraryEntry &entry : entries)
        lines.append(entry.track.isEmpty() ? entry.text : relativePath(from, entry.track));
    return joinLines(lines);
}

QByteArray writeIpodPlaylist(const QStringList &paths)
{
    QStringList lines{kPlaylistHeader, kPlaylistMark};
    for (const QString &path : paths)
        lines.append(path.startsWith(u'/') ? path : u'/' + path);
    return joinLines(lines);
}

bool hasAppMark(const QByteArray &head)
{
    const QByteArray mark(kPlaylistMark.data(), kPlaylistMark.size());
    qsizetype start = 0;
    for (int line = 0; line < 2; ++line) {
        const qsizetype end = head.indexOf('\n', start);
        QByteArray text = head.mid(start, end < 0 ? -1 : end - start);
        if (text.endsWith('\r'))
            text.chop(1);
        if (text == mark)
            return true;
        if (end < 0)
            break;
        start = end + 1;
    }
    return false;
}

} // namespace tacetos::playlists
