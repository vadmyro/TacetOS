// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "smart.h"

#include "jsonwrite.h"
#include "playlistconstants.h"
#include "rules.h"
#include "trackplace.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QSaveFile>
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <optional>

namespace tacetos::playlists {

using library::CachedTrack;
using library::jsonScalar;
using library::jsonValue;
using library::LibrarySettings;
using library::normalizeName;

namespace {

constexpr int kSmartFormat = 1;
constexpr qint64 kSmartDaysMax = 36500;
constexpr qint64 kMsPerDay = 24 * 60 * 60 * 1000;

// The names in the file, in the order of the enums.
const char *const kMatchNames[] = {"all", "any"};
const char *const kFieldNames[] = {"genre", "language", "category", "artist",
                                   "year",  "added",    "folder"};
const char *const kOpNames[] = {"is",           "is-not",           "has",   "has-not",
                                "contains",     "before",           "after", "between",
                                "in-last-days", "not-in-last-days", "in"};
const char *const kOrderNames[] = {"library",      "path",        "title",       "added-newest",
                                   "added-oldest", "year-newest", "year-oldest", "random"};

template <typename Enum, int N>
std::optional<Enum> fromName(const char *const (&names)[N], const QString &name)
{
    for (int i = 0; i < N; ++i)
        if (name == QLatin1String(names[i]))
            return static_cast<Enum>(i);
    return std::nullopt;
}

bool operatorOfField(SmartField field, SmartOp op)
{
    const auto among = [op](std::initializer_list<SmartOp> ops) {
        return std::find(ops.begin(), ops.end(), op) != ops.end();
    };
    switch (field) {
    case SmartField::Genre:
    case SmartField::Language:
        return among({SmartOp::Is, SmartOp::IsNot});
    case SmartField::Category:
        return among({SmartOp::Has, SmartOp::HasNot});
    case SmartField::Artist:
        return among({SmartOp::Is, SmartOp::IsNot, SmartOp::Contains});
    case SmartField::Year:
        return among({SmartOp::Is, SmartOp::Before, SmartOp::After, SmartOp::Between});
    case SmartField::Added:
        return among({SmartOp::InLastDays, SmartOp::NotInLastDays});
    case SmartField::Folder:
        return among({SmartOp::In});
    }
    return false;
}

std::optional<qint64> integer(const QJsonValue &value)
{
    if (!value.isDouble())
        return std::nullopt;
    const double number = value.toDouble();
    // 2^53: beyond, a double no longer holds every integer.
    if (number != std::floor(number) || std::abs(number) > 9007199254740992.0)
        return std::nullopt;
    return value.toInteger();
}

// Reads one rule into `rule`; the reason when it cannot be used, empty otherwise.
QString parseRule(const QJsonValue &entry, SmartRule &rule)
{
    const QString wrongType = QStringLiteral("wrong-type");
    if (!entry.isObject())
        return wrongType;
    QJsonObject object = entry.toObject();
    const QJsonValue fieldValue = object.take(QStringLiteral("field"));
    const QJsonValue opValue = object.take(QStringLiteral("op"));
    const QJsonValue value = object.take(QStringLiteral("value"));
    rule.unknown = object;
    if (!fieldValue.isString() || !opValue.isString())
        return wrongType;
    const auto field = fromName<SmartField>(kFieldNames, fieldValue.toString());
    if (!field)
        return QStringLiteral("unknown-field");
    const auto op = fromName<SmartOp>(kOpNames, opValue.toString());
    if (!op || !operatorOfField(*field, *op))
        return QStringLiteral("unknown-operator");
    rule.field = *field;
    rule.op = *op;

    if (rule.field == SmartField::Year) {
        if (rule.op == SmartOp::Between) {
            const QJsonArray both = value.toArray();
            if (both.size() != 2 || !integer(both.at(0)) || !integer(both.at(1)))
                return wrongType;
            rule.number = *integer(both.at(0));
            rule.numberTo = *integer(both.at(1));
            return {};
        }
        if (!integer(value))
            return wrongType;
        rule.number = *integer(value);
        return {};
    }
    if (rule.field == SmartField::Added) {
        const auto days = integer(value);
        if (!days || *days < 1 || *days > kSmartDaysMax)
            return wrongType;
        rule.number = *days;
        return {};
    }
    if (!value.isString())
        return wrongType;
    rule.text = value.toString();
    return {};
}

QByteArray unknownMembers(const QJsonObject &object, const QByteArray &separator, int indent)
{
    QByteArray out;
    for (auto it = object.constBegin(); it != object.constEnd(); ++it)
        out += separator + jsonScalar(it.key()) + ": " + jsonValue(it.value(), indent);
    return out;
}

QByteArray ruleLine(const SmartRule &rule)
{
    QByteArray value;
    if (rule.field == SmartField::Year && rule.op == SmartOp::Between)
        value =
            '[' + QByteArray::number(rule.number) + ", " + QByteArray::number(rule.numberTo) + ']';
    else if (rule.field == SmartField::Year || rule.field == SmartField::Added)
        value = QByteArray::number(rule.number);
    else
        value = jsonScalar(rule.text);
    return QByteArray("{ \"field\": \"") + kFieldNames[static_cast<int>(rule.field)] +
           "\", \"op\": \"" + kOpNames[static_cast<int>(rule.op)] + "\", \"value\": " + value +
           unknownMembers(rule.unknown, ", ", 2) + " }";
}

// Text after `normalizeName`, runs of digits as numbers, without any locale (section 6.4).
int naturalCompare(const QString &a, const QString &b)
{
    const auto digit = [](QChar c) { return c >= QLatin1Char('0') && c <= QLatin1Char('9'); };
    qsizetype i = 0;
    qsizetype j = 0;
    while (i < a.size() && j < b.size()) {
        if (digit(a.at(i)) && digit(b.at(j))) {
            const auto run = [&digit](const QString &text, qsizetype &at) {
                while (at < text.size() && text.at(at) == QLatin1Char('0'))
                    ++at;
                const qsizetype start = at;
                while (at < text.size() && digit(text.at(at)))
                    ++at;
                return QStringView(text).mid(start, at - start);
            };
            const QStringView left = run(a, i);
            const QStringView right = run(b, j);
            if (left.size() != right.size())
                return left.size() < right.size() ? -1 : 1;
            if (const int c = left.compare(right))
                return c < 0 ? -1 : 1;
            continue;
        }
        if (a.at(i) != b.at(j))
            return a.at(i) < b.at(j) ? -1 : 1;
        ++i;
        ++j;
    }
    const bool leftOver = i < a.size();
    const bool rightOver = j < b.size();
    return int(leftOver) - int(rightOver);
}

// What the orders look at, computed once for each track.
struct Keys
{
    CachedTrack track;
    QString name; // looked-up name for `library`, title for `title`, path for `path`
    QString album;
    int disc = 0;
    int number = 0;
};

Keys keysOf(const CachedTrack &track, SmartOrder order)
{
    const library::TrackInfo &info = track.info;
    Keys keys;
    keys.track = track;
    if (order == SmartOrder::Library) {
        keys.name = normalizeName(library::sortingArtist(info.albumArtist, info.artist));
        keys.album = normalizeName(info.album);
        keys.disc = library::parseNumber(info.disc).value_or(0);
        keys.number = library::parseNumber(info.track).value_or(0);
    } else if (order == SmartOrder::Title) {
        keys.name = normalizeName(info.title.isEmpty() ? QFileInfo(track.path).completeBaseName()
                                                       : info.title);
    } else if (order == SmartOrder::Path) {
        keys.name = normalizeName(track.path);
    }
    return keys;
}

bool byPath(const Keys &a, const Keys &b)
{
    if (const int c = naturalCompare(normalizeName(a.track.path), normalizeName(b.track.path)))
        return c < 0;
    return a.track.path < b.track.path;
}

bool lessInOrder(const Keys &a, const Keys &b, SmartOrder order)
{
    switch (order) {
    case SmartOrder::Library: {
        // As on the screen, a track with no name comes last.
        if (a.name.isEmpty() != b.name.isEmpty())
            return b.name.isEmpty();
        if (const int c = naturalCompare(a.name, b.name))
            return c < 0;
        if (a.album.isEmpty() != b.album.isEmpty())
            return b.album.isEmpty();
        if (const int c = naturalCompare(a.album, b.album))
            return c < 0;
        if (a.disc != b.disc)
            return a.disc < b.disc;
        if (a.number != b.number)
            return a.number < b.number;
        break;
    }
    case SmartOrder::Path:
    case SmartOrder::Title:
        if (const int c = naturalCompare(a.name, b.name))
            return c < 0;
        break;
    case SmartOrder::AddedNewest:
    case SmartOrder::AddedOldest:
        if (a.track.added != b.track.added)
            return (a.track.added > b.track.added) == (order == SmartOrder::AddedNewest);
        break;
    case SmartOrder::YearNewest:
    case SmartOrder::YearOldest: {
        const int left = a.track.info.year;
        const int right = b.track.info.year;
        if ((left == 0) != (right == 0))
            return right == 0;
        if (left != right)
            return (left > right) == (order == SmartOrder::YearNewest);
        break;
    }
    case SmartOrder::Random: // shuffled after the `path` order
        break;
    }
    return byPath(a, b);
}

bool holds(const SmartRule &rule, const CachedTrack &track, const library::TrackPlace &place,
           qint64 now)
{
    const library::TrackInfo &info = track.info;
    const QString wanted = normalizeName(rule.text);
    switch (rule.field) {
    case SmartField::Genre:
    case SmartField::Language: {
        const QString &value = rule.field == SmartField::Genre ? place.genre : place.language;
        const bool is = !value.isEmpty() && normalizeName(value) == wanted;
        return is == (rule.op == SmartOp::Is);
    }
    case SmartField::Category: {
        const QString key = rule.text.toCaseFolded();
        const bool has =
            std::any_of(info.grouping.begin(), info.grouping.end(),
                        [&key](const QString &name) { return name.toCaseFolded() == key; });
        return has == (rule.op == SmartOp::Has);
    }
    case SmartField::Artist: {
        const auto matches = [&](const QString &value) {
            if (value.isEmpty())
                return false;
            const QString name = normalizeName(value);
            return rule.op == SmartOp::Contains ? name.contains(wanted) : name == wanted;
        };
        const bool one = matches(info.artist) || matches(info.albumArtist);
        // `is-not`: neither of the two is the name.
        return one != (rule.op == SmartOp::IsNot);
    }
    case SmartField::Year: {
        const qint64 year = info.year;
        if (year == 0)
            return false;
        if (rule.op == SmartOp::Before)
            return year < rule.number;
        if (rule.op == SmartOp::After)
            return year > rule.number;
        if (rule.op == SmartOp::Between)
            return year >= rule.number && year <= rule.numberTo;
        return year == rule.number;
    }
    case SmartField::Added: {
        const bool recent = track.added >= now - rule.number * kMsPerDay;
        return recent == (rule.op == SmartOp::InLastDays);
    }
    case SmartField::Folder: {
        QString folder = wanted;
        while (folder.endsWith(QLatin1Char('/')))
            folder.chop(1);
        return !folder.isEmpty() && normalizeName(track.path).startsWith(folder + QLatin1Char('/'));
    }
    }
    return false;
}

} // namespace

SmartParseResult parseSmart(const QByteArray &bytes)
{
    SmartParseResult result;
    const auto broken = [](const QString &problem) {
        SmartParseResult failed;
        failed.problem = problem;
        return failed;
    };
    const QJsonDocument document = QJsonDocument::fromJson(bytes);
    if (!document.isObject())
        return broken(QStringLiteral("not-json"));
    QJsonObject object = document.object();
    SmartDefinition &definition = result.definition;

    const QJsonValue format = object.take(QStringLiteral("format"));
    if (integer(format) != std::optional<qint64>(kSmartFormat))
        return broken(QStringLiteral("format: unsupported-format"));

    if (object.contains(QStringLiteral("match"))) {
        const QJsonValue value = object.take(QStringLiteral("match"));
        if (!value.isString())
            return broken(QStringLiteral("match: wrong-type"));
        const auto match = fromName<SmartMatch>(kMatchNames, value.toString());
        if (!match)
            return broken(QStringLiteral("match: unknown-value"));
        definition.match = *match;
    }
    if (object.contains(QStringLiteral("rules"))) {
        const QJsonValue value = object.take(QStringLiteral("rules"));
        if (!value.isArray())
            return broken(QStringLiteral("rules: wrong-type"));
        const QJsonArray entries = value.toArray();
        for (qsizetype i = 0; i < entries.size(); ++i) {
            SmartRule rule;
            const QString problem = parseRule(entries.at(i), rule);
            if (!problem.isEmpty())
                return broken(QStringLiteral("rules entry %1: %2").arg(i + 1).arg(problem));
            definition.rules.append(rule);
        }
    }
    if (object.contains(QStringLiteral("limit"))) {
        const auto limit = integer(object.take(QStringLiteral("limit")));
        if (!limit || *limit < 0 || *limit > kSmartLimitMax)
            return broken(QStringLiteral("limit: wrong-type"));
        definition.limit = static_cast<int>(*limit);
    }
    if (object.contains(QStringLiteral("order"))) {
        const QJsonValue value = object.take(QStringLiteral("order"));
        if (!value.isString())
            return broken(QStringLiteral("order: wrong-type"));
        const auto order = fromName<SmartOrder>(kOrderNames, value.toString());
        if (!order)
            return broken(QStringLiteral("order: unknown-value"));
        definition.order = *order;
    }
    if (object.contains(QStringLiteral("seed"))) {
        const auto seed = integer(object.take(QStringLiteral("seed")));
        if (!seed)
            return broken(QStringLiteral("seed: wrong-type"));
        definition.seed = *seed;
    }
    definition.unknown = object;
    return result;
}

QByteArray writeSmart(const SmartDefinition &definition)
{
    QByteArray out = "{\n  \"format\": " + QByteArray::number(kSmartFormat);
    out += QByteArray(",\n  \"match\": \"") + kMatchNames[static_cast<int>(definition.match)] +
           "\",\n  \"rules\": [";
    for (qsizetype i = 0; i < definition.rules.size(); ++i)
        out += (i == 0 ? "\n    " : ",\n    ") + ruleLine(definition.rules.at(i));
    out += definition.rules.isEmpty() ? "]" : "\n  ]";
    out += ",\n  \"limit\": " + QByteArray::number(definition.limit);
    out += QByteArray(",\n  \"order\": \"") + kOrderNames[static_cast<int>(definition.order)] + '"';
    out += ",\n  \"seed\": " + QByteArray::number(definition.seed);
    out += unknownMembers(definition.unknown, ",\n  ", 1);
    out += "\n}\n";
    return out;
}

SmartParseResult loadSmart(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        SmartParseResult result;
        result.problem = QStringLiteral("cannot-read");
        return result;
    }
    return parseSmart(file.readAll());
}

