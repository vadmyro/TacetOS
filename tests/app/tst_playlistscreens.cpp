// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "checks.h"
#include "library/librarycontroller.h"
#include "library/libraryempty.h"
#include "library/librarypage.h"
#include "library/librarysidebar.h"
#include "library/tageditor.h"
#include "library/trackmodel.h"
#include "mainwindow.h"
#include "playlists/importdialog.h"
#include "playlists/playlistpage.h"
#include "playlists/playlistsection.h"
#include "playlists/ruleseditor.h"
#include "runner.h"
#include "worker.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTableView>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <QTreeWidget>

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

void put(const QString &root, const QString &path, const QByteArray &bytes)
{
    QVERIFY(QDir().mkpath(QFileInfo(QDir(root).filePath(path)).path()));
    QFile file(QDir(root).filePath(path));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

const QString kRun = QStringLiteral("Playlists/Sport/Run.m3u8");
const QString kChill = QStringLiteral("Playlists/Chill.m3u8");

QByteArray line(const QString &track)
{
    return "../" + track.toUtf8() + '\n';
}

// A library with a folder, two plain playlists and one missing entry.
void prepare(Fixture &f, QStringList *asked, bool *answer)
{
    QVERIFY(f.open());
    put(f.root, kRun, "#EXTM3U\n../" + line(kSong));
    put(f.root, kChill, "#EXTM3U\n" + line(kSong) + "old/Gone.mp3\n" + line(kBeyonce));
    PlaylistSection *section = f.window->playlistSection();
    section->setConfirmer([asked, answer](const QString &text, const QString &) {
        asked->append(text);
        return *answer;
    });
    section->setErrorReporter([asked](const QString &text) { asked->append(text); });
    section->refresh();
}

QStringList titles(const PlaylistPage *page)
{
    QStringList all;
    for (int row = 0; row < page->table()->rowCount(); ++row)
        all << page->table()->item(row, 2)->text();
    return all;
}

std::unique_ptr<QMimeData> tracksData(const QStringList &tracks)
{
    auto data = std::make_unique<QMimeData>();
    data->setData(QStringLiteral("application/x-tacetos-tracks"),
                  tracks.join(QLatin1Char('\n')).toUtf8());
    return data;
}

} // namespace

