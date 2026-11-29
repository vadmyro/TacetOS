// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "artistfile.h"

#include "rules.h"

#include <QHash>
#include <QSet>
#include <algorithm>

namespace tacetos::library {

namespace {

bool hasBreak(const QString &text)
{
    return text.contains(QLatin1Char('\t')) || text.contains(QLatin1Char('\n')) ||
           text.contains(QLatin1Char('\r'));
}

// The name as it is written: trimmed, then checked (section 10.5). Empty when refused.
QString writableName(const QString &name)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#')) || hasBreak(trimmed))
        return {};
    return trimmed;
}

bool writablePlace(const Place &place)
{
    for (const QString &part : {place.genre, place.language}) {
        if (part.isEmpty() || part.contains(QLatin1Char('/')) || hasBreak(part))
            return false;
    }
    return true;
}

QByteArray placeBytes(const Place &place)
{
    return (place.genre + QLatin1Char('/') + place.language).toUtf8();
}

// Whether the bytes are valid UTF-8, so that decoding and encoding them gives the same.
bool roundTrips(const QByteArray &bytes)
{
    return QString::fromUtf8(bytes).toUtf8() == bytes;
}

} // namespace

ArtistFile ArtistFile::fromBytes(const QByteArray &bytes)
{
    ArtistFile file;
    qsizetype start = 0;
    while (start < bytes.size()) {
        const qsizetype newline = bytes.indexOf('\n', start);
        Line line;
        if (newline < 0) {
            line.text = bytes.mid(start);
            start = bytes.size();
        } else {
            qsizetype textEnd = newline;
            if (textEnd > start && bytes.at(textEnd - 1) == '\r')
                --textEnd;
            line.text = bytes.mid(start, textEnd - start);
            line.end = bytes.mid(textEnd, newline + 1 - textEnd);
            start = newline + 1;
        }
        file.m_lines.append(line);
    }
    return file;
}

QByteArray ArtistFile::toBytes() const
{
    QByteArray bytes;
    for (const Line &line : m_lines) {
        bytes += line.text;
        bytes += line.end;
    }
    return bytes;
}

bool ArtistFile::fields(const Line &line, QByteArray *name, QByteArray *place,
                        QByteArray *rest) const
{
    if (line.text.startsWith('#'))
        return false;
    const qsizetype first = line.text.indexOf('\t');
    if (first < 0)
        return false;
    if (QString::fromUtf8(line.text.left(first)).trimmed().isEmpty())
        return false;
    const qsizetype second = line.text.indexOf('\t', first + 1);
    *name = line.text.left(first);
    if (second < 0) {
        *place = line.text.mid(first + 1);
        rest->clear();
    } else {
        *place = line.text.mid(first + 1, second - first - 1);
        *rest = line.text.mid(second);
    }
    return true;
}

QList<ArtistEntry> ArtistFile::entries() const
{
    QList<ArtistEntry> result;
    for (int i = 0; i < m_lines.size(); ++i) {
        QByteArray name, place, rest;
        if (!fields(m_lines.at(i), &name, &place, &rest))
            continue;
        const QString rawName = QString::fromUtf8(name);
        const QString rawPlace = QString::fromUtf8(place);
        ArtistEntry entry;
        entry.line = i;
        entry.name = rawName.trimmed();
        entry.place = rawPlace.trimmed();
        entry.key = normalizeName(entry.name);
        entry.edgeSpace = entry.name != rawName || entry.place != rawPlace;
        result.append(entry);
    }
    return result;
}

QList<ArtistRow> ArtistFile::rows(const QStringList &genres, const QStringList &languages) const
{
    QList<ArtistRow> result;
    QSet<QString> seen;
    for (const ArtistEntry &entry : entries()) {
        ArtistRow row;
        row.line = entry.line;
        row.name = entry.name;
        const QStringList parts = entry.place.split(QLatin1Char('/'));
        if (parts.size() == 2) {
            row.genre = parts.at(0);
            row.language = parts.at(1);
            if (!genres.contains(row.genre))
                row.notInLists.append(row.genre);
            if (!languages.contains(row.language))
                row.notInLists.append(row.language);
        } else {
            row.genre = entry.place;
            row.notInLists.append(entry.place);
        }
        if (!row.notInLists.isEmpty())
            row.notes.append(ArtistNote::NotInLists);
        if (seen.contains(entry.key))
            row.notes.append(ArtistNote::NotUsed);
        seen.insert(entry.key);
        if (entry.edgeSpace)
            row.notes.append(ArtistNote::EdgeSpace);
        result.append(row);
    }
    return result;
}

int ArtistFile::otherLineCount() const
{
    return int(m_lines.size()) - int(entries().size());
}

QByteArray ArtistFile::lineEnd() const
{
    for (const Line &line : m_lines) {
        if (!line.end.isEmpty())
            return line.end;
    }
    return "\n";
}

void ArtistFile::rewrite(int line, const QByteArray &name, const QByteArray &place)
{
    QByteArray name0, place0, rest;
    fields(m_lines.at(line), &name0, &place0, &rest);
    m_lines[line].text = name + '\t' + place + rest;
}

