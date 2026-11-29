// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Watcher" of docs/specs/library.md section 12: a file added to the inbox is seen by one
// scan after the delay, a burst of changes gives one scan, the limit of folders, and `window`
// after `RESCAN_AFTER_S` with a clock given by the test. The delays are short ones given by
// the test.

#include "libraryconstants.h"
#include "watcher.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace tacetos::library;

namespace {

void writeFile(const QString &root, const QString &relative)
{
    const QString path = QDir(root).filePath(relative);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("x");
}

} // namespace

class TestLibraryWatcher : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    QString m_root;

    QStringList relative(const QStringList &folders) const
    {
        QStringList out;
        for (const QString &folder : folders)
            out << QDir(m_root).relativeFilePath(folder);
        return out;
    }

private slots:
    void init()
    {
        m_dir.remove();
        m_dir = QTemporaryDir();
        QVERIFY(m_dir.isValid());
        m_root = QDir(m_dir.filePath("library")).absolutePath();
        QVERIFY(QDir().mkpath(m_root + "/To Add/Rock"));
        QVERIFY(QDir().mkpath(m_root + "/To Add/Rock/Live"));
        QVERIFY(QDir().mkpath(m_root + "/To Add/.hidden"));
        QVERIFY(QDir().mkpath(m_root + "/Music/Pop/Album"));
        QVERIFY(QDir().mkpath(m_root + "/Podcasts"));
        QVERIFY(QDir().mkpath(m_root + "/Other"));
    }

    void foldersAreTheInboxAndTheAreas()
    {
        bool cut = true;
        const QStringList folders = LibraryWatcher::foldersFor(m_root, 1000, &cut);
        QVERIFY(!cut);
        // Not below Music/, not Audiobooks/ (absent), not hidden ones, not other folders.
        QCOMPARE(relative(folders),
                 (QStringList{QStringLiteral("."), QStringLiteral("Music"),
                              QStringLiteral("Podcasts"), QStringLiteral("To Add"),
                              QStringLiteral("To Add/Rock"), QStringLiteral("To Add/Rock/Live")}));
        QVERIFY(LibraryWatcher::foldersFor(m_dir.filePath("none"), 1000).isEmpty());
    }

    void aFileInTheInboxGivesOneScanAfterTheDelay()
    {
        LibraryWatcher watcher;
        watcher.setDebounceMs(100);
        watcher.setRoot(m_root);
        QSignalSpy wanted(&watcher, &LibraryWatcher::scanWanted);
        QCOMPARE(wanted.count(), 0);

        writeFile(m_root, "To Add/Rock/new.mp3");
        QTest::qWait(30);
        QCOMPARE(wanted.count(), 0); // the delay has not passed
        QTRY_COMPARE_WITH_TIMEOUT(wanted.count(), 1, 3000);
        QCOMPARE(wanted.at(0).at(0).toString(), QStringLiteral("watch"));
        QTest::qWait(300);
        QCOMPARE(wanted.count(), 1);
    }

    void aBurstGivesOneScan()
    {
        LibraryWatcher watcher;
        watcher.setDebounceMs(200);
        watcher.setRoot(m_root);
        QSignalSpy wanted(&watcher, &LibraryWatcher::scanWanted);
        for (int i = 0; i < 30; ++i) {
            writeFile(m_root, QStringLiteral("To Add/Rock/%1.mp3").arg(i));
            QTest::qWait(5); // each change restarts the timer
        }
        QTRY_COMPARE_WITH_TIMEOUT(wanted.count(), 1, 3000);
        QTest::qWait(500);
        QCOMPARE(wanted.count(), 1);
    }

    void aNewFolderInTheInboxIsWatchedAfterTheScan()
    {
        LibraryWatcher watcher;
        watcher.setDebounceMs(50);
        watcher.setRoot(m_root);
        QSignalSpy wanted(&watcher, &LibraryWatcher::scanWanted);
        QVERIFY(QDir().mkpath(m_root + "/To Add/Jazz"));
        QTRY_COMPARE_WITH_TIMEOUT(wanted.count(), 1, 3000);
        QVERIFY(!watcher.watchedFolders().contains(m_root + "/To Add/Jazz"));
        watcher.scanEnded();
        QVERIFY(watcher.watchedFolders().contains(m_root + "/To Add/Jazz"));
    }

    void theLimitKeepsTheFirstFoldersAndTheTriggersWork()
    {
        LibraryWatcher watcher;
        QList<QString> lines;
        connect(&watcher, &LibraryWatcher::logLine, this,
                [&lines](tacetos::journal::Level, const QString &text) { lines << text; });
        watcher.setMaxFolders(3);
        watcher.setRoot(m_root);
        QSignalSpy wanted(&watcher, &LibraryWatcher::scanWanted);
        QCOMPARE(relative(watcher.watchedFolders()),
                 (QStringList{QStringLiteral("."), QStringLiteral("Music"),
                              QStringLiteral("Podcasts")}));
        QCOMPARE(lines, (QList<QString>{QStringLiteral("watch: limit of 3 folders reached")}));

        watcher.trigger(ScanReason::Request);
        QCOMPARE(wanted.count(), 1);
        QCOMPARE(wanted.at(0).at(0).toString(), QStringLiteral("request"));
    }

    void theReasonsAreNamed()
    {
        QCOMPARE(scanReasonName(ScanReason::Start), QStringLiteral("start"));
        QCOMPARE(scanReasonName(ScanReason::Folder), QStringLiteral("folder"));
        QCOMPARE(scanReasonName(ScanReason::Watch), QStringLiteral("watch"));
        QCOMPARE(scanReasonName(ScanReason::Window), QStringLiteral("window"));
        QCOMPARE(scanReasonName(ScanReason::Own), QStringLiteral("own"));
        QCOMPARE(scanReasonName(ScanReason::Request), QStringLiteral("request"));

        LibraryWatcher watcher;
        watcher.setRoot(m_root);
        QSignalSpy wanted(&watcher, &LibraryWatcher::scanWanted);
        watcher.trigger(ScanReason::Start);
        watcher.trigger(ScanReason::Folder);
        watcher.trigger(ScanReason::Own);
        QCOMPARE(wanted.count(), 3);
        QCOMPARE(wanted.at(0).at(0).toString(), QStringLiteral("start"));
        QCOMPARE(wanted.at(1).at(0).toString(), QStringLiteral("folder"));
        QCOMPARE(wanted.at(2).at(0).toString(), QStringLiteral("own"));
    }

    void windowAsksOnlyAfterTheDelay()
    {
        qint64 time = 1'000'000;
        LibraryWatcher watcher;
        watcher.setClock([&time] { return time; });
        watcher.setRescanAfterS(60);
        watcher.setRoot(m_root);
        QSignalSpy wanted(&watcher, &LibraryWatcher::scanWanted);

        watcher.scanEnded();
        time += 59'000;
        watcher.windowActivated();
        QCOMPARE(wanted.count(), 0);
        time += 2'000; // 61 s after the end of the scan
        watcher.windowActivated();
        QCOMPARE(wanted.count(), 1);
        QCOMPARE(wanted.at(0).at(0).toString(), QStringLiteral("window"));
    }

    void anUnavailableLibraryChecksTheRoot()
    {
#ifdef Q_OS_WIN
        QSKIP("A watched folder cannot be renamed on Windows");
#endif
        LibraryWatcher watcher;
        watcher.setRoot(m_root);
        QSignalSpy wanted(&watcher, &LibraryWatcher::scanWanted);
        QSignalSpy back(&watcher, &LibraryWatcher::folderBack);

        const QString moved = m_dir.filePath("moved");
        QVERIFY(QDir().rename(m_root, moved));
        watcher.setUnavailable(true);
        watcher.windowActivated();
        watcher.trigger(ScanReason::Request);
        QCOMPARE(wanted.count(), 0);
        QCOMPARE(back.count(), 0);

        QVERIFY(QDir().rename(moved, m_root));
        watcher.trigger(ScanReason::Request);
        QCOMPARE(back.count(), 1);
        QCOMPARE(wanted.count(), 1);
        QCOMPARE(wanted.at(0).at(0).toString(), QStringLiteral("request"));
        // Ready again: the next `request` goes straight through.
        watcher.trigger(ScanReason::Request);
        QCOMPARE(back.count(), 1);
        QCOMPARE(wanted.count(), 2);
    }

    void noRootAsksForNothing()
    {
        LibraryWatcher watcher;
        QSignalSpy wanted(&watcher, &LibraryWatcher::scanWanted);
        watcher.trigger(ScanReason::Start);
        watcher.windowActivated();
        QCOMPARE(wanted.count(), 0);
    }
};

QTEST_GUILESS_MAIN(TestLibraryWatcher)
#include "tst_library_watcher.moc"
