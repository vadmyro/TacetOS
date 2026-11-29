// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Journal" of docs/specs/library.md section 12 and the lines of section 10 that the worker
// and the watcher write: the texts, the domain `library`, and no name of a file, an album, an
// artist or a category in any line written during a scan and a job.

#include "cache.h"
#include "journalbridge.h"
#include "libraryconstants.h"
#include "watcher.h"
#include "worker.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <journal.h>

using namespace tacetos::library;
namespace jr = tacetos::journal;

namespace {

void writeFile(const QString &root, const QString &relative)
{
    const QString path = QDir(root).filePath(relative);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("x");
}

TrackInfo fakeRead(const QString &path)
{
    TrackInfo info;
    info.status = ReadStatus::Ok;
    info.title = QStringLiteral("Zebra Anthem");
    info.artist = QStringLiteral("Quartz Ensemble");
    info.album = QStringLiteral("Marmalade Skies");
    info.grouping = {QStringLiteral("Velvet Mood")};
    if (path.endsWith(QLatin1String("broken.mp3")))
        info.status = ReadStatus::Unreadable;
    return info;
}

} // namespace

class TestLibraryJournal : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    QString m_root;
    QString m_cacheFile;

    WorkerOptions options() const
    {
        WorkerOptions options;
        options.root = m_root;
        options.cacheFile = m_cacheFile;
        options.read = fakeRead;
        return options;
    }

    static QStringList texts(const jr::Journal &journal)
    {
        QStringList out;
        for (const jr::Entry &entry : journal.entries()) {
            if (entry.domain == jr::Domain::Library)
                out << entry.text;
        }
        return out;
    }

