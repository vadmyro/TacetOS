// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// The colour of the drawing on the card of an iPod (docs/specs/home-screen.md sections 4.2 and
// 11.2), with a model of models.toml and fake serial numbers.

#include "home/drawingcolour.h"
#include "home/ipodcard.h"
#include "models.h"
#include "style/stylecontroller.h"

#include <QFile>
#include <QLabel>
#include <QLocale>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

using namespace tacetos;
using namespace tacetos::device;

namespace {

// The serial numbers end as the colours of models.toml do: "2C7" is a black Classic, "Y5N" a
// silver one.
const QString kBlackClassic = QStringLiteral("8K8123XYY2C7");
const QString kSilverClassic = QStringLiteral("8K8123XYY5N");
const QString kNoEnding = QStringLiteral("8K8123XYY000");

QList<Model> models()
{
    const auto list = loadModels(QStringLiteral(TACETOS_MODELS_TOML));
    return list.models;
}

ScreenEntry entryOf(const QString &model, const QString &serial)
{
    DetectedIpod ipod;
    ipod.state = IpodState::Ready;
    ipod.model = model;
    ipod.serial = serial;
    ipod.portPath = QStringLiteral("1-2");
    ipod.firmwareLine.kind = FirmwareKind::Tacetos;
    ipod.firmwareLine.version = QStringLiteral("0.1");
    ScreenEntry entry;
    entry.portPath = ipod.portPath;
    entry.state.kind = ScreenKind::Ready;
    entry.ipod = ipod;
    return entry;
}

QImage drawingOf(const IpodCard &card)
{
    return card.drawingLabel()->pixmap().toImage();
}

// The drawing as stored, drawn at the size the card draws it.
QImage neutralDrawing(const QString &id, const QSize &size)
{
    QFile file(QStringLiteral(":/models/%1.svg").arg(id));
    if (!file.open(QIODevice::ReadOnly))
        return QImage();
    return renderDrawing(QString::fromUtf8(file.readAll()), QString(), QString(), size);
}

bool rowShown(const IpodCard &card)
{
    return card.colourRow()->isVisibleTo(&card);
}

ColourDot *dotOf(const IpodCard &card, const QString &key)
{
    for (ColourDot *dot : card.colourDots())
        if (dot->colourKey() == key)
            return dot;
    return nullptr;
}

} // namespace

class TestCardColour : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();

    void colourFromTheSerial();
    void choiceBeatsTheSerial();
    void choiceOfAnotherColourIsIgnored();
    void singleColourModelHasNoChoice();
    void noSerialNoChoiceIsNeutralWithCircles();
    void circlesLookAndName();
    void clickChoosesThenGivesUp();
    void spaceChooses();
    void choiceIsKeptPerSerial();
    void noSerialKeepsNothing();
    void genericIsNeverRecoloured();
    void ruleOfTheColour();

private:
    QTemporaryDir settingsDir_;
    QList<Model> models_;
};

