// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "m3u.h"

#include <QTest>

// "Reading" and "Writing" of docs/specs/playlists.md section 12.

using namespace tacetos::playlists;

class TestPlaylistsM3u : public QObject
{
    Q_OBJECT

private slots:
    void lineEnds()
    {
        const QStringList expected{"a.mp3", "b.mp3", "c.mp3"};
        QCOMPARE(readPlaylistFile("a.mp3\nb.mp3\nc.mp3\n").entries(), expected);
        QCOMPARE(readPlaylistFile("a.mp3\r\nb.mp3\r\nc.mp3\r\n").entries(), expected);
        QCOMPARE(readPlaylistFile("a.mp3\rb.mp3\rc.mp3\r").entries(), expected);
        QCOMPARE(readPlaylistFile("a.mp3\nb.mp3\r\nc.mp3").entries(), expected);
        QVERIFY(readPlaylistFile(QByteArray()).lines.isEmpty());
        QVERIFY(readPlaylistFile("\n\r\n \t\n").lines.isEmpty());
    }

    // The same bytes are read the same way whatever the extension of the file.
    void encodings()
    {
        const QString name = QString::fromUtf8("\xC3\xA9t\xC3\xA9.mp3");
        QCOMPARE(readPlaylistFile("\xEF\xBB\xBF\xC3\xA9t\xC3\xA9.mp3\n").entries(),
                 QStringList{name});
        QCOMPARE(readPlaylistFile("\xC3\xA9t\xC3\xA9.mp3\n").entries(), QStringList{name});
        // A last byte that would start a UTF-8 sequence is not valid UTF-8 either.
        QCOMPARE(readPlaylistFile("caf\xE9").entries(),
                 QStringList{QString::fromUtf8("caf\xC3\xA9")});
        // Windows-1252: `é` as one byte, and a character that Latin-1 does not have.
        QCOMPARE(readPlaylistFile("\xE9t\xE9.mp3\n").entries(), QStringList{name});
        QCOMPARE(readPlaylistFile("\x80\x92.mp3").entries(),
                 QStringList{QString::fromUtf8("\xE2\x82\xAC\xE2\x80\x99.mp3")});
    }

    void commentsAndSpaces()
    {
        const PlaylistFile file =
            readPlaylistFile("#EXTM3U\n\n#EXTINF:12,A - B\n  a.mp3 \t \n # not a comment\nb.mp3\n");
        QCOMPARE(file.comments(), (QStringList{"#EXTM3U", "#EXTINF:12,A - B"}));
        QCOMPARE(file.entries(), (QStringList{"  a.mp3", " # not a comment", "b.mp3"}));
        QCOMPARE(file.lines.size(), qsizetype(5));
        QVERIFY(file.lines.at(1).comment);
        QVERIFY(!file.lines.at(2).comment);
    }

    void writeLibrary()
    {
        const QList<LibraryEntry> entries{
            {"Music/Rap/FR/Nova/Blue/01 Song A.mp3", "old text"},
            {"", "C:\\gone\\a.mp3"},
            {"Podcasts/Show/1.mp3", ""},
        };
        QCOMPARE(writeLibraryPlaylist(entries, "Playlists"),
                 QByteArray("#EXTM3U\n"
                            "../Music/Rap/FR/Nova/Blue/01 Song A.mp3\n"
                            "C:\\gone\\a.mp3\n"
                            "../Podcasts/Show/1.mp3\n"));
        QCOMPARE(
            writeLibraryPlaylist({{"Music/Rap/FR/Nova/Blue/01 Song A.mp3", ""}}, "Playlists/Sport"),
            QByteArray("#EXTM3U\n../../Music/Rap/FR/Nova/Blue/01 Song A.mp3\n"));
        QCOMPARE(writeLibraryPlaylist({}, "Playlists"), QByteArray("#EXTM3U\n"));
    }

    void missingKeptAsRead()
    {
        const QString text = QString::fromUtf8("  ..\\gone\\\xC3\xA9.mp3");
        const QByteArray bytes = writeLibraryPlaylist({{QString(), text}}, "Playlists");
        QCOMPARE(bytes, QByteArray("#EXTM3U\n  ..\\gone\\\xC3\xA9.mp3\n"));
        QCOMPARE(readPlaylistFile(bytes).entries(), QStringList{text});
    }

    void writeIpod()
    {
        QCOMPARE(writeIpodPlaylist({"Music/Rap/FR/Nova/Blue/01 Song A.mp3",
                                    "/Music/Rap/FR/Nova/Blue/02 Song B.mp3"}),
                 QByteArray("#EXTM3U\n#TACETOS\n"
                            "/Music/Rap/FR/Nova/Blue/01 Song A.mp3\n"
                            "/Music/Rap/FR/Nova/Blue/02 Song B.mp3\n"));
        QCOMPARE(writeIpodPlaylist({}), QByteArray("#EXTM3U\n#TACETOS\n"));
    }

    void appMark()
    {
        QVERIFY(hasAppMark(writeIpodPlaylist({"Music/a.mp3"})));
        QVERIFY(hasAppMark("#TACETOS\n/Music/a.mp3\n"));
        QVERIFY(hasAppMark("#EXTM3U\r\n#TACETOS\r\n"));
        QVERIFY(hasAppMark("#EXTM3U\n#TACETOS"));
        QVERIFY(!hasAppMark(""));
        QVERIFY(!hasAppMark("/Music/a.mp3\n"));
        QVERIFY(!hasAppMark("#EXTM3U\n/Music/a.mp3\n#TACETOS\n"));
        QVERIFY(!hasAppMark("#EXTM3U\n#TACETOS2\n"));
        QVERIFY(!hasAppMark("#EXTM3U\n #TACETOS\n"));
    }
};

QTEST_GUILESS_MAIN(TestPlaylistsM3u)
#include "tst_playlists_m3u.moc"
