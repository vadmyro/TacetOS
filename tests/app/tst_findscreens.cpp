// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// docs/specs/import.md section 21, "Screens" (the To find part).

#include "../import/zipmaker.h"
#include "cache.h"
#include "entry.h"
#include "import/findpage.h"
#include "library/librarycontroller.h"
#include "library/libraryempty.h"
#include "library/librarysidebar.h"
#include "libraryconstants.h"
#include "mainwindow.h"
#include "playlists/playlistsection.h"
#include "runner.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLayout>
#include <QMenu>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>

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
    QStringList reports;
    bool answer = true;
    QStringList questions;

    Fixture() { root = QDir(area.path()).filePath(QStringLiteral("Lib")); }
    ~Fixture() { window.reset(); }

    QString file(const QString &name, const QByteArray &bytes)
    {
        const QString path = QDir(area.path()).filePath(QStringLiteral("Outside/") + name);
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        if (f.open(QIODevice::WriteOnly))
            f.write(bytes);
        return path;
    }

    bool open()
    {
        QDir().mkpath(root);
        window.reset(new MainWindow(&world, &clock, &actions, &executor, {}));
        window->attachLibrary(data.path());
        window->libraryEmpty()->setFolderPicker([this] { return root; });
        window->libraryEmpty()->setConfirmation([] { return true; });
        window->libraryEmpty()->chooseFolder();
        if (window->library()->state() != library::LibraryState::Ready)
            return false;
        if (!QTest::qWaitFor([&] { return window->library()->status().state == ScanState::Done; },
                             10000))
            return false;
        FindPage *page = window->findPage();
        page->setReporter([this](const QString &text) { reports << text; });
        page->setConfirmer([this](const QString &text, const QString &) {
            questions << text;
            return answer;
        });
        return true;
    }

    // Puts tracks in the cache, then tells the page the library changed.
    bool tracks(const QList<QPair<QString, QString>> &titleArtist, const QString &folder = {})
    {
        {
            library::LibraryCache writer;
            if (!writer.openWriter(QDir(data.path()).filePath(library::kCacheFile), root))
                return false;
            int n = 0;
            for (const auto &pair : titleArtist) {
                library::WalkedFile walked;
                walked.path = (folder.isEmpty() ? QStringLiteral("Music/Pop/") : folder) +
                              QStringLiteral("%1.mp3").arg(n++);
                walked.area = folder.isEmpty() ? library::Area::Music : library::Area::Inbox;
                walked.format = QStringLiteral("mp3");
                library::TrackInfo info;
                info.status = library::ReadStatus::Ok;
                info.title = pair.first;
                info.artist = pair.second;
                info.album = QStringLiteral("Album");
                info.durationMs = 200000;
                if (!writer.refreshTrack(walked, info))
                    return false;
            }
        }
        emit window->library()->tracksChanged();
        return true;
    }

    // Waits until the page has its states.
    bool settled(int total)
    {
        FindPage *page = window->findPage();
        return QTest::qWaitFor(
            [&] {
                return page->countsLabel()->text().contains(QStringLiteral("found")) &&
                       !page->currentId().isEmpty() && page->table() &&
                       page->countsLabel()->text().startsWith(QString::number(total));
            },
            10000);
    }
};

const QByteArray kList = "Nova - Song A\nZed Quartet - Song B\nMira - Song C\n";

} // namespace

