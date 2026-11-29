// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Rules jobs" of docs/specs/library-screens.md sections 10.1, 10.3 and 10.4 on files made in
// a QTemporaryDir: add, move, rename (folders, lines, settings, in this order, the case change,
// the stop and the second run), remove, the file changed outside, the broken settings, the
// categories with a writer of tags given by the test, and the lines of the journal.

#include "cache.h"
#include "libraryconstants.h"
#include "rulesjobs.h"
#include "settings.h"
#include "skeleton.h"
#include "worker.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace tacetos::library;

namespace {

void writeFile(const QString &root, const QString &relative, const QByteArray &content = "x")
{
    const QString path = QDir(root).filePath(relative);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
}

QByteArray readFile(const QString &root, const QString &relative)
{
    QFile file(QDir(root).filePath(relative));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool isDir(const QString &root, const QString &relative)
{
    return QFileInfo(QDir(root).filePath(relative)).isDir();
}

RulesChange change(RulesKind kind, const QString &name, const QString &newName = {})
{
    RulesChange result;
    result.kind = kind;
    result.name = name;
    result.newName = newName;
    return result;
}

const QByteArray kTable = "Nova\tPop/US\nOld\tPop/FR\textra\nOther\tRock/US\n# note\n";

} // namespace

class TestLibraryRulesJobs : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    QString m_root;
    QString m_cacheFile;
    QList<QPair<bool, QString>> m_log;
    QStringList m_steps;
    QStringList m_written; // the files the fake writer was asked for, with their new grouping

    RulesHooks hooks()
    {
        RulesHooks result;
        result.log = [this](bool warning, const QString &text) { m_log.append({warning, text}); };
        result.step = [this](const QString &name) {
            m_steps.append(name);
            return !m_failAt.contains(m_steps.size());
        };
        result.write = [this](const QString &, const QString &path, const TagChanges &changes) {
            m_written.append(QFileInfo(path).fileName() + QLatin1Char('=') +
                             changes.grouping.value().join(QLatin1Char('|')));
            m_groupings.insert(QFileInfo(path).fileName(), changes.grouping.value());
            return WriteResult();
        };
        result.read = [this](const QString &path) {
            TrackInfo info;
            info.status = ReadStatus::Ok;
            info.grouping = m_groupings.value(QFileInfo(path).fileName());
            info.size = QFileInfo(path).size();
            info.modified = QFileInfo(path).lastModified().toMSecsSinceEpoch();
            return info;
        };
        return result;
    }

    QList<int> m_failAt; // the step numbers (from 1) that fail
    QHash<QString, QStringList> m_groupings;

    RulesReport run(const RulesChange &c)
    {
        LibraryCache cache;
        if (!cache.openWriter(m_cacheFile, m_root)) {
            QTest::qFail("cache not opened", __FILE__, __LINE__);
            return {};
        }
        return runRulesChange(m_root, cache, c, hooks());
    }

    void addTrack(const QString &path, const QStringList &grouping = {})
    {
        writeFile(m_root, path);
        LibraryCache cache;
        QVERIFY(cache.openWriter(m_cacheFile, m_root));
        WalkedFile file;
        file.path = path;
        file.area = Area::Music;
        file.format = path.mid(path.lastIndexOf(QLatin1Char('.')) + 1);
        file.size = 1;
        file.modified = QFileInfo(QDir(m_root).filePath(path)).lastModified().toMSecsSinceEpoch();
        TrackInfo info;
        info.status = ReadStatus::Ok;
        info.grouping = grouping;
        m_groupings.insert(QFileInfo(path).fileName(), grouping);
        QVERIFY(cache.refreshTrack(file, info));
    }

    QStringList cachedGrouping(const QString &path)
    {
        LibraryCache cache;
        if (!cache.openWriter(m_cacheFile, m_root))
            return {};
        QStringList names = cache.categories(path);
        names.sort(); // the cache does not keep the order
        return names;
    }

    void noNameInJournal(const QStringList &names)
    {
        for (const auto &line : std::as_const(m_log)) {
            for (const QString &name : names)
                QVERIFY2(!line.second.contains(name), qPrintable(line.second));
        }
    }

private slots:
    void init()
    {
        m_dir.remove();
        m_dir = QTemporaryDir();
        QVERIFY(m_dir.isValid());
        m_root = m_dir.filePath("library");
        QVERIFY(QDir().mkpath(m_root));
        m_cacheFile = m_dir.filePath("cache.sqlite");
        QVERIFY(createSkeleton(m_root, LibrarySettings::defaults()).ok);
        writeFile(m_root, "Artists.tsv", kTable);
        m_log.clear();
        m_steps.clear();
        m_written.clear();
        m_failAt.clear();
        m_groupings.clear();
    }

