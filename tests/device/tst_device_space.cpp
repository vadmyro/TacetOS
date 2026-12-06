// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// The space of a volume by type (docs/specs/home-screen.md section 4.3 and 11.2), on a folder
// made by the test.

#include "constants.h"
#include "spaceusage.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>
#include <atomic>

#ifndef Q_OS_WIN
#include <unistd.h>
#endif

using namespace tacetos::device;

namespace {

void put(const QString &root, const QString &path, int size)
{
    const QString full = root + QLatin1Char('/') + path;
    QDir().mkpath(QFileInfo(full).absolutePath());
    QFile file(full);
    QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(full));
    file.write(QByteArray(size, 'x'));
}

const QStringList kFirmware = {QString(tacetos::device::kFirmwareFolder)};

} // namespace

class TestDeviceSpace : public QObject
{
    Q_OBJECT

private slots:
    void byType();
    void folderNamesIgnoreCase();
    void extensionsIgnoreCase();
    void unreadableFolder();
    void symlinkNotFollowed();
    void emptyVolume();
    void cancelledWalkGivesNothing();
    void combine_data();
    void combine();
};

void TestDeviceSpace::byType()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString r = dir.path();
    put(r, QStringLiteral("Music/a.mp3"), 1000);
    put(r, QStringLiteral("Music/Album/cover.jpg"), 200); // a cover in an album is music
    put(r, QStringLiteral("Podcasts/p.mp3"), 300);
    put(r, QStringLiteral("Audiobooks/b.m4b"), 400);
    put(r, QStringLiteral("Playlists/l.m3u8"), 50);
    put(r, QStringLiteral("pic.png"), 10);
    put(r, QStringLiteral("Folder/x.png"), 20);
    put(r, QStringLiteral("Folder/y.gif"), 30);
    put(r, kFirmware.first() + QStringLiteral("/img.jpg"), 5000); // the firmware folder is other
    put(r, QStringLiteral("iPod_Control/Music/F00/a.jpg"), 7000);
    put(r, QStringLiteral("notes.txt"), 999);

    const auto walked = walkVolume(r, kFirmware);
    QVERIFY(walked);
    QCOMPARE(walked->music, 1950);
    QCOMPARE(walked->photos, 60);

    // Other is the rest of the used space, and the four parts add up to the capacity.
    const auto usage = computeSpace(r, 100000, 60000, kFirmware);
    QVERIFY(usage);
    QCOMPARE(usage->music, 1950);
    QCOMPARE(usage->photos, 60);
    QCOMPARE(usage->free, 60000);
    QCOMPARE(usage->other, 40000 - 1950 - 60);
    QCOMPARE(usage->music + usage->photos + usage->other + usage->free, usage->total);
}

void TestDeviceSpace::folderNamesIgnoreCase()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString r = dir.path();
    put(r, QStringLiteral("music/x.mp3"), 100);
    put(r, QStringLiteral("PODCASTS/y.mp3"), 200);
    put(r, QStringLiteral("IPOD_CONTROL/z.jpg"), 400);
    put(r, kFirmware.first().toUpper() + QStringLiteral("/w.jpg"), 800);
    const auto walked = walkVolume(r, kFirmware);
    QVERIFY(walked);
    QCOMPARE(walked->music, 300);
    QCOMPARE(walked->photos, 0);
}

void TestDeviceSpace::extensionsIgnoreCase()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString r = dir.path();
    put(r, QStringLiteral("a.JPG"), 1);
    put(r, QStringLiteral("b.Jpeg"), 2);
    put(r, QStringLiteral("c.BMP"), 4);
    put(r, QStringLiteral("sub/d.GiF"), 8);
    put(r, QStringLiteral("e.tiff"), 16);
    put(r, QStringLiteral("jpg"), 32); // no extension
    const auto walked = walkVolume(r, kFirmware);
    QVERIFY(walked);
    QCOMPARE(walked->photos, 15);
}

