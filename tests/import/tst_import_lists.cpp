// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "importconstants.h"
#include "listreader.h"

#include <QtTest>

using namespace tacetos::import;

class TestImportLists : public QObject
{
    Q_OBJECT

private slots:
    void exportifyEnglish()
    {
        const QByteArray csv = "\"Track URI\",\"Track Name\",\"Album Name\",\"Artist "
                               "Name(s)\",\"Track Duration (ms)\"\n"
                               "\"spotify:track:1\",\"Song A\",\"Blue\",\"Nova, Mira\",\"201000\"\n"
                               "\"spotify:track:2\",\"\",\"\",\"\",\"\"\n"
                               "\"spotify:track:3\",\"Song \"\"B\"\"\",\"Red\",\"Tyler\\, The "
                               "Creator, Kali Uchis\",\"x\"\n";
        const ListReadResult r = readListBytes(csv, QStringLiteral("summer_2026.csv"));
        QVERIFY(r.ok());
        QCOMPARE(r.lists.size(), 1);
        const ParsedList &list = r.lists.first();
        QCOMPARE(list.name, QStringLiteral("summer_2026"));
        QCOMPARE(list.source, QStringLiteral("summer_2026.csv"));
        QCOMPARE(list.kind, ListKind::Exportify);
        QCOMPARE(list.entries.size(), 2);
        QCOMPARE(list.entries[0].title, QStringLiteral("Song A"));
        QCOMPARE(list.entries[0].artists, (QStringList{"Nova", "Mira"}));
        QCOMPARE(list.entries[0].album, QStringLiteral("Blue"));
        QCOMPARE(list.entries[0].durationMs, qint64(201000));
        QCOMPARE(list.entries[1].title, QStringLiteral("Song \"B\""));
        QCOMPARE(list.entries[1].artists, (QStringList{"Tyler, The Creator", "Kali Uchis"}));
        QCOMPARE(list.entries[1].durationMs, qint64(0));
    }

    void exportifyFrench()
    {
        const QByteArray csv =
            QStringLiteral("\"Nom du titre\",\"Nom(s) de l'artiste\",\"Nom de l'album\","
                           "\"Durée du titre (ms)\"\n\"Chanson\",\"Léa\",\"Bleu\",\"1000\"\n")
                .toUtf8();
        const ListReadResult r = readListBytes(csv, QStringLiteral("liste.csv"));
        QVERIFY(r.ok());
        QCOMPARE(r.lists.first().kind, ListKind::Exportify);
        QCOMPARE(r.lists.first().entries.first().artists, QStringList{QStringLiteral("Léa")});
    }

    void exportifyAllLanguages()
    {
        const QList<QStringList> headers = {
            {"Track-Name", "Künstlername(n)"},
            {"Nombre de la canción", "Nombre(s) del artista"},
            {"Nome della traccia", "Nome dell'artista"},
            {"Nome da faixa", "Nome(s) do artista"},
            {"Nummernaam", "Naam van artiest"},
            {"Låtens namn", "Artistens namn"},
            {"Parça Adı", "Sanatçı Adı"},
            {"Όνομα κομματιού", "Όνομα/τα καλλιτέχνη"},
            {"اسم الأغنية", "أسماء الفنانين"},
            {"トラック名", "アーティスト名"},
            {"曲目名称", "艺人名称"},
            {"曲目名稱", "藝人名稱"},
            {"歌名", "Artist 名"},
        };
        for (const QStringList &h : headers) {
            const QByteArray csv = (QLatin1Char('"') + h[0] + QLatin1String("\",\"") + h[1] +
                                    QLatin1String("\"\n\"T\",\"A\"\n"))
                                       .toUtf8();
            const ListReadResult r = readListBytes(csv, QStringLiteral("x.csv"));
            QVERIFY2(r.ok(), qPrintable(h[0]));
            QCOMPARE(r.lists.first().kind, ListKind::Exportify);
            QCOMPARE(r.lists.first().entries.first().title, QStringLiteral("T"));
        }
    }

