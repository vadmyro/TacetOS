// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Tags read" of docs/specs/library.md section 12: the files of the extra set of the fake
// library against their manifest, and copies changed with TagLib for the cases ffmpeg
// cannot write (several Grouping values, picture order, very long text).

#include "libraryconstants.h"
#include "tags.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <attachedpictureframe.h>
#include <flacfile.h>
#include <id3v2tag.h>
#include <mp4file.h>
#include <mp4tag.h>
#include <mpegfile.h>
#include <string>
#include <textidentificationframe.h>
#include <xiphcomment.h>

using namespace tacetos::library;

namespace {

constexpr int kSkipExitCode = 77;

class NativeName
{
public:
#ifdef Q_OS_WIN
    explicit NativeName(const QString &path) : m_name(path.toStdWString()) {}
    TagLib::FileName get() const { return m_name.c_str(); }

private:
    std::wstring m_name;
#else
    explicit NativeName(const QString &path) : m_name(QFile::encodeName(path)) {}
    TagLib::FileName get() const { return m_name.constData(); }

private:
    QByteArray m_name;
#endif
};

TagLib::String tl(const QString &text)
{
    return TagLib::String(text.toStdString(), TagLib::String::UTF8);
}

QString unescape(QString text)
{
    return text.replace(QStringLiteral("\\n"), QStringLiteral("\n"));
}

const QByteArray kJpeg = QByteArray("\xFF\xD8\xFF\xE0 jpeg", 9);
const QByteArray kPng = QByteArray("\x89PNG\r\n\x1A\n png", 12);

} // namespace

