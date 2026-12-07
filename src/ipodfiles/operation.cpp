// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "operation.h"

#include "entries.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QSet>
#include <algorithm>
#include <fatnames.h>
#include <syncconstants.h>

namespace tacetos::ipodfiles {

namespace {

constexpr auto kAll = QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot;

QString text(const char *source)
{
    return QCoreApplication::translate("IpodFiles", source);
}

QString join(const QString &parent, const QString &name)
{
    return parent.isEmpty() ? name : parent + QLatin1Char('/') + name;
}

QString nameOf(const QString &path)
{
    return path.section(QLatin1Char('/'), -1);
}

QString parentOf(const QString &path)
{
    const qsizetype slash = path.lastIndexOf(QLatin1Char('/'));
    return slash < 0 ? QString() : path.left(slash);
}

bool within(const QString &path, const QString &folder)
{
    return path.compare(folder, Qt::CaseInsensitive) == 0 ||
           path.startsWith(folder + QLatin1Char('/'), Qt::CaseInsensitive);
}

bool isRealDir(const QFileInfo &info)
{
    return info.isDir() && !info.isSymLink();
}

} // namespace

QStringList outermost(const QStringList &paths)
{
    QStringList kept;
    for (const QString &path : paths) {
        const bool inside = std::any_of(paths.begin(), paths.end(), [&](const QString &other) {
            return other != path && within(path, other);
        });
        if (!inside && !kept.contains(path))
            kept.append(path);
    }
    return kept;
}

namespace {

class Check
{
public:
    Check(const FilesOperation &operation, const FilesVolume &volume)
        : m_op(operation), m_volume(volume)
    {
        m_out.kind = operation.kind;
    }

    OperationCheck run()
    {
        if (m_volume.syncRunning)
            refuse(Refusal::SyncRunning,
                   text("A sync is running. Files can be changed again when it ends."));
        else if (m_volume.busy)
            refuse(Refusal::Busy, text("Wait for the current change to end."));
        else
            dispatch();
        if (!m_out.ok()) {
            m_out.moves.clear();
            m_out.removeFiles.clear();
            m_out.removeFolders.clear();
            m_out.plan = {};
        }
        return m_out;
    }

private:
    bool refuse(Refusal refusal, const QString &message)
    {
        m_out.refusal = refusal;
        m_out.message = message;
        return false;
    }

    QString abs(const QString &relative) const
    {
        return relative.isEmpty() ? m_volume.mountPoint
                                  : QDir(m_volume.mountPoint).filePath(relative);
    }

    EntryKind kindOf(const QString &path) const { return classify(path, m_volume.firmwareFolders); }

    // False, with the refusal, when `path` cannot be changed. `itself` is false for a folder
    // that only gets or loses content.
    bool changeable(const QString &path, bool itself)
    {
        const EntryKind kind = kindOf(path);
        if (kind == EntryKind::Firmware)
            return refuse(Refusal::FirmwareName, text("This name is used by the iPod."));
        if (kind == EntryKind::Protected || (itself && kind == EntryKind::AreaFolder)) {
            const QString top = path.section(QLatin1Char('/'), 0, 0);
            m_out.role = kind == EntryKind::AreaFolder ? QStringLiteral("area-folder")
                         : top.compare(QLatin1String("iPod_Control"), Qt::CaseInsensitive) == 0
                             ? QStringLiteral("apple-folder")
                             : QStringLiteral("system-folder");
            return refuse(
                Refusal::Protected,
                text("%1 is used by the iPod and cannot be changed here.").arg(nameOf(path)));
        }
        return true;
    }

    bool there(const QString &path)
    {
        const QFileInfo info(abs(path));
        if (info.exists() || info.isSymLink())
            return true;
        return refuse(Refusal::Gone, text("%1 is no longer on the iPod.").arg(nameOf(path)));
    }

