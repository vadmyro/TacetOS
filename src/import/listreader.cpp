// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "listreader.h"

#include "importconstants.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>

namespace tacetos::import {

namespace {

// Section 12.4: the names of the columns of Exportify in its 15 languages, in lower case.
const QSet<QString> &exportifyTitles()
{
    static const QSet<QString> names = {
        QStringLiteral("track name"),
        QStringLiteral("nom du titre"),
        QStringLiteral("track-name"),
        QStringLiteral("nombre de la canción"),
        QStringLiteral("nome della traccia"),
        QStringLiteral("nome da faixa"),
        QStringLiteral("nummernaam"),
        QStringLiteral("låtens namn"),
        QStringLiteral("parça adı"),
        QStringLiteral("όνομα κομματιού"),
        QStringLiteral("اسم الأغنية"),
        QStringLiteral("トラック名"),
        QStringLiteral("曲目名称"),
        QStringLiteral("曲目名稱"),
        QStringLiteral("歌名"),
    };
    return names;
}

const QSet<QString> &exportifyArtists()
{
    static const QSet<QString> names = {
        QStringLiteral("artist name(s)"),
        QStringLiteral("artist name"), // older exports
        QStringLiteral("nom(s) de l'artiste"),
        QStringLiteral("künstlername(n)"),
        QStringLiteral("nombre(s) del artista"),
        QStringLiteral("nome dell'artista"),
        QStringLiteral("nome(s) do artista"),
        QStringLiteral("naam van artiest"),
        QStringLiteral("artistens namn"),
        QStringLiteral("sanatçı adı"),
        QStringLiteral("όνομα/τα καλλιτέχνη"),
        QStringLiteral("أسماء الفنانين"),
        QStringLiteral("アーティスト名"),
        QStringLiteral("艺人名称"),
        QStringLiteral("藝人名稱"),
        QStringLiteral("artist 名"),
    };
    return names;
}

const QSet<QString> &exportifyAlbums()
{
    static const QSet<QString> names = {
        QStringLiteral("album name"),      QStringLiteral("nom de l'album"),
        QStringLiteral("album-name"),      QStringLiteral("nombre del álbum"),
        QStringLiteral("nome dell'album"), QStringLiteral("nome do álbum"),
        QStringLiteral("naam van album"),  QStringLiteral("albumets namn"),
        QStringLiteral("albüm adı"),       QStringLiteral("όνομα άλμπουμ"),
        QStringLiteral("اسم الألبوم"),     QStringLiteral("アルバム名"),
        QStringLiteral("专辑名称"),        QStringLiteral("專輯名稱"),
        QStringLiteral("專輯名"),
    };
    return names;
}

const QSet<QString> &exportifyDurations()
{
    static const QSet<QString> names = {
        QStringLiteral("track duration (ms)"),
        QStringLiteral("durée du titre (ms)"),
        QStringLiteral("track-dauer (ms)"),
        QStringLiteral("duración de la canción (ms)"),
        QStringLiteral("durata della traccia (ms)"),
        QStringLiteral("duração da faixa (ms)"),
        QStringLiteral("nummerduur (ms)"),
        QStringLiteral("låtlängd (ms)"),
        QStringLiteral("parça süresi (ms)"),
        QStringLiteral("διάρκεια κομματιού (ms)"),
        QStringLiteral("مدة الأغنية (بالمللي ثانية)"),
        QStringLiteral("トラックの長さ（ミリ秒）"),
        QStringLiteral("曲目时长（毫秒）"),
        QStringLiteral("曲目長度（毫秒）"),
        QStringLiteral("曲目時長（毫秒）"),
    };
    return names;
}

// Section 12.5.
const QSet<QString> &otherTitles()
{
    static const QSet<QString> names = {
        QStringLiteral("title"),       QStringLiteral("track"), QStringLiteral("track name"),
        QStringLiteral("track title"), QStringLiteral("song"),  QStringLiteral("name"),
        QStringLiteral("titre"),
    };
    return names;
}

const QSet<QString> &otherArtists()
{
    static const QSet<QString> names = {
        QStringLiteral("artist"),       QStringLiteral("artists"),
        QStringLiteral("artist name"),  QStringLiteral("artist name(s)"),
        QStringLiteral("artist names"), QStringLiteral("artiste"),
        QStringLiteral("artistes"),
    };
    return names;
}

const QSet<QString> &otherAlbums()
{
    static const QSet<QString> names = {
        QStringLiteral("album"),
        QStringLiteral("album name"),
        QStringLiteral("album title"),
    };
    return names;
}

const QSet<QString> &otherDurations()
{
    static const QSet<QString> names = {
        QStringLiteral("duration (ms)"),
        QStringLiteral("duration_ms"),
    };
    return names;
}

const QSet<QString> &otherPlaylists()
{
    static const QSet<QString> names = {
        QStringLiteral("playlist"),
        QStringLiteral("playlist name"),
    };
    return names;
}

// Section 12.3: rows of cells. Empty lines are skipped (they do not count for `maxRows`).
// Stops after `maxRows` rows when it is not negative.
QList<QStringList> parseCsv(const QString &text, QChar separator, int maxRows = -1)
{
    QList<QStringList> rows;
    QStringList row;
    QString cell;
    bool inQuotes = false;
    bool quoted = false;
    bool any = false; // something was read on this line

    const auto endCell = [&] {
        row.append(cell);
        cell.clear();
        quoted = false;
    };
    const auto endRow = [&] {
        if (any) {
            endCell();
            const bool empty = row.size() == 1 && row.first().isEmpty();
            if (!empty)
                rows.append(row);
        }
        row.clear();
        cell.clear();
        quoted = false;
        any = false;
    };

    const qsizetype size = text.size();
    for (qsizetype i = 0; i < size; ++i) {
        const QChar c = text.at(i);
        if (inQuotes) {
            if (c == u'"') {
                if (i + 1 < size && text.at(i + 1) == u'"') {
                    cell += u'"';
                    ++i;
                } else {
                    inQuotes = false;
                }
            } else {
                cell += c;
            }
            continue;
        }
        if (c == u'"' && cell.isEmpty() && !quoted) {
            inQuotes = true;
            quoted = true;
            any = true;
        } else if (c == separator) {
            any = true;
            endCell();
        } else if (c == u'\n' || c == u'\r') {
            if (c == u'\r' && i + 1 < size && text.at(i + 1) == u'\n')
                ++i;
            endRow();
            if (maxRows >= 0 && rows.size() >= maxRows)
                return rows;
        } else {
            cell += c;
            any = true;
        }
    }
    endRow();
    return rows;
}

struct Columns
{
    int title = -1;
    int artist = -1;
    int album = -1;
    int duration = -1;
    int playlist = -1;
    bool exportify = false;

