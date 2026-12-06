// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Converter" of docs/specs/sync.md section 17.9, on files of one second made by ffmpeg.

#include "converter.h"
#include "tagfile.h"
#include "tags.h"

#include <QBuffer>
#include <QDir>
#include <QImage>
#include <QImageWriter>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include <cstdio>
#include <flacfile.h>
#include <tpropertymap.h>

using namespace tacetos;
using namespace tacetos::sync;

namespace {

QByteArray picture(const char *format, bool progressive = false)
{
    QImage image(16, 16, QImage::Format_RGB32);
    image.fill(Qt::red);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter writer(&buffer, format);
    writer.setProgressiveScanWrite(progressive);
    writer.write(image);
    return bytes;
}

} // namespace

class TestSyncConverter : public QObject
{
    Q_OBJECT

public:
    explicit TestSyncConverter(const Converter &converter) : m_converter(converter) {}

private:
    Converter m_converter;
    QTemporaryDir m_dir;

    QString path(const QString &name) const { return m_dir.filePath(name); }
    QString cacheFolder() const { return path(QStringLiteral("cache")); }

    // One second of a tone; `options` are those of the output.
    bool make(const QString &name, const QString &options)
    {
        QStringList arguments = QStringLiteral("-nostdin -loglevel error -y -f lavfi -i "
                                               "sine=frequency=440:duration=1")
                                    .split(QLatin1Char(' '));
        arguments << options.split(QLatin1Char(' ')) << path(name);
        return QProcess::execute(m_converter.program, arguments) == 0;
    }

    // A FLAC with this picture, converted; the cover of the MP3.
    QByteArray coverOf(const QString &name, const QByteArray &cover, const char *mime)
    {
        if (!make(name, QStringLiteral("-c:a flac")))
            return {};
        {
#ifdef Q_OS_WIN
            const std::wstring wide = path(name).toStdWString();
            TagLib::FLAC::File flac(wide.c_str());
#else
            const QByteArray file = QFile::encodeName(path(name));
            TagLib::FLAC::File flac(file.constData());
#endif
            auto *block = new TagLib::FLAC::Picture; // owned by the file
            block->setType(TagLib::FLAC::Picture::FrontCover);
            block->setMimeType(mime);
            block->setData(
                TagLib::ByteVector(cover.constData(), static_cast<unsigned int>(cover.size())));
            flac.addPicture(block);
            if (!flac.save())
                return {};
        }
        ConvertCache cache(cacheFolder());
        const ConvertResult result = convertFile(m_converter, m_dir.path(), name, cache);
        if (result.status != ConvertStatus::Done)
            return {};
        return library::readEmbeddedPicture(cache.filePath(result.key));
    }

private slots:
    void probes()
    {
        QVERIFY(make(QStringLiteral("alac.m4a"), QStringLiteral("-c:a alac")));
        QVERIFY(make(QStringLiteral("aac.m4a"), QStringLiteral("-c:a aac")));
        QVERIFY(make(QStringLiteral("flac.oga"), QStringLiteral("-c:a flac -f ogg")));
        QVERIFY(make(QStringLiteral("flac.ogg"), QStringLiteral("-c:a flac -f ogg")));
        QCOMPARE(probeFile(path(QStringLiteral("alac.m4a"))).codec, Codec::Alac);
        QCOMPARE(probeFile(path(QStringLiteral("aac.m4a"))).codec, Codec::Aac);
        for (const char *name : {"flac.oga", "flac.ogg"}) {
            const Probe probe = probeFile(path(QLatin1String(name)));
            QVERIFY2(probe.opened, name);
            QCOMPARE(probe.codec, Codec::Flac);
        }
        // ffmpeg does not write the length of an Ogg FLAC: only MP4 is checked for it.
        QVERIFY(probeFile(path(QStringLiteral("alac.m4a"))).durationMs > 500);
    }

