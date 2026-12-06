// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// Reads models/models.toml and checks that the ten models are there with every
// field of the format described in models/README.md. The reader is the one of
// the device library (src/device/toml.h).

#include "toml.h"

#include <QRegularExpression>
#include <QSet>
#include <QTest>

using Document = tacetos::device::TomlDocument;
using Table = tacetos::device::TomlTable;

namespace {

const QStringList kExpectedIds = {
    QStringLiteral("ipod-1g2g"),  QStringLiteral("ipod-3g"), QStringLiteral("ipod-4g"),
    QStringLiteral("ipod-color"), QStringLiteral("mini-1g"), QStringLiteral("mini-2g"),
    QStringLiteral("ipod-video"), QStringLiteral("nano-1g"), QStringLiteral("nano-2g"),
    QStringLiteral("classic-6g"),
};

const QStringList kFactNames = {
    QStringLiteral("family"),
    QStringLiteral("name"),
    QStringLiteral("usb_normal"),
    QStringLiteral("usb_disk_mode"),
    QStringLiteral("usb_dfu"),
    QStringLiteral("screen"),
    QStringLiteral("storage"),
    QStringLiteral("install_method"),
    QStringLiteral("bootloader_target"),
    QStringLiteral("variants"),
    QStringLiteral("colours"),
    QStringLiteral("serial_suffixes"),
};

QString modelId(const Table &model)
{
    return model.values.value(QStringLiteral("id")).toString();
}

} // namespace

class TestModels : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void formatVersion();
    void sourcesAreComplete();
    void hasTheTenModels();
    void topLevelFields();
    void usbIds();
    void screen();
    void storage();
    void install();
    void variants();
    void colours();
    void factSources();
    void toVerifyEntries();

private:
    const Table &model(const QString &id) const;
    void forEachModel(const std::function<void(const Table &, const QString &)> &check) const;

    Document m_doc;
};

void TestModels::initTestCase()
{
    m_doc = tacetos::device::parseTomlFile(QStringLiteral(TACETOS_MODELS_TOML));
    QVERIFY2(m_doc.error.isEmpty(), qPrintable(m_doc.error));
}

const Table &TestModels::model(const QString &id) const
{
    for (const Table &m : m_doc.models) {
        if (modelId(m) == id)
            return m;
    }
    qFatal("model %s not found", qPrintable(id));
}

void TestModels::forEachModel(
    const std::function<void(const Table &, const QString &)> &check) const
{
    for (const Table &m : m_doc.models)
        check(m, modelId(m));
}

void TestModels::formatVersion()
{
    QCOMPARE(m_doc.root.values.value(QStringLiteral("format_version")).toInt(), 1);
}

void TestModels::sourcesAreComplete()
{
    const Table &sources = m_doc.root.children.value(QStringLiteral("sources"));
    QVERIFY(!sources.children.isEmpty());

    const QSet<QString> kinds = {
        QStringLiteral("database"),          QStringLiteral("firmware-sources"),
        QStringLiteral("installer-sources"), QStringLiteral("wiki"),
        QStringLiteral("datasheet"),         QStringLiteral("measured")};
    for (auto it = sources.children.cbegin(); it != sources.children.cend(); ++it) {
        const QByteArray id = it.key().toUtf8();
        const Table &s = it.value();
        for (const char *key : {"kind", "title", "location", "checked"})
            QVERIFY2(
                s.values.contains(QString::fromLatin1(key)),
                qPrintable(QStringLiteral("source %1 lacks %2").arg(it.key(), QLatin1String(key))));
        QVERIFY2(kinds.contains(s.values.value(QStringLiteral("kind")).toString()), id.constData());
        QVERIFY2(!s.values.value(QStringLiteral("title")).toString().isEmpty(), id.constData());
        QVERIFY2(!s.values.value(QStringLiteral("location")).toString().isEmpty(), id.constData());
        QVERIFY2(s.values.value(QStringLiteral("checked")).toDate().isValid(), id.constData());
    }
}

void TestModels::hasTheTenModels()
{
    QStringList ids;
    for (const Table &m : m_doc.models)
        ids << modelId(m);
    QCOMPARE(ids.size(), 10);
    QCOMPARE(QSet<QString>(ids.cbegin(), ids.cend()).size(), 10); // no duplicate id
    for (const QString &expected : kExpectedIds)
        QVERIFY2(ids.contains(expected), qPrintable(QStringLiteral("missing model ") + expected));
}

