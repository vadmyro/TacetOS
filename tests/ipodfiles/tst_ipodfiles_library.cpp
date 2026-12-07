// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "../../src/ipodfiles/worker.h"
#include "../../src/library/worker.h"
#include "fakevolume.h"

#include <QSignalSpy>
#include <QtTest>
#include <libraryside.h>
#include <plan.h>

using namespace tacetos;
using namespace tacetos::ipodfiles;
using fake::op;
using Kind = OperationKind;
using ChangeKind = library::LibraryFileChange::Kind;

namespace {

const QDateTime kTime = QDateTime::fromSecsSinceEpoch(1735787046);

void put(const QString &path, const QByteArray &data)
{
    fake::write(path, data);
    QFile file(path);
    if (!file.open(QIODevice::ReadWrite) ||
        !file.setFileTime(kTime, QFileDevice::FileModificationTime))
        qFatal("cannot set a time");
}

// A fake iPod and a fake library with the same music.
struct Pair
{
    fake::Volume v;
    QTemporaryDir lib;
    QTemporaryDir data;
    QStringList lines; // of the journal

    Pair()
    {
        for (const char *name : {"one.mp3", "two.mp3"}) {
            const QString path = QStringLiteral("Music/Zorglub/Quux/") + QLatin1String(name);
            QFile::remove(v.at(path));
            both(path, name);
        }
    }

    QString at(const QString &path) const { return lib.filePath(path); }
    void both(const QString &path, const QByteArray &bytes)
    {
        put(at(path), bytes);
        put(v.at(path), bytes);
    }

    LibrarySideInput input() const
    {
        LibrarySideInput in;
        in.mountPoint = v.ipod.path();
        in.listing = sync::listLibrary(lib.path());
        in.settings = library::LibrarySettings::load(lib.path());
        in.table = library::ArtistTable::load(lib.path());
        return in;
    }

    LibrarySide plan(const FilesOperation &operation, const LibrarySideInput &in) const
    {
        const OperationCheck check = checkOperation(operation, v.volume());
        if (!check.ok())
            qFatal("refused on the iPod");
        return planLibrarySide(operation, check, in);
    }
    LibrarySide plan(const FilesOperation &operation) const { return plan(operation, input()); }

    library::FileChangeReport job(const library::LibraryFileChange &change,
                                  const library::FileChangeHooks &hooks = {},
                                  bool syncRunning = false)
    {
        library::WorkerOptions options;
        options.root = lib.path();
        options.cacheFile = data.filePath(QStringLiteral("cache.sqlite"));
        options.read = [](const QString &path) {
            library::TrackInfo info;
            info.status = library::ReadStatus::Ok;
            info.artist = QStringLiteral("Quux");
            info.album = QStringLiteral("Alb");
            info.title = QFileInfo(path).completeBaseName();
            return info;
        };
        library::LibraryWorker worker(options);
        QSignalSpy finished(&worker, &library::LibraryWorker::fileChangeFinished);
        QSignalSpy scanned(&worker, &library::LibraryWorker::scanFinished);
        QSignalSpy logged(&worker, &library::LibraryWorker::logLine);
        worker.setSyncRunning(syncRunning);
        worker.requestFileChange(change, hooks);
        worker.start();
        if (!scanned.wait(20000) || finished.size() != 1)
            qFatal("the job did not end");
        for (const QList<QVariant> &line : logged)
            lines << line.at(1).toString();
        return finished.at(0).at(0).value<library::FileChangeReport>();
    }

    // The library first, then the iPod only when it did all (section 7.6).
    void both(const FilesOperation &operation)
    {
        const OperationCheck check = checkOperation(operation, v.volume());
        const LibrarySide side = planLibrarySide(operation, check, input());
        QCOMPARE(side.refusal, QString());
        QVERIFY(side.offered());
        QVERIFY(job(side.change).done());
        FilesRequest request;
        request.mountPoint = v.ipod.path();
        request.check = check;
        FilesWorker worker;
        QVERIFY(worker.start(request));
        worker.wait();
    }

    // The next sync has nothing to do: the change is not undone.
    void same() const
    {
        const sync::SyncPlan plan =
            sync::planSync(sync::listLibrary(lib.path()), sync::listIpod(v.ipod.path()), true);
        QCOMPARE(plan.copies.size(), 0);
        QCOMPARE(plan.replaces.size(), 0);
        QCOMPARE(plan.removals.size(), 0);
    }
};

} // namespace

class TestIpodFilesLibrary : public QObject
{
    Q_OBJECT

private slots:
    // A folder and a file inside it, both selected: the folder alone is changed.
    void selectionInsideSelection()
    {
        for (const Kind kind : {Kind::Move, Kind::Delete}) {
            Pair p;
            QDir().mkpath(p.at("Music/Dest"));
            QDir().mkpath(p.v.at("Music/Dest"));
            const FilesOperation operation =
                fake::op(kind, {"Music/Zorglub/Quux", "Music/Zorglub/Quux/one.mp3"},
                         kind == Kind::Move ? "Music/Dest" : "");
            const LibrarySide side = p.plan(operation);
            QCOMPARE(side.counterparts, 1);
            QCOMPARE(side.change.steps.size(), 1);
            QCOMPARE(side.change.steps.first().source, QStringLiteral("Music/Zorglub/Quux"));
        }
    }

