// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// The TOML reader and the USB id to models mapping of the device library
// (docs/specs/detection.md section 3.2).

#include "models.h"
#include "toml.h"

#include <QTest>

using namespace tacetos::device;

namespace {

Model model(const char *id, QStringList normal, QStringList dfu = {})
{
    Model m;
    m.id = QString::fromLatin1(id);
    m.usbNormal = normal;
    m.usbDiskMode = normal;
    m.usbDfu = dfu;
    return m;
}

} // namespace

class TestDeviceModels : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void tomlValues();
    void tomlErrors_data();
    void tomlErrors();
    void tomlMissingFile();

    void loadsTheTenModels();
    void modelListErrors_data();
    void modelListErrors();

    void firmwareFolders();

    void coloursAreRead();
    void colourErrors_data();
    void colourErrors();
    void serialEndingTellsTheColour();
    void serialEndingEdgeCases();
    void serialEndingIsUniqueInTheFile();
    void unconfirmedEndingLosesToConfirmed();

    void classicNormal();
    void classicDfu();
    void miniHasTwoCandidates();
    void nanoDfuIds();
    void unknownIdHasNoCandidate();
    void idIsNormalised();
    void normalAndDfuClash();
    void everyIdOfTheFileMapsBack();

private:
    QList<Model> m_models;
};

void TestDeviceModels::initTestCase()
{
    const ModelList list = loadModels(QStringLiteral(TACETOS_MODELS_TOML));
    QVERIFY2(list.error.isEmpty(), qPrintable(list.error));
    m_models = list.models;
}

void TestDeviceModels::tomlValues()
{
    const TomlDocument doc = parseTomlText("format_version = 1 # comment\n"
                                           "[sources.a]\n"
                                           "title = \"has # inside, and a comma\"\n"
                                           "checked = 2026-11-08\n"
                                           "\n"
                                           "[[model]]\n"
                                           "id = \"m\"\n"
                                           "to_verify = [\"x\", \"y\"]\n"
                                           "[model.screen]\n"
                                           "diagonal_inches = 2.5\n"
                                           "colour = true\r\n"
                                           "[[model]]\n"
                                           "id = \"n\"\n");
    QVERIFY2(doc.error.isEmpty(), qPrintable(doc.error));
    QCOMPARE(doc.root.values.value(QStringLiteral("format_version")).toInt(), 1);
    const TomlTable a =
        doc.root.children.value(QStringLiteral("sources")).children.value(QStringLiteral("a"));
    QCOMPARE(a.values.value(QStringLiteral("title")).toString(),
             QStringLiteral("has # inside, and a comma"));
    QCOMPARE(a.values.value(QStringLiteral("checked")).toDate(), QDate(2026, 11, 8));
    QCOMPARE(doc.models.size(), 2);
    QCOMPARE(doc.models[0].values.value(QStringLiteral("to_verify")).toList().size(), 2);
    const TomlTable screen = doc.models[0].children.value(QStringLiteral("screen"));
    QCOMPARE(screen.values.value(QStringLiteral("diagonal_inches")).toDouble(), 2.5);
    QVERIFY(screen.values.value(QStringLiteral("colour")).toBool());
    QVERIFY(doc.models[1].children.isEmpty());
}

void TestDeviceModels::tomlErrors_data()
{
    QTest::addColumn<QByteArray>("text");
    QTest::addColumn<QString>("expected");

    QTest::newRow("no equal sign") << QByteArray("a\n") << QStringLiteral("line 1: no '='");
    QTest::newRow("duplicate key")
        << QByteArray("a = 1\na = 2\n") << QStringLiteral("line 2: duplicate key a");
    QTest::newRow("unterminated string")
        << QByteArray("a = \"x\n") << QStringLiteral("line 1: unterminated string");
    QTest::newRow("unterminated array")
        << QByteArray("a = [1, 2\n") << QStringLiteral("line 1: unterminated array");
    QTest::newRow("unknown value")
        << QByteArray("a = nope\n") << QStringLiteral("line 1: cannot read value");
    QTest::newRow("other array of tables")
        << QByteArray("\n[[other]]\n") << QStringLiteral("line 2: unexpected");
    QTest::newRow("model table first")
        << QByteArray("[model.usb]\n") << QStringLiteral("line 1: [model.*] before [[model]]");
}

void TestDeviceModels::tomlErrors()
{
    QFETCH(QByteArray, text);
    QFETCH(QString, expected);
    const TomlDocument doc = parseTomlText(text);
    QVERIFY2(doc.error.startsWith(expected), qPrintable(doc.error));
}