    bool usable() const { return title >= 0 && artist >= 0; }
};

Columns findColumns(const QStringList &header)
{
    Columns columns;
    QString titleName;
    QString artistName;
    for (qsizetype i = 0; i < header.size(); ++i) {
        const QString name = header.at(i).trimmed().toLower();
        if (columns.title < 0 &&
            (exportifyTitles().contains(name) || otherTitles().contains(name))) {
            columns.title = int(i);
            titleName = name;
        } else if (columns.artist < 0 &&
                   (exportifyArtists().contains(name) || otherArtists().contains(name))) {
            columns.artist = int(i);
            artistName = name;
        } else if (columns.album < 0 &&
                   (exportifyAlbums().contains(name) || otherAlbums().contains(name))) {
            columns.album = int(i);
        } else if (columns.duration < 0 &&
                   (exportifyDurations().contains(name) || otherDurations().contains(name))) {
            columns.duration = int(i);
        } else if (columns.playlist < 0 && otherPlaylists().contains(name)) {
            columns.playlist = int(i);
        }
    }
    columns.exportify = columns.usable() && exportifyTitles().contains(titleName) &&
                        exportifyArtists().contains(artistName);
    return columns;
}

QString cellAt(const QStringList &row, int index)
{
    return index >= 0 && index < row.size() ? row.at(index) : QString();
}

qint64 parseDuration(const QString &text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 15)
        return 0;
    for (const QChar c : trimmed) {
        if (c < u'0' || c > u'9')
            return 0;
    }
    return trimmed.toLongLong();
}

QString baseName(const QString &fileName)
{
    const QString base = QFileInfo(fileName).completeBaseName();
    return base.isEmpty() ? fileName : base;
}

// Section 12.2 point 1 and 12.3 to 12.6. `separator` gave a usable header in `rows`.
ListReadResult readTable(const QList<QStringList> &rows, const Columns &columns, QChar separator,
                         const QString &fileName)
{
    ListReadResult result;
    const QString base = baseName(fileName);
    const ListKind kind = separator == u'\t'  ? ListKind::Tsv
                          : columns.exportify ? ListKind::Exportify
                                              : ListKind::Csv;
    QList<ParsedList> lists;
    QHash<QString, int> byValue;
    int total = 0;

    for (qsizetype r = 1; r < rows.size(); ++r) {
        const QStringList &row = rows.at(r);
        ListEntry entry;
        entry.title = cellAt(row, columns.title).trimmed();
        if (entry.title.isEmpty())
            continue;
        if (total >= kListMaxEntries) {
            result.truncated = true;
            break;
        }
        const QString artists = cellAt(row, columns.artist);
        if (columns.exportify) {
            entry.artists = splitExportifyArtists(artists);
        } else if (!artists.trimmed().isEmpty()) {
            entry.artists = {artists.trimmed()};
        }
        entry.album = cellAt(row, columns.album).trimmed();
        entry.durationMs = parseDuration(cellAt(row, columns.duration));

        const QString value = cellAt(row, columns.playlist).trimmed();
        const QString name = value.isEmpty() ? base : value;
        const QString key = value.isEmpty() ? QString() : QLatin1Char('v') + value;
        int index = byValue.value(key, -1);
        if (index < 0) {
            index = int(lists.size());
            byValue.insert(key, index);
            ParsedList list;
            list.name = name;
            list.source = fileName;
            list.kind = kind;
            lists.append(list);
        }
        lists[index].entries.append(entry);
        ++total;
    }
    result.lists = lists;
    return result;
}

// Section 12.7.
ListReadResult readText(const QString &text, const QString &fileName)
{
    ListReadResult result;
    ParsedList list;
    list.name = baseName(fileName);
    list.source = fileName;
    list.kind = ListKind::Text;

    static const QRegularExpression numbered(QStringLiteral("^\\d+[.)]\\s+"));
    const QStringList lines = text.split(QRegularExpression(QStringLiteral("\r\n|\r|\n")));
    for (const QString &raw : lines) {
        QString line = raw.trimmed();
        if (line.isEmpty() || line.startsWith(u'#'))
            continue;
        const QRegularExpressionMatch number = numbered.match(line);
        if (number.hasMatch())
            line = line.mid(number.capturedLength()).trimmed();

        qsizetype cut = line.indexOf(QLatin1String(" - "));
        qsizetype width = 3;
        if (cut < 0) {
            const QRegularExpressionMatch dash =
                QRegularExpression(QStringLiteral(" [\u2013\u2014] ")).match(line);
            if (dash.hasMatch()) {
                cut = dash.capturedStart();
                width = dash.capturedLength();
            }
        }
        ListEntry entry;
        if (cut < 0) {
            entry.title = line;
        } else {
            const QString artist = line.left(cut).trimmed();
            entry.title = line.mid(cut + width).trimmed();
            if (!artist.isEmpty())
                entry.artists = {artist};
        }
        if (entry.title.isEmpty())
            continue;
        if (list.entries.size() >= kListMaxEntries) {
            result.truncated = true;
            break;
        }
        list.entries.append(entry);
    }
    if (!list.entries.isEmpty())
        result.lists.append(list);
    return result;
}

// The 27 code points of 0x80 to 0x9F as Windows-1252 maps them, the 5 holes kept as they are.
QString decodeWindows1252(const QByteArray &bytes)
{
    static const char16_t high[32] = {
        0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
        0x2039, 0x0152, 0x008D, 0x017D, 0x008F, 0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
        0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
    };
    QString out;
    out.reserve(bytes.size());
    for (const char b : bytes) {
        const uchar c = uchar(b);
        out += (c >= 0x80 && c <= 0x9F) ? QChar(high[c - 0x80]) : QChar(c);
    }
    return out;
}

} // namespace

