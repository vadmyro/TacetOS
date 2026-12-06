// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// The sync manager and its card (docs/specs/sync.md sections 2.1, 8, 9, 9.4, 10 and 11): a fake
// source, a fake clock, fake disk actions and a folder as the volume. Nothing reads the real
// /sys, nothing writes to a real iPod, and the settings go to a folder of the test.

#include "constants.h"
#include "home/homescreen.h"
#include "library/librarycontroller.h"
#include "library/libraryempty.h"
#include "mainwindow.h"
#include "models.h"
#include "sync/syncmanager.h"
#include "worker.h"

#include <QCheckBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QLayout>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace tacetos;
using namespace tacetos::device;

namespace {

const QString kPort = QStringLiteral("1-2");
const QString kSerial = QStringLiteral("000A27001234ABCD");
const QString kClassic = QStringLiteral("05ac:1261");

class FakeClock : public Clock
{
public:
    qint64 nowMs() const override { return now; }
    qint64 now = 0;
};

class FakeWorld : public DeviceSource
{
public:
    explicit FakeWorld(const QList<Model> &models) : models_(models) {}

    std::optional<QList<UsbDevice>> readUsb() override { return usb; }
    PortReading readPort(const UsbDevice &device) override { return ports.value(device.portPath); }

    void plug(const QString &usbId, const QString &port)
    {
        const UsbMatch match = matchUsbId(models_, usbId);
        UsbDevice device;
        device.usbId = usbId;
        device.mode = match.mode;
        device.candidates = match.candidates;
        device.portPath = port;
        usb << device;
    }

    void unplug(const QString &port)
    {
        for (qsizetype i = usb.size() - 1; i >= 0; --i) {
            if (usb.at(i).portPath == port)
                usb.removeAt(i);
        }
        ports.remove(port);
    }

    void giveDisk(const QString &port)
    {
        DiskInfo disk;
        disk.node = QStringLiteral("/dev/sdb");
        disk.sizeBytes = 120'000'000'000;
        disk.sectorSize = 512;
        ports[port].disk = disk;
    }

    QString mountPoint;

    void giveVolume(const QString &port)
    {
        VolumeInfo volume;
        volume.mountPoint = mountPoint;
        volume.filesystem = QStringLiteral("vfat");
        volume.totalBytes = 118'000'000'000;
        volume.freeBytes = 50'000'000'000;
        ports[port].volume = volume;
    }

    QList<UsbDevice> usb;
    QHash<QString, PortReading> ports;

private:
    QList<Model> models_;
};

class FakeActions : public DiskActions
{
public:
    DiskResult run(OperationKind kind, const QString &portPath) override
    {
        ran << QStringLiteral("%1 %2").arg(operationKindName(kind), portPath);
        return next;
    }

    DiskResult next;
    QStringList ran;
};

// Keeps the jobs until the test runs them, to see `busy`.
class ManualExecutor : public Executor
{
public:
    bool submit(Job job) override
    {
        jobs << std::move(job);
        return true;
    }

    void runNext()
    {
        Job job = jobs.takeFirst();
        job.started();
        job.finished(job.work());
    }

    QList<Job> jobs;
};

} // namespace

class TstSyncManager : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();

    void settingsKeptPerSerial();
    void noSerialNothingWritten();
    void windowAndShowTheSync();
    void oneRunAtATime();
    void runHoldsTheIpodAndTheLibraryRefuses();
    void scanGoesOnDuringARun();
    void ejectAfterDoneOnly_data();
    void ejectAfterDoneOnly();
    void failedEjectSaysSo();
    void ejectChoiceAndNoOperation();
    void realRunOfAnEmptyLibrary();
    void libraryNotReadyPage();
    void previewLists();
    void previewTellsTheTracksLeftOutOfPlaylists();
    void previewMirrorBoxAndSpace();
    void previewConversion();
    void upToDatePage();
    void removalQuestionAndRun();
    void planChangedShown();
    void endPagePerOutcome_data();
    void endPagePerOutcome();
    void endPageEjectResult();
    void closeDuringARunAsks();
    void unpluggedDuringPreview();
    void ejectFromTheUpToDatePage();
    void timeLeft();
    void checkBoxesOfTheWindow();
    void journalHasNoNames();

private:
    struct Setup
    {
        explicit Setup(const QList<Model> &models, bool chooseLibrary = true)
            : world(models), window(&world, &clock, &actions, &executor, [](const QString &) {})
        {
            QVERIFY(volume.isValid());
            QVERIFY(area.isValid());
            QVERIFY(data.isValid());
            world.mountPoint = volume.path();
            if (window.autoMounter())
                window.autoMounter()->setEnabled(false);
            world.plug(kClassic, kPort);
            world.ports[kPort].markers.firmware.files = FirmwareFiles::Tacetos;
            world.ports[kPort].markers.firmware.version = QStringLiteral("0.1.0");
            world.usb.last().serial = kSerial;
            world.giveDisk(kPort);
            world.giveVolume(kPort);
            window.tracker()->usbEvent();
            window.tracker()->diskEvent();
            library = QDir(area.path()).filePath(QStringLiteral("Lib"));
            QDir().mkpath(library);
            window.attachLibrary(data.path());
            window.libraryEmpty()->setFolderPicker([this] { return library; });
            window.libraryEmpty()->setConfirmation([] { return true; });
            if (chooseLibrary)
                window.libraryEmpty()->chooseFolder();
        }

        FakeClock clock;
        FakeWorld world;
        FakeActions actions;
        ManualExecutor executor;
        QTemporaryDir volume;
        QTemporaryDir area;
        QTemporaryDir data;
        QString library;
        MainWindow window;

        SyncManager *manager() const { return window.syncManager(); }
        IpodCard *card() const
        {
            const QList<IpodCard *> cards = window.homeScreen()->cards();
            return cards.isEmpty() ? nullptr : cards.first();
        }
        QString kind() const
        {
            const auto entry = window.stateModel()->entry(kPort);
            return entry ? screenKindName(entry->state.kind) : QStringLiteral("none");
        }
    };

    QList<Model> models_;
    QTemporaryDir settingsDir_;
};