    void addMakesTheSkeleton()
    {
        RulesChange c = change(RulesKind::Add, "Soul");
        const RulesReport report = run(c);
        QVERIFY(report.done());
        QVERIFY(isDir(m_root, "Music/Soul"));
        QVERIFY(isDir(m_root, "To Add/Soul/FR"));
        QCOMPARE(LibrarySettings::load(m_root).settings.genres.last(), QStringLiteral("Soul"));

        c = change(RulesKind::Add, "XX");
        c.part = PlacePart::Language;
        QVERIFY(run(c).done());
        QVERIFY(isDir(m_root, "To Add/Rap/XX"));
        QVERIFY(isDir(m_root, "To Add/Soul/XX"));
        QCOMPARE(m_log.at(0).second, QStringLiteral("rules: genre added"));
        QCOMPARE(m_log.at(1).second, QStringLiteral("rules: language added"));
        noNameInJournal({"Soul", "XX"});
    }

    void addRefusesABadName()
    {
        RulesReport report = run(change(RulesKind::Add, "Rap"));
        QCOMPARE(report.refusal, QStringLiteral("invalid-name"));
        QVERIFY(!report.problem.isEmpty());
        QCOMPARE(m_log.last().second, QStringLiteral("rules change refused: invalid-name"));
        QVERIFY(m_log.last().first);
        QVERIFY(!QFileInfo::exists(QDir(m_root).filePath("Library.json")));
    }

    void moveWritesTheSettingsOnly()
    {
        const FileStamp table = stampOf(m_root, "Artists.tsv");
        RulesChange c = change(RulesKind::Move, "Pop");
        c.position = 0;
        QVERIFY(run(c).done());
        const LibrarySettings settings = LibrarySettings::load(m_root).settings;
        QCOMPARE(settings.genres.first(), QStringLiteral("Pop"));
        QCOMPARE(settings.genres.size(), LibrarySettings::defaults().genres.size());
        QCOMPARE(stampOf(m_root, "Artists.tsv"), table);
        QVERIFY(isDir(m_root, "Music/Pop"));
        QCOMPARE(m_log.last().second, QStringLiteral("rules: genre moved"));
    }

    void renameInOrder()
    {
        writeFile(m_root, "Music/Pop/FR/keep.mp3");
        const RulesReport report = run(change(RulesKind::Rename, "Pop", "Synth"));
        QVERIFY(report.done());
        // The folders, then `Artists.tsv`, then `Library.json`.
        QCOMPARE(m_steps, (QStringList{"folder", "folder", "artists-file", "settings"}));
        QVERIFY(isDir(m_root, "Music/Synth"));
        QVERIFY(isDir(m_root, "To Add/Synth/US"));
        QVERIFY(!isDir(m_root, "Music/Pop"));
        QVERIFY(QFileInfo::exists(QDir(m_root).filePath("Music/Synth/FR/keep.mp3")));
        QCOMPARE(readFile(m_root, "Artists.tsv"),
                 QByteArray("Nova\tSynth/US\nOld\tSynth/FR\textra\nOther\tRock/US\n# note\n"));
        QVERIFY(LibrarySettings::load(m_root).settings.genres.contains("Synth"));
        QCOMPARE(report.folders, 2);
        QCOMPARE(report.lines, 2);
        QCOMPARE(m_log.last().second, QStringLiteral("rules: genre renamed: 2 folders, 2 lines"));
        noNameInJournal({"Pop", "Synth"});
    }

    void renameALanguage()
    {
        RulesChange c = change(RulesKind::Rename, "US", "USA");
        c.part = PlacePart::Language;
        const RulesReport report = run(c);
        QVERIFY(report.done());
        QVERIFY(isDir(m_root, "To Add/Rock/USA"));
        QCOMPARE(readFile(m_root, "Artists.tsv"),
                 QByteArray("Nova\tPop/USA\nOld\tPop/FR\textra\nOther\tRock/USA\n# note\n"));
        QCOMPARE(
            m_log.last().second,
            QStringLiteral("rules: language renamed: %1 folders, 2 lines").arg(report.folders));
    }

    void renameOfCaseOnlyGoesThroughTheTemporaryName()
    {
        const RulesReport report = run(change(RulesKind::Rename, "OST", "Ost"));
        QVERIFY(report.done());
        // Two steps for each folder: to the temporary name, then to the new one.
        QCOMPARE(m_steps, (QStringList{"folder", "folder", "folder", "folder", "settings"}));
        const QStringList names = QDir(QDir(m_root).filePath("Music")).entryList(QDir::Dirs);
        QVERIFY(names.contains("Ost"));
        QVERIFY(!names.contains("OST"));
        for (const QString &name : names)
            QVERIFY(!name.endsWith(kRenameTemporarySuffix));
    }

