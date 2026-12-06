// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// The summary line, the space by type and the order of the buttons on the card of an iPod
// (docs/specs/home-screen.md sections 4, 4.3, 6 and 11.2). A fake volume is a folder made by the
// test.

#include "constants.h"
#include "home/ipodcard.h"
#include "home/spacebar.h"
#include "models.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>

using namespace tacetos;
using namespace tacetos::device;

namespace {

constexpr HostSystem kHost = HostSystem::Linux;

void put(const QString &root, const QString &path, int size)
{
    const QString full = root + QLatin1Char('/') + path;
    QDir().mkpath(QFileInfo(full).absolutePath());
    QFile file(full);
    QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(full));
    file.write(QByteArray(size, 'x'));
}

QList<Model> models()
{
    QList<Model> list;
    Model model;
    model.id = QStringLiteral("classic-6g");
    model.name = QStringLiteral("iPod Classic");
    model.family = QStringLiteral("classic");
    list << model;
    return list;
}

ScreenEntry entryOf(ScreenKind kind, const QString &mountPoint, qint64 total, qint64 free,
                    const QString &serial = QString(), const QString &fs = QStringLiteral("vfat"))
{
    DetectedIpod ipod;
    ipod.state = IpodState::Ready;
    ipod.model = QStringLiteral("classic-6g");
    ipod.portPath = QStringLiteral("1-2");
    ipod.serial = serial;
    ipod.firmwareLine.kind = FirmwareKind::Tacetos;
    ipod.firmwareLine.version = QStringLiteral("0.1");
    if (!mountPoint.isEmpty() || total > 0)
        ipod.volume = VolumeInfo{mountPoint, fs, {}, total, free};
    ScreenEntry entry;
    entry.portPath = ipod.portPath;
    entry.state.kind = kind;
    entry.ipod = ipod;
    return entry;
}

QStringList legendTexts(const IpodCard &card)
{
    QStringList texts;
    for (QLabel *label : card.legendLabels())
        texts << label->text();
    return texts;
}

QList<QPushButton *> shownButtons(IpodCard *card)
{
    QList<QPushButton *> shown;
    QList<QPushButton *> all = card->findChildren<QPushButton *>();
    std::sort(all.begin(), all.end(),
              [](QPushButton *a, QPushButton *b) { return a->x() < b->x(); });
    for (QPushButton *button : std::as_const(all))
        if (button->isVisible())
            shown << button;
    return shown;
}

} // namespace

class TestCardSpace : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { QLocale::setDefault(QLocale::c()); }

    void detailsLine_data();
    void detailsLine();
    void detailsLineIsSelectable();
    void releasedKeepsTheSerialOnly();
    void spaceByType();
    void twoPartsWhileWalking();
    void refreshWalksAgain();
    void goingBackToReadyWalksAgain();
    void walkStopsWhenTheIpodGoesAway();
    void legendHasFourEntriesAtZero();
    void buttonOrder();
};

