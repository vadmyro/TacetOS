// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "checks.h"
#include "library/artisttablemodel.h"
#include "library/librarycontroller.h"
#include "library/libraryempty.h"
#include "library/rulespage.h"
#include "mainwindow.h"
#include "runner.h"
#include "worker.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSignalSpy>
#include <QTableView>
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

using Section = RulesPage::Section;

// A window on an empty world whose library folder is a folder of the test.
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
    QStringList questions;
    int answer = 0;
    // The tags of the scan, for a test that needs tracks in the cache.
    std::function<library::TrackInfo(const QString &)> tags;

    bool open(const QByteArray &settings = {}, const QByteArray &artists = {})
    {
        root = QDir(area.path()).filePath(QStringLiteral("Lib"));
        QDir().mkpath(root);
        if (!settings.isEmpty())
            write(QStringLiteral("Library.json"), settings);
        if (!artists.isEmpty())
            write(QStringLiteral("Artists.tsv"), artists);
        window.reset(new MainWindow(&world, &clock, &actions, &executor, {}));
        window->attachLibrary(data.path());
        if (tags) {
            library::WorkerOptions options;
            options.read = tags;
            window->library()->setWorkerOptions(options);
        }
        window->libraryEmpty()->setFolderPicker([this] { return root; });
        // A folder that holds only `Library.json` asks first: no message box in a test.
        window->libraryEmpty()->setConfirmation([] { return true; });
        window->libraryEmpty()->chooseFolder();
        page()->setAsker([this](const QString &text, const QStringList &) {
            questions.append(text);
            return answer;
        });
        return window->library()->state() == LibraryState::Ready;
    }

    RulesPage *page() { return window->rulesPage(); }

    void write(const QString &name, const QByteArray &bytes)
    {
        QFile file(QDir(root).filePath(name));
        QVERIFY2(file.open(QIODevice::WriteOnly), "cannot write the fixture");
        file.write(bytes);
    }

    QByteArray read(const QString &name)
    {
        QFile file(QDir(root).filePath(name));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    // Runs `action` and waits for the end of the change.
    template <typename Action> bool change(Action action)
    {
        QSignalSpy spy(page(), &RulesPage::changeFinished);
        action();
        return spy.count() > 0 || spy.wait(10000);
    }
};

QStringList namesOf(const QListWidget *list)
{
    QStringList names;
    for (int i = 0; i < list->count(); ++i)
        names.append(list->item(i)->text());
    return names;
}

} // namespace

class TestRulesPage : public QObject
{
    Q_OBJECT

private slots:
    void showsTheFolderAndTheLists();
    void addMoveRenameRemoveAName();
    void removeIsOffWhenUsed();
    void categoriesKnownAndAdded();
    void artistTableAddEditRemove();
    void artistTableNotesAndSearch();
    void editThatMovesTracksAsksFirst();
    void importWithTheImportedPlaces();
    void brokenSettingsMakeThePageReadOnly();
    void fileChangedOutsideIsRefused();
};

void TestRulesPage::showsTheFolderAndTheLists()
{
    Fixture f;
    QVERIFY(f.open());
    RulesPage *page = f.page();
    QCOMPARE(page->folderLabel()->text().isEmpty(), false);
    QCOMPARE(namesOf(page->list(Section::Genres)), page->settings().genres);
    QCOMPARE(namesOf(page->list(Section::Languages)), page->settings().languages);
    QVERIFY(!page->readOnly());
    QVERIFY(page->addButton(Section::Genres)->isEnabled());
    QVERIFY(!page->renameButton(Section::Genres)->isEnabled());

    QString shown;
    page->setFolderOpener([&](const QString &folder) { shown = folder; });
    page->showButton()->click();
    QCOMPARE(shown, f.root);

    // Change folder runs the choice, then says that nothing was moved.
    QTemporaryDir other;
    page->setFolderChanger([&] {
        f.window->libraryEmpty()->setFolderPicker([&] { return other.path(); });
        f.window->libraryEmpty()->chooseFolder();
    });
    page->changeButton()->click();
    QVERIFY(page->message()->text().contains(QStringLiteral("Nothing was moved")));
}

