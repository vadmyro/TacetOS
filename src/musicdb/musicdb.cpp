// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "musicdb.h"

#include <algorithm>
#include <cstring>
#include <numeric>

namespace tacetos::musicdb {

namespace {

const QByteArray kUntagged = QByteArray(DB_UNTAGGED.data(), DB_UNTAGGED.size());

bool isTextField(int field)
{
    switch (field) {
    case FieldArtist:
    case FieldAlbum:
    case FieldGenre:
    case FieldTitle:
    case FieldFileName:
    case FieldComposer:
    case FieldComment:
    case FieldAlbumArtist:
    case FieldGrouping:
    case FieldCanonicalArtist:
        return true;
    default:
        return false;
    }
}

const int kTextFields[] = {FieldArtist,   FieldAlbum,          FieldGenre,   FieldTitle,
                           FieldFileName, FieldComposer,       FieldComment, FieldAlbumArtist,
                           FieldGrouping, FieldCanonicalArtist};

void put32(QByteArray &out, qint32 value)
{
    const quint32 v = static_cast<quint32>(value);
    out.append(static_cast<char>(v & 0xFF));
    out.append(static_cast<char>((v >> 8) & 0xFF));
    out.append(static_cast<char>((v >> 16) & 0xFF));
    out.append(static_cast<char>((v >> 24) & 0xFF));
}

void set32(QByteArray &out, int offset, qint32 value)
{
    QByteArray four;
    put32(four, value);
    out.replace(offset, 4, four);
}

QByteArray shown(const QByteArray &text)
{
    return text.isEmpty() ? kUntagged : text;
}

char lowerAscii(char c)
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

// Section 4.2: one entry. `padded` false for the file-name file (section 5).
void putEntry(QByteArray &out, const QByteArray &text, qint32 trackIndex, bool padded)
{
    const int withZero = text.size() + 1;
    const int length = padded ? (withZero + 7) / 8 * 8 : withZero;
    put32(out, length);
    put32(out, trackIndex);
    out.append(text);
    out.append(QByteArray(length - text.size(), '\0'));
    if (padded)
        std::fill(out.end() - (length - withZero), out.end(), 'X');
}

QByteArray textHeader(int entries)
{
    QByteArray out;
    put32(out, DB_MAGIC);
    put32(out, 0);
    put32(out, entries);
    return out;
}

void closeTextFile(QByteArray &out)
{
    set32(out, 4, static_cast<qint32>(out.size() - DB_TEXT_HEADER_BYTES));
}

// Sections 4 and 5: the file of one text field. `positions` receives, for each track, the
// position of its entry.
QByteArray buildTextFile(const QVector<DbTrack> &tracks, int field, QVector<qint32> &positions)
{
    const int n = tracks.size();
    positions.fill(0, n);
    QByteArray out;

    if (field == FieldFileName) {
        int count = 0;
        out = textHeader(0);
        for (int i = 0; i < n; ++i) {
            positions[i] = out.size();
            putEntry(out, tracks[i].texts[field], i, false);
            ++count;
        }
        set32(out, 8, count);
        closeTextFile(out);
        return out;
    }

    QVector<int> order(n);
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        return compareDbTexts(shown(tracks[a].texts[field]), shown(tracks[b].texts[field])) < 0;
    });

    const bool merged = field != FieldTitle;
    int count = 0;
    out = textHeader(0);
    int groupFirst = -1;
    for (int k = 0; k < n; ++k) {
        const int i = order[k];
        if (merged && groupFirst >= 0 &&
            compareDbTexts(shown(tracks[groupFirst].texts[field]), shown(tracks[i].texts[field])) ==
                0) {
            positions[i] = positions[groupFirst];
            continue;
        }
        groupFirst = i;
        positions[i] = out.size();
        putEntry(out, shown(tracks[i].texts[field]), merged ? -1 : i, true);
        ++count;
    }
    set32(out, 8, count);
    closeTextFile(out);
    return out;
}

// Reading ------------------------------------------------------------------------------

// Holds its own copy of the bytes (shared, not copied): `files[name]` on a const map
// gives a temporary, so a pointer to it would not outlive the call that opens the reader.
struct Reader
{
    QByteArray data;
    bool swap = false;

    qint32 at(int offset) const
    {
        const uchar *p = reinterpret_cast<const uchar *>(data.constData()) + offset;
        quint32 v;
        if (swap)
            v = (quint32(p[0]) << 24) | (quint32(p[1]) << 16) | (quint32(p[2]) << 8) | p[3];
        else
            v = (quint32(p[3]) << 24) | (quint32(p[2]) << 16) | (quint32(p[1]) << 8) | p[0];
        return static_cast<qint32>(v);
    }
    int size() const { return static_cast<int>(data.size()); }
};

// Section 3.1: the magic number tells the byte order.
bool openReader(const QByteArray &data, Reader &reader)
{
    reader.data = data;
    reader.swap = false;
    if (data.size() < 4)
        return false;
    if (reader.at(0) == DB_MAGIC)
        return true;
    reader.swap = true;
    if (reader.at(0) == DB_MAGIC)
        return true;
    return false;
}

