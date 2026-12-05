// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Listing" of docs/specs/sync.md section 3: what is read on each side.

#include "listing.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

using namespace tacetos::sync;

namespace {

void touch(const QString &root, const QString &relative, const QByteArray &content = "x")
{
    const QString path = QDir(root).filePath(relative);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
}

QStringList paths(const SyncListing &listing)
{
    QStringList list;
    for (const SyncEntry &entry : listing.entries)
        list.append(entry.path);
    return list;
}

} // namespace

class TestSyncListing : public QObject
{
    Q_OBJECT

private slots:
    void fourAreasAndNothingElseOfTheRoot()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        touch(root.path(), "To Add/a.mp3");
        touch(root.path(), "Artists.tsv");
        touch(root.path(), "Library.json");
        touch(root.path(), "Music/Rap/b.mp3", "abc");
        QDir(root.path()).mkpath("Music/Empty");
        const SyncListing listing = listLibrary(root.path());
        QVERIFY(listing.readable);
        QCOMPARE(paths(listing), (QStringList{"Audiobooks", "Music", "Music/Empty", "Music/Rap",
                                              "Music/Rap/b.mp3", "Playlists", "Podcasts"}));
        const SyncEntry &file = listing.entries.at(4);
        QVERIFY(!file.isFolder);
        QCOMPARE(file.size, 3);
        QCOMPARE(file.sourcePath, QDir(root.path()).filePath("Music/Rap/b.mp3"));
        QVERIFY(file.modified > 0);
        QVERIFY(listing.entries.at(2).isFolder);
    }
    void namesLeftOut()
    {
        QTemporaryDir root;
        touch(root.path(), "Music/.hidden.mp3");
        touch(root.path(), "Music/.a.mp3.tacetos-tmp");
        touch(root.path(), "Music/Thumbs.db");
        touch(root.path(), "Music/DESKTOP.INI");
        touch(root.path(), "Music/desktop.ini");
        touch(root.path(), "Music/Folder.tacetos-rename/x.mp3");
        touch(root.path(), "Music/.Hidden/y.mp3");
        touch(root.path(), "Music/keep.mp3");
        touch(root.path(), "Playlists/mix.m3u8");
        const SyncListing listing = listLibrary(root.path());
        // The playlist folder of the library is not walked (playlists.md section 7.4).
        QCOMPARE(paths(listing),
                 (QStringList{"Audiobooks", "Music", "Music/keep.mp3", "Playlists", "Podcasts"}));
        QVERIFY(listing.links.isEmpty());
        QVERIFY(listing.unreadable.isEmpty());
    }
    void unreadableRootIsReported()
    {
        const SyncListing listing = listLibrary(QStringLiteral("/nonexistent/tacetos"));
        QVERIFY(!listing.readable);
        QVERIFY(listing.entries.isEmpty());
    }
    void linksAndUnreadableFoldersCounted()
    {
#ifdef Q_OS_WIN
        QSKIP("no symbolic link or permission change on Windows");
#else
        QTemporaryDir root;
        touch(root.path(), "Music/real.mp3");
        touch(root.path(), "Music/Locked/z.mp3");
        QVERIFY(QFile::link(QDir(root.path()).filePath("Music/real.mp3"),
                            QDir(root.path()).filePath("Music/link.mp3")));
        QVERIFY(QFile::setPermissions(QDir(root.path()).filePath("Music/Locked"),
                                      QFileDevice::Permissions()));
        if (QFileInfo(QDir(root.path()).filePath("Music/Locked")).isReadable()) {
            QFile::setPermissions(QDir(root.path()).filePath("Music/Locked"),
                                  QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            QSKIP("permissions are not enforced here (root)");
        }
        const SyncListing listing = listLibrary(root.path());
        QFile::setPermissions(QDir(root.path()).filePath("Music/Locked"),
                              QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QCOMPARE(listing.links, QStringList{"Music/link.mp3"});
        QCOMPARE(listing.unreadable, QStringList{"Music/Locked"});
        QVERIFY(!paths(listing).contains("Music/link.mp3"));
        QVERIFY(!paths(listing).contains("Music/Locked/z.mp3"));
#endif
    }
    void ipodListsHiddenFilesAndFindsAreasWithoutRegardToCase()
    {
        QTemporaryDir root;
        touch(root.path(), "music/.hidden.mp3");
        touch(root.path(), "music/Rap/a.mp3");
        touch(root.path(), "PODCASTS/p.mp3");
        touch(root.path(), "PODCASTS/.q.mp3.tacetos-part");
        const SyncListing listing = listIpod(root.path());
        QVERIFY(listing.readable);
        QVERIFY(paths(listing).contains("music/.hidden.mp3"));
        QVERIFY(paths(listing).contains("PODCASTS"));
        QVERIFY(paths(listing).contains("PODCASTS/p.mp3"));
        QVERIFY(paths(listing).contains("music/Rap/a.mp3"));
    }
    void ipodRootIsNeverOpened()
    {
        QTemporaryDir root;
        touch(root.path(), "firmware.bin", "secret");
        touch(root.path(), ".firmware/data.bin", "secret");
        touch(root.path(), "Music/a.mp3");
        const QDateTime before = QFileInfo(QDir(root.path()).filePath(".firmware")).lastModified();
        const SyncListing listing = listIpod(root.path());
        QCOMPARE(paths(listing), (QStringList{"Music", "Music/a.mp3"}));
        QVERIFY(listing.links.isEmpty());
        QCOMPARE(QFileInfo(QDir(root.path()).filePath(".firmware")).lastModified(), before);
        QVERIFY(QFile::exists(QDir(root.path()).filePath(".firmware/data.bin")));
        QCOMPARE(QFileInfo(QDir(root.path()).filePath("firmware.bin")).size(), 6);
    }
    void caseSuffixIsListedUnderThePlainName()
    {
        QTemporaryDir root;
        touch(root.path(), "Music/Rap.tacetos-case/a.mp3");
        const SyncListing listing = listIpod(root.path());
        QCOMPARE(paths(listing), (QStringList{"Music", "Music/Rap", "Music/Rap/a.mp3"}));
        QCOMPARE(listing.entries.at(1).realPath, QString("Music/Rap.tacetos-case"));
        QCOMPARE(listing.entries.at(2).realPath, QString("Music/Rap.tacetos-case/a.mp3"));
    }
    void pathOrderIsByCodePoint()
    {
        QVERIFY(pathLess("Music/B", "Music/a"));
        QVERIFY(pathLess("Music/a", "Music/a/b"));
        QVERIFY(pathLess(QString::fromUtf8("\xEF\xBC\xA1"), QString::fromUtf8("\xF0\x9F\x8E\xB5")));
        QCOMPARE(comparePaths("a", "a"), 0);
    }
};

QTEST_GUILESS_MAIN(TestSyncListing)
#include "tst_sync_listing.moc"
