// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "checks.h"
#include "library/librarycontroller.h"
#include "library/libraryempty.h"
#include "library/librarypage.h"
#include "library/tageditor.h"
#include "library/trackmodel.h"
#include "mainwindow.h"
#include "runner.h"
#include "worker.h"

#include <QAction>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QTableView>
#include <QTemporaryDir>
#include <QTest>

using namespace tacetos;
using namespace tacetos::device;
using tacetos::library::TrackInfo;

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

TrackInfo info(const QString &title, const QString &artist, const QString &album,
               const QString &track, int year, qint64 durationMs, const QStringList &categories)
{
    TrackInfo result;
    result.status = tacetos::library::ReadStatus::Ok;
    result.title = title;
    result.artist = artist;
    result.album = album;
    result.track = track;
    result.year = year;
    result.durationMs = durationMs;
    result.grouping = categories;
    return result;
}

const QString kSong = QStringLiteral("Music/Pop/US/Nova/Blue/01 Song A.mp3");
const QString kBeyonce = QStringLiteral("Music/Pop/US/Nova/Blue/02 Song B.mp3");
const QString kRock = QStringLiteral("Music/Rock/FR/Zed/Night/03 Late.flac");
const QString kGenreOnly = QStringLiteral("Music/Pop/Misc/Other/solo.mp3");
const QString kBroken = QStringLiteral("Music/Rap/US/broken.mp3");
const QString kPodcast = QStringLiteral("Podcasts/Show/episode.mp3");

// A window on an empty world with a library of made files and tags.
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
    QMap<QString, TrackInfo> tags;

    Fixture()
    {
        tags[kSong] = info(QStringLiteral("Song A"), QStringLiteral("Nova"), QStringLiteral("Blue"),
                           QStringLiteral("1/10"), 2019, 192000, {QStringLiteral("Chill")});
        tags[kBeyonce] = info(QStringLiteral("Beyoncé"), QStringLiteral("Nova"),
                              QStringLiteral("Blue"), QStringLiteral("2"), 2019, 3725000, {});
        TrackInfo rock =
            info(QString(), QStringLiteral("Zed"), QStringLiteral("Night"), QStringLiteral("3"), 0,
                 0, {QStringLiteral("Night"), QStringLiteral("Mystery")});
        rock.disc = QStringLiteral("2");
        tags[kRock] = rock;
        tags[kGenreOnly] = info(QStringLiteral("Solo"), QStringLiteral("Other"), QString(),
                                QString(), 2001, 61000, {});
        tags[kBroken] = TrackInfo();
        tags[kPodcast] = info(QStringLiteral("Episode"), QStringLiteral("Host"), QString(),
                              QString(), 2020, 600000, {});
    }
    // The window first: its library thread reads `tags` until it stops.
    ~Fixture() { window.reset(); }

    bool open()
    {
        root = QDir(area.path()).filePath(QStringLiteral("Lib"));
        for (auto it = tags.begin(); it != tags.end(); ++it)
            add(it.key());
        // One category the settings know, so the others are found in the tracks only.
        library::LibrarySettings settings = library::LibrarySettings::defaults();
        settings.categories = {QStringLiteral("Chill")};
        if (!library::LibrarySettings::save(root, settings))
            return false;
        window.reset(new MainWindow(&world, &clock, &actions, &executor, {}));
        window->attachLibrary(data.path());
        library::WorkerOptions options;
        options.read = [this](const QString &path) {
            const QString relative = QDir(root).relativeFilePath(path);
            TrackInfo result = tags.value(relative);
            result.size = QFileInfo(path).size();
            return result;
        };
        window->library()->setWorkerOptions(options);
        window->libraryEmpty()->setFolderPicker([this] { return root; });
        window->libraryEmpty()->setConfirmation([] { return true; });
        window->libraryEmpty()->chooseFolder();
        page()->setFailureReporter([this](const QString &text) { failure = text; });
        if (window->library()->state() != library::LibraryState::Ready)
            return false;
        scanned();
        return page()->proxy()->rowCount() > 0;
    }

    void add(const QString &relative)
    {
        QVERIFY2(QDir().mkpath(QFileInfo(QDir(root).filePath(relative)).path()), "mkpath");
        QFile file(QDir(root).filePath(relative));
        QVERIFY2(file.open(QIODevice::WriteOnly), "cannot write the fixture");
        file.write("0123456789");
    }

    // Waits for the scan and the rows that follow it.
    void scanned()
    {
        QTRY_VERIFY_WITH_TIMEOUT(window->library()->status().state == ScanState::Done, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(page()->model()->rowCount() == 6, 10000);
    }

    LibraryPage *page() { return window->libraryPage(); }
    QString failure;
};