    bool folderThere(const QString &path)
    {
        if (QFileInfo(abs(path)).isDir())
            return true;
        return refuse(Refusal::Gone, text("%1 is no longer on the iPod.").arg(nameOf(path)));
    }

    // The name in `folder` that is `name` without regard to letter case, empty when none.
    QString found(const QString &folder, const QString &name) const
    {
        const QStringList names = QDir(abs(folder)).entryList(kAll);
        if (names.contains(name))
            return name;
        for (const QString &other : names) {
            if (other.compare(name, Qt::CaseInsensitive) == 0)
                return other;
        }
        return {};
    }

    bool goodName(const QString &name)
    {
        const QString problem = nameProblemText(name);
        return problem.isEmpty() || refuse(Refusal::BadName, problem);
    }

    void dispatch()
    {
        switch (m_op.kind) {
        case OperationKind::NewFolder:
            newFolder();
            break;
        case OperationKind::Rename:
            rename();
            break;
        case OperationKind::Move:
            if (changeable(m_op.target, false) && folderThere(m_op.target))
                move(outermost(m_op.entries));
            break;
        case OperationKind::Delete:
            remove();
            break;
        case OperationKind::CopyIn:
            copyIn();
            break;
        }
    }

    void newFolder()
    {
        const QString path = join(m_op.target, m_op.name);
        if (!changeable(m_op.target, false) || !folderThere(m_op.target) || !goodName(m_op.name) ||
            !changeable(path, false))
            return;
        if (!found(m_op.target, m_op.name).isEmpty()) {
            refuse(Refusal::Exists, text("An item with this name is already here."));
            return;
        }
        m_out.plan.folders.append(path);
        m_out.entries = 1;
        m_out.folders = 1;
    }

    void rename()
    {
        const QString from = m_op.entries.value(0);
        if (!changeable(from, true) || !there(from) || !goodName(m_op.name))
            return;
        const QString to = join(parentOf(from), m_op.name);
        if (!changeable(to, false))
            return;
        if (to == from)
            return;
        const bool caseOnly = nameOf(from).compare(m_op.name, Qt::CaseInsensitive) == 0;
        if (!caseOnly && !found(parentOf(from), m_op.name).isEmpty()) {
            refuse(Refusal::Exists, text("An item with this name is already here."));
            return;
        }
        addMove(from, to);
    }

    void addMove(const QString &from, const QString &to)
    {
        m_out.moves.append({from, to});
        ++m_out.entries;
        isRealDir(QFileInfo(abs(from))) ? ++m_out.folders : ++m_out.files;
    }

    // Section 6.3. The target folder is already checked.
    bool move(const QStringList &entries)
    {
        for (const QString &from : entries) {
            if (!changeable(from, true) || !there(from))
                return false;
            if (isRealDir(QFileInfo(abs(from))) && within(m_op.target, from))
                return refuse(Refusal::IntoItself, text("A folder cannot go into itself."));
            if (parentOf(from).compare(m_op.target, Qt::CaseInsensitive) == 0)
                continue;
            const QString name = nameOf(from);
            const QString to = join(m_op.target, name);
            if (!changeable(to, false))
                return false;
            if (!found(m_op.target, name).isEmpty() || m_taken.contains(name.toCaseFolded())) {
                const QString folder =
                    m_op.target.isEmpty() ? text("the iPod") : nameOf(m_op.target);
                return refuse(Refusal::Exists, text("%1 is already in %2.").arg(name, folder));
            }
            m_taken.insert(name.toCaseFolded());
            addMove(from, to);
        }
        return true;
    }

    void remove()
    {
        for (const QString &path : outermost(m_op.entries)) {
            if (!changeable(path, true) || !there(path))
                return;
            ++m_out.entries;
            walkRemoval(path);
        }
        std::stable_sort(m_out.removeFolders.begin(), m_out.removeFolders.end(),
                         [](const QString &a, const QString &b) {
                             return a.count(QLatin1Char('/')) > b.count(QLatin1Char('/'));
                         });
    }

