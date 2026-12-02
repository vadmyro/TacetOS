// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "checks.h"
#include "home/homescreen.h"
#include "library/librarycontroller.h"
#include "library/libraryempty.h"
#include "library/libraryframe.h"
#include "library/librarysidebar.h"
#include "library/tosortpage.h"
#include "location.h"
#include "mainwindow.h"
#include "runner.h"

#include <QDir>
#include <QFile>
#include <QFrame>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QTest>

using namespace tacetos;
using namespace tacetos::device;
using tacetos::library::LibraryState;

namespace {

class EmptyWorld : public DeviceSource
{
public:
    std::optional<QList<UsbDevice>> readUsb() override { return QList<UsbDevice>(); }
    PortReading readPort(const UsbDevice &) override { return PortReading(); }
};

class FixedClock : public Clock
{
public:
    qint64 nowMs() const override { return 0; }
};

class NoActions : public DiskActions
{
public:
    DiskResult run(OperationKind, const QString &) override { return DiskResult(); }
};

class NoExecutor : public Executor
{
public:
    bool submit(Job) override { return false; }
};

// A window on an empty world, with a data folder and a place for music folders of its own.
struct Parts
{
    EmptyWorld world;
    FixedClock clock;
    NoActions actions;
    NoExecutor executor;
    QTemporaryDir data;
    QTemporaryDir area;

    MainWindow *makeWindow() { return new MainWindow(&world, &clock, &actions, &executor, {}); }

    QString makeFolder(const QString &name)
    {
        QDir(area.path()).mkpath(name);
        return QDir(area.path()).filePath(name);
    }
};

// Makes a folder the library, with the checks of the app.
bool chooseReady(MainWindow &window, const QString &folder)
{
    window.libraryEmpty()->setFolderPicker([folder] { return folder; });
    window.libraryEmpty()->chooseFolder();
    return window.library()->state() == LibraryState::Ready;
}

} // namespace

class TestLibraryWindow : public QObject
{
    Q_OBJECT

private slots:
    void withoutLibraryOnlyIpods();
    void fourItemsStartOnIpodsAndSize();
    void notSetDisablesPages();
    void unavailableShowsThePath();
    void everyRefusalHasItsText();
    void confirmationIsAskedThenApplied();
    void readyPagesAndCounts();
    void statusOfEachPhaseAndStop();
    void keysChangeThePage();
    void headerButtonOfEachPage();
    void brokenSettingsShowTheBanner();
    void quittingWaitsForTheWorker();
    void toSortShowsItsPlanAfterChoiceAndStart();
};

void TestLibraryWindow::withoutLibraryOnlyIpods()
{
    Parts parts;
    std::unique_ptr<MainWindow> window(parts.makeWindow());
    QVERIFY(window->sidebar()->item(MainPage::Ipods)->isVisibleTo(window.get()) ||
            !window->sidebar()->isHidden());
    QVERIFY(window->sidebar()->item(MainPage::Library)->isHidden());
    QVERIFY(window->sidebar()->item(MainPage::ToSort)->isHidden());
    QVERIFY(window->sidebar()->item(MainPage::Rules)->isHidden());
    QCOMPARE(window->pages()->count(), 1);
    QVERIFY(!window->library());
}

void TestLibraryWindow::fourItemsStartOnIpodsAndSize()
{
    Parts parts;
    std::unique_ptr<MainWindow> window(parts.makeWindow());
    window->attachLibrary(parts.data.path());
    QCOMPARE(window->size(), QSize(1100, 720));
    QCOMPARE(window->minimumSize(), QSize(900, 600));
    QCOMPARE(window->currentPage(), MainPage::Ipods);
    QCOMPARE(window->pages()->currentWidget(), static_cast<QWidget *>(window->homeScreen()));
    const QStringList names = {QStringLiteral("iPods"), QStringLiteral("Library"),
                               QStringLiteral("To sort"), QStringLiteral("Rules")};
    for (int i = 0; i < 4; ++i) {
        const QPushButton *item = window->sidebar()->item(MainPage(i));
        QVERIFY(!item->isHidden());
        QVERIFY(item->accessibleName().startsWith(names[i]));
    }
    QCOMPARE(window->sidebar()->item(MainPage::Ipods)->isChecked(), true);
    QCOMPARE(window->sidebar()->width(), 200);
}