void TestRulesPage::addMoveRenameRemoveAName()
{
    Fixture f;
    QVERIFY(f.open());
    RulesPage *page = f.page();
    const QStringList before = page->settings().genres;

    QVERIFY(f.change([&] { page->addName(Section::Genres, QStringLiteral("Soul")); }));
    QCOMPARE(page->settings().genres, before + QStringList{QStringLiteral("Soul")});
    QVERIFY(QDir(f.root).exists(QStringLiteral("Music/Soul")));
    QVERIFY(f.read(QStringLiteral("Library.json")).contains("Soul"));

    // Move up with the button: the order of Library.json only.
    page->list(Section::Genres)->setCurrentRow(page->list(Section::Genres)->count() - 1);
    QVERIFY(page->upButton(Section::Genres)->isEnabled());
    QVERIFY(!page->downButton(Section::Genres)->isEnabled());
    QVERIFY(f.change([&] { page->upButton(Section::Genres)->click(); }));
    QCOMPARE(page->settings().genres.at(page->settings().genres.size() - 2),
             QStringLiteral("Soul"));

    // Rename: the question has the counts, the folder follows.
    f.questions.clear();
    QVERIFY(f.change([&] {
        page->renameName(Section::Genres, QStringLiteral("Soul"), QStringLiteral("Funk"));
    }));
    QCOMPARE(f.questions.size(), 1);
    QVERIFY2(f.questions.first().startsWith(QStringLiteral("Rename Soul to Funk? ")),
             qPrintable(f.questions.first()));
    QVERIFY(f.questions.first().contains(QStringLiteral("folders and 0 lines")));
    QVERIFY(page->settings().genres.contains(QStringLiteral("Funk")));
    QVERIFY(QDir(f.root).exists(QStringLiteral("Music/Funk")));
    QVERIFY(!QDir(f.root).exists(QStringLiteral("Music/Soul")));

    // Cancel changes nothing.
    f.answer = -1;
    QVERIFY(f.change([&] {
        page->renameName(Section::Genres, QStringLiteral("Funk"), QStringLiteral("Disco"));
    }));
    QVERIFY(!page->busy());
    QVERIFY(page->settings().genres.contains(QStringLiteral("Funk")));

    // Remove: a question, then the empty folders go.
    f.answer = 0;
    f.questions.clear();
    QVERIFY(f.change([&] { page->removeName(Section::Genres, QStringLiteral("Funk")); }));
    QCOMPARE(f.questions.first(), QStringLiteral("Remove Funk from your genres?"));
    QCOMPARE(page->settings().genres, before);
    QVERIFY(!QDir(f.root).exists(QStringLiteral("Music/Funk")));
}

void TestRulesPage::removeIsOffWhenUsed()
{
    Fixture f;
    QVERIFY(f.open());
    RulesPage *page = f.page();
    const QString genre = page->settings().genres.at(0);
    const QString language = page->settings().languages.at(0);
    f.write(QStringLiteral("Artists.tsv"),
            QStringLiteral("Nova\t%1/%2\n").arg(genre, language).toUtf8());
    page->reload();
    page->list(Section::Genres)->setCurrentRow(0);
    QVERIFY(!page->removeButton(Section::Genres)->isEnabled());
    QCOMPARE(page->removeButton(Section::Genres)->toolTip(),
             QStringLiteral("1 artists use %1.").arg(genre));
    page->list(Section::Languages)->setCurrentRow(0);
    QVERIFY(!page->removeButton(Section::Languages)->isEnabled());
    page->list(Section::Genres)->setCurrentRow(1);
    QVERIFY(page->removeButton(Section::Genres)->isEnabled());
    QVERIFY(page->removeButton(Section::Genres)->toolTip().isEmpty());
}

void TestRulesPage::categoriesKnownAndAdded()
{
    Fixture f;
    QVERIFY(f.open());
    RulesPage *page = f.page();
    QVERIFY(f.change([&] { page->addName(Section::Categories, QStringLiteral("Gym")); }));
    QVERIFY(f.change([&] { page->addName(Section::Categories, QStringLiteral("Road")); }));
    QCOMPARE(page->settings().categories,
             (QStringList{QStringLiteral("Gym"), QStringLiteral("Road")}));
    QVERIFY(f.change([&] { page->moveName(Section::Categories, QStringLiteral("Road"), 0); }));
    QCOMPARE(namesOf(page->list(Section::Categories)),
             (QStringList{QStringLiteral("Road"), QStringLiteral("Gym")}));
    // Rename with no track: the question speaks of 0 tracks.
    f.questions.clear();
    QVERIFY(f.change([&] {
        page->renameName(Section::Categories, QStringLiteral("Gym"), QStringLiteral("Sport"));
    }));
    QVERIFY(f.questions.first().contains(QStringLiteral("tags of 0 tracks")));
    QVERIFY(page->settings().categories.contains(QStringLiteral("Sport")));
    // Remove asks with "Remove from the list" only when no track has it.
    QVERIFY(f.change([&] { page->removeName(Section::Categories, QStringLiteral("Sport")); }));
    QVERIFY(!page->settings().categories.contains(QStringLiteral("Sport")));
}

