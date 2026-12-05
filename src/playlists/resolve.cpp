// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "resolve.h"

#include <QByteArray>
#include <QChar>
#include <QDir>
#include <algorithm>

namespace tacetos::playlists {

namespace {

// The simple case folding of Unicode, the one of `QString::compare` without case
// (sync.md section 4.1).
QString foldCase(const QString &text)
{
    QString folded = text;
    for (qsizetype i = 0; i < folded.size(); ++i) {
        const QChar c = folded.at(i);
        if (c.isHighSurrogate() && i + 1 < folded.size() && folded.at(i + 1).isLowSurrogate()) {
            const char32_t code = QChar::toCaseFolded(QChar::surrogateToUcs4(c, folded.at(i + 1)));
            folded[i] = QChar(QChar::highSurrogate(code));
            folded[++i] = QChar(QChar::lowSurrogate(code));
        } else {
            folded[i] = c.toCaseFolded();
        }
    }
    return folded;
}

bool isDriveLetter(QChar c)
{
    return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z');
}

// `C:/x` and `C:x` at the start of an absolute path: the letter is dropped.
QString withoutDrive(const QString &path)
{
    if (path.size() >= 3 && isDriveLetter(path.at(0)) && path.at(1) == u':' && path.at(2) == u'/')
        return path.mid(2);
    return path;
}

// A first part `<HDD0>`, a text between brackets ending with digits, names a volume of the iPod:
// it is dropped and the path starts again from the root.
QString withoutVolume(const QString &path)
{
    const qsizetype start = path.startsWith(u'/') ? 1 : 0;
    qsizetype end = path.indexOf(u'/', start);
    if (end < 0)
        end = path.size();
    const QStringView part = QStringView(path).mid(start, end - start);
    if (part.size() < 3 || !part.startsWith(u'<') || !part.endsWith(u'>'))
        return path;
    const QChar last = part.at(part.size() - 2);
    if (last < u'0' || last > u'9')
        return path;
    return u'/' + path.mid(end + 1);
}

// Section 4 step 1.
QString cleanEntry(const QString &text)
{
    QString path = text;
    path.replace(u'\\', u'/');
    const QLatin1String scheme("file://");
    if (!path.startsWith(scheme, Qt::CaseInsensitive))
        return withoutVolume(path);
    path = QString::fromUtf8(QByteArray::fromPercentEncoding(path.mid(scheme.size()).toUtf8()));
    path.replace(u'\\', u'/');
    if (path.startsWith(QLatin1String("localhost/"), Qt::CaseInsensitive))
        path.remove(0, 9);
    // `file:///C:/x` gives `C:/x`.
    if (path.size() >= 3 && path.at(0) == u'/' && isDriveLetter(path.at(1)) && path.at(2) == u':')
        path.remove(0, 1);
    return withoutVolume(path);
}

// The parts of an absolute path, `.` and `..` worked out.
QStringList absoluteParts(const QString &path)
{
    QStringList parts;
    const QStringList raw = path.split(u'/', Qt::SkipEmptyParts);
    for (const QString &part : raw) {
        if (part == QLatin1String("."))
            continue;
        if (part == QLatin1String("..")) {
            if (!parts.isEmpty())
                parts.removeLast();
            continue;
        }
        parts.append(part);
    }
    return parts;
}

QStringList withoutExtension(QStringList parts)
{
    if (!parts.isEmpty()) {
        const qsizetype dot = parts.constLast().lastIndexOf(u'.');
        if (dot >= 0)
            parts.last().truncate(dot);
    }
    return parts;
}

QString lastTwo(const QStringList &parts)
{
    return parts.at(parts.size() - 2) + u'/' + parts.constLast();
}

bool sameEnd(const QStringList &a, const QStringList &b, qsizetype count)
{
    return count <= a.size() && count <= b.size() &&
           std::equal(a.cend() - count, a.cend(), b.cend() - count);
}

// Step 2 (b): the area folders an iPod playlist starts with.
bool startsWithArea(const QStringList &folded)
{
    return !folded.isEmpty() && (folded.constFirst() == QLatin1String("music") ||
                                 folded.constFirst() == QLatin1String("podcasts") ||
                                 folded.constFirst() == QLatin1String("audiobooks"));
}

} // namespace

void TrackIndex::View::add(const QStringList &folded)
{
    const qsizetype at = parts.size();
    parts.append(folded);
    byPath[folded.join(u'/')].append(at);
    if (folded.size() >= 2)
        byLastTwo[lastTwo(folded)].append(at);
}

TrackIndex::TrackIndex(const QList<library::CachedTrack> &tracks)
{
    for (const library::CachedTrack &track : tracks) {
        const bool area = track.area == QLatin1String("music") ||
                          track.area == QLatin1String("podcasts") ||
                          track.area == QLatin1String("audiobooks");
        if (!area || track.info.status != library::ReadStatus::Ok)
            continue;
        const QStringList folded = foldCase(track.path).split(u'/', Qt::SkipEmptyParts);
        m_tracks.append(track.path);
        m_whole.add(folded);
        m_stems.add(withoutExtension(folded));
    }
}

Resolution resolveEntry(const QString &text, const QString &playlistFolder, const QString &root,
                        const TrackIndex &index)
{
    const QString entry = cleanEntry(text);
    if (entry.isEmpty())
        return {};

    // Step 2: absolute as the firmware does.
    const QString rootPath = withoutDrive(QDir::fromNativeSeparators(root));
    QString path = withoutDrive(entry);
    if (!path.startsWith(u'/')) {
        QString folder = withoutDrive(QDir::fromNativeSeparators(playlistFolder));
        if (!QDir::isAbsolutePath(playlistFolder) && !folder.startsWith(u'/'))
            folder = rootPath + u'/' + folder;
        path = folder + u'/' + path;
    }
    const QStringList parts = absoluteParts(foldCase(path));
    const QStringList rootParts = absoluteParts(foldCase(rootPath));
    if (parts.isEmpty())
        return {};

    // Then from the root: (a) inside it, else (b) the path of an iPod.
    QStringList relative;
    if (parts.size() > rootParts.size() &&
        std::equal(rootParts.cbegin(), rootParts.cend(), parts.cbegin()))
        relative = parts.mid(rootParts.size());
    else if (startsWithArea(parts))
        relative = parts;

    // Steps 2 and 3 on one view; -1 when it gives no single track.
    const auto search = [&](const TrackIndex::View &view, const QStringList &whole,
                            const QStringList &fromRoot, ResolveStep *step) -> qsizetype {
        if (!fromRoot.isEmpty()) {
            const QList<qsizetype> exact = view.byPath.value(fromRoot.join(u'/'));
            if (exact.size() == 1) {
                *step = ResolveStep::Exact;
                return exact.constFirst();
            }
        }
        if (whole.size() < 2)
            return -1;
        // Every end of two parts or more is among the tracks with the same last two.
        const QList<qsizetype> candidates = view.byLastTwo.value(lastTwo(whole));
        for (qsizetype k = whole.size(); k >= 2 && !candidates.isEmpty(); --k) {
            qsizetype found = -1;
            for (const qsizetype at : candidates) {
                if (!sameEnd(view.parts.at(at), whole, k))
                    continue;
                if (found >= 0)
                    return -1; // two tracks for one end: a wrong one is worse than none
                found = at;
            }
            if (found >= 0) {
                *step = ResolveStep::End;
                return found;
            }
        }
        return -1;
    };

    ResolveStep step = ResolveStep::Missing;
    qsizetype at = search(index.m_whole, parts, relative, &step);
    if (at < 0) {
        // Step 4: the same two steps without the extensions.
        at = search(index.m_stems, withoutExtension(parts), withoutExtension(relative), &step);
        if (at >= 0)
            step = ResolveStep::Extension;
    }
    if (at < 0)
        return {};
    return {step, index.m_tracks.at(at)};
}

} // namespace tacetos::playlists