void TestLibraryWindow::notSetDisablesPages()
{
    Parts parts;
    std::unique_ptr<MainWindow> window(parts.makeWindow());
    window->attachLibrary(parts.data.path());
    QCOMPARE(window->library()->state(), LibraryState::NotSet);
    QVERIFY(window->sidebar()->item(MainPage::Library)->isEnabled());
    QVERIFY(!window->sidebar()->item(MainPage::ToSort)->isEnabled());
    QVERIFY(!window->sidebar()->item(MainPage::Rules)->isEnabled());
    QVERIFY(window->sidebar()->countLabel(MainPage::Library)->isHidden());
    window->showPage(MainPage::ToSort);
    QCOMPARE(window->currentPage(), MainPage::Ipods);
    window->showPage(MainPage::Library);
    QCOMPARE(window->currentPage(), MainPage::Library);
    QCOMPARE(window->libraryEmpty()->title()->text(), QStringLiteral("Choose your music folder."));
    QVERIFY(!window->libraryEmpty()->chooseButton()->isHidden());
    QVERIFY(window->libraryEmpty()->tryAgainButton()->isHidden());
}

void TestLibraryWindow::unavailableShowsThePath()
{
    Parts parts;
    const QString folder = parts.makeFolder(QStringLiteral("Music box"));
    QVERIFY(library::saveLocation(parts.data.path(), folder));
    QVERIFY(QDir(folder).removeRecursively());
    std::unique_ptr<MainWindow> window(parts.makeWindow());
    window->attachLibrary(parts.data.path());
    QCOMPARE(window->library()->state(), LibraryState::Unavailable);
    QCOMPARE(window->libraryEmpty()->title()->text(),
             QStringLiteral("Your music folder cannot be found."));
    QVERIFY(window->libraryEmpty()->hint()->text().contains(folder));
    QVERIFY(!window->libraryEmpty()->tryAgainButton()->isHidden());
    QVERIFY(!window->sidebar()->item(MainPage::ToSort)->isEnabled());
    // The disk is back: Try again finds it.
    QVERIFY(QDir(parts.area.path()).mkpath(QStringLiteral("Music box")));
    window->libraryEmpty()->tryAgainButton()->click();
    QTRY_COMPARE(window->library()->state(), LibraryState::Ready);
    QVERIFY(window->sidebar()->item(MainPage::ToSort)->isEnabled());
}

void TestLibraryWindow::everyRefusalHasItsText()
{
    Parts parts;
    std::unique_ptr<MainWindow> window(parts.makeWindow());
    window->attachLibrary(parts.data.path());
    window->showPage(MainPage::Library);

    window->libraryEmpty()->setFolderPicker(
        [&] { return parts.area.filePath(QStringLiteral("nope")); });
    window->libraryEmpty()->chooseFolder();
    QCOMPARE(window->libraryEmpty()->refusal()->text(),
             QStringLiteral("This folder cannot be found."));

    // The folder of the data of the app.
    window->libraryEmpty()->setFolderPicker([&] { return parts.data.path(); });
    window->libraryEmpty()->chooseFolder();
    QCOMPARE(window->libraryEmpty()->refusal()->text(),
             QStringLiteral("This folder belongs to TacetOS itself. Choose another one."));

    // The home folder, here a folder of the test.
    const QString home = parts.makeFolder(QStringLiteral("home"));
    window->library()->setHomeFolder(home);
    window->libraryEmpty()->setFolderPicker([&] { return home; });
    window->libraryEmpty()->chooseFolder();
    QCOMPARE(window->libraryEmpty()->refusal()->text(),
             QStringLiteral("Choose a folder of its own for your music, not a whole disk or your "
                            "home folder."));

    // A folder on an iPod: the mount points are given by the window.
    const QString mount = parts.makeFolder(QStringLiteral("ipod"));
    const QString inside = parts.makeFolder(QStringLiteral("ipod/Music box"));
    window->library()->setIpodMounts([mount] { return QStringList{mount}; });
    window->libraryEmpty()->setFolderPicker([&] { return inside; });
    window->libraryEmpty()->chooseFolder();
    QCOMPARE(window->libraryEmpty()->refusal()->text(),
             QStringLiteral("This folder is on an iPod. Choose a folder on this computer."));
    QCOMPARE(window->library()->state(), LibraryState::NotSet);

    // Cancel changes nothing.
    window->libraryEmpty()->setFolderPicker([] { return QString(); });
    window->libraryEmpty()->chooseFolder();
    QCOMPARE(window->library()->state(), LibraryState::NotSet);
}