void TestRulesPage::artistTableAddEditRemove()
{
    Fixture f;
    QVERIFY(f.open(QByteArray(), "# mine\r\nOld\tPop/US\r\n"));
    RulesPage *page = f.page();
    ArtistTableModel *model = page->model();
    const QString genre = page->settings().genres.at(0);
    const QString other = page->settings().genres.at(1);
    const QString language = page->settings().languages.at(0);
    QCOMPARE(model->rowCount(), 1);
    QVERIFY(page->otherLines()->text().startsWith(QStringLiteral("1 lines of Artists.tsv")));

    // Add: written once the three cells are filled.
    QVERIFY(page->addArtistButton()->isEnabled());
    QVERIFY(f.change([&] {
        QVERIFY(model->beginAdd());
        const int row = model->rowCount() - 1;
        QVERIFY(!model->setData(model->index(row, 0), QStringLiteral("#bad")));
        QVERIFY(model->setData(model->index(row, 0), QStringLiteral("Nova")));
        QVERIFY(model->setData(model->index(row, 1), genre));
        QVERIFY(model->setData(model->index(row, 2), language));
    }));
    QCOMPARE(f.read(QStringLiteral("Artists.tsv")), QByteArray("# mine\r\nOld\tPop/US\r\nNova\t") +
                                                        (genre + "/" + language).toUtf8() + "\r\n");
    QCOMPARE(model->rowCount(), 2);

    // Edit the genre of a row.
    QVERIFY(f.change([&] { model->setData(model->index(1, 1), other); }));
    QVERIFY(f.read(QStringLiteral("Artists.tsv"))
                .contains(("Nova\t" + other + "/" + language).toUtf8()));

    // Remove the selected row after the question.
    page->table()->selectRow(1);
    QVERIFY(page->removeArtistButton()->isEnabled());
    f.questions.clear();
    QVERIFY(f.change([&] { page->removeSelectedArtists(); }));
    QCOMPARE(f.questions.first(),
             QStringLiteral(
                 "Remove 1 artists from the table? Their sorted tracks stay where they are."));
    QCOMPARE(f.read(QStringLiteral("Artists.tsv")), QByteArray("# mine\r\nOld\tPop/US\r\n"));
}

void TestRulesPage::artistTableNotesAndSearch()
{
    Fixture f;
    QVERIFY(f.open(QByteArray(), "Dup\tPop/US\nDup\tPop/US\nOld Line\tPop/XX\nZoé\tPop/US\n"));
    ArtistTableModel *model = f.page()->model();
    QCOMPARE(model->rowCount(), 4);
    QCOMPARE(model->index(0, ArtistTableModel::NoteColumn).data().toString(), QString());
    QVERIFY(model->index(1, ArtistTableModel::NoteColumn)
                .data()
                .toString()
                .startsWith(QStringLiteral("Not used")));
    QVERIFY(model->index(2, ArtistTableModel::NoteColumn)
                .data()
                .toString()
                .contains(QStringLiteral("XX is not in your lists")));
    f.page()->search()->setText(QStringLiteral("zoe"));
    QCOMPARE(model->rowCount(), 1);
    QCOMPARE(model->index(0, 0).data().toString(), QStringLiteral("Zoé"));
}

void TestRulesPage::editThatMovesTracksAsksFirst()
{
    Fixture f;
    f.root = QDir(f.area.path()).filePath(QStringLiteral("Lib"));
    const QString song = QStringLiteral("Music/Pop/US/Nova/Blue/Song.mp3");
    QVERIFY(QDir().mkpath(QFileInfo(QDir(f.root).filePath(song)).path()));
    f.write(song, "not really audio");
    f.tags = [](const QString &path) {
        library::TrackInfo info;
        info.status = library::ReadStatus::Ok;
        info.artist = QStringLiteral("Nova");
        info.album = QStringLiteral("Blue");
        info.title = QStringLiteral("Song");
        info.size = QFileInfo(path).size();
        info.modified = QFileInfo(path).lastModified().toMSecsSinceEpoch();
        return info;
    };
    QVERIFY(f.open(QByteArray(), "Nova\tPop/US\n"));
    QTRY_VERIFY_WITH_TIMEOUT(f.window->library()->status().state == ScanState::Done, 10000);
    RulesPage *page = f.page();
    ArtistTableModel *model = page->model();
    QCOMPARE(model->rowCount(), 1);

    // Cancel changes nothing.
    f.answer = -1;
    model->setData(model->index(0, 2), QStringLiteral("UK"));
    QCOMPARE(f.questions, QStringList{QStringLiteral("Move 1 tracks to Music/Pop/UK/?")});
    QVERIFY(!page->busy());
    QCOMPARE(f.read(QStringLiteral("Artists.tsv")), QByteArray("Nova\tPop/US\n"));
    QVERIFY(QFileInfo::exists(QDir(f.root).filePath(song)));

    // Move writes the line, then places the track again.
    f.answer = 0;
    f.questions.clear();
    QVERIFY(f.change([&] { model->setData(model->index(0, 2), QStringLiteral("UK")); }));
    QCOMPARE(f.questions, QStringList{QStringLiteral("Move 1 tracks to Music/Pop/UK/?")});
    QCOMPARE(f.read(QStringLiteral("Artists.tsv")), QByteArray("Nova\tPop/UK\n"));
    QVERIFY(!QFileInfo::exists(QDir(f.root).filePath(song)));
    const QDir album(QDir(f.root).filePath(QStringLiteral("Music/Pop/UK/Nova/Blue")));
    QCOMPARE(album.entryList(QDir::Files).size(), 1);
}

