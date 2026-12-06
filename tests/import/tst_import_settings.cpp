// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// docs/specs/import.md section 21: the settings of section 11 and the refusals of a watched
// folder (section 10).

#include "importsettings.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace tacetos::import;

namespace {

void writeSettings(const QString &dataFolder, const QByteArray &bytes)
{
    const QString path = importSettingsPath(dataFolder);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

} // namespace

class TestImportSettings : public QObject
{
    Q_OBJECT

private slots:
    void defaultsWithoutAFile()
    {
        QTemporaryDir data;
        const ImportSettingsLoad load = loadImportSettings(data.path());
        QVERIFY(load.reason.isEmpty());
        QCOMPARE(load.settings.mode, ImportMode::Copy);
        QVERIFY(load.settings.watched.isEmpty());
        QCOMPARE(importSettingsPath(data.path()),
                 QDir(data.path()).filePath(QStringLiteral("import/settings.json")));
    }

    void writtenThenRead()
    {
        QTemporaryDir data;
        ImportSettings settings;
        settings.mode = ImportMode::Move;
        settings.watched = QDir(data.path()).filePath("Downloads/../Downloads");
        QVERIFY(saveImportSettings(data.path(), settings));
        QFile file(importSettingsPath(data.path()));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray bytes = file.readAll();
        QVERIFY(bytes.startsWith("{\n  \"format\": 1,\n  \"mode\": \"move\",\n  \"watched\": \""));
        QVERIFY(bytes.endsWith("\"\n}\n"));
        const ImportSettingsLoad load = loadImportSettings(data.path());
        QVERIFY(load.reason.isEmpty());
        QCOMPARE(load.settings.mode, ImportMode::Move);
        QCOMPARE(load.settings.watched, QDir::cleanPath(QDir(data.path()).filePath("Downloads")));
    }

    void aFileThatCannotBeUsed_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        QTest::newRow("not json") << QByteArray("{");
        QTest::newRow("array") << QByteArray("[]");
        QTest::newRow("format") << QByteArray(R"({"format": 2, "mode": "move"})");
        QTest::newRow("mode") << QByteArray(R"({"format": 1, "mode": "keep"})");
        QTest::newRow("watched") << QByteArray(R"({"format": 1, "watched": 3})");
    }

    void aFileThatCannotBeUsed()
    {
        QFETCH(QByteArray, bytes);
        QTemporaryDir data;
        writeSettings(data.path(), bytes);
        const ImportSettingsLoad load = loadImportSettings(data.path());
        QVERIFY(!load.reason.isEmpty());
        QCOMPARE(load.settings, ImportSettings());
    }

    void aMissingKeyIsItsDefault()
    {
        QTemporaryDir data;
        writeSettings(data.path(), R"({"format": 1, "mode": "move", "other": true})");
        const ImportSettingsLoad load = loadImportSettings(data.path());
        QVERIFY(load.reason.isEmpty());
        QCOMPARE(load.settings.mode, ImportMode::Move);
        QVERIFY(load.settings.watched.isEmpty());
    }

    void names()
    {
        QCOMPARE(importModeName(ImportMode::Copy), QStringLiteral("copy"));
        QCOMPARE(importModeName(ImportMode::Move), QStringLiteral("move"));
        QCOMPARE(watchedRefusalName(WatchedRefusal::InsideLibrary),
                 QStringLiteral("inside-library"));
        QCOMPARE(watchedRefusalName(WatchedRefusal::OnIpod), QStringLiteral("on-ipod"));
        QCOMPARE(watchedRefusalName(WatchedRefusal::None), QStringLiteral("none"));
    }

    void theChecksOfAWatchedFolder()
    {
        QTemporaryDir home;
        const QDir h(home.path());
        h.mkpath("data");
        h.mkpath("Music/iPod/To Add");
        h.mkpath("Downloads");
        h.mkpath("ipod/Music");
        WatchedContext context;
        context.dataFolder = h.filePath("data");
        context.root = h.filePath("Music/iPod");
        context.homeFolder = home.path();
        context.ipodMounts = {h.filePath("ipod")};

        QCOMPARE(checkWatchedFolder(context, h.filePath("Downloads")), WatchedRefusal::None);
        QCOMPARE(checkWatchedFolder(context, h.filePath("nothing")), WatchedRefusal::Missing);
        QCOMPARE(checkWatchedFolder(context, home.path()), WatchedRefusal::TooBroad);
        QCOMPARE(checkWatchedFolder(context, h.filePath("data")), WatchedRefusal::AppData);
        QCOMPARE(checkWatchedFolder(context, h.filePath("Music/iPod")),
                 WatchedRefusal::InsideLibrary);
        QCOMPARE(checkWatchedFolder(context, h.filePath("Music")), WatchedRefusal::InsideLibrary);
        QCOMPARE(checkWatchedFolder(context, h.filePath("Music/iPod/To Add")),
                 WatchedRefusal::InsideLibrary);
        QCOMPARE(checkWatchedFolder(context, h.filePath("ipod/Music")), WatchedRefusal::OnIpod);
        // `inside-library` comes before `on-ipod`.
        context.root = h.filePath("ipod/Music");
        QCOMPARE(checkWatchedFolder(context, h.filePath("ipod/Music")),
                 WatchedRefusal::InsideLibrary);
    }

    void aReadOnlyFolder()
    {
#ifdef Q_OS_WIN
        QSKIP("folder rights are not tested on Windows");
#else
        QTemporaryDir home;
        const QDir h(home.path());
        h.mkpath("ro");
        QFile::setPermissions(h.filePath("ro"), QFile::ReadOwner | QFile::ExeOwner);
        if (QFileInfo(h.filePath("ro")).isWritable()) {
            QFile::setPermissions(h.filePath("ro"),
                                  QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            QSKIP("running with rights that ignore the folder mode");
        }
        WatchedContext context;
        context.dataFolder = h.filePath("data");
        context.homeFolder = home.path();
        const WatchedRefusal refusal = checkWatchedFolder(context, h.filePath("ro"));
        QFile::setPermissions(h.filePath("ro"),
                              QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QCOMPARE(refusal, WatchedRefusal::ReadOnly);
#endif
    }

    void overlaps()
    {
        const QString base = QDir::rootPath() + QStringLiteral("a");
        QVERIFY(pathsOverlap(base + "/b", base + "/b"));
        QVERIFY(pathsOverlap(base + "/b/c", base + "/b"));
        QVERIFY(pathsOverlap(base, base + "/b"));
        QVERIFY(!pathsOverlap(base + "/bc", base + "/b"));
        QVERIFY(!pathsOverlap(QDir::rootPath() + QStringLiteral("x"), base + "/b"));
        QVERIFY(isSameOrInside(base + "/b/", base + "/b"));
    }
};

QTEST_GUILESS_MAIN(TestImportSettings)
#include "tst_import_settings.moc"