void TestModels::topLevelFields()
{
    const QSet<QString> families = {QStringLiteral("ipod"), QStringLiteral("mini"),
                                    QStringLiteral("nano"), QStringLiteral("classic")};
    const QRegularExpression idRe(QStringLiteral("^[a-z0-9]+(-[a-z0-9]+)*$"));
    QSet<QString> targets;

    forEachModel([&](const Table &m, const QString &id) {
        const QByteArray tag = id.toUtf8();
        QVERIFY2(idRe.match(id).hasMatch(), tag.constData());
        for (const char *key : {"family", "name", "bootloader_target"})
            QVERIFY2(!m.values.value(QString::fromLatin1(key)).toString().isEmpty(),
                     qPrintable(
                         QStringLiteral("%1: %2 is empty or missing").arg(id, QLatin1String(key))));
        QVERIFY2(families.contains(m.values.value(QStringLiteral("family")).toString()),
                 tag.constData());
        QVERIFY2(m.values.contains(QStringLiteral("to_verify")), tag.constData());
        QVERIFY2(!targets.contains(m.values.value(QStringLiteral("bootloader_target")).toString()),
                 qPrintable(id + ": bootloader_target is used by another model"));
        targets.insert(m.values.value(QStringLiteral("bootloader_target")).toString());
    });

    QCOMPARE(model(QStringLiteral("classic-6g")).values.value(QStringLiteral("family")).toString(),
             QStringLiteral("classic"));
    QCOMPARE(model(QStringLiteral("nano-2g")).values.value(QStringLiteral("family")).toString(),
             QStringLiteral("nano"));
}

void TestModels::usbIds()
{
    const QRegularExpression usbRe(QStringLiteral("^[0-9a-f]{4}:[0-9a-f]{4}$"));
    forEachModel([&](const Table &m, const QString &id) {
        const Table &usb = m.children.value(QStringLiteral("usb"));
        for (const char *key : {"normal", "disk_mode", "dfu"}) {
            const QString k = QString::fromLatin1(key);
            QVERIFY2(usb.values.contains(k),
                     qPrintable(QStringLiteral("%1: usb.%2 missing").arg(id, k)));
            const QVariantList list = usb.values.value(k).toList();
            for (const QVariant &v : list)
                QVERIFY2(usbRe.match(v.toString()).hasMatch(),
                         qPrintable(QStringLiteral("%1: bad usb id %2").arg(id, v.toString())));
        }
    });

    // The Classic is installed through DFU, so it must have a DFU id.
    const Table &classicUsb =
        model(QStringLiteral("classic-6g")).children.value(QStringLiteral("usb"));
    QVERIFY(!classicUsb.values.value(QStringLiteral("dfu")).toList().isEmpty());
}

void TestModels::screen()
{
    forEachModel([&](const Table &m, const QString &id) {
        const Table &s = m.children.value(QStringLiteral("screen"));
        const QByteArray tag = id.toUtf8();
        QVERIFY2(s.values.value(QStringLiteral("width")).toInt() > 0, tag.constData());
        QVERIFY2(s.values.value(QStringLiteral("height")).toInt() > 0, tag.constData());
        QVERIFY2(s.values.value(QStringLiteral("depth_bits")).toInt() > 0, tag.constData());
        QVERIFY2(s.values.value(QStringLiteral("colour")).typeId() == QMetaType::Bool,
                 tag.constData());
        if (s.values.contains(QStringLiteral("diagonal_inches")))
            QVERIFY2(s.values.value(QStringLiteral("diagonal_inches")).toDouble() > 0.0,
                     tag.constData());
    });
}

void TestModels::storage()
{
    const QSet<QString> kinds = {QStringLiteral("hdd"), QStringLiteral("flash")};
    const QSet<QString> forms = {QStringLiteral("1.8in"), QStringLiteral("1in"),
                                 QStringLiteral("chip")};
    const QSet<QString> interfaces = {QStringLiteral("ata"), QStringLiteral("nand")};

    forEachModel([&](const Table &m, const QString &id) {
        const Table &s = m.children.value(QStringLiteral("storage"));
        const QByteArray tag = id.toUtf8();
        QVERIFY2(kinds.contains(s.values.value(QStringLiteral("kind")).toString()),
                 tag.constData());
        QVERIFY2(forms.contains(s.values.value(QStringLiteral("form_factor")).toString()),
                 tag.constData());
        QVERIFY2(interfaces.contains(s.values.value(QStringLiteral("interface")).toString()),
                 tag.constData());

        const QVariantList caps = s.values.value(QStringLiteral("capacities_gb")).toList();
        QVERIFY2(!caps.isEmpty(), tag.constData());
        for (int i = 0; i < caps.size(); ++i) {
            QVERIFY2(caps[i].toInt() > 0, tag.constData());
            if (i > 0)
                QVERIFY2(caps[i].toInt() > caps[i - 1].toInt(),
                         qPrintable(id + ": capacities not ascending"));
        }

        // Cross-checks between keys: flash is a chip, a disk is not.
        const bool flash =
            s.values.value(QStringLiteral("kind")).toString() == QLatin1String("flash");
        const bool chip =
            s.values.value(QStringLiteral("form_factor")).toString() == QLatin1String("chip");
        QVERIFY2(flash == chip, tag.constData());
    });
}

