// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// The sync manager and its card (docs/specs/sync.md sections 2.1, 8, 9, 9.4, 10 and 11): a fake
// source, a fake clock, fake disk actions and a folder as the volume. Nothing reads the real
// /sys, nothing writes to a real iPod, and the settings go to a folder of the test.

#include "constants.h"
#include "home/homescreen.h"
#include "ipodfiles/filesmanager.h"
#include "ipodfiles/filesmodel.h"
#include "ipodfiles/fileswindow.h"
#include "library/librarycontroller.h"
#include "library/libraryempty.h"
#include "mainwindow.h"
#include "models.h"
#include "sync/syncmanager.h"
#include "worker.h"

#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLayout>
#include <QMimeData>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeView>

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

void write(const QString &path, const QByteArray &data = "data")
{
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(data);
}

QStringList names(const FilesModel *model, const QModelIndex &parent)
{
    QStringList found;
    for (int row = 0; row < model->rowCount(parent); ++row)
        found << model->index(row, 0, parent).data().toString();
    return found;
}

} // namespace

// `ipod-files.md` section 13, "Window and card" and the hold of "Run". The volume is a folder.
class TstFiles : public QObject
{
    Q_OBJECT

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
    QTemporaryDir settings_;

    // The window of the iPod, with the answers of the test.
    struct Opened
    {
        FilesWindow *window = nullptr;
        QList<FilesQuestion> asked;
        QList<int> answers;
    };

    void open(Setup &s, Opened &opened)
    {
        const QString root = s.volume.path();
        write(root + "/Music/Rap/track 10.mp3");
        write(root + "/Music/Rap/track 2.mp3");
        write(root + "/Playlists/mine.m3u8", "#EXTM3U\n#TACETOS\n");
        write(root + "/iPod_Control/thing");
        write(root + "/" + QString(device::kFirmwareFolder).toUpper() + "/file");
        write(root + "/.secret");
        write(root + "/notes.txt");
        opened.window = s.window.filesManager()->open(kPort);
        QVERIFY(opened.window);
        opened.window->setAsker([&opened](FilesQuestion &question) {
            opened.asked << question;
            return opened.answers.isEmpty() ? int(question.buttons.size()) - 1
                                            : opened.answers.takeFirst();
        });
        QTRY_COMPARE(names(opened.window->model(), opened.window->model()->rootIndex()),
                     QStringList({"iPod_Control", "Music", "Playlists", "notes.txt"}));
    }