    void aRenameThatStoppedIsFinishedByTheSecondRun()
    {
        m_failAt = {2}; // the second folder fails
        RulesReport report = run(change(RulesKind::Rename, "Pop", "Synth"));
        QCOMPARE(report.stopped, QStringLiteral("folder"));
        QVERIFY(!report.done());
        QVERIFY(isDir(m_root, "To Add/Synth")); // the first folder was renamed
        QVERIFY(isDir(m_root, "Music/Pop"));    // the second was not
        QCOMPARE(readFile(m_root, "Artists.tsv"), kTable);
        QVERIFY(!QFileInfo::exists(QDir(m_root).filePath("Library.json")));
        QCOMPARE(m_log.last().second, QStringLiteral("rules: rename stopped: folder"));
        QVERIFY(m_log.last().first);

        m_failAt.clear();
        m_steps.clear();
        report = run(change(RulesKind::Rename, "Pop", "Synth"));
        QVERIFY(report.done());
        QCOMPARE(report.foldersDone, 1);
        QCOMPARE(report.folders, 1);
        QVERIFY(!isDir(m_root, "Music/Pop"));
        QVERIFY(isDir(m_root, "Music/Synth"));
        QVERIFY(readFile(m_root, "Artists.tsv").contains("Nova\tSynth/US"));
        QVERIFY(LibrarySettings::load(m_root).settings.genres.contains("Synth"));
    }

    void aStopAtTheTableLeavesTheSettings()
    {
        m_failAt = {3}; // the write of `Artists.tsv`
        const RulesReport report = run(change(RulesKind::Rename, "Pop", "Synth"));
        QCOMPARE(report.stopped, QStringLiteral("artists-file"));
        QCOMPARE(readFile(m_root, "Artists.tsv"), kTable);
        QVERIFY(!isDir(m_root, "Music/Pop"));
        QVERIFY(!LibrarySettings::load(m_root).settings.genres.contains("Synth"));
    }

    void aNameTakenOnDiskRefusesWithoutAnyWrite()
    {
        QVERIFY(QDir().mkpath(QDir(m_root).filePath("Music/synth")));
        const RulesReport report = run(change(RulesKind::Rename, "Pop", "Synth"));
        QCOMPARE(report.refusal, QStringLiteral("name-taken"));
        QCOMPARE(report.takenFolder, QStringLiteral("Music/synth"));
        QVERIFY(isDir(m_root, "Music/Pop"));
        QVERIFY(m_steps.isEmpty());
        QCOMPARE(m_log.last().second, QStringLiteral("rules change refused: name-taken"));
    }

    void previewCountsAndWritesNothing()
    {
        RulesChange c = change(RulesKind::Rename, "Pop", "Synth");
        c.previewOnly = true;
        const RulesReport report = run(c);
        QVERIFY(report.done());
        QCOMPARE(report.folders, 2);
        QCOMPARE(report.lines, 2);
        QVERIFY(isDir(m_root, "Music/Pop"));
        QCOMPARE(readFile(m_root, "Artists.tsv"), kTable);
        QVERIFY(m_log.isEmpty());
    }

    void removeTakesTheEmptyFoldersAndKeepsTheOthers()
    {
        QVERIFY(run(change(RulesKind::Add, "Soul")).done());
        writeFile(m_root, "To Add/Soul/FR/readme.txt");
        m_log.clear();
        const RulesReport report = run(change(RulesKind::Remove, "Soul"));
        QVERIFY(report.done());
        QVERIFY(!isDir(m_root, "Music/Soul"));
        QVERIFY(isDir(m_root, "To Add/Soul/FR"));
        QVERIFY(!isDir(m_root, "To Add/Soul/US"));
        QCOMPARE(report.foldersKept, QStringList{"To Add/Soul"});
        QVERIFY(report.foldersRemoved > 0);
        QVERIFY(!LibrarySettings::load(m_root).settings.genres.contains("Soul"));
        QCOMPARE(m_log.last().second, QStringLiteral("rules: genre removed"));
        noNameInJournal({"Soul"});
    }