    void albumArtistColumnIsNotTheArtist()
    {
        const ListReadResult r =
            readListBytes("Track Name,Album Artist Name(s),Artist Name(s)\nS,Wrong,Right\n",
                          QStringLiteral("a.csv"));
        QVERIFY(r.ok());
        QCOMPARE(r.lists.first().entries.first().artists, QStringList{QStringLiteral("Right")});
    }

    void semicolonBomCrLf()
    {
        const QByteArray csv = "\xEF\xBB\xBF"
                               "Titre;Artiste;Album\r\nSong;Nova & Mira;Blue\r\n\r\nShort\r\n";
        const ListReadResult r = readListBytes(csv, QStringLiteral("f.csv"));
        QVERIFY(r.ok());
        const ParsedList &list = r.lists.first();
        QCOMPARE(list.kind, ListKind::Csv);
        QCOMPARE(list.entries.size(), 2);
        QCOMPARE(list.entries[0].artists, QStringList{QStringLiteral("Nova & Mira")});
        QCOMPARE(list.entries[1].title, QStringLiteral("Short"));
        QVERIFY(list.entries[1].artists.isEmpty());
    }

    void windows1252()
    {
        const QByteArray csv = "Title,Artist\nCaf\xE9 It\x92s,Beyonc\xE9\n";
        const ListReadResult r = readListBytes(csv, QStringLiteral("w.csv"));
        QVERIFY(r.ok());
        QCOMPARE(r.lists.first().entries.first().title, QStringLiteral("Café It’s"));
        QCOMPARE(r.lists.first().entries.first().artists, QStringList{QStringLiteral("Beyoncé")});
        QCOMPARE(decodeListBytes("\x81"), QString(QChar(0x81)));
    }

    void utf16()
    {
        const QString text = QStringLiteral("Title,Artist\nSong,Nova\n");
        QByteArray le("\xFF\xFE");
        for (const QChar c : text) {
            le.append(char(c.unicode() & 0xFF));
            le.append(char(c.unicode() >> 8));
        }
        const ListReadResult r = readListBytes(le, QStringLiteral("u.csv"));
        QVERIFY(r.ok());
        QCOMPARE(r.lists.first().entries.first().title, QStringLiteral("Song"));
    }

    void otherNames()
    {
        const ListReadResult r = readListBytes(
            "Song,Artists,Album Title,Duration_ms\nA,\"X, Y\",Al,5000\n", QStringLiteral("o.csv"));
        QVERIFY(r.ok());
        QCOMPARE(r.lists.first().kind, ListKind::Csv);
        QCOMPARE(r.lists.first().entries.first().artists, QStringList{QStringLiteral("X, Y")});
        QCOMPARE(r.lists.first().entries.first().durationMs, qint64(5000));
    }

    void shortLineGivesEmptyCells()
    {
        const ListReadResult r =
            readListBytes("Title,Artist,Album\nSong\n", QStringLiteral("s.csv"));
        QVERIFY(r.ok());
        QCOMPARE(r.lists.first().entries.first().album, QString());
    }

    void albumsExportIsRefused()
    {
        const ListReadResult r =
            readListBytes("Album Name,Artist Name(s),Release Date\nBlue,Nova,2020\n",
                          QStringLiteral("albums.csv"));
        QCOMPARE(r.refusal, QStringLiteral("unknown-columns"));
        QVERIFY(listRefusalText(r.refusal, QStringLiteral("albums.csv"))
                    .contains(QLatin1String("albums.csv")));
    }