    static void select(FilesWindow *window, const QString &path)
    {
        QTRY_VERIFY(window->model()->indexOf(path).isValid());
        window->view()->selectionModel()->select(window->model()->indexOf(path),
                                                 QItemSelectionModel::ClearAndSelect |
                                                     QItemSelectionModel::Rows);
    }

private slots:
    void initTestCase()
    {
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings_.path());
        const ModelList list = loadModels(QStringLiteral(":/data/models.toml"));
        models_ = list.models;
    }

    void cardHasFilesAndMore()
    {
        Setup s(models_);
        QTRY_COMPARE(s.window.homeScreen()->cards().size(), 1);
        IpodCard *card = s.window.homeScreen()->cards().first();
        QTRY_COMPARE(card->openButton()->text(), QStringLiteral("Files"));
        QVERIFY(!card->moreButton()->isHidden());
        card->openButton()->click();
        FilesWindow *window = s.window.filesManager()->windowFor(kPort);
        QVERIFY(window);
        QCOMPARE(s.window.filesManager()->open(kPort), window);
    }

    void treeAndDrag()
    {
        Setup s(models_);
        Opened o;
        open(s, o);
        FilesModel *model = o.window->model();
        QCOMPARE(model->supportedDragActions(), Qt::DropActions(Qt::CopyAction));
        QVERIFY(model->indexOf("iPod_Control")
                    .data(Qt::AccessibleTextRole)
                    .toString()
                    .endsWith("protected"));
        auto *box = o.window->findChild<QCheckBox *>("showHiddenBox");
        box->setChecked(true);
        QTRY_VERIFY(names(model, model->rootIndex()).contains(".secret"));
        QCOMPARE(names(model, model->rootIndex()).size(), 5);
        QVERIFY(QSettings().value("ipodFiles/showHidden").toBool());
        box->setChecked(false);
        o.window->view()->expand(model->indexOf("Music"));
        o.window->view()->expand(model->indexOf("Music/Rap"));
        QTRY_COMPARE(names(model, model->indexOf("Music/Rap")),
                     QStringList({"track 2.mp3", "track 10.mp3"}));
        QVERIFY(!o.window->acceptsDrop("iPod_Control"));
        QVERIFY(o.window->acceptsDrop("Music"));
    }

    void dropInsideIsAMoveAndAsks()
    {
        Setup s(models_);
        Opened o;
        open(s, o);
        const QString root = s.volume.path();
        write(s.library + "/Music/Rap/track 2.mp3");
        // Out of the areas to the root: the volume only, no question for a file of its own.
        o.window->dropPaths({root + "/notes.txt"}, "Playlists");
        QTRY_VERIFY(QFile::exists(root + "/Playlists/notes.txt"));
        QVERIFY(!QFile::exists(root + "/notes.txt"));
        QVERIFY(o.asked.isEmpty());
        QTRY_VERIFY(!s.window.filesManager()->writing(kPort));
        // Delete in a mirrored area: three buttons, here the iPod only.
        o.window->view()->expand(o.window->model()->indexOf("Music"));
        o.window->view()->expand(o.window->model()->indexOf("Music/Rap"));
        select(o.window, "Music/Rap/track 2.mp3");
        o.answers = {1};
        o.window->deleteSelected();
        QCOMPARE(o.asked.size(), 1);
        QCOMPARE(o.asked.first().buttons.size(), 3);
        QTRY_VERIFY(!QFile::exists(root + "/Music/Rap/track 2.mp3"));
        QVERIFY(QFile::exists(s.library + "/Music/Rap/track 2.mp3"));
        QTRY_VERIFY(!o.window->findChild<QLabel *>("menusLine")->isHidden());
    }

    void nothingElseDuringAWrite()
    {
        Setup s(models_);
        Opened o;
        open(s, o);
        QTRY_COMPARE(s.window.homeScreen()->cards().size(), 1);
        IpodCard *card = s.window.homeScreen()->cards().first();
        FilesManager *files = s.window.filesManager();
        auto *eject = card->findChild<QPushButton *>("ejectButton");
        QVERIFY(files->beginWrite(kPort));
        QVERIFY(!eject->isEnabled());
        files->endWrite(kPort);
        QVERIFY(eject->isEnabled());

        // An operation of the disk holds the iPod: the change is refused with its reason.
        eject->click();
        QVERIFY(files->busy(kPort));
        o.window->view()->selectionModel()->clear();
        o.window->dropPaths({s.volume.path() + "/notes.txt"}, "Playlists");
        QCOMPARE(o.asked.size(), 1);
        QCOMPARE(o.asked.first().text, QStringLiteral("Wait for the current change to end."));
        QVERIFY(!QFile::exists(s.volume.path() + "/Playlists/notes.txt"));
    }

    void leftOutFilesAreTold()
    {
#ifdef Q_OS_WIN
        QSKIP("Windows cannot make a file with a reserved name");
#else
        Setup s(models_);
        Opened o;
        open(s, o);
        QTemporaryDir computer;
        write(computer.filePath("pack/good.txt"));
        write(computer.filePath("alone/nul.txt"));
        o.window->dropPaths({computer.filePath("alone/nul.txt")}, "Playlists");
        QCOMPARE(o.asked.size(), 1);
        QVERIFY(o.asked.last().text.contains("nul.txt: Name not allowed on the iPod"));
        write(computer.filePath("pack/nul.txt"));
        o.window->dropPaths({computer.filePath("pack")}, "Playlists");
        QTRY_COMPARE(o.asked.size(), 2);
        QVERIFY(o.asked.last().text.startsWith("1 item was not copied:"));
#endif
    }

    void appPlaylistAsksFirst()
    {
        Setup s(models_);
        Opened o;
        open(s, o);
        o.window->view()->expand(o.window->model()->indexOf("Playlists"));
        select(o.window, "Playlists/mine.m3u8");
        o.window->deleteSelected(); // cancelled
        QCOMPARE(o.asked.size(), 1);
        QVERIFY(o.asked.first().text.startsWith("This playlist comes from your library."));
        QCOMPARE(o.asked.first().buttons.size(), 2);
        QVERIFY(QFile::exists(s.volume.path() + "/Playlists/mine.m3u8"));
    }

    void holdSyncAndUnplug()
    {
        Setup s(models_);
        Opened o;
        open(s, o);
        QTRY_COMPARE(s.window.homeScreen()->cards().size(), 1);
        IpodCard *card = s.window.homeScreen()->cards().first();
        FilesManager *files = s.window.filesManager();
        SyncManager *sync = s.window.syncManager();
        auto *newFolder = o.window->findChild<QPushButton *>("newFolderButton");

        QVERIFY(files->beginWrite(kPort));
        QVERIFY(!card->syncButton()->isEnabled());
        QCOMPARE(card->syncButton()->toolTip(),
                 QStringLiteral("Files are being changed on this iPod."));
        QVERIFY(!sync->beginRun(kPort));
        files->endWrite(kPort);
        QVERIFY(card->syncButton()->isEnabled());

        QVERIFY(sync->beginRun(kPort));
        QVERIFY(!newFolder->isEnabled());
        QVERIFY(!o.window->acceptsDrop("Music"));
        QVERIFY(!o.window->findChild<QLabel *>("syncLine")->isHidden());
        QVERIFY(!files->beginWrite(kPort));
        sync::SyncResult stopped;
        stopped.outcome = sync::SyncOutcome::Stopped;
        sync->endRun(kPort, stopped);
        QVERIFY(newFolder->isEnabled());

        s.world.unplug(kPort);
        s.window.tracker()->usbEvent();
        s.window.tracker()->diskEvent();
        QTRY_VERIFY(o.window->unplugged());
        QVERIFY(!newFolder->isEnabled());
    }
};

QTEST_MAIN(TstFiles)
#include "tst_files.moc"
