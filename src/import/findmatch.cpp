// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "findmatch.h"

#include "artisttable.h"
#include "importconstants.h"
#include "rules.h"

#include <QHash>
#include <QRegularExpression>
#include <algorithm>
#include <cstdlib>

namespace tacetos::import {

namespace {

using library::CachedTrack;

// Step 4: `&` becomes ` and `, anything that is not a letter or a digit becomes a space,
// spaces are folded and the text trimmed.
QString signsOut(const QString &text)
{
    QString spaced;
    spaced.reserve(text.size() + 8);
    for (const QChar c : text) {
        if (c == u'&')
            spaced += QLatin1String(" and ");
        else if (c.isLetterOrNumber())
            spaced += c;
        else
            spaced += u' ';
    }
    return spaced.simplified();
}

bool isNeutralWord(const QStringList &words, qsizetype i)
{
    static const QSet<QString> plain = {
        QStringLiteral("remaster"), QStringLiteral("remastered"), QStringLiteral("version"),
        QStringLiteral("single"),   QStringLiteral("album"),      QStringLiteral("explicit"),
        QStringLiteral("clean"),    QStringLiteral("mono"),       QStringLiteral("stereo"),
        QStringLiteral("original"), QStringLiteral("bonus"),      QStringLiteral("track"),
        QStringLiteral("deluxe"),   QStringLiteral("edition"),
    };
    const QString &word = words.at(i);
    if (plain.contains(word))
        return true;
    if (word.size() == 4 &&
        std::all_of(word.cbegin(), word.cend(), [](QChar c) { return c.isDigit(); }))
        return true;
    const QString before = i > 0 ? words.at(i - 1) : QString();
    if (word == QLatin1String("edit"))
        return before == QLatin1String("single") || before == QLatin1String("album");
    if (word == QLatin1String("mix"))
        return before == QLatin1String("original");
    return false;
}

// A version part, once cleaned: the words it keeps, empty when it is neutral.
QStringList versionWords(const QString &part)
{
    const QString cleaned = signsOut(part);
    const QStringList words = cleaned.isEmpty() ? QStringList() : cleaned.split(u' ');
    for (qsizetype i = 0; i < words.size(); ++i) {
        if (!isNeutralWord(words, i))
            return words;
    }
    return {};
}

// Step 2: the guest parts out of an already normalised title.
QString guestsOut(const QString &title, QStringList *guests)
{
    static const QRegularExpression bracket(
        QStringLiteral("\\s*[(\\[]\\s*(?:feat\\.?|ft\\.?|featuring|with)\\s+([^)\\]]*)[)\\]]"));
    static const QRegularExpression tail(QStringLiteral(" (?:feat\\.|ft\\.|featuring) (.*)$"));
    QString out = title;
    for (;;) {
        const QRegularExpressionMatch m = bracket.match(out);
        if (!m.hasMatch())
            break;
        if (guests)
            guests->append(m.captured(1).trimmed());
        out.remove(m.capturedStart(), m.capturedLength());
    }
    const QRegularExpressionMatch m = tail.match(out);
    if (m.hasMatch()) {
        if (guests)
            guests->append(m.captured(1).trimmed());
        out.truncate(m.capturedStart());
    }
    return out;
}

} // namespace

QString findReasonName(FindReason reason)
{
    switch (reason) {
    case FindReason::OtherDuration:
        return QStringLiteral("other-duration");
    case FindReason::OtherVersion:
        return QStringLiteral("other-version");
    case FindReason::NoArtist:
        return QStringLiteral("no-artist");
    case FindReason::None:
        break;
    }
    return {};
}

QString plainKey(const QString &text)
{
    return signsOut(library::normalizeName(text));
}

QString titleKey(const QString &title, QString *version, QStringList *guests)
{
    QString text = guestsOut(library::normalizeName(title).trimmed(), guests).trimmed();

    // Step 3: the last parts in brackets and the text after the last ` - `.
    QSet<QString> kept;
    for (;;) {
        const QString trimmed = text.trimmed();
        qsizetype cut = -1;
        QString part;
        if (trimmed.endsWith(u')') || trimmed.endsWith(u']')) {
            const QChar open = trimmed.endsWith(u')') ? u'(' : u'[';
            cut = trimmed.lastIndexOf(open);
            if (cut > 0)
                part = trimmed.mid(cut + 1, trimmed.size() - cut - 2);
        }
        if (cut <= 0) {
            const qsizetype dash = trimmed.lastIndexOf(QLatin1String(" - "));
            if (dash <= 0)
                break;
            cut = dash;
            part = trimmed.mid(dash + 3);
        }
        const QStringList words = versionWords(part);
        kept.unite(QSet<QString>(words.cbegin(), words.cend()));
        text = trimmed.left(cut);
    }
    if (version) {
        QStringList words(kept.cbegin(), kept.cend());
        words.sort();
        *version = words.join(u' ');
    }
    return signsOut(text);
}

QSet<QString> artistKeys(const QStringList &names, bool split, const library::ArtistTable *table)
{
    static const QRegularExpression featCut(
        QStringLiteral(" +(?:feat\\.|ft\\.|featuring\\.?|[(\\[](?:featuring|feat|ft)\\.?) "),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression cutAll(
        QStringLiteral("[,;/]| & | \\+ | x | X | and | with | vs\\.? "));
    static const QRegularExpression cutNoComma(
        QStringLiteral("[;/]| & | \\+ | x | X | and | with | vs\\.? "));

    QStringList whole;
    for (const QString &name : names) {
        const QRegularExpressionMatch feat = featCut.match(name);
        if (!feat.hasMatch()) {
            whole.append(name);
            continue;
        }
        whole.append(name.left(feat.capturedStart()));
        whole.append(
            name.mid(feat.capturedEnd()).remove(QRegularExpression(QStringLiteral("[)\\]]\\s*$"))));
    }

    QSet<QString> keys;
    const auto add = [&keys](const QString &text) {
        QString key = plainKey(text);
        if (key.startsWith(QLatin1String("the ")))
            key = key.mid(4);
        if (!key.isEmpty())
            keys.insert(key);
    };
    for (const QString &name : std::as_const(whole)) {
        add(name);
        if (!split)
            continue;
        const bool keepComma = table && table->hasName(name);
        const QStringList parts = name.split(keepComma ? cutNoComma : cutAll);
        if (parts.size() > 1) {
            for (const QString &part : parts)
                add(part);
        }
    }
    return keys;
}

QList<FindResult> findTracks(const QList<ListEntry> &entries, const QList<CachedTrack> &tracks,
                             const FindOptions &options)
{
    struct Candidate
    {
        const CachedTrack *track = nullptr;
        QString version;
        QStringList guests;
    };
    QHash<QString, QList<Candidate>> byTitle;
    QHash<QString, const CachedTrack *> byPath;
    for (const CachedTrack &track : tracks) {
        if (track.info.status != library::ReadStatus::Ok)
            continue;
        byPath.insert(track.path, &track);
        Candidate c;
        c.track = &track;
        const QString key = titleKey(track.info.title, &c.version, &c.guests);
        if (!key.isEmpty())
            byTitle[key].append(c);
    }

    QList<FindResult> results;
    results.reserve(entries.size());
    int done = 0;
    for (const ListEntry &entry : entries) {
        FindResult result;
        const auto chosen = byPath.constFind(entry.chosen);
        if (!entry.chosen.isEmpty() && chosen != byPath.constEnd()) {
            result.state = FindState::Found;
            result.path = entry.chosen;
            result.trackTitle = (*chosen)->info.title;
            result.trackDurationMs = (*chosen)->info.durationMs;
        } else {
            QString version;
            QStringList entryGuests;
            const QString key = titleKey(entry.title, &version, &entryGuests);
            const auto found = key.isEmpty() ? byTitle.constEnd() : byTitle.constFind(key);
            QList<const Candidate *> candidates;
            if (found != byTitle.constEnd()) {
                for (const Candidate &c : *found) {
                    if (!entry.notThis.contains(c.track->path))
                        candidates.append(&c);
                }
            }
            QStringList names = entry.artists;
            names += entryGuests;
            const QSet<QString> entryKeys = artistKeys(names, !options.exactNames, options.table);
            const QString album = plainKey(entry.album);

            // Cases 2 to 4: the best candidate of the first case that has one.
            const CachedTrack *best[3] = {nullptr, nullptr, nullptr};
            const auto better = [&](const CachedTrack *a, const CachedTrack *b) {
                // true when `a` is a better pick than `b`
                if (!b)
                    return true;
                const bool albumA = !album.isEmpty() && plainKey(a->info.album) == album;
                const bool albumB = !album.isEmpty() && plainKey(b->info.album) == album;
                if (albumA != albumB)
                    return albumA;
                if (entry.durationMs > 0) {
                    const qint64 dA = std::llabs(a->info.durationMs - entry.durationMs);
                    const qint64 dB = std::llabs(b->info.durationMs - entry.durationMs);
                    if (dA != dB)
                        return dA < dB;
                }
                return a->path < b->path;
            };
            for (const Candidate *c : std::as_const(candidates)) {
                QStringList trackNames = {c->track->info.artist, c->track->info.albumArtist};
                trackNames += c->guests;
                trackNames.removeAll(QString());
                const QSet<QString> trackKeys = artistKeys(trackNames, true, options.table);
                const bool shares = entryKeys.intersects(trackKeys);
                if (!shares)
                    continue;
                int slot;
                if (c->version != version) {
                    slot = 2;
                } else {
                    const qint64 a = entry.durationMs;
                    const qint64 b = c->track->info.durationMs;
                    const bool close = a <= 0 || b <= 0 ||
                                       std::llabs(a - b) <= qint64(kFindDurationToleranceS) * 1000;
                    slot = close ? 0 : 1;
                }
                if (better(c->track, best[slot]))
                    best[slot] = c->track;
            }
            const CachedTrack *pick = nullptr;
            if (best[0]) {
                pick = best[0];
                result.state = FindState::Found;
            } else if (best[1]) {
                pick = best[1];
                result.state = FindState::ToCheck;
                result.reason = FindReason::OtherDuration;
            } else if (best[2]) {
                pick = best[2];
                result.state = FindState::ToCheck;
                result.reason = FindReason::OtherVersion;
            } else if (entryKeys.isEmpty() && !candidates.isEmpty() &&
                       candidates.size() <= kFindMaxCandidates) {
                const CachedTrack *first = nullptr;
                for (const Candidate *c : std::as_const(candidates)) {
                    if (better(c->track, first))
                        first = c->track;
                }
                pick = first;
                result.state = FindState::ToCheck;
                result.reason = FindReason::NoArtist;
            }
            if (pick) {
                result.path = pick->path;
                result.trackTitle = pick->info.title;
                result.trackDurationMs = pick->info.durationMs;
            }
        }
        results.append(result);
        ++done;
        if (options.progress && !options.progress(done))
            break;
    }
    return results;
}

} // namespace tacetos::import
