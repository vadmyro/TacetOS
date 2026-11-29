// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Tags written" of docs/specs/library.md section 12: each field in each writable format,
// a field not in the changes left as it was, an empty value that removes, Grouping in `TIT1`
// and `GRP1`, the ID3v2 version, ID3v1 kept, each refusal, a failure at each step of the safe
// write (the original unchanged, no temporary file left), the time of the file, and the job of
// the worker that reads the row of the cache again. The files are copies of the extra set of
// the fake library in a QTemporaryDir.

#include "cache.h"
#include "libraryconstants.h"
#include "tags.h"
#include "tagwriter.h"
#include "worker.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <flacfile.h>
#include <id3v1tag.h>
#include <id3v2tag.h>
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

QByteArray contentOf(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

} // namespace

class TestLibraryTagWriter : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_extra;
    QTemporaryDir m_dir;
    QString m_root;

    // A copy of a fixture of the extra set in `Music/`, under another name.
    QString place(const QString &fixture, const QString &name,
                  const QString &area = QStringLiteral("Music"))
    {
        const QString target = QDir(m_root).filePath(area + QLatin1Char('/') + name);
        QDir().mkpath(QFileInfo(target).absolutePath());
        QFile::remove(target);
        if (!QFile::copy(m_extra.filePath(fixture), target))
            QTest::qFail("cannot copy the fixture", __FILE__, __LINE__);
        QFile::setPermissions(target, QFile::permissions(target) | QFileDevice::WriteOwner);
        return target;
    }

    static bool hasTemporary(const QString &path)
    {
        const QFileInfo info(path);
        return QFile::exists(info.absolutePath() + QLatin1Char('/') + kTemporaryWritePrefix +
                             info.fileName() + kTemporaryWriteSuffix);
    }

    static TagChanges allFields(const QString &format)
    {
        TagChanges changes;
        changes.title = QStringLiteral("New Title é");
        changes.artist = QStringLiteral("New Artist");
        changes.albumArtist = QStringLiteral("New Album Artist");
        changes.album = QStringLiteral("New Album");
        changes.track = format.startsWith(QLatin1String("m4")) ? QStringLiteral("3/12")
                                                               : QStringLiteral("A3/12");
        changes.disc = QStringLiteral("2/2");
        changes.grouping = QStringList{QStringLiteral("Zen"), QStringLiteral("Night")};
        return changes;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_extra.isValid());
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

    void init()
    {
        m_dir.remove();
        m_dir = QTemporaryDir();
        QVERIFY(m_dir.isValid());
        m_root = m_dir.filePath("library");
        QVERIFY(QDir().mkpath(m_root));
    }

    void eachFieldInEachFormat_data()
    {
        QTest::addColumn<QString>("fixture");
        QTest::addColumn<QString>("format");
        QTest::newRow("mp3") << "Grouping/one.mp3" << "mp3";
        QTest::newRow("flac") << "Grouping/three.flac" << "flac";
        QTest::newRow("m4a") << "Grouping/two.m4a" << "m4a";
        QTest::newRow("m4b") << "Book/Ada Quill - Quiet Hours.m4b" << "m4b";
        QTest::newRow("ogg") << "Ogg Tags/Streams/01 Vorbis.ogg" << "ogg";
        QTest::newRow("oga") << "Ogg Tags/Streams/03 Oga.oga" << "oga";
        QTest::newRow("opus") << "Ogg Tags/Streams/02 Opus.opus" << "opus";
    }

    void eachFieldInEachFormat()
    {
        QFETCH(QString, fixture);
        QFETCH(QString, format);
        const QString path = place(fixture, QStringLiteral("a.") + format);
        const TrackInfo before = readTrack(path);

        const WriteResult result = writeTags(m_root, path, allFields(format));
        QVERIFY2(result.ok(), qPrintable(outcomeName(result.outcome) + result.error));
        QVERIFY(!hasTemporary(path));

        const TrackInfo after = readTrack(path);
        const TagChanges wanted = allFields(format);
        QCOMPARE(after.status, ReadStatus::Ok);
        QCOMPARE(after.title, *wanted.title);
        QCOMPARE(after.artist, *wanted.artist);
        QCOMPARE(after.albumArtist, *wanted.albumArtist);
        QCOMPARE(after.album, *wanted.album);
        QCOMPARE(after.track, *wanted.track);
        QCOMPARE(after.disc, *wanted.disc);
        QCOMPARE(after.grouping, *wanted.grouping);
        // What was not asked stays: the sound is the same.
        QCOMPARE(after.durationMs, before.durationMs);
        QCOMPARE(after.sampleRate, before.sampleRate);
        QCOMPARE(after.year, before.year);
        QCOMPARE(after.genre, before.genre);
    }

    void emptyValueRemoves_data()
    {
        QTest::addColumn<QString>("fixture");
        QTest::addColumn<QString>("format");
        QTest::newRow("mp3") << "Grouping/one.mp3" << "mp3";
        QTest::newRow("flac") << "Grouping/three.flac" << "flac";
        QTest::newRow("m4a") << "Grouping/two.m4a" << "m4a";
        QTest::newRow("opus") << "Ogg Tags/Streams/02 Opus.opus" << "opus";
    }

    void emptyValueRemoves()
    {
        QFETCH(QString, fixture);
        QFETCH(QString, format);
        const QString path = place(fixture, QStringLiteral("a.") + format);
        QVERIFY(writeTags(m_root, path, allFields(format)).ok());

        TagChanges clear;
        clear.title = QString();
        clear.album = QString();
        clear.track = QString();
        clear.grouping = QStringList();
        QVERIFY(writeTags(m_root, path, clear).ok());
        const TrackInfo info = readTrack(path);
        QVERIFY(info.title.isEmpty());
        QVERIFY(info.album.isEmpty());
        QVERIFY(info.track.isEmpty());
        QVERIFY(info.grouping.isEmpty());
        // The fields that were not in the changes are still there.
        QCOMPARE(info.artist, QStringLiteral("New Artist"));
        QCOMPARE(info.disc, QStringLiteral("2/2"));
    }

    void fieldNotInChangesKeepsItsSecondLine()
    {
        const QString path =
            place(QStringLiteral("Lines/two lines.flac"), QStringLiteral("l.flac"));
        TagChanges changes;
        changes.album = QStringLiteral("Only the album");
        QVERIFY(writeTags(m_root, path, changes).ok());

        const NativeName name(path);
        TagLib::FLAC::File file(name.get());
        QVERIFY(file.isValid());
        const auto &fields = file.xiphComment()->fieldListMap();
        const auto title = fields.find(TagLib::String("TITLE"));
        QVERIFY(title != fields.end());
        QVERIFY2(
            QString::fromStdString(title->second.front().to8Bit(true)).contains(QLatin1Char('\n')),
            "the two lines of the title are kept");
    }

    void albumArtistOtherNameRemovedInXiph()
    {
        const QString path = place(QStringLiteral("Grouping/three.flac"), QStringLiteral("x.flac"));
        {
            const NativeName name(path);
            TagLib::FLAC::File file(name.get());
            file.xiphComment(true)->addField("ALBUM ARTIST", "Old", true);
            file.xiphComment()->addField("CONTENTGROUP", "Old group", true);
            QVERIFY(file.save());
        }
        TagChanges changes;
        changes.albumArtist = QStringLiteral("Right");
        changes.grouping = QStringList{QStringLiteral("One")};
        QVERIFY(writeTags(m_root, path, changes).ok());

        const NativeName name(path);
        TagLib::FLAC::File file(name.get());
        const auto &fields = file.xiphComment()->fieldListMap();
        QVERIFY(fields.find(TagLib::String("ALBUM ARTIST")) == fields.end());
        QVERIFY(fields.find(TagLib::String("CONTENTGROUP")) == fields.end());
        QCOMPARE(fields.find(TagLib::String("GROUPING"))->second.size(), 1u);
    }

    void groupingGoesToTit1AndToGrp1WhenThereIsOne()
    {
        const QString path = place(QStringLiteral("Grouping/one.mp3"), QStringLiteral("g.mp3"));
        {
            const NativeName name(path);
            TagLib::MPEG::File file(name.get());
            auto *frame = new TagLib::ID3v2::TextIdentificationFrame("GRP1", TagLib::String::UTF8);
            frame->setText("Old");
            file.ID3v2Tag(true)->addFrame(frame);
            QVERIFY(
                file.save(TagLib::MPEG::File::ID3v2, TagLib::File::StripNone, TagLib::ID3v2::v3));
        }
        TagChanges changes;
        changes.grouping = QStringList{QStringLiteral("Zen"), QStringLiteral("Night")};
        QVERIFY(writeTags(m_root, path, changes).ok());

        const NativeName name(path);
        TagLib::MPEG::File file(name.get());
        TagLib::ID3v2::Tag *tag = file.ID3v2Tag();
        QCOMPARE(tag->frameList("TIT1").size(), 1u);
        QCOMPARE(QString::fromStdString(tag->frameList("TIT1").front()->toString().to8Bit(true)),
                 QStringLiteral("Zen; Night"));
        QCOMPARE(tag->frameList("GRP1").size(), 1u);
        QCOMPARE(QString::fromStdString(tag->frameList("GRP1").front()->toString().to8Bit(true)),
                 QStringLiteral("Zen; Night"));
    }

    void groupingWithoutGrp1WritesTit1Only()
    {
        const QString path = place(QStringLiteral("Grouping/one.mp3"), QStringLiteral("g.mp3"));
        TagChanges changes;
        changes.grouping = QStringList{QStringLiteral("Zen")};
        QVERIFY(writeTags(m_root, path, changes).ok());
        const NativeName name(path);
        TagLib::MPEG::File file(name.get());
        QVERIFY(file.ID3v2Tag()->frameList("GRP1").isEmpty());
        QCOMPARE(file.ID3v2Tag()->frameList("TIT1").size(), 1u);
    }

    void id3v2VersionKeptOrWrittenAs23()
    {
        const auto majorVersion = [](const QString &path) {
            const NativeName name(path);
            TagLib::MPEG::File file(name.get());
            return file.hasID3v2Tag() ? int(file.ID3v2Tag()->header()->majorVersion()) : 0;
        };
        TagChanges changes;
        changes.title = QStringLiteral("T");

        // 2.4 stays 2.4.
        const QString v4 = place(QStringLiteral("Grouping/one.mp3"), QStringLiteral("v4.mp3"));
        {
            const NativeName name(v4);
            TagLib::MPEG::File file(name.get());
            QVERIFY(
                file.save(TagLib::MPEG::File::ID3v2, TagLib::File::StripNone, TagLib::ID3v2::v4));
        }
        QCOMPARE(majorVersion(v4), 4);
        QVERIFY(writeTags(m_root, v4, changes).ok());
        QCOMPARE(majorVersion(v4), 4);

        // 2.3 stays 2.3.
        const QString v3 = place(QStringLiteral("Grouping/one.mp3"), QStringLiteral("v3.mp3"));
        {
            const NativeName name(v3);
            TagLib::MPEG::File file(name.get());
            QVERIFY(
                file.save(TagLib::MPEG::File::ID3v2, TagLib::File::StripNone, TagLib::ID3v2::v3));
        }
        QVERIFY(writeTags(m_root, v3, changes).ok());
        QCOMPARE(majorVersion(v3), 3);

        // No tag at all: a new 2.3 tag.
        const QString none = place(QStringLiteral("Grouping/one.mp3"), QStringLiteral("none.mp3"));
        {
            const NativeName name(none);
            TagLib::MPEG::File file(name.get());
            QVERIFY(file.strip(TagLib::MPEG::File::AllTags));
        }
        QCOMPARE(majorVersion(none), 0);
        QVERIFY(writeTags(m_root, none, changes).ok());
        QCOMPARE(majorVersion(none), 3);
    }

    void id3v1TagIsKeptAndNeverCreated()
    {
        const QString path = place(QStringLiteral("Grouping/one.mp3"), QStringLiteral("v1.mp3"));
        {
            const NativeName name(path);
            TagLib::MPEG::File file(name.get());
            file.ID3v1Tag(true)->setTitle("Old v1 title");
            QVERIFY(file.save(TagLib::MPEG::File::AllTags, TagLib::File::StripNone));
        }
        TagChanges changes;
        changes.title = QStringLiteral("New");
        QVERIFY(writeTags(m_root, path, changes).ok());
        {
            const NativeName name(path);
            TagLib::MPEG::File file(name.get());
            QVERIFY(file.hasID3v1Tag());
            QCOMPARE(QString::fromStdString(file.ID3v1Tag()->title().to8Bit(true)),
                     QStringLiteral("Old v1 title"));
        }
        // A file with no ID3v1 tag does not get one.
        const QString plain =
            place(QStringLiteral("Grouping/one.mp3"), QStringLiteral("plain.mp3"));
        QVERIFY(writeTags(m_root, plain, changes).ok());
        const NativeName name(plain);
        TagLib::MPEG::File file(name.get());
        QVERIFY(!file.hasID3v1Tag());
    }

    void modificationTimeIsTheTimeOfTheWrite()
    {
        const QString path = place(QStringLiteral("Grouping/one.mp3"), QStringLiteral("t.mp3"));
        const QDateTime old = QDateTime::fromSecsSinceEpoch(1000000000);
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadWrite));
            QVERIFY(file.setFileTime(old, QFileDevice::FileModificationTime));
        }
        TagChanges changes;
        changes.title = QStringLiteral("Later");
        QVERIFY(writeTags(m_root, path, changes).ok());
        QVERIFY(QFileInfo(path).lastModified() > old.addDays(1));
    }

    void permissionsOfTheOriginalAreKept()
    {
#ifdef Q_OS_WIN
        QSKIP("POSIX permissions");
#endif
        const QString path = place(QStringLiteral("Grouping/one.mp3"), QStringLiteral("p.mp3"));
        const QFileDevice::Permissions wanted =
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup;
        QVERIFY(QFile::setPermissions(path, wanted));
        const QFileDevice::Permissions set = QFile::permissions(path);
        TagChanges changes;
        changes.title = QStringLiteral("P");
        QVERIFY(writeTags(m_root, path, changes).ok());
        QCOMPARE(QFile::permissions(path), set);
    }

    void nothingToChangeStillSucceeds()
    {
        const QString path = place(QStringLiteral("Grouping/one.mp3"), QStringLiteral("n.mp3"));
        QVERIFY(TagChanges().isEmpty());
        QVERIFY(writeTags(m_root, path, TagChanges()).ok());
    }

    // ---- Refusals ----

    void formatNotWritten()
    {
        const QString path = QDir(m_root).filePath("Music/a.wav");
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("RIFF");
        file.close();
        TagChanges changes;
        changes.title = QStringLiteral("x");
        const WriteResult result = writeTags(m_root, path, changes);
        QCOMPARE(result.outcome, WriteOutcome::FormatNotWritten);
        QCOMPARE(outcomeName(result.outcome), QStringLiteral("format-not-written"));
        QCOMPARE(contentOf(path), QByteArray("RIFF"));
        QVERIFY(!hasTemporary(path));
    }

    void invalidValue_data()
    {
        QTest::addColumn<QString>("fixture");
        QTest::addColumn<QString>("format");
        QTest::addColumn<QString>("field");
        QTest::addColumn<QString>("value");
        const QString longText(kTagValueMax + 1, QLatin1Char('a'));
        QTest::newRow("two lines") << "Grouping/one.mp3" << "mp3" << "title" << "a\nb";
        QTest::newRow("carriage return") << "Grouping/one.mp3" << "mp3" << "artist" << "a\rb";
        QTest::newRow("control") << "Grouping/one.mp3" << "mp3" << "album" << QString(QChar(7));
        QTest::newRow("tab") << "Grouping/one.mp3" << "mp3" << "albumArtist" << "a\tb";
        QTest::newRow("too long") << "Grouping/three.flac" << "flac" << "title" << longText;
        QTest::newRow("m4a text track") << "Grouping/two.m4a" << "m4a" << "track" << "A1";
        QTest::newRow("m4a big track") << "Grouping/two.m4a" << "m4a" << "track" << "65536";
        QTest::newRow("m4a three numbers") << "Grouping/two.m4a" << "m4a" << "disc" << "1/2/3";
        QTest::newRow("m4a empty total") << "Grouping/two.m4a" << "m4a" << "disc" << "1/";
        QTest::newRow("m4b minus")
            << "Book/Ada Quill - Quiet Hours.m4b" << "m4b" << "track" << "-1";
    }

    void invalidValue()
    {
        QFETCH(QString, fixture);
        QFETCH(QString, format);
        QFETCH(QString, field);
        QFETCH(QString, value);
        const QString path = place(fixture, QStringLiteral("a.") + format);
        const QByteArray original = contentOf(path);
        TagChanges changes;
        if (field == QLatin1String("title"))
            changes.title = value;
        else if (field == QLatin1String("artist"))
            changes.artist = value;
        else if (field == QLatin1String("album"))
            changes.album = value;
        else if (field == QLatin1String("albumArtist"))
            changes.albumArtist = value;
        else if (field == QLatin1String("track"))
            changes.track = value;
        else
            changes.disc = value;
        // A good field next to the wrong one: nothing is written.
        if (field != QLatin1String("album"))
            changes.album = QStringLiteral("good");
        const WriteResult result = writeTags(m_root, path, changes);
        QCOMPARE(result.outcome, WriteOutcome::InvalidValue);
        QCOMPARE(result.field, field);
        QCOMPARE(contentOf(path), original);
        QVERIFY(!hasTemporary(path));
    }

    void invalidCategories_data()
    {
        QTest::addColumn<QStringList>("categories");
        QTest::newRow("empty") << QStringList{QString()};
        QTest::newRow("semicolon") << QStringList{QStringLiteral("a;b")};
        QTest::newRow("spaces around") << QStringList{QStringLiteral(" a")};
        QTest::newRow("control") << QStringList{QStringLiteral("a\nb")};
        QTest::newRow("too long") << QStringList{QString(kNameMax + 1, QLatin1Char('a'))};
    }

    void invalidCategories()
    {
        QFETCH(QStringList, categories);
        const QString path = place(QStringLiteral("Grouping/one.mp3"), QStringLiteral("a.mp3"));
        const QByteArray original = contentOf(path);
        TagChanges changes;
        changes.grouping = categories;
        const WriteResult result = writeTags(m_root, path, changes);
        QCOMPARE(result.outcome, WriteOutcome::InvalidValue);
        QCOMPARE(result.field, QStringLiteral("grouping"));
        QCOMPARE(contentOf(path), original);
    }

    void m4aNumbersAcceptedAtTheLimits()
    {
        const QString path = place(QStringLiteral("Grouping/two.m4a"), QStringLiteral("a.m4a"));
        TagChanges changes;
        changes.track = QStringLiteral("0");
        changes.disc = QStringLiteral("65535/65535");
        const WriteResult result = writeTags(m_root, path, changes);
        QVERIFY2(result.ok(), qPrintable(outcomeName(result.outcome) + result.error));
        // TagLib reads the two numbers as signed 16-bit ones, so the text read may differ.
        QVERIFY(readTrack(path).track.isEmpty() || readTrack(path).track == QStringLiteral("0"));
    }

    void outsideLibrary()
    {
        TagChanges changes;
        changes.title = QStringLiteral("x");
        // Outside the root.
        QTemporaryDir other;
        QVERIFY(other.isValid());
        const QString elsewhere = other.filePath("a.mp3");
        QVERIFY(QFile::copy(m_extra.filePath("Grouping/one.mp3"), elsewhere));
        const QByteArray original = contentOf(elsewhere);
        QCOMPARE(writeTags(m_root, elsewhere, changes).outcome, WriteOutcome::OutsideLibrary);
        QCOMPARE(contentOf(elsewhere), original);
        // Inside the root but in no area, and directly in the root.
        const QString noArea = place(QStringLiteral("Grouping/one.mp3"), QStringLiteral("a.mp3"),
                                     QStringLiteral("Other"));
        QCOMPARE(writeTags(m_root, noArea, changes).outcome, WriteOutcome::OutsideLibrary);
        const QString inRoot = QDir(m_root).filePath("b.mp3");
        QVERIFY(QFile::copy(m_extra.filePath("Grouping/one.mp3"), inRoot));
        QCOMPARE(writeTags(m_root, inRoot, changes).outcome, WriteOutcome::OutsideLibrary);
        // A path that climbs out of an area.
        const QString climbing = QDir(m_root).filePath("Music/../Other/a.mp3");
        QCOMPARE(writeTags(m_root, climbing, changes).outcome, WriteOutcome::OutsideLibrary);
        // The four areas are accepted.
        for (const QString &area : {QStringLiteral("To Add"), QStringLiteral("Music"),
                                    QStringLiteral("Podcasts"), QStringLiteral("Audiobooks")}) {
            const QString path =
                place(QStringLiteral("Grouping/one.mp3"), QStringLiteral("a.mp3"), area);
            QVERIFY2(writeTags(m_root, path, changes).ok(), qPrintable(area));
        }
    }

    // ---- A failure at each step of the safe write ----

    void failureAtEachStep_data()
    {
        QTest::addColumn<int>("step");
        QTest::addColumn<int>("expected");
        QTest::newRow("copy") << int(WriteStep::Copy) << int(WriteOutcome::CopyFailed);
        QTest::newRow("save") << int(WriteStep::Save) << int(WriteOutcome::SaveFailed);
        QTest::newRow("check") << int(WriteStep::Check) << int(WriteOutcome::CheckFailed);
        QTest::newRow("replace") << int(WriteStep::Replace) << int(WriteOutcome::ReplaceFailed);
    }

    void failureAtEachStep()
    {
        QFETCH(int, step);
        QFETCH(int, expected);
        const QString path = place(QStringLiteral("Grouping/one.mp3"), QStringLiteral("f.mp3"));
        const QByteArray original = contentOf(path);
        WriteHooks hooks;
        hooks.step = [step](WriteStep which, const QString &) { return int(which) != step; };
        TagChanges changes;
        changes.title = QStringLiteral("x");
        const WriteResult result = writeTags(m_root, path, changes, hooks);
        QCOMPARE(int(result.outcome), expected);
        QCOMPARE(contentOf(path), original);
        QVERIFY(!hasTemporary(path));
    }

    void copyThatDoesNotReadBackIsRefused()
    {
        const QString path = place(QStringLiteral("Grouping/one.mp3"), QStringLiteral("c.mp3"));
        const QByteArray original = contentOf(path);
        WriteHooks hooks;
        // The copy is changed behind the write: the title it reads back is not the one written.
        hooks.step = [](WriteStep which, const QString &copy) {
            if (which != WriteStep::Check)
                return true;
            const NativeName name(copy);
            TagLib::MPEG::File file(name.get());
            file.ID3v2Tag(true)->setTitle("Tampered");
            return file.save(TagLib::MPEG::File::ID3v2, TagLib::File::StripNone, TagLib::ID3v2::v3);
        };
        TagChanges changes;
        changes.title = QStringLiteral("Wanted");
        const WriteResult result = writeTags(m_root, path, changes, hooks);
        QCOMPARE(result.outcome, WriteOutcome::CheckFailed);
        QCOMPARE(contentOf(path), original);
        QVERIFY(!hasTemporary(path));
    }

    void fileThatTagLibCannotSaveGivesSaveFailed()
    {
        const QString path = QDir(m_root).filePath("Music/not audio.flac");
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(512, 'x'));
        file.close();
        const QByteArray original = contentOf(path);
        TagChanges changes;
        changes.title = QStringLiteral("x");
        const WriteResult result = writeTags(m_root, path, changes);
        QCOMPARE(result.outcome, WriteOutcome::SaveFailed);
        QVERIFY(!result.error.isEmpty());
        QCOMPARE(contentOf(path), original);
        QVERIFY(!hasTemporary(path));
    }

    void missingFileGivesCopyFailed()
    {
        TagChanges changes;
        changes.title = QStringLiteral("x");
        const WriteResult result =
            writeTags(m_root, QDir(m_root).filePath("Music/missing.mp3"), changes);
        QCOMPARE(result.outcome, WriteOutcome::CopyFailed);
    }

    void oldTemporaryFileIsRemovedFirst()
    {
        const QString path = place(QStringLiteral("Grouping/one.mp3"), QStringLiteral("o.mp3"));
        const QFileInfo info(path);
        const QString stale = info.absolutePath() + QLatin1Char('/') + kTemporaryWritePrefix +
                              info.fileName() + kTemporaryWriteSuffix;
        QFile file(stale);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("left by a crash");
        file.close();
        TagChanges changes;
        changes.title = QStringLiteral("x");
        QVERIFY(writeTags(m_root, path, changes).ok());
        QVERIFY(!QFile::exists(stale));
        QCOMPARE(readTrack(path).title, QStringLiteral("x"));
    }

    // ---- The job of the worker ----

    void workerJobReadsTheRowAgain()
    {
        const QString path = place(QStringLiteral("Grouping/one.mp3"), QStringLiteral("w.mp3"));
        WorkerOptions options;
        options.root = m_root;
        options.cacheFile = m_dir.filePath("data/library/cache.sqlite");
        LibraryWorker worker(options);
        QSignalSpy finished(&worker, &LibraryWorker::scanFinished);
        QSignalSpy written(&worker, &LibraryWorker::tagsWritten);
        QSignalSpy lines(&worker, &LibraryWorker::logLine);
        worker.start();
        worker.requestScan(QStringLiteral("start"));
        QTRY_COMPARE(finished.count(), 1);

        TagChanges changes;
        changes.title = QStringLiteral("Changed title");
        changes.grouping = QStringList{QStringLiteral("Zen")};
        worker.requestTagWrite(path, changes);
        QTRY_COMPARE(written.count(), 1);
        QCOMPARE(written.at(0).at(0).toString(), path);
        QVERIFY(written.at(0).at(1).value<WriteResult>().ok());

        LibraryCache cache;
        QVERIFY(cache.openReader(options.cacheFile));
        const auto row = cache.track(QStringLiteral("Music/w.mp3"));
        QVERIFY(row.has_value());
        QCOMPARE(row->info.title, QStringLiteral("Changed title"));
        QCOMPARE(row->info.grouping, QStringList{QStringLiteral("Zen")});
        QCOMPARE(row->info.modified, readTrack(path).modified);

        // The journal: the format and the field names, never a value.
        QStringList text;
        for (const auto &line : lines)
            text.append(line.at(1).toString());
        QVERIFY(text.contains(QStringLiteral("tags written: mp3, title,grouping")));
        for (const QString &line : text) {
            QVERIFY(!line.contains(QStringLiteral("Changed title")));
            QVERIFY(!line.contains(QStringLiteral("Zen")));
        }
    }

    void workerJobReportsARefusalAndKeepsTheRow()
    {
        const QString path = place(QStringLiteral("Grouping/one.mp3"), QStringLiteral("w.mp3"));
        WorkerOptions options;
        options.root = m_root;
        options.cacheFile = m_dir.filePath("data/library/cache.sqlite");
        LibraryWorker worker(options);
        QSignalSpy finished(&worker, &LibraryWorker::scanFinished);
        QSignalSpy written(&worker, &LibraryWorker::tagsWritten);
        QSignalSpy lines(&worker, &LibraryWorker::logLine);
        worker.start();
        worker.requestScan(QStringLiteral("start"));
        QTRY_COMPARE(finished.count(), 1);

        LibraryCache cache;
        QVERIFY(cache.openReader(options.cacheFile));
        const QString titleBefore = cache.track(QStringLiteral("Music/w.mp3"))->info.title;

        TagChanges changes;
        changes.title = QStringLiteral("a\nb");
        worker.requestTagWrite(path, changes);
        QTRY_COMPARE(written.count(), 1);
        QCOMPARE(written.at(0).at(1).value<WriteResult>().outcome, WriteOutcome::InvalidValue);
        QCOMPARE(cache.track(QStringLiteral("Music/w.mp3"))->info.title, titleBefore);
        bool errorLine = false;
        for (const auto &line : lines)
            errorLine |= line.at(1).toString().startsWith(
                QStringLiteral("tag write failed: mp3, invalid-value"));
        QVERIFY(errorLine);
    }
};

QTEST_GUILESS_MAIN(TestLibraryTagWriter)
#include "tst_library_tagwriter.moc"
