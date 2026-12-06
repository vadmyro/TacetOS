// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "models.h"

#include <QRegularExpression>
#include <QSet>

namespace tacetos::device {

namespace {

// Reads usb.<key>. A missing key or an empty list gives an empty result.
bool readUsbList(const TomlTable &usb, const QString &key, const QString &modelId, QStringList *out,
                 QString *error)
{
    static const QRegularExpression usbRe(QStringLiteral("^[0-9a-f]{4}:[0-9a-f]{4}$"));
    for (const QVariant &v : usb.values.value(key).toList()) {
        const QString id = v.toString();
        if (!usbRe.match(id).hasMatch()) {
            *error = QStringLiteral("%1: bad usb id '%2' in usb.%3").arg(modelId, id, key);
            return false;
        }
        out->append(id);
    }
    return true;
}

// Reads a list of strings, each of which must match `re`, in upper case.
bool readUpperList(const QVariant &value, const QRegularExpression &re, const QString &what,
                   QStringList *out, QString *error)
{
    for (const QVariant &v : value.toList()) {
        const QString item = v.toString().trimmed().toUpper();
        if (!re.match(item).hasMatch()) {
            *error = QStringLiteral("%1: bad value '%2'").arg(what, v.toString());
            return false;
        }
        out->append(item);
    }
    return true;
}

bool readColours(const TomlTable &colours, const QString &modelId, QList<ModelColour> *out,
                 QString *error)
{
    static const QRegularExpression hexRe(QStringLiteral("^#[0-9a-f]{6}$"));
    static const QRegularExpression numberRe(QStringLiteral("^[0-9A-Z]{4}$"));
    static const QRegularExpression suffixRe(QStringLiteral("^[0-9A-Z]{3}$"));
    for (auto it = colours.children.cbegin(); it != colours.children.cend(); ++it) {
        const TomlTable &t = it.value();
        ModelColour c;
        c.key = it.key();
        const QString where = QStringLiteral("%1 colour %2").arg(modelId, c.key);
        c.name = t.values.value(QStringLiteral("name")).toString();
        c.face = t.values.value(QStringLiteral("face")).toString();
        c.wheel = t.values.value(QStringLiteral("wheel")).toString();
        if (c.name.isEmpty() || !hexRe.match(c.face).hasMatch() ||
            !hexRe.match(c.wheel).hasMatch()) {
            *error = QStringLiteral("%1: bad name, face or wheel").arg(where);
            return false;
        }
        if (!readUpperList(t.values.value(QStringLiteral("apple_models")), numberRe,
                           where + QStringLiteral(" apple_models"), &c.appleModels, error) ||
            !readUpperList(t.values.value(QStringLiteral("apple_models_unconfirmed")), numberRe,
                           where + QStringLiteral(" apple_models_unconfirmed"),
                           &c.appleModelsUnconfirmed, error) ||
            !readUpperList(t.values.value(QStringLiteral("serial_suffixes")), suffixRe,
                           where + QStringLiteral(" serial_suffixes"), &c.serialSuffixes, error) ||
            !readUpperList(t.values.value(QStringLiteral("serial_suffixes_unconfirmed")), suffixRe,
                           where + QStringLiteral(" serial_suffixes_unconfirmed"),
                           &c.serialSuffixesUnconfirmed, error))
            return false;
        out->append(c);
    }
    return true;
}

} // namespace

ModelList modelsFromDocument(const TomlDocument &doc)
{
    ModelList list;
    if (!doc.error.isEmpty()) {
        list.error = doc.error;
        return list;
    }

    QSet<QString> seen;
    for (const TomlTable &table : doc.models) {
        Model m;
        m.id = table.values.value(QStringLiteral("id")).toString();
        if (m.id.isEmpty()) {
            list.error = QStringLiteral("a [[model]] has no id");
            return list;
        }
        if (seen.contains(m.id)) {
            list.error = QStringLiteral("%1: id used twice").arg(m.id);
            return list;
        }
        seen.insert(m.id);
        m.family = table.values.value(QStringLiteral("family")).toString();
        m.name = table.values.value(QStringLiteral("name")).toString();
        m.bootloaderTarget = table.values.value(QStringLiteral("bootloader_target")).toString();
        const QVariant folder = table.values.value(QStringLiteral("firmware_folder"));
        if (folder.isValid()) {
            static const QRegularExpression folderRe(QStringLiteral("^\\.[A-Za-z0-9_-]+$"));
            if (!folderRe.match(folder.toString()).hasMatch()) {
                list.error =
                    QStringLiteral("%1: bad firmware_folder '%2'").arg(m.id, folder.toString());
                return list;
            }
            m.firmwareFolder = folder.toString();
        }

        const TomlTable usb = table.children.value(QStringLiteral("usb"));
        if (!readUsbList(usb, QStringLiteral("normal"), m.id, &m.usbNormal, &list.error) ||
            !readUsbList(usb, QStringLiteral("disk_mode"), m.id, &m.usbDiskMode, &list.error) ||
            !readUsbList(usb, QStringLiteral("dfu"), m.id, &m.usbDfu, &list.error))
            return list;

        const TomlTable screen = table.children.value(QStringLiteral("screen"));
        const int width = screen.values.value(QStringLiteral("width")).toInt();
        const int height = screen.values.value(QStringLiteral("height")).toInt();
        if (width > 0 && height > 0)
            m.screen =
                ModelScreen{width, height, screen.values.value(QStringLiteral("colour")).toBool()};

        const TomlTable variants = table.children.value(QStringLiteral("variant"));
        for (auto it = variants.children.cbegin(); it != variants.children.cend(); ++it) {
            Variant v;
            v.key = it.key();
            v.name = it.value().values.value(QStringLiteral("name")).toString();
            v.capacityGb = it.value().values.value(QStringLiteral("capacity_gb")).toInt();
            v.released = it.value().values.value(QStringLiteral("released")).toString();
            for (const QVariant &number :
                 it.value().values.value(QStringLiteral("apple_models")).toList())
                v.appleModels.append(number.toString().trimmed().toUpper());
            m.variants.append(v);
        }
        if (!readColours(table.children.value(QStringLiteral("colour")), m.id, &m.colours,
                         &list.error))
            return list;
        list.models.append(m);
    }
    return list;
}

QStringList firmwareFolders(const QList<Model> &models)
{
    QStringList folders;
    for (const Model &m : models) {
        if (m.firmwareFolder.compare(kFirmwareFolder, Qt::CaseInsensitive) != 0 &&
            !folders.contains(m.firmwareFolder, Qt::CaseInsensitive))
            folders << m.firmwareFolder;
    }
    folders << QString(kFirmwareFolder);
    return folders;
}

ModelList loadModels(const QString &path)
{
    return modelsFromDocument(parseTomlFile(path));
}

ColourMatch colourFromSerial(const QList<Model> &models, const QString &serial,
                             const QString &modelId)
{
    const QString clean = serial.trimmed().toUpper();
    ColourMatch best;
    if (clean.size() < 3)
        return best;
    const QString suffix = clean.right(3);

    for (const Model &m : models) {
        if (!modelId.isEmpty() && m.id != modelId)
            continue;
        for (const ModelColour &c : m.colours) {
            const bool confirmed = c.serialSuffixes.contains(suffix);
            if (!confirmed && !c.serialSuffixesUnconfirmed.contains(suffix))
                continue;
            if (!best.isValid() || (confirmed && !best.confirmed))
                best = ColourMatch{m.id, c.key, confirmed};
        }
    }
    return best;
}

UsbMatch matchUsbId(const QList<Model> &models, const QString &usbId)
{
    const QString id = usbId.trimmed().toLower();
    bool inNormal = false;
    bool inDfu = false;
    UsbMatch match;

    for (const Model &m : models) {
        const bool normal = m.usbNormal.contains(id) || m.usbDiskMode.contains(id);
        const bool dfu = m.usbDfu.contains(id);
        if (!normal && !dfu)
            continue;
        inNormal = inNormal || normal;
        inDfu = inDfu || dfu;
        match.candidates.append(m.id);
    }

    if (inNormal && inDfu)
        match.mode = UsbMode::Other;
    else if (inNormal)
        match.mode = UsbMode::Normal;
    else if (inDfu)
        match.mode = UsbMode::Dfu;
    return match;
}

} // namespace tacetos::device
