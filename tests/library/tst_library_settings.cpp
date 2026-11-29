// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Settings" of docs/specs/library.md section 12: the defaults, the rules of the names, the
// files that cannot be used, the unknown keys and the order of the keys.

#include "settings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

using namespace tacetos::library;

namespace {

void writeFile(const QString &root, const QByteArray &content)
{
    QFile file(QDir(root).filePath(QStringLiteral("Library.json")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
}

QByteArray readFile(const QString &root)
{
    QFile file(QDir(root).filePath(QStringLiteral("Library.json")));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

} // namespace

class TestLibrarySettings : public QObject
{
    Q_OBJECT

private slots:
    void defaultsWhenMissing();
    void missingKeyKeepsDefault();
    void nameRules_data();
    void nameRules();
    void atLeastOneGenreAndLanguage();
    void categoriesMayBeEmpty();
    void brokenFile_data();
    void brokenFile();
    void saveRoundTripAndOrder();
    void unknownKeysKept();
    void saveRefusesBrokenSettings();
    void saveNeedsRoot();
};

void TestLibrarySettings::defaultsWhenMissing()
{
    QTemporaryDir dir;
    const auto result = LibrarySettings::load(dir.path());
    QCOMPARE(result.status, LibrarySettings::Status::Defaults);
    QCOMPARE(result.settings.genres.size(), 10);
    QCOMPARE(result.settings.genres.at(1), QStringLiteral("R&B"));
    QCOMPARE(result.settings.languages.size(), 7);
    QCOMPARE(result.settings.languages.last(), QStringLiteral("Other"));
    QVERIFY(result.settings.categories.isEmpty());
    QVERIFY(!LibrarySettings::validate(result.settings));
    // Loading never writes the file.
    QVERIFY(!QFile::exists(dir.filePath(QStringLiteral("Library.json"))));
}

void TestLibrarySettings::missingKeyKeepsDefault()
{
    QTemporaryDir dir;
    writeFile(dir.path(), R"({"genres": ["Jazz", "Soul"]})");
    const auto result = LibrarySettings::load(dir.path());
    QCOMPARE(result.status, LibrarySettings::Status::Loaded);
    QCOMPARE(result.settings.genres, (QStringList{"Jazz", "Soul"}));
    QCOMPARE(result.settings.languages, LibrarySettings::defaults().languages);
    QVERIFY(result.settings.categories.isEmpty());
}

void TestLibrarySettings::nameRules_data()
{
    QTest::addColumn<bool>("folder"); // genre when true, category when false
    QTest::addColumn<QString>("name");
    QTest::addColumn<QString>("reason");

    const QString longName(51, QLatin1Char('a'));
    QTest::newRow("genre ok") << true << "Hip Hop" << "";
    QTest::newRow("genre r&b") << true << "R&B" << "";
    QTest::newRow("genre 50") << true << QString(50, QLatin1Char('a')) << "";
    QTest::newRow("genre 50 accents") << true << QString(50, QChar(0xe9)) << "";
    QTest::newRow("genre empty") << true << "" << "empty";
    QTest::newRow("genre 51") << true << longName << "too-long";
    for (const QChar c : QStringLiteral("/\\:*?\"<>|"))
        QTest::newRow(qPrintable(QStringLiteral("genre char %1").arg(c)))
            << true << QStringLiteral("a%1b").arg(c) << "bad-character";
    QTest::newRow("genre control") << true << QStringLiteral("a\tb") << "bad-character";
    QTest::newRow("genre del") << true
                               << QStringLiteral("a\x7f"
                                                 "b")
                               << "bad-character";
    QTest::newRow("genre semicolon ok") << true << "a;b" << "";
    QTest::newRow("genre leading space") << true << " Rap" << "bad-edge";
    QTest::newRow("genre trailing space") << true << "Rap " << "bad-edge";
    QTest::newRow("genre leading dot") << true << ".Rap" << "bad-edge";
    QTest::newRow("genre trailing dot") << true << "Rap." << "bad-edge";
    QTest::newRow("genre inner dot ok") << true << "R.B" << "";

    QTest::newRow("category ok") << false << "Late night" << "";
    QTest::newRow("category slash ok") << false << "a/b: c" << "";
    QTest::newRow("category dot ok") << false << ".hot." << "";
    QTest::newRow("category semicolon") << false << "a;b" << "bad-character";
    QTest::newRow("category control") << false << QStringLiteral("a\nb") << "bad-character";
    QTest::newRow("category empty") << false << "" << "empty";
    QTest::newRow("category 51") << false << longName << "too-long";
    QTest::newRow("category leading space") << false << " Chill" << "bad-edge";
    QTest::newRow("category trailing tab") << false << QStringLiteral("Chill\t") << "bad-character";
    QTest::newRow("category trailing nbsp") << false << QStringLiteral("Chill ") << "bad-edge";
}

void TestLibrarySettings::nameRules()
{
    QFETCH(bool, folder);
    QFETCH(QString, name);
    QFETCH(QString, reason);

    LibrarySettings settings = LibrarySettings::defaults();
    if (folder) {
        settings.genres = {"Rap"};
        settings.genres.append(name);
    } else
        settings.categories.append(name);
    const auto problem = LibrarySettings::validate(settings);
    if (reason.isEmpty()) {
        QVERIFY(!problem);
        return;
    }
    QVERIFY(problem);
    QCOMPARE(problem->reason, reason);
    QCOMPARE(problem->key, folder ? QStringLiteral("genres") : QStringLiteral("categories"));
    QCOMPARE(problem->position, folder ? 2 : 1);
    // The text never carries the name of the user.
    QVERIFY(name.isEmpty() || !problem->text().contains(name));
}

void TestLibrarySettings::atLeastOneGenreAndLanguage()
{
    LibrarySettings settings = LibrarySettings::defaults();
    settings.languages.clear();
    auto problem = LibrarySettings::validate(settings);
    QVERIFY(problem);
    QCOMPARE(problem->key, QStringLiteral("languages"));
    QCOMPARE(problem->reason, QStringLiteral("none"));
    settings.genres.clear();
    problem = LibrarySettings::validate(settings);
    QCOMPARE(problem->key, QStringLiteral("genres"));
    QCOMPARE(problem->text(), QStringLiteral("genres: none"));
}

void TestLibrarySettings::categoriesMayBeEmpty()
{
    LibrarySettings settings = LibrarySettings::defaults();
    QVERIFY(settings.categories.isEmpty());
    QVERIFY(!LibrarySettings::validate(settings));
}

void TestLibrarySettings::brokenFile_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<QString>("key");
    QTest::addColumn<int>("position");
    QTest::addColumn<QString>("reason");

    QTest::newRow("not json") << QByteArray("{ genres: ") << "" << 0 << "not-json";
    QTest::newRow("empty file") << QByteArray() << "" << 0 << "not-json";
    QTest::newRow("array") << QByteArray("[1, 2]") << "" << 0 << "not-object";
    QTest::newRow("format 2") << QByteArray(R"({"format": 2})") << "format" << 0
                              << "unsupported-format";
    QTest::newRow("format text") << QByteArray(R"({"format": "1"})") << "format" << 0
                                 << "wrong-type";
    QTest::newRow("genres not array")
        << QByteArray(R"({"genres": "Rap"})") << "genres" << 0 << "wrong-type";
    QTest::newRow("language not string")
        << QByteArray(R"({"languages": ["FR", 3]})") << "languages" << 2 << "wrong-type";
    QTest::newRow("genre bad name")
        << QByteArray(R"({"genres": ["Rap", "a/b"]})") << "genres" << 2 << "bad-character";
    QTest::newRow("genre twice") << QByteArray(R"({"genres": ["Rap", "rap"]})") << "genres" << 2
                                 << "duplicate";
    QTest::newRow("language twice")
        << QByteArray(R"({"languages": ["FR", "US", "fr"]})") << "languages" << 3 << "duplicate";
    QTest::newRow("category twice")
        << QByteArray(R"({"categories": ["Chill", "CHILL"]})") << "categories" << 2 << "duplicate";
    QTest::newRow("category semicolon")
        << QByteArray(R"({"categories": ["a;b"]})") << "categories" << 1 << "bad-character";
    QTest::newRow("no genre") << QByteArray(R"({"genres": []})") << "genres" << 0 << "none";
}

void TestLibrarySettings::brokenFile()
{
    QFETCH(QByteArray, content);
    QFETCH(QString, key);
    QFETCH(int, position);
    QFETCH(QString, reason);

    QTemporaryDir dir;
    writeFile(dir.path(), content);
    const auto result = LibrarySettings::load(dir.path());
    QCOMPARE(result.status, LibrarySettings::Status::Broken);
    QCOMPARE(result.problem.key, key);
    QCOMPARE(result.problem.position, position);
    QCOMPARE(result.problem.reason, reason);

    // Never rewritten, renamed or set aside: the file is as it was, and alone.
    QCOMPARE(readFile(dir.path()), content);
    QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).size(), 1);
}

