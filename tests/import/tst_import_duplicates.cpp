// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// docs/specs/import.md section 21, "Duplicates" (5.1): the same bytes, by size first.

#include "cache.h"
#include "duplicates.h"
#include "walk.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace tacetos;
using namespace tacetos::import;

namespace {

void write(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
}

QByteArray pattern(int size, char seed)
{
    QByteArray out(size, '\0');
    for (int i = 0; i < size; ++i)
        out[i] = char(seed + i * 7);
    return out;
}

} // namespace

class TestImportDuplicates : public QObject
{
    Q_OBJECT

private slots:
    void sameContentByBlocks()
    {
        QByteArray a = pattern(1000, 1);
        QByteArray b = a;
        QBuffer left(&a);
        QBuffer right(&b);
        QVERIFY(left.open(QIODevice::ReadOnly));
        QVERIFY(right.open(QIODevice::ReadOnly));
        QVERIFY(sameContent(left, right, 64));

        right.close();
        b[999] = char(b[999] + 1);
        QVERIFY(right.open(QIODevice::ReadOnly));
        left.seek(0);
        QVERIFY(!sameContent(left, right, 64));

        QByteArray shorter = a.left(999);
        QBuffer small(&shorter);
        QVERIFY(small.open(QIODevice::ReadOnly));
        left.seek(0);
        QVERIFY(!sameContent(left, small, 64));

        left.seek(0);
        right.seek(0);
        QVERIFY(!sameContent(left, right, 64, [] { return true; }));
    }

    void sameBytesInTheLibrary()
    {
        QTemporaryDir root;
        QTemporaryDir outside;
        const QByteArray song = pattern(5000, 3);
        write(QDir(root.path()).filePath("Music/Pop/US/Nova/Blue/01 - A.mp3"), song);
        write(QDir(root.path()).filePath("To Add/b.mp3"), pattern(5000, 9));
        DuplicateFinder finder(root.path());
        finder.add("Music/Pop/US/Nova/Blue/01 - A.mp3", 5000);
        finder.add("To Add/b.mp3", 5000);

        const QString same = QDir(outside.path()).filePath("copy.mp3");
        write(same, song);
        QCOMPARE(finder.findSame(same), QStringLiteral("Music/Pop/US/Nova/Blue/01 - A.mp3"));

        const QString inbox = QDir(outside.path()).filePath("inbox copy.mp3");
        write(inbox, pattern(5000, 9));
        QCOMPARE(finder.findSame(inbox), QStringLiteral("To Add/b.mp3"));

        const QString other = QDir(outside.path()).filePath("other.mp3");
        write(other, pattern(5000, 5));
        QVERIFY(finder.findSame(other).isEmpty());

        const QString size = QDir(outside.path()).filePath("size.mp3");
        write(size, song.left(4999));
        QVERIFY(finder.findSame(size).isEmpty());

        QVERIFY(finder.findSame(QDir(outside.path()).filePath("nothing.mp3")).isEmpty());
    }

    void aCandidateGoneIsNotADuplicate()
    {
        QTemporaryDir root;
        QTemporaryDir outside;
        const QByteArray song = pattern(300, 4);
        DuplicateFinder finder(root.path());
        finder.add("Music/gone.mp3", 300);
        write(QDir(root.path()).filePath("Music/here.mp3"), song);
        finder.add("Music/here.mp3", 300);
        const QString file = QDir(outside.path()).filePath("x.mp3");
        write(file, song);
        QCOMPARE(finder.findSame(file), QStringLiteral("Music/here.mp3"));
    }

    void twoSameFilesOfOneRun()
    {
        QTemporaryDir root;
        QTemporaryDir outside;
        const QByteArray song = pattern(200, 2);
        DuplicateFinder finder(root.path());
        const QString first = QDir(outside.path()).filePath("a.mp3");
        const QString second = QDir(outside.path()).filePath("b.mp3");
        write(first, song);
        write(second, song);
        QVERIFY(finder.findSame(first).isEmpty());
        // The run wrote the first one into the inbox.
        write(QDir(root.path()).filePath("To Add/a.mp3"), song);
        finder.add("To Add/a.mp3", 200);
        QCOMPARE(finder.findSame(second), QStringLiteral("To Add/a.mp3"));
    }

    void theTracksOfTheCache()
    {
        QTemporaryDir root;
        QTemporaryDir data;
        QTemporaryDir outside;
        write(QDir(root.path()).filePath("Music/a.mp3"), pattern(700, 6));
        write(QDir(root.path()).filePath("Podcasts/b.mp3"), pattern(700, 8));
        write(QDir(root.path()).filePath("To Add/c.flac"), pattern(10, 1));
        const QString cacheFile = QDir(data.path()).filePath("library/cache.sqlite");
        {
            library::LibraryCache cache;
            QVERIFY(cache.openWriter(cacheFile, root.path()));
            library::UpdateHooks hooks;
            hooks.read = [](const QString &path) {
                library::TrackInfo info;
                info.status = library::ReadStatus::Unreadable;
                info.size = QFileInfo(path).size();
                info.modified = QFileInfo(path).lastModified().toMSecsSinceEpoch();
                return info;
            };
            cache.update(library::walkLibrary(root.path()), hooks);
        }
        DuplicateFinder finder(root.path());
        QVERIFY(finder.loadCache(cacheFile));
        QCOMPARE(finder.count(), 3);
        const QString file = QDir(outside.path()).filePath("x.mp3");
        write(file, pattern(700, 8));
        QCOMPARE(finder.findSame(file), QStringLiteral("Podcasts/b.mp3"));

        DuplicateFinder none(root.path());
        QString error;
        QVERIFY(!none.loadCache(QDir(data.path()).filePath("nothing.sqlite"), &error));
        QVERIFY(!error.isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestImportDuplicates)
#include "tst_import_duplicates.moc"