void TstSyncManager::initTestCase()
{
    QVERIFY(settingsDir_.isValid());
    // The check boxes of the manager go to a folder of the test, never the user's settings.
    QCoreApplication::setOrganizationName(QStringLiteral("TacetOSTest"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_syncmanager"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir_.path());
    qRegisterMetaType<tacetos::library::SortReport>();
    const ModelList list = loadModels(QStringLiteral(":/data/models.toml"));
    QVERIFY2(list.error.isEmpty(), qPrintable(list.error));
    models_ = list.models;
}

void TstSyncManager::init()
{
    QSettings().clear();
}

// Section 9.4: both true when missing, kept per serial.
void TstSyncManager::settingsKeptPerSerial()
{
    Setup s(models_);
    SyncManager *manager = s.manager();
    QVERIFY(manager);
    QVERIFY(manager->mirrorFor(QStringLiteral("AAA")));
    QVERIFY(manager->ejectFor(QStringLiteral("AAA")));
    manager->setMirror(QStringLiteral("AAA"), false);
    manager->setEject(QStringLiteral("BBB"), false);
    QVERIFY(!manager->mirrorFor(QStringLiteral("AAA")));
    QVERIFY(manager->ejectFor(QStringLiteral("AAA")));
    QVERIFY(manager->mirrorFor(QStringLiteral("BBB")));
    QVERIFY(!manager->ejectFor(QStringLiteral("BBB")));
    QSettings settings;
    QVERIFY(settings.childGroups().contains(QStringLiteral("sync")));
    settings.beginGroup(QStringLiteral("sync"));
    QCOMPARE(settings.childGroups().size(), 2);
}

void TstSyncManager::noSerialNothingWritten()
{
    Setup s(models_);
    s.manager()->setMirror(QString(), false);
    s.manager()->setEject(QString(), false);
    QVERIFY(s.manager()->mirrorFor(QString()));
    QVERIFY(s.manager()->ejectFor(QString()));
    QVERIFY(QSettings().allKeys().isEmpty());
}

// Sections 9 and 10: Sync opens the window, the card shows "Show the sync" while it is open.
void TstSyncManager::windowAndShowTheSync()
{
    Setup s(models_);
    QCOMPARE(s.kind(), QStringLiteral("ready"));
    QVERIFY(s.card()->syncButton()->isVisibleTo(s.card()));
    QCOMPARE(s.card()->syncButton()->text(), QStringLiteral("Sync"));
    QVERIFY(!s.manager()->windowOpen(kPort));

    s.card()->syncButton()->click();
    QVERIFY(s.manager()->windowOpen(kPort));
    SyncWindow *window = s.manager()->windowFor(kPort);
    QVERIFY(window->windowTitle().startsWith(QStringLiteral("Sync: ")));
    QCOMPARE(window->key(), kSerial);
    QCOMPARE(s.card()->syncButton()->text(), QStringLiteral("Show the sync"));
    QVERIFY(!s.card()->ejectButton()->isVisibleTo(s.card()));

    // A second click brings the same window to the front.
    s.card()->syncButton()->click();
    QCOMPARE(s.manager()->windowFor(kPort), window);

    window->close();
    QTRY_VERIFY(!s.manager()->windowOpen(kPort));
    QCOMPARE(s.card()->syncButton()->text(), QStringLiteral("Sync"));
}

// Section 6.1: one run at a time, and Sync off on the card of another iPod while it runs.
void TstSyncManager::oneRunAtATime()
{
    Setup s(models_);
    SyncManager *manager = s.manager();
    QVERIFY(!manager->running());
    QVERIFY(manager->beginRun(kPort));
    QVERIFY(manager->running());
    QVERIFY(!manager->beginRun(QStringLiteral("1-3")));
    QVERIFY(!manager->anotherSyncing(kPort));
    QVERIFY(manager->anotherSyncing(QStringLiteral("1-3")));
    QVERIFY(!manager->startRun(kPort, true));

    s.window.homeScreen()->setSyncState(kPort, false, manager->anotherSyncing(kPort));
    QVERIFY(s.card()->syncButton()->isEnabled());
    s.window.homeScreen()->setSyncState(kPort, false, true);
    QVERIFY(!s.card()->syncButton()->isEnabled());
    QVERIFY(!s.card()->syncButton()->toolTip().isEmpty());

    sync::SyncResult stopped;
    stopped.outcome = sync::SyncOutcome::Stopped;
    manager->endRun(kPort, stopped);
    QVERIFY(!manager->running());
    QVERIFY(manager->beginRun(QStringLiteral("1-3")));
    manager->endRun(QStringLiteral("1-3"), stopped);
}

// Sections 6.1 and 11: the iPod is held from the start to the end of a run, and the jobs of the
// library that move files are refused with `sync-running` meanwhile.
void TstSyncManager::runHoldsTheIpodAndTheLibraryRefuses()
{
    Setup s(models_);
    QCOMPARE(s.window.library()->state(), library::LibraryState::Ready);
    SyncManager *manager = s.manager();
    QVERIFY(!s.window.tracker()->isHeld(kPort));
    QVERIFY(manager->beginRun(kPort));
    QVERIFY(s.window.tracker()->isHeld(kPort));
    QVERIFY(s.window.library()->syncRunning());
    QVERIFY(s.window.library()->worker()->syncRunning());

    QSignalSpy sorted(s.window.library()->worker(), &library::LibraryWorker::sortFinished);
    s.window.library()->worker()->requestSort();
    QVERIFY(sorted.wait(10000));
    const auto report = sorted.at(0).at(0).value<library::SortReport>();
    QCOMPARE(report.refusal, QStringLiteral("sync-running"));
    int lines = 0;
    for (const journal::Entry &entry : s.window.journal()->entries())
        if (entry.text.contains(QStringLiteral("refused: sync-running")))
            ++lines;
    QCOMPARE(lines, 1);

    sync::SyncResult stopped;
    stopped.outcome = sync::SyncOutcome::Stopped;
    manager->endRun(kPort, stopped);
    QVERIFY(!s.window.tracker()->isHeld(kPort));
    QVERIFY(!s.window.library()->syncRunning());
    QVERIFY(!s.window.library()->worker()->syncRunning());
    // Not an eject: a stop gives the user something to read first.
    QVERIFY(s.executor.jobs.isEmpty());
}

// Section 11: a scan goes on during a run.
void TstSyncManager::scanGoesOnDuringARun()
{
    Setup s(models_);
    QTRY_VERIFY(s.window.library()->status().state == ScanState::Done);
    QVERIFY(s.manager()->beginRun(kPort));
    s.window.library()->rescan();
    QTRY_VERIFY_WITH_TIMEOUT(s.window.library()->status().state == ScanState::Done, 10000);
    QVERIFY(s.window.library()->status().state != ScanState::Failed);
    sync::SyncResult stopped;
    stopped.outcome = sync::SyncOutcome::Stopped;
    s.manager()->endRun(kPort, stopped);
}

void TstSyncManager::ejectAfterDoneOnly_data()
{
    QTest::addColumn<int>("outcome");
    QTest::addColumn<bool>("ejects");
    using sync::SyncOutcome;
    QTest::newRow("done") << int(SyncOutcome::Done) << true;
    QTest::newRow("done-with-errors") << int(SyncOutcome::DoneWithErrors) << false;
    QTest::newRow("stopped") << int(SyncOutcome::Stopped) << false;
    QTest::newRow("device-gone") << int(SyncOutcome::DeviceGone) << false;
    QTest::newRow("full") << int(SyncOutcome::Full) << false;
    QTest::newRow("too-many-errors") << int(SyncOutcome::TooManyErrors) << false;
    QTest::newRow("refused") << int(SyncOutcome::Refused) << false;
}

// Section 8: the eject is asked after `done` only, once the hold is released, and its result is
// said (Q22).
void TstSyncManager::ejectAfterDoneOnly()
{
    QFETCH(int, outcome);
    QFETCH(bool, ejects);
    Setup s(models_);
    SyncManager *manager = s.manager();
    QVERIFY(manager->ejectAvailable());
    QVERIFY(manager->beginRun(kPort));
    sync::SyncResult result;
    result.outcome = sync::SyncOutcome(outcome);
    manager->endRun(kPort, result);
    QCOMPARE(s.executor.jobs.size(), ejects ? 1 : 0);
    if (!ejects) {
        QVERIFY(!s.window.tracker()->isHeld(kPort));
        QCOMPARE(manager->ejectState(kPort).status, SyncManager::EjectState::Status::None);
        return;
    }
    QCOMPARE(manager->ejectState(kPort).status, SyncManager::EjectState::Status::Running);
    s.clock.now = 1000;
    s.actions.next.released = true;
    s.actions.next.unmounted = 1;
    QSignalSpy changed(manager, &SyncManager::ejectChanged);
    s.executor.runNext();
    QCOMPARE(s.actions.ran, QStringList{QStringLiteral("eject 1-2")});
    QCOMPARE(manager->ejectState(kPort).status, SyncManager::EjectState::Status::Done);
    QVERIFY(manager->ejectState(kPort).message.isEmpty());
    QVERIFY(changed.count() >= 1);
}

// Section 8, Q22: a failed eject shows its message, and the Eject button asks again.
void TstSyncManager::failedEjectSaysSo()
{
    Setup s(models_);
    SyncManager *manager = s.manager();
    QVERIFY(manager->beginRun(kPort));
    sync::SyncResult done;
    manager->endRun(kPort, done);
    QCOMPARE(s.executor.jobs.size(), 1);
    s.actions.next.error = DiskError::Busy;
    s.executor.runNext();
    QCOMPARE(manager->ejectState(kPort).status, SyncManager::EjectState::Status::Failed);
    QVERIFY(!manager->ejectState(kPort).message.isEmpty());

    // Eject again: the same operation, now good.
    manager->clearEject(kPort);
    QCOMPARE(manager->ejectState(kPort).status, SyncManager::EjectState::Status::None);
    s.actions.next = DiskResult();
    s.actions.next.released = true;
    QVERIFY(manager->eject(kPort));
    s.executor.runNext();
    QCOMPARE(manager->ejectState(kPort).status, SyncManager::EjectState::Status::Done);
}

// Section 8: the check box off, or no eject operation on the system: no eject after `done`.
void TstSyncManager::ejectChoiceAndNoOperation()
{
    Setup s(models_);
    SyncManager *manager = s.manager();
    sync::SyncResult done;

    manager->setEject(kSerial, false);
    QVERIFY(manager->beginRun(kPort));
    manager->endRun(kPort, done);
    QVERIFY(s.executor.jobs.isEmpty());

    manager->setEject(kSerial, true);
    manager->setEjectAvailable(false);
    QVERIFY(!manager->ejectAvailable());
    QVERIFY(manager->beginRun(kPort));
    manager->endRun(kPort, done);
    QVERIFY(s.executor.jobs.isEmpty());
}

// A real run of an empty library on a folder as the volume: it ends `done`, the hold and the
// library are released, then the eject is asked.
void TstSyncManager::realRunOfAnEmptyLibrary()
{
    Setup s(models_);
    SyncManager *manager = s.manager();
    QSignalSpy finished(manager, &SyncManager::runFinished);
    QVERIFY(manager->startRun(kPort, true));
    QVERIFY(manager->running());
    QVERIFY(s.window.tracker()->isHeld(kPort));
    QVERIFY(finished.wait(20000));
    const auto result = finished.at(0).at(1).value<sync::SyncResult>();
    QVERIFY2(result.outcome == sync::SyncOutcome::Done, qPrintable(result.reason));
    QVERIFY(!manager->running());
    QVERIFY(!s.window.library()->syncRunning());
    // The hold of the run is released, the one left is the eject's own.
    QCOMPARE(s.executor.jobs.size(), 1);
}

namespace {

void writeFile(const QString &path, const QByteArray &content = QByteArray(2000, 'x'))
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
}

// A fake volume that is big enough, or the one the test gives.
SyncManager::VolumeSpace roomy(const QString &)
{
    return {50'000'000'000, 118'000'000'000, 32768};
}

template <typename T> T *child(QWidget *window, const char *name)
{
    return window->findChild<T *>(QString::fromLatin1(name));
}

} // namespace

// Section 9.1: no folder, or a folder that is gone, and the way to the library.
void TstSyncManager::libraryNotReadyPage()
{
    Setup s(models_, false);
    SyncManager *manager = s.manager();
    QCOMPARE(s.window.library()->state(), library::LibraryState::NotSet);
    QSignalSpy requested(manager, &SyncManager::libraryRequested);
    SyncWindow *window = manager->open(kPort);
    QVERIFY(window);
    QCOMPARE(window->page(), SyncWindow::Page::LibraryNotReady);
    QCOMPARE(child<QLabel>(window, "syncLibraryText")->text(),
             QStringLiteral("Choose your music folder first."));
    QPushButton *go = child<QPushButton>(window, "syncGoToLibrary");
    QVERIFY(go->isVisibleTo(window));
    QVERIFY(!child<QPushButton>(window, "syncGo")->isVisibleTo(window));
    go->click();
    QCOMPARE(requested.size(), 1);
    QTRY_VERIFY(!manager->windowOpen(kPort));
}

// Section 9.2: the lines of the preview, with their lists.
void TstSyncManager::previewLists()
{
    Setup s(models_);
    SyncManager *manager = s.manager();
    manager->setSpaceSource(roomy);
    writeFile(QDir(s.library).filePath(QStringLiteral("Music/Rap/one.mp3")));
    writeFile(QDir(s.library).filePath(QStringLiteral("Music/Rap/two.mp3")), QByteArray(3000, 'y'));
    writeFile(QDir(s.volume.path()).filePath(QStringLiteral("Music/Old/gone.mp3")));
    writeFile(QDir(s.volume.path()).filePath(QStringLiteral("Music/Old/Playlists/keep.m3u")));
    writeFile(QDir(s.volume.path()).filePath(QStringLiteral("Music/Single/a.mp3")));
    writeFile(QDir(s.volume.path()).filePath(QStringLiteral("Music/Pair/a.mp3")));
    writeFile(QDir(s.volume.path()).filePath(QStringLiteral("Music/Pair/b.mp3")));
    SyncWindow *window = manager->open(kPort);
    QVERIFY(window);
    QTRY_COMPARE(window->page(), SyncWindow::Page::Preview);
    QCOMPARE(window->plan().copies.size(), 2);
    QVERIFY(child<QWidget>(window, "syncRowCopy")->isVisibleTo(window));
    QCOMPARE(child<QLabel>(window, "syncRowCopyValue")->text(), QStringLiteral("2 files, 5.0 KB"));
    QVERIFY(!child<QWidget>(window, "syncRowReplace")->isVisibleTo(window));
    QVERIFY(!child<QWidget>(window, "syncRowSkipped")->isVisibleTo(window));
    QVERIFY(child<QWidget>(window, "syncRowSame")->isVisibleTo(window));
    QVERIFY(child<QWidget>(window, "syncRowRemove")->isVisibleTo(window));

    // Show opens the list under the line: the file, and the folder with its file count.
    QListWidget *list = child<QListWidget>(window, "syncRowRemoveList");
    QVERIFY(!list->isVisibleTo(window));
    child<QPushButton>(window, "syncRowRemoveShow")->click();
    QVERIFY(list->isVisibleTo(window));
    QStringList items;
    for (int i = 0; i < list->count(); ++i)
        items << list->item(i)->text();
    QVERIFY2(items.contains(QStringLiteral("Music/Old/gone.mp3")), qPrintable(items.join('|')));
    QVERIFY2(items.contains(QStringLiteral("Music/Single (folder, 1 file)")),
             qPrintable(items.join('|')));
    QVERIFY2(items.contains(QStringLiteral("Music/Pair (folder, 2 files)")),
             qPrintable(items.join('|')));
    QCOMPARE(child<QLabel>(window, "syncRowRemoveValue")->text(), QStringLiteral("4 files"));
    QCOMPARE(child<QLabel>(window, "syncAfter")->text(),
             QStringLiteral("After the sync: 50.0 GB free of 118.0 GB"));
    QVERIFY(child<QPushButton>(window, "syncGo")->isEnabled());
    // No inbox: no To sort line. The button still asks the main window for the page.
    QVERIFY(!child<QWidget>(window, "syncToSort")->isVisibleTo(window));
    QSignalSpy toSort(manager, &SyncManager::toSortRequested);
    child<QPushButton>(window, "syncToSortShow")->click();
    QCOMPARE(toSort.size(), 1);
}

// playlists.md section 9.6: the line of the tracks left out, and its Show.
void TstSyncManager::previewTellsTheTracksLeftOutOfPlaylists()
{
    Setup s(models_);
    writeFile(QDir(s.library).filePath(QStringLiteral("Music/one.mp3")));
    writeFile(QDir(s.library).filePath(QStringLiteral("Playlists/Run.m3u8")),
              QByteArray("#EXTM3U\n../Music/gone.mp3\n../Music/lost.mp3\n"));
    SyncWindow *window = s.manager()->open(kPort);
    QVERIFY(window);
    QTRY_COMPARE(window->page(), SyncWindow::Page::Preview);
    QVERIFY(child<QWidget>(window, "syncRowPlaylists")->isVisibleTo(window));
    QCOMPARE(child<QLabel>(window, "syncRowPlaylistsName")->text(),
             QStringLiteral("Playlists: 2 tracks are not sent"));
    QListWidget *list = child<QListWidget>(window, "syncRowPlaylistsList");
    QVERIFY(!list->isVisibleTo(window));
    child<QPushButton>(window, "syncRowPlaylistsShow")->click();
    QVERIFY(list->isVisibleTo(window));
    QCOMPARE(list->count(), 1);
    QCOMPARE(list->item(0)->text(), QStringLiteral("Run.m3u8: 2 not in your library"));
}

// Sections 7.2, 5 and 9.4: the mirror box makes the plan again; no room turns Sync off.
void TstSyncManager::previewMirrorBoxAndSpace()
{
    Setup s(models_);
    SyncManager *manager = s.manager();
    writeFile(QDir(s.volume.path()).filePath(QStringLiteral("Music/gone.mp3")));
    manager->setSpaceSource(
        [](const QString &) -> SyncManager::VolumeSpace { return {1000, 118'000'000'000, 32768}; });
    writeFile(QDir(s.library).filePath(QStringLiteral("Music/new.mp3")));
    SyncWindow *window = manager->open(kPort);
    QTRY_COMPARE(window->page(), SyncWindow::Page::Preview);
    QCOMPARE(window->plan().removals.size(), 1);
    QVERIFY(child<QLabel>(window, "syncNoSpace")->isVisibleTo(window));
    QVERIFY(child<QLabel>(window, "syncNoSpace")
                ->text()
                .startsWith(QStringLiteral("Not enough space on the iPod: ")));
    QVERIFY(!child<QPushButton>(window, "syncGo")->isEnabled());

    QCheckBox *mirror = child<QCheckBox>(window, "syncMirror");
    QVERIFY(mirror->isChecked());
    mirror->click();
    QVERIFY(!manager->mirrorFor(kSerial));
    QTRY_VERIFY(window->page() == SyncWindow::Page::Preview && window->plan().removals.isEmpty());
    QVERIFY(!child<QWidget>(window, "syncRowRemove")->isVisibleTo(window));
    mirror->click();
    QTRY_COMPARE(window->plan().removals.size(), 1);
    QVERIFY(manager->mirrorFor(kSerial));
}

// Sections 17.7 and 17.8: the box kept per serial, ffmpeg missing, then found.
void TstSyncManager::previewConversion()
{
    Setup s(models_);
    SyncManager *manager = s.manager();
    manager->setSpaceSource(roomy);
    bool found = false;
    manager->setConverterSource([&found] {
        return found ? sync::Converter{QStringLiteral("ffmpeg"), QStringLiteral("ffmpeg")}
                     : sync::Converter{};
    });
    writeFile(QDir(s.library).filePath(QStringLiteral("Music/new.flac")));
    SyncWindow *window = manager->open(kPort);
    QTRY_COMPARE(window->page(), SyncWindow::Page::Preview);
    QCheckBox *box = child<QCheckBox>(window, "syncSaveSpace");
    QVERIFY(!box->isChecked());
    QVERIFY(!manager->saveSpaceFor(kSerial));
    QVERIFY(!child<QWidget>(window, "syncInstall")->isVisibleTo(window));
    QCOMPARE(window->plan().copies.first().path, QStringLiteral("Music/new.flac"));

    box->click();
    QVERIFY(manager->saveSpaceFor(kSerial));
    QTRY_COMPARE(window->page(), SyncWindow::Page::Preview);
    QVERIFY(child<QLabel>(window, "syncSpaceNeedsFfmpeg")->isVisibleTo(window));
    QVERIFY(child<QWidget>(window, "syncInstall")->isVisibleTo(window));
    QVERIFY(!child<QPushButton>(window, "syncGo")->isEnabled());
    // The plan is not made with the box on.
    QCOMPARE(window->plan().copies.first().path, QStringLiteral("Music/new.flac"));

    found = true;
    child<QPushButton>(window, "syncCheckAgain")->click();
    QTRY_COMPARE(window->page(), SyncWindow::Page::Preview);
    QCOMPARE(window->plan().copies.first().path, QStringLiteral("Music/new.mp3"));
    QVERIFY(child<QPushButton>(window, "syncGo")->isEnabled());
    QVERIFY(!child<QWidget>(window, "syncInstall")->isVisibleTo(window));
    QVERIFY(child<QWidget>(window, "syncRowConvert")->isVisibleTo(window));
    QCOMPARE(child<QLabel>(window, "syncRowConvertValue")->text(), QStringLiteral("1 file"));
    QVERIFY(child<QLabel>(window, "syncRowCopyValue")->text().contains(QStringLiteral("about ")));
}

// Section 9.2: nothing to do, Eject instead of Sync.
void TstSyncManager::upToDatePage()
{
    Setup s(models_);
    SyncManager *manager = s.manager();
    manager->setSpaceSource(roomy);
    // The folders of the library, empty ones too (Q21), are on the iPod already.
    QDirIterator folders(s.library, QDir::Dirs | QDir::NoDotAndDotDot,
                         QDirIterator::Subdirectories);
    while (folders.hasNext())
        QDir().mkpath(
            QDir(s.volume.path()).filePath(QDir(s.library).relativeFilePath(folders.next())));
    for (const char *area : {"Music", "Podcasts", "Audiobooks", "Playlists"})
        QDir().mkpath(QDir(s.volume.path()).filePath(QString::fromLatin1(area)));
    SyncWindow *window = manager->open(kPort);
    QTRY_COMPARE(window->page(), SyncWindow::Page::Preview);
    QVERIFY2(window->plan().isEmpty(), qPrintable(sync::planLogText(window->plan(), true) +
                                                  window->plan().folders.join('|')));
    QCOMPARE(child<QLabel>(window, "syncUpToDate")->text(),
             QStringLiteral("The iPod is up to date."));
    QVERIFY(child<QLabel>(window, "syncUpToDate")->isVisibleTo(window));
    QVERIFY(!child<QPushButton>(window, "syncGo")->isVisibleTo(window));
    QVERIFY(child<QPushButton>(window, "syncEject")->isVisibleTo(window));
    QCOMPARE(child<QPushButton>(window, "syncEject")->property("role").toString(),
             QStringLiteral("primary"));
    QVERIFY(child<QPushButton>(window, "syncClose")->isVisibleTo(window));
    // The main button is the last one on the right, after Close.
    QPushButton *ejectButton = child<QPushButton>(window, "syncEject");
    QLayout *footer = ejectButton->parentWidget()->layout();
    QVERIFY(footer->indexOf(ejectButton) >
            footer->indexOf(child<QPushButton>(window, "syncClose")));

    // No eject operation on this system: no Eject, no box.
    manager->setEjectAvailable(false);
    window->close();
    QTRY_VERIFY(!manager->windowOpen(kPort));
    window = manager->open(kPort);
    QTRY_COMPARE(window->page(), SyncWindow::Page::Preview);
    QVERIFY(!child<QPushButton>(window, "syncEject")->isVisibleTo(window));
    QVERIFY(!child<QCheckBox>(window, "syncEjectBox")->isVisibleTo(window));
}

// Section 7.3: the question only with removals, then the run and its end page.
void TstSyncManager::removalQuestionAndRun()
{
    Setup s(models_);
    SyncManager *manager = s.manager();
    manager->setSpaceSource(roomy);
    writeFile(QDir(s.library).filePath(QStringLiteral("Music/Rap/one.mp3")));
    writeFile(QDir(s.volume.path()).filePath(QStringLiteral("Music/gone.mp3")));
    SyncWindow *window = manager->open(kPort);
    QTRY_COMPARE(window->page(), SyncWindow::Page::Preview);
    QList<int> asked;
    bool answer = false;
    window->setRemovalAsker([&](int files) {
        asked << files;
        return answer;
    });
    QPushButton *go = child<QPushButton>(window, "syncGo");
    go->click();
    QCOMPARE(asked, QList<int>({1}));
    QCOMPARE(window->page(), SyncWindow::Page::Preview);
    QVERIFY(!manager->running());
    QVERIFY(QFile::exists(QDir(s.volume.path()).filePath(QStringLiteral("Music/gone.mp3"))));

    answer = true;
    QSignalSpy finished(manager, &SyncManager::runFinished);
    go->click();
    QCOMPARE(window->page(), SyncWindow::Page::Running);
    QVERIFY(child<QPushButton>(window, "syncStop")->isVisibleTo(window));
    QVERIFY(!go->isVisibleTo(window));
    QVERIFY(finished.wait(20000));
    QCOMPARE(window->page(), SyncWindow::Page::End);
    QVERIFY(!QFile::exists(QDir(s.volume.path()).filePath(QStringLiteral("Music/gone.mp3"))));
    QVERIFY(QFile::exists(QDir(s.volume.path()).filePath(QStringLiteral("Music/Rap/one.mp3"))));
    QCOMPARE(child<QLabel>(window, "syncEndFirst")->text(),
             QStringLiteral("The iPod is up to date."));
    QCOMPARE(child<QLabel>(window, "syncEndCounts")->text(), QStringLiteral("1 copied, 1 removed"));
    QVERIFY(!child<QPushButton>(window, "syncAgain")->isVisibleTo(window));
    // The eject was asked after the run, and its result is said (section 8).
    QCOMPARE(s.executor.jobs.size(), 1);
    QCOMPARE(child<QLabel>(window, "syncEndEject")->text(), QStringLiteral("Ejecting"));
    s.actions.next.released = true;
    s.executor.runNext();
    QCOMPARE(child<QLabel>(window, "syncEndEject")->text(),
             QStringLiteral("You can unplug the iPod now."));
    QVERIFY(!child<QPushButton>(window, "syncEject")->isVisibleTo(window));
}

// Section 7.3: a removal that was not shown refuses the run, and the new plan is shown.
void TstSyncManager::planChangedShown()
{
    Setup s(models_);
    SyncManager *manager = s.manager();
    manager->setSpaceSource(roomy);
    const QString gone = QDir(s.volume.path()).filePath(QStringLiteral("Music/gone.mp3"));
    writeFile(gone);
    writeFile(QDir(s.library).filePath(QStringLiteral("Music/one.mp3")));
    SyncWindow *window = manager->open(kPort);
    QTRY_COMPARE(window->page(), SyncWindow::Page::Preview);
    QCOMPARE(window->plan().removals.size(), 1);
    window->setRemovalAsker([](int) { return true; });
    QVERIFY(QFile::remove(gone));
    QSignalSpy finished(manager, &SyncManager::runFinished);
    child<QPushButton>(window, "syncGo")->click();
    QVERIFY(finished.wait(20000));
    const auto result = finished.at(0).at(1).value<sync::SyncResult>();
    QCOMPARE(result.outcome, sync::SyncOutcome::Refused);
    QCOMPARE(result.reason, QStringLiteral("plan-changed"));
    QCOMPARE(window->page(), SyncWindow::Page::Preview);
    QVERIFY(window->plan().removals.isEmpty());
    QVERIFY(child<QLabel>(window, "syncChanged")->isVisibleTo(window));
    QCOMPARE(child<QLabel>(window, "syncChanged")->text(),
             QStringLiteral("The library or the iPod changed. Check the list again."));
    // Nothing was written.
    QVERIFY(!QFile::exists(QDir(s.volume.path()).filePath(QStringLiteral("Music/one.mp3"))));
}

void TstSyncManager::endPagePerOutcome_data()
{
    QTest::addColumn<int>("outcome");
    QTest::addColumn<QString>("first");
    QTest::addColumn<bool>("again");
    using O = sync::SyncOutcome;
    QTest::newRow("done") << int(O::Done) << "The iPod is up to date." << false;
    QTest::newRow("errors") << int(O::DoneWithErrors) << "Some files could not be copied." << true;
    QTest::newRow("stopped") << int(O::Stopped)
                             << "The sync was stopped. The files already copied stay on the iPod."
                             << true;
    QTest::newRow("gone")
        << int(O::DeviceGone)
        << "The iPod was unplugged during the sync. Plug it in again and press Sync: the copy goes "
           "on where it stopped."
        << false;
    QTest::newRow("full") << int(O::Full) << "The iPod is full." << true;
    QTest::newRow("streak")
        << int(O::TooManyErrors)
        << "The iPod stopped accepting files. Eject it, plug it in again, and try again." << true;
}

// Section 9.3: the first line, the counts that are not 0, the failed files, and the buttons.
void TstSyncManager::endPagePerOutcome()
{
    QFETCH(int, outcome);
    QFETCH(QString, first);
    QFETCH(bool, again);
    Setup s(models_);
    SyncManager *manager = s.manager();
    manager->setSpaceSource(roomy);
    manager->setEject(kSerial, false);
    SyncWindow *window = manager->open(kPort);
    QTRY_COMPARE(window->page(), SyncWindow::Page::Preview);
    QVERIFY(manager->beginRun(kPort));
    sync::SyncResult result;
    result.outcome = static_cast<sync::SyncOutcome>(outcome);
    result.copied = 845;
    result.replaced = 12;
    result.failed = 1;
    result.failures.append(
        {QStringLiteral("Music/a.mp3"), QStringLiteral("write"), QStringLiteral("x")});
    manager->endRun(kPort, result);
    QCOMPARE(window->page(), SyncWindow::Page::End);
    QCOMPARE(child<QLabel>(window, "syncEndFirst")->text(), first);
    QCOMPARE(child<QLabel>(window, "syncEndCounts")->text(),
             QStringLiteral("845 copied, 12 replaced, 1 failed"));
    QCOMPARE(child<QListWidget>(window, "syncEndFailures")->item(0)->text(),
             QStringLiteral("Music/a.mp3: Could not write to the iPod"));
    QCOMPARE(child<QPushButton>(window, "syncAgain")->isVisibleTo(window), again);
    QCOMPARE(child<QPushButton>(window, "syncClose")->property("role").toString(),
             QStringLiteral("primary"));
    QVERIFY(child<QPushButton>(window, "syncEject")->isVisibleTo(window));
    if (again) {
        child<QPushButton>(window, "syncAgain")->click();
        QTRY_COMPARE(window->page(), SyncWindow::Page::Preview);
    }
}

// Section 8, Q22: a failed eject says so with its message, and offers Eject again.
void TstSyncManager::endPageEjectResult()
{
    Setup s(models_);
    SyncManager *manager = s.manager();
    manager->setSpaceSource(roomy);
    SyncWindow *window = manager->open(kPort);
    QTRY_COMPARE(window->page(), SyncWindow::Page::Preview);
    QVERIFY(manager->beginRun(kPort));
    manager->endRun(kPort, sync::SyncResult());
    s.actions.next.error = DiskError::Busy;
    s.executor.runNext();
    QLabel *line = child<QLabel>(window, "syncEndEject");
    QVERIFY(line->text().startsWith(QStringLiteral("The iPod could not be ejected.")));
    QVERIFY(line->text().size() > 31);
    QPushButton *eject = child<QPushButton>(window, "syncEject");
    QVERIFY(eject->isVisibleTo(window));
    s.actions.next = DiskResult();
    s.actions.next.released = true;
    eject->click();
    s.executor.runNext();
    QCOMPARE(line->text(), QStringLiteral("You can unplug the iPod now."));
    QVERIFY(!eject->isVisibleTo(window));

    // No eject operation: the end page says to eject from the system.
    window->close();
    QTRY_VERIFY(!manager->windowOpen(kPort));
    manager->clearEject(kPort);
    manager->setEjectAvailable(false);
    window = manager->open(kPort);
    QTRY_COMPARE(window->page(), SyncWindow::Page::Preview);
    QVERIFY(manager->beginRun(kPort));
    manager->endRun(kPort, sync::SyncResult());
    QCOMPARE(child<QLabel>(window, "syncEndEject")->text(),
             QStringLiteral("Eject the iPod from the system before you unplug it."));
    QVERIFY(!child<QPushButton>(window, "syncEject")->isVisibleTo(window));
}

// Section 6.4: closing during a run asks first.
void TstSyncManager::closeDuringARunAsks()
{
    Setup s(models_);
    SyncManager *manager = s.manager();
    manager->setSpaceSource(roomy);
    SyncWindow *window = manager->open(kPort);
    QTRY_COMPARE(window->page(), SyncWindow::Page::Preview);
    QVERIFY(manager->beginRun(kPort));
    int asked = 0;
    bool stop = false;
    window->setStopAsker([&] {
        ++asked;
        return stop;
    });
    window->close();
    QCOMPARE(asked, 1);
    QVERIFY(manager->windowOpen(kPort));
    stop = true;
    window->close();
    QCOMPARE(asked, 2);
    QVERIFY(manager->windowOpen(kPort));
    sync::SyncResult stopped;
    stopped.outcome = sync::SyncOutcome::Stopped;
    manager->endRun(kPort, stopped);
    QTRY_VERIFY(!manager->windowOpen(kPort));
}

// Section 9: an unplug while the preview is shown.
void TstSyncManager::unpluggedDuringPreview()
{
    Setup s(models_);
    SyncManager *manager = s.manager();
    manager->setSpaceSource(roomy);
    SyncWindow *window = manager->open(kPort);
    QTRY_COMPARE(window->page(), SyncWindow::Page::Preview);
    s.world.unplug(kPort);
    s.window.tracker()->usbEvent();
    QTRY_COMPARE(window->page(), SyncWindow::Page::Unplugged);
    QCOMPARE(child<QLabel>(window, "syncUnplugged")->text(),
             QStringLiteral("The iPod was unplugged."));
    QVERIFY(child<QPushButton>(window, "syncClose")->isVisibleTo(window));
    QVERIFY(!child<QPushButton>(window, "syncGo")->isVisibleTo(window));
}

// Section 9.2: Eject of the page "up to date", then the volume and the iPod go away: the
// button is never offered again for an iPod that is gone.
void TstSyncManager::ejectFromTheUpToDatePage()
{
    Setup s(models_);
    SyncManager *manager = s.manager();
    manager->setSpaceSource(roomy);
    QDirIterator folders(s.library, QDir::Dirs | QDir::NoDotAndDotDot,
                         QDirIterator::Subdirectories);
    while (folders.hasNext())
        QDir().mkpath(
            QDir(s.volume.path()).filePath(QDir(s.library).relativeFilePath(folders.next())));
    for (const char *area : {"Music", "Podcasts", "Audiobooks", "Playlists"})
        QDir().mkpath(QDir(s.volume.path()).filePath(QString::fromLatin1(area)));
    SyncWindow *window = manager->open(kPort);
    QTRY_COMPARE(window->page(), SyncWindow::Page::Preview);
    QVERIFY(window->plan().isEmpty());
    auto *eject = child<QPushButton>(window, "syncEject");
    QVERIFY(eject->isVisibleTo(window));
    eject->click();
    s.actions.next.released = true;
    s.actions.next.unmounted = 1;
    s.executor.runNext();
    QCOMPARE(manager->ejectState(kPort).status, SyncManager::EjectState::Status::Done);
    QVERIFY(!eject->isVisibleTo(window));
    // The volume goes first (no-volume), then the iPod.
    s.world.ports[kPort].volume.reset();
    s.window.tracker()->usbEvent();
    QVERIFY(!eject->isVisibleTo(window));
    s.world.unplug(kPort);
    s.clock.now += 60'000;
    s.window.tracker()->usbEvent();
    QTRY_COMPARE(window->page(), SyncWindow::Page::Unplugged);
    QVERIFY(!eject->isVisibleTo(window));
}

// Section 6.3: the time left, from the mean rate, after ETA_AFTER_S.
void TstSyncManager::timeLeft()
{
    QVERIFY(SyncWindow::timeLeftText(9000, 1'000'000, 1'000'000'000).isEmpty());
    QCOMPARE(SyncWindow::timeLeftText(20000, 1'000'000, 1'000'000'000),
             QStringLiteral("About 333 minutes left"));
    QCOMPARE(SyncWindow::timeLeftText(20000, 500'000'000, 1'000'000'000),
             QStringLiteral("Less than a minute left"));
    QCOMPARE(SyncWindow::sizeText(6'300'000'000), QStringLiteral("6.3 GB"));
    QCOMPARE(SyncWindow::sizeText(81'000'000), QStringLiteral("81.0 MB"));
}

// Section 9.4: the boxes show what is kept for the serial, and keep what is changed.
void TstSyncManager::checkBoxesOfTheWindow()
{
    Setup s(models_);
    SyncManager *manager = s.manager();
    manager->setSpaceSource(roomy);
    manager->setMirror(kSerial, false);
    SyncWindow *window = manager->open(kPort);
    QTRY_COMPARE(window->page(), SyncWindow::Page::Preview);
    QVERIFY(!child<QCheckBox>(window, "syncMirror")->isChecked());
    QVERIFY(child<QCheckBox>(window, "syncEjectBox")->isChecked());
    child<QCheckBox>(window, "syncEjectBox")->click();
    QVERIFY(!manager->ejectFor(kSerial));
}

// Section 13: no name of a folder or a file in the lines written by a run.
void TstSyncManager::journalHasNoNames()
{
    Setup s(models_);
    SyncManager *manager = s.manager();
    manager->setSpaceSource(roomy);
    writeFile(QDir(s.library).filePath(QStringLiteral("Music/SecretArtist/SecretTrack.mp3")));
    writeFile(QDir(s.volume.path()).filePath(QStringLiteral("Music/SecretGone/Leftover.mp3")));
    SyncWindow *window = manager->open(kPort);
    QTRY_COMPARE(window->page(), SyncWindow::Page::Preview);
    window->setRemovalAsker([](int) { return true; });
    QSignalSpy finished(manager, &SyncManager::runFinished);
    child<QPushButton>(window, "syncGo")->click();
    QVERIFY(finished.wait(20000));
    int syncLines = 0;
    for (const journal::Entry &entry : s.window.journal()->entries()) {
        QVERIFY2(!entry.text.contains(QStringLiteral("Secret")), qPrintable(entry.text));
        QVERIFY2(!entry.text.contains(QStringLiteral("Leftover")), qPrintable(entry.text));
        if (entry.text.startsWith(QStringLiteral("plan:")) ||
            entry.text.startsWith(QStringLiteral("sync done")))
            ++syncLines;
    }
    QVERIFY(syncLines >= 2);
}

QTEST_MAIN(TstSyncManager)
#include "tst_syncmanager.moc"
