// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "ipodfiles/filesmanager.h"

#include "constants.h"
#include "ipodfiles/fileswindow.h"
#include "library/librarycontroller.h"
#include "library/worker.h"
#include "messages.h"
#include "sync/syncmanager.h"

#include <QCoreApplication>
#include <QSettings>
#include <journal.h>

namespace tacetos {

FilesManager::FilesManager(device::DeviceStateModel &model, SyncManager &sync,
                           std::function<void(const QString &, bool)> hold,
                           QList<device::Model> models, QSettings *settings,
                           journal::Journal *journal, QObject *parent)
    : QObject(parent), model_(model), sync_(sync), hold_(std::move(hold)),
      models_(std::move(models)), settings_(settings), journal_(journal)
{
    if (!settings_)
        settings_ = new QSettings(this);
    // A sync does not start while the files of this iPod are being changed.
    sync_.setRunBlocker([this](const QString &port) { return writing(port); });
}

FilesManager::~FilesManager()
{
    sync_.setRunBlocker({});
    for (const QPointer<FilesWindow> &window : std::as_const(windows_))
        delete window.data();
}

FilesWindow *FilesManager::windowFor(const QString &port) const
{
    return windows_.value(sync_.keyFor(port)).data();
}

FilesWindow *FilesManager::open(const QString &port)
{
    FilesWindow *window = windowFor(port);
    // An unplugged tree is not read again: the card opens a new one (section 3).
    if (window && window->unplugged()) {
        windows_.remove(sync_.keyFor(port));
        window->deleteLater();
        window = nullptr;
    }
    if (!window) {
        const auto entry = model_.entry(port);
        if (!entry || !entry->ipod || sync_.mountPointOf(port).isEmpty())
            return nullptr;
        const QString name = ipodName(*entry->ipod, models_);
        window = new FilesWindow(*this, port, name.isEmpty() ? tr("iPod") : name);
        window->setAttribute(Qt::WA_DeleteOnClose);
        windows_.insert(sync_.keyFor(port), window);
    }
    window->show();
    window->raise();
    window->activateWindow();
    return window;
}

QStringList FilesManager::firmwareFolders() const
{
    QStringList folders{QString(device::kFirmwareFolder)};
    for (const device::Model &model : models_)
        if (!model.firmwareFolder.isEmpty() && !folders.contains(model.firmwareFolder))
            folders << model.firmwareFolder;
    return folders;
}

bool FilesManager::beginWrite(const QString &port)
{
    if (writing(port) || busy(port) || sync_.runningPort() == port)
        return false;
    writing_.insert(port);
    hold_(port, true);
    emit writingChanged(port);
    return true;
}

void FilesManager::endWrite(const QString &port)
{
    if (!writing_.remove(port))
        return;
    hold_(port, false);
    emit writingChanged(port);
}

void FilesManager::changeLibrary(const library::LibraryFileChange &change,
                                 std::function<void(const QString &)> done)
{
    library::LibraryWorker *worker = sync_.library().worker();
    if (!worker) {
        done(tr("Your music folder cannot be found."));
        return;
    }
    // The report of the worker has no number: one change at a time.
    if (libraryBusy_) {
        done(tr("Another change of your library is running."));
        return;
    }
    libraryBusy_ = true;
    auto *wait = new QObject(this); // its connections end with it
    const auto finish = [this, wait, done](const QString &problem) {
        libraryBusy_ = false;
        wait->disconnect();
        wait->deleteLater();
        done(problem);
    };
    auto id = std::make_shared<quint64>(0);
    connect(worker, &library::LibraryWorker::fileChangeFinished, wait,
            [finish](const library::FileChangeReport &report) {
                finish(report.done() ? QString()
                       : report.stopped.isEmpty()
                           ? FilesWindow::libraryRefusalText(report.refusal, report.name)
                           : FilesWindow::libraryFailureText(report.stopped, report.name));
            });
    connect(worker, &library::LibraryWorker::jobFinished, wait,
            [id, finish](quint64 job, bool ran) {
                if (job == *id && !ran)
                    finish(tr("Your music folder cannot be found."));
            });
    *id = worker->requestFileChange(change);
}

} // namespace tacetos