void TestLibraryWindow::confirmationIsAskedThenApplied()
{
    Parts parts;
    std::unique_ptr<MainWindow> window(parts.makeWindow());
    window->attachLibrary(parts.data.path());
    const QString folder = parts.makeFolder(QStringLiteral("Mine"));
    QFile file(QDir(folder).filePath(QStringLiteral("notes.txt")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();

    int asked = 0;
    window->libraryEmpty()->setFolderPicker([folder] { return folder; });
    window->libraryEmpty()->setConfirmation([&asked] {
        ++asked;
        return false;
    });
    window->libraryEmpty()->chooseFolder();
    QCOMPARE(asked, 1);
    QCOMPARE(window->library()->state(), LibraryState::NotSet);
    QVERIFY(!QFile::exists(QDir(folder).filePath(QStringLiteral("Music"))));

    window->libraryEmpty()->setConfirmation([&asked] {
        ++asked;
        return true;
    });
    window->libraryEmpty()->chooseFolder();
    QCOMPARE(asked, 2);
    QCOMPARE(window->library()->state(), LibraryState::Ready);
    QVERIFY(QFileInfo(QDir(folder).filePath(QStringLiteral("Music"))).isDir());
    QVERIFY(QFile::exists(QDir(folder).filePath(QStringLiteral("notes.txt"))));
}

void TestLibraryWindow::readyPagesAndCounts()
{
    Parts parts;
    std::unique_ptr<MainWindow> window(parts.makeWindow());
    window->attachLibrary(parts.data.path());
    QVERIFY(chooseReady(*window, parts.makeFolder(QStringLiteral("Lib"))));
    QVERIFY(window->sidebar()->item(MainPage::ToSort)->isEnabled());
    QVERIFY(window->sidebar()->item(MainPage::Rules)->isEnabled());
    QCOMPARE(window->library()->worker() != nullptr, true);
    // The list takes the place of the empty page.
    auto *body = window->libraryFrame(MainPage::Library)
                     ->findChild<QStackedWidget *>(QStringLiteral("libraryBody"));
    QCOMPARE(body->currentIndex(), 1);
    // To sort is hidden at 0 and Library shows its count.
    QVERIFY(window->sidebar()->countLabel(MainPage::ToSort)->isHidden());
    QVERIFY(!window->sidebar()->countLabel(MainPage::Library)->isHidden());
    QCOMPARE(window->sidebar()->countLabel(MainPage::Library)->text(), QLocale().toString(0));
    // The home screen is the first page, and iPods has no count at 0.
    QVERIFY(window->sidebar()->countLabel(MainPage::Ipods)->isHidden());
    QTRY_COMPARE(window->library()->status().state, ScanState::Done);
}

void TestLibraryWindow::statusOfEachPhaseAndStop()
{
    Parts parts;
    std::unique_ptr<MainWindow> window(parts.makeWindow());
    window->attachLibrary(parts.data.path());
    QVERIFY(chooseReady(*window, parts.makeFolder(QStringLiteral("Lib"))));
    QTRY_COMPARE(window->library()->status().state, ScanState::Done);
    LibrarySidebar *bar = window->sidebar();
    QCOMPARE(bar->statusFirstLine()->text(), QStringLiteral("Up to date"));
    QVERIFY(bar->stopButton()->isHidden());

    auto *worker = window->library()->worker();
    emit worker->scanProgress(library::ScanPhase::Listing, 42, 0);
    QCOMPARE(bar->statusFirstLine()->text(), QStringLiteral("Looking for files"));
    QCOMPARE(bar->statusSecondLine()->text(), QStringLiteral("42 found"));
    QVERIFY(!bar->stopButton()->isHidden());
    QVERIFY(bar->statusBar()->isHidden());

    emit worker->scanProgress(library::ScanPhase::Reading, 1204, 6310);
    QCOMPARE(bar->statusFirstLine()->text(), QStringLiteral("Reading"));
    QCOMPARE(bar->statusSecondLine()->text(),
             QStringLiteral("%1 of %2").arg(QLocale().toString(1204), QLocale().toString(6310)));
    QVERIFY(!bar->statusBar()->isHidden());
    QCOMPARE(bar->statusBar()->value(), 1204);
    QCOMPARE(bar->statusBar()->maximum(), 6310);

    window->library()->showJob(QStringLiteral("Sorting"), 3, 10);
    QCOMPARE(bar->statusFirstLine()->text(), QStringLiteral("Sorting"));
    QVERIFY(bar->stopButton()->isHidden());
    window->library()->clearJob();
    QCOMPARE(bar->statusFirstLine()->text(), QStringLiteral("Up to date"));

    library::ScanResult stopped;
    stopped.outcome = library::ScanOutcome::Stopped;
    emit worker->scanFinished(stopped);
    QCOMPARE(bar->statusFirstLine()->text(), QStringLiteral("Scan stopped"));
    library::ScanResult failed;
    failed.outcome = library::ScanOutcome::Failed;
    failed.error = QStringLiteral("walk");
    emit worker->scanFinished(failed);
    QCOMPARE(bar->statusFirstLine()->text(), QStringLiteral("Scan failed"));
    QCOMPARE(bar->statusSecondLine()->text(), QStringLiteral("The music folder cannot be read."));

    // Stop is in the sidebar while a scan runs, and asks the controller.
    emit worker->scanProgress(library::ScanPhase::Reading, 1, 2);
    QSignalSpy spy(bar, &LibrarySidebar::stopRequested);
    bar->stopButton()->click();
    QCOMPARE(spy.count(), 1);
}

void TestLibraryWindow::keysChangeThePage()
{
    Parts parts;
    std::unique_ptr<MainWindow> window(parts.makeWindow());
    window->attachLibrary(parts.data.path());
    QVERIFY(chooseReady(*window, parts.makeFolder(QStringLiteral("Lib"))));
    window->show();
    QVERIFY(QTest::qWaitForWindowActive(window.get()));
    const MainPage pages[4] = {MainPage::Ipods, MainPage::Library, MainPage::ToSort,
                               MainPage::Rules};
    for (int i = 3; i >= 0; --i) {
        QTest::keyClick(window.get(), Qt::Key_1 + i, Qt::ControlModifier);
        QCOMPARE(window->currentPage(), pages[i]);
        QVERIFY(window->sidebar()->item(pages[i])->isChecked());
    }
    // F5 on Rescan pages asks for a scan, and does nothing on Rules.
    window->showPage(MainPage::Library);
    QSignalSpy started(window->library()->worker(), &library::LibraryWorker::scanStarted);
    QTest::keyClick(window.get(), Qt::Key_F5);
    QTRY_VERIFY(started.count() >= 1);
}

void TestLibraryWindow::headerButtonOfEachPage()
{
    Parts parts;
    std::unique_ptr<MainWindow> window(parts.makeWindow());
    window->attachLibrary(parts.data.path());
    QVERIFY(chooseReady(*window, parts.makeFolder(QStringLiteral("Lib"))));
    QCOMPARE(window->headerButton(MainPage::Ipods)->text(), QStringLiteral("Refresh"));
    QCOMPARE(window->headerButton(MainPage::Library)->text(), QStringLiteral("Rescan"));
    QCOMPARE(window->headerButton(MainPage::ToSort)->text(), QStringLiteral("Rescan"));
    QVERIFY(window->headerButton(MainPage::Rules) == nullptr);
    // One header over the whole width, above the sidebar, with the button of the page shown.
    const auto headers = window->findChildren<QFrame *>(QStringLiteral("header"));
    QCOMPARE(headers.size(), 1);
    QVERIFY(!window->sidebar()->isAncestorOf(headers.first()));
    QVERIFY(!window->pages()->isAncestorOf(headers.first()));
    QVERIFY(!window->headerButton(MainPage::Ipods)->isHidden());
    QVERIFY(window->headerButton(MainPage::Library)->isHidden());
    window->showPage(MainPage::Library);
    QVERIFY(window->headerButton(MainPage::Ipods)->isHidden());
    QVERIFY(!window->headerButton(MainPage::Library)->isHidden());
    window->showPage(MainPage::Rules);
    QVERIFY(window->headerButton(MainPage::Ipods)->isHidden());
    QVERIFY(window->headerButton(MainPage::Library)->isHidden());
    window->showPage(MainPage::Library);
    QTRY_COMPARE(window->library()->status().state, ScanState::Done);
    QSignalSpy started(window->library()->worker(), &library::LibraryWorker::scanStarted);
    window->headerButton(MainPage::Library)->click();
    QTRY_VERIFY(started.count() >= 1);
}

void TestLibraryWindow::brokenSettingsShowTheBanner()
{
    Parts parts;
    std::unique_ptr<MainWindow> window(parts.makeWindow());
    window->attachLibrary(parts.data.path());
    const QString folder = parts.makeFolder(QStringLiteral("Lib"));
    QVERIFY(chooseReady(*window, folder));
    LibraryFrame *toSort = window->libraryFrame(MainPage::ToSort);
    LibraryFrame *rules = window->libraryFrame(MainPage::Rules);
    QVERIFY(toSort->banner()->isHidden());

    QFile file(QDir(folder).filePath(QStringLiteral("Library.json")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("{ not json");
    file.close();
    toSort->bannerButton()->click();
    QVERIFY(!toSort->banner()->isHidden());
    QVERIFY(!rules->banner()->isHidden());
    QVERIFY(
        toSort->bannerText()->text().startsWith(QStringLiteral("Library.json cannot be used:")));
    QVERIFY(toSort->bannerText()->text().endsWith(
        QStringLiteral("Fix the file, then press Try again.")));
    // The Library page still shows its list: the banner is for the two other pages.
    QVERIFY(!window->library()->settingsProblem().isEmpty());

    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write("{}");
    file.close();
    rules->bannerButton()->click();
    QVERIFY(toSort->banner()->isHidden());
    QVERIFY(rules->banner()->isHidden());
}

void TestLibraryWindow::quittingWaitsForTheWorker()
{
    Parts parts;
    std::unique_ptr<MainWindow> window(parts.makeWindow());
    window->attachLibrary(parts.data.path());
    QVERIFY(chooseReady(*window, parts.makeFolder(QStringLiteral("Lib"))));
    QVERIFY(window->close());
    // The worker is done: a later job does not run.
    QSignalSpy finished(window->library()->worker(), &library::LibraryWorker::jobFinished);
    window->library()->worker()->runJob([](library::LibraryCache &, const QString &) {});
    QTest::qWait(50);
    QCOMPARE(finished.count(), 0);
}

void TestLibraryWindow::toSortShowsItsPlanAfterChoiceAndStart()
{
    // The pages listen to the worker the library has when it says its state: the state is said
    // again once the worker exists, after a choice and after a start with a library already set.
    Parts parts;
    const QString folder = parts.makeFolder(QStringLiteral("Lib"));
    {
        std::unique_ptr<MainWindow> window(parts.makeWindow());
        window->attachLibrary(parts.data.path());
        QVERIFY(chooseReady(*window, folder));
        QSignalSpy shown(window->toSortPage(), &ToSortPage::planShown);
        window->showPage(MainPage::ToSort);
        QVERIFY(shown.wait(5000));
    }
    std::unique_ptr<MainWindow> window(parts.makeWindow());
    window->attachLibrary(parts.data.path());
    QCOMPARE(window->library()->state(), LibraryState::Ready);
    QSignalSpy shown(window->toSortPage(), &ToSortPage::planShown);
    window->showPage(MainPage::ToSort);
    QVERIFY(shown.wait(5000));
}

QTEST_MAIN(TestLibraryWindow)
#include "tst_librarywindow.moc"