QString listKindName(ListKind kind)
{
    switch (kind) {
    case ListKind::Exportify:
        return QStringLiteral("exportify");
    case ListKind::Csv:
        return QStringLiteral("csv");
    case ListKind::Tsv:
        return QStringLiteral("tsv");
    case ListKind::Text:
        break;
    }
    return QStringLiteral("text");
}

ListKind listKindFromName(const QString &name, bool *ok)
{
    if (ok)
        *ok = true;
    if (name == QLatin1String("exportify"))
        return ListKind::Exportify;
    if (name == QLatin1String("csv"))
        return ListKind::Csv;
    if (name == QLatin1String("tsv"))
        return ListKind::Tsv;
    if (name == QLatin1String("text"))
        return ListKind::Text;
    if (ok)
        *ok = false;
    return ListKind::Text;
}

QString listRefusalText(const QString &refusal, const QString &fileName)
{
    if (refusal == QLatin1String("too-big"))
        return QCoreApplication::translate("ListReader", "%1 is too big to be a list.")
            .arg(fileName);
    if (refusal == QLatin1String("unknown-columns"))
        return QCoreApplication::translate(
                   "ListReader", "TacetOS cannot find the title and artist columns in %1.")
            .arg(fileName);
    if (refusal == QLatin1String("no-tracks"))
        return QCoreApplication::translate("ListReader", "No track found in %1.").arg(fileName);
    return QCoreApplication::translate("ListReader", "%1 cannot be read.").arg(fileName);
}

