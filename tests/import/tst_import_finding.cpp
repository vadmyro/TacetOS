// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "artisttable.h"
#include "findmatch.h"

#include <QElapsedTimer>
#include <QtTest>

using namespace tacetos::import;
using tacetos::library::CachedTrack;
using tacetos::library::ReadStatus;

namespace {

CachedTrack track(const QString &path, const QString &title, const QString &artist,
                  const QString &album = {}, qint64 durationMs = 200000)
{
    CachedTrack t;
    t.path = path;
    t.area = QStringLiteral("music");
    t.info.status = ReadStatus::Ok;
    t.info.title = title;
    t.info.artist = artist;
    t.info.album = album;
    t.info.durationMs = durationMs;
    return t;
}

ListEntry entry(const QString &title, const QStringList &artists, const QString &album = {},
                qint64 durationMs = 200000)
{
    ListEntry e;
    e.title = title;
    e.artists = artists;
    e.album = album;
    e.durationMs = durationMs;
    return e;
}

FindResult one(const ListEntry &e, const QList<CachedTrack> &tracks, bool exact = false)
{
    FindOptions options;
    options.exactNames = exact;
    return findTracks({e}, tracks, options).first();
}

} // namespace

class TestImportFinding : public QObject
{
    Q_OBJECT

private slots:
    void titleKeys()
    {
        QString version;
        QCOMPARE(titleKey(QStringLiteral("Don't Stop"), &version), QStringLiteral("don t stop"));
        QCOMPARE(titleKey(QStringLiteral("Don’t Stop")), QStringLiteral("don t stop"));
        QCOMPARE(titleKey(QStringLiteral("Café"), &version), QStringLiteral("cafe"));
        for (const char *neutral :
             {"Song - Remastered 2011", "Song (2009 Remaster)", "Song - Single Version",
              "Song - Original Mix", "Song [Explicit]", "Song (Deluxe Edition)"}) {
            QCOMPARE(titleKey(QString::fromLatin1(neutral), &version), QStringLiteral("song"));
            QVERIFY2(version.isEmpty(), neutral);
        }
        QCOMPARE(titleKey(QStringLiteral("Song - Live"), &version), QStringLiteral("song"));
        QCOMPARE(version, QStringLiteral("live"));
        titleKey(QStringLiteral("Song (Acoustic)"), &version);
        QCOMPARE(version, QStringLiteral("acoustic"));
        titleKey(QStringLiteral("Song - Radio Edit"), &version);
        QCOMPARE(version, QStringLiteral("edit radio"));
        titleKey(QStringLiteral("Song (Remix)"), &version);
        QCOMPARE(version, QStringLiteral("remix"));
        titleKey(QStringLiteral("Song - Live (2009)"), &version);
        QCOMPARE(version, QStringLiteral("live"));
        QStringList guests;
        QCOMPARE(titleKey(QStringLiteral("Song (feat. Mira)"), &version, &guests),
                 QStringLiteral("song"));
        QCOMPARE(guests, QStringList{QStringLiteral("mira")});
        QCOMPARE(titleKey(QStringLiteral("Song ft. Mira")), QStringLiteral("song"));
        QCOMPARE(titleKey(QStringLiteral("Me & You")), QStringLiteral("me and you"));
        QVERIFY(titleKey(QStringLiteral("???")).isEmpty());
    }

    void artistKeysCases()
    {
        const QSet<QString> weeknd = artistKeys({QStringLiteral("The Weeknd")}, true, nullptr);
        QCOMPARE(weeknd, artistKeys({QStringLiteral("Weeknd")}, true, nullptr));
        const QSet<QString> sg = artistKeys({QStringLiteral("Simon & Garfunkel")}, true, nullptr);
        QVERIFY(sg.contains(QStringLiteral("simon and garfunkel")));
        QVERIFY(sg.contains(QStringLiteral("simon")));
        QVERIFY(sg.contains(QStringLiteral("garfunkel")));
        QCOMPARE(artistKeys({QStringLiteral("Simon & Garfunkel")}, false, nullptr).size(), 1);
        const QSet<QString> feat = artistKeys({QStringLiteral("Nova feat. Mira")}, true, nullptr);
        QVERIFY(feat.contains(QStringLiteral("nova")) && feat.contains(QStringLiteral("mira")));

        const tacetos::library::ArtistTable table =
            tacetos::library::ArtistTable::parse("Tyler, The Creator\tRap/English\n");
        const QSet<QString> tyler =
            artistKeys({QStringLiteral("Tyler, The Creator")}, true, &table);
        QVERIFY(tyler.contains(QStringLiteral("tyler the creator")));
        QVERIFY(!tyler.contains(QStringLiteral("tyler")));
        QVERIFY(artistKeys({QStringLiteral("Tyler, The Creator")}, true, nullptr)
                    .contains(QStringLiteral("tyler")));
    }

