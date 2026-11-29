// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// What the library module needs from the system: the SQLite driver of Qt for
// the cache, and TagLib 1.13 or newer for the tags.

#include "libraryconstants.h"

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTest>
#include <taglib.h>

static_assert(TAGLIB_MAJOR_VERSION > 1 || (TAGLIB_MAJOR_VERSION == 1 && TAGLIB_MINOR_VERSION >= 13),
              "TagLib 1.13 or newer is needed");

class TestLibraryBuild : public QObject
{
    Q_OBJECT

private slots:
    void sqliteDriver()
    {
        QVERIFY(QSqlDatabase::isDriverAvailable(QStringLiteral("QSQLITE")));
        {
            QSqlDatabase db =
                QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("build"));
            db.setDatabaseName(QStringLiteral(":memory:"));
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(
                QStringLiteral("PRAGMA user_version = %1").arg(tacetos::library::kLibrarySchema)));
            QVERIFY(query.exec(QStringLiteral("PRAGMA user_version")));
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toInt(), tacetos::library::kLibrarySchema);
        }
        QSqlDatabase::removeDatabase(QStringLiteral("build"));
    }
};

QTEST_GUILESS_MAIN(TestLibraryBuild)
#include "tst_library_build.moc"