bool saveSmart(const QString &filePath, const SmartDefinition &definition)
{
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    const QByteArray bytes = writeSmart(definition);
    if (file.write(bytes) != bytes.size())
        return false;
    return file.commit();
}

QList<CachedTrack> evaluate(const SmartDefinition &definition, const QList<CachedTrack> &tracks,
                            const LibrarySettings &settings, qint64 now)
{
    QList<Keys> kept;
    const SmartOrder order =
        definition.order == SmartOrder::Random ? SmartOrder::Path : definition.order;
    for (const CachedTrack &track : tracks) {
        if (track.area == QLatin1String("inbox") || track.info.status != library::ReadStatus::Ok)
            continue;
        const library::TrackPlace place = library::placeOfTrack(track.path, settings);
        const auto passes = [&](const SmartRule &rule) { return holds(rule, track, place, now); };
        // No rule: every track, with `any` too.
        const bool keep =
            definition.rules.isEmpty() ||
            (definition.match == SmartMatch::All
                 ? std::all_of(definition.rules.begin(), definition.rules.end(), passes)
                 : std::any_of(definition.rules.begin(), definition.rules.end(), passes));
        if (keep)
            kept.append(keysOf(track, order));
    }
    std::sort(kept.begin(), kept.end(),
              [order](const Keys &a, const Keys &b) { return lessInOrder(a, b, order); });

    if (definition.order == SmartOrder::Random) {
        // Fisher-Yates by hand: `std::shuffle` differs from one compiler to another.
        const quint64 seed = static_cast<quint64>(definition.seed);
        const quint32 words[] = {static_cast<quint32>(seed), static_cast<quint32>(seed >> 32)};
        QRandomGenerator generator(words, words + 2);
        for (qsizetype i = kept.size() - 1; i > 0; --i)
            kept.swapItemsAt(i, generator.bounded(static_cast<quint32>(i + 1)));
    }

    const qsizetype count =
        definition.limit > 0 ? std::min<qsizetype>(definition.limit, kept.size()) : kept.size();
    QList<CachedTrack> result;
    result.reserve(count);
    for (qsizetype i = 0; i < count; ++i)
        result.append(kept.at(i).track);
    return result;
}

SmartDefinition folderDefinition(const QString &folder)
{
    SmartRule rule;
    rule.field = SmartField::Folder;
    rule.op = SmartOp::In;
    rule.text = folder;
    SmartDefinition definition;
    definition.rules.append(rule);
    definition.order = SmartOrder::Path;
    return definition;
}

QString folderPlaylistName(const QString &folder)
{
    return folder.section(QLatin1Char('/'), -1, -1, QString::SectionSkipEmpty);
}

} // namespace tacetos::playlists