    void tableOfStates()
    {
        const QList<CachedTrack> tracks = {
            track("Music/a.mp3", "Song", "Nova", "Blue", 200000),
            track("Music/b.mp3", "Other", "Nova", "Blue", 200000),
            track("Music/c.mp3", "Live Thing - Live", "Mira", "Red", 200000),
            track("Music/d.mp3", "Solo", "Zed", "Z", 100000),
        };
        // 2: found (a duration 3 s away, or not known)
        FindResult r = one(entry("Song", {"Nova"}, "", 203000), tracks);
        QCOMPARE(r.state, FindState::Found);
        QCOMPARE(r.path, QStringLiteral("Music/a.mp3"));
        QCOMPARE(one(entry("Song", {"Nova"}, "", 0), tracks).state, FindState::Found);
        QCOMPARE(one(entry("Song (Remastered 2011)", {"nova"}), tracks).state, FindState::Found);
        // 3: other duration
        r = one(entry("Song", {"Nova"}, "", 260000), tracks);
        QCOMPARE(r.state, FindState::ToCheck);
        QCOMPARE(r.reason, FindReason::OtherDuration);
        QCOMPARE(findReasonName(r.reason), QStringLiteral("other-duration"));
        // 4: other version
        r = one(entry("Live Thing", {"Mira"}), tracks);
        QCOMPARE(r.state, FindState::ToCheck);
        QCOMPARE(r.reason, FindReason::OtherVersion);
        QCOMPARE(r.trackTitle, QStringLiteral("Live Thing - Live"));
        // 5: no artist
        r = one(entry("Solo", {}), tracks);
        QCOMPARE(r.state, FindState::ToCheck);
        QCOMPARE(r.reason, FindReason::NoArtist);
        // 6: missing (title, or artist, differs)
        QCOMPARE(one(entry("Nothing", {"Nova"}), tracks).state, FindState::Missing);
        QCOMPARE(one(entry("Song", {"Someone"}), tracks).state, FindState::Missing);
        QCOMPARE(one(entry("Nothing", {}), tracks).state, FindState::Missing);
        // 5 with more than 3 candidates
        QList<CachedTrack> many;
        for (int i = 0; i < 4; ++i)
            many.append(
                track(QStringLiteral("Music/%1.mp3").arg(i), "Same", QStringLiteral("A%1").arg(i)));
        QCOMPARE(one(entry("Same", {}), many).state, FindState::Missing);
    }

    void bestOfSeveral()
    {
        const QList<CachedTrack> tracks = {
            track("Music/z.mp3", "Song", "Nova", "Other Album", 200000),
            track("Music/b.mp3", "Song", "Nova", "Blue", 204000),
            track("Music/c.mp3", "Song", "Nova", "Blue", 201000),
        };
        // the album first, then the duration, then the path
        QCOMPARE(one(entry("Song", {"Nova"}, "Blue", 200000), tracks).path,
                 QStringLiteral("Music/c.mp3"));
        QCOMPARE(one(entry("Song", {"Nova"}, "", 200000), tracks).path,
                 QStringLiteral("Music/z.mp3"));
        const QList<CachedTrack> same = {track("Music/y.mp3", "Song", "Nova"),
                                         track("Music/x.mp3", "Song", "Nova")};
        QCOMPARE(one(entry("Song", {"Nova"}), same).path, QStringLiteral("Music/x.mp3"));
    }

    void choicesAndNotThis()
    {
        const QList<CachedTrack> tracks = {track("Music/a.mp3", "Song", "Nova"),
                                           track("Music/b.mp3", "Other", "Zed")};
        ListEntry e = entry("Song", {"Nova"});
        e.chosen = QStringLiteral("Music/b.mp3");
        FindResult r = one(e, tracks);
        QCOMPARE(r.state, FindState::Found);
        QCOMPARE(r.path, QStringLiteral("Music/b.mp3"));
        // a chosen track gone: ignored
        e.chosen = QStringLiteral("Music/gone.mp3");
        QCOMPARE(one(e, tracks).path, QStringLiteral("Music/a.mp3"));
        // not this one
        e.chosen.clear();
        e.notThis = {QStringLiteral("Music/a.mp3")};
        QCOMPARE(one(e, tracks).state, FindState::Missing);
    }

    void unreadableTracksAreIgnored()
    {
        CachedTrack t = track("Music/a.mp3", "Song", "Nova");
        t.info.status = ReadStatus::Unreadable;
        QCOMPARE(one(entry("Song", {"Nova"}), {t}).state, FindState::Missing);
    }

    void exportifyKeepsNamesWhole()
    {
        const QList<CachedTrack> tracks = {track("Music/a.mp3", "Song", "Simon")};
        QCOMPARE(one(entry("Song", {"Simon & Garfunkel"}), tracks, false).state, FindState::Found);
        QCOMPARE(one(entry("Song", {"Simon & Garfunkel"}), tracks, true).state, FindState::Missing);
    }

    void tenThousandTracksThousandEntries()
    {
        QList<CachedTrack> tracks;
        for (int i = 0; i < 10000; ++i)
            tracks.append(track(QStringLiteral("Music/%1.mp3").arg(i),
                                QStringLiteral("Title %1 (Live)").arg(i % 5000),
                                QStringLiteral("Artist %1").arg(i % 300),
                                QStringLiteral("Album %1").arg(i % 700)));
        QList<ListEntry> entries;
        for (int i = 0; i < 1000; ++i)
            entries.append(entry(QStringLiteral("Title %1").arg(i * 3),
                                 {QStringLiteral("Artist %1").arg(i % 300)}));
        QElapsedTimer timer;
        timer.start();
        const QList<FindResult> results = findTracks(entries, tracks);
        QVERIFY2(timer.elapsed() < 1000, qPrintable(QString::number(timer.elapsed())));
        QCOMPARE(results.size(), 1000);
        int placed = 0;
        for (const FindResult &r : results)
            placed += r.state != FindState::Missing;
        QVERIFY(placed > 0);
    }
};

QTEST_GUILESS_MAIN(TestImportFinding)
#include "tst_import_finding.moc"