    void tagsCoverAndTime()
    {
        const QString name = QStringLiteral("tags.flac");
        QVERIFY(!coverOf(name, picture("png"), "image/png").isEmpty());
        {
            const auto file = library::openTagFile(path(name));
            TagLib::PropertyMap map;
            const auto set = [&map](const char *key, const char *value) {
                map[key].append(TagLib::String(value, TagLib::String::UTF8));
            };
            set("TITLE", "Title \xC3\xA9");
            set("ARTIST", "Artist");
            set("ALBUMARTIST", "Album artist");
            set("ALBUM", "Album");
            set("TRACKNUMBER", "3/12");
            set("DISCNUMBER", "1/2");
            set("DATE", "2001");
            set("GENRE", "Rap");
            set("COMPOSER", "Composer");
            set("GROUPING", "Calm");
            set("GROUPING", "Night");
            file->setProperties(map);
            QVERIFY(file->save());
        }
        QFile source(path(name));
        QVERIFY(source.open(QIODevice::ReadWrite));
        QVERIFY(source.setFileTime(QDateTime::fromMSecsSinceEpoch(1000000000000),
                                   QFileDevice::FileModificationTime));
        source.close();

        ConvertCache cache(cacheFolder());
        const ConvertResult result = convertFile(m_converter, m_dir.path(), name, cache);
        QCOMPARE(result.status, ConvertStatus::Done);
        const QString mp3 = cache.filePath(result.key);
        const library::TrackInfo from = library::readTrack(path(name));
        const library::TrackInfo to = library::readTrack(mp3);
        QCOMPARE(to.title, from.title);
        QCOMPARE(to.artist, from.artist);
        QCOMPARE(to.albumArtist, from.albumArtist);
        QCOMPARE(to.album, from.album);
        QCOMPARE(to.track, from.track);
        QCOMPARE(to.disc, from.disc);
        QCOMPARE(to.year, 2001);
        QCOMPARE(to.genre, from.genre);
        QCOMPARE(to.composer, from.composer);
        QCOMPARE(to.grouping, QStringList({QStringLiteral("Calm"), QStringLiteral("Night")}));
        QVERIFY(isBaselineJpeg(library::readEmbeddedPicture(mp3)));

        QFile copy(mp3);
        QVERIFY(copy.open(QIODevice::ReadOnly));
        const QByteArray bytes = copy.readAll();
        QVERIFY(bytes.startsWith(QByteArray("ID3\x03", 4))); // ID3v2.3
        QVERIFY(bytes.contains("TIT1"));
        QCOMPARE(QFileInfo(mp3).lastModified().toMSecsSinceEpoch(), 1000000000000);

        QCOMPARE(result.size, QFileInfo(mp3).size());
        ConvertCache again(cacheFolder());
        again.load();
        QCOMPARE(again.entry(result.key).size, result.size);
    }

    void jpegCovers()
    {
        const QByteArray progressive = picture("jpeg", true);
        QVERIFY(!isBaselineJpeg(progressive));
        const QByteArray written =
            coverOf(QStringLiteral("progressive.flac"), progressive, "image/jpeg");
        QVERIFY(isBaselineJpeg(written));
        const QByteArray baseline = picture("jpeg");
        QVERIFY(isBaselineJpeg(baseline));
        QCOMPARE(coverOf(QStringLiteral("baseline.flac"), baseline, "image/jpeg"), baseline);
    }

    void highRateAndChannels()
    {
        QVERIFY(make(QStringLiteral("big.flac"), QStringLiteral("-ar 96000 -ac 6 -c:a flac")));
        ConvertCache cache(cacheFolder());
        const ConvertResult result =
            convertFile(m_converter, m_dir.path(), QStringLiteral("big.flac"), cache);
        QCOMPARE(result.status, ConvertStatus::Done);
        const library::TrackInfo info = library::readTrack(cache.filePath(result.key));
        QCOMPARE(info.sampleRate, 48000);
        QCOMPARE(info.channels, 2);
    }

    void failures()
    {
        const QString name = QStringLiteral("stop.flac");
        QVERIFY(make(name, QStringLiteral("-c:a flac")));
        ConvertCache cache(cacheFolder());

        ConvertOptions stop;
        stop.stop = [] { return true; };
        ConvertResult result = convertFile(m_converter, m_dir.path(), name, cache, stop);
        QCOMPARE(result.status, ConvertStatus::Stopped);
        QVERIFY(!QFile::exists(cache.partPath(result.key)));
        QVERIFY(!cache.hasFile(result.key));

        ConvertOptions late;
        late.timeoutMs = 0;
        result = convertFile(m_converter, m_dir.path(), name, cache, late);
        QCOMPARE(result.status, ConvertStatus::Failed);
        QCOMPARE(result.error, QStringLiteral("Timed out"));
        QVERIFY(!QFile::exists(cache.partPath(result.key)));

        QFile broken(path(QStringLiteral("broken.flac")));
        QVERIFY(broken.open(QIODevice::WriteOnly));
        broken.write("not audio");
        broken.close();
        result = convertFile(m_converter, m_dir.path(), QStringLiteral("broken.flac"), cache);
        QCOMPARE(result.status, ConvertStatus::Failed);
        QVERIFY(result.exitCode != 0);
        QVERIFY(!result.error.isEmpty());
        QVERIFY(!QFile::exists(cache.partPath(result.key)));

        const Converter missing = checkConverter(path(QStringLiteral("no-ffmpeg")));
        QVERIFY(!missing.found());
        QCOMPARE(convertFile(missing, m_dir.path(), name, cache).status,
                 ConvertStatus::NoConverter);
    }
};

// Not QTEST_GUILESS_MAIN: the test ends with 77 when there is nothing to test with.
int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    const Converter converter = findConverter();
    if (!converter.found()) {
        std::puts("SKIP: no ffmpeg with libmp3lame");
        return 77;
    }
    TestSyncConverter test(converter);
    return QTest::qExec(&test, argc, argv);
}

#include "tst_sync_converter.moc"