class TestLibraryTags : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_extra;
    QTemporaryDir m_work;

    QString extra(const QString &relative) const { return m_extra.filePath(relative); }

    // A copy of a fixture in the work folder, under another name.
    QString copyOf(const QString &fixture, const QString &name)
    {
        const QString target = m_work.filePath(name);
        QFile::remove(target);
        if (!QFile::copy(extra(fixture), target))
            QTest::qFail("cannot copy the fixture", __FILE__, __LINE__);
        return target;
    }

    void setFlacFields(const QString &path, const QList<QPair<QString, QString>> &fields,
                       bool removeFirst = true)
    {
        const NativeName name(path);
        TagLib::FLAC::File file(name.get());
        QVERIFY(file.isValid());
        TagLib::Ogg::XiphComment *comment = file.xiphComment(true);
        for (const auto &field : fields) {
            if (removeFirst)
                comment->removeFields(tl(field.first));
            comment->addField(tl(field.first), tl(field.second), false);
        }
        QVERIFY(file.save());
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_extra.isValid());
        QVERIFY(m_work.isValid());
        QString python = QStandardPaths::findExecutable(QStringLiteral("python3"));
        if (python.isEmpty())
            python = QStandardPaths::findExecutable(QStringLiteral("python"));
        if (python.isEmpty())
            QSKIP("python3 is needed to write the fixtures");
        QProcess generator;
        generator.start(python, {QStringLiteral(TACETOS_FIXTURES_DIR "/make_fake_library.py"),
                                 QStringLiteral("--set"), QStringLiteral("extra"), m_extra.path()});
        QVERIFY(generator.waitForFinished(180000));
        if (generator.exitCode() == kSkipExitCode)
            QSKIP("ffmpeg is needed to write the fixtures");
        QVERIFY2(generator.exitCode() == 0, generator.readAllStandardError().constData());
    }

    void extraSetAgainstManifest_data()
    {
        QTest::addColumn<QString>("path");
        QTest::addColumn<QStringList>("row");

        QFile manifest(extra(QStringLiteral("manifest.tsv")));
        QVERIFY(manifest.open(QIODevice::ReadOnly));
        const QStringList lines =
            QString::fromUtf8(manifest.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (int i = 1; i < lines.size(); ++i) {
            const QStringList row = lines.at(i).split(QLatin1Char('\t'));
            if (row.at(1) == QLatin1String("none"))
                continue;
            QTest::newRow(qPrintable(row.at(0))) << row.at(0) << row;
        }
    }

    void extraSetAgainstManifest()
    {
        QFETCH(QString, path);
        QFETCH(QStringList, row);
        // path format sound title artist album_artist album track disc date genre
        // compilation grouping art
        const TrackInfo info = readTrack(extra(path));
        QCOMPARE(info.status, ReadStatus::Ok);
        QCOMPARE(info.title, unescape(row.at(3)).section(QLatin1Char('\n'), 0, 0));
        QCOMPARE(info.artist, unescape(row.at(4)).section(QLatin1Char('\n'), 0, 0));
        QCOMPARE(info.albumArtist, row.at(5));
        QCOMPARE(info.album, row.at(6));
        QCOMPARE(info.track, row.at(7));
        QCOMPARE(info.disc, row.at(8));
        QCOMPARE(info.genre, row.at(10));
        QCOMPARE(info.grouping, groupingFromValues({row.at(12)}));
        QCOMPARE(artName(info.art), row.at(13));
        QVERIFY(info.durationMs > 100);
        QVERIFY(info.sampleRate > 0);
        QVERIFY(info.channels > 0);
        QVERIFY(info.size > 0);
        QVERIFY(info.modified > 0);
    }

    void groupingOfTheFixtures()
    {
        QCOMPARE(readTrack(extra(QStringLiteral("Grouping/one.mp3"))).grouping,
                 QStringList{QStringLiteral("Workout")});
        QCOMPARE(readTrack(extra(QStringLiteral("Grouping/two.m4a"))).grouping,
                 (QStringList{QStringLiteral("Party"), QStringLiteral("Summer")}));
        QCOMPARE(readTrack(extra(QStringLiteral("Grouping/three.flac"))).grouping,
                 (QStringList{QStringLiteral("Chill"), QStringLiteral("Night")}));
        for (const QString &name : {QStringLiteral("Ogg Tags/Streams/01 Vorbis.ogg"),
                                    QStringLiteral("Ogg Tags/Streams/02 Opus.opus"),
                                    QStringLiteral("Ogg Tags/Streams/03 Oga.oga")}) {
            QCOMPARE(readTrack(extra(name)).grouping,
                     (QStringList{QStringLiteral("Chill"), QStringLiteral("Night")}));
        }
        QVERIFY(readTrack(extra(QStringLiteral("Numbers/numbers.mp3"))).grouping.isEmpty());
    }

    void groupingRules()
    {
        QCOMPARE(groupingFromValues({QStringLiteral("Chill; Night ;  ; chill")}),
                 (QStringList{QStringLiteral("Chill"), QStringLiteral("Night")}));
        QCOMPARE(groupingFromValues({QStringLiteral("A;B"), QStringLiteral("b;C\nignored;D")}),
                 (QStringList{QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C")}));
        QCOMPARE(groupingFromValues({QStringLiteral("\u00C9t\u00E9; \u00E9T\u00C9")}),
                 (QStringList{QStringLiteral("\u00C9t\u00E9")}));
        QVERIFY(groupingFromValues({QStringLiteral(" ; ;"), QString()}).isEmpty());
    }

    void severalValuesInOneField()
    {
        // Two GROUPING fields of a FLAC, then CONTENTGROUP and CONTENT GROUP.
        const QString flac =
            copyOf(QStringLiteral("Grouping/three.flac"), QStringLiteral("g.flac"));
        {
            const NativeName name(flac);
            TagLib::FLAC::File file(name.get());
            QVERIFY(file.isValid());
            TagLib::Ogg::XiphComment *comment = file.xiphComment(true);
            comment->removeAllFields();
            comment->addField("GROUPING", "Alpha", false);
            comment->addField("GROUPING", "Beta; alpha", false);
            comment->addField("CONTENTGROUP", "Gamma", false);
            comment->addField("CONTENT GROUP", "beta;Delta", false);
            QVERIFY(file.save());
        }
        QCOMPARE(readTrack(flac).grouping,
                 (QStringList{QStringLiteral("Alpha"), QStringLiteral("Beta"),
                              QStringLiteral("Gamma"), QStringLiteral("Delta")}));

        // Two strings of one TIT1 frame (ID3v2.4), then a GRP1 frame.
        const QString mp3 = copyOf(QStringLiteral("Grouping/one.mp3"), QStringLiteral("g.mp3"));
        {
            const NativeName name(mp3);
            TagLib::MPEG::File file(name.get());
            QVERIFY(file.isValid());
            TagLib::ID3v2::Tag *tag = file.ID3v2Tag(true);
            tag->removeFrames("TIT1");
            auto *tit1 = new TagLib::ID3v2::TextIdentificationFrame("TIT1", TagLib::String::UTF8);
            TagLib::StringList strings;
            strings.append("One");
            strings.append("Two; one");
            tit1->setText(strings);
            tag->addFrame(tit1);
            auto *grp1 = new TagLib::ID3v2::TextIdentificationFrame("GRP1", TagLib::String::UTF8);
            grp1->setText("Three");
            tag->addFrame(grp1);
            QVERIFY(file.save());
        }
        QCOMPARE(readTrack(mp3).grouping, (QStringList{QStringLiteral("One"), QStringLiteral("Two"),
                                                       QStringLiteral("Three")}));

        // Several strings of the `\xA9grp` item of an m4a.
        const QString m4a = copyOf(QStringLiteral("Grouping/two.m4a"), QStringLiteral("g.m4a"));
        {
            const NativeName name(m4a);
            TagLib::MP4::File file(name.get());
            QVERIFY(file.isValid());
            TagLib::StringList strings;
            strings.append("Red");
            strings.append("Blue; red");
            file.tag()->setItem(TagLib::String("\xA9grp", TagLib::String::Latin1),
                                TagLib::MP4::Item(strings));
            QVERIFY(file.save());
        }
        QCOMPARE(readTrack(m4a).grouping,
                 (QStringList{QStringLiteral("Red"), QStringLiteral("Blue")}));
    }

    void statuses()
    {
        QCOMPARE(readTrack(extra(QStringLiteral("Broken/not audio.flac"))).status,
                 ReadStatus::Unreadable);
        QCOMPARE(readTrack(extra(QStringLiteral("Walk/notes.txt"))).status, ReadStatus::Unreadable);

        const QString aac = m_work.filePath(QStringLiteral("raw.aac"));
        QFile file(aac);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(100, '\xFF'));
        file.close();
        const TrackInfo raw = readTrack(aac);
        QCOMPARE(raw.status, ReadStatus::NoReader);
        QVERIFY(raw.title.isEmpty());
        QCOMPARE(raw.size, 100);

        const TrackInfo missing = readTrack(m_work.filePath(QStringLiteral("missing.mp3")));
        QCOMPARE(missing.status, ReadStatus::Unreadable);
        QCOMPARE(missing.size, 0);
        QCOMPARE(missing.modified, 0);

        QCOMPARE(statusName(ReadStatus::Ok), QStringLiteral("ok"));
        QCOMPARE(statusName(ReadStatus::NoReader), QStringLiteral("no-reader"));
        QCOMPARE(statusName(ReadStatus::Unreadable), QStringLiteral("unreadable"));
    }

    void firstLineAndFirstValueOnly()
    {
        const TrackInfo info = readTrack(extra(QStringLiteral("Lines/two lines.flac")));
        QCOMPARE(info.title, QStringLiteral("First Line"));
        QCOMPARE(info.artist, QStringLiteral("Odo Fenn"));

        const QString flac =
            copyOf(QStringLiteral("Lines/two lines.flac"), QStringLiteral("l.flac"));
        {
            const NativeName name(flac);
            TagLib::FLAC::File file(name.get());
            QVERIFY(file.isValid());
            TagLib::Ogg::XiphComment *comment = file.xiphComment(true);
            comment->removeFields("ARTIST");
            comment->addField("ARTIST", "First Artist", false);
            comment->addField("ARTIST", "Second Artist", false);
            comment->removeFields("TITLE");
            comment->addField("TITLE", tl(QStringLiteral("Carriage\rReturn")), false);
            QVERIFY(file.save());
        }
        const TrackInfo twice = readTrack(flac);
        QCOMPARE(twice.artist, QStringLiteral("First Artist"));
        QCOMPARE(twice.title, QStringLiteral("Carriage"));
    }

    void textIsCutButNotTrimmed()
    {
        const QString flac =
            copyOf(QStringLiteral("Lines/two lines.flac"), QStringLiteral("c.flac"));
        setFlacFields(flac, {{QStringLiteral("TITLE"), QString(2000, QLatin1Char('x'))},
                             {QStringLiteral("ARTIST"), QStringLiteral("  padded  ")}});
        const TrackInfo info = readTrack(flac);
        QCOMPARE(info.title.size(), kTagValueMax);
        QCOMPARE(info.artist, QStringLiteral("  padded  "));

        // The cut never leaves half of a character made of two UTF-16 units.
        QString emoji = QString(kTagValueMax - 1, QLatin1Char('y'));
        emoji += QString::fromUcs4(U"\U0001F600");
        setFlacFields(flac, {{QStringLiteral("TITLE"), emoji}});
        QCOMPARE(readTrack(flac).title, QString(kTagValueMax - 1, QLatin1Char('y')));

        QCOMPARE(cleanTagText(QStringLiteral("a\r\nb")), QStringLiteral("a"));
        QCOMPARE(cleanTagText(QString()), QString());
    }

    void yearFromDate_data()
    {
        QTest::addColumn<QString>("date");
        QTest::addColumn<int>("year");
        QTest::newRow("full date") << QStringLiteral("2024-05-17") << 2024;
        QTest::newRow("year only") << QStringLiteral("1999") << 1999;
        QTest::newRow("short") << QStringLiteral("99") << 0;
        QTest::newRow("letters") << QStringLiteral("20x4") << 0;
        QTest::newRow("full width digits") << QStringLiteral("\uFF12\uFF10\uFF12\uFF14") << 0;
        QTest::newRow("empty") << QString() << 0;
        QTest::newRow("sign") << QStringLiteral("-123") << 0;
    }

    void yearFromDate()
    {
        QFETCH(QString, date);
        QFETCH(int, year);
        const QString flac =
            copyOf(QStringLiteral("Lines/two lines.flac"), QStringLiteral("y.flac"));
        setFlacFields(flac, {{QStringLiteral("DATE"), date}});
        QCOMPARE(readTrack(flac).year, year);
    }

    void albumArtistFallback()
    {
        const QString flac =
            copyOf(QStringLiteral("Lines/two lines.flac"), QStringLiteral("a.flac"));
        setFlacFields(flac, {{QStringLiteral("ALBUM ARTIST"), QStringLiteral("Spaced Name")}});
        QCOMPARE(readTrack(flac).albumArtist, QStringLiteral("Spaced Name"));
        setFlacFields(flac, {{QStringLiteral("ALBUMARTIST"), QStringLiteral("Joined Name")}});
        QCOMPARE(readTrack(flac).albumArtist, QStringLiteral("Joined Name"));
    }

    void artKinds()
    {
        const struct
        {
            const char *path;
            ArtKind kind;
        } cases[] = {{"Art/front.mp3", ArtKind::Jpeg},
                     {"Art/front.flac", ArtKind::Png},
                     {"Art/front.m4a", ArtKind::Jpeg},
                     {"Numbers/numbers.mp3", ArtKind::None},
                     {"Grouping/three.flac", ArtKind::None}};
        for (const auto &c : cases) {
            const QString path = extra(QString::fromLatin1(c.path));
            QCOMPARE(readTrack(path).art, c.kind);
            const EmbeddedArt art = readEmbeddedArt(path);
            QCOMPARE(art.kind, c.kind);
            QCOMPARE(art.bytes.isEmpty(), c.kind == ArtKind::None);
            if (c.kind == ArtKind::Jpeg)
                QVERIFY(art.bytes.startsWith("\xFF\xD8\xFF"));
            if (c.kind == ArtKind::Png)
                QVERIFY(art.bytes.startsWith("\x89PNG\r\n\x1A\n"));
        }
        QCOMPARE(artName(ArtKind::None), QStringLiteral("none"));
        QCOMPARE(artName(ArtKind::Jpeg), QStringLiteral("jpeg"));
        QCOMPARE(artName(ArtKind::Png), QStringLiteral("png"));
        QCOMPARE(readEmbeddedArt(extra(QStringLiteral("Broken/not audio.flac"))).kind,
                 ArtKind::None);
    }

    void frontCoverComesFirst()
    {
        const QString mp3 = copyOf(QStringLiteral("Numbers/numbers.mp3"), QStringLiteral("p.mp3"));
        auto addPicture = [&](TagLib::ID3v2::AttachedPictureFrame::Type type,
                              const QByteArray &bytes) {
            const NativeName name(mp3);
            TagLib::MPEG::File file(name.get());
            QVERIFY(file.isValid());
            auto *frame = new TagLib::ID3v2::AttachedPictureFrame;
            frame->setType(type);
            frame->setPicture(TagLib::ByteVector(bytes.constData(), bytes.size()));
            file.ID3v2Tag(true)->addFrame(frame);
            QVERIFY(file.save());
        };
        addPicture(TagLib::ID3v2::AttachedPictureFrame::BackCover, kPng);
        QCOMPARE(readTrack(mp3).art, ArtKind::Png);
        addPicture(TagLib::ID3v2::AttachedPictureFrame::FrontCover, kJpeg);
        QCOMPARE(readTrack(mp3).art, ArtKind::Jpeg);
        const EmbeddedArt art = readEmbeddedArt(mp3);
        QCOMPARE(art.kind, ArtKind::Jpeg);
        QCOMPARE(art.bytes, kJpeg);
    }

    void unusablePicturesCountAsNone()
    {
        auto withPicture = [&](const QString &name, const QByteArray &bytes) {
            const QString mp3 = copyOf(QStringLiteral("Numbers/numbers.mp3"), name);
            const NativeName native(mp3);
            TagLib::MPEG::File file(native.get());
            auto *frame = new TagLib::ID3v2::AttachedPictureFrame;
            frame->setType(TagLib::ID3v2::AttachedPictureFrame::FrontCover);
            frame->setPicture(TagLib::ByteVector(bytes.constData(), bytes.size()));
            file.ID3v2Tag(true)->addFrame(frame);
            file.save();
            return mp3;
        };
        // Not a picture we know.
        QCOMPARE(readTrack(withPicture(QStringLiteral("gif.mp3"), "GIF89a....")).art,
                 ArtKind::None);
        // Over the limit, even with the right first bytes.
        QByteArray huge = kJpeg;
        huge.append(QByteArray(static_cast<qsizetype>(kArtMaxBytes), '\0'));
        const QString big = withPicture(QStringLiteral("big.mp3"), huge);
        QCOMPARE(readTrack(big).art, ArtKind::None);
        QCOMPARE(readEmbeddedArt(big).kind, ArtKind::None);
        QVERIFY(readEmbeddedArt(big).bytes.isEmpty());
        // Right at the limit.
        QByteArray exact = kPng;
        exact.append(QByteArray(static_cast<qsizetype>(kArtMaxBytes) - kPng.size(), '\0'));
        QCOMPARE(readTrack(withPicture(QStringLiteral("exact.mp3"), exact)).art, ArtKind::Png);
    }

    void artKindFromBytes()
    {
        QCOMPARE(artKindOf(kJpeg), ArtKind::Jpeg);
        QCOMPARE(artKindOf(kPng), ArtKind::Png);
        QCOMPARE(artKindOf(QByteArray("\x89PNG")), ArtKind::None);
        QCOMPARE(artKindOf(QByteArray()), ArtKind::None);
    }

    void nonAsciiFileName()
    {
        const QString name = QStringLiteral("Caf\u00E9 \u65E5\u672C\u8A9E \u2603.mp3");
        const QString copy = copyOf(QStringLiteral("Grouping/one.mp3"), name);
        const TrackInfo info = readTrack(copy);
        QCOMPARE(info.status, ReadStatus::Ok);
        QCOMPARE(info.title, QStringLiteral("One"));
        QCOMPARE(readEmbeddedArt(copy).kind, ArtKind::None);
    }

    void extensionLetterCaseAndHiddenFile()
    {
        QCOMPARE(
            readTrack(copyOf(QStringLiteral("Grouping/one.mp3"), QStringLiteral("LOUD.MP3"))).title,
            QStringLiteral("One"));
        QCOMPARE(readTrack(extra(QStringLiteral("Walk/.hidden.mp3"))).title,
                 QStringLiteral("Hidden"));
        QCOMPARE(readTrack(extra(QStringLiteral("Walk/dir.mp3/inside.mp3"))).title,
                 QStringLiteral("Inside"));
        // The extension, not the content, picks the reader.
        QCOMPARE(
            readTrack(copyOf(QStringLiteral("Grouping/one.mp3"), QStringLiteral("noext"))).status,
            ReadStatus::Unreadable);
    }
};

QTEST_GUILESS_MAIN(TestLibraryTags)
#include "tst_library_tags.moc"