// The entry at `position` of a text file: its text, or false when it does not fit.
bool readEntry(const Reader &file, qint64 position, qint32 *trackIndex, QByteArray *text)
{
    if (position < DB_TEXT_HEADER_BYTES || position + 8 > file.size())
        return false;
    const int p = static_cast<int>(position);
    const qint32 length = file.at(p);
    if (length < 1 || static_cast<qint64>(p) + 8 + length > file.size())
        return false;
    const char *start = file.data.constData() + p + 8;
    const void *zero = std::memchr(start, 0, static_cast<size_t>(length));
    if (!zero)
        return false;
    if (trackIndex)
        *trackIndex = file.at(p + 4);
    if (text)
        *text = QByteArray(start, static_cast<int>(static_cast<const char *>(zero) - start));
    return true;
}

ReadResult failure(const char *reason)
{
    ReadResult r;
    r.reason = QLatin1String(reason);
    return r;
}

} // namespace

bool DbTrack::operator==(const DbTrack &other) const
{
    for (int f = 0; f < DB_FIELD_COUNT; ++f) {
        if (texts[f] != other.texts[f] || numbers[f] != other.numbers[f])
            return false;
    }
    return flags == other.flags;
}

int compareDbTexts(const QByteArray &a, const QByteArray &b)
{
    const bool aUntagged = a == kUntagged;
    const bool bUntagged = b == kUntagged;
    if (aUntagged || bUntagged)
        return aUntagged == bUntagged ? 0 : (aUntagged ? -1 : 1);
    const int common = static_cast<int>(std::min(a.size(), b.size()));
    for (int i = 0; i < common; ++i) {
        const uchar x = static_cast<uchar>(lowerAscii(a[i]));
        const uchar y = static_cast<uchar>(lowerAscii(b[i]));
        if (x != y)
            return x < y ? -1 : 1;
    }
    if (a.size() == b.size())
        return 0;
    return a.size() < b.size() ? -1 : 1;
}

DbFiles buildDatabase(const QVector<DbTrack> &tracks, const DbHeader &header)
{
    const int n = tracks.size();
    DbFiles files;
    QVector<QVector<qint32>> positions(DB_FIELD_COUNT);
    qint64 dataSize = DB_MASTER_HEADER_BYTES + static_cast<qint64>(DB_MASTER_ENTRY_BYTES) * n;

    for (int field : kTextFields) {
        const QByteArray file = buildTextFile(tracks, field, positions[field]);
        if (field != FieldFileName)
            dataSize += file.size() - DB_TEXT_HEADER_BYTES;
        files.insert(dbTextFileName(field), file);
    }

    QByteArray master;
    put32(master, DB_MAGIC);
    put32(master, static_cast<qint32>(dataSize));
    put32(master, n);
    put32(master, header.serial);
    put32(master, header.commitId);
    put32(master, 0);
    for (int i = 0; i < n; ++i) {
        for (int f = 0; f < DB_FIELD_COUNT; ++f)
            put32(master, isTextField(f) ? positions[f][i] : tracks[i].numbers[f]);
        put32(master, tracks[i].flags);
    }
    files.insert(DB_MASTER_FILE, master);
    return files;
}

ReadResult readDatabase(const DbFiles &files)
{
    const QString nameFile = dbTextFileName(FieldFileName);
    if (!files.contains(DB_MASTER_FILE) || !files.contains(nameFile))
        return failure("missing");

    Reader master;
    Reader names;
    if (!openReader(files[DB_MASTER_FILE], master) || !openReader(files[nameFile], names))
        return failure("bad-magic");
    if (master.size() < DB_MASTER_HEADER_BYTES)
        return failure("too-short");
    if (master.at(20) != 0)
        return failure("dirty");
    const qint32 count = master.at(8);
    if (count < 0 ||
        static_cast<qint64>(master.size()) <
            DB_MASTER_HEADER_BYTES + static_cast<qint64>(DB_MASTER_ENTRY_BYTES) * count)
        return failure("too-short");

    QMap<int, Reader> textFiles;
    for (int field : kTextFields) {
        if (field == FieldFileName)
            continue;
        const auto it = files.constFind(dbTextFileName(field));
        if (it == files.constEnd())
            continue;
        Reader r;
        if (!openReader(*it, r))
            return failure("bad-magic");
        textFiles.insert(field, r);
    }
    textFiles.insert(FieldFileName, names);

    ReadResult result;
    result.database.header.serial = master.at(12);
    result.database.header.commitId = master.at(16);
    result.database.tracks.resize(count);
    for (qint32 i = 0; i < count; ++i) {
        const int base = DB_MASTER_HEADER_BYTES + DB_MASTER_ENTRY_BYTES * i;
        DbTrack &track = result.database.tracks[i];
        for (int f = 0; f < DB_FIELD_COUNT; ++f) {
            const qint32 value = master.at(base + 4 * f);
            if (!isTextField(f)) {
                track.numbers[f] = value;
                continue;
            }
            const auto it = textFiles.constFind(f);
            if (it == textFiles.constEnd()) {
                // Only the texts the matching reads are required (section 9.1).
                if (f == FieldArtist || f == FieldAlbum || f == FieldTitle)
                    return failure("bad-position");
                continue;
            }
            qint32 owner = -1;
            if (!readEntry(*it, static_cast<quint32>(value), &owner, &track.texts[f]))
                return failure("bad-position");
            if (f == FieldFileName && owner != i)
                return failure("bad-position");
        }
        track.flags = master.at(base + 92);
    }
    result.ok = true;
    return result;
}

} // namespace tacetos::musicdb