    void counterparts()
    {
        Pair p;
        put(p.at("Music/Zorglub/Quux/Song.flac"), "flac");
        put(p.at("Music/Zorglub/Quux/Dup.flac"), "a");
        put(p.at("Music/Zorglub/Quux/Dup.ogg"), "b");
        const sync::SyncListing listing = sync::listLibrary(p.lib.path());
        QCOMPARE(counterpart("music/zorglub/quux/ONE.mp3", listing),
                 QString("Music/Zorglub/Quux/one.mp3"));
        QCOMPARE(counterpart("Music/Zorglub/Quux/Song.mp3", listing),
                 QString("Music/Zorglub/Quux/Song.flac"));
        QCOMPARE(counterpart("Music/Zorglub/Quux/Dup.mp3", listing), QString());
        QCOMPARE(counterpart("Music/Zorglub/Quux/ipodonly.mp3", listing), QString());
    }

    void whenOffered()
    {
        Pair p;
        const FilesOperation remove = op(Kind::Delete, {"Music/Zorglub/Quux/one.mp3"});
        LibrarySideInput in = p.input();
        QVERIFY(p.plan(remove, in).offered());
        in.syncOffered = false; // Apple's firmware
        QVERIFY(!p.plan(remove, in).asks);
        in.syncOffered = true;
        in.state = library::LibraryState::NotSet;
        QVERIFY(!p.plan(remove, in).asks);
        in.state = library::LibraryState::Unavailable;
        const LibrarySide away = p.plan(remove, in);
        QVERIFY(away.asks && away.unavailable && !away.offered());
        QVERIFY(!p.plan(op(Kind::Delete, {"Notes/readme.txt"})).asks);
        const LibrarySide out = p.plan(op(Kind::Move, {"Music/Zorglub/Quux/one.mp3"}, "Notes"));
        QVERIFY(out.asks && out.leavesAreas && !out.offered());
    }

    void rowsOfTheTable()
    {
        Pair p;
        p.both(op(Kind::NewFolder, {}, "Music/Zorglub", "Fresh"));
        QVERIFY(QFileInfo(p.at("Music/Zorglub/Fresh")).isDir());
        p.both(op(Kind::Rename, {"Music/Zorglub/Quux/one.mp3"}, {}, "ONE.mp3"));
        p.both(op(Kind::Rename, {"Music/Zorglub/Quux/two.mp3"}, {}, "deux.mp3"));
        p.both(op(Kind::Move, {"Music/Zorglub/Quux/deux.mp3"}, "Music/Zorglub/Fresh"));
        QVERIFY(QFileInfo::exists(p.at("Music/Zorglub/Fresh/deux.mp3")));
        // From elsewhere into an area: copied from the iPod.
        put(p.v.at("Notes/in.mp3"), "in");
        p.both(op(Kind::Move, {"Notes/in.mp3"}, "Podcasts"));
        QVERIFY(QFileInfo::exists(p.at("Podcasts/in.mp3")));
        // From the computer: at the same path, not in the inbox.
        put(p.v.pc("Album/new.mp3"), "new");
        p.both(op(Kind::CopyIn, {p.v.pc("Album")}, "Music/Zorglub"));
        QVERIFY(QFileInfo::exists(p.at("Music/Zorglub/Album/new.mp3")));
        QVERIFY(!QFileInfo::exists(p.at("To Add/new.mp3")));
        p.same();
        QVERIFY(p.lines.contains("ipod change: copy-in, 1 entries, 0 failed"));
        for (const QString &line : std::as_const(p.lines))
            QVERIFY2(!line.contains("Quux") && !line.contains("deux"), qPrintable(line));
    }

    void convertedFile()
    {
        Pair p;
        put(p.at("Music/Zorglub/Song.flac"), "flac");
        put(p.v.at("Music/Zorglub/Song.mp3"), "mp3");
        const LibrarySide renamed =
            p.plan(op(Kind::Rename, {"Music/Zorglub/Song.mp3"}, {}, "Tune.mp3"));
        QCOMPARE(renamed.change.steps.value(0).target, QString("Music/Zorglub/Tune.flac"));
        const LibrarySide bad =
            p.plan(op(Kind::Rename, {"Music/Zorglub/Song.mp3"}, {}, "Tune.ogg"));
        QCOMPARE(bad.refusal, QString("convert-name"));
        QVERIFY(!bad.offered());
        QCOMPARE(librarySideLogText(bad), QString("library side refused: convert-name"));
        QCOMPARE(librarySideLogText(renamed), QString("library side: rename, 1 counterparts"));
    }

