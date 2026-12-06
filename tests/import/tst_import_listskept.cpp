// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "cache.h"
#include "findjob.h"
#include "findplaylist.h"
#include "findstore.h"
#include "libraryconstants.h"
#include "store.h"
#include "walk.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace tacetos::import;
namespace lib = tacetos::library;

namespace {

ParsedList parsed(const QString &name, int count)
{
    ParsedList list;
    list.name = name;
    list.source = name + QLatin1String(".csv");
    list.kind = ListKind::Exportify;
    for (int i = 0; i < count; ++i) {
        ListEntry e;
        e.title = QStringLiteral("Song %1").arg(i);
        e.artists = {QStringLiteral("Nova")};
        e.durationMs = 1000;
        list.entries.append(e);
    }
    return list;
}

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

} // namespace

class TestImportListsKept : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    QString m_data;
    QString m_root;
    QString m_cache;

    void makeTrack(const QString &relative)
    {
        QFile f(m_root + u'/' + relative);
        QVERIFY(QDir().mkpath(QFileInfo(f).absolutePath()));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("x");
    }

    void makeCache()
    {
        lib::LibraryCache cache;
        QVERIFY(cache.openWriter(m_cache, m_root));
        lib::UpdateHooks hooks;
        hooks.read = [](const QString &path) {
            lib::TrackInfo info;
            info.status = lib::ReadStatus::Ok;
            info.title = QFileInfo(path).completeBaseName();
            info.artist = QStringLiteral("Nova");
            info.durationMs = 1000;
            return info;
        };
        cache.update(lib::walkLibrary(m_root), hooks);
    }

