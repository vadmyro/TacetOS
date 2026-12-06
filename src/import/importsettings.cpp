// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "importsettings.h"

#include "importconstants.h"
#include "jsonwrite.h"
#include "location.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace tacetos::import {

namespace {

#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
constexpr Qt::CaseSensitivity kPathCase = Qt::CaseInsensitive;
#else
constexpr Qt::CaseSensitivity kPathCase = Qt::CaseSensitive;
#endif

} // namespace

QString importModeName(ImportMode mode)
{
    return mode == ImportMode::Move ? QStringLiteral("move") : QStringLiteral("copy");
}

QString importSettingsPath(const QString &dataFolder)
{
    return QDir(dataFolder).filePath(kImportSettingsFile);
}

ImportSettingsLoad loadImportSettings(const QString &dataFolder)
{
    ImportSettingsLoad load;
    QFile file(importSettingsPath(dataFolder));
    if (!file.exists())
        return load;
    if (!file.open(QIODevice::ReadOnly)) {
        load.reason = QStringLiteral("cannot be read");
        return load;
    }
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        load.reason = QStringLiteral("not a JSON object");
        return load;
    }
    const QJsonObject object = document.object();
    if (object.value(QStringLiteral("format")) != QJsonValue(1)) {
        load.reason = QStringLiteral("format is not 1");
        return load;
    }
    ImportSettings settings;
    const QJsonValue mode = object.value(QStringLiteral("mode"));
    if (!mode.isUndefined()) {
        if (mode == QJsonValue(QStringLiteral("copy"))) {
            settings.mode = ImportMode::Copy;
        } else if (mode == QJsonValue(QStringLiteral("move"))) {
            settings.mode = ImportMode::Move;
        } else {
            load.reason = QStringLiteral("mode is not copy or move");
            return load;
        }
    }
    const QJsonValue watched = object.value(QStringLiteral("watched"));
    if (!watched.isUndefined()) {
        if (!watched.isString()) {
            load.reason = QStringLiteral("watched is not a string");
            return load;
        }
        settings.watched = library::cleanRoot(watched.toString());
    }
    load.settings = settings;
    return load;
}

bool saveImportSettings(const QString &dataFolder, const ImportSettings &settings, QString *error)
{
    const auto fail = [error](const QString &text) {
        if (error)
            *error = text;
        return false;
    };
    const QString path = importSettingsPath(dataFolder);
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return fail(QStringLiteral("cannot create folder"));
    const QByteArray out =
        "{\n  \"format\": 1,\n  \"mode\": " + library::jsonScalar(importModeName(settings.mode)) +
        ",\n  \"watched\": " + library::jsonScalar(library::cleanRoot(settings.watched)) + "\n}\n";
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(out) != out.size() || !file.commit())
        return fail(file.errorString());
    return true;
}

QString watchedRefusalName(WatchedRefusal refusal)
{
    switch (refusal) {
    case WatchedRefusal::None:
        return QStringLiteral("none");
    case WatchedRefusal::Missing:
        return QStringLiteral("missing");
    case WatchedRefusal::ReadOnly:
        return QStringLiteral("read-only");
    case WatchedRefusal::TooBroad:
        return QStringLiteral("too-broad");
    case WatchedRefusal::AppData:
        return QStringLiteral("app-data");
    case WatchedRefusal::InsideLibrary:
        return QStringLiteral("inside-library");
    case WatchedRefusal::OnIpod:
        break;
    }
    return QStringLiteral("on-ipod");
}

bool isSameOrInside(const QString &path, const QString &parent)
{
    const QString a = library::cleanRoot(path);
    const QString b = library::cleanRoot(parent);
    if (a.isEmpty() || b.isEmpty())
        return false;
    if (QString::compare(a, b, kPathCase) == 0)
        return true;
    const QString prefix = b.endsWith(QLatin1Char('/')) ? b : b + QLatin1Char('/');
    return a.startsWith(prefix, kPathCase);
}

bool pathsOverlap(const QString &path, const QString &other)
{
    return isSameOrInside(path, other) || isSameOrInside(other, path);
}

WatchedRefusal checkWatchedFolder(const WatchedContext &context, const QString &path)
{
    // Checks 1 to 4 and 6 are those of the library folder (library.md section 2), whose
    // order puts `on-ipod` last: `inside-library` goes in between.
    library::FolderContext folder;
    folder.dataFolder = context.dataFolder;
    folder.ipodMounts = context.ipodMounts;
    folder.homeFolder = context.homeFolder;
    const library::FolderCheck check = library::checkFolder(folder, path);
    switch (check.refusal) {
    case library::FolderRefusal::Missing:
        return WatchedRefusal::Missing;
    case library::FolderRefusal::ReadOnly:
        return WatchedRefusal::ReadOnly;
    case library::FolderRefusal::TooBroad:
        return WatchedRefusal::TooBroad;
    case library::FolderRefusal::AppData:
        return WatchedRefusal::AppData;
    case library::FolderRefusal::None:
    case library::FolderRefusal::OnIpod:
        break;
    }
    if (!context.root.isEmpty() && pathsOverlap(QFileInfo(path).absoluteFilePath(), context.root))
        return WatchedRefusal::InsideLibrary;
    if (check.refusal == library::FolderRefusal::OnIpod)
        return WatchedRefusal::OnIpod;
    return WatchedRefusal::None;
}

} // namespace tacetos::import
