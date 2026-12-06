// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// docs/specs/import.md section 21, "Screens" (the import part) and "Journal".

#include "entry.h"
#include "import/dropframe.h"
#include "import/importsettingsview.h"
#include "import/importsummary.h"
#include "journal.h"
#include "library/librarycontroller.h"
#include "library/libraryempty.h"
#include "library/librarysidebar.h"
#include "library/rulespage.h"
#include "library/tosortpage.h"
#include "mainwindow.h"
#include "runner.h"

#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QLabel>
#include <QMenu>
#include <QMimeData>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

using namespace tacetos;
using namespace tacetos::device;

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

struct Fixture
{
    EmptyWorld world;
    FixedClock clock;
    NoActions actions;
    NoExecutor executor;
    QTemporaryDir data;
    QTemporaryDir area;
    std::unique_ptr<MainWindow> window;
    QString root;

    Fixture() { root = QDir(area.path()).filePath(QStringLiteral("Lib")); }
    ~Fixture() { window.reset(); }

    QString file(const QString &name, const QByteArray &bytes = "not really audio")
    {
        const QString path = QDir(area.path()).filePath(QStringLiteral("Outside/") + name);
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        if (f.open(QIODevice::WriteOnly))
            f.write(bytes);
        return path;
    }

    bool open(bool setFolder = true)
    {
        QDir().mkpath(root);
        window.reset(new MainWindow(&world, &clock, &actions, &executor, {}));
        window->attachLibrary(data.path());
        if (!setFolder)
            return true;
        window->libraryEmpty()->setFolderPicker([this] { return root; });
        window->libraryEmpty()->setConfirmation([] { return true; });
        window->libraryEmpty()->chooseFolder();
        return window->library()->state() == library::LibraryState::Ready;
    }
};

QMimeData *urls(const QStringList &paths)
{
    auto *mime = new QMimeData;
    QList<QUrl> list;
    for (const QString &path : paths)
        list << QUrl::fromLocalFile(path);
    mime->setUrls(list);
    return mime;
}

} // namespace

class TestImportScreens : public QObject
{
    Q_OBJECT

private slots:
    void theKindsOfADrop()
    {
        QCOMPARE(classifyDrop({QStringLiteral("/x/a.mp3"), QStringLiteral("/x/b.zip")}),
                 DropKind::Import);
        QCOMPARE(classifyDrop({QStringLiteral("/x/a.csv"), QStringLiteral("/x/b.TXT")}),
                 DropKind::Lists);
        QCOMPARE(classifyDrop({QStringLiteral("/x/a.csv"), QStringLiteral("/x/b.flac")}),
                 DropKind::Both);
        QCOMPARE(classifyDrop({}), DropKind::None);
        DropFrame frame;
        frame.setKind(DropKind::Import);
        QCOMPARE(frame.text(), QStringLiteral("Drop to import"));
        frame.setKind(DropKind::Lists);
        QCOMPARE(frame.text(), QStringLiteral("Drop to add to To find"));
        frame.setKind(DropKind::Both);
        QCOMPARE(frame.text(), QStringLiteral("Drop to import and add the lists"));
        frame.setKind(DropKind::ChooseFirst);
        QCOMPARE(frame.text(), QStringLiteral("Choose your music folder first."));
        QCOMPARE(frame.accessibleDescription(), frame.text());
        QMimeData web;
        web.setUrls({QUrl(QStringLiteral("https://example.com/a.mp3"))});
        QVERIFY(!isLocalDrop(&web));
    }