    void walkRemoval(const QString &path)
    {
        const QFileInfo info(abs(path));
        if (!isRealDir(info)) {
            m_out.removeFiles.append(path);
            ++m_out.files;
            if (!info.isSymLink())
                m_out.bytes += info.size();
            return;
        }
        m_out.removeFolders.append(path);
        ++m_out.folders;
        for (const QString &name : QDir(abs(path)).entryList(kAll, QDir::Name))
            walkRemoval(join(path, name));
    }

    void copyIn()
    {
        if (!changeable(m_op.target, false) || !folderThere(m_op.target))
            return;
        const QString root = QDir(m_volume.mountPoint).canonicalPath();
        QStringList inside; // sources of this iPod: moves, not copies
        for (const QString &source : m_op.sources) {
            const QFileInfo info(QDir::cleanPath(source));
            const QString folder = info.dir().canonicalPath();
            const QString real =
                folder.isEmpty() ? info.absoluteFilePath() : QDir(folder).filePath(info.fileName());
            if (!root.isEmpty() && real.startsWith(root + QLatin1Char('/'))) {
                inside.append(real.mid(root.size() + 1));
                continue;
            }
            // The iPod, or a folder that holds it, cannot be copied onto itself.
            if (!root.isEmpty() && (real == root || root.startsWith(real + QLatin1Char('/')))) {
                refuse(Refusal::IntoItself, text("A folder cannot go into itself."));
                return;
            }
            if (!copyEntry(info, m_op.target, true))
                return;
        }
        if (!move(outermost(inside)))
            return;
        if (m_out.moves.isEmpty() && m_out.plan.folders.isEmpty() && m_files == 0 &&
            !m_out.skipped.isEmpty()) {
            // The window adds the reasons of `skipped`.
            refuse(Refusal::Nothing, text("Nothing can be copied:"));
            return;
        }
        const qint64 cluster =
            m_volume.clusterSize > 0 ? m_volume.clusterSize : sync::kClusterDefault;
        if (m_out.plan.copies.isEmpty() && m_out.plan.replaces.isEmpty() &&
            m_out.plan.folders.isEmpty())
            return;
        const sync::SpaceCheck space = sync::checkSpace(m_out.plan, m_volume.freeBytes, cluster);
        if (!space.fits) {
            m_out.missing = space.missing;
            refuse(Refusal::NoSpace, text("Not enough space on the iPod: %1 more is needed.")
                                         .arg(QLocale().formattedDataSize(space.missing)));
        }
    }

    void skip(const QFileInfo &info, const char *reason)
    {
        m_out.skipped.append({info.absoluteFilePath(), QString::fromLatin1(reason)});
    }