bool ArtistFile::edit(int line, const QString &name, const Place &place)
{
    QByteArray name0, place0, rest;
    if (line < 0 || line >= m_lines.size() || !fields(m_lines.at(line), &name0, &place0, &rest))
        return false;
    const QString written = writableName(name);
    if (written.isEmpty() || !writablePlace(place))
        return false;
    rewrite(line, written.toUtf8(), placeBytes(place));
    return true;
}

int ArtistFile::add(const QString &name, const Place &place)
{
    const QString written = writableName(name);
    if (written.isEmpty() || !writablePlace(place))
        return -1;
    const QByteArray end = lineEnd();
    if (!m_lines.isEmpty() && m_lines.last().end.isEmpty())
        m_lines.last().end = end;
    Line line;
    line.text = written.toUtf8() + '\t' + placeBytes(place);
    line.end = end;
    m_lines.append(line);
    return int(m_lines.size()) - 1;
}

int ArtistFile::remove(const QList<int> &lines)
{
    QList<int> sorted = lines;
    std::sort(sorted.begin(), sorted.end(), std::greater<int>());
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
    for (int line : sorted) {
        QByteArray name, place, rest;
        if (line < 0 || line >= m_lines.size() || !fields(m_lines.at(line), &name, &place, &rest))
            return 0; // nothing is removed when one of the lines is not an artist
    }
    for (int line : sorted)
        m_lines.removeAt(line);
    return int(sorted.size());
}

QList<int> ArtistFile::renamePlacePart(PlacePart part, const QString &oldName,
                                       const QString &newName)
{
    QList<int> changed;
    const int index = part == PlacePart::Genre ? 0 : 1;
    for (int i = 0; i < m_lines.size(); ++i) {
        QByteArray name, place, rest;
        if (!fields(m_lines.at(i), &name, &place, &rest) || !roundTrips(place))
            continue;
        const QString raw = QString::fromUtf8(place);
        const QString trimmed = raw.trimmed();
        QStringList parts = trimmed.split(QLatin1Char('/'));
        if (parts.size() != 2 || parts.at(index) != oldName)
            continue;
        parts[index] = newName;
        qsizetype lead = 0;
        while (lead < raw.size() && raw.at(lead).isSpace())
            ++lead;
        qsizetype trail = 0;
        while (trail < raw.size() && raw.at(raw.size() - 1 - trail).isSpace())
            ++trail;
        const QString replaced = raw.left(lead) + parts.join(QLatin1Char('/')) + raw.right(trail);
        rewrite(i, name, replaced.toUtf8());
        changed.append(i);
    }
    return changed;
}

ImportPlan ArtistFile::planImport(const ArtistFile &imported, const QStringList &genres,
                                  const QStringList &languages) const
{
    ImportPlan plan;
    QHash<QString, ArtistEntry> table;
    for (const ArtistEntry &entry : entries()) {
        if (!table.contains(entry.key)) // the first line of a name is the one the rules use
            table.insert(entry.key, entry);
    }
    auto addOnce = [](QStringList *list, const QString &text) {
        if (!list->contains(text))
            list->append(text);
    };
    QSet<QString> seen;
    for (const ArtistEntry &entry : imported.entries()) {
        if (entry.name.startsWith(QLatin1Char('#')) || seen.contains(entry.key))
            continue;
        seen.insert(entry.key);
        const auto here = table.constFind(entry.key);
        if (here != table.constEnd() && here->place == entry.place) {
            ++plan.alreadyHere;
            continue;
        }
        const std::optional<Place> place = ArtistTable::parsePlace(entry.place, genres, languages);
        if (!place) {
            ++plan.notInLists;
            const QStringList parts = entry.place.split(QLatin1Char('/'));
            if (parts.size() != 2) {
                addOnce(&plan.malformedPlaces, entry.place);
                continue;
            }
            if (!genres.contains(parts.at(0)))
                addOnce(&plan.missingGenres, parts.at(0));
            if (!languages.contains(parts.at(1)))
                addOnce(&plan.missingLanguages, parts.at(1));
            continue;
        }
        ImportEntry item;
        item.name = entry.name;
        item.place = *place;
        if (here == table.constEnd()) {
            plan.added.append(item);
        } else {
            item.line = here->line;
            item.oldPlace = here->place;
            plan.otherPlace.append(item);
        }
    }
    return plan;
}

ArtistFile::ImportApplied ArtistFile::applyImport(const ImportPlan &plan, bool useImportedPlaces)
{
    ImportApplied applied;
    if (useImportedPlaces) {
        for (const ImportEntry &item : plan.otherPlace) {
            QByteArray name, place, rest;
            if (item.line < 0 || item.line >= m_lines.size() ||
                !fields(m_lines.at(item.line), &name, &place, &rest) || !writablePlace(item.place))
                continue;
            rewrite(item.line, name, placeBytes(item.place));
            ++applied.changed;
        }
    }
    for (const ImportEntry &item : plan.added) {
        if (add(item.name, item.place) >= 0)
            ++applied.added;
    }
    return applied;
}

} // namespace tacetos::library