    void deleteToTheTrash()
    {
        Pair p;
        QTemporaryDir trash;
        library::FileChangeHooks hooks;
        hooks.trash = [&trash](const QString &path) {
            return QDir().rename(path, trash.filePath(QFileInfo(path).fileName()));
        };
        const LibrarySide side = p.plan(op(Kind::Delete, {"Music/Zorglub/Quux"}));
        QCOMPARE(side.counterparts, 1);
        QVERIFY(p.job(side.change, hooks).done());
        QVERIFY(!QFileInfo::exists(p.at("Music/Zorglub/Quux")));
        QVERIFY(QFileInfo::exists(trash.filePath("Quux/one.mp3")));
    }

    void refusalsWriteNothing()
    {
        Pair p;
        put(p.at("Music/Zorglub/Quux/taken.mp3"), "t");
        const FilesOperation rename =
            op(Kind::Rename, {"Music/Zorglub/Quux/one.mp3"}, {}, "Taken.mp3");
        QCOMPARE(p.plan(rename).refusal, QString("exists"));

        library::LibraryFileChange change =
            p.plan(op(Kind::Rename, {"Music/Zorglub/Quux/one.mp3"}, {}, "new.mp3")).change;
        const QStringList before = fake::listing(p.lib.path());
        QCOMPARE(p.job(change, {}, true).refusal, QString("sync-running"));
        QCOMPARE(fake::listing(p.lib.path()), before);
        put(p.at("Music/Zorglub/Quux/New.mp3"), "n");
        QCOMPARE(p.job(change).refusal, QString("exists"));
        QFile::remove(p.at("Music/Zorglub/Quux/New.mp3"));
        QFile::remove(p.at("Music/Zorglub/Quux/one.mp3"));
        QCOMPARE(p.job(change).refusal, QString("gone"));

        change = {};
        change.kind = ChangeKind::Artist;
        change.artistsStamp = library::FileStamp{true, 1, 1};
        QCOMPARE(p.job(change).refusal, QString("artist-table-changed"));
        put(p.at("Library.json"), "{ broken");
        QCOMPARE(p.job(change).refusal, QString("broken-settings"));
    }

    void failureInTheMiddle()
    {
        Pair p;
        const LibrarySide side = p.plan(op(
            Kind::Move, {"Music/Zorglub/Quux/one.mp3", "Music/Zorglub/Quux/two.mp3"}, "Podcasts"));
        int steps = 0;
        library::FileChangeHooks hooks;
        hooks.step = [&steps](const QString &) { return ++steps < 2; };
        const library::FileChangeReport report = p.job(side.change, hooks);
        QCOMPARE(report.stopped, QString("rename"));
        QVERIFY(!report.done()); // so nothing is done on the iPod
        QVERIFY(QFileInfo::exists(p.at("Podcasts/one.mp3")));
        QVERIFY(QFileInfo::exists(p.at("Music/Zorglub/Quux/two.mp3")));
    }

    void artistMove()
    {
        Pair p;
        const library::LibrarySettings settings =
            library::LibrarySettings::load(p.lib.path()).settings;
        const QString language = settings.languages.at(0);
        const QString from = "Music/" + settings.genres.at(0) + '/' + language;
        const QString to = "Music/" + settings.genres.at(1) + '/' + language;
        const QString track = from + "/Quux/Alb/a.mp3";
        p.both(track, "a");
        QDir().mkpath(p.v.at(to));
        const QByteArray old = (settings.genres.at(0) + '/' + language).toUtf8();
        const QByteArray now = (settings.genres.at(1) + '/' + language).toUtf8();
        put(p.at("Artists.tsv"), "# kept\r\nQuux\t" + old + "\tmore\r\n");

        const FilesOperation move = op(Kind::Move, {from + "/Quux"}, to);
        LibrarySideInput in = p.input();
        library::CachedTrack cached;
        cached.path = track;
        cached.info.artist = "Quux";
        in.tracks = {cached};
        const LibrarySide side = p.plan(move, in);
        QVERIFY(side.change.kind == ChangeKind::Artist);

        // A track that gives no line: the folder is only moved.
        library::CachedTrack other = cached;
        other.path = from + "/Quux/Alb/b.mp3";
        other.info.artist = "Nobody";
        in.tracks << other;
        const LibrarySide plain = p.plan(move, in);
        QVERIFY(plain.change.kind == ChangeKind::Files);
        QVERIFY(plain.tableNotChanged);

        QVERIFY(p.job(side.change).done());
        QFile table(p.at("Artists.tsv"));
        QVERIFY(table.open(QIODevice::ReadOnly));
        QCOMPARE(table.readAll(), "# kept\r\nQuux\t" + now + "\tmore\r\n");
        QVERIFY(!QFileInfo::exists(p.at(track)));
        QCOMPARE(QDir(p.at(to)).entryList(QDir::Dirs | QDir::NoDotAndDotDot), QStringList{"Quux"});
    }
};

QTEST_GUILESS_MAIN(TestIpodFilesLibrary)
#include "tst_ipodfiles_library.moc"
