// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "journallevel.h"
#include "listreader.h"

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

namespace tacetos::journal {
class Journal;
}

// The lists kept by the app (docs/specs/import.md section 14): `find/<id>.json` in the data
// folder. The states are never kept.
namespace tacetos::import {

struct FindList
{
    QString id; // 16 hex digits
    QString name;
    QString source;
    ListKind kind = ListKind::Text;
    qint64 added = 0; // milliseconds since 1970 UTC
    QString playlist; // relative to the root
    QString playlistSha256;
    QList<ListEntry> entries;
    // A file that cannot be used: shown with Delete only, never rewritten.
    bool readable = true;
    QString error;
};

QString findFolderPath(const QString &dataFolder);

class FindStore : public QObject
{
    Q_OBJECT

public:
    explicit FindStore(const QString &dataFolder, QObject *parent = nullptr);

    // Reads every `find/*.json`, in the order of the date added then the id.
    void read();
    QList<FindList> lists() const { return m_lists; }
    const FindList *list(const QString &id) const;

    // Section 14: the same name and the same entries as a list kept.
    bool hasSame(const ParsedList &list) const;
    // Adds each list (one file each, the same `source`). Returns the ids, empty on a write
    // error (`lastError`).
    QStringList add(const QList<ParsedList> &lists);

    bool rename(const QString &id, const QString &name);
    bool remove(const QString &id);
    // Section 15.2. `entry` is the row in the list.
    bool choose(const QString &id, int entry, const QString &path);
    bool notThis(const QString &id, int entry, const QString &path);
    bool undoChoice(const QString &id, int entry);
    // Section 16: the playlist made from the list.
    bool setPlaylist(const QString &id, const QString &playlist, const QString &sha256);

    QString lastError() const { return m_error; }

signals:
    void changed();
    void logLine(tacetos::journal::Level level, const QString &text);

private:
    QString filePath(const QString &id) const;
    bool save(const FindList &list);
    FindList *editable(const QString &id, int entry = -1);

    QString m_dataFolder;
    QList<FindList> m_lists;
    QString m_error;
};

// The lines of `logLine`, in the domain `library`.
void connectToJournal(FindStore *store, journal::Journal *journal);

} // namespace tacetos::import
