// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "settings.h"

#include "jsonwrite.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>

namespace tacetos::library {

namespace {

const QStringList kKnownKeys = {QStringLiteral("format"), QStringLiteral("genres"),
                                QStringLiteral("languages"), QStringLiteral("categories")};

bool isControl(QChar c)
{
    return c.unicode() < 32 || c.unicode() == 127;
}

// One entry against the table of section 9. `folder` is true for a genre or a language.
QString entryReason(const QString &name, bool folder)
{
    if (name.isEmpty() || name.toUcs4().size() > kNameMax)
        return name.isEmpty() ? QStringLiteral("empty") : QStringLiteral("too-long");
    for (const QChar c : name) {
        if (isControl(c))
            return QStringLiteral("bad-character");
        if (folder && QStringLiteral("/\\:*?\"<>|").contains(c))
            return QStringLiteral("bad-character");
        if (!folder && c == QLatin1Char(';'))
            return QStringLiteral("bad-character");
    }
    if (folder) {
        const auto edge = [](QChar c) { return c == QLatin1Char(' ') || c == QLatin1Char('.'); };
        if (edge(name.front()) || edge(name.back()))
            return QStringLiteral("bad-edge");
    } else if (name.front().isSpace() || name.back().isSpace()) {
        return QStringLiteral("bad-edge");
    }
    return {};
}

std::optional<SettingsProblem> validateList(const QString &key, const QStringList &names,
                                            bool folder)
{
    if (folder && names.isEmpty())
        return SettingsProblem{key, 0, QStringLiteral("none")};
    QSet<QString> seen;
    for (int i = 0; i < names.size(); ++i) {
        QString reason = entryReason(names.at(i), folder);
        if (reason.isEmpty() && seen.contains(names.at(i).toCaseFolded()))
            reason = QStringLiteral("duplicate");
        if (!reason.isEmpty())
            return SettingsProblem{key, i + 1, reason};
        seen.insert(names.at(i).toCaseFolded());
    }
    return std::nullopt;
}

QString settingsPath(const QString &root)
{
    return QDir(root).filePath(kSettingsFile);
}

// Reads one list key. Missing keeps `target` as it is; a wrong type or a non-string entry
// is a problem.
std::optional<SettingsProblem> readList(const QJsonObject &object, const QString &key,
                                        QStringList *target)
{
    if (!object.contains(key))
        return std::nullopt;
    const QJsonValue value = object.value(key);
    if (!value.isArray())
        return SettingsProblem{key, 0, QStringLiteral("wrong-type")};
    QStringList list;
    const QJsonArray array = value.toArray();
    for (int i = 0; i < array.size(); ++i) {
        if (!array.at(i).isString())
            return SettingsProblem{key, i + 1, QStringLiteral("wrong-type")};
        list.append(array.at(i).toString());
    }
    *target = list;
    return std::nullopt;
}

QByteArray listLine(const QString &key, const QStringList &names)
{
    QJsonArray array;
    for (const QString &name : names)
        array.append(name);
    return "  " + jsonScalar(key) + ": " + jsonValue(array, 1);
}

} // namespace

QString SettingsProblem::text() const
{
    QString out = key.isEmpty() ? reason : key;
    if (position > 0)
        out += QStringLiteral(" entry %1").arg(position);
    if (!key.isEmpty())
        out += QStringLiteral(": ") + reason;
    return out;
}

LibrarySettings LibrarySettings::defaults()
{
    LibrarySettings settings;
    settings.genres = {QStringLiteral("Rap"),   QStringLiteral("R&B"),    QStringLiteral("Afro"),
                       QStringLiteral("Latin"), QStringLiteral("Pop"),    QStringLiteral("Electro"),
                       QStringLiteral("Rock"),  QStringLiteral("Reggae"), QStringLiteral("OST"),
                       QStringLiteral("Other")};
    settings.languages = {QStringLiteral("FR"),   QStringLiteral("US"), QStringLiteral("UK"),
                          QStringLiteral("DE"),   QStringLiteral("ES"), QStringLiteral("IT"),
                          QStringLiteral("Other")};
    return settings;
}

LibrarySettings::LoadResult LibrarySettings::load(const QString &root)
{
    LoadResult result;
    result.settings = defaults();
    const auto broken = [&result](const SettingsProblem &problem) {
        result.status = Status::Broken;
        result.settings = defaults();
        result.problem = problem;
        return result;
    };

    const QString path = settingsPath(root);
    if (!QFileInfo::exists(path))
        return result;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return broken({QString(), 0, QStringLiteral("unreadable")});

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError)
        return broken({QString(), 0, QStringLiteral("not-json")});
    if (!document.isObject())
        return broken({QString(), 0, QStringLiteral("not-object")});
    const QJsonObject object = document.object();

    if (object.contains(QStringLiteral("format"))) {
        const QJsonValue format = object.value(QStringLiteral("format"));
        if (!format.isDouble())
            return broken({QStringLiteral("format"), 0, QStringLiteral("wrong-type")});
        if (format.toDouble() != 1)
            return broken({QStringLiteral("format"), 0, QStringLiteral("unsupported-format")});
    }

    LibrarySettings settings = defaults();
    if (auto problem = readList(object, QStringLiteral("genres"), &settings.genres))
        return broken(*problem);
    if (auto problem = readList(object, QStringLiteral("languages"), &settings.languages))
        return broken(*problem);
    if (auto problem = readList(object, QStringLiteral("categories"), &settings.categories))
        return broken(*problem);
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (!kKnownKeys.contains(it.key()))
            settings.unknown.insert(it.key(), it.value());
    }
    if (auto problem = validate(settings))
        return broken(*problem);

    result.status = Status::Loaded;
    result.settings = settings;
    return result;
}

bool LibrarySettings::save(const QString &root, const LibrarySettings &settings, QString *error)
{
    const auto fail = [error](const QString &text) {
        if (error)
            *error = text;
        return false;
    };
    if (auto problem = validate(settings))
        return fail(problem->text());
    if (!QFileInfo(root).isDir())
        return fail(QStringLiteral("root-missing"));

    QByteArray out = "{\n  \"format\": 1,\n";
    out += listLine(QStringLiteral("genres"), settings.genres) + ",\n";
    out += listLine(QStringLiteral("languages"), settings.languages) + ",\n";
    out += listLine(QStringLiteral("categories"), settings.categories);
    for (auto it = settings.unknown.begin(); it != settings.unknown.end(); ++it) {
        if (kKnownKeys.contains(it.key()))
            continue;
        out += ",\n  " + jsonScalar(it.key()) + ": " + jsonValue(it.value(), 1);
    }
    out += "\n}\n";

    QSaveFile file(settingsPath(root));
    if (!file.open(QIODevice::WriteOnly))
        return fail(file.errorString());
    if (file.write(out) != out.size())
        return fail(file.errorString());
    if (!file.commit())
        return fail(file.errorString());
    return true;
}

std::optional<SettingsProblem> LibrarySettings::validate(const LibrarySettings &settings)
{
    if (auto problem = validateList(QStringLiteral("genres"), settings.genres, true))
        return problem;
    if (auto problem = validateList(QStringLiteral("languages"), settings.languages, true))
        return problem;
    return validateList(QStringLiteral("categories"), settings.categories, false);
}

} // namespace tacetos::library
