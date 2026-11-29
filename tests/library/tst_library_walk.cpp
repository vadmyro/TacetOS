// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Walk" of docs/specs/library.md section 12: the areas, the extensions, the hidden files,
// the links, the order and the folders that cannot be read.

#include "walk.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>

using namespace tacetos::library;

namespace {

void touch(const QString &root, const QString &relative)
{
    const QString path = QDir(root).filePath(relative);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("x");
}

QStringList paths(const WalkResult &result)
{
    QStringList list;
    for (const WalkedFile &file : result.files)
        list.append(file.path);
    return list;
}

} // namespace

class TestLibraryWalk : public QObject
{
    Q_OBJECT

private slots:
    void onlyTheFourAreas()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        touch(root.path(), "To Add/a.mp3");
        touch(root.path(), "Music/Rock/b.flac");
        touch(root.path(), "Podcasts/c.ogg");
        touch(root.path(), "Audiobooks/d.m4b");
        touch(root.path(), "root.mp3");
        touch(root.path(), "Playlists/e.mp3");
        touch(root.path(), "Other/f.mp3");
        touch(root.path(), "music/g.mp3");
        const WalkResult result = walkLibrary(root.path());
        QVERIFY(result.rootReadable);
        QVERIFY(!result.stopped);
        QCOMPARE(paths(result), (QStringList{"Audiobooks/d.m4b", "Music/Rock/b.flac",
                                             "Podcasts/c.ogg", "To Add/a.mp3"}));
        QCOMPARE(result.files.at(0).area, Area::Audiobooks);
        QCOMPARE(result.files.at(1).area, Area::Music);
        QCOMPARE(result.files.at(2).area, Area::Podcasts);
        QCOMPARE(result.files.at(3).area, Area::Inbox);
        QCOMPARE(areaName(result.files.at(3).area), QStringLiteral("inbox"));
        QCOMPARE(result.files.at(1).format, QStringLiteral("flac"));
        QCOMPARE(result.files.at(1).size, qint64(1));
        QVERIFY(result.files.at(1).modified > 0);
    }

    void fifteenExtensionsInAnyCase()
    {
        QTemporaryDir root;
        const QStringList names = {"mp3", "flac", "m4a", "aac", "ogg", "oga",  "opus", "wav",
                                   "wma", "ape",  "wv",  "mpc", "aif", "aiff", "m4b"};
        for (const QString &name : names) {
            touch(root.path(), "Music/lower." + name);
            touch(root.path(), "Music/UPPER." + name.toUpper());
        }
        touch(root.path(), "Music/mixed.Mp3");
        const WalkResult result = walkLibrary(root.path());
        QCOMPARE(result.files.size(), 31);
        for (const WalkedFile &file : result.files)
            QCOMPARE(file.format, file.format.toLower());
        QCOMPARE(trackFormat("x.FLAC"), QStringLiteral("flac"));
    }

    void notTracks()
    {
        QTemporaryDir root;
        touch(root.path(), "Music/x.mp3.part");
        touch(root.path(), "Music/.x.mp3.tacetos-tmp");
        touch(root.path(), "Music/notes.txt");
        touch(root.path(), "Music/noextension");
        touch(root.path(), "Music/cover.jpg");
        touch(root.path(), "Music/song.mp4");
        touch(root.path(), "Music/.mp3");
        touch(root.path(), "Music/dir.mp3/inside.mp3");
        const WalkResult result = walkLibrary(root.path());
        QCOMPARE(paths(result), (QStringList{"Music/.mp3", "Music/dir.mp3/inside.mp3"}));
        QCOMPARE(trackFormat(".mp3"), QStringLiteral("mp3"));
        QVERIFY(trackFormat("x.mp3.part").isEmpty());
        QVERIFY(trackFormat("mp3").isEmpty());
    }

    void hiddenFilesAndFoldersAreRead()
    {
        QTemporaryDir root;
        touch(root.path(), "Music/.hidden.mp3");
        touch(root.path(), "Music/.folder/inside.flac");
        const WalkResult result = walkLibrary(root.path());
        QCOMPARE(paths(result), (QStringList{"Music/.folder/inside.flac", "Music/.hidden.mp3"}));
    }

    void symbolicLinksAreSkipped()
    {
#ifdef Q_OS_WIN
        QSKIP("symbolic links need rights on Windows");
#else
        QTemporaryDir root;
        QTemporaryDir outside;
        touch(outside.path(), "far.mp3");
        touch(outside.path(), "dir/far2.mp3");
        touch(root.path(), "Music/real.mp3");
        QVERIFY(QFile::link(QDir(root.path()).filePath("Music/real.mp3"),
                            QDir(root.path()).filePath("Music/link.mp3")));
        QVERIFY(QFile::link(outside.path(), QDir(root.path()).filePath("Music/linked folder")));
        QVERIFY(QFile::link(QDir(root.path()).filePath("Music/nothing.mp3"),
                            QDir(root.path()).filePath("Music/broken.mp3")));
        const WalkResult result = walkLibrary(root.path());
        QCOMPARE(paths(result), (QStringList{"Music/real.mp3"}));
        QCOMPARE(result.skippedFolders(), 0);
#endif
    }

    void orderIsTheOneOfQStrings()
    {
        // Names that differ by case or by an accent, but never only by case, so that the
        // test also runs on file systems that ignore it.
        QTemporaryDir root;
        const QStringList names = {"Music/alpha.mp3",   "Music/Beta.mp3", "Music/Alpha2.mp3",
                                   "Music/zeta.mp3",    "Music/ea.mp3",   "Music/fa.mp3",
                                   "Music/\u00e9a.mp3", "To Add/a.mp3",   "Audiobooks/z.m4b"};
        for (const QString &name : names)
            touch(root.path(), name);
        const WalkResult result = walkLibrary(root.path());
        QStringList expected = names;
        std::sort(expected.begin(), expected.end());
        QCOMPARE(paths(result), expected);
        const QStringList found = paths(result);
        QVERIFY(found.indexOf("Music/Beta.mp3") < found.indexOf("Music/alpha.mp3"));
        QVERIFY(found.indexOf("Music/fa.mp3") < found.indexOf("Music/\u00e9a.mp3"));
        QVERIFY(found.indexOf("Audiobooks/z.m4b") < found.indexOf("Music/Alpha2.mp3"));
    }

    void folderThatCannotBeRead()
    {
#ifdef Q_OS_WIN
        QSKIP("folder rights are not tested on Windows");
#else
        QTemporaryDir root;
        touch(root.path(), "Music/open/a.mp3");
        touch(root.path(), "Music/closed/b.mp3");
        touch(root.path(), "Podcasts/c.mp3");
        const QString closed = QDir(root.path()).filePath("Music/closed");
        QVERIFY(QFile::setPermissions(closed, QFileDevice::Permissions()));
        if (QFileInfo(closed).isReadable()) {
            QFile::setPermissions(closed, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            QSKIP("folder rights do not apply to this user");
        }
        const WalkResult result = walkLibrary(root.path());
        QFile::setPermissions(closed, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QVERIFY(result.rootReadable);
        QCOMPARE(paths(result), (QStringList{"Music/open/a.mp3", "Podcasts/c.mp3"}));
        QCOMPARE(result.skippedFolders(), 1);
        QCOMPARE(result.skippedPaths, (QStringList{"Music/closed"}));
#endif
    }

    void missingRoot()
    {
        QTemporaryDir root;
        const WalkResult result = walkLibrary(QDir(root.path()).filePath("nothing"));
        QVERIFY(!result.rootReadable);
        QVERIFY(result.files.isEmpty());
        // A root with no area at all is readable and empty.
        const WalkResult empty = walkLibrary(root.path());
        QVERIFY(empty.rootReadable);
        QVERIFY(empty.files.isEmpty());
    }

    void stopAndFound()
    {
        QTemporaryDir root;
        for (int i = 0; i < 250; ++i)
            touch(root.path(), QStringLiteral("Music/f%1.mp3").arg(i, 3, 10, QLatin1Char('0')));
        int found = 0;
        WalkHooks hooks;
        hooks.found = [&found](int count) { found = count; };
        QCOMPARE(walkLibrary(root.path(), hooks).files.size(), 250);
        QCOMPARE(found, 250);

        int asked = 0;
        hooks.stop = [&asked] { return ++asked >= 2; };
        const WalkResult stopped = walkLibrary(root.path(), hooks);
        QVERIFY(stopped.stopped);
        QVERIFY(stopped.files.size() < 250);
        QCOMPARE(asked, 2);
    }
};

QTEST_GUILESS_MAIN(TestLibraryWalk)
#include "tst_library_walk.moc"
