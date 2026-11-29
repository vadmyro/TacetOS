// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "jsonwrite.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace tacetos::library {

QByteArray jsonScalar(const QJsonValue &value)
{
    // A one-element array gives the scalar between two brackets, with Qt's own escaping.
    const QByteArray wrapped = QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
    return wrapped.mid(1, wrapped.size() - 2);
}

QByteArray jsonValue(const QJsonValue &value, int indent)
{
    const QByteArray pad(2 * indent, ' ');
    const QByteArray inner(2 * (indent + 1), ' ');
    if (value.isArray()) {
        const QJsonArray array = value.toArray();
        if (array.isEmpty())
            return "[]";
        bool flat = true;
        for (const QJsonValue &item : array)
            flat = flat && !item.isArray() && !item.isObject();
        QByteArray out = "[";
        for (int i = 0; i < array.size(); ++i) {
            if (flat) {
                out += (i ? ", " : "") + jsonValue(array.at(i), indent + 1);
            } else {
                out += (i ? ",\n" : "\n") + inner + jsonValue(array.at(i), indent + 1);
            }
        }
        out += flat ? "]" : "\n" + pad + "]";
        return out;
    }
    if (value.isObject()) {
        const QJsonObject object = value.toObject();
        if (object.isEmpty())
            return "{}";
        QByteArray out = "{";
        bool first = true;
        for (auto it = object.begin(); it != object.end(); ++it) {
            out += (first ? "\n" : ",\n") + inner + jsonScalar(it.key()) + ": " +
                   jsonValue(it.value(), indent + 1);
            first = false;
        }
        return out + "\n" + pad + "}";
    }
    return jsonScalar(value);
}

} // namespace tacetos::library