private slots:
    void init()
    {
        QVERIFY(m_dir.isValid());
        QDir(m_dir.path()).removeRecursively();
        m_data = m_dir.filePath(QStringLiteral("data"));
        m_root = m_dir.filePath(QStringLiteral("root"));
        m_cache = m_data + QLatin1String("/cache.db");
        QVERIFY(QDir().mkpath(m_data));
        QVERIFY(QDir().mkpath(m_root + QLatin1String("/Music")));
    }

    void addRenameDelete()
    {
        FindStore store(m_data);
        QStringList lines;
        connect(&store, &FindStore::logLine, this,
                [&lines](tacetos::journal::Level, const QString &t) { lines << t; });
        const QStringList ids = store.add({parsed("Summer", 3), parsed("Winter", 1)});
        QCOMPARE(ids.size(), 2);
        QCOMPARE(ids.first().size(), 16);
        QVERIFY(
            QFile::exists(findFolderPath(m_data) + u'/' + ids.first() + QLatin1String(".json")));
        QCOMPARE(lines.first(), QStringLiteral("find list added: 3 entries, exportify"));
        for (const QString &line : lines)
            QVERIFY(!line.contains(QLatin1String("Summer")));

        FindStore again(m_data);
        again.read();
        QCOMPARE(again.lists().size(), 2);
        QCOMPARE(again.list(ids.first())->name, QStringLiteral("Summer"));
        QCOMPARE(again.list(ids.first())->entries.size(), 3);
        QCOMPARE(again.list(ids.first())->source, QStringLiteral("Summer.csv"));

        QVERIFY(again.rename(ids.first(), QStringLiteral("  Hot  ")));
        QVERIFY(!again.rename(ids.first(), QStringLiteral("  ")));
        QCOMPARE(again.list(ids.first())->name, QStringLiteral("Hot"));
        FindStore third(m_data);
        third.read();
        QCOMPARE(third.list(ids.first())->name, QStringLiteral("Hot"));

        QVERIFY(third.remove(ids.first()));
        QVERIFY(
            !QFile::exists(findFolderPath(m_data) + u'/' + ids.first() + QLatin1String(".json")));
        QCOMPARE(third.lists().size(), 1);
    }

    void sameListTwice()
    {
        FindStore store(m_data);
        const ParsedList list = parsed("Summer", 2);
        QVERIFY(!store.hasSame(list));
        store.add({list});
        QVERIFY(store.hasSame(list));
        QVERIFY(!store.hasSame(parsed("Summer", 3)));
        QVERIFY(!store.hasSame(parsed("Other", 2)));
        QCOMPARE(store.add({list}).size(), 1); // asked by the screen, then added again
        QCOMPARE(store.lists().size(), 2);
    }

    void choices()
    {
        FindStore store(m_data);
        const QString id = store.add({parsed("L", 2)}).first();
        QVERIFY(store.choose(id, 1, QStringLiteral("Music/a.mp3")));
        QVERIFY(store.notThis(id, 0, QStringLiteral("Music/b.mp3")));
        QVERIFY(!store.choose(id, 5, QStringLiteral("Music/a.mp3")));
        FindStore again(m_data);
        again.read();
        QCOMPARE(again.list(id)->entries[1].chosen, QStringLiteral("Music/a.mp3"));
        QCOMPARE(again.list(id)->entries[0].notThis, QStringList{QStringLiteral("Music/b.mp3")});
        QVERIFY(again.undoChoice(id, 1));
        QVERIFY(again.list(id)->entries[1].chosen.isEmpty());
        QVERIFY(again.notThis(id, 1, QStringLiteral("Music/c.mp3")));
        QVERIFY(again.choose(id, 1, QStringLiteral("Music/c.mp3")));
        QVERIFY(again.list(id)->entries[1].notThis.isEmpty());
    }

    void unreadableFileIsKeptAsIs()
    {
        QVERIFY(QDir().mkpath(findFolderPath(m_data)));
        const QString file = findFolderPath(m_data) + QLatin1String("/0123456789abcdef.json");
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{ not json");
        f.close();
        FindStore store(m_data);
        QStringList lines;
        connect(&store, &FindStore::logLine, this,
                [&lines](tacetos::journal::Level, const QString &t) { lines << t; });
        store.read();
        QCOMPARE(store.lists().size(), 1);
        QVERIFY(!store.lists().first().readable);
        QVERIFY(lines.first().startsWith(QLatin1String("find list cannot be read")));
        QVERIFY(!store.rename(QStringLiteral("0123456789abcdef"), QStringLiteral("x")));
        QCOMPARE(readAll(file), QByteArray("{ not json"));
        QVERIFY(store.remove(QStringLiteral("0123456789abcdef")));
    }

    void statesWorkedOutAgainAfterAScan()
    {
        FindStore store(m_data);
        ListEntry e;
        e.title = QStringLiteral("late");
        e.artists = {QStringLiteral("Nova")};
        ParsedList list;
        list.name = QStringLiteral("L");
        list.entries = {e};
        store.add({list});
        makeTrack(QStringLiteral("Music/early.mp3"));
        makeCache();

        FindJob job;
        FindRequest request{m_cache, m_root, store.lists()};
        QSignalSpy spy(&job, &FindJob::findFinished);
        job.start(request);
        QVERIFY(spy.wait(5000));
        auto report = spy.takeFirst().at(0).value<FindReport>();
        QCOMPARE(report.missing, 1);

        makeTrack(QStringLiteral("Music/late.mp3")); // imported later
        makeCache();
        job.start(request);
        QVERIFY(spy.wait(5000));
        report = spy.takeFirst().at(0).value<FindReport>();
        QCOMPARE(report.found, 1);
        QCOMPARE(report.results.value(store.lists().first().id).first().path,
                 QStringLiteral("Music/late.mp3"));
    }

    void restartKeepsTheLastRequest()
    {
        FindStore store(m_data);
        store.add({parsed("L", 5)});
        makeTrack(QStringLiteral("Music/a.mp3"));
        makeCache();
        FindJob job;
        QSignalSpy spy(&job, &FindJob::findFinished);
        FindRequest first{m_cache, m_root, store.lists()};
        FindRequest second = first;
        second.lists.clear();
        job.start(first);
        job.start(second); // restarts: only the last one reports
        QVERIFY(spy.wait(5000));
        QTest::qWait(100);
        QCOMPARE(spy.size(), 1);
        QVERIFY(spy.first().at(0).value<FindReport>().results.isEmpty());
        QVERIFY(!job.running());
    }

    void playlistMadeUpdatedAndMadeAgain()
    {

        makeTrack(QStringLiteral("Music/a.mp3"));
        makeTrack(QStringLiteral("Music/b.mp3"));
        tacetos::playlists::PlaylistStore pstore(m_root);
        pstore.read();
        FindPlaylist maker(&pstore, m_root);
        QStringList lines;
        connect(&maker, &FindPlaylist::logLine, this,
                [&lines](tacetos::journal::Level, const QString &t) { lines << t; });

        FindPlaylistResult r =
            maker.make(QStringLiteral("Hot: Mix"), {QStringLiteral("Music/a.mp3")});
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.path, QStringLiteral("Playlists/Hot_ Mix.m3u8"));
        QCOMPARE(r.tracks, 1);
        QCOMPARE(r.sha256, playlistHash(m_root, r.path));
        QCOMPARE(lines, QStringList{QStringLiteral("find playlist written: 1 tracks")});
        QVERIFY(readAll(m_root + u'/' + r.path).contains("Music/a.mp3"));

        // the name taken
        const FindPlaylistResult second = maker.make(QStringLiteral("Hot: Mix"), {});
        QVERIFY(second.ok);
        QCOMPARE(second.path, QStringLiteral("Playlists/Hot_ Mix (2).m3u8"));

        // update: unchanged file
        const FindPlaylistResult up =
            maker.update(QStringLiteral("Hot: Mix"), r.path, r.sha256,
                         {QStringLiteral("Music/a.mp3"), QStringLiteral("Music/b.mp3")});
        QVERIFY2(up.ok, qPrintable(up.error));
        const QByteArray bytes = readAll(m_root + u'/' + up.path);
        QVERIFY(bytes.indexOf("Music/a.mp3") < bytes.indexOf("Music/b.mp3"));
        QVERIFY(bytes.contains("Music/b.mp3"));

        // changed by the user: the question
        QFile f(m_root + u'/' + up.path);
        QVERIFY(f.open(QIODevice::Append));
        f.write("# mine\n");
        f.close();
        const FindPlaylistResult ask = maker.update(QStringLiteral("Hot: Mix"), up.path, up.sha256,
                                                    {QStringLiteral("Music/b.mp3")});
        QVERIFY(!ask.ok);
        QVERIFY(ask.needsQuestion);
        QVERIFY(readAll(m_root + u'/' + up.path).contains("# mine"));
        const FindPlaylistResult replaced = maker.update(
            QStringLiteral("Hot: Mix"), up.path, up.sha256, {QStringLiteral("Music/b.mp3")}, true);
        QVERIFY2(replaced.ok, qPrintable(replaced.error));
        QVERIFY(!readAll(m_root + u'/' + up.path).contains("# mine"));
        QVERIFY(!readAll(m_root + u'/' + up.path).contains("Music/a.mp3"));

        // gone: made again with the same name
        QVERIFY(QFile::remove(m_root + u'/' + up.path));
        pstore.read();
        const FindPlaylistResult again = maker.update(QStringLiteral("Hot: Mix"), up.path,
                                                      up.sha256, {QStringLiteral("Music/a.mp3")});
        QVERIFY2(again.ok, qPrintable(again.error));
        QCOMPARE(again.path, up.path);
    }

    void foundPathsKeepTheOrder()
    {
        QList<FindResult> results(3);
        results[0].state = FindState::Found;
        results[0].path = QStringLiteral("b");
        results[1].state = FindState::Missing;
        results[2].state = FindState::Found;
        results[2].path = QStringLiteral("a");
        QCOMPARE(foundPaths(results), (QStringList{"b", "a"}));
    }
};

QTEST_GUILESS_MAIN(TestImportListsKept)
#include "tst_import_listskept.moc"