    void removeIsRefusedWhenSomethingUsesTheName()
    {
        addTrack("Music/Reggae/FR/a.mp3");
        RulesReport report = run(change(RulesKind::Remove, "Reggae"));
        QCOMPARE(report.refusal, QStringLiteral("in-use"));
        QCOMPARE(report.uses.tracks, 1);
        QVERIFY(isDir(m_root, "Music/Reggae"));

        report = run(change(RulesKind::Remove, "Pop")); // the table names it
        QCOMPARE(report.refusal, QStringLiteral("in-use"));
        QCOMPARE(report.uses.artists, 2);
        QVERIFY(isDir(m_root, "Music/Pop"));
    }

    void theLastNameCannotBeRemoved()
    {
        LibrarySettings settings = LibrarySettings::defaults();
        settings.languages = {"FR"};
        QVERIFY(LibrarySettings::save(m_root, settings));
        RulesChange c = change(RulesKind::Remove, "FR");
        c.part = PlacePart::Language;
        // `FR` is used by the table too: take the table away to reach the last-name check.
        QFile::remove(QDir(m_root).filePath("Artists.tsv"));
        QCOMPARE(run(c).refusal, QStringLiteral("last-name"));
    }

    void aFileChangedOutsideIsRefused()
    {
        RulesChange c = change(RulesKind::Move, "Pop");
        c.settingsStamp = stampOf(m_root, "Library.json");
        c.artistsStamp = stampOf(m_root, "Artists.tsv");
        QVERIFY(run(c).done()); // nothing changed since: allowed (Library.json is written after)

        c.settingsStamp = stampOf(m_root, "Library.json");
        c.artistsStamp = stampOf(m_root, "Artists.tsv");
        writeFile(m_root, "Artists.tsv", kTable + "Late\tPop/FR\n");
        RulesReport report = run(c);
        QCOMPARE(report.refusal, QStringLiteral("changed-outside"));
        QCOMPARE(m_log.last().second, QStringLiteral("rules change refused: changed-outside"));
        // The report carries the stamps now, for the page to read again.
        QCOMPARE(report.artistsStamp, stampOf(m_root, "Artists.tsv"));

        c.artistsStamp = report.artistsStamp;
        c.settingsStamp = FileStamp{true, 3, 3};
        QCOMPARE(run(c).refusal, QStringLiteral("changed-outside"));
    }

    void brokenSettingsRefuseEveryJob()
    {
        writeFile(m_root, "Library.json", "{ not json");
        const QByteArray before = readFile(m_root, "Library.json");
        const QList<RulesKind> kinds = {RulesKind::Add,
                                        RulesKind::Move,
                                        RulesKind::Rename,
                                        RulesKind::Remove,
                                        RulesKind::AddCategory,
                                        RulesKind::MoveCategory,
                                        RulesKind::RenameCategory,
                                        RulesKind::RemoveCategory};
        for (RulesKind kind : kinds) {
            const RulesReport report = run(change(kind, "Pop", "Synth"));
            QCOMPARE(report.refusal, QStringLiteral("settings"));
            QVERIFY(!report.problem.isEmpty());
        }
        QCOMPARE(readFile(m_root, "Library.json"), before);
        QCOMPARE(readFile(m_root, "Artists.tsv"), kTable);
        QVERIFY(isDir(m_root, "Music/Pop"));
        QVERIFY(m_steps.isEmpty());
    }

    void categoriesAddAndMoveWriteTheSettingsOnly()
    {
        QVERIFY(run(change(RulesKind::AddCategory, "Night")).done());
        QVERIFY(run(change(RulesKind::AddCategory, "Gym")).done());
        RulesChange c = change(RulesKind::MoveCategory, "Gym");
        c.position = 0;
        QVERIFY(run(c).done());
        QCOMPARE(LibrarySettings::load(m_root).settings.categories, (QStringList{"Gym", "Night"}));
        QVERIFY(m_written.isEmpty());
        QCOMPARE(run(change(RulesKind::AddCategory, "night")).refusal,
                 QStringLiteral("invalid-name"));
    }