void TestModels::install()
{
    forEachModel([&](const Table &m, const QString &id) {
        const Table &i = m.children.value(QStringLiteral("install"));
        const QString method = i.values.value(QStringLiteral("method")).toString();
        const QByteArray tag = id.toUtf8();
        QVERIFY2(method == QLatin1String("partition") || method == QLatin1String("dfu"),
                 tag.constData());
        QVERIFY2(i.values.value(QStringLiteral("dual_boot_required")).typeId() == QMetaType::Bool,
                 tag.constData());
    });

    // Rule: the Classic is never installed without dual boot.
    const Table &classic =
        model(QStringLiteral("classic-6g")).children.value(QStringLiteral("install"));
    QCOMPARE(classic.values.value(QStringLiteral("method")).toString(), QStringLiteral("dfu"));
    QVERIFY(classic.values.value(QStringLiteral("dual_boot_required")).toBool());
}

void TestModels::variants()
{
    const Table &sources = m_doc.root.children.value(QStringLiteral("sources"));
    static const QRegularExpression keyRe(QStringLiteral("^[a-z0-9]+(-[a-z0-9]+)*$"));
    static const QRegularExpression numberRe(QStringLiteral("^[0-9A-Z]{4}$"));
    const QStringList variantFacts = {QStringLiteral("capacity_gb"), QStringLiteral("released"),
                                      QStringLiteral("apple_models")};
    QSet<QString> seenNumbers;

    forEachModel([&](const Table &m, const QString &id) {
        const Table &all = m.children.value(QStringLiteral("variant"));
        QVERIFY2(!all.children.isEmpty(), qPrintable(id + ": no variant"));

        QSet<int> capacities;
        for (const QVariant &v : m.children.value(QStringLiteral("storage"))
                                     .values.value(QStringLiteral("capacities_gb"))
                                     .toList())
            capacities.insert(v.toInt());

        for (auto it = all.children.cbegin(); it != all.children.cend(); ++it) {
            const Table &var = it.value();
            const QByteArray tag = (id + "/" + it.key()).toUtf8();
            QVERIFY2(keyRe.match(it.key()).hasMatch(), tag.constData());
            QVERIFY2(!var.values.value(QStringLiteral("name")).toString().isEmpty(),
                     tag.constData());
            QVERIFY2(!var.values.value(QStringLiteral("released")).toString().isEmpty(),
                     tag.constData());
            const int cap = var.values.value(QStringLiteral("capacity_gb")).toInt();
            QVERIFY2(capacities.contains(cap),
                     qPrintable(QString::fromUtf8(tag) + ": capacity not in capacities_gb"));

            const QVariantList numbers = var.values.value(QStringLiteral("apple_models")).toList();
            QVERIFY2(!numbers.isEmpty(), tag.constData());
            for (const QVariant &n : numbers) {
                QVERIFY2(numberRe.match(n.toString()).hasMatch(),
                         qPrintable(QString::fromUtf8(tag) + ": bad model number " + n.toString()));
                QVERIFY2(
                    !seenNumbers.contains(n.toString()),
                    qPrintable(QString::fromUtf8(tag) + ": model number twice: " + n.toString()));
                seenNumbers.insert(n.toString());
            }

            const QVariantList srcs = var.values.value(QStringLiteral("sources")).toList();
            QVERIFY2(!srcs.isEmpty(), tag.constData());
            for (const QVariant &s : srcs)
                QVERIFY2(sources.children.contains(s.toString()), tag.constData());

            QStringList toVerify;
            for (const QVariant &t : var.values.value(QStringLiteral("to_verify")).toList()) {
                QVERIFY2(variantFacts.contains(t.toString()), tag.constData());
                toVerify << t.toString();
            }
            // Same rule as for the facts of a model: one source is not confirmed.
            if (srcs.size() < 2)
                QVERIFY2(toVerify.contains(QStringLiteral("capacity_gb")), tag.constData());
        }
    });

    // Cases the code of the exact model relies on (detection.md section 8.4).
    const Table &classic =
        model(QStringLiteral("classic-6g")).children.value(QStringLiteral("variant"));
    QCOMPARE(classic.children.size(), 4);
    QCOMPARE(classic.children.value(QStringLiteral("120gb"))
                 .values.value(QStringLiteral("released"))
                 .toString(),
             QStringLiteral("late 2008"));
    QCOMPARE(classic.children.value(QStringLiteral("160gb-2007"))
                 .values.value(QStringLiteral("name"))
                 .toString(),
             classic.children.value(QStringLiteral("160gb-2009"))
                 .values.value(QStringLiteral("name"))
                 .toString());
}