void TestCardColour::initTestCase()
{
    QLocale::setDefault(QLocale::c());
    QCoreApplication::setOrganizationName(QStringLiteral("TacetOSTest"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_cardcolour"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir_.path());
    StyleController controller;
    controller.apply(Qt::ColorScheme::Light);
    models_ = models();
    QCOMPARE(models_.size(), 10);
}

void TestCardColour::init()
{
    QSettings().clear();
}

void TestCardColour::colourFromTheSerial()
{
    IpodCard card;
    card.setEntry(entryOf(QStringLiteral("classic-6g"), kBlackClassic), models_);
    QCOMPARE(card.drawingColour().source, ColourSource::Serial);
    QCOMPARE(card.drawingColour().colour.key, QStringLiteral("black"));
    // The colour is known, so there is nothing to choose.
    QVERIFY(!rowShown(card));
    QVERIFY(drawingOf(card) != neutralDrawing(QStringLiteral("classic-6g"), QSize(65, 112)));

    card.setEntry(entryOf(QStringLiteral("classic-6g"), kSilverClassic), models_);
    QCOMPARE(card.drawingColour().colour.key, QStringLiteral("silver"));
    QVERIFY(!rowShown(card));
}

void TestCardColour::choiceBeatsTheSerial()
{
    {
        QSettings settings;
        saveColourChoice(settings, kBlackClassic, QStringLiteral("silver"));
    }
    IpodCard card;
    card.setEntry(entryOf(QStringLiteral("classic-6g"), kBlackClassic), models_);
    QCOMPARE(card.drawingColour().source, ColourSource::Choice);
    QCOMPARE(card.drawingColour().colour.key, QStringLiteral("silver"));
    // A wrong guess can be changed: the row stays while the colour is a choice.
    QVERIFY(rowShown(card));
    QVERIFY(dotOf(card, QStringLiteral("silver"))->isCurrent());
    QVERIFY(!dotOf(card, QStringLiteral("black"))->isCurrent());
}

void TestCardColour::choiceOfAnotherColourIsIgnored()
{
    {
        QSettings settings;
        // "u2" is a colour of the Video, not of the Classic.
        saveColourChoice(settings, kBlackClassic, QStringLiteral("u2"));
    }
    IpodCard card;
    card.setEntry(entryOf(QStringLiteral("classic-6g"), kBlackClassic), models_);
    QCOMPARE(card.drawingColour().source, ColourSource::Serial);
    QCOMPARE(card.drawingColour().colour.key, QStringLiteral("black"));

    card.setEntry(entryOf(QStringLiteral("classic-6g"), kNoEnding), models_);
    {
        QSettings settings;
        saveColourChoice(settings, kNoEnding, QStringLiteral("u2"));
    }
    card.setEntry(entryOf(QStringLiteral("classic-6g"), kNoEnding), models_);
    QCOMPARE(card.drawingColour().source, ColourSource::None);
    QVERIFY(rowShown(card));
}

void TestCardColour::singleColourModelHasNoChoice()
{
    IpodCard card;
    card.setEntry(entryOf(QStringLiteral("ipod-3g"), QString()), models_);
    QCOMPARE(card.drawingColour().source, ColourSource::SingleColour);
    QCOMPARE(card.drawingColour().colour.key, QStringLiteral("white"));
    QVERIFY(!rowShown(card));
    QVERIFY(card.colourDots().isEmpty());
    // A saved choice does not bring the row back.
    {
        QSettings settings;
        saveColourChoice(settings, kNoEnding, QStringLiteral("white"));
    }
    card.setEntry(entryOf(QStringLiteral("ipod-3g"), kNoEnding), models_);
    QCOMPARE(card.drawingColour().source, ColourSource::SingleColour);
    QVERIFY(!rowShown(card));
}

void TestCardColour::noSerialNoChoiceIsNeutralWithCircles()
{
    IpodCard card;
    card.setEntry(entryOf(QStringLiteral("classic-6g"), QString()), models_);
    QCOMPARE(card.drawingColour().source, ColourSource::None);
    QVERIFY(rowShown(card));
    QCOMPARE(card.colourDots().size(), 2);
    // The order of models.toml.
    QCOMPARE(card.colourDots().at(0)->colourKey(), QStringLiteral("black"));
    QCOMPARE(card.colourDots().at(1)->colourKey(), QStringLiteral("silver"));
    const QImage drawn = drawingOf(card);
    QCOMPARE(drawn, neutralDrawing(QStringLiteral("classic-6g"), drawn.size()));
    for (ColourDot *dot : card.colourDots())
        QVERIFY(!dot->isCurrent());
}

void TestCardColour::circlesLookAndName()
{
    IpodCard card;
    card.setEntry(entryOf(QStringLiteral("classic-6g"), QString()), models_);
    ColourDot *black = dotOf(card, QStringLiteral("black"));
    ColourDot *silver = dotOf(card, QStringLiteral("silver"));
    QVERIFY(black && silver);
    QCOMPARE(black->size(), QSize(16, 16));
    QCOMPARE(black->toolTip(), QStringLiteral("Black"));
    QCOMPARE(black->accessibleName(), QStringLiteral("Black"));
    QCOMPARE(silver->toolTip(), QStringLiteral("Silver"));
    QCOMPARE(silver->accessibleName(), QStringLiteral("Silver"));
    // Reached with Tab.
    QVERIFY(black->focusPolicy() & Qt::TabFocus);
    // Filled with the face colour of the colour.
    card.resize(500, 300);
    card.show();
    const QImage image = black->grab().toImage();
    QCOMPARE(image.pixelColor(8, 8), QColor(QStringLiteral("#1c1c1e")));
    QCOMPARE(silver->grab().toImage().pixelColor(8, 8), QColor(QStringLiteral("#c9ccd0")));

    // The ring of the colour in use: the accent in the corner of the circle, none otherwise.
    const QColor before = black->grab().toImage().pixelColor(1, 8);
    black->click();
    const QColor ring = black->grab().toImage().pixelColor(1, 8);
    QVERIFY(ring != before);
    QCOMPARE(ring.alpha(), 255);
}

void TestCardColour::clickChoosesThenGivesUp()
{
    IpodCard card;
    card.setEntry(entryOf(QStringLiteral("classic-6g"), kNoEnding), models_);
    const QImage neutral = drawingOf(card);

    dotOf(card, QStringLiteral("black"))->click();
    QCOMPARE(card.drawingColour().source, ColourSource::Choice);
    QCOMPARE(card.drawingColour().colour.key, QStringLiteral("black"));
    // The drawing changes at once, and the row stays.
    QVERIFY(drawingOf(card) != neutral);
    QVERIFY(rowShown(card));
    QVERIFY(dotOf(card, QStringLiteral("black"))->isCurrent());
    {
        QSettings settings;
        QCOMPARE(savedColourChoice(settings, kNoEnding), QStringLiteral("black"));
        QVERIFY(settings.contains(QStringLiteral("card/%1/colour").arg(kNoEnding)));
    }

    // Another circle takes the place of the first.
    dotOf(card, QStringLiteral("silver"))->click();
    QCOMPARE(card.drawingColour().colour.key, QStringLiteral("silver"));
    QVERIFY(!dotOf(card, QStringLiteral("black"))->isCurrent());

    // A click on the circle in use gives it up: back to the neutral drawing, key removed.
    dotOf(card, QStringLiteral("silver"))->click();
    QCOMPARE(card.drawingColour().source, ColourSource::None);
    QCOMPARE(drawingOf(card), neutral);
    QSettings settings;
    QVERIFY(!settings.contains(QStringLiteral("card/%1/colour").arg(kNoEnding)));
    QVERIFY(savedColourChoice(settings, kNoEnding).isEmpty());
}

void TestCardColour::spaceChooses()
{
    IpodCard card;
    card.resize(500, 300);
    card.show();
    card.setEntry(entryOf(QStringLiteral("classic-6g"), kNoEnding), models_);
    ColourDot *dot = dotOf(card, QStringLiteral("silver"));
    dot->setFocus();
    QTest::keyClick(dot, Qt::Key_Space);
    QCOMPARE(card.drawingColour().colour.key, QStringLiteral("silver"));
}

void TestCardColour::choiceIsKeptPerSerial()
{
    IpodCard first;
    IpodCard second;
    first.setEntry(entryOf(QStringLiteral("classic-6g"), QStringLiteral("AAAA1111BBB")), models_);
    second.setEntry(entryOf(QStringLiteral("classic-6g"), QStringLiteral("CCCC2222DDD")), models_);
    const QImage neutral = drawingOf(second);

    dotOf(first, QStringLiteral("black"))->click();
    QCOMPARE(first.drawingColour().colour.key, QStringLiteral("black"));
    // The second card, with another serial, is not changed.
    QCOMPARE(second.drawingColour().source, ColourSource::None);
    QCOMPARE(drawingOf(second), neutral);

    QSettings settings;
    QCOMPARE(settings.allKeys(), QStringList{QStringLiteral("card/AAAA1111BBB/colour")});

    // The choice is read again when the card is built.
    IpodCard again;
    again.setEntry(entryOf(QStringLiteral("classic-6g"), QStringLiteral("AAAA1111BBB")), models_);
    QCOMPARE(again.drawingColour().colour.key, QStringLiteral("black"));
    // The serial is made safe for a file name.
    first.setEntry(entryOf(QStringLiteral("classic-6g"), QStringLiteral("a/b c:1")), models_);
    dotOf(first, QStringLiteral("silver"))->click();
    QVERIFY(settings.contains(QStringLiteral("card/a_b_c_1/colour")));
}

void TestCardColour::noSerialKeepsNothing()
{
    IpodCard card;
    card.setEntry(entryOf(QStringLiteral("classic-6g"), QString()), models_);
    dotOf(card, QStringLiteral("black"))->click();
    // The drawing changes, but nothing is written.
    QCOMPARE(card.drawingColour().colour.key, QStringLiteral("black"));
    QVERIFY(QSettings().allKeys().isEmpty());
    // The choice lasts until the card goes away.
    card.setEntry(entryOf(QStringLiteral("classic-6g"), QString()), models_);
    QCOMPARE(card.drawingColour().colour.key, QStringLiteral("black"));
    IpodCard other;
    other.setEntry(entryOf(QStringLiteral("classic-6g"), QString()), models_);
    QCOMPARE(other.drawingColour().source, ColourSource::None);
}

void TestCardColour::genericIsNeverRecoloured()
{
    {
        QSettings settings;
        saveColourChoice(settings, kBlackClassic, QStringLiteral("black"));
    }
    IpodCard card;
    // A model the card has no drawing for, and a serial that has a colour for the Classic.
    card.setEntry(entryOf(QStringLiteral("no-such-model"), kBlackClassic), models_);
    QCOMPARE(card.drawingLabel()->property("drawingId").toString(), QStringLiteral("generic"));
    QCOMPARE(card.drawingColour().source, ColourSource::None);
    QVERIFY(!rowShown(card));
    QVERIFY(card.colourDots().isEmpty());
    const QImage drawn = drawingOf(card);
    QCOMPARE(drawn, neutralDrawing(QStringLiteral("generic"), drawn.size()));

    // No model at all.
    card.setEntry(entryOf(QString(), kBlackClassic), models_);
    QVERIFY(!rowShown(card));
}

void TestCardColour::ruleOfTheColour()
{
    // The rule alone: choice, serial, single colour, none.
    const auto colour = [&](const QString &model, const QString &serial, const QString &choice) {
        return drawingColour(models_, model, serial, choice);
    };
    QCOMPARE(
        colour(QStringLiteral("classic-6g"), kBlackClassic, QStringLiteral("silver")).colour.key,
        QStringLiteral("silver"));
    QCOMPARE(colour(QStringLiteral("classic-6g"), kBlackClassic, QString()).colour.key,
             QStringLiteral("black"));
    QCOMPARE(colour(QStringLiteral("ipod-1g2g"), QString(), QString()).source,
             ColourSource::SingleColour);
    QCOMPARE(colour(QStringLiteral("classic-6g"), QString(), QString()).source, ColourSource::None);
    QVERIFY(colour(QStringLiteral("classic-6g"), QString(), QString()).showChoices());
    QVERIFY(colour(QStringLiteral("nope"), kBlackClassic, QString()).choices.isEmpty());
    QVERIFY(!colour(QString(), kBlackClassic, QString()).hasColour());
}

QTEST_MAIN(TestCardColour)
#include "tst_cardcolour.moc"
