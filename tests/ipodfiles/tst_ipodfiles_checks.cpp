// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "fakevolume.h"

#include <QtTest>
#include <entries.h>
#include <fatnames.h>
#include <models.h>
#include <syncconstants.h>
#ifdef Q_OS_LINUX
#include <filesystem>
#endif

using namespace tacetos;
using namespace tacetos::ipodfiles;
using fake::op;
using Kind = OperationKind;

class TestIpodFilesChecks : public QObject
{
    Q_OBJECT

private slots:
    void names_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("message");
        const QString end = QStringLiteral("A name on the iPod cannot end with a space or a dot.");
        const QString empty = QStringLiteral("The name is empty.");
        const QString windows = QStringLiteral("Windows cannot open a file with this name.");
        const auto row = [](const char *tag, const QString &name, const QString &message) {
            QTest::newRow(tag) << name << message;
        };
        row("fine", "Song.mp3", {});
        row("empty", "", empty);
        row("dot", ".", empty);
        row("dots", "..", empty);
        row("characters", "a:b?c:", "A name on the iPod cannot hold : ?.");
        row("control", QStringLiteral("a\x01"),
            QStringLiteral("A name on the iPod cannot hold \x01."));
        row("space", "a ", end);
        row("final dot", "a.", end);
        row("255", QString(255, u'a'), {});
        row("256", QString(256, u'a'), "This name is too long for the iPod.");
        row("con", "CON", windows);
        row("con.txt", "con.txt", windows);
        row("lpt9", "Lpt9.mp3", windows);
        row("console", "CONSOLE", {});
        row("com10", "COM10", {});
    }

    void names()
    {
        QFETCH(QString, name);
        QFETCH(QString, message);
        QCOMPARE(nameProblemText(name), message);
        // The sync keeps its rule: reserved names go.
        if (sync::reservedName(name))
            QCOMPARE(sync::fatNameProblem(name), sync::NameProblem::None);
    }

    void entries()
    {
        device::Model other;
        other.firmwareFolder = QStringLiteral(".otherfolder");
        const QStringList folders = device::firmwareFolders({other});
        for (const QString &folder : folders) {
            QCOMPARE(classify(folder.toUpper(), folders), EntryKind::Firmware);
            QCOMPARE(classify(folder + "/a", folders), EntryKind::Firmware);
            QCOMPARE(classify("Notes/" + folder, folders), EntryKind::Normal);
        }
        QCOMPARE(classify("IPOD_CONTROL", folders), EntryKind::Protected);
        QCOMPARE(classify("iPod_Control/Music/x", folders), EntryKind::Protected);
        QCOMPARE(classify("system volume information", folders), EntryKind::Protected);
        for (const char *area : {"Music", "podcasts", "Audiobooks", "Playlists"}) {
            QCOMPARE(classify(area, folders), EntryKind::AreaFolder);
            QCOMPARE(classify(QString(area) + "/x", folders), EntryKind::Normal);
        }
        QCOMPARE(mirroredArea("music/a"), QStringLiteral("Music"));
        QCOMPARE(mirroredArea("Playlists/a"), QString());
        fake::Volume v;
        fake::write(v.at(".hidden"));
        QVERIFY(isHidden(QFileInfo(v.at(".hidden"))));
        QVERIFY(!isHidden(QFileInfo(v.at("Music"))));
    }

    void refusals_data()
    {
        QTest::addColumn<int>("kind");
        QTest::addColumn<QStringList>("paths");
        QTest::addColumn<QString>("target");
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("refusal");
        const auto row = [](const char *tag, Kind kind, const QStringList &paths,
                            const QString &target, const QString &name, const char *refusal) {
            QTest::newRow(tag) << int(kind) << paths << target << name << QString(refusal);
        };
        const QString fw = fake::kFirmware.toUpper();
        row("new firmware", Kind::NewFolder, {}, "", fw, "firmware-name");
        row("rename firmware", Kind::Rename, {"Notes"}, "", fw, "firmware-name");
        row("delete firmware", Kind::Delete, {fake::kFirmware}, "", "", "firmware-name");
        row("new in apple", Kind::NewFolder, {}, "iPod_Control", "a", "protected");
        row("delete area", Kind::Delete, {"Music"}, "", "", "protected");
        row("move apple", Kind::Move, {"iPod_Control/Music"}, "Notes", "", "protected");
        row("move to apple", Kind::Move, {"Notes"}, "iPod_Control", "", "protected");
        row("bad name", Kind::NewFolder, {}, "", "a?", "bad-name");
        row("new exists", Kind::NewFolder, {}, "", "NOTES", "exists");
        row("rename exists", Kind::Rename, {"Notes"}, "", "music", "exists");
        row("move exists", Kind::Move, {"Notes/readme.txt"}, "Podcasts", "", "exists");
        row("into itself", Kind::Move, {"Music/Zorglub"}, "Music/Zorglub/Quux", "", "into-itself");
        row("gone", Kind::Delete, {"Notes/nothing"}, "", "", "gone");
    }

    void refusals()
    {
        QFETCH(int, kind);
        QFETCH(QStringList, paths);
        QFETCH(QString, target);
        QFETCH(QString, name);
        QFETCH(QString, refusal);
        fake::Volume v;
        fake::write(v.at("Podcasts/README.TXT"));
        const QStringList before = fake::listing(v.ipod.path());
        const OperationCheck check =
            checkOperation(op(Kind(kind), paths, target, name), v.volume());
        QCOMPARE(refusalName(check.refusal), refusal);
        QVERIFY(!check.message.isEmpty());
        QVERIFY(check.moves.isEmpty() && check.removeFiles.isEmpty());
        QCOMPARE(fake::listing(v.ipod.path()), before);
    }

    void busyAndSync()
    {
        fake::Volume v;
        FilesVolume volume = v.volume();
        volume.busy = true;
        QCOMPARE(checkOperation(op(Kind::Delete, {"Notes"}), volume).refusal, Refusal::Busy);
        volume.syncRunning = true;
        QCOMPARE(checkOperation(op(Kind::Delete, {"Notes"}), volume).refusal, Refusal::SyncRunning);
    }

    void counts()
    {
        fake::Volume v;
        const OperationCheck del =
            checkOperation(op(Kind::Delete, {"Music/Zorglub", "Music/Zorglub/Quux"}), v.volume());
        QCOMPARE(del.entries, 1);
        QCOMPARE(del.files, 2);
        QCOMPARE(del.folders, 2);
        QCOMPARE(del.bytes, 9);
        QCOMPARE(del.removeFolders.first(), QStringLiteral("Music/Zorglub/Quux"));
        // A move onto the folder the entry is in does nothing.
        const OperationCheck same = checkOperation(op(Kind::Move, {"Notes"}), v.volume());
        QVERIFY(same.ok() && same.moves.isEmpty());
        // A source of this iPod is a move; one of a firmware folder is refused.
        const OperationCheck inside =
            checkOperation(op(Kind::CopyIn, {v.at("Notes/readme.txt")}, "Podcasts"), v.volume());
        QVERIFY(inside.ok() && inside.plan.copies.isEmpty());
        QCOMPARE(inside.moves.size(), 1);
        const OperationCheck firmware = checkOperation(
            op(Kind::CopyIn, {v.at(fake::kFirmware + "/config.cfg")}, "Notes"), v.volume());
        QCOMPARE(firmware.refusal, Refusal::FirmwareName);
        const OperationCheck itself =
            checkOperation(op(Kind::CopyIn, {v.ipod.path()}, "Notes"), v.volume());
        QCOMPARE(itself.refusal, Refusal::IntoItself);
    }

    void copyLeftOutAndSkipped()
    {
        fake::Volume v;
        for (const char *name : {"Album/ok.mp3", "Album/.hidden", "Album/Thumbs.db",
                                 "Album/DESKTOP.INI", "Album/CON.mp3", "Album/clash"})
            fake::write(v.pc(name));
        QDir().mkpath(v.at("Notes/Album/clash"));
        int skipped = 2;
#ifdef Q_OS_LINUX
        std::filesystem::create_symlink("ok.mp3", v.pc("Album/link").toStdString());
        QFile big(v.pc("Album/big.mp3"));
        QVERIFY(big.open(QIODevice::WriteOnly) && big.resize(sync::kFat32FileMax));
        skipped = 4;
        fake::write(v.pc("Album/locked.mp3"));
        QFile::setPermissions(v.pc("Album/locked.mp3"), {});
        if (!QFileInfo(v.pc("Album/locked.mp3")).isReadable())
            skipped = 5; // not for root
        else
            QFile::remove(v.pc("Album/locked.mp3"));
#endif
        const OperationCheck check =
            checkOperation(op(Kind::CopyIn, {v.pc("Album")}, "Notes"), v.volume());
        QVERIFY(check.ok());
        QCOMPARE(check.skipped.size(), skipped);
        QCOMPARE(check.plan.copies.size(), 1);
        QCOMPARE(check.plan.copies.first().path, QStringLiteral("Notes/Album/ok.mp3"));
        QVERIFY(check.plan.folders.isEmpty()); // merged

        const OperationCheck nothing =
            checkOperation(op(Kind::CopyIn, {v.pc("Album/CON.mp3")}, "Notes"), v.volume());
        QCOMPARE(nothing.refusal, Refusal::Nothing);
    }

    void alreadyThereAndSpace()
    {
        fake::Volume v;
        fake::write(v.pc("README.txt"), "newer");
        FilesOperation copy = op(Kind::CopyIn, {v.pc("README.txt")}, "Notes");
        const OperationCheck skip = checkOperation(copy, v.volume());
        QCOMPARE(skip.existing, 1);
        QVERIFY(skip.plan.copies.isEmpty() && skip.plan.replaces.isEmpty());
        copy.replace = true;
        const OperationCheck replace = checkOperation(copy, v.volume());
        QCOMPARE(replace.plan.replaces.size(), 1);
        QCOMPARE(replace.plan.replaces.first().oldPath, QStringLiteral("Notes/readme.txt"));

        FilesVolume volume = v.volume();
        volume.freeBytes = 0;
        const OperationCheck full = checkOperation(copy, volume);
        QCOMPARE(full.refusal, Refusal::NoSpace);
        volume.freeBytes = full.missing;
        QVERIFY(checkOperation(copy, volume).ok());
        volume.freeBytes -= volume.clusterSize;
        QCOMPARE(checkOperation(copy, volume).refusal, Refusal::NoSpace);
    }
};

QTEST_GUILESS_MAIN(TestIpodFilesChecks)
#include "tst_ipodfiles_checks.moc"
