// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "sync/syncmanager.h"

#include "library/librarycontroller.h"
#include "messages.h"
#include "progress.h"

#include <QDir>
#include <QSettings>
#include <QStorageInfo>
#include <journal.h>
#include <libraryconstants.h>

using namespace tacetos::device;

namespace tacetos {

SyncManager::SyncManager(DeviceStateModel &model, OperationRunner &runner,
                         LibraryController &library,
                         std::function<void(const QString &, bool)> hold, QList<Model> models,
                         QSettings *settings, journal::Journal *journal, QObject *parent)
    : QObject(parent), model_(model), runner_(runner), library_(library), hold_(std::move(hold)),
      models_(std::move(models)), settings_(settings), journal_(journal),
      ejectAvailable_(currentHostSystem() == HostSystem::Linux),
      present_(std::make_shared<std::atomic<bool>>(true))
{
    qRegisterMetaType<sync::SyncProgress>();
    qRegisterMetaType<sync::SyncResult>();
    connect(&runner_, &OperationRunner::operationChanged, this, &SyncManager::onOperation);
    connect(&model_, &DeviceStateModel::listChanged, this, &SyncManager::onEntries);
}

SyncManager::~SyncManager()
{
    // The worker stops and is waited for before the library it reads is gone.
    worker_.reset();
    for (const QPointer<SyncWindow> &window : std::as_const(windows_))
        if (window)
            delete window.data();
}

// Section 9.4: the group is `sync/<serial made safe for a file name>`.
QString SyncManager::groupOf(const QString &serial) const
{
    return QStringLiteral("sync/") + wizard::ProgressStore::safeSerial(serial);
}

bool SyncManager::mirrorFor(const QString &serial) const
{
    if (serial.isEmpty())
        return true;
    QSettings fallback;
    QSettings *settings = settings_ ? settings_ : &fallback;
    return settings->value(groupOf(serial) + QStringLiteral("/mirror"), true).toBool();
}

bool SyncManager::ejectFor(const QString &serial) const
{
    if (serial.isEmpty())
        return true;
    QSettings fallback;
    QSettings *settings = settings_ ? settings_ : &fallback;
    return settings->value(groupOf(serial) + QStringLiteral("/eject"), true).toBool();
}

void SyncManager::setMirror(const QString &serial, bool on)
{
    if (serial.isEmpty())
        return;
    QSettings fallback;
    QSettings *settings = settings_ ? settings_ : &fallback;
    settings->setValue(groupOf(serial) + QStringLiteral("/mirror"), on);
}

void SyncManager::setEject(const QString &serial, bool on)
{
    if (serial.isEmpty())
        return;
    QSettings fallback;
    QSettings *settings = settings_ ? settings_ : &fallback;
    settings->setValue(groupOf(serial) + QStringLiteral("/eject"), on);
}

bool SyncManager::saveSpaceFor(const QString &serial) const
{
    if (serial.isEmpty())
        return false;
    QSettings fallback;
    QSettings *settings = settings_ ? settings_ : &fallback;
    return settings->value(groupOf(serial) + QStringLiteral("/saveSpace"), false).toBool();
}

void SyncManager::setSaveSpace(const QString &serial, bool on)
{
    if (serial.isEmpty())
        return;
    QSettings fallback;
    QSettings *settings = settings_ ? settings_ : &fallback;
    settings->setValue(groupOf(serial) + QStringLiteral("/saveSpace"), on);
}

const sync::Converter &SyncManager::converter(bool again)
{
    if (!converter_ || (again && !converter_->found())) {
        converter_ = converterSource_ ? converterSource_() : sync::findConverter();
        // `ffmpeg version 7.1 Copyright ...`: the third word is the version.
        log(journal::Level::Info, {},
            converter_->found() ? QStringLiteral("converter: ffmpeg %1, mp3 yes")
                                      .arg(converter_->version.section(QLatin1Char(' '), 2, 2))
                                : QStringLiteral("converter: missing"));
    }
    return *converter_;
}

void SyncManager::setConverterSource(std::function<sync::Converter()> source)
{
    converterSource_ = std::move(source);
    converter_.reset();
}

QString SyncManager::convertFolder() const
{
    return QDir(library_.dataFolder()).filePath(QStringLiteral("sync/converted"));
}

QString SyncManager::keyOf(const QString &port) const
{
    const auto entry = model_.entry(port);
    if (entry && entry->ipod && !entry->ipod->serial.isEmpty())
        return entry->ipod->serial;
    return port;
}

SyncWindow *SyncManager::windowFor(const QString &port) const
{
    return windows_.value(port).data();
}

SyncWindow *SyncManager::open(const QString &port)
{
    if (SyncWindow *existing = windowFor(port)) {
        existing->bringToFront();
        return existing;
    }
    const auto entry = model_.entry(port);
    if (!entry || !entry->ipod)
        return nullptr;
    const QString name = ipodName(*entry->ipod, models_);
    auto *window = new SyncWindow(*this, port, name.isEmpty() ? tr("iPod") : name, keyOf(port));
    window->setAttribute(Qt::WA_DeleteOnClose);
    windows_.insert(port, window);
    connect(window, &SyncWindow::destroyed, this, [this, port] {
        windows_.remove(port);
        emit stateChanged(port);
    });
    window->bringToFront();
    emit stateChanged(port);
    return window;
}

QString SyncManager::mountPointOf(const QString &port) const
{
    const auto entry = model_.entry(port);
    if (!entry || !entry->ipod || !entry->ipod->volume)
        return {};
    return entry->ipod->volume->mountPoint;
}

bool SyncManager::ipodPresent(const QString &port) const
{
    const auto entry = model_.entry(port);
    return entry && entry->ipod;
}

SyncManager::VolumeSpace SyncManager::volumeSpace(const QString &port) const
{
    const QString mount = mountPointOf(port);
    if (spaceSource_)
        return spaceSource_(mount);
    VolumeSpace space;
    QStorageInfo info(mount);
    if (!mount.isEmpty() && info.isValid()) {
        space.free = info.bytesAvailable();
        space.total = info.bytesTotal();
        space.cluster = info.blockSize() > 0 ? info.blockSize() : sync::kClusterDefault;
    }
    return space;
}

sync::PlaylistSources SyncManager::playlistSources(const QString &port) const
{
    const QDir data(library_.dataFolder());
    return {library_.folder(), data.filePath(library::kCacheFile),
            data.filePath(QStringLiteral("sync/playlists/") +
                          wizard::ProgressStore::safeSerial(keyOf(port)))};
}

sync::DatabaseSettings SyncManager::databaseSettings(const QString &port) const
{
    sync::DatabaseSettings settings;
    settings.firmwareFolder = QString(device::kFirmwareFolder);
    settings.cacheFile = playlistSources(port).cacheFile;
    const auto entry = model_.entry(port);
    if (!entry || !entry->ipod)
        return settings;
    for (const device::Model &model : models_) {
        if (model.id != entry->ipod->model)
            continue;
        settings.modelKnown = true;
        settings.firmwareFolder = model.firmwareFolder;
        // Every model but the Nano 2G has `ata` storage and the volume prefix (section 7.2).
        settings.volumePrefix = model.id != QLatin1String("nano-2g");
    }
    return settings;
}

bool SyncManager::beginRun(const QString &port)
{
    if (running() || (runBlocked_ && runBlocked_(port)))
        return false;
    runningPort_ = port;
    present_->store(true);
    hold_(port, true);
    library_.setSyncRunning(true);
    emit stateChanged(port);
    return true;
}

void SyncManager::endRun(const QString &port, const sync::SyncResult &result)
{
    if (runningPort_ != port)
        return;
    runningPort_.clear();
    // The hold is released first, then the eject is asked (section 8).
    hold_(port, false);
    library_.setSyncRunning(false);
    emit runFinished(port, result);
    emit stateChanged(port);
    if (result.outcome == sync::SyncOutcome::Done && ejectAvailable_ && ejectFor(keyOf(port))) {
        log(journal::Level::Info, port, QStringLiteral("eject after sync"));
        eject(port);
    }
}

bool SyncManager::startRun(const QString &port, bool mirror,
                           const std::optional<sync::SyncPlan> &shown)
{
    const auto entry = model_.entry(port);
    if (running() || !entry || !entry->ipod || !entry->ipod->volume ||
        entry->ipod->volume->mountPoint.isEmpty() || library_.folder().isEmpty())
        return false;
    sync::SyncRequest request;
    request.libraryRoot = library_.folder();
    request.mountPoint = entry->ipod->volume->mountPoint;
    request.port = port;
    request.mirror = mirror;
    request.shown = shown;
    const sync::PlaylistSources playlists = playlistSources(port);
    request.cacheFile = playlists.cacheFile;
    request.playlistStaging = playlists.stagingFolder;
    request.database = databaseSettings(port);
    request.convertFolder = convertFolder();
    request.converter = converter();
    // Sync is off with the box on and no ffmpeg: the box counts only with one.
    request.saveSpace = saveSpaceFor(keyOf(port)) && request.converter.found();
    const std::shared_ptr<std::atomic<bool>> present = present_;
    request.target.stillThere = [present] { return present->load(); };
    if (spaceSource_) {
        const QString mount = request.mountPoint;
        const SpaceSource source = spaceSource_;
        request.target.freeBytes = [source, mount] { return source(mount).free; };
        request.target.clusterSize = [source, mount] { return source(mount).cluster; };
    }

    if (!beginRun(port))
        return false;
    worker_ = std::make_unique<sync::SyncWorker>();
    if (journal_)
        sync::connectToJournal(worker_.get(), journal_, port);
    connect(worker_.get(), &sync::SyncWorker::syncProgress, this,
            [this, port](sync::SyncProgress progress) { emit syncProgress(port, progress); });
    connect(worker_.get(), &sync::SyncWorker::syncFinished, this,
            [this, port](sync::SyncResult result) { endRun(port, result); });
    if (!worker_->start(request)) {
        worker_.reset();
        sync::SyncResult refused;
        refused.outcome = sync::SyncOutcome::Refused;
        refused.reason = QStringLiteral("ipod-not-ready");
        endRun(port, refused);
        return false;
    }
    return true;
}

void SyncManager::stopRun()
{
    if (worker_)
        worker_->stop();
}

bool SyncManager::eject(const QString &port)
{
    const OperationRequest answer = model_.startOperation(OperationKind::Eject, port);
    if (!answer.accepted)
        return false;
    ejectIds_.insert(port, answer.id);
    ejects_.insert(port, {EjectState::Status::Running, {}});
    emit ejectChanged(port);
    return true;
}

void SyncManager::clearEject(const QString &port)
{
    ejects_.remove(port);
    ejectIds_.remove(port);
    emit ejectChanged(port);
}

// Section 8: the result of the eject is said, good or not.
void SyncManager::onOperation(const Operation &operation)
{
    if (operation.kind != OperationKind::Eject || operation.active() ||
        ejectIds_.value(operation.portPath) != operation.id)
        return;
    EjectState state;
    if (operation.status == OperationStatus::Done) {
        state.status = EjectState::Status::Done;
    } else {
        state.status = EjectState::Status::Failed;
        ScreenState failed;
        failed.kind = ScreenKind::Failed;
        failed.operation = OperationKind::Eject;
        failed.error = operation.result.error;
        state.message = screenMessage(failed, std::nullopt, models_);
    }
    ejects_.insert(operation.portPath, state);
    ejectIds_.remove(operation.portPath);
    emit ejectChanged(operation.portPath);
}

void SyncManager::onEntries()
{
    for (auto it = windows_.cbegin(); it != windows_.cend(); ++it)
        if (it.value() && !ipodPresent(it.key()))
            emit ipodGone(it.key());
    if (running() && !model_.entry(runningPort_))
        present_->store(false);
}

void SyncManager::log(journal::Level level, const QString &port, const QString &text)
{
    if (journal_)
        journal_->add(level, journal::Domain::Sync, port, text);
}

} // namespace tacetos
