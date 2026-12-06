// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "findjob.h"

#include "artisttable.h"
#include "importconstants.h"
#include "libraryconstants.h"

#include <QElapsedTimer>
#include <QMetaObject>
#include <QThread>
#include <journal.h>

namespace tacetos::import {

void countFindReport(FindReport *report)
{
    report->found = report->toCheck = report->missing = 0;
    for (const QList<FindResult> &results : std::as_const(report->results)) {
        for (const FindResult &r : results) {
            if (r.state == FindState::Found)
                ++report->found;
            else if (r.state == FindState::ToCheck)
                ++report->toCheck;
            else
                ++report->missing;
        }
    }
}

QString findCheckedLine(const FindReport &report)
{
    return QStringLiteral("find checked: %1 found, %2 to check, %3 missing, %4 ms")
        .arg(report.found)
        .arg(report.toCheck)
        .arg(report.missing)
        .arg(report.elapsedMs);
}

FindReport runFind(const FindRequest &request, const std::function<bool()> &stop,
                   const std::function<void(int, int)> &progress)
{
    FindReport report;
    QElapsedTimer timer;
    timer.start();

    library::LibraryCache cache;
    QList<library::CachedTrack> tracks;
    if (cache.openReader(request.cacheFile))
        tracks = cache.tracks();
    else
        report.cacheReadable = false;
    const library::ArtistTable table = library::ArtistTable::load(request.root);

    int total = 0;
    for (const FindList &list : request.lists)
        total += int(list.entries.size());
    int before = 0;
    qint64 lastEmit = -1;
    for (const FindList &list : request.lists) {
        if (!list.readable)
            continue;
        FindOptions options;
        options.exactNames = list.kind == ListKind::Exportify;
        options.table = &table;
        options.progress = [&](int done) {
            if (stop && stop())
                return false;
            const qint64 now = timer.elapsed();
            if (progress && now >= kFindQuietMs &&
                (lastEmit < 0 || now - lastEmit >= library::kProgressIntervalMs)) {
                lastEmit = now;
                report.shownBar = true;
                progress(before + done, total);
            }
            return true;
        };
        const QList<FindResult> results = findTracks(list.entries, tracks, options);
        if (stop && stop())
            return FindReport();
        report.results.insert(list.id, results);
        before += int(list.entries.size());
    }
    countFindReport(&report);
    report.elapsedMs = timer.elapsed();
    if (report.elapsedMs >= kFindQuietMs)
        report.shownBar = true;
    return report;
}

FindJob::FindJob(QObject *parent) : QObject(parent)
{
    qRegisterMetaType<tacetos::import::FindReport>();
}

FindJob::~FindJob()
{
    if (m_cancel)
        m_cancel->store(true);
    if (m_thread) {
        m_thread->wait();
        delete m_thread;
    }
}

void FindJob::start(const FindRequest &request)
{
    if (m_thread) {
        m_cancel->store(true);
        m_pending = request;
        m_hasPending = true;
        return;
    }
    launch(request);
}

void FindJob::launch(const FindRequest &request)
{
    const auto cancel = std::make_shared<std::atomic_bool>(false);
    m_cancel = cancel;
    const auto result = std::make_shared<FindReport>();
    const auto progress = [this](int done, int total) {
        QMetaObject::invokeMethod(
            this, [this, done, total] { emit findProgress(done, total); }, Qt::QueuedConnection);
    };
    QThread *thread = QThread::create([request, cancel, result, progress] {
        *result = runFind(request, [cancel] { return cancel->load(); }, progress);
    });
    m_thread = thread;
    connect(thread, &QThread::finished, this, [this, thread, cancel, result] {
        thread->wait();
        thread->deleteLater();
        if (m_thread == thread)
            m_thread = nullptr;
        if (m_hasPending) {
            m_hasPending = false;
            launch(m_pending);
            return;
        }
        if (cancel->load())
            return;
        if (result->shownBar)
            emit logLine(journal::Level::Info, findCheckedLine(*result));
        emit findFinished(*result);
    });
    thread->start();
}

void connectToJournal(FindJob *job, journal::Journal *journal)
{
    QObject::connect(job, &FindJob::logLine, journal,
                     [journal](journal::Level level, const QString &text) {
                         journal->add(level, journal::Domain::Library, QString(), text);
                     });
}

} // namespace tacetos::import