void TestDeviceModels::tomlMissingFile()
{
    const TomlDocument doc = parseTomlFile(QStringLiteral("/nonexistent/models.toml"));
    QVERIFY(doc.error.startsWith(QLatin1String("cannot open")));
    QVERIFY(loadModels(QStringLiteral("/nonexistent/models.toml"))
                .error.startsWith(QLatin1String("cannot open")));
}

void TestDeviceModels::loadsTheTenModels()
{
    QCOMPARE(m_models.size(), 10);
    QCOMPARE(m_models.first().id, QStringLiteral("classic-6g"));
    QCOMPARE(m_models.first().family, QStringLiteral("classic"));
    QVERIFY(!m_models.first().name.isEmpty());
    QCOMPARE(m_models.first().usbDfu, QStringList{QStringLiteral("05ac:1223")});
    // The first and second generations have no USB id.
    for (const Model &m : m_models) {
        if (m.id == QLatin1String("ipod-1g2g"))
            QVERIFY(m.usbNormal.isEmpty() && m.usbDiskMode.isEmpty() && m.usbDfu.isEmpty());
    }
}

void TestDeviceModels::modelListErrors_data()
{
    QTest::addColumn<QByteArray>("text");
    QTest::addColumn<QString>("expected");

    QTest::newRow("reader error") << QByteArray("oops\n") << QStringLiteral("line 1");
    QTest::newRow("no id") << QByteArray("[[model]]\nname = \"x\"\n")
                           << QStringLiteral("a [[model]] has no id");
    QTest::newRow("same id twice") << QByteArray("[[model]]\nid = \"a\"\n[[model]]\nid = \"a\"\n")
                                   << QStringLiteral("a: id used twice");
    QTest::newRow("upper case usb id")
        << QByteArray("[[model]]\nid = \"a\"\n[model.usb]\nnormal = [\"05AC:1261\"]\n")
        << QStringLiteral("a: bad usb id '05AC:1261' in usb.normal");
    QTest::newRow("usb id without colon")
        << QByteArray("[[model]]\nid = \"a\"\n[model.usb]\ndfu = [\"05ac1223\"]\n")
        << QStringLiteral("a: bad usb id '05ac1223' in usb.dfu");
    QTest::newRow("firmware folder without its dot")
        << QByteArray("[[model]]\nid = \"a\"\nfirmware_folder = \"own\"\n")
        << QStringLiteral("a: bad firmware_folder 'own'");
    QTest::newRow("firmware folder with a path")
        << QByteArray("[[model]]\nid = \"a\"\nfirmware_folder = \".own/sub\"\n")
        << QStringLiteral("a: bad firmware_folder '.own/sub'");
}

void TestDeviceModels::modelListErrors()
{
    QFETCH(QByteArray, text);
    QFETCH(QString, expected);
    const ModelList list = modelsFromDocument(parseTomlText(text));
    QVERIFY2(list.error.startsWith(expected), qPrintable(list.error));
}

void TestDeviceModels::coloursAreRead()
{
    int total = 0;
    for (const Model &m : m_models) {
        QVERIFY2(!m.colours.isEmpty(), qPrintable(m.id));
        for (const ModelColour &c : m.colours) {
            QVERIFY2(!c.name.isEmpty() && !c.serialSuffixes.isEmpty(), qPrintable(m.id));
            QVERIFY2(!c.appleModels.isEmpty(), qPrintable(m.id));
            ++total;
        }
    }
    QVERIFY(total >= 25);

    // The Classic was sold in two colours, the Video in three.
    QCOMPARE(m_models.first().colours.size(), 2);
    for (const Model &m : m_models) {
        if (m.id != QLatin1String("ipod-video"))
            continue;
        QStringList keys;
        for (const ModelColour &c : m.colours)
            keys << c.key;
        QCOMPARE(keys, (QStringList{QStringLiteral("black"), QStringLiteral("u2"),
                                    QStringLiteral("white")}));
        // The U2 edition has a black front and a red wheel.
        for (const ModelColour &c : m.colours) {
            if (c.key == QLatin1String("u2")) {
                QCOMPARE(c.face, QStringLiteral("#1c1c1e"));
                QCOMPARE(c.wheel, QStringLiteral("#c8102e"));
            }
        }
    }
}