    void textFormat()
    {
        const QByteArray text = "# my list\n"
                                "\n"
                                "Nova - Song A\n"
                                "12. Mira - Song - Remastered 2011\n"
                                "3) Zed \xE2\x80\x93 Dash Song\n"
                                "Q \xE2\x80\x94 Em Song\n"
                                "Only a title\n"
                                "12 Not - Numbered\n";
        const ListReadResult r = readListBytes(text, QStringLiteral("mine.txt"));
        QVERIFY(r.ok());
        const ParsedList &list = r.lists.first();
        QCOMPARE(list.kind, ListKind::Text);
        QCOMPARE(list.name, QStringLiteral("mine"));
        QCOMPARE(list.entries.size(), 6);
        QCOMPARE(list.entries[0].artists, QStringList{QStringLiteral("Nova")});
        QCOMPARE(list.entries[1].title, QStringLiteral("Song - Remastered 2011"));
        QCOMPARE(list.entries[2].title, QStringLiteral("Dash Song"));
        QCOMPARE(list.entries[3].artists, QStringList{QStringLiteral("Q")});
        QCOMPARE(list.entries[4].title, QStringLiteral("Only a title"));
        QVERIFY(list.entries[4].artists.isEmpty());
        QCOMPARE(list.entries[5].artists, QStringList{QStringLiteral("12 Not")});
    }

    void emptyFileIsRefused()
    {
        QCOMPARE(readListBytes("", QStringLiteral("e.txt")).refusal, QStringLiteral("no-tracks"));
        QCOMPARE(readListBytes("# only a comment\n", QStringLiteral("e.txt")).refusal,
                 QStringLiteral("no-tracks"));
        QCOMPARE(readListBytes("Title,Artist\n", QStringLiteral("e.csv")).refusal,
                 QStringLiteral("no-tracks"));
    }

    void tooBig()
    {
        QByteArray big(int(kListMaxBytes) + 1, 'a');
        QCOMPARE(readListBytes(big, QStringLiteral("b.txt")).refusal, QStringLiteral("too-big"));
    }

    void tooManyEntries()
    {
        QByteArray text;
        for (int i = 0; i < kListMaxEntries + 5; ++i)
            text += "A - T" + QByteArray::number(i) + "\n";
        const ListReadResult r = readListBytes(text, QStringLiteral("many.txt"));
        QVERIFY(r.ok());
        QVERIFY(r.truncated);
        QCOMPARE(r.lists.first().entries.size(), kListMaxEntries);
        QVERIFY(listTruncatedText(kListMaxEntries).contains(QString::number(kListMaxEntries)));
    }

    void tsvWithPlaylistColumn()
    {
        const QByteArray tsv =
            "Destination (To Add/)\tArtiste\tTitre\tAlbum\tListe\tPlaylist\tURL\n"
            "?\tNova\tSong A\tBlue\tliked\tFavorites\thttps://x\n"
            "Rock/US\tMira\tSong B\tMira\tchill\tChill\thttps://y\n"
            "?\tNova\tSong C\tBlue\tliked\tFavorites\thttps://z\n"
            "?\tZed\tSong D\t\tx\t\thttps://w\n";
        const ListReadResult r = readListBytes(tsv, QStringLiteral("mine.tsv"));
        QVERIFY(r.ok());
        QCOMPARE(r.lists.size(), 3);
        QCOMPARE(r.lists[0].name, QStringLiteral("Favorites"));
        QCOMPARE(r.lists[0].entries.size(), 2);
        QCOMPARE(r.lists[0].kind, ListKind::Tsv);
        QCOMPARE(r.lists[1].name, QStringLiteral("Chill"));
        QCOMPARE(r.lists[2].name, QStringLiteral("mine"));
        QCOMPARE(r.lists[2].entries.first().title, QStringLiteral("Song D"));
        QCOMPARE(r.lists[2].source, QStringLiteral("mine.tsv"));
    }

    void fileReading()
    {
        QTemporaryDir dir;
        QFile f(dir.filePath(QStringLiteral("l.txt")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("Nova - Song\n");
        f.close();
        QVERIFY(readListFile(f.fileName()).ok());
        QCOMPARE(readListFile(dir.filePath(QStringLiteral("none.txt"))).refusal,
                 QStringLiteral("unreadable"));
    }
};

QTEST_GUILESS_MAIN(TestImportLists)
#include "tst_import_lists.moc"