void TestLibrarySettings::saveRoundTripAndOrder()
{
    QTemporaryDir dir;
    LibrarySettings settings;
    settings.genres = {"Rap", "R&B", "Jazz"};
    settings.languages = {"FR", "Other"};
    settings.categories = {"Late night", "Workout"};
    QString error;
    QVERIFY2(LibrarySettings::save(dir.path(), settings, &error), qPrintable(error));

    const QByteArray expected = "{\n"
                                "  \"format\": 1,\n"
                                "  \"genres\": [\"Rap\", \"R&B\", \"Jazz\"],\n"
                                "  \"languages\": [\"FR\", \"Other\"],\n"
                                "  \"categories\": [\"Late night\", \"Workout\"]\n"
                                "}\n";
    QCOMPARE(readFile(dir.path()), expected);

    const auto back = LibrarySettings::load(dir.path());
    QCOMPARE(back.status, LibrarySettings::Status::Loaded);
    QCOMPARE(back.settings.genres, settings.genres);
    QCOMPARE(back.settings.languages, settings.languages);
    QCOMPARE(back.settings.categories, settings.categories);

    // The order of the file is the order of the lists, however the file was written.
    writeFile(dir.path(),
              R"({"languages": ["US", "FR"], "categories": [], "genres": ["Pop", "Rap"]})");
    const auto reordered = LibrarySettings::load(dir.path());
    QCOMPARE(reordered.settings.genres, (QStringList{"Pop", "Rap"}));
    QCOMPARE(reordered.settings.languages, (QStringList{"US", "FR"}));
    QVERIFY(LibrarySettings::save(dir.path(), reordered.settings));
    QVERIFY(readFile(dir.path())
                .startsWith("{\n  \"format\": 1,\n  \"genres\": [\"Pop\", \"Rap\"],\n"));
    QVERIFY(readFile(dir.path()).contains("\"categories\": []\n}"));

    // No temporary file is left next to it.
    QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).size(), 1);
}

