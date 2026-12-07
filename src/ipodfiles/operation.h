// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <plan.h>

// One change asked of the file tree, and its check (docs/specs/ipod-files.md sections 6.1 to
// 6.8). Nothing here writes.

namespace tacetos::ipodfiles {

enum class OperationKind {
    NewFolder,
    Rename,
    Move,
    Delete,
    CopyIn,
};

// `new-folder`, `rename`, `move`, `delete`, `copy-in`.
QString operationKindName(OperationKind kind);

struct FilesOperation
{
    OperationKind kind = OperationKind::NewFolder;
    QStringList entries;  // of the iPod, relative: rename, move, delete
    QStringList sources;  // of the computer, absolute: copy in
    QString target;       // the folder, relative: new folder, move, copy in
    QString name;         // new folder, rename
    bool replace = false; // copy in: the files already there are replaced, else skipped
};

// The volume the operation is checked against.
struct FilesVolume
{
    QString mountPoint;
    QStringList firmwareFolders;
    qint64 freeBytes = 0;
    qint64 clusterSize = 0; // `sync::kClusterDefault` when 0
    bool syncRunning = false;
    bool busy = false;
};

// Section 6.7.
enum class Refusal {
    None,
    FirmwareName,
    Protected,
    BadName,
    Exists,
    IntoItself,
    NoSpace,
    Gone,
    SyncRunning,
    Busy,
    Nothing,
};

// `firmware-name`, `protected`, `bad-name`, `exists`...
QString refusalName(Refusal refusal);

// One entry of the computer left aside: `bad-name`, `too-big`, `unreadable`, `type-clash`,
// `name-clash`, `link`.
struct SkippedSource
{
    QString path;
    QString reason;
};

// A rename of a path on the volume: no data is copied.
struct FilesMove
{
    QString from;
    QString to;
};

struct OperationCheck
{
    OperationKind kind = OperationKind::NewFolder;
    Refusal refusal = Refusal::None;
    QString message; // the text of the refusal, for the window
    // `protected`: `apple-folder`, `system-folder` or `area-folder`, for the journal.
    QString role;
    qint64 missing = 0; // `no-space`

    // The counts. `bytes` are those to write, or those to delete.
    int entries = 0;
    int files = 0;
    int folders = 0;
    qint64 bytes = 0;
    int existing = 0; // files already on the iPod
    QList<SkippedSource> skipped;

    // What the run does, in this order.
    QList<FilesMove> moves;
    QStringList removeFiles;
    QStringList removeFolders; // deepest first
    sync::SyncPlan plan;       // `folders` (parents first), `copies`, `replaces`

    bool ok() const { return refusal == Refusal::None; }
};

// The entries of a selection that are not inside another one of it.
QStringList outermost(const QStringList &paths);

// The message of section 5 for a name given in the tree, empty when the name is allowed.
QString nameProblemText(const QString &name);

OperationCheck checkOperation(const FilesOperation &operation, const FilesVolume &volume);

// The warning of the journal for a refused operation (section 11).
QString refusalLogText(const OperationCheck &check);

} // namespace tacetos::ipodfiles