class TestFindScreens : public QObject
{
    Q_OBJECT

private slots:
    void theItemAfterToSortAndItsShortcut()
    {
        Fixture f;
        QVERIFY(f.open());
        LibrarySidebar *sidebar = f.window->sidebar();
        QPushButton *item = sidebar->item(MainPage::ToFind);
        QVERIFY(item->accessibleName().startsWith(QStringLiteral("To find")));
        const int sort = item->parentWidget()->layout()->indexOf(sidebar->item(MainPage::ToSort));
        const int find = item->parentWidget()->layout()->indexOf(item);
        QCOMPARE(find, sort + 1);
        QVERIFY(sidebar->countLabel(MainPage::ToFind)->isHidden());
        f.window->show();
        f.window->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(f.window.get()));
        QTest::keyClick(f.window.get(), Qt::Key_5, Qt::ControlModifier);
        QCOMPARE(f.window->currentPage(), MainPage::ToFind);
        QCOMPARE(f.window->pages()->currentWidget(), f.window->pageWidget(MainPage::ToFind));
        QVERIFY(item->isChecked());
    }

    void theEmptyPage()
    {
        Fixture f;
        QVERIFY(f.open());
        FindPage *page = f.window->findPage();
        f.window->showPage(MainPage::ToFind);
        QCOMPARE(page->stack()->currentWidget(), page->emptyView());
        QVERIFY(page->emptyAddButton()->text() == QStringLiteral("Add a list..."));
        const QString empty = f.file(QStringLiteral("empty.txt"), "");
        page->setPicker([empty] { return QStringList{empty}; });
        page->emptyAddButton()->click();
        QCOMPARE(f.reports, QStringList{QStringLiteral("No track found in empty.txt.")});
        QCOMPARE(page->stack()->currentWidget(), page->emptyView());
    }

    void aListIsFoundAndChosen()
    {
        Fixture f;
        QVERIFY(f.open());
        FindPage *page = f.window->findPage();
        const QString path = f.file(QStringLiteral("summer.txt"), kList);
        page->setPicker([path] { return QStringList{path}; });
        f.window->showPage(MainPage::ToFind);
        page->emptyAddButton()->click();
        QCOMPARE(page->combo()->count(), 2); // the list and "Add a list..."
        QCOMPARE(page->combo()->itemText(0), QStringLiteral("summer"));
        QCOMPARE(page->combo()->itemText(1), QStringLiteral("Add a list..."));
        QVERIFY(f.tracks({{QStringLiteral("Song A"), QStringLiteral("Nova")},
                          {QStringLiteral("Song B (Live)"), QStringLiteral("Zed Quartet")}}));
        QVERIFY(f.settled(3));
        QCOMPARE(page->countsLabel()->text(),
                 QStringLiteral("3 tracks: 1 found, 1 to check, 1 missing"));
        // The page opens on To check.
        QCOMPARE(page->filter(), FindFilter::ToCheck);
        QVERIFY(page->filterButton(FindFilter::ToCheck)->isChecked());
        QCOMPARE(page->table()->rowCount(), 1);
        QCOMPARE(page->table()->item(0, 1)->text(), QStringLiteral("Song B"));
        QVERIFY(page->thisOneButton(0) != nullptr);
        QVERIFY(page->notThisButton(0) != nullptr);
        QCOMPARE(f.window->sidebar()->countLabel(MainPage::ToFind)->text(), QStringLiteral("2"));
        QVERIFY(!f.window->sidebar()->countLabel(MainPage::ToFind)->isHidden());
        page->setFilter(FindFilter::All);
        QCOMPARE(page->table()->rowCount(), 3);
        page->setFilter(FindFilter::Missing);
        QCOMPARE(page->table()->rowCount(), 1);
        QCOMPARE(page->table()->item(0, 4)->text(), QStringLiteral("Missing"));
        page->setFilter(FindFilter::Found);
        QCOMPARE(page->table()->rowCount(), 1);
        QCOMPARE(page->table()->item(0, 4)->text(), QStringLiteral("Found"));

        // Copy the missing.
        page->copyButton()->click();
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("Mira - Song C"));

        // It's this one: saved, and the entry is found.
        page->setFilter(FindFilter::ToCheck);
        page->thisOneButton(0)->click();
        QCOMPARE(page->table()->rowCount(), 0);
        QVERIFY(QTest::qWaitFor(
            [&] { return page->countsLabel()->text().contains(QStringLiteral("2 found")); },
            10000));
        QCOMPARE(page->store()->list(page->currentId())->entries[1].chosen,
                 QStringLiteral("Music/Pop/1.mp3"));
        // Undo my choice, from the menu of the row.
        QMenu *menu = page->entryMenu(1);
        QVERIFY(menu);
        bool hasUndo = false;
        for (QAction *action : menu->actions())
            hasUndo = hasUndo || action->text() == QStringLiteral("Undo my choice");
        QVERIFY(hasUndo);
        delete menu;
        page->undoChoice(1);
        QVERIFY(page->store()->list(page->currentId())->entries[1].chosen.isEmpty());
        QVERIFY(QTest::qWaitFor(
            [&] { return page->countsLabel()->text().contains(QStringLiteral("1 to check")); },
            10000));
    }

    void notThisOneAndTheTrackBecomesMissing()
    {
        Fixture f;
        QVERIFY(f.open());
        FindPage *page = f.window->findPage();
        const QString path = f.file(QStringLiteral("a.txt"), "Zed Quartet - Song B\n");
        f.window->showPage(MainPage::ToFind);
        page->addFiles({path});
        QVERIFY(f.tracks({{QStringLiteral("Song B (Live)"), QStringLiteral("Zed Quartet")}}));
        QVERIFY(f.settled(1));
        QCOMPARE(page->table()->rowCount(), 1);
        page->notThisButton(0)->click();
        QVERIFY(QTest::qWaitFor(
            [&] { return page->countsLabel()->text().contains(QStringLiteral("1 missing")); },
            10000));
        QCOMPARE(page->store()->list(page->currentId())->entries[0].notThis,
                 QStringList{QStringLiteral("Music/Pop/0.mp3")});
    }

    void playlistRenameDeleteAndTheSameListTwice()
    {
        Fixture f;
        QVERIFY(f.open());
        FindPage *page = f.window->findPage();
        const QString path = f.file(QStringLiteral("mix.txt"), kList);
        f.window->showPage(MainPage::ToFind);
        page->addFiles({path});
        QVERIFY(f.tracks({{QStringLiteral("Song A"), QStringLiteral("Nova")}}));
        QVERIFY(f.settled(3));
        QVERIFY(page->playlistButton()->isEnabled());
        QCOMPARE(page->playlistButton()->text(), QStringLiteral("Make a playlist"));
        page->playlistButton()->click();
        QCOMPARE(page->playlistButton()->text(), QStringLiteral("Update the playlist"));
        QVERIFY(QFile::exists(QDir(f.root).filePath(QStringLiteral("Playlists/mix.m3u8"))));
        QVERIFY(!page->store()->list(page->currentId())->playlistSha256.isEmpty());

        // The same list twice asks.
        f.answer = false;
        page->addFiles({path});
        QCOMPARE(f.questions.size(), 1);
        QVERIFY(f.questions[0].startsWith(QStringLiteral("This list is already in To find.")));
        QCOMPARE(page->store()->lists().size(), 1);
        f.answer = true;
        page->addFiles({path});
        QCOMPARE(page->store()->lists().size(), 2);

        // Rename, then Delete after the question.
        page->setNameAsker([](const QString &) { return QStringLiteral("Road trip"); });
        page->renameButton()->click();
        QCOMPARE(page->combo()->currentText(), QStringLiteral("Road trip"));
        f.questions.clear();
        f.answer = false;
        page->deleteButton()->click();
        QCOMPARE(page->store()->lists().size(), 2);
        QCOMPARE(f.questions,
                 QStringList{QStringLiteral(
                     "Delete the list Road trip? Your music and the playlists stay.")});
        f.answer = true;
        page->deleteButton()->click();
        QCOMPARE(page->store()->lists().size(), 1);
    }

    void aDropHandsTheListsAndAZipOfCsvOn()
    {
        Fixture f;
        QVERIFY(f.open());
        FindPage *page = f.window->findPage();
        const QString text = f.file(QStringLiteral("one.txt"), "Nova - Song A\n");
        const QString zip = QDir(f.area.path()).filePath(QStringLiteral("lists.zip"));
        const QByteArray csv =
            "Track Name,Artist Name(s),Album Name,Duration (ms)\nSong Z,Nova,Blue,1000\n";
        QVERIFY(ziptest::writeZip(zip, {{"playlists/two.csv", csv}, {"readme.txt", "x"}}));
        emit f.window->library()->listsDropped({text, zip});
        QCOMPARE(f.window->currentPage(), MainPage::ToFind);
        QCOMPARE(page->store()->lists().size(), 2);
        QCOMPARE(page->store()->lists()[0].name, QStringLiteral("one"));
        QCOMPARE(page->store()->lists()[1].name, QStringLiteral("two"));
        QVERIFY(f.reports.isEmpty());
    }

    void statesAreWorkedOutAgainAndTheBarShowsForALongCheck()
    {
        Fixture f;
        QVERIFY(f.open());
        FindPage *page = f.window->findPage();
        const QString path = f.file(QStringLiteral("a.txt"), "Nova - Song A\n");
        page->addFiles({path});
        QVERIFY(f.settled(1));
        QCOMPARE(page->countsLabel()->text(),
                 QStringLiteral("1 track: 0 found, 0 to check, 1 missing"));
        QVERIFY(page->bar()->isHidden());
        // A track imported later is found by itself.
        QVERIFY(f.tracks({{QStringLiteral("Song A"), QStringLiteral("Nova")}},
                         QStringLiteral("To Add/")));
        QVERIFY(QTest::qWaitFor(
            [&] { return page->countsLabel()->text().contains(QStringLiteral("1 found")); },
            10000));
        page->setFilter(FindFilter::Found);
        QVERIFY(page->table()->item(0, 4)->text().contains(QStringLiteral("in To Add")));
        QVERIFY(f.window->sidebar()->countLabel(MainPage::ToFind)->isHidden());
    }
};

QTEST_MAIN(TestFindScreens)
#include "tst_findscreens.moc"