void TestLibrarySettings::unknownKeysKept()
{
    QTemporaryDir dir;
    writeFile(
        dir.path(),
        R"({"format": 1, "zeta": {"a": [1, 2, {"b": null}], "c": "é"}, "alpha": true, "genres": ["Rap"]})");
    auto loaded = LibrarySettings::load(dir.path());
    QCOMPARE(loaded.status, LibrarySettings::Status::Loaded);
    QCOMPARE(loaded.settings.unknown.keys(), (QStringList{"alpha", "zeta"}));

    loaded.settings.categories.append("Chill");
    QVERIFY(LibrarySettings::save(dir.path(), loaded.settings));
    const QByteArray text = readFile(dir.path());
    QVERIFY(text.indexOf("\"categories\"") < text.indexOf("\"alpha\""));
    QVERIFY(text.indexOf("\"alpha\": true") < text.indexOf("\"zeta\""));
    QVERIFY(text.contains("\"c\": \"\xc3\xa9\""));

    const auto again = LibrarySettings::load(dir.path());
    QCOMPARE(again.status, LibrarySettings::Status::Loaded);
    QCOMPARE(again.settings.unknown, loaded.settings.unknown);
    QCOMPARE(again.settings.categories, (QStringList{"Chill"}));
    QCOMPARE(again.settings.genres, (QStringList{"Rap"}));
}

void TestLibrarySettings::saveRefusesBrokenSettings()
{
    QTemporaryDir dir;
    LibrarySettings settings = LibrarySettings::defaults();
    settings.genres.append("a|b");
    QString error;
    QVERIFY(!LibrarySettings::save(dir.path(), settings, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!QFile::exists(dir.filePath(QStringLiteral("Library.json"))));
}

void TestLibrarySettings::saveNeedsRoot()
{
    QTemporaryDir dir;
    const QString missing = dir.filePath(QStringLiteral("gone"));
    QString error;
    QVERIFY(!LibrarySettings::save(missing, LibrarySettings::defaults(), &error));
    QCOMPARE(error, QStringLiteral("root-missing"));
    QVERIFY(!QFileInfo::exists(missing));
}

QTEST_GUILESS_MAIN(TestLibrarySettings)
#include "tst_library_settings.moc"