    void theFrameAndTheRefusals()
    {
        Fixture f;
        QVERIFY(f.open(false)); // no library folder yet
        f.window->show();
        const QString song = f.file(QStringLiteral("a.mp3"));
        QMimeData *mime = urls({song});
        QDragEnterEvent notSet(QPoint(5, 5), Qt::CopyAction, mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(f.window.get(), &notSet);
        QVERIFY(f.window->dropFrame()->isVisible());
        QCOMPARE(f.window->dropFrame()->text(), QStringLiteral("Choose your music folder first."));
        QVERIFY(!notSet.isAccepted());
        f.window->importPaths({song}); // the drop does nothing: no library folder
        QDragLeaveEvent leaveNotSet;
        QApplication::sendEvent(f.window.get(), &leaveNotSet);
        QVERIFY(!f.window->dropFrame()->isVisible());
        QVERIFY(!f.window->library()->importing());
        delete mime;

        // A library `ready`: the frame says what the drop takes.
        Fixture g;
        QVERIFY(g.open());
        g.window->show();
        const QString list = g.file(QStringLiteral("list.csv"), "Artist,Title\n");
        const QString track = g.file(QStringLiteral("a.mp3"));
        const QPair<QStringList, QString> cases[] = {
            {{track}, QStringLiteral("Drop to import")},
            {{list}, QStringLiteral("Drop to add to To find")},
            {{list, track}, QStringLiteral("Drop to import and add the lists")}};
        for (const auto &c : cases) {
            QMimeData *m = urls(c.first);
            QDragEnterEvent enter(QPoint(5, 5), Qt::CopyAction, m, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(g.window.get(), &enter);
            QVERIFY(g.window->dropFrame()->isVisible());
            QCOMPARE(g.window->dropFrame()->text(), c.second);
            QVERIFY(enter.isAccepted());
            QDragLeaveEvent leave;
            QApplication::sendEvent(g.window.get(), &leave);
            QVERIFY(!g.window->dropFrame()->isVisible());
            delete m;
        }
        QMimeData web;
        web.setUrls({QUrl(QStringLiteral("https://example.com/a.mp3"))});
        QDragEnterEvent webEvent(QPoint(5, 5), Qt::CopyAction, &web, Qt::LeftButton,
                                 Qt::NoModifier);
        webEvent.setAccepted(false);
        QApplication::sendEvent(g.window.get(), &webEvent);
        QVERIFY(!g.window->dropFrame()->isVisible());
    }

    void aDropRunsAnImportAndTheSummaryShowsIt()
    {
        Fixture f;
        QVERIFY(f.open());
        QVERIFY(QTest::qWaitFor(
            [&] { return f.window->library()->status().state == ScanState::Done; }, 10000));
        QSignalSpy finished(f.window->library(), &LibraryController::importFinished);
        const QString song = f.file(QStringLiteral("a.mp3"));
        f.window->importPaths({song});
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 15000);
        QVERIFY(f.window->summaryBar()->isVisible() || !f.window->isVisible());
        QVERIFY(!f.window->summaryBar()->text().isEmpty());
        QVERIFY(QFile::exists(song)); // copied by default
        QVERIFY(!f.window->summaryBar()->text().contains(QStringLiteral("a.mp3")));
        f.window->summaryBar()->closeButton()->click();
        QVERIFY(!f.window->summaryBar()->isVisible());
        QVERIFY(!f.window->library()->importing());
    }

    void theSummaryBarAndItsButtons()
    {
        ImportSummaryBar bar;
        import::ImportReport report;
        report.imported = 12;
        report.toSort = 2;
        report.duplicates = 1;
        report.taken = 15;
        report.duplicateFiles.append({QStringLiteral("/in/a.mp3"), QStringLiteral("Music/a.mp3")});
        bar.showReport(report);
        QVERIFY(bar.text().startsWith(QStringLiteral("12 imported, 2 to sort, 1 duplicate.")));
        QVERIFY(!bar.showToSortButton()->isHidden());
        QVERIFY(!bar.showDetailsButton()->isHidden());
        QCOMPARE(bar.closeButton()->accessibleName(), QStringLiteral("Close"));
        QSignalSpy toSort(&bar, &ImportSummaryBar::showToSortRequested);
        bar.showToSortButton()->click();
        QCOMPARE(toSort.count(), 1);
        QVERIFY(importDetailsText(report).contains(QStringLiteral("Already in your library")));

        import::ImportReport clean;
        clean.imported = 3;
        clean.taken = 3;
        bar.showReport(clean);
        QVERIFY(bar.showToSortButton()->isHidden());
        QVERIFY(bar.showDetailsButton()->isHidden());

        import::ImportReport refused;
        refused.refusal = QStringLiteral("inside-library");
        bar.showReport(refused);
        QCOMPARE(bar.text(), QStringLiteral("This is already in your library."));
        QCOMPARE(bar.textLabel()->property("role").toString(), QStringLiteral("danger"));
        refused.refusal = QStringLiteral("root-missing");
        QCOMPARE(importRefusalText(refused), QStringLiteral("The music folder is gone."));
    }

    void theImportSectionOfRules()
    {
        Fixture f;
        QVERIFY(f.open());
        ImportSettingsView *view = f.window->rulesPage()->importSettings();
        QVERIFY(view);
        QVERIFY(view->copyButton()->isChecked());
        QCOMPARE(view->watchedLabel()->text(), QStringLiteral("None"));
        QCOMPARE(view->chooseButton()->text(), QStringLiteral("Choose..."));
        QVERIFY(view->stopButton()->isHidden());
        view->moveButton()->click();
        QCOMPARE(f.window->library()->importSettings().mode, import::ImportMode::Move);

        // A folder inside the library is refused with its text.
        view->setFolderPicker([&] { return f.root; });
        view->chooseButton()->click();
        QVERIFY(view->messageLabel()->text().contains(QStringLiteral("outside it")));
        QVERIFY(f.window->library()->importSettings().watched.isEmpty());

        const QString watched = QDir(f.area.path()).filePath(QStringLiteral("Downloads"));
        QDir().mkpath(watched);
        view->setFolderPicker([&] { return watched; });
        view->chooseButton()->click();
        QCOMPARE(f.window->library()->importSettings().watched, QDir::cleanPath(watched));
        QCOMPARE(view->chooseButton()->text(), QStringLiteral("Change..."));
        QVERIFY(!view->stopButton()->isHidden());

        // It was saved: a new controller on the same data folder reads it.
        LibraryController again(f.data.path());
        again.start();
        QCOMPARE(again.importSettings().mode, import::ImportMode::Move);
        QCOMPARE(again.importSettings().watched, QDir::cleanPath(watched));
        again.shutdown();

        view->stopButton()->click();
        QVERIFY(f.window->library()->importSettings().watched.isEmpty());
        QCOMPARE(view->watchedLabel()->text(), QStringLiteral("None"));
    }

    void toSortHasImportMusic()
    {
        Fixture f;
        QVERIFY(f.open());
        ToSortPage *page = f.window->toSortPage();
        QCOMPARE(page->importButton()->text(), QStringLiteral("Import music..."));
        QVERIFY(page->importButton()->menu());
        QCOMPARE(page->chooseFilesAction()->text(), QStringLiteral("Choose files..."));
        QCOMPARE(page->chooseFolderAction()->text(), QStringLiteral("Choose a folder..."));
        QCOMPARE(page->emptyDropLabel()->text(), QStringLiteral("Or drop music on this window."));
    }

    // Section 19: only counts, kinds and errors; no name of a file or of a source folder.
    void theJournalHoldsNoNames()
    {
        Fixture f;
        QVERIFY(f.open());
        QVERIFY(QTest::qWaitFor(
            [&] { return f.window->library()->status().state == ScanState::Done; }, 10000));
        QSignalSpy finished(f.window->library(), &LibraryController::importFinished);
        const QString song = f.file(QStringLiteral("Zqsecret Artist/Zqsecret Song.mp3"));
        const QString watched = QDir(f.area.path()).filePath(QStringLiteral("Zqsecret Downloads"));
        QDir().mkpath(watched);
        QCOMPARE(f.window->library()->setWatchedFolder(watched), import::WatchedRefusal::None);
        f.window->library()->clearWatchedFolder();
        f.window->importPaths({song});
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 15000);
        bool sawImport = false;
        bool sawWatched = false;
        for (const journal::Entry &entry : f.window->journal()->entries()) {
            QVERIFY2(!entry.text.contains(QStringLiteral("Zqsecret")), qPrintable(entry.text));
            sawImport = sawImport || entry.text.startsWith(QStringLiteral("import start: "));
            sawWatched = sawWatched || entry.text == QStringLiteral("watched folder set");
        }
        QVERIFY(sawImport);
        QVERIFY(sawWatched);
    }

    void theProgressInTheSidebar()
    {
        Fixture f;
        QVERIFY(f.open());
        LibraryController *library = f.window->library();
        emit library->importJob()->importProgress(QStringLiteral("importing"), 4, 0);
        QCOMPARE(f.window->sidebar()->statusFirstLine()->text(),
                 QStringLiteral("Looking at what you dropped"));
        QCOMPARE(f.window->sidebar()->statusSecondLine()->text(), QStringLiteral("4 found"));
        QVERIFY(!f.window->sidebar()->stopButton()->isHidden());
        emit library->importJob()->importProgress(QStringLiteral("importing"), 3, 10);
        QCOMPARE(f.window->sidebar()->statusFirstLine()->text(), QStringLiteral("Importing"));
        QCOMPARE(f.window->sidebar()->statusSecondLine()->text(), QStringLiteral("3 of 10"));
        QVERIFY(f.window->sidebar()->statusBar()->isVisibleTo(f.window->sidebar()));
        emit library->importJob()->importProgress(QStringLiteral("sorting"), 0, 0);
        QCOMPARE(f.window->sidebar()->statusFirstLine()->text(), QStringLiteral("Sorting"));
    }
};

QTEST_MAIN(TestImportScreens)
#include "tst_importscreens.moc"
