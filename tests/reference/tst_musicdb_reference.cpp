// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// The music database written by our code against the one the reference tool writes, byte for
// byte (docs/specs/music-database.md sections 14.2 and 15.3). The fixtures are small FLAC files
// made here with ffmpeg; the tool walks them with TZ=UTC; our database is built from the same
// files, in the order of the tool's file-name file. The eleven files must be identical, and the
// tool's own files must read back as the same tracks.
//
// Without the tool (TACETOS_REFERENCE_TOOLS_DIR empty or no program there), without ffmpeg, or
// off Linux (where the tool is built), the program ends with 77 and CTest reports "skipped".

#include "dbtracks.h"
#include "library/tags.h"
#include "musicdb.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

using namespace tacetos::musicdb;

namespace {

constexpr int kSkipExitCode = 77;

QString toolPath()
{
    const QString dir = QString::fromUtf8(TACETOS_REFERENCE_TOOLS_DIR);
    if (dir.isEmpty())
        return QString();
    return QDir(dir).filePath(QStringLiteral("database-tool"));
}

// Why the test cannot run here, or an empty string when it can.
QString skipReason()
{
#ifndef Q_OS_LINUX
    return QStringLiteral("the reference tool is only built on Linux");
#else
    const QString tool = toolPath();
    if (tool.isEmpty())
        return QStringLiteral("TACETOS_REFERENCE_TOOLS_DIR is not set: no reference tool");
    if (!QFileInfo(tool).isExecutable())
        return QStringLiteral(
                   "no reference tool at %1 (run tests/reference/build-reference-tools.sh)")
            .arg(tool);
    if (QStandardPaths::findExecutable(QStringLiteral("ffmpeg")).isEmpty())
        return QStringLiteral("ffmpeg is needed to write the fixtures");
    return QString();
#endif
}

struct Fixture
{
    QString path;                        // relative to the fixture folder
    QList<QPair<QString, QString>> tags; // ffmpeg metadata key and value
};

// Section 14.2 point 1: no comment, no two titles equal without regard to letter case, no text
// over 520 bytes. Folders with capitals and small letters, two levels deep.
QList<Fixture> fixtureSet()
{
    return {
        // No tag at all.
        {QStringLiteral("Music/Alpha/Sub/notags.flac"), {}},
        // Artist empty, album artist set (canonical artist).
        {QStringLiteral("Music/Alpha/Sub/albumartist.flac"),
         {{"title", "Gamma"}, {"album_artist", "Zed Band"}, {"album", "First"}}},
        // Grouping set; track and disc as pairs; a date; genre and composer.
        {QStringLiteral("Music/Alpha/Sub/grouped.flac"),
         {{"title", "Delta"},
          {"artist", "Beta"},
          {"album", "First"},
          {"grouping", "Suite"},
          {"track", "3/9"},
          {"disc", "2/3"},
          {"date", "2021-05-01"},
          {"genre", "Rock"},
          {"composer", "Comp A"}}},
        // Grouping empty (the title is used), `beta` merges with `Beta`, no track, no date.
        {QStringLiteral("Music/Alpha/Sub2/ungrouped.flac"),
         {{"title", "Epsilon"}, {"artist", "beta"}, {"album", "Second"}, {"genre", "rock"}}},
        // A title with a capital E acute.
        {QStringLiteral("Music/alpha/Sub/accent.flac"),
         {{"title", QString::fromUtf8("\xC3\x89lan")},
          {"artist", "Yann"},
          {"album", "Second"},
          {"track", "12"}}},
        // A title with z, and one that starts another.
        {QStringLiteral("Music/alpha/Sub2/zulu.flac"),
         {{"title", "zulu"}, {"artist", "Zed Band"}, {"album", "Third"}, {"date", "1999"}}},
        {QStringLiteral("Music/Beta/lower/zebra.flac"),
         {{"title", "Zebra"}, {"artist", "Yann"}, {"album", "Third"}, {"composer", "Comp A"}}},
        {QStringLiteral("Music/Beta/lower/zebra2.flac"),
         {{"title", "Zebra Two"}, {"artist", "Yann"}, {"album", "Third"}, {"track", "2"}}},
        {QStringLiteral("Music/beta/Upper/heta.flac"),
         {{"title", "Heta"},
          {"artist", QString::fromUtf8("\xC3\x89ric")},
          {"album", "Fourth"},
          {"disc", "1"},
          {"genre", "Jazz"}}},
    };
}

QString hexAt(const QByteArray &bytes, int offset)
{
    return QString::fromLatin1(bytes.mid(offset, 16).toHex(' '));
}

// The name of the file and the first offset that differs, with 16 bytes of each side; an empty
// string when the two are the same.
QString firstDifference(const QString &name, const QByteArray &ours, const QByteArray &theirs)
{
    if (ours == theirs)
        return QString();
    int at = 0;
    const int common = int(qMin(ours.size(), theirs.size()));
    while (at < common && ours.at(at) == theirs.at(at))
        ++at;
    return QStringLiteral("%1: first difference at offset %2 (ours %3 bytes, theirs %4 bytes)\n"
                          "  ours:   %5\n  theirs: %6")
        .arg(name)
        .arg(at)
        .arg(ours.size())
        .arg(theirs.size())
        .arg(hexAt(ours, at), hexAt(theirs, at));
}

// Section 5: the paths of a file-name file, in its order.
QStringList pathsOf(const QByteArray &fileNames)
{
    QStringList paths;
    int pos = 12;
    auto number = [&](int at) {
        return qint32(quint8(fileNames.at(at)) | (quint8(fileNames.at(at + 1)) << 8) |
                      (quint8(fileNames.at(at + 2)) << 16) | (quint8(fileNames.at(at + 3)) << 24));
    };
    while (pos + 8 <= fileNames.size()) {
        const int length = number(pos);
        if (length < 1 || pos + 8 + length > fileNames.size())
            break;
        paths << QString::fromUtf8(fileNames.mid(pos + 8, length - 1));
        pos += 8 + length;
    }
    return paths;
}

QStringList databaseFileNames()
{
    QStringList names{QString(DB_MASTER_FILE)};
    for (int field : {0, 1, 2, 3, 4, 5, 6, 7, 8, 12})
        names << dbTextFileName(field);
    return names;
}

class TstMusicdbReference : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    DbFiles m_theirs;
    DbFiles m_ours;
    QVector<DbTrack> m_tracks;
    bool m_ready = false;

