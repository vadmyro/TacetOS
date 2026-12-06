// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Rules" of docs/specs/sync.md section 17.9: pure, no ffmpeg.

#include "converter.h"
#include "convertrule.h"

#include <QTemporaryDir>
#include <QTest>

using namespace tacetos::sync;

namespace {

Probe probe(Codec codec, bool lossless = false)
{
    return {true, codec, lossless, 1000};
}

} // namespace

class TestSyncConvertRules : public QObject
{
    Q_OBJECT

private slots:
    void reasons()
    {
        const auto reason = [](const char *ext, const Probe &p, bool save) {
            return convertReason(QString::fromLatin1(ext), p, save);
        };
        for (const char *ext : {"mp3", "aac", "opus", "mpc"}) {
            QCOMPARE(reason(ext, {}, false), ConvertReason::None);
            QCOMPARE(reason(ext, {}, true), ConvertReason::None);
        }
        for (const char *ext : {"flac", "FLAC", "wav", "aif", "aiff", "ape"}) {
            QCOMPARE(reason(ext, {}, false), ConvertReason::None);
            QCOMPARE(reason(ext, {}, true), ConvertReason::SaveSpace);
        }
        for (const char *ext : {"m4a", "m4b"}) {
            QCOMPARE(reason(ext, probe(Codec::Aac), true), ConvertReason::None);
            QCOMPARE(reason(ext, probe(Codec::Alac), false), ConvertReason::None);
            QCOMPARE(reason(ext, probe(Codec::Alac), true), ConvertReason::SaveSpace);
            QCOMPARE(reason(ext, probe(Codec::Unknown), false), ConvertReason::NotRead);
        }
        for (const char *ext : {"ogg", "oga"}) {
            QCOMPARE(reason(ext, probe(Codec::Vorbis), true), ConvertReason::None);
            QCOMPARE(reason(ext, probe(Codec::Flac), false), ConvertReason::NotRead);
        }
        for (Codec codec : {Codec::Wma1, Codec::Wma2, Codec::Wma9Pro})
            QCOMPARE(reason("wma", probe(codec), true), ConvertReason::None);
        // Unknown is what TagLib says of WMA Voice.
        for (Codec codec : {Codec::Wma9Lossless, Codec::Unknown})
            QCOMPARE(reason("wma", probe(codec), false), ConvertReason::NotRead);
        QCOMPARE(reason("wv", probe(Codec::Unknown, true), true), ConvertReason::SaveSpace);
        QCOMPARE(reason("wv", probe(Codec::Unknown, true), false), ConvertReason::None);
        QCOMPARE(reason("wv", probe(Codec::Unknown, false), true), ConvertReason::None);
        QVERIFY(needsProbe(QStringLiteral("WMA"), false));
        QVERIFY(needsProbe(QStringLiteral("wv"), true));
        QVERIFY(!needsProbe(QStringLiteral("wv"), false));
        QVERIFY(!needsProbe(QStringLiteral("flac"), true));
    }

    void unopenedFileIsSentAsItIs()
    {
        QTemporaryDir dir;
        for (const char *ext : {"m4a", "ogg", "wma", "wv"}) {
            QFile file(dir.filePath(QStringLiteral("broken.") + QLatin1String(ext)));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("not audio");
            file.close();
            const Probe p = probeFile(file.fileName());
            // TagLib takes any bytes for WavPack, but does not call them lossless.
            if (QLatin1String(ext) != QLatin1String("wv"))
                QVERIFY2(!p.opened, ext);
            QCOMPARE(convertReason(QLatin1String(ext), p, true), ConvertReason::None);
        }
    }

    void names()
    {
        QCOMPARE(ipodName(QStringLiteral("Music/A.b/01 Title.FlaC")),
                 QStringLiteral("Music/A.b/01 Title.mp3"));
        // The file sent as it is wins, whatever the letter case.
        QCOMPARE(convertClashes({{QStringLiteral("Music/Song.flac"), true},
                                 {QStringLiteral("Music/SONG.MP3"), false}}),
                 QSet<QString>{QStringLiteral("Music/Song.flac")});
        // Between two converted files, the first path wins.
        QCOMPARE(convertClashes({{QStringLiteral("Music/Song.wma"), true},
                                 {QStringLiteral("Music/Song.flac"), true}}),
                 QSet<QString>{QStringLiteral("Music/Song.wma")});
        QVERIFY(convertClashes({{QStringLiteral("Music/A/Song.flac"), true},
                                {QStringLiteral("Music/B/Song.mp3"), false}})
                    .isEmpty());
    }

    void arguments()
    {
        const auto line = [](int rate, int channels) {
            return ffmpegArguments(QStringLiteral("/in a.flac"), QStringLiteral("/out"), rate,
                                   channels)
                .join(QLatin1Char('|'));
        };
        const QString start = QStringLiteral(
            "-nostdin|-hide_banner|-loglevel|error|-y|-i|/in a.flac|-map|0:a:0|-map_metadata|-1|"
            "-map_chapters|-1|-vn|-sn|-dn|-c:a|libmp3lame|-q:a|2|");
        const QString end = QStringLiteral("-id3v2_version|0|-write_xing|1|-f|mp3|/out");
        QCOMPARE(line(44100, 2), start + end);
        QCOMPARE(line(48000, 1), start + end);
        QCOMPARE(line(88200, 2), start + QStringLiteral("-ar|44100|") + end);
        QCOMPARE(line(96000, 2), start + QStringLiteral("-ar|48000|") + end);
        QCOMPARE(line(192000, 6), start + QStringLiteral("-ar|48000|-ac|2|") + end);
    }

    void estimate()
    {
        QCOMPARE(estimateSize(60000, 5), qint64(1500000 + 256 * 1024));
        QCOMPARE(estimateSize(0, 5), qint64(5));
    }

    void command()
    {
        const auto onLinux = [](const char *text) {
            return installCommand(HostSystem::Linux, QString::fromLatin1(text));
        };
        QCOMPARE(onLinux("ID=fedora\n"), QStringLiteral("sudo dnf install ffmpeg-free"));
        QCOMPARE(onLinux("ID=debian\n"), QStringLiteral("sudo apt install ffmpeg"));
        QCOMPARE(onLinux("ID=pop\nID_LIKE=\"ubuntu debian\"\n"),
                 QStringLiteral("sudo apt install ffmpeg"));
        QCOMPARE(onLinux("ID=arch\n"), QStringLiteral("sudo pacman -S ffmpeg"));
        QCOMPARE(onLinux("ID=void\n"), QString());
        QCOMPARE(installCommand(HostSystem::MacOs, {}), QStringLiteral("brew install ffmpeg"));
        QCOMPARE(installCommand(HostSystem::Windows, {}),
                 QStringLiteral("winget install --id Gyan.FFmpeg"));
    }
};

QTEST_GUILESS_MAIN(TestSyncConvertRules)
#include "tst_sync_convert_rules.moc"