void TestDeviceSpace::unreadableFolder()
{
#ifdef Q_OS_WIN
    QSKIP("Permissions work differently on Windows.");
#else
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString r = dir.path();
    put(r, QStringLiteral("ok.png"), 10);
    put(r, QStringLiteral("locked/hidden.png"), 20);
    QFile::setPermissions(r + QStringLiteral("/locked"), QFileDevice::Permissions());
    if (QDir(r + QStringLiteral("/locked")).entryList(QDir::Files).size() > 0) {
        QFile::setPermissions(r + QStringLiteral("/locked"),
                              QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QSKIP("The folder is readable anyway (running as root).");
    }
    const auto walked = walkVolume(r, kFirmware);
    QFile::setPermissions(r + QStringLiteral("/locked"),
                          QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QVERIFY(walked);
    QCOMPARE(walked->photos, 10);
#endif
}

void TestDeviceSpace::symlinkNotFollowed()
{
#ifdef Q_OS_WIN
    QSKIP("Symbolic links are not real links on Windows.");
#else
    QTemporaryDir dir;
    QTemporaryDir outside;
    QVERIFY(dir.isValid() && outside.isValid());
    put(outside.path(), QStringLiteral("big.png"), 5000);
    put(dir.path(), QStringLiteral("real.png"), 10);
    QCOMPARE(::symlink(qPrintable(outside.path()), qPrintable(dir.path() + "/linkdir")), 0);
    QCOMPARE(
        ::symlink(qPrintable(outside.path() + "/big.png"), qPrintable(dir.path() + "/link.png")),
        0);
    const auto walked = walkVolume(dir.path(), kFirmware);
    QVERIFY(walked);
    QCOMPARE(walked->photos, 10);
#endif
}

void TestDeviceSpace::emptyVolume()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto usage = computeSpace(dir.path(), 1000, 400, kFirmware);
    QVERIFY(usage);
    QCOMPARE(usage->music, 0);
    QCOMPARE(usage->photos, 0);
    QCOMPARE(usage->other, 600);
}

void TestDeviceSpace::cancelledWalkGivesNothing()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    put(dir.path(), QStringLiteral("a.png"), 10);
    std::atomic_bool cancel(true);
    QVERIFY(!walkVolume(dir.path(), kFirmware, &cancel));
    QVERIFY(!computeSpace(dir.path(), 1000, 400, kFirmware, &cancel));
    cancel = false;
    QVERIFY(computeSpace(dir.path(), 1000, 400, kFirmware, &cancel));
}

void TestDeviceSpace::combine_data()
{
    QTest::addColumn<qint64>("total");
    QTest::addColumn<qint64>("free");
    QTest::addColumn<qint64>("music");
    QTest::addColumn<qint64>("photos");
    QTest::addColumn<qint64>("expectedMusic");
    QTest::addColumn<qint64>("expectedPhotos");
    QTest::addColumn<qint64>("expectedOther");

    QTest::newRow("plain") << qint64(1000) << qint64(400) << qint64(300) << qint64(100)
                           << qint64(300) << qint64(100) << qint64(200);
    QTest::newRow("all used by music and photos")
        << qint64(1000) << qint64(400) << qint64(500) << qint64(100) << qint64(500) << qint64(100)
        << qint64(0);
    // Bigger than the used space: Photos is cut first, then Music.
    QTest::newRow("photos cut first") << qint64(1000) << qint64(400) << qint64(500) << qint64(300)
                                      << qint64(500) << qint64(100) << qint64(0);
    QTest::newRow("music cut too") << qint64(1000) << qint64(400) << qint64(700) << qint64(300)
                                   << qint64(600) << qint64(0) << qint64(0);
    QTest::newRow("free bigger than total") << qint64(1000) << qint64(5000) << qint64(10)
                                            << qint64(10) << qint64(0) << qint64(0) << qint64(0);
    QTest::newRow("negative free") << qint64(1000) << qint64(-5) << qint64(10) << qint64(10)
                                   << qint64(10) << qint64(10) << qint64(980);
}

void TestDeviceSpace::combine()
{
    QFETCH(qint64, total);
    QFETCH(qint64, free);
    QFETCH(qint64, music);
    QFETCH(qint64, photos);
    QFETCH(qint64, expectedMusic);
    QFETCH(qint64, expectedPhotos);
    QFETCH(qint64, expectedOther);
    const SpaceUsage usage = combineSpace(total, free, {music, photos});
    QCOMPARE(usage.music, expectedMusic);
    QCOMPARE(usage.photos, expectedPhotos);
    QCOMPARE(usage.other, expectedOther);
    QVERIFY(usage.other >= 0);
    QCOMPARE(usage.music + usage.photos + usage.other + usage.free, usage.total);
}

QTEST_GUILESS_MAIN(TestDeviceSpace)
#include "tst_device_space.moc"
