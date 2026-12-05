// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "journallevel.h"
#include "resolve.h"
#include "store.h"

#include <QList>
#include <QMetaType>
#include <QObject>
#include <QString>
#include <QStringList>
#include <atomic>
#include <functional>
#include <memory>

class QThread;

// The import of playlist files (docs/specs/playlists.md section 8). Sources are only read.

namespace tacetos::playlists {

struct ImportedPlaylist
{
    QString path; // from the root
    qsizetype found = 0;
    QStringList missing; // the entries as their text
};

struct ImportReport
{
    QList<ImportedPlaylist> playlists;
    int empty = 0;  // sources without any entry
    int failed = 0; // sources not read, or playlists not written
    bool cancelled = false;

    qsizetype found() const;
    qsizetype missing() const;
};

struct ImportHooks
{
    std::function<void(int, int)> progress; // before each source: its number from 1, the total
    std::function<bool()> cancelled;        // asked before each source
    std::function<void(journal::Level, const QString &)> log;
};

// `sources` are files or folders (absolute). `folder` is the folder of the library that
// receives them, from the root: a file given alone goes in it, the files of a folder keep their
// subfolders below it.
ImportReport importPlaylists(const QStringList &sources, const QString &root,
                             const TrackIndex &index, const QString &folder = kPlaylistFolder,
                             const ImportHooks &hooks = {});

// `importPlaylists` in a worker thread, one run at a time. The signals reach the thread of the
// receiver.
class ImportJob : public QObject
{
    Q_OBJECT

public:
    explicit ImportJob(QObject *parent = nullptr);
    ~ImportJob() override; // cancels and waits

    bool start(const QStringList &sources, const QString &root, const TrackIndex &index,
               const QString &folder = kPlaylistFolder);
    void cancel() { m_cancel = true; } // the playlists already written stay

signals:
    void progress(int number, int total);
    void logLine(tacetos::journal::Level level, const QString &text);
    void finished(const tacetos::playlists::ImportReport &report);

private:
    std::unique_ptr<QThread> m_thread;
    std::atomic<bool> m_cancel = false;
    std::atomic<bool> m_running = false;
};

void connectToJournal(ImportJob *job, journal::Journal *journal);

} // namespace tacetos::playlists

Q_DECLARE_METATYPE(tacetos::playlists::ImportReport)