void TestDeviceModels::colourErrors_data()
{
    QTest::addColumn<QByteArray>("text");
    QTest::addColumn<QString>("expected");

    const QByteArray head("[[model]]\nid = \"a\"\n[model.colour.blue]\n");
    const QByteArray good("name = \"Blue\"\nface = \"#112233\"\nwheel = \"#445566\"\n");
    QTest::newRow("no name") << head + "face = \"#112233\"\nwheel = \"#445566\"\n"
                             << QStringLiteral("a colour blue: bad name, face or wheel");
    QTest::newRow("face without hash")
        << head + "name = \"Blue\"\nface = \"112233\"\nwheel = \"#445566\"\n"
        << QStringLiteral("a colour blue: bad name, face or wheel");
    QTest::newRow("upper case wheel")
        << head + "name = \"Blue\"\nface = \"#112233\"\nwheel = \"#44556A\"\n"
        << QStringLiteral("a colour blue: bad name, face or wheel");
    QTest::newRow("short model number")
        << head + good + "apple_models = [\"A12\"]\n"
        << QStringLiteral("a colour blue apple_models: bad value 'A12'");
    QTest::newRow("long serial ending")
        << head + good + "serial_suffixes = [\"ABCD\"]\n"
        << QStringLiteral("a colour blue serial_suffixes: bad value 'ABCD'");
    QTest::newRow("bad unconfirmed ending")
        << head + good + "serial_suffixes_unconfirmed = [\"a-b\"]\n"
        << QStringLiteral("a colour blue serial_suffixes_unconfirmed: bad value 'a-b'");
}

void TestDeviceModels::colourErrors()
{
    QFETCH(QByteArray, text);
    QFETCH(QString, expected);
    const ModelList list = modelsFromDocument(parseTomlText(text));
    QVERIFY2(list.error.startsWith(expected), qPrintable(list.error));
}

// Endings read in the files of other projects, one per model.
void TestDeviceModels::serialEndingTellsTheColour()
{
    struct Row
    {
        const char *serial;
        const char *model;
        const char *colour;
    };
    const Row rows[] = {
        {"5U8280FNYXX", "", ""}, // a nano 3G: not one of the ten models
        {"8Q8123XYY5N", "classic-6g", "silver"},
        {"8Q8123XYYMV", "classic-6g", "black"},
        {"ABC1234VQK", "nano-2g", "pink"},
    };
    const Row none = rows[0];
    QVERIFY(!colourFromSerial(m_models, QString::fromLatin1(none.serial)).isValid());
    for (size_t i = 1; i < sizeof(rows) / sizeof(rows[0]); ++i) {
        const ColourMatch match = colourFromSerial(m_models, QString::fromLatin1(rows[i].serial));
        QCOMPARE(match.modelId, QString::fromLatin1(rows[i].model));
        QCOMPARE(match.colourKey, QString::fromLatin1(rows[i].colour));
        QVERIFY(match.confirmed);
    }

    // Limited to one model, the same ending finds nothing in another one.
    QVERIFY(colourFromSerial(m_models, QStringLiteral("8Q8123XYY5N"), QStringLiteral("classic-6g"))
                .isValid());
    QVERIFY(!colourFromSerial(m_models, QStringLiteral("8Q8123XYY5N"), QStringLiteral("nano-2g"))
                 .isValid());
}

void TestDeviceModels::serialEndingEdgeCases()
{
    // Case and spaces around the serial are ignored.
    QCOMPARE(colourFromSerial(m_models, QStringLiteral("  8q8123xyy5n \n")).colourKey,
             QStringLiteral("silver"));
    // Fewer than three characters, and an empty serial, give nothing.
    QVERIFY(!colourFromSerial(m_models, QStringLiteral("5N")).isValid());
    QVERIFY(!colourFromSerial(m_models, QString()).isValid());
    // An ending that no model has.
    QVERIFY(!colourFromSerial(m_models, QStringLiteral("000000000000")).isValid());
}

// An ending must tell one colour only, or the colour shown would depend on the
// order of the file.
void TestDeviceModels::serialEndingIsUniqueInTheFile()
{
    QMap<QString, QString> seen;
    for (const Model &m : m_models) {
        for (const ModelColour &c : m.colours) {
            for (const QString &s : c.serialSuffixes + c.serialSuffixesUnconfirmed) {
                const QString where = m.id + QLatin1Char('/') + c.key;
                QVERIFY2(
                    !seen.contains(s),
                    qPrintable(QStringLiteral("%1 is in %2 and %3").arg(s, seen.value(s), where)));
                seen.insert(s, where);
            }
        }
    }
    QVERIFY(seen.size() > 100);
}