    bool makeFixture(const Fixture &fixture, int index, QString *error)
    {
        const QString full = m_dir.filePath(fixture.path);
        QDir().mkpath(QFileInfo(full).absolutePath());
        QStringList args{
            QStringLiteral("-nostdin"),
            QStringLiteral("-hide_banner"),
            QStringLiteral("-loglevel"),
            QStringLiteral("error"),
            QStringLiteral("-y"),
            QStringLiteral("-f"),
            QStringLiteral("lavfi"),
            QStringLiteral("-i"),
            QStringLiteral("sine=frequency=%1:sample_rate=44100:duration=1").arg(300 + 40 * index),
            QStringLiteral("-ac"),
            QStringLiteral("1"),
            QStringLiteral("-map_metadata"),
            QStringLiteral("-1"),
            QStringLiteral("-fflags"),
            QStringLiteral("+bitexact"),
            QStringLiteral("-flags:a"),
            QStringLiteral("+bitexact")};
        for (const auto &tag : fixture.tags)
            args << QStringLiteral("-metadata") << tag.first + QLatin1Char('=') + tag.second;
        args << full;
        QProcess ffmpeg;
        ffmpeg.start(QStandardPaths::findExecutable(QStringLiteral("ffmpeg")), args);
        if (!ffmpeg.waitForFinished(60000) || ffmpeg.exitCode() != 0) {
            *error = QStringLiteral("ffmpeg failed for %1: %2")
                         .arg(fixture.path, QString::fromUtf8(ffmpeg.readAllStandardError()));
            return false;
        }
        // An even second, a different one for each file.
        QFile file(full);
        if (!file.open(QIODevice::ReadWrite)) {
            *error = QStringLiteral("cannot open %1").arg(full);
            return false;
        }
        const QDateTime time = QDateTime(QDate(2021, 5, 1), QTime(12, 0, 0), QTimeZone::utc())
                                   .addSecs(2 * (index + 1) * 977);
        const bool done = file.setFileTime(time, QFileDevice::FileModificationTime);
        file.close();
        if (!done)
            *error = QStringLiteral("cannot set the time of %1").arg(full);
        return done;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        const QString reason = skipReason();
        if (!reason.isEmpty())
            QSKIP(qPrintable(reason));

        const QList<Fixture> fixtures = fixtureSet();
        for (int i = 0; i < fixtures.size(); ++i) {
            QString error;
            QVERIFY2(makeFixture(fixtures.at(i), i, &error), qPrintable(error));
        }

        // Their database (section 15.3): the folder they write into must exist and be empty.
        const QString folder = m_dir.filePath(QString::fromUtf8(TACETOS_REF_DATABASE_FOLDER));
        QVERIFY(QDir().mkpath(folder));
        QProcess tool;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("TZ"), QStringLiteral("UTC"));
        tool.setProcessEnvironment(env);
        tool.setWorkingDirectory(m_dir.path());
        tool.setProcessChannelMode(QProcess::MergedChannels);
        tool.start(toolPath(), {});
        QVERIFY2(tool.waitForStarted(10000), "the reference tool does not start");
        QVERIFY2(tool.waitForFinished(120000), "the reference tool does not finish");
        const QString output = QString::fromUtf8(tool.readAll());
        QVERIFY2(tool.exitStatus() == QProcess::NormalExit && tool.exitCode() == 0,
                 qPrintable(QStringLiteral("the reference tool failed (%1): %2")
                                .arg(tool.exitCode())
                                .arg(output)));
        for (const QString &name : databaseFileNames()) {
            QFile file(QDir(folder).filePath(name));
            QVERIFY2(file.open(QIODevice::ReadOnly),
                     qPrintable(QStringLiteral("the tool did not write %1: %2").arg(name, output)));
            m_theirs.insert(name, file.readAll());
        }

