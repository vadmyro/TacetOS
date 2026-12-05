// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "resolve.h"

#include <QElapsedTimer>
#include <QTest>

// "Resolving" of docs/specs/playlists.md section 12, on rows made by the test.

using namespace tacetos::playlists;
using tacetos::library::CachedTrack;
using tacetos::library::ReadStatus;

namespace {

CachedTrack row(const QString &path, const QString &area = "music",
                ReadStatus status = ReadStatus::Ok)
{
    CachedTrack track;
    track.path = path;
    track.area = area;
    track.info.status = status;
    return track;
}

const QString kRoot = "/home/me/Library";
const QString kBlue = "Music/Rap/FR/Nova/Blue/01 Song A.mp3";

TrackIndex library()
{
    return TrackIndex({
        row(kBlue),
        row("Music/Rap/FR/Nova/Red/01 Intro.mp3"),
        row("Music/Rock/Echo/Red/01 Intro.mp3"),
        row("Music/Jazz/Trio/Live/a.flac"),
        row("Music/Jazz/Trio/Studio/b.flac"),
        row("Music/Jazz/Trio/Studio/b.ogg"),
        row("Podcasts/Show/1.mp3", "podcasts"),
        row("Audiobooks/Book/1.mp3", "audiobooks"),
        row("To Add/New/new.mp3", "inbox"),
        row("Music/Bad/Album/broken.mp3", "music", ReadStatus::Unreadable),
        row("Music/Bad/Album/raw.aac", "music", ReadStatus::NoReader),
    });
}

} // namespace

class TestPlaylistsResolve : public QObject
{
    Q_OBJECT

private slots:
    void onlyTheTracksOfTheAreas() { QCOMPARE(library().size(), qsizetype(8)); }

    void steps_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("folder");
        QTest::addColumn<int>("step");
        QTest::addColumn<QString>("track");

        const auto add = [](const char *name, const QString &text, ResolveStep step,
                            const QString &track = {}, const QString &folder = "Playlists") {
            QTest::newRow(name) << text << folder << static_cast<int>(step) << track;
        };
        const auto exact = ResolveStep::Exact;
        const auto end = ResolveStep::End;
        const auto extension = ResolveStep::Extension;
        const auto missing = ResolveStep::Missing;

        add("relative", "../" + kBlue, exact, kBlue);
        add("relative from a subfolder", "../../" + kBlue, exact, kBlue, "Playlists/Sport");
        add("dots", "./.././Music/x/../Rap/FR/Nova/Blue/01 Song A.mp3", exact, kBlue);
        add("inside the root", kRoot + "/" + kBlue, exact, kBlue);
        add("root in another case", "/HOME/ME/library/" + kBlue, exact, kBlue);
        add("iPod path", "/" + kBlue, exact, kBlue);
        add("iPod path of a podcast", "/podcasts/show/1.mp3", exact, "Podcasts/Show/1.mp3");
        add("audiobook", "/Audiobooks/Book/1.mp3", exact, "Audiobooks/Book/1.mp3");
        add("volume prefix", "/<HDD0>/" + kBlue, exact, kBlue);
        add("volume prefix of another name", "/<Volume1>/" + kBlue, exact, kBlue);
        add("volume prefix with backslashes", "\\<HDD0>\\Podcasts\\Show\\1.mp3", exact,
            "Podcasts/Show/1.mp3");
        // Without digits it is a folder like another: only the end of the path matches.
        add("brackets without digits", "/<x>/" + kBlue, end, kBlue);
        add("drive letter", "C:/Music/Rap/FR/Nova/Blue/01 Song A.mp3", exact, kBlue);
        add("backslashes", "..\\Music\\Rap\\FR\\Nova\\Blue\\01 Song A.mp3", exact, kBlue);
        add("file address", "file://" + kRoot + "/Music/Rap/FR/Nova/Blue/01%20Song%20A.mp3", exact,
            kBlue);
        add("file address with a drive", "file:///C:/Music/Rap/FR/Nova/Blue/01%20Song%20A.mp3",
            exact, kBlue);
        add("letter case", "../MUSIC/rap/fr/NOVA/blue/01 song a.MP3", exact, kBlue);
        add("import from its folder", "Blue/01 Song A.mp3", end, kBlue, "/media/old/Lists");