    // Adds one file or folder of the computer to the plan. `folder` is where it goes, `exists`
    // says that this folder is on the iPod already. False when the operation is refused.
    bool copyEntry(const QFileInfo &info, const QString &folder, bool exists)
    {
        QString name = info.fileName();
        if (name.startsWith(QLatin1Char('.')) ||
            name.compare(QLatin1String("Thumbs.db"), Qt::CaseInsensitive) == 0 ||
            name.compare(QLatin1String("desktop.ini"), Qt::CaseInsensitive) == 0)
            return true;
        if (info.isSymLink()) {
            skip(info, "link");
            return true;
        }
        if (!info.exists() || !info.isReadable()) {
            skip(info, "unreadable");
            return true;
        }
        if (!nameProblemText(name).isEmpty()) {
            skip(info, "bad-name");
            return true;
        }
        if (!changeable(join(folder, name), false))
            return false;
        const QString there = exists ? found(folder, name) : QString();
        if (!there.isEmpty())
            name = there; // the name of the iPod keeps its letter case
        const QString path = join(folder, name);
        const QFileInfo target(abs(path));
        if (!there.isEmpty() && target.isDir() != info.isDir()) {
            skip(info, "type-clash");
            return true;
        }
        if (!info.isDir() && info.size() >= sync::kFat32FileMax) {
            skip(info, "too-big");
            return true;
        }
        if (m_taken.contains(path.toCaseFolded())) {
            skip(info, "name-clash");
            return true;
        }
        if (info.isDir()) {
            const QDir dir(info.absoluteFilePath());
            m_taken.insert(path.toCaseFolded());
            if (there.isEmpty()) {
                m_out.plan.folders.append(path);
                ++m_out.folders;
            }
            if (folder == m_op.target)
                ++m_out.entries;
            for (const QFileInfo &child : dir.entryInfoList(kAll, QDir::Name)) {
                if (!copyEntry(child, path, !there.isEmpty()))
                    return false;
            }
            return true;
        }
        m_taken.insert(path.toCaseFolded());
        ++m_files;
        if (folder == m_op.target)
            ++m_out.entries;
        sync::PlannedFile file;
        file.path = path;
        file.sourcePath = info.absoluteFilePath();
        file.size = info.size();
        file.modified = info.lastModified().toMSecsSinceEpoch();
        if (!there.isEmpty()) {
            ++m_out.existing;
            if (!m_op.replace)
                return true;
            file.oldPath = path;
            file.oldSize = target.size();
            file.oldModified = target.lastModified().toMSecsSinceEpoch();
            m_out.plan.replaces.append(file);
        } else {
            m_out.plan.copies.append(file);
        }
        ++m_out.files;
        m_out.bytes += file.size;
        return true;
    }

    const FilesOperation &m_op;
    const FilesVolume &m_volume;
    OperationCheck m_out;
    QSet<QString> m_taken; // names given by this operation, case folded
    int m_files = 0;       // files of the computer that can go
};

} // namespace

QString operationKindName(OperationKind kind)
{
    switch (kind) {
    case OperationKind::NewFolder:
        return QStringLiteral("new-folder");
    case OperationKind::Rename:
        return QStringLiteral("rename");
    case OperationKind::Move:
        return QStringLiteral("move");
    case OperationKind::Delete:
        return QStringLiteral("delete");
    case OperationKind::CopyIn:
        return QStringLiteral("copy-in");
    }
    return {};
}

QString refusalName(Refusal refusal)
{
    static const char *const names[] = {"none",         "firmware-name", "protected", "bad-name",
                                        "exists",       "into-itself",   "no-space",  "gone",
                                        "sync-running", "busy",          "nothing"};
    return QString::fromLatin1(names[static_cast<int>(refusal)]);
}

QString nameProblemText(const QString &name)
{
    switch (sync::fatNameProblem(name)) {
    case sync::NameProblem::Empty:
        return text("The name is empty.");
    case sync::NameProblem::BadCharacter: {
        QStringList found;
        for (const QChar c : sync::badCharacters(name))
            found.append(QString(c));
        return text("A name on the iPod cannot hold %1.").arg(found.join(QLatin1Char(' ')));
    }
    case sync::NameProblem::BadEnd:
        return text("A name on the iPod cannot end with a space or a dot.");
    case sync::NameProblem::TooLong:
        return text("This name is too long for the iPod.");
    case sync::NameProblem::None:
        break;
    }
    return sync::reservedName(name) ? text("Windows cannot open a file with this name.")
                                    : QString();
}

OperationCheck checkOperation(const FilesOperation &operation, const FilesVolume &volume)
{
    return Check(operation, volume).run();
}

QString refusalLogText(const OperationCheck &check)
{
    QString line =
        operationKindName(check.kind) + QStringLiteral(" refused: ") + refusalName(check.refusal);
    if (!check.role.isEmpty())
        line += QStringLiteral(" (%1)").arg(check.role);
    return line;
}

} // namespace tacetos::ipodfiles