void TestModels::colours()
{
    const Table &sources = m_doc.root.children.value(QStringLiteral("sources"));
    static const QRegularExpression keyRe(QStringLiteral("^[a-z0-9]+(-[a-z0-9]+)*$"));
    static const QRegularExpression hexRe(QStringLiteral("^#[0-9a-f]{6}$"));
    static const QRegularExpression numberRe(QStringLiteral("^[0-9A-Z]{4}$"));
    static const QRegularExpression suffixRe(QStringLiteral("^[0-9A-Z]{3}$"));
    const QStringList colourFacts = {QStringLiteral("apple_models"),
                                     QStringLiteral("serial_suffixes")};
    const auto strings = [](const Table &t, const char *key) {
        QStringList out;
        for (const QVariant &v : t.values.value(QLatin1String(key)).toList())
            out << v.toString();
        return out;
    };
    // An ending, and a model number, tell one colour of one model only.
    QSet<QString> seenEndings;
    QSet<QString> seenNumbers;

    forEachModel([&](const Table &m, const QString &id) {
        const Table &all = m.children.value(QStringLiteral("colour"));
        QVERIFY2(!all.children.isEmpty(), qPrintable(id + ": no colour"));

        // The model numbers of the variants and of the colours are the same
        // list: every variant number is in a colour, and every confirmed colour
        // number is in a variant.
        QSet<QString> colourNumbers;
        QSet<QString> colourNumbersAll;
        bool unconfirmedEnding = false;

        for (auto it = all.children.cbegin(); it != all.children.cend(); ++it) {
            const Table &c = it.value();
            const QString tag = id + QLatin1Char('/') + it.key();
            QVERIFY2(keyRe.match(it.key()).hasMatch(), qPrintable(tag));
            QVERIFY2(!c.values.value(QStringLiteral("name")).toString().isEmpty(), qPrintable(tag));
            QVERIFY2(hexRe.match(c.values.value(QStringLiteral("face")).toString()).hasMatch(),
                     qPrintable(tag + ": bad face"));
            QVERIFY2(hexRe.match(c.values.value(QStringLiteral("wheel")).toString()).hasMatch(),
                     qPrintable(tag + ": bad wheel"));

            const QStringList numbers = strings(c, "apple_models");
            const QStringList numbersOne = strings(c, "apple_models_unconfirmed");
            const QStringList endings = strings(c, "serial_suffixes");
            const QStringList endingsOne = strings(c, "serial_suffixes_unconfirmed");
            QVERIFY2(!numbers.isEmpty() && !endings.isEmpty(), qPrintable(tag));
            for (const QString &n : numbers + numbersOne) {
                QVERIFY2(numberRe.match(n).hasMatch(), qPrintable(tag + ": bad model number " + n));
                QVERIFY2(!seenNumbers.contains(n), qPrintable(tag + ": model number twice: " + n));
                seenNumbers.insert(n);
                colourNumbersAll.insert(n);
            }
            for (const QString &n : numbers)
                colourNumbers.insert(n);
            for (const QString &s : endings + endingsOne) {
                QVERIFY2(suffixRe.match(s).hasMatch(), qPrintable(tag + ": bad ending " + s));
                QVERIFY2(!seenEndings.contains(s), qPrintable(tag + ": ending twice: " + s));
                seenEndings.insert(s);
            }
            unconfirmedEnding = unconfirmedEnding || !endingsOne.isEmpty();

            const QVariantList srcs = c.values.value(QStringLiteral("sources")).toList();
            QVERIFY2(srcs.size() >= 2, qPrintable(tag + ": a colour needs two sources"));
            for (const QVariant &s : srcs)
                QVERIFY2(sources.children.contains(s.toString()), qPrintable(tag));

            // What was found in one source only must be said.
            const QStringList toVerify = strings(c, "to_verify");
            for (const QString &t : toVerify)
                QVERIFY2(colourFacts.contains(t), qPrintable(tag + ": unknown to_verify " + t));
            QCOMPARE(toVerify.contains(QStringLiteral("apple_models")), !numbersOne.isEmpty());
            QCOMPARE(toVerify.contains(QStringLiteral("serial_suffixes")), !endingsOne.isEmpty());
        }

        QSet<QString> variantNumbers;
        for (const Table &var : m.children.value(QStringLiteral("variant")).children)
            for (const QString &n : strings(var, "apple_models"))
                variantNumbers.insert(n);
        for (const QString &n : variantNumbers)
            QVERIFY2(colourNumbersAll.contains(n),
                     qPrintable(id + ": variant number in no colour: " + n));
        for (const QString &n : colourNumbers)
            QVERIFY2(variantNumbers.contains(n),
                     qPrintable(id + ": confirmed colour number in no variant: " + n));

        // The fact of the model says it when an ending is in one source only.
        if (unconfirmedEnding)
            QVERIFY2(
                strings(m, "to_verify").contains(QStringLiteral("serial_suffixes")),
                qPrintable(id + ": unconfirmed ending, but serial_suffixes is not in to_verify"));
    });

    // Cases the colour of the card relies on (home-screen.md, D71).
    const auto colourKeys = [&](const char *id) {
        return model(QLatin1String(id)).children.value(QStringLiteral("colour")).children.keys();
    };
    QCOMPARE(colourKeys("classic-6g"),
             (QStringList{QStringLiteral("black"), QStringLiteral("silver")}));
    QCOMPARE(colourKeys("mini-1g"),
             (QStringList{QStringLiteral("blue"), QStringLiteral("gold"), QStringLiteral("green"),
                          QStringLiteral("pink"), QStringLiteral("silver")}));
    QCOMPARE(colourKeys("mini-2g"),
             (QStringList{QStringLiteral("blue"), QStringLiteral("green"), QStringLiteral("pink"),
                          QStringLiteral("silver")}));
    // The ending that the two sources do not agree on is left out.
    QVERIFY(!seenEndings.contains(QStringLiteral("V9V")));
    QVERIFY(seenEndings.size() > 100);
}

