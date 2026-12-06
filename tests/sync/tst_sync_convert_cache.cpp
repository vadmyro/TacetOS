// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Cache" of docs/specs/sync.md section 17.9: no ffmpeg, the copies are plain files.

#include "convertcache.h"

#include <QDir>
#include <QTemporaryDir>
#include <QTest>

using namespace tacetos::sync;

namespace {

void write(const QString &path, int size)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QByteArray(size, 'x'));
}

} // namespace

class TestSyncConvertCache : public QObject
{
    Q_OBJECT

private slots:
    void keys()
    {
        const QString path = QStringLiteral("Music/a.flac");
        const QString key = convertKey(path, 10, 2000);
        QCOMPARE(key.size(), 32);
        QCOMPARE(convertKey(path, 10, 2000), key);
        QVERIFY(convertKey(path, 11, 2000) != key);
        QVERIFY(convertKey(path, 10, 2001) != key);
        QVERIFY(convertKey(QStringLiteral("Music/b.flac"), 10, 2000) != key);
        QVERIFY(convertKey(path, 10, 2000, QStringLiteral("other")) != key);
    }

    void indexIsKept()
    {
        QTemporaryDir dir;
        const QString key = QStringLiteral("aa");
        {
            ConvertCache cache(dir.filePath(QStringLiteral("converted")));
            cache.setSize(key, 7);
            cache.setUsed(key, 5);
            cache.setProbe(key, {true, Codec::Alac, false, 1234});
            cache.setProbe(QStringLiteral("bb"), {});
            QVERIFY(cache.save());
            write(cache.filePath(key), 7);
        }
        ConvertCache cache(dir.filePath(QStringLiteral("converted")));
        cache.load();
        // A hit with the file, then without it: the size is still known.
        QVERIFY(cache.hasFile(key));
        QVERIFY(QFile::remove(cache.filePath(key)));
        QVERIFY(!cache.hasFile(key));
        QCOMPARE(cache.entry(key).size, qint64(7));
        QCOMPARE(cache.entry(key).used, qint64(5));
        QVERIFY(cache.entry(key).probe.has_value());
        QCOMPARE(cache.entry(key).probe->codec, Codec::Alac);
        QCOMPARE(cache.entry(key).probe->durationMs, qint64(1234));
        QVERIFY(!cache.entry(QStringLiteral("bb")).probe->opened);
        QCOMPARE(cache.entry(QStringLiteral("bb")).size, qint64(-1));
    }

    void cleaning()
    {
        QTemporaryDir dir;
        ConvertCache cache(dir.path());
        const QStringList keys = {QStringLiteral("gone"), QStringLiteral("old"),
                                  QStringLiteral("new")};
        qint64 used = 0;
        for (const QString &key : keys) {
            cache.setSize(key, 100);
            cache.setUsed(key, ++used);
            write(cache.filePath(key), 100);
        }
        write(cache.filePath(QStringLiteral("orphan")), 100);
        write(cache.partPath(QStringLiteral("old")), 100);

        // Steps 1 and 2: everything fits.
        const QSet<QString> live = {QStringLiteral("old"), QStringLiteral("new")};
        cache.clean(live, 200);
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden, QDir::Name),
                 QStringList({QStringLiteral("index.json"), QStringLiteral("new.mp3"),
                              QStringLiteral("old.mp3")}));
        QCOMPARE(cache.entry(QStringLiteral("gone")).size, qint64(-1));

        // Step 3: the oldest file goes, its entry stays.
        cache.clean(live, 150);
        QVERIFY(!cache.hasFile(QStringLiteral("old")));
        QVERIFY(cache.hasFile(QStringLiteral("new")));
        QCOMPARE(cache.entry(QStringLiteral("old")).size, qint64(100));
    }

    void brokenIndex()
    {
        QTemporaryDir dir;
        write(dir.filePath(QStringLiteral("index.json")), 20);
        ConvertCache cache(dir.path());
        write(cache.filePath(QStringLiteral("aa")), 10);
        cache.load();
        QCOMPARE(cache.entry(QStringLiteral("aa")).size, qint64(-1));
        cache.clean({QStringLiteral("aa")});
        QVERIFY(!cache.hasFile(QStringLiteral("aa")));
    }
};

QTEST_GUILESS_MAIN(TestSyncConvertCache)
#include "tst_sync_convert_cache.moc"