QString listTruncatedText(int kept)
{
    return QCoreApplication::translate("ListReader", "Only the first %1 tracks were read.")
        .arg(kept);
}

QString decodeListBytes(const QByteArray &bytes)
{
    if (bytes.startsWith("\xEF\xBB\xBF"))
        return QString::fromUtf8(bytes.constData() + 3, bytes.size() - 3);
    if (bytes.startsWith("\xFF\xFE") || bytes.startsWith("\xFE\xFF")) {
        const bool little = bytes.startsWith("\xFF\xFE");
        QStringDecoder decoder(little ? QStringConverter::Utf16LE : QStringConverter::Utf16BE,
                               QStringConverter::Flag::Stateless |
                                   QStringConverter::Flag::ConvertInitialBom);
        return decoder.decode(bytes);
    }
    QStringDecoder utf8(QStringConverter::Utf8, QStringConverter::Flag::Stateless);
    const QString text = utf8.decode(bytes);
    if (!utf8.hasError())
        return text;
    return decodeWindows1252(bytes);
}

QStringList splitExportifyArtists(const QString &cell)
{
    QStringList names;
    QString current;
    const qsizetype size = cell.size();
    for (qsizetype i = 0; i < size; ++i) {
        const QChar c = cell.at(i);
        if (c == u'\\' && i + 1 < size && cell.at(i + 1) == u',') {
            current += u',';
            ++i;
        } else if (c == u',' && i + 1 < size && cell.at(i + 1) == u' ') {
            names.append(current.trimmed());
            current.clear();
            ++i; // the space
        } else {
            current += c;
        }
    }
    names.append(current.trimmed());
    names.removeAll(QString());
    return names;
}

ListReadResult readListBytes(const QByteArray &bytes, const QString &fileName)
{
    ListReadResult result;
    if (bytes.size() > kListMaxBytes) {
        result.refusal = QStringLiteral("too-big");
        return result;
    }
    QString text = decodeListBytes(bytes);
    if (text.startsWith(QChar(0xFEFF)))
        text.remove(0, 1);

    // 12.2 point 1: the first line that is not empty, with each separator in turn.
    const bool tsv =
        QFileInfo(fileName).suffix().compare(QLatin1String("tsv"), Qt::CaseInsensitive) == 0;
    const QList<QChar> separators =
        tsv ? QList<QChar>{u'\t', u',', u';'} : QList<QChar>{u',', u';', u'\t'};
    for (const QChar separator : separators) {
        const QList<QStringList> first = parseCsv(text, separator, 1);
        if (first.isEmpty())
            break;
        const Columns columns = findColumns(first.first());
        if (!columns.usable())
            continue;
        result = readTable(parseCsv(text, separator), columns, separator, fileName);
        QList<ParsedList> kept;
        for (const ParsedList &list : std::as_const(result.lists)) {
            if (!list.entries.isEmpty())
                kept.append(list);
        }
        result.lists = kept;
        if (result.lists.isEmpty())
            result.refusal = QStringLiteral("no-tracks");
        return result;
    }

    // A header with no title column (the albums export): not a text list either.
    for (const QChar separator : {u',', u';'}) {
        const QList<QStringList> first = parseCsv(text, separator, 1);
        if (!first.isEmpty() && first.first().size() >= 3) {
            result.refusal = QStringLiteral("unknown-columns");
            return result;
        }
    }

    result = readText(text, fileName);
    if (result.lists.isEmpty())
        result.refusal = QStringLiteral("no-tracks");
    return result;
}

ListReadResult readListFile(const QString &path)
{
    QFile file(path);
    ListReadResult result;
    if (file.size() > kListMaxBytes) {
        result.refusal = QStringLiteral("too-big");
        return result;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        result.refusal = QStringLiteral("unreadable");
        return result;
    }
    return readListBytes(file.readAll(), QFileInfo(path).fileName());
}

} // namespace tacetos::import