void TestRulesPage::importWithTheImportedPlaces()
{
    Fixture f;
    QVERIFY(f.open(QByteArray(), "Nova\tPop/US\n"));
    RulesPage *page = f.page();
    QTemporaryDir files;
    const QString path = QDir(files.path()).filePath(QStringLiteral("other.tsv"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("Nova\tRock/UK\nFresh\tPop/US\nLost\tSoul/US\n# c\n");
    file.close();
    const QByteArray original = file.fileName().toUtf8();
    page->setFilePicker([&] { return path; });
    int added = -1, other = -1, missing = -1;
    page->setImportChoice([&](const library::ImportPlan &plan) {
        added = plan.added.size();
        other = plan.otherPlace.size();
        missing = plan.notInLists;
        return std::optional<bool>(true);
    });
    QVERIFY(f.change([&] { page->importArtists(); }));
    QCOMPARE(added, 1);
    QCOMPARE(other, 1);
    QCOMPARE(missing, 1);
    QCOMPARE(f.read(QStringLiteral("Artists.tsv")), QByteArray("Nova\tRock/UK\nFresh\tPop/US\n"));

    // Cancel changes nothing, and the chosen file is never changed.
    page->setImportChoice([](const library::ImportPlan &) { return std::optional<bool>(); });
    page->importArtists();
    QVERIFY(!page->busy());
    QCOMPARE(f.read(QStringLiteral("Artists.tsv")), QByteArray("Nova\tRock/UK\nFresh\tPop/US\n"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QVERIFY(file.readAll().startsWith("Nova\tRock/UK"));
}

void TestRulesPage::brokenSettingsMakeThePageReadOnly()
{
    Fixture f;
    QVERIFY(f.open());
    RulesPage *page = f.page();
    f.write(QStringLiteral("Library.json"), "not json");
    f.window->library()->readSettingsAgain();
    page->reload();
    QVERIFY(page->readOnly());
    for (Section section : {Section::Genres, Section::Languages, Section::Categories})
        QVERIFY(!page->addButton(section)->isEnabled());
    QVERIFY(!page->addArtistButton()->isEnabled());
    QVERIFY(!page->importButton()->isEnabled());
    QVERIFY(!page->changeButton()->isEnabled());
    // A change that is called anyway writes nothing.
    page->addName(Section::Genres, QStringLiteral("Soul"));
    QCOMPARE(f.read(QStringLiteral("Library.json")), QByteArray("not json"));

    // A folder whose `Library.json` is already broken opens read only too.
    Fixture g;
    QVERIFY(g.open("not json"));
    QVERIFY(g.page()->readOnly());
    QVERIFY(!g.page()->addButton(Section::Genres)->isEnabled());
}

void TestRulesPage::fileChangedOutsideIsRefused()
{
    Fixture f;
    QVERIFY(f.open(QByteArray(), "Nova\tPop/US\n"));
    RulesPage *page = f.page();
    f.write(QStringLiteral("Artists.tsv"), "Nova\tPop/US\nMore\tPop/US\nand more\tPop/US\n");
    QVERIFY(f.change([&] { page->addName(Section::Genres, QStringLiteral("Soul")); }));
    QVERIFY2(
        page->message()->text().contains(QStringLiteral("Artists.tsv was changed outside TacetOS")),
        qPrintable(page->message()->text()));
    QVERIFY(!page->settings().genres.contains(QStringLiteral("Soul")));
    // Read again: the same change now goes through.
    QVERIFY(f.change([&] { page->addName(Section::Genres, QStringLiteral("Soul")); }));
    QVERIFY(page->settings().genres.contains(QStringLiteral("Soul")));
    QCOMPARE(page->model()->rowCount(), 3);
}

QTEST_MAIN(TestRulesPage)
#include "tst_rulespage.moc"
