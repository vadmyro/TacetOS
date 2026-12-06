// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "findmatch.h"
#include "findstore.h"
#include "journallevel.h"

#include <QHash>
#include <QList>
#include <QMetaType>
#include <QObject>
#include <QString>
#include <atomic>
#include <memory>

class QThread;

namespace tacetos::journal {
class Journal;
}

// Working out the states of the lists in a thread of its own (docs/specs/import.md 15.1).
namespace tacetos::import {

struct FindRequest
{
    QString cacheFile; // opened read-only in the thread
    QString root;      // the artist table is read from it
    QList<FindList> lists;
};

struct FindReport
{
    // The result of each list by id, in the order of its entries. Empty when cancelled.
    QHash<QString, QList<FindResult>> results;
    int found = 0;
    int toCheck = 0;
    int missing = 0;
    qint64 elapsedMs = 0;
    bool shownBar = false; // the run lasted more than `kFindQuietMs`
    bool cacheReadable = true;
};

// Counts the states of the report.
void countFindReport(FindReport *report);
// The line of section 19.
QString findCheckedLine(const FindReport &report);

class FindJob : public QObject
{
    Q_OBJECT

public:
    explicit FindJob(QObject *parent = nullptr);
    ~FindJob() override;

    // Starts a check. A check asked while one runs restarts it (section 15.1).
    void start(const FindRequest &request);
    bool running() const { return m_thread != nullptr; }

signals:
    // Only after `kFindQuietMs`, and at most every `kProgressIntervalMs`.
    void findProgress(int done, int total);
    void findFinished(const tacetos::import::FindReport &report);
    void logLine(tacetos::journal::Level level, const QString &text);

private:
    void launch(const FindRequest &request);

    QThread *m_thread = nullptr;
    std::shared_ptr<std::atomic_bool> m_cancel;
    bool m_hasPending = false;
    FindRequest m_pending;
};

FindReport runFind(const FindRequest &request, const std::function<bool()> &stop,
                   const std::function<void(int, int)> &progress);

void connectToJournal(FindJob *job, journal::Journal *journal);

} // namespace tacetos::import

Q_DECLARE_METATYPE(tacetos::import::FindReport)
