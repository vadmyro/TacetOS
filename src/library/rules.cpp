// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "rules.h"

#include "artisttable.h"

#include <QRegularExpression>
#include <limits>

namespace tacetos::library {

namespace {

constexpr int kNameCharactersMax = 100;
constexpr int kNumberMax = std::numeric_limits<int>::max();

bool isSpaceOrDot(QChar c)
{
    return c == QLatin1Char(' ') || c == QLatin1Char('.');
}

QString trimSpacesAndDots(const QString &text)
{
    int start = 0;
    int end = text.size();
    while (start < end && isSpaceOrDot(text.at(start)))
        ++start;
    while (end > start && isSpaceOrDot(text.at(end - 1)))
        --end;
    return text.mid(start, end - start);
}

// The first `max` characters, a pair of surrogates counting as one.
QString cutCharacters(const QString &text, int max)
{
    int count = 0;
    int i = 0;
    while (i < text.size() && count < max) {
        if (text.at(i).isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate())
            i += 2;
        else
            ++i;
        ++count;
    }
    return text.left(i);
}

} // namespace

QString normalizeName(const QString &text)
{
    const QString decomposed = text.toLower().normalized(QString::NormalizationForm_D);
    QString out;
    out.reserve(decomposed.size());
    for (const QChar c : decomposed) {
        if (c.unicode() >= 0x0300 && c.unicode() <= 0x036F)
            continue;
        out.append(c);
    }
    return out.normalized(QString::NormalizationForm_C);
}

std::optional<int> parseNumber(const QString &text)
{
    const QString head = text.left(
        text.indexOf(QLatin1Char('/')) < 0 ? text.size() : text.indexOf(QLatin1Char('/')));
    int i = 0;
    while (i < head.size() && !(head.at(i) >= QLatin1Char('0') && head.at(i) <= QLatin1Char('9')))
        ++i;
    if (i == head.size())
        return std::nullopt;
    qint64 value = 0;
    while (i < head.size() && head.at(i) >= QLatin1Char('0') && head.at(i) <= QLatin1Char('9')) {
        value = value * 10 + (head.at(i).unicode() - '0');
        if (value > kNumberMax)
            value = kNumberMax;
        ++i;
    }
    return static_cast<int>(value);
}

QString sortingArtist(const QString &albumArtist, const QString &artist)
{
    return albumArtist.isEmpty() ? artist : albumArtist;
}

QString mainArtist(const QString &artist, const ArtistTable *table)
{
    // Cut 1: spaces, then `feat.`, `ft.` or `featuring` (dot optional), or a bracket and
    // `feat`, `ft` or `featuring` (dot optional), then a space. Everything from the spaces on.
    static const QRegularExpression featCut(
        QStringLiteral(" +(?:(?:feat\\.|ft\\.|featuring\\.?)|[(\\[](?:featuring|feat|ft)\\.?) "),
        QRegularExpression::CaseInsensitiveOption);
    QString result = artist;
    const QRegularExpressionMatch feat = featCut.match(result);
    if (feat.hasMatch())
        result.truncate(feat.capturedStart());

    // Cut 2: the first `,` or `;` with the spaces before it, unless what is left is a line
    // of the artist table (Q6).
    if (table && table->hasName(result))
        return result;
    const int comma = result.indexOf(QRegularExpression(QStringLiteral("[,;]")));
    if (comma >= 0) {
        result.truncate(comma);
        while (result.endsWith(QLatin1Char(' ')))
            result.chop(1);
    }
    return result;
}

QString firstName(const QString &main)
{
    static const QRegularExpression cut(QStringLiteral(" +(?:&|x|with) "));
    QString result = main;
    const QRegularExpressionMatch m = cut.match(result);
    if (m.hasMatch())
        result.truncate(m.capturedStart());
    return result;
}

QString cleanName(const QString &text)
{
    QString replaced;
    replaced.reserve(text.size());
    for (const QChar c : text) {
        const ushort u = c.unicode();
        if (u < 32 || u == 127)
            continue; // control characters are removed (Q12 adds the delete character)
        if (u == '/' || u == '\\' || u == ':' || u == '*' || u == '?' || u == '"' || u == '<' ||
            u == '>' || u == '|')
            replaced.append(QLatin1Char('_'));
        else
            replaced.append(c);
    }
    // Q11: the cut can leave a space or a dot at the end, so it is trimmed again after it.
    return trimSpacesAndDots(cutCharacters(trimSpacesAndDots(replaced), kNameCharactersMax));
}

QString artistFolder(const QString &albumArtist, const QString &artist, const ArtistTable *table)
{
    const QString name = cleanName(mainArtist(sortingArtist(albumArtist, artist), table));
    return name.isEmpty() ? QStringLiteral("Unknown Artist") : name;
}

QString albumFolder(const QString &album)
{
    const QString name = cleanName(album);
    return name.isEmpty() ? QStringLiteral("Unknown Album") : name;
}

QString trackFileName(const QString &title, const QString &track, const QString &disc,
                      const QString &fileName)
{
    const int dot = fileName.lastIndexOf(QLatin1Char('.'));
    const QString stem = dot < 0 ? fileName : fileName.left(dot);
    const QString extension = dot < 0 ? QString() : fileName.mid(dot).toLower();

    QString cleanTitle = cleanName(title);
    if (cleanTitle.isEmpty())
        cleanTitle = cleanName(stem);

    QString name;
    const std::optional<int> trackNumber = parseNumber(track);
    if (trackNumber) {
        const std::optional<int> discNumber = parseNumber(disc);
        if (discNumber && *discNumber > 1)
            name += QString::number(*discNumber) + QLatin1Char('-');
        name +=
            QStringLiteral("%1").arg(*trackNumber, 2, 10, QLatin1Char('0')) + QStringLiteral(" - ");
    }
    return name + cleanTitle + extension;
}

} // namespace tacetos::library