void TestModels::factSources()
{
    const Table &sources = m_doc.root.children.value(QStringLiteral("sources"));

    forEachModel([&](const Table &m, const QString &id) {
        const Table &fs = m.children.value(QStringLiteral("sources"));
        const QStringList toVerify = [&] {
            QStringList out;
            for (const QVariant &v : m.values.value(QStringLiteral("to_verify")).toList())
                out << v.toString();
            return out;
        }();

        for (const QString &fact : kFactNames) {
            QVERIFY2(fs.values.contains(fact),
                     qPrintable(QStringLiteral("%1: sources.%2 missing").arg(id, fact)));
            const QVariantList list = fs.values.value(fact).toList();
            QVERIFY2(!list.isEmpty(),
                     qPrintable(QStringLiteral("%1: sources.%2 is empty").arg(id, fact)));
            for (const QVariant &v : list)
                QVERIFY2(sources.children.contains(v.toString()),
                         qPrintable(QStringLiteral("%1: %2 points to undeclared source %3")
                                        .arg(id, fact, v.toString())));
            // A fact with fewer than two sources is not confirmed, so it must be listed.
            if (list.size() < 2)
                QVERIFY2(toVerify.contains(fact),
                         qPrintable(QStringLiteral("%1: %2 has one source and is not in to_verify")
                                        .arg(id, fact)));
        }
        // No unknown fact name hiding in the table.
        for (auto it = fs.values.cbegin(); it != fs.values.cend(); ++it)
            QVERIFY2(kFactNames.contains(it.key()),
                     qPrintable(QStringLiteral("%1: unknown fact %2").arg(id, it.key())));
    });
}

void TestModels::toVerifyEntries()
{
    forEachModel([&](const Table &m, const QString &id) {
        for (const QVariant &v : m.values.value(QStringLiteral("to_verify")).toList())
            QVERIFY2(
                kFactNames.contains(v.toString()),
                qPrintable(
                    QStringLiteral("%1: to_verify has unknown fact %2").arg(id, v.toString())));
    });
}

QTEST_GUILESS_MAIN(TestModels)
#include "tst_models.moc"