QStringList column(LibraryPage *page, TrackColumn which)
{
    QStringList values;
    for (int row = 0; row < page->proxy()->rowCount(); ++row) {
        values.append(page->proxy()->index(row, int(which)).data(Qt::DisplayRole).toString());
    }
    return values;
}

QStringList paths(LibraryPage *page)
{
    QStringList values;
    for (int row = 0; row < page->proxy()->rowCount(); ++row)
        values.append(page->proxy()->pathAt(row));
    return values;
}

} // namespace

class TestLibraryList : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void placeOfATrack();
    void columnsOnTheExtraSet();
    void orderAtFirstAndByColumns();
    void searchWithAccentsAndWords();
    void filtersAndTheirLastEntries();
    void selectionKeptAfterAScan();
    void footerCounts();
    void columnsAreKept();
    void rowMenu();
    void editTagsOpensTheEditor();

private:
    QTemporaryDir settingsDir_;
};

void TestLibraryList::initTestCase()
{
    QCoreApplication::setOrganizationName(QStringLiteral("TacetOSTest"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_librarylist"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir_.path());
    // The footer writes numbers in the locale of the app.
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
}

void TestLibraryList::placeOfATrack()
{
    const library::LibrarySettings settings = library::LibrarySettings::defaults();
    QCOMPARE(placeOfTrack(kSong, settings).genre, QStringLiteral("Pop"));
    QCOMPARE(placeOfTrack(kSong, settings).language, QStringLiteral("US"));
    QCOMPARE(placeOfTrack(kGenreOnly, settings).genre, QStringLiteral("Pop"));
    QCOMPARE(placeOfTrack(kGenreOnly, settings).language, QString());
    QCOMPARE(placeOfTrack(kPodcast, settings).genre, QString());
    QCOMPARE(placeOfTrack(QStringLiteral("Music/Nothing/US/a.mp3"), settings).genre, QString());
    QCOMPARE(placeOfTrack(QStringLiteral("Music/Pop/a.mp3"), settings).language, QString());
    // Both names exactly as in the lists: the letter case counts.
    QCOMPARE(placeOfTrack(QStringLiteral("Music/pop/us/a/b.mp3"), settings).genre, QString());
}

void TestLibraryList::columnsOnTheExtraSet()
{
    Fixture f;
    QVERIFY(f.open());
    LibraryPage *page = f.page();
    // The inbox and nothing else of the cache stays out: six tracks in two areas.
    QCOMPARE(page->model()->rowCount(), 6);
    // Shown at first, and the four that are not.
    for (int i = 0; i < kTrackColumnCount; ++i) {
        const auto which = static_cast<TrackColumn>(i);
        QCOMPARE(page->columnShown(i), columnShownAtFirst(which));
    }
    QVERIFY(!page->columnShown(int(TrackColumn::Path)));

    const TrackModel *model = page->model();
    const int song = model->rowOfPath(kSong);
    QCOMPARE(model->text(song, TrackColumn::Title), QStringLiteral("Song A"));
    QCOMPARE(model->text(song, TrackColumn::Number), QStringLiteral("01"));
    QCOMPARE(model->text(song, TrackColumn::Year), QStringLiteral("2019"));
    QCOMPARE(model->text(song, TrackColumn::Time), QStringLiteral("3:12"));
    QCOMPARE(model->text(song, TrackColumn::Genre), QStringLiteral("Pop"));
    QCOMPARE(model->text(song, TrackColumn::Language), QStringLiteral("US"));
    QCOMPARE(model->text(song, TrackColumn::Categories), QStringLiteral("Chill"));
    QCOMPARE(model->text(song, TrackColumn::Format), QStringLiteral("MP3"));
    QCOMPARE(model->text(song, TrackColumn::Path), kSong);

    const int beyonce = model->rowOfPath(kBeyonce);
    QCOMPARE(model->text(beyonce, TrackColumn::Time), QStringLiteral("1:02:05"));

    // The title falls back to the file name, a disc over 1 shows in the number, a category
    // the settings do not know is in italics.
    const int rock = model->rowOfPath(kRock);
    QCOMPARE(model->text(rock, TrackColumn::Title), QStringLiteral("03 Late"));
    QCOMPARE(model->text(rock, TrackColumn::Number), QStringLiteral("2-03"));
    QCOMPARE(model->text(rock, TrackColumn::Year), QString());
    QCOMPARE(model->text(rock, TrackColumn::Time), QString());
    QCOMPARE(model->text(rock, TrackColumn::Format), QStringLiteral("FLAC"));
    QVERIFY(model->index(rock, int(TrackColumn::Categories))
                .data(Qt::FontRole)
                .value<QFont>()
                .italic());
    QVERIFY(!model->index(song, int(TrackColumn::Categories)).data(Qt::FontRole).isValid());

    // A track that cannot be read shows its file name, a sentence, and nothing else.
    const int broken = model->rowOfPath(kBroken);
    QCOMPARE(model->text(broken, TrackColumn::Title), QStringLiteral("broken.mp3"));
    QCOMPARE(model->text(broken, TrackColumn::Artist), QStringLiteral("Cannot be read"));
    QCOMPARE(model->text(broken, TrackColumn::Album), QString());
    QCOMPARE(model->text(broken, TrackColumn::Genre), QString());
}

void TestLibraryList::orderAtFirstAndByColumns()
{
    Fixture f;
    QVERIFY(f.open());
    LibraryPage *page = f.page();
    // The looked-up name, the album, the disc, the track, the path; no name last.
    QCOMPARE(paths(page), (QStringList{kPodcast, kSong, kBeyonce, kGenreOnly, kRock, kBroken}));

    // By Year: numbers as numbers, empty values last in both directions.
    page->table()->sortByColumn(int(TrackColumn::Year), Qt::AscendingOrder);
    QCOMPARE(column(page, TrackColumn::Year).first(), QStringLiteral("2001"));
    QCOMPARE(column(page, TrackColumn::Year).last(), QString());
    page->table()->sortByColumn(int(TrackColumn::Year), Qt::DescendingOrder);
    const QStringList years = column(page, TrackColumn::Year);
    QCOMPARE(years.first(), QStringLiteral("2020"));
    QCOMPARE(years.last(), QString());
    // Ties keep the order of the start in both directions.
    QCOMPARE(paths(page).at(1), kSong);
    QCOMPARE(paths(page).at(2), kBeyonce);

    // By #: the disc counts, as shown.
    page->table()->sortByColumn(int(TrackColumn::Number), Qt::DescendingOrder);
    QCOMPARE(paths(page).first(), kRock);
    QCOMPARE(column(page, TrackColumn::Number).last(), QString());

    // By Artist: letter case ignored; a track that cannot be read is empty, so last.
    page->table()->sortByColumn(int(TrackColumn::Artist), Qt::AscendingOrder);
    QCOMPARE(column(page, TrackColumn::Artist).first(), QStringLiteral("Host"));
    QCOMPARE(paths(page).last(), kBroken);
    page->table()->sortByColumn(int(TrackColumn::Artist), Qt::DescendingOrder);
    QCOMPARE(column(page, TrackColumn::Artist).first(), QStringLiteral("Zed"));
    QCOMPARE(paths(page).last(), kBroken);

    // By Title: the file name of the track that cannot be read is its title.
    page->table()->sortByColumn(int(TrackColumn::Title), Qt::AscendingOrder);
    QCOMPARE(column(page, TrackColumn::Title).first(), QStringLiteral("03 Late"));
    QCOMPARE(column(page, TrackColumn::Title).at(2), QStringLiteral("broken.mp3"));
}

void TestLibraryList::searchWithAccentsAndWords()
{
    Fixture f;
    QVERIFY(f.open());
    LibraryPage *page = f.page();
    page->search()->setText(QStringLiteral("beyonce"));
    // The list follows after the delay, not at once.
    QCOMPARE(page->proxy()->rowCount(), 6);
    QTRY_COMPARE_WITH_TIMEOUT(page->proxy()->rowCount(), 1, SEARCH_DELAY_MS * 20);
    QCOMPARE(page->proxy()->pathAt(0), kBeyonce);
    // Every word, in any of the fields: artist and album here, the file name in the other.
    page->search()->setText(QStringLiteral("nova  BLUE"));
    page->applySearchNow();
    QCOMPARE(page->proxy()->rowCount(), 2);
    page->search()->setText(QStringLiteral("nova late"));
    page->applySearchNow();
    QCOMPARE(page->proxy()->rowCount(), 0);
    page->clearFiltersButton()->click();
    QCOMPARE(page->search()->text(), QString());
    QCOMPARE(page->proxy()->rowCount(), 6);
    // The file name counts.
    page->search()->setText(QStringLiteral("solo.mp3"));
    page->applySearchNow();
    QCOMPARE(page->proxy()->rowCount(), 1);
}

void TestLibraryList::filtersAndTheirLastEntries()
{
    Fixture f;
    QVERIFY(f.open());
    LibraryPage *page = f.page();
    QComboBox *genre = page->genreFilter();
    QComboBox *language = page->languageFilter();
    QComboBox *category = page->categoryFilter();
    QCOMPARE(genre->itemText(0), QStringLiteral("All genres"));
    QCOMPARE(genre->itemText(genre->count() - 1), QStringLiteral("No genre"));
    QCOMPARE(language->itemText(language->count() - 1), QStringLiteral("No language"));
    QCOMPARE(category->itemText(0), QStringLiteral("All categories"));
    // The known ones first, then the ones found in tracks only, in order and in italics.
    QCOMPARE(category->count(), 5);
    QCOMPARE(category->itemText(1), QStringLiteral("Chill"));
    QVERIFY(!category->itemData(1, Qt::FontRole).isValid());
    QCOMPARE(category->itemText(2), QStringLiteral("Mystery"));
    QCOMPARE(category->itemText(3), QStringLiteral("Night"));
    QVERIFY(category->itemData(2, Qt::FontRole).value<QFont>().italic());
    QVERIFY(category->itemData(3, Qt::FontRole).value<QFont>().italic());
    QCOMPARE(category->itemText(4), QStringLiteral("No category"));

    genre->setCurrentText(QStringLiteral("Pop"));
    QCOMPARE(page->proxy()->rowCount(), 3);
    language->setCurrentText(QStringLiteral("US"));
    QCOMPARE(page->proxy()->rowCount(), 2);
    language->setCurrentText(QStringLiteral("No language"));
    QCOMPARE(page->proxy()->rowCount(), 1);
    QCOMPARE(page->proxy()->pathAt(0), kGenreOnly);
    page->clearAll();
    genre->setCurrentText(QStringLiteral("No genre"));
    QCOMPARE(page->proxy()->rowCount(), 1); // the podcast
    page->clearAll();
    category->setCurrentText(QStringLiteral("Mystery"));
    QCOMPARE(page->proxy()->rowCount(), 1);
    category->setCurrentText(QStringLiteral("No category"));
    QCOMPARE(page->proxy()->rowCount(), 4);
    // The message replaces the list when every row is hidden.
    QCOMPARE(page->noMatch()->isVisibleTo(page), false);
    genre->setCurrentText(QStringLiteral("Rock"));
    QCOMPARE(page->proxy()->rowCount(), 0);
    QVERIFY(page->noMatch()->isVisibleTo(page));
    page->clearFiltersButton()->click();
    QCOMPARE(page->proxy()->rowCount(), 6);
    QCOMPARE(category->currentIndex(), 0);

    // A filter on a genre the settings no longer have goes back to "All".
    genre->setCurrentText(QStringLiteral("Rock"));
    library::LibrarySettings settings = page->model()->settings();
    settings.genres.removeAll(QStringLiteral("Rock"));
    QVERIFY(library::LibrarySettings::save(f.root, settings));
    page->reload();
    QCOMPARE(genre->currentIndex(), 0);
    QCOMPARE(page->proxy()->rowCount(), 6);
}

void TestLibraryList::selectionKeptAfterAScan()
{
    Fixture f;
    QVERIFY(f.open());
    LibraryPage *page = f.page();
    page->selectPaths({kBeyonce, kRock});
    const int current =
        page->proxy()
            ->mapFromSource(page->model()->index(page->model()->rowOfPath(kRock), 0))
            .row();
    page->table()->selectionModel()->setCurrentIndex(page->proxy()->index(current, 0),
                                                     QItemSelectionModel::NoUpdate);
    // A new file arrives: the rows are read again, the selection and the current row stay.
    f.tags[QStringLiteral("Music/Pop/US/Nova/Blue/00 New.mp3")] =
        info(QStringLiteral("New"), QStringLiteral("Nova"), QStringLiteral("Blue"),
             QStringLiteral("0"), 2019, 1000, {});
    f.add(QStringLiteral("Music/Pop/US/Nova/Blue/00 New.mp3"));
    f.window->library()->rescan();
    QTRY_COMPARE_WITH_TIMEOUT(page->model()->rowCount(), 7, 10000);
    const QStringList paths = page->selectedPaths();
    QCOMPARE(QSet<QString>(paths.begin(), paths.end()), (QSet<QString>{kBeyonce, kRock}));
    QCOMPARE(page->currentPath(), kRock);
}

void TestLibraryList::footerCounts()
{
    Fixture f;
    QVERIFY(f.open());
    LibraryPage *page = f.page();
    QCOMPARE(page->footer()->text(), QStringLiteral("6 tracks, 0.0 GB"));
    page->selectPaths({kSong, kRock});
    QCOMPARE(page->footer()->text(), QStringLiteral("2 of 6 tracks selected"));
    page->selectPaths({kSong});
    QCOMPARE(page->footer()->text(), QStringLiteral("6 tracks, 0.0 GB"));
    // The rows shown only.
    page->genreFilter()->setCurrentText(QStringLiteral("Pop"));
    QCOMPARE(page->footer()->text(), QStringLiteral("3 tracks, 0.0 GB"));
}

void TestLibraryList::columnsAreKept()
{
    {
        Fixture f;
        QVERIFY(f.open());
        LibraryPage *page = f.page();
        page->setColumnShown(int(TrackColumn::Path), true);
        page->setColumnShown(int(TrackColumn::Year), false);
        // Title is always shown.
        page->setColumnShown(int(TrackColumn::Title), false);
        QVERIFY(page->columnShown(int(TrackColumn::Title)));
        page->table()->sortByColumn(int(TrackColumn::Album), Qt::DescendingOrder);
        const QMenu *menu = page->makeHeaderMenu();
        QCOMPARE(menu->actions().size(), kTrackColumnCount);
        QVERIFY(!menu->actions().at(int(TrackColumn::Title))->isEnabled());
    }
    QSettings settings;
    settings.beginGroup(QStringLiteral("library/list"));
    QVERIFY(
        settings.value(QStringLiteral("shown")).toStringList().contains(QStringLiteral("path")));
    QVERIFY(
        !settings.value(QStringLiteral("shown")).toStringList().contains(QStringLiteral("year")));
    settings.endGroup();
    // A new page starts as the old one ended.
    Fixture g;
    QVERIFY(g.open());
    QVERIFY(g.page()->columnShown(int(TrackColumn::Path)));
    QVERIFY(!g.page()->columnShown(int(TrackColumn::Year)));
    QCOMPARE(g.page()->table()->horizontalHeader()->sortIndicatorSection(),
             int(TrackColumn::Album));
    QCOMPARE(g.page()->table()->horizontalHeader()->sortIndicatorOrder(), Qt::DescendingOrder);
}

void TestLibraryList::rowMenu()
{
    Fixture f;
    QVERIFY(f.open());
    LibraryPage *page = f.page();
    QVERIFY(page->makeRowMenu() == nullptr);

    QString opened;
    page->setFolderOpener([&](const QString &folder) { opened = folder; });
    QStringList edited;
    connect(page, &LibraryPage::editRequested, [&](const QStringList &p) { edited = p; });

    page->selectPaths({kSong});
    QMenu *menu = page->makeRowMenu();
    QVERIFY(menu);
    menu->findChild<QAction *>(QStringLiteral("editTags"))->trigger();
    QCOMPARE(edited, QStringList{kSong});
    menu->findChild<QAction *>(QStringLiteral("showInFileManager"))->trigger();
    QCOMPARE(opened, QFileInfo(QDir(f.root).filePath(kSong)).absolutePath());

    // Categories: one check box per known category, checked when every track has it.
    QMenu *categories = menu->findChild<QMenu *>(QStringLiteral("categoriesMenu"));
    QVERIFY(categories);
    QVERIFY(categories->isEnabled());
    QCOMPARE(categories->actions().size(), 1);
    QCOMPARE(categories->actions().first()->text(), QStringLiteral("Chill"));
    QVERIFY(categories->actions().first()->isChecked());

    // Partly checked when some have it; a click adds it to the others only, one write each.
    page->selectPaths({kSong, kBeyonce});
    menu = page->makeRowMenu();
    categories = menu->findChild<QMenu *>(QStringLiteral("categoriesMenu"));
    QAction *chill = categories->actions().first();
    QVERIFY(!chill->isChecked());
    QCOMPARE(chill->property("checkState").toInt(), int(Qt::PartiallyChecked));
    QSignalSpy written(page, &LibraryPage::categoriesWritten);
    chill->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(written.size(), 1, 10000);
    QCOMPARE(f.failure, QString());
    QVERIFY(QFileInfo(QDir(f.root).filePath(kBeyonce)).size() > 10);
    QCOMPARE(QFileInfo(QDir(f.root).filePath(kSong)).size(), 10);
}

void TestLibraryList::editTagsOpensTheEditor()
{
    Fixture f;
    QVERIFY(f.open());
    LibraryPage *page = f.page();
    page->selectPaths({kSong, kBeyonce});
    QMenu *menu = page->makeRowMenu();
    QVERIFY(menu);
    menu->findChild<QAction *>(QStringLiteral("editTags"))->trigger();

    // Section 7: the dialog on the selected rows, modal to the main window.
    auto *editor = f.window->findChild<TagEditor *>(QStringLiteral("tagEditor"));
    QVERIFY(editor);
    QVERIFY(editor->isModal());
    QCOMPARE(editor->windowTitle(), QStringLiteral("Edit tags: 2 tracks"));
    QCOMPARE(editor->edit(TagEditor::Artist)->text(), QStringLiteral("Nova"));
    QVERIFY(!editor->edit(TagEditor::Title)->isEnabled());
    editor->reject();
    QTRY_VERIFY(!f.window->findChild<TagEditor *>(QStringLiteral("tagEditor")));
}

QTEST_MAIN(TestLibraryList)
#include "tst_librarylist.moc"