void TestCardSpace::detailsLine_data()
{
    QTest::addColumn<QString>("serial");
    QTest::addColumn<qint64>("total");
    QTest::addColumn<QString>("expected");

    QTest::newRow("both") << QStringLiteral("8K8123XXXXX") << qint64(119'200'000'000)
                          << QStringLiteral("119.2 GB, serial 8K8123XXXXX");
    QTest::newRow("capacity only")
        << QString() << qint64(119'200'000'000) << QStringLiteral("119.2 GB");
    QTest::newRow("serial only") << QStringLiteral("8K8123XXXXX") << qint64(0)
                                 << QStringLiteral("serial 8K8123XXXXX");
    QTest::newRow("none") << QString() << qint64(0) << QString();
}

void TestCardSpace::detailsLine()
{
    QFETCH(QString, serial);
    QFETCH(qint64, total);
    QFETCH(QString, expected);
    IpodCard card;
    card.setEntry(entryOf(ScreenKind::Ready,
                          total > 0 ? QStringLiteral("/nonexistent/ipod") : QString(), total,
                          total / 2, serial),
                  models(), kHost);
    card.show();
    QCOMPARE(card.detailsLabel()->text(), expected);
    QCOMPARE(card.detailsLabel()->isVisibleTo(&card), !expected.isEmpty());
}

void TestCardSpace::detailsLineIsSelectable()
{
    IpodCard card;
    QVERIFY(card.detailsLabel()->textInteractionFlags().testFlag(Qt::TextSelectableByMouse));
}

void TestCardSpace::releasedKeepsTheSerialOnly()
{
    IpodCard card;
    card.setEntry(entryOf(ScreenKind::Released, QStringLiteral("/nonexistent/ipod"),
                          119'200'000'000, 35'000'000'000, QStringLiteral("8K8123XXXXX")),
                  models(), kHost);
    card.show();
    QCOMPARE(card.detailsLabel()->text(), QStringLiteral("serial 8K8123XXXXX"));
    QVERIFY(!card.spaceBar()->isVisibleTo(&card));
}

void TestCardSpace::spaceByType()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    put(dir.path(), QStringLiteral("Music/a.mp3"), 2000);
    put(dir.path(), QStringLiteral("Music/Album/cover.jpg"), 500); // music
    put(dir.path(), QStringLiteral("pic.jpg"), 300);
    put(dir.path(), QString(tacetos::device::kFirmwareFolder) + QStringLiteral("/x.jpg"), 4000);
    put(dir.path(), QStringLiteral("iPod_Control/y.jpg"), 4000);

    IpodCard card;
    card.setEntry(entryOf(ScreenKind::Ready, dir.path(), 100'000'000'000, 40'000'000'000), models(),
                  kHost);
    card.show();
    QVERIFY(card.spaceBar()->isVisibleTo(&card));
    // While the walk runs: two parts, and two entries in the legend.
    QCOMPARE(card.spaceBar()->partCount(), 2);
    QCOMPARE(card.legendLabels().at(0)->text(), QStringLiteral("Used 60.0 GB"));
    QCOMPARE(card.legendLabels().at(3)->text(), QStringLiteral("Free 40.0 GB"));
    QVERIFY(!card.legendLabels().at(1)->isVisibleTo(&card));

    QTRY_COMPARE(card.spaceBar()->partCount(), 4);
    // Sizes of a few kilobytes: the legend rounds to 0.0 GB but the bar has the exact bytes.
    QCOMPARE(card.spaceBar()->parts().at(0), 2500);
    QCOMPARE(card.spaceBar()->parts().at(1), 300);
    QCOMPARE(card.spaceBar()->parts().at(2), 60'000'000'000 - 2800);
    QCOMPARE(card.spaceBar()->total(), 100'000'000'000);
    QCOMPARE(legendTexts(card),
             (QStringList{QStringLiteral("Music 0.0 GB"), QStringLiteral("Photos 0.0 GB"),
                          QStringLiteral("Other 60.0 GB"), QStringLiteral("Free 40.0 GB")}));
    QVERIFY(card.legendLabels().at(1)->isVisibleTo(&card));
    QCOMPARE(card.findChild<QLabel *>("spaceLabel")->text(),
             QStringLiteral("60.0 GB used of 100.0 GB"));
}

void TestCardSpace::twoPartsWhileWalking()
{
    QTemporaryDir dir;
    IpodCard card;
    card.setEntry(entryOf(ScreenKind::Ready, dir.path(), 1'000'000'000, 400'000'000), models(),
                  kHost);
    QCOMPARE(card.spaceBar()->partCount(), 2);
    QTRY_COMPARE(card.spaceBar()->partCount(), 4);
}

void TestCardSpace::refreshWalksAgain()
{
    QTemporaryDir dir;
    IpodCard card;
    card.setEntry(entryOf(ScreenKind::Ready, dir.path(), 1'000'000'000, 400'000'000), models(),
                  kHost);
    QTRY_COMPARE(card.spaceBar()->partCount(), 4);
    QCOMPARE(card.spaceBar()->parts().at(1), 0);
    QCOMPARE(card.spaceMeter()->started(), 1);
    // The same state again does not start another walk.
    card.setEntry(entryOf(ScreenKind::Ready, dir.path(), 1'000'000'000, 400'000'000), models(),
                  kHost);
    QCOMPARE(card.spaceMeter()->started(), 1);

    put(dir.path(), QStringLiteral("new.png"), 700);
    card.refreshSpace();
    QCOMPARE(card.spaceMeter()->started(), 2);
    QTRY_COMPARE(card.spaceBar()->parts().at(1), 700);
}

void TestCardSpace::goingBackToReadyWalksAgain()
{
    QTemporaryDir dir;
    IpodCard card;
    const auto entry = [&](ScreenKind kind) {
        return entryOf(kind, dir.path(), 1'000'000'000, 400'000'000);
    };
    card.setEntry(entry(ScreenKind::Ready), models(), kHost);
    QTRY_COMPARE(card.spaceBar()->partCount(), 4);
    // Busy keeps the last result and starts nothing.
    card.setEntry(entry(ScreenKind::Busy), models(), kHost);
    QCOMPARE(card.spaceMeter()->started(), 1);
    // The operation ended: the card is `ready` again, and walks again.
    put(dir.path(), QStringLiteral("Music/after.mp3"), 900);
    card.setEntry(entry(ScreenKind::Ready), models(), kHost);
    QCOMPARE(card.spaceMeter()->started(), 2);
    QTRY_COMPARE(card.spaceBar()->parts().at(0), 900);
}

void TestCardSpace::walkStopsWhenTheIpodGoesAway()
{
    QTemporaryDir dir;
    IpodCard card;
    card.setEntry(entryOf(ScreenKind::Ready, dir.path(), 1'000'000'000, 400'000'000), models(),
                  kHost);
    QVERIFY(card.spaceMeter()->running());
    card.setEntry(entryOf(ScreenKind::Released, QString(), 0, 0), models(), kHost);
    QVERIFY(!card.spaceMeter()->running());
    // A result that arrives later is thrown away.
    QTest::qWait(100);
    QVERIFY(!card.spaceBar()->isVisibleTo(&card));
}

void TestCardSpace::legendHasFourEntriesAtZero()
{
    QTemporaryDir dir;
    IpodCard card;
    card.setEntry(entryOf(ScreenKind::Ready, dir.path(), 1'000'000'000, 1'000'000'000), models(),
                  kHost);
    card.show();
    QTRY_COMPARE(card.spaceBar()->partCount(), 4);
    QCOMPARE(card.legendLabels().size(), 4);
    for (QLabel *label : card.legendLabels())
        QVERIFY(label->isVisibleTo(&card));
    QCOMPARE(card.legendLabels().at(1)->text(), QStringLiteral("Photos 0.0 GB"));
}

void TestCardSpace::buttonOrder()
{
    QTemporaryDir dir;
    IpodCard card;
    card.setEntry(entryOf(ScreenKind::Ready, dir.path(), 1'000'000'000, 400'000'000), models(),
                  kHost);
    card.setHealth(true);
    card.setUpdate(QStringLiteral("0.4.0"));
    card.resize(900, 400);
    card.show();
    QVERIFY(QTest::qWaitForWindowExposed(&card));

    // The six places of section 6, from left to right; the last one is the main one.
    const QList<QPushButton *> expected = {card.ejectButton(), card.healthButton(),
                                           card.openButton(),  card.uninstallButton(),
                                           card.syncButton(),  card.wizardButton()};
    QCOMPARE(shownButtons(&card), expected);
    QCOMPARE(card.wizardButton()->text(), QStringLiteral("Update"));
    QCOMPARE(card.wizardButton()->property("role").toString(), QStringLiteral("primary"));
    for (QPushButton *button : expected.first(5))
        QCOMPARE(button->property("role").toString(), QStringLiteral("secondary"));
    QTRY_COMPARE(card.spaceBar()->partCount(), 4);
}

QTEST_MAIN(TestCardSpace)
#include "tst_cardspace.moc"