    void categoryRenameWritesTheTagsAndCountsTheReadOnlyFormats()
    {
        QVERIFY(run(change(RulesKind::AddCategory, "Night")).done());
        addTrack("Music/Rap/FR/a.mp3", {"Gym", "night", "Chill"});
        addTrack("Music/Rap/FR/b.flac", {"Night"});
        addTrack("Music/Rap/FR/c.wav", {"Night"});
        addTrack("Music/Rap/FR/d.mp3", {"Gym"});
        m_log.clear();

        RulesChange c = change(RulesKind::RenameCategory, "Night", "Evening");
        c.previewOnly = true;
        RulesReport report = run(c);
        QCOMPARE(report.tracksWritten, 2);
        QCOMPARE(report.tracksReadOnly, 1);
        QVERIFY(m_written.isEmpty());
        QCOMPARE(LibrarySettings::load(m_root).settings.categories, QStringList{"Night"});

        c.previewOnly = false;
        report = run(c);
        QVERIFY(report.done());
        QCOMPARE(report.tracksWritten, 2);
        QCOMPARE(report.tracksReadOnly, 1);
        QCOMPARE(report.tracksFailed, 0);
        m_written.sort();
        QCOMPARE(m_written, (QStringList{"a.mp3=Gym|Evening|Chill", "b.flac=Evening"}));
        QCOMPARE(LibrarySettings::load(m_root).settings.categories, QStringList{"Evening"});
        QCOMPARE(cachedGrouping("Music/Rap/FR/a.mp3"), (QStringList{"Chill", "Evening", "Gym"}));
        QCOMPARE(cachedGrouping("Music/Rap/FR/c.wav"), QStringList{"Night"}); // kept as it was
        QCOMPARE(m_log.last().second,
                 QStringLiteral("rules: category renamed: 2 tracks written, 1 read only"));
        noNameInJournal({"Night", "Evening", "Gym"});
    }

    void categoryRemoveCanLeaveTheTracksAlone()
    {
        QVERIFY(run(change(RulesKind::AddCategory, "Night")).done());
        addTrack("Music/Rap/FR/a.mp3", {"Night", "Gym"});

        RulesReport report = run(change(RulesKind::RemoveCategory, "Night"));
        QVERIFY(report.done());
        QVERIFY(m_written.isEmpty());
        QVERIFY(LibrarySettings::load(m_root).settings.categories.isEmpty());
        QCOMPARE(cachedGrouping("Music/Rap/FR/a.mp3"), (QStringList{"Gym", "Night"}));

        QVERIFY(run(change(RulesKind::AddCategory, "Night")).done());
        RulesChange c = change(RulesKind::RemoveCategory, "Night");
        c.alsoFromTracks = true;
        report = run(c);
        QVERIFY(report.done());
        QCOMPARE(m_written, QStringList{"a.mp3=Gym"});
        QCOMPARE(cachedGrouping("Music/Rap/FR/a.mp3"), QStringList{"Gym"});
        QCOMPARE(m_log.last().second,
                 QStringLiteral("rules: category removed: 1 tracks written, 0 read only"));
    }

    void aFailedTagWriteIsCounted()
    {
        QVERIFY(run(change(RulesKind::AddCategory, "Night")).done());
        addTrack("Music/Rap/FR/a.mp3", {"Night"});
        LibraryCache cache;
        QVERIFY(cache.openWriter(m_cacheFile, m_root));
        RulesHooks h = hooks();
        h.write = [](const QString &, const QString &, const TagChanges &) {
            WriteResult result;
            result.outcome = WriteOutcome::SaveFailed;
            return result;
        };
        const RulesReport report =
            runRulesChange(m_root, cache, change(RulesKind::RenameCategory, "Night", "Late"), h);
        QCOMPARE(report.tracksFailed, 1);
        QCOMPARE(report.tracksWritten, 0);
    }

    void theWorkerRunsTheJobAndScansAfterARename()
    {
        WorkerOptions options;
        options.root = m_root;
        options.cacheFile = m_cacheFile;
        LibraryWorker worker(options);
        qRegisterMetaType<RulesReport>();
        QSignalSpy finished(&worker, &LibraryWorker::rulesChangeFinished);
        QSignalSpy scans(&worker, &LibraryWorker::scanStarted);
        QSignalSpy lines(&worker, &LibraryWorker::logLine);
        worker.start();
        worker.requestRulesChange(change(RulesKind::Add, "Soul"));
        worker.requestRulesChange(change(RulesKind::Rename, "Pop", "Synth"));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 2, 10000);
        const auto first = finished.at(0).at(0).value<RulesReport>();
        const auto second = finished.at(1).at(0).value<RulesReport>();
        QCOMPARE(first.kind, RulesKind::Add);
        QCOMPARE(second.kind, RulesKind::Rename);
        QVERIFY(second.done());
        QTRY_VERIFY_WITH_TIMEOUT(scans.size() >= 1, 10000);
        QCOMPARE(scans.last().at(0).toString(), QStringLiteral("own"));
        QStringList texts;
        for (const auto &line : std::as_const(lines))
            texts.append(line.at(1).toString());
        QVERIFY(texts.contains(QStringLiteral("rules: genre added")));
        QVERIFY(texts.contains(QStringLiteral("rules: genre renamed: 2 folders, 2 lines")));
    }
};

QTEST_GUILESS_MAIN(TestLibraryRulesJobs)
#include "tst_library_rulesjobs.moc"