class TestPlaylistScreens : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir_.path());
    }

    void sectionAndDrops()
    {
        Fixture f;
        QStringList asked;
        bool answer = false;
        prepare(f, &asked, &answer);
        PlaylistSection *section = f.window->playlistSection();
        QCOMPARE(section->tree()->topLevelItemCount(), 2);
        QCOMPARE(section->tree()->topLevelItem(0)->text(0), QStringLiteral("Sport"));
        QCOMPARE(section->item(kRun)->text(1), QStringLiteral("1"));
        QCOMPARE(section->item(kChill)->text(1), QStringLiteral("⚠ 2"));

        const auto tracks = tracksData({kBeyonce});
        QTreeWidgetItem *folder = section->item(QStringLiteral("Playlists/Sport"));
        QVERIFY(!section->canDrop(tracks.get(), folder));
        QVERIFY(!section->canDrop(tracks.get(), nullptr));
        QVERIFY(section->drop(tracks.get(), section->item(kRun)));
        QTRY_COMPARE(section->item(kRun)->text(1), QStringLiteral("2"));

        const std::unique_ptr<QMimeData> self(
            section->dragData(section->item(QStringLiteral("Playlists/Sport"))));
        QVERIFY(!section->canDrop(self.get(), section->item(QStringLiteral("Playlists/Sport"))));
        const std::unique_ptr<QMimeData> chill(section->dragData(section->item(kChill)));
        QVERIFY(section->drop(chill.get(), section->item(QStringLiteral("Playlists/Sport"))));
        QTRY_VERIFY(section->item(QStringLiteral("Playlists/Sport/Chill.m3u8")));

        // Delete asks first, and a refusal keeps the file.
        section->remove(section->item(kRun));
        QCOMPARE(asked.last(),
                 QStringLiteral("Delete the playlist \"Run\"? The tracks stay in your library."));
        QVERIFY(QFile::exists(QDir(f.root).filePath(kRun)));
    }

    void pageOfAPlainPlaylist()
    {
        Fixture f;
        QStringList asked;
        bool answer = false;
        prepare(f, &asked, &answer);
        PlaylistPage *page = f.window->playlistPage();
        f.window->playlistSection()->select(kChill);
        QCOMPARE(page->path(), kChill);
        QVERIFY(!f.window->sidebar()->item(MainPage::Library)->isChecked());
        QCOMPARE(titles(page), QStringList({"Song A", "old/Gone.mp3", QStringLiteral("Beyoncé")}));
        QCOMPARE(page->table()->item(1, 3)->text(), QStringLiteral("Not in your library"));
        QCOMPARE(page->missingLine()->text(), QStringLiteral("1 missing"));

        page->insertTracks(1, {kGenreOnly});
        QCOMPARE(titles(page).at(1), QStringLiteral("Solo"));
        page->table()->selectRow(1);
        page->moveSelection(-1);
        QCOMPARE(titles(page).at(0), QStringLiteral("Solo"));
        page->moveSelection(1);
        QCOMPARE(titles(page).at(1), QStringLiteral("Solo"));
        page->removeSelection();
        QCOMPARE(titles(page).size(), 3);

        page->removeMissingButton()->click();
        QCOMPARE(titles(page).size(), 3);
        answer = true;
        page->removeMissingButton()->click();
        QCOMPARE(titles(page), QStringList({"Song A", QStringLiteral("Beyoncé")}));
        QCOMPARE(asked.last(), QStringLiteral("Remove 1 missing track from this playlist?"));
    }

    void menusOfTheListAndASmartPlaylist()
    {
        Fixture f;
        QStringList asked;
        bool answer = false;
        prepare(f, &asked, &answer);
        PlaylistSection *section = f.window->playlistSection();
        f.page()->selectPaths({kSong});
        QMenu *menu = f.page()->makeRowMenu();
        auto *addTo = menu->findChild<QMenu *>(QStringLiteral("addToPlaylist"));
        auto *ofFolder = menu->findChild<QMenu *>(QStringLiteral("playlistOfFolder"));
        QVERIFY(addTo && ofFolder);
        QCOMPARE(addTo->actions().last()->text(), QStringLiteral("New playlist..."));
        QCOMPARE(ofFolder->actions().first()->text(), QStringLiteral("Music/Pop/US/Nova/Blue"));
        QCOMPARE(ofFolder->actions().last()->text(), QStringLiteral("Music"));

        const std::unique_ptr<QMimeData> dragged(
            f.page()->proxy()->mimeData({f.page()->proxy()->index(0, 0)}));
        QVERIFY(dragged->hasFormat(QStringLiteral("application/x-tacetos-tracks")));

        ofFolder->actions().first()->trigger();
        const QString smart = section->selected();
        QVERIFY(smart.endsWith(QStringLiteral(".tacetos-smart")));
        PlaylistPage *page = f.window->playlistPage();
        QCOMPARE(page->path(), smart);
        QCOMPARE(page->table()->rowCount(), 2);
        QVERIFY(!page->editable());
        QVERIFY(!page->rulesLine()->text().isEmpty());
        QVERIFY(!section->canDrop(tracksData({kRock}).get(), section->item(smart)));
        QStringList entries;
        for (const QAction *action : section->makeMenu(section->item(smart))->actions())
            entries << action->text();
        QCOMPARE(entries,
                 QStringList({"Rename", "Delete", "Show in the file manager", "Edit rules..."}));
    }

    void rulesEditorTurnsSaveOffAndCounts()
    {
        Fixture f;
        QStringList asked;
        bool answer = false;
        prepare(f, &asked, &answer);
        PlaylistSection *section = f.window->playlistSection();
        bool ran = false;
        section->setEditorRunner([&](RulesEditor &editor) {
            ran = true;
            QPushButton *save = editor.saveButton();
            const auto reason = [&](const QString &name) {
                editor.nameField()->setText(name);
                return save->isEnabled() ? QString() : editor.nameReason()->text();
            };
            [&] {
                QVERIFY(save->isEnabled());
                QCOMPARE(reason(QString()), QStringLiteral("This name is empty."));
                QCOMPARE(reason(QStringLiteral("a/b")),
                         QStringLiteral("This name has a character that is not allowed."));
                QCOMPARE(reason(QStringLiteral(" a")),
                         QStringLiteral("This name starts or ends with a space or a dot."));
                QCOMPARE(reason(QStringLiteral("Chill")),
                         QStringLiteral("Another playlist here has this name."));
                editor.nameField()->setText(QStringLiteral("Fresh"));
                QVERIFY(save->isEnabled());

                // No rule: every track of the three areas that can be read.
                QTRY_COMPARE(editor.matchCount()->text(), QStringLiteral("5 tracks match"));
                editor.addRuleButton()->click();
                const RulesEditor::RuleRow &row = editor.rule(0);
                row.field->setCurrentIndex(int(playlists::SmartField::Artist));
                QVERIFY(!save->isEnabled()); // no value yet
                row.op->setCurrentIndex(2);  // contains
                QVERIFY(!save->isEnabled());
                row.text->setText(QStringLiteral("zed"));
                QVERIFY(save->isEnabled());
                // Not at once: after the delay.
                QCOMPARE(editor.matchCount()->text(), QStringLiteral("5 tracks match"));
                QTRY_COMPARE(editor.matchCount()->text(), QStringLiteral("1 track matches"));

                row.field->setCurrentIndex(int(playlists::SmartField::Folder));
                QVERIFY(!save->isEnabled());
                editor.setFolderPicker([&](const QString &root) { return root + "/Playlists"; });
                row.chooseFolder->click();
                QVERIFY(row.folder->text().isEmpty());
                QVERIFY(!editor.folderError()->isHidden());
                editor.setFolderPicker([&](const QString &root) { return root + "/Music/Rock"; });
                row.chooseFolder->click();
                QCOMPARE(row.folder->text(), QStringLiteral("Music/Rock"));
                QVERIFY(editor.folderError()->isHidden());
                QVERIFY(save->isEnabled());
                editor.limitBox()->setChecked(true);
                editor.limitSpin()->setValue(10);
            }();
            return true;
        });
        for (QAction *action : section->addButton()->menu()->actions()) {
            if (action->text() == QStringLiteral("New smart playlist..."))
                action->trigger();
        }
        QVERIFY(ran);
        const QString path = QStringLiteral("Playlists/Fresh.tacetos-smart");
        QCOMPARE(section->selected(), path);
        const auto saved = playlists::loadSmart(QDir(f.root).filePath(path));
        QVERIFY(saved.ok());
        QCOMPARE(saved.definition.limit, 10);
        QCOMPARE(saved.definition.rules.size(), 1);
        PlaylistPage *page = f.window->playlistPage();
        QCOMPARE(page->rulesLine()->text(),
                 QStringLiteral("Folder in Music/Rock, 10 in library order"));
        QVERIFY(page->shuffleButton()->isHidden());
    }

    void editRulesOfAPlaylistAndOfABrokenFile()
    {
        Fixture f;
        QStringList asked;
        bool answer = false;
        prepare(f, &asked, &answer);
        PlaylistSection *section = f.window->playlistSection();
        const QString path = QStringLiteral("Playlists/Old.tacetos-smart");
        QFile file(QDir(f.root).filePath(path));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("not json");
        file.close();
        section->refresh();
        section->select(path);
        PlaylistPage *page = f.window->playlistPage();
        QVERIFY(page->rulesLine()->text().startsWith(
            QStringLiteral("This smart playlist cannot be read: ")));
        QVERIFY(page->editButton()->isEnabled());

        section->setEditorRunner([](RulesEditor &editor) {
            editor.orderBox()->setCurrentIndex(int(playlists::SmartOrder::Random));
            return true;
        });
        page->editButton()->click();
        QVERIFY(playlists::loadSmart(QDir(f.root).filePath(path)).ok());
        QVERIFY(!page->shuffleButton()->isHidden());

        // A genre that the settings do not have is kept and shown in red; a new name.
        playlists::SmartDefinition definition;
        definition.rules << playlists::SmartRule{
            playlists::SmartField::Genre, playlists::SmartOp::Is, QStringLiteral("Gone"), 0, 0, {}};
        QVERIFY(playlists::saveSmart(QDir(f.root).filePath(path), definition));
        section->setEditorRunner([](RulesEditor &editor) {
            const RulesEditor::RuleRow &row = editor.rule(0);
            [&] {
                QCOMPARE(row.choice->currentText(), QStringLiteral("Gone"));
                QCOMPARE(row.choice->property("role").toString(), QStringLiteral("danger"));
                QVERIFY(!row.unknown->isHidden());
                QVERIFY(editor.saveButton()->isEnabled());
            }();
            editor.nameField()->setText(QStringLiteral("New"));
            return true;
        });
        section->editRules(path);
        const QString renamed = QStringLiteral("Playlists/New.tacetos-smart");
        QVERIFY(!QFile::exists(QDir(f.root).filePath(path)));
        const auto saved = playlists::loadSmart(QDir(f.root).filePath(renamed));
        QVERIFY(saved.ok());
        QCOMPARE(saved.definition.rules.first().text, QStringLiteral("Gone"));
        QCOMPARE(page->path(), renamed);
    }

    void newPlaylistIsNamedAndAnOldFileKeepsItsPage()
    {
        Fixture f;
        QStringList asked;
        bool answer = false;
        prepare(f, &asked, &answer);
        PlaylistSection *section = f.window->playlistSection();
        section->newPlaylist(QStringLiteral("Playlists"));
        const QString made = QStringLiteral("Playlists/New playlist.m3u8");
        QTRY_COMPARE(section->selected(), made);
        QVERIFY(section->tree()->findChild<QLineEdit *>());
        QCOMPARE(f.window->playlistPage()->path(), made);

        put(f.root, QStringLiteral("Playlists/Old.m3u"), line(kSong));
        section->refresh();
        section->select(QStringLiteral("Playlists/Old.m3u"));
        f.window->playlistPage()->insertTracks(1, {kRock});
        QTRY_COMPARE(section->selected(), QStringLiteral("Playlists/Old.m3u8"));
        QCOMPARE(f.window->playlistPage()->table()->rowCount(), 2);
    }

    void importReport()
    {
        ImportDialog dialog;
        playlists::ImportReport report;
        dialog.showReport(report);
        QCOMPARE(dialog.text()->text(), QStringLiteral("No playlist found there."));
        report.playlists.append({QStringLiteral("Playlists/A.m3u8"), 2, {QStringLiteral("x.mp3")}});
        dialog.showReport(report);
        QCOMPARE(dialog.text()->text(),
                 QStringLiteral("1 playlist imported. 2 tracks found, 1 not in your library."));
        QVERIFY(!dialog.missingButton()->isHidden());
        QVERIFY(dialog.missingList()->toPlainText().contains(QStringLiteral("x.mp3")));
    }

private:
    QTemporaryDir settingsDir_;
};

QTEST_MAIN(TestPlaylistScreens)
#include "tst_playlistscreens.moc"