void TestDeviceModels::unconfirmedEndingLosesToConfirmed()
{
    Model a;
    a.id = QStringLiteral("a");
    a.colours = {
        ModelColour{QStringLiteral("red"), {}, {}, {}, {}, {}, {}, {QStringLiteral("XYZ")}}};
    Model b;
    b.id = QStringLiteral("b");
    b.colours = {
        ModelColour{QStringLiteral("blue"), {}, {}, {}, {}, {}, {QStringLiteral("XYZ")}, {}}};

    // Alone, the unconfirmed ending still answers, and says so.
    ColourMatch match = colourFromSerial({a}, QStringLiteral("123XYZ"));
    QCOMPARE(match.colourKey, QStringLiteral("red"));
    QVERIFY(!match.confirmed);
    // Next to a confirmed one, the confirmed one wins even when it comes later.
    match = colourFromSerial({a, b}, QStringLiteral("123XYZ"));
    QCOMPARE(match.modelId, QStringLiteral("b"));
    QCOMPARE(match.colourKey, QStringLiteral("blue"));
    QVERIFY(match.confirmed);
}

// Only the Classic has its own folder (branding section 8.2); detection looks
// there first, then in the default folder.
void TestDeviceModels::firmwareFolders()
{
    const QString own = QStringLiteral(".tacetos");
    const QString fallback = QString(kFirmwareFolder);
    for (const Model &m : std::as_const(m_models))
        QCOMPARE(m.firmwareFolder, m.id == QLatin1String("classic-6g") ? own : fallback);
    QCOMPARE(::tacetos::device::firmwareFolders(m_models), (QStringList{own, fallback}));
    QCOMPARE(::tacetos::device::firmwareFolders({}), QStringList{fallback});
}

void TestDeviceModels::classicNormal()
{
    const UsbMatch match = matchUsbId(m_models, QStringLiteral("05ac:1261"));
    QCOMPARE(match.mode, UsbMode::Normal);
    QCOMPARE(match.candidates, QStringList{QStringLiteral("classic-6g")});
}

void TestDeviceModels::classicDfu()
{
    const UsbMatch match = matchUsbId(m_models, QStringLiteral("05ac:1223"));
    QCOMPARE(match.mode, UsbMode::Dfu);
    QCOMPARE(match.candidates, QStringList{QStringLiteral("classic-6g")});
}

void TestDeviceModels::miniHasTwoCandidates()
{
    const UsbMatch match = matchUsbId(m_models, QStringLiteral("05ac:1205"));
    QCOMPARE(match.mode, UsbMode::Normal);
    // Both lists of one model hold the id: the model is still listed once.
    QCOMPARE(match.candidates, (QStringList{QStringLiteral("mini-1g"), QStringLiteral("mini-2g")}));
}

void TestDeviceModels::nanoDfuIds()
{
    for (const char *id : {"05ac:1220", "05ac:1240"}) {
        const UsbMatch match = matchUsbId(m_models, QString::fromLatin1(id));
        QCOMPARE(match.mode, UsbMode::Dfu);
        QCOMPARE(match.candidates, QStringList{QStringLiteral("nano-2g")});
    }
}

void TestDeviceModels::unknownIdHasNoCandidate()
{
    for (const char *id : {"05ac:12a8", "05ac:ffff", "046d:c52b", "", "nonsense"}) {
        const UsbMatch match = matchUsbId(m_models, QString::fromLatin1(id));
        QCOMPARE(match.mode, UsbMode::None);
        QVERIFY(match.candidates.isEmpty());
    }
}

void TestDeviceModels::idIsNormalised()
{
    const UsbMatch match = matchUsbId(m_models, QStringLiteral(" 05AC:120A "));
    QCOMPARE(match.mode, UsbMode::Normal);
    QCOMPARE(match.candidates, QStringList{QStringLiteral("nano-1g")});
}

void TestDeviceModels::normalAndDfuClash()
{
    const QList<Model> models = {model("a", {QStringLiteral("05ac:1111")}),
                                 model("b", {}, {QStringLiteral("05ac:1111")})};
    const UsbMatch match = matchUsbId(models, QStringLiteral("05ac:1111"));
    QCOMPARE(match.mode, UsbMode::Other);
    QCOMPARE(match.candidates, (QStringList{QStringLiteral("a"), QStringLiteral("b")}));
}

void TestDeviceModels::everyIdOfTheFileMapsBack()
{
    int checked = 0;
    for (const Model &m : m_models) {
        const QStringList all = m.usbNormal + m.usbDiskMode + m.usbDfu;
        for (const QString &id : all) {
            const UsbMatch match = matchUsbId(m_models, id);
            QVERIFY2(match.candidates.contains(m.id),
                     qPrintable(QStringLiteral("%1 does not map back to %2").arg(id, m.id)));
            QVERIFY(match.mode != UsbMode::None);
            ++checked;
        }
    }
    QVERIFY(checked > 0);
}

QTEST_GUILESS_MAIN(TestDeviceModels)
#include "tst_device_models.moc"