        // Our database: the tracks in the order of their file-name file.
        const QStringList paths = pathsOf(m_theirs.value(dbTextFileName(FieldFileName)));
        QCOMPARE(paths.size(), fixtures.size());
        for (const QString &path : paths) {
            QVERIFY2(path.startsWith(QLatin1Char('/')), qPrintable(path));
            const QString relative = path.mid(1);
            const QString absolute = m_dir.filePath(relative);
            const tacetos::library::TrackInfo info = tacetos::library::readTrack(absolute);
            QVERIFY2(info.status == tacetos::library::ReadStatus::Ok, qPrintable(relative));
            const QFileInfo fi(absolute);
            const auto track = dbTrackFrom(info, relative, QString(), fi.suffix().toLower(),
                                           fi.size(), fi.lastModified(), QTimeZone::utc());
            QVERIFY2(track.has_value(), qPrintable(relative));
            m_tracks.append(*track);
        }
        m_ours = buildDatabase(m_tracks);
        m_ready = true;
    }

    void elevenFilesAreIdentical()
    {
        QVERIFY(m_ready);
        QCOMPARE(m_ours.size(), 11);
        QCOMPARE(m_theirs.size(), 11);
        QStringList differences;
        for (const QString &name : databaseFileNames()) {
            QVERIFY2(m_ours.contains(name), qPrintable(name));
            const QString diff = firstDifference(name, m_ours.value(name), m_theirs.value(name));
            if (!diff.isEmpty())
                differences << diff;
        }
        QVERIFY2(differences.isEmpty(), qPrintable(differences.join(QLatin1Char('\n'))));
    }

    void theirDatabaseReadsBack()
    {
        QVERIFY(m_ready);
        const ReadResult result = readDatabase(m_theirs);
        QVERIFY2(result.ok, qPrintable(result.reason));
        QCOMPARE(result.database.tracks.size(), m_tracks.size());
        for (int i = 0; i < m_tracks.size(); ++i) {
            const DbTrack &read = result.database.tracks.at(i);
            const DbTrack &made = m_tracks.at(i);
            QStringList fields;
            for (int f = 0; f < DB_FIELD_COUNT; ++f) {
                // A merged text (section 4.3) is read back with the spelling of the first
                // track that has it (`Beta` and `beta` are one entry): equal under the
                // comparison of section 4.3 is the same text.
                const bool merged = f != FieldTitle && f != FieldFileName;
                const bool sameText = merged ? compareDbTexts(read.texts[f], made.texts[f]) == 0
                                             : read.texts[f] == made.texts[f];
                if (!sameText)
                    fields << QStringLiteral("text %1: read '%2', made '%3'")
                                  .arg(f)
                                  .arg(QString::fromUtf8(read.texts[f]),
                                       QString::fromUtf8(made.texts[f]));
                if (read.numbers[f] != made.numbers[f])
                    fields << QStringLiteral("number %1: read %2, made %3")
                                  .arg(f)
                                  .arg(read.numbers[f])
                                  .arg(made.numbers[f]);
            }
            if (read.flags != made.flags)
                fields << QStringLiteral("flags: read %1, made %2").arg(read.flags).arg(made.flags);
            QVERIFY2(fields.isEmpty(), qPrintable(QStringLiteral("track %1 (%2) differs: %3")
                                                      .arg(i)
                                                      .arg(QString::fromUtf8(made.path()),
                                                           fields.join(QStringLiteral("; ")))));
        }
    }
};

} // namespace

int main(int argc, char **argv)
{
    qputenv("TZ", "UTC");
    QCoreApplication app(argc, argv);
    const QString reason = skipReason();
    if (!reason.isEmpty()) {
        qInfo().noquote() << "tst_musicdb_reference: skipped:" << reason;
        return kSkipExitCode;
    }
    TstMusicdbReference test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_musicdb_reference.moc"
