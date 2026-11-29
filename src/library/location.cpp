// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "location.h"

#include "jsonwrite.h"
#include "skeleton.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTemporaryFile>

namespace tacetos::library {

namespace {

#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
constexpr Qt::CaseSensitivity kPathCase = Qt::CaseInsensitive;
#else
constexpr Qt::CaseSensitivity kPathCase = Qt::CaseSensitive;
#endif

bool samePath(const QString &a, const QString &b)
{
    return QString::compare(a, b, kPathCase) == 0;
}

// `path` is `parent` or below it. Both are cleaned and absolute.
bool isSameOrInside(const QString &path, const QString &parent)
{
    if (samePath(path, parent))
        return true;
    const QString prefix = parent.endsWith(QLatin1Char('/')) ? parent : parent + QLatin1Char('/');
    return path.startsWith(prefix, kPathCase);
}

bool canWriteIn(const QString &path)
{
    QTemporaryFile file(QDir(path).filePath(QStringLiteral(".tacetos-test-XXXXXX")));
    return file.open();
}

// Not empty, and none of the entries of the library inside.
bool holdsOnlyOtherFiles(const QString &path)
{
    const QDir dir(path);
    if (dir.isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System))
        return false;
    for (const QString &name : entryNames()) {
        if (QFileInfo::exists(dir.filePath(name)))
            return false;
    }
    return true;
}

} // namespace

QString libraryStateName(LibraryState state)
{
    switch (state) {
    case LibraryState::NotSet:
        return QStringLiteral("not-set");
    case LibraryState::Unavailable:
        return QStringLiteral("unavailable");
    case LibraryState::Ready:
        break;
    }
    return QStringLiteral("ready");
}

QString locationFilePath(const QString &dataFolder)
{
    return QDir(dataFolder).filePath(kLocationFile);
}

QString cleanRoot(const QString &path)
{
    if (path.isEmpty())
        return {};
    return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}

LocationLoad loadLocation(const QString &dataFolder)
{
    LocationLoad result;
    QFile file(locationFilePath(dataFolder));
    if (!file.exists())
        return result;
    if (!file.open(QIODevice::ReadOnly)) {
        result.reason = QStringLiteral("unreadable");
        return result;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        result.reason = QStringLiteral("not-json");
        return result;
    }
    const QJsonObject object = document.object();
    if (!document.isObject() || object.value(QStringLiteral("format")).toDouble(-1) != 1) {
        result.reason = QStringLiteral("unsupported-format");
        return result;
    }
    const QJsonValue folder = object.value(QStringLiteral("folder"));
    if (!folder.isString() || folder.toString().isEmpty()) {
        result.reason = QStringLiteral("no-folder");
        return result;
    }
    result.folder = folder.toString();
    return result;
}

bool saveLocation(const QString &dataFolder, const QString &folder, QString *error)
{
    const auto fail = [error](const QString &text) {
        if (error)
            *error = text;
        return false;
    };
    const QString path = locationFilePath(dataFolder);
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return fail(QStringLiteral("cannot create folder"));
    const QByteArray out =
        "{\n  \"format\": 1,\n  \"folder\": " + jsonScalar(cleanRoot(folder)) + "\n}\n";
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(out) != out.size() || !file.commit())
        return fail(file.errorString());
    return true;
}

void removeCacheFiles(const QString &dataFolder)
{
    const QString path = QDir(dataFolder).filePath(kCacheFile);
    QFile::remove(path);
    QFile::remove(path + QStringLiteral("-wal"));
    QFile::remove(path + QStringLiteral("-shm"));
}

LibraryStatus libraryStatus(const QString &dataFolder)
{
    LibraryStatus status;
    const LocationLoad load = loadLocation(dataFolder);
    status.reason = load.reason;
    if (load.folder.isEmpty())
        return status;
    status.folder = load.folder;
    status.state = QFileInfo(load.folder).isDir() ? LibraryState::Ready : LibraryState::Unavailable;
    return status;
}

QString folderRefusalName(FolderRefusal refusal)
{
    switch (refusal) {
    case FolderRefusal::None:
        return QStringLiteral("none");
    case FolderRefusal::Missing:
        return QStringLiteral("missing");
    case FolderRefusal::ReadOnly:
        return QStringLiteral("read-only");
    case FolderRefusal::TooBroad:
        return QStringLiteral("too-broad");
    case FolderRefusal::AppData:
        return QStringLiteral("app-data");
    case FolderRefusal::OnIpod:
        break;
    }
    return QStringLiteral("on-ipod");
}

FolderCheck checkFolder(const FolderContext &context, const QString &path)
{
    const auto refuse = [](FolderRefusal refusal) {
        return FolderCheck{FolderVerdict::Refused, refusal};
    };
    const QString root = cleanRoot(path);

    if (root.isEmpty() || !QFileInfo(root).isDir())
        return refuse(FolderRefusal::Missing);
    if (!canWriteIn(root))
        return refuse(FolderRefusal::ReadOnly);

    const QString home = context.homeFolder.isEmpty() ? QDir::homePath() : context.homeFolder;
    if (QDir(root).isRoot() || samePath(root, cleanRoot(home)))
        return refuse(FolderRefusal::TooBroad);

    const QString data = cleanRoot(context.dataFolder);
    if (!data.isEmpty() && (isSameOrInside(root, data) || isSameOrInside(data, root)))
        return refuse(FolderRefusal::AppData);

    for (const QString &mount : context.ipodMounts) {
        if (!mount.isEmpty() && isSameOrInside(root, cleanRoot(mount)))
            return refuse(FolderRefusal::OnIpod);
    }

    FolderCheck check;
    if (holdsOnlyOtherFiles(root))
        check.verdict = FolderVerdict::NeedsConfirmation;
    return check;
}

ChooseResult chooseFolder(const FolderContext &context, const QString &path, bool confirmed)
{
    ChooseResult result;
    result.check = checkFolder(context, path);
    if (result.check.verdict == FolderVerdict::Refused)
        return result;
    if (result.check.verdict == FolderVerdict::NeedsConfirmation && !confirmed)
        return result;

    const QString root = cleanRoot(path);
    const QString oldRoot = loadLocation(context.dataFolder).folder;

    // The genres and languages of the folder: when its `Library.json` cannot be used only
    // the entries are made, and the sort is refused later with the reason.
    const LibrarySettings::LoadResult settings = LibrarySettings::load(root);
    SkeletonResult skeleton;
    if (settings.status == LibrarySettings::Status::Broken) {
        result.settingsReason = settings.problem.text();
        skeleton = createEntries(root);
    } else {
        skeleton = createSkeleton(root, settings.settings);
    }
    if (!skeleton.ok) {
        result.error = skeleton.error;
        return result;
    }
    if (!saveLocation(context.dataFolder, root, &result.error))
        return result;
    if (oldRoot.isEmpty() || !samePath(cleanRoot(oldRoot), root))
        removeCacheFiles(context.dataFolder);

    result.applied = true;
    result.root = root;
    return result;
}

} // namespace tacetos::library
