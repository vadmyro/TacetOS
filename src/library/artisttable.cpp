// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "artisttable.h"

#include "rules.h"

#include <QDir>
#include <QFile>

namespace tacetos::library {

ArtistTable ArtistTable::parse(const QByteArray &text)
{
    ArtistTable table;
    const QStringList lines = QString::fromUtf8(text).split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        if (line.startsWith(QLatin1Char('#')))
            continue;
        const QStringList fields = line.split(QLatin1Char('\t'));
        if (fields.size() < 2)
            continue;
        const QString name = fields.at(0).trimmed();
        if (name.isEmpty())
            continue;
        table.m_lines.append({name, fields.at(1).trimmed(), normalizeName(name)});
    }
    return table;
}

ArtistTable ArtistTable::load(const QString &root, bool *readable)
{
    QFile file(QDir(root).filePath(QStringLiteral("Artists.tsv")));
    const bool opened = file.open(QIODevice::ReadOnly);
    if (readable)
        *readable = opened;
    if (!opened)
        return {};
    return parse(file.readAll());
}

bool ArtistTable::hasName(const QString &name) const
{
    const QString key = normalizeName(name);
    for (const ArtistLine &line : m_lines) {
        if (line.key == key)
            return true;
    }
    return false;
}

std::optional<Place> ArtistTable::parsePlace(const QString &text, const QStringList &genres,
                                             const QStringList &languages)
{
    const QStringList parts = text.split(QLatin1Char('/'));
    if (parts.size() != 2 || !genres.contains(parts.at(0)) || !languages.contains(parts.at(1)))
        return std::nullopt;
    return Place{parts.at(0), parts.at(1)};
}

LookupResult ArtistTable::lookup(const QString &artist, const QStringList &genres,
                                 const QStringList &languages) const
{
    LookupResult result;
    if (artist.isEmpty())
        return result;

    const ArtistLine *winner = nullptr;
    const QString full = normalizeName(artist);
    for (const ArtistLine &line : m_lines) {
        if (line.key == full) {
            winner = &line;
            break;
        }
    }
    if (!winner) {
        const QString first = normalizeName(firstName(mainArtist(artist, this)));
        for (const ArtistLine &line : m_lines) {
            if (line.key == first)
                winner = &line; // the last one wins
        }
    }
    if (!winner) {
        result.status = LookupStatus::NotInTable;
        return result;
    }
    const std::optional<Place> place = parsePlace(winner->place, genres, languages);
    if (!place) {
        result.status = LookupStatus::InvalidPlace;
        return result;
    }
    result.status = LookupStatus::Found;
    result.place = *place;
    return result;
}

} // namespace tacetos::library