private slots:
    void init()
    {
        m_dir.remove();
        m_dir = QTemporaryDir();
        QVERIFY(m_dir.isValid());
        m_root = m_dir.filePath("library");
        m_cacheFile = m_dir.filePath("data/library/cache.sqlite");
        QVERIFY(QDir().mkpath(m_root));
        writeFile(m_root, "Music/Marmalade Skies/01 Zebra Anthem.mp3");
        writeFile(m_root, "Music/Marmalade Skies/02 Zebra Anthem.mp3");
        writeFile(m_root, "To Add/Quartz Ensemble/broken.mp3");
    }

    void aScanWritesItsLinesWithoutNames()
    {
        jr::Journal journal;
        LibraryWorker worker(options());
        connectToJournal(&worker, &journal);
        QSignalSpy finished(&worker, &LibraryWorker::scanFinished);
        QSignalSpy job(&worker, &LibraryWorker::jobFinished);
        worker.start();
        worker.requestScan(QStringLiteral("start"));
        worker.runJob([](LibraryCache &, const QString &) {});
        QTRY_COMPARE(finished.count(), 1);
        QTRY_COMPARE(job.count(), 1);
        QTRY_VERIFY(texts(journal).size() >= 2);

        const QStringList lines = texts(journal);
        QCOMPARE(lines.at(0), QStringLiteral("scan start: reason start"));
        QVERIFY2(lines.at(1).startsWith(QStringLiteral("scan done: 3 files, 3 added, 0 updated, "
                                                       "0 removed, 1 unreadable, ")),
                 qPrintable(lines.at(1)));
        QVERIFY(lines.at(1).endsWith(QStringLiteral(" ms")));
        for (const jr::Entry &entry : journal.entries()) {
            QCOMPARE(entry.domain, jr::Domain::Library);
            QCOMPARE(entry.port, QString());
        }

        // A stop, then a scan of a root that went away: still no name.
        worker.requestScan(QStringLiteral("request"));
        QTRY_COMPARE(finished.count(), 2);
        QVERIFY(QDir(m_root).removeRecursively());
        worker.requestScan(QStringLiteral("window"));
        QTRY_COMPARE(finished.count(), 3);
        QTRY_VERIFY(texts(journal).size() >= 7);

        const QStringList all = texts(journal);
        QVERIFY(all.contains(QStringLiteral("folder unavailable: ") + m_root) ||
                all.contains(QStringLiteral("folder unavailable: ") +
                             m_root.replace(QDir::homePath(), QStringLiteral("~"))));
        QVERIFY(all.contains(QStringLiteral("scan failed: folder-missing")));
        for (const QString &line : all) {
            for (const char *name : {"Zebra", "Quartz", "Marmalade", "Velvet", "broken", "Anthem"})
                QVERIFY2(!line.contains(QLatin1String(name), Qt::CaseInsensitive),
                         qPrintable(line));
        }
    }

    void aStoppedScanSaysSo()
    {
        jr::Journal journal;
        WorkerOptions opts = options();
        LibraryWorker *workerPtr = nullptr;
        opts.read = [&](const QString &path) {
            workerPtr->stopScan();
            return fakeRead(path);
        };
        LibraryWorker worker(opts);
        workerPtr = &worker;
        connectToJournal(&worker, &journal);
        QSignalSpy finished(&worker, &LibraryWorker::scanFinished);
        worker.start();
        worker.requestScan(QStringLiteral("own"));
        QTRY_COMPARE(finished.count(), 1);
        QTRY_VERIFY(texts(journal).size() >= 2);
        QCOMPARE(texts(journal).at(0), QStringLiteral("scan start: reason own"));
        QVERIFY(texts(journal).at(1).startsWith(QStringLiteral("scan stopped: 3 files, 1 added")));
    }

    void aCacheOfAnotherRootIsReported()
    {
        {
            LibraryCache other;
            QVERIFY(other.openWriter(m_cacheFile, m_dir.filePath("elsewhere")));
        }
        jr::Journal journal;
        LibraryWorker worker(options());
        connectToJournal(&worker, &journal);
        QSignalSpy finished(&worker, &LibraryWorker::scanFinished);
        worker.start();
        worker.requestScan(QStringLiteral("start"));
        QTRY_COMPARE(finished.count(), 1);
        QTRY_VERIFY(texts(journal).size() >= 3);
        QCOMPARE(texts(journal).at(1), QStringLiteral("cache rebuilt: other root"));
        for (const jr::Entry &entry : journal.entries()) {
            if (entry.text.startsWith(QLatin1String("cache")))
                QCOMPARE(entry.level, jr::Level::Info);
        }
    }

    void aBrokenCacheIsSetAsideWithAWarning()
    {
        QVERIFY(QDir().mkpath(QFileInfo(m_cacheFile).absolutePath()));
        QFile bad(m_cacheFile);
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write(QByteArray(2000, 'x'));
        bad.close();

        jr::Journal journal;
        LibraryWorker worker(options());
        connectToJournal(&worker, &journal);
        QSignalSpy finished(&worker, &LibraryWorker::scanFinished);
        worker.start();
        worker.requestScan(QStringLiteral("start"));
        QTRY_COMPARE(finished.count(), 1);
        QTRY_VERIFY(texts(journal).size() >= 3);
        bool found = false;
        for (const jr::Entry &entry : journal.entries()) {
            if (entry.text.startsWith(QLatin1String("cache set aside: "))) {
                found = true;
                QCOMPARE(entry.level, jr::Level::Warning);
            }
        }
        QVERIFY(found);
    }

    void theWatcherWritesItsWarnings()
    {
        QVERIFY(QDir().mkpath(m_root + "/To Add/A"));
        QVERIFY(QDir().mkpath(m_root + "/To Add/B"));
        jr::Journal journal;
        LibraryWatcher watcher;
        connectToJournal(&watcher, &journal);
        watcher.setMaxFolders(2);
        watcher.setRoot(m_root);
        QTRY_COMPARE(texts(journal),
                     (QStringList{QStringLiteral("watch: limit of 2 folders reached")}));
        QCOMPARE(journal.entries().at(0).level, jr::Level::Warning);
    }
};

QTEST_GUILESS_MAIN(TestLibraryJournal)
#include "tst_library_journal.moc"