        // Step 3, from the most parts down.
        add("end of many parts", "/mnt/x/Rap/FR/Nova/Blue/01 Song A.mp3", end, kBlue);
        add("end of three parts", "D:\\zik\\Echo\\Red\\01 Intro.mp3", end,
            "Music/Rock/Echo/Red/01 Intro.mp3");
        add("end of two parts", "/mnt/x/Blue/01 Song A.mp3", end, kBlue);
        add("renamed genre", "../Music/HipHop/FR/Nova/Red/01 Intro.mp3", end,
            "Music/Rap/FR/Nova/Red/01 Intro.mp3");
        add("two tracks for one end", "/mnt/x/Red/01 Intro.mp3", missing);
        add("the file name alone", "/mnt/x/01 Song A.mp3", missing);
        add("a bare name", "01 Song A.mp3", missing);
        add("part of a folder name", "/mnt/lue/01 Song A.mp3", missing);

        // Step 4.
        add("other extension, exact", "/Music/Jazz/Trio/Live/a.mp3", extension,
            "Music/Jazz/Trio/Live/a.flac");
        add("other extension, end", "/mnt/Live/a.mp3", extension, "Music/Jazz/Trio/Live/a.flac");
        add("other extension, two tracks", "/Music/Jazz/Trio/Studio/b.mp3", missing);
        add("same extension beats the stem", "/mnt/Studio/b.ogg", end,
            "Music/Jazz/Trio/Studio/b.ogg");

        add("inbox, exact", "../To Add/New/new.mp3", missing);
        add("inbox, end", "/mnt/New/new.mp3", missing);
        add("unreadable", "../Music/Bad/Album/broken.mp3", missing);
        add("unreadable, other extension", "/mnt/Album/broken.flac", missing);
        add("no reader", "../Music/Bad/Album/raw.aac", missing);
        add("an address", "http://example.org/stream", missing);
        add("nothing", "", missing);
    }

    void steps()
    {
        QFETCH(QString, text);
        QFETCH(QString, folder);
        QFETCH(int, step);
        QFETCH(QString, track);
        const Resolution result = resolveEntry(text, folder, kRoot, library());
        QCOMPARE(static_cast<int>(result.step), step);
        QCOMPARE(result.track, track);
        QCOMPARE(result.found(), !track.isEmpty());
    }

    void rootWithADriveLetter()
    {
        const Resolution result =
            resolveEntry("C:\\Users\\me\\Library\\Music\\Rap\\FR\\Nova\\Blue\\01 Song A.mp3",
                         "Playlists", "C:/Users/me/Library", library());
        QCOMPARE(static_cast<int>(result.step), static_cast<int>(ResolveStep::Exact));
        QCOMPARE(result.track, kBlue);
    }

    void tenThousandTracks()
    {
        QList<CachedTrack> rows;
        QStringList entries;
        for (int i = 0; i < 10000; ++i) {
            const QString end = QString("Artist %1/Album/%2.mp3").arg(i / 10).arg(i);
            rows.append(row("Music/Genre/" + end));
            // A third for each of the steps 2, 3 and 4.
            if (i % 3 == 0)
                entries.append("../Music/Genre/" + end);
            else if (i % 3 == 1)
                entries.append("/mnt/old/" + end);
            else
                entries.append("/mnt/old/" + end.chopped(3) + "flac");
        }
        QElapsedTimer timer;
        timer.start();
        const TrackIndex index(rows);
        int found = 0;
        for (const QString &entry : std::as_const(entries))
            found += resolveEntry(entry, "Playlists", kRoot, index).found() ? 1 : 0;
        const qint64 elapsed = timer.elapsed();
        QCOMPARE(found, 10000);
        // Under a second in a normal build; generous for a loaded CI runner.
        QVERIFY2(elapsed < 5000, qPrintable(QString::number(elapsed)));
    }
};

QTEST_GUILESS_MAIN(TestPlaylistsResolve)
#include "tst_playlists_resolve.moc"
