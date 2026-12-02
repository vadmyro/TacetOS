// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "checks.h"
#include "library/librarycontroller.h"
#include "library/libraryempty.h"
#include "library/tosortpage.h"
#include "mainwindow.h"
#include "runner.h"
#include "worker.h"

#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace tacetos;
using namespace tacetos::device;
using namespace tacetos::library;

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
    QStringList notices;
    QStringList opened;
    QStringList trashed;
    int answer = 0;
    bool trashWorks = false;
    QHash<QString, TrackInfo> infos; // by file name

    Fixture() { root = QDir(area.path()).filePath(QStringLiteral("Lib")); }
    // The window first: its library thread reads `infos` until it stops.
    ~Fixture() { window.reset(); }

    void write(const QString &name, const QByteArray &bytes = "not really audio")
    {
        const QString path = QDir(root).filePath(name);
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        QFile file(path);
        QVERIFY2(file.open(QIODevice::WriteOnly), "cannot write the fixture");
        file.write(bytes);
    }

    QByteArray read(const QString &name)
    {
        QFile file(QDir(root).filePath(name));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    void tag(const QString &file, const QString &artist, const QString &title = QString(),
             const QString &album = QString(), const QString &number = QString(),
             library::ReadStatus status = library::ReadStatus::Ok)
    {
        TrackInfo info;
        info.status = status;
        info.artist = artist;
        info.title = title;
        info.album = album;
        info.track = number;
        infos.insert(file, info);
    }

    bool open(const QByteArray &artists = {})
    {
        QDir().mkpath(root);
        if (!artists.isEmpty())
            write(QStringLiteral("Artists.tsv"), artists);
        window.reset(new MainWindow(&world, &clock, &actions, &executor, {}));
        window->attachLibrary(data.path());
        WorkerOptions options;
        options.read = [this](const QString &path) {
            TrackInfo info = infos.value(QFileInfo(path).fileName());
            info.size = QFileInfo(path).size();
            info.modified = QFileInfo(path).lastModified().toMSecsSinceEpoch();
            return info;
        };
        window->library()->setWorkerOptions(options);
        window->libraryEmpty()->setFolderPicker([this] { return root; });
        window->libraryEmpty()->setConfirmation([] { return true; });
        window->libraryEmpty()->chooseFolder();
        ToSortPage *p = page();
        p->setAsker([this](const QString &text, const QStringList &) {
            questions.append(text);
            return answer;
        });
        p->setNotifier([this](const QString &text) { notices.append(text); });
        p->setFolderOpener([this](const QString &folder) { opened.append(folder); });
        p->setTrasher([this](const QString &path, QString *error) {
            if (!trashWorks) {
                *error = QStringLiteral("no trash here");
                return false;
            }
            trashed.append(path);
            return QFile::remove(path);
        });
        return window->library()->state() == LibraryState::Ready;
    }

    ToSortPage *page() { return window->toSortPage(); }

    // Waits for the scan, then for a plan that shows the page.
    bool planned()
    {
        if (!QTest::qWaitFor([&] { return window->library()->status().state == ScanState::Done; },
                             10000))
            return false;
        // A plan asked before the end of the scan may still be on its way: wait for the one
        // asked now.
        page()->reload();
        return QTest::qWaitFor([&] { return page()->planned() && !page()->planPending(); }, 10000);
    }
};

} // namespace

class TestToSortPage : public QObject
{
    Q_OBJECT

private slots:
    void sectionsAndGrouping();
    void sortLineNotInTable();
    void sortLineInvalidPlace();
    void nameChangedAddsALine();
    void sortTheInbox();
    void duplicates();
    void emptyInbox();

private:
    void fillInbox(Fixture &f);
};

void TestToSortPage::fillInbox(Fixture &f)
{
    f.write("To Add/n1.mp3");
    f.write("To Add/n2.mp3");
    f.write("To Add/zed.mp3");
    f.write("To Add/dp.mp3");
    f.write("To Add/noartist.mp3");
    f.write("To Add/known.mp3");
    f.write("To Add/known2.mp3");
    f.write("To Add/broken.flac");
    f.write("Music/Pop/US/Known/Blue/01 - Song.mp3");
    f.tag("n1.mp3", "Nova", "A", "Blue", "1");
    f.tag("n2.mp3", "Nova & Friends", "B", "Blue", "2");
    f.tag("zed.mp3", "Zed Quartet", "Z", "Zed", "1");
    f.tag("dp.mp3", "Dup", "D", "Dup", "1");
    f.tag("noartist.mp3", QString(), "N", "None", "1");
    f.tag("known.mp3", "Known", "Song", "Blue", "1");
    f.tag("known2.mp3", "Known", "Other", "Red", "2");
    f.tag("broken.flac", QString(), QString(), QString(), QString(),
          library::ReadStatus::Unreadable);
}

void TestToSortPage::sectionsAndGrouping()
{
    Fixture f;
    fillInbox(f);
    QVERIFY(f.open("Dup\tPop/XX\nKnown\tPop/US\n"));
    QVERIFY(f.planned());
    ToSortPage *p = f.page();
    QCOMPARE(p->sectionTitles(), (QStringList{"Not in the artist table", "No artist tag",
                                              "Already in the library", "Cannot be read"}));
    QCOMPARE(p->holds()->text(), QStringLiteral("To Add holds 8 files."));
    QCOMPARE(p->canSort()->text(), QStringLiteral("1 can be sorted now."));
    QVERIFY(p->sortInboxButton()->isEnabled());

    // Nova and Nova & Friends share a first name: one line, two files.
    const auto &lines = p->artistLines();
    QCOMPARE(lines.size(), 3);
    QCOMPARE(lines[0].title->text(), QStringLiteral("Dup"));
    QCOMPARE(lines[1].title->text(), QStringLiteral("Nova"));
    QCOMPARE(lines[1].paths.size(), 2);
    QCOMPARE(lines[1].count->text(), QStringLiteral("2 files"));
    QCOMPARE(lines[2].title->text(), QStringLiteral("Zed Quartet"));
    QVERIFY(!lines[1].sort->isEnabled());

    // The invalid place is filled in as far as the lists know it.
    QCOMPARE(lines[0].genre->currentText(), QStringLiteral("Pop"));
    QCOMPARE(lines[0].language->currentText(), QString());
    QVERIFY(lines[0].note->text().contains("Pop/XX"));

    QCOMPARE(p->noArtistPaths(), QStringList{"To Add/noartist.mp3"});
    QCOMPARE(p->duplicateLines().size(), 1);
    QCOMPARE(p->duplicateLines()[0].duplicate.existing,
             QStringLiteral("Music/Pop/US/Known/Blue/01 - Song.mp3"));
    QCOMPARE(p->unreadablePaths(), QStringList{"To Add/broken.flac"});

    QList<QList<CachedTrack>> edited;
    connect(p, &ToSortPage::editRequested,
            [&](const QList<CachedTrack> &tracks) { edited.append(tracks); });
    p->editButtons()[0]->click();
    QCOMPARE(edited.size(), 1);
    QCOMPARE(edited[0][0].path, QStringLiteral("To Add/noartist.mp3"));

    p->showButtons()[0]->click();
    QCOMPARE(f.opened, QStringList{QDir(f.root).filePath("To Add")});
}

void TestToSortPage::sortLineNotInTable()
{
    Fixture f;
    fillInbox(f);
    QVERIFY(f.open("Known\tPop/US\n"));
    QVERIFY(f.planned());
    ToSortPage *p = f.page();
    const auto &lines = p->artistLines();
    int nova = -1;
    for (int i = 0; i < lines.size(); ++i) {
        if (lines[i].title->text() == QLatin1String("Nova"))
            nova = i;
    }
    QVERIFY(nova >= 0);
    QSignalSpy done(p, &ToSortPage::sortDone);
    lines[nova].genre->setCurrentText("Pop");
    QVERIFY(!lines[nova].sort->isEnabled());
    lines[nova].language->setCurrentText("US");
    QVERIFY(lines[nova].sort->isEnabled());
    lines[nova].sort->click();
    QVERIFY(p->sorting());
    QVERIFY(!p->sortInboxButton()->isEnabled());
    QVERIFY(done.wait(10000));
    QVERIFY(f.read("Artists.tsv").contains("Nova\tPop/US\n"));
    QVERIFY(QFileInfo::exists(QDir(f.root).filePath("Music/Pop/US/Nova/Blue/01 - A.mp3")));
    // The other files of the inbox stay where they were.
    QVERIFY(QFileInfo::exists(QDir(f.root).filePath("To Add/zed.mp3")));
    QVERIFY(p->summary()->text().startsWith("2 sorted"));
    // The line leaves the page once the files have moved.
    QVERIFY(QTest::qWaitFor(
        [&] {
            for (const auto &line : p->artistLines()) {
                if (line.title->text() == QLatin1String("Nova"))
                    return false;
            }
            return !p->sorting();
        },
        10000));
}

void TestToSortPage::sortLineInvalidPlace()
{
    Fixture f;
    fillInbox(f);
    QVERIFY(f.open("# mine\nDup\tPop/XX\n"));
    QVERIFY(f.planned());
    ToSortPage *p = f.page();
    const auto &line = p->artistLines()[0];
    QCOMPARE(line.title->text(), QStringLiteral("Dup"));
    QSignalSpy done(p, &ToSortPage::sortDone);
    line.language->setCurrentText("US");
    QVERIFY(line.sort->isEnabled());
    line.sort->click();
    QVERIFY(done.wait(10000));
    // The place of the line found is replaced, no line is added.
    QCOMPARE(f.read("Artists.tsv"), QByteArray("# mine\nDup\tPop/US\n"));
    QVERIFY(QFileInfo::exists(QDir(f.root).filePath("Music/Pop/US/Dup/Dup/01 - D.mp3")));
}

void TestToSortPage::nameChangedAddsALine()
{
    Fixture f;
    fillInbox(f);
    QVERIFY(f.open("Dup\tPop/XX\n"));
    QVERIFY(f.planned());
    ToSortPage *p = f.page();
    const auto &line = p->artistLines()[0];
    QSignalSpy done(p, &ToSortPage::sortDone);
    line.name->setText("Dup");
    line.name->setText("Dup Dup");
    line.language->setCurrentText("US");
    line.sort->click();
    QVERIFY(done.wait(10000));
    // The name was changed: the old line stays and a new one is added.
    QCOMPARE(f.read("Artists.tsv"), QByteArray("Dup\tPop/XX\nDup Dup\tPop/US\n"));
    // A name that is not valid keeps Sort off.
    line.name->setText("#x");
    QVERIFY(!line.sort->isEnabled());
    line.name->setText("a\tb");
    QVERIFY(!line.sort->isEnabled());
}

void TestToSortPage::sortTheInbox()
{
    Fixture f;
    fillInbox(f);
    QVERIFY(f.open("Known\tPop/US\n"));
    QVERIFY(f.planned());
    ToSortPage *p = f.page();
    QSignalSpy done(p, &ToSortPage::sortDone);
    p->sortInboxButton()->click();
    QVERIFY(done.wait(10000));
    QVERIFY(QFileInfo::exists(QDir(f.root).filePath("Music/Pop/US/Known/Red/02 - Other.mp3")));
    // 1 sorted, then what stays: 6 files without a place or an artist (the two of Nova, Zed,
    // Dup, the one with no artist tag and the one that cannot be read, which has no artist
    // either) and the duplicate.
    QCOMPARE(p->summary()->text(), QStringLiteral("1 sorted, 6 left, 1 already in the library."));
    QVERIFY(!p->failed()->isVisible());
}

void TestToSortPage::duplicates()
{
    Fixture f;
    fillInbox(f);
    QVERIFY(f.open("Known\tPop/US\n"));
    QVERIFY(f.planned());
    ToSortPage *p = f.page();
    p->duplicateLines()[0].showBoth->click();
    QCOMPARE(f.opened, (QStringList{QDir(f.root).filePath("To Add"),
                                    QDir(f.root).filePath("Music/Pop/US/Known/Blue")}));

    // Cancel changes nothing.
    f.answer = -1;
    p->duplicateLines()[0].remove->click();
    QCOMPARE(f.questions,
             QStringList{"Move To Add/known.mp3 to the trash? The copy in your library stays."});
    QVERIFY(QFileInfo::exists(QDir(f.root).filePath("To Add/known.mp3")));

    // The system refuses: a message, and nothing is deleted.
    f.answer = 0;
    p->duplicateLines()[0].remove->click();
    QCOMPARE(f.notices.size(), 1);
    QVERIFY(f.notices[0].startsWith("This file cannot go to the trash: no trash here."));
    QVERIFY(QFileInfo::exists(QDir(f.root).filePath("To Add/known.mp3")));

    // The trash works (the test stands in for it: a real trash is not touched).
    f.trashWorks = true;
    p->duplicateLines()[0].remove->click();
    QCOMPARE(f.trashed, QStringList{QDir(f.root).filePath("To Add/known.mp3")});
    QVERIFY(QTest::qWaitFor([&] { return p->duplicateLines().isEmpty(); }, 10000));
}

void TestToSortPage::emptyInbox()
{
    Fixture f;
    f.write("Music/Pop/US/Known/Blue/01 - Song.mp3");
    f.tag("01 - Song.mp3", "Known", "Song", "Blue", "1");
    QVERIFY(f.open());
    QVERIFY(f.planned());
    ToSortPage *p = f.page();
    QVERIFY(p->inboxEmpty());
    QCOMPARE(p->emptyTitle()->text(), QStringLiteral("Nothing to sort."));
    QCOMPARE(
        p->emptyText()->text(),
        QStringLiteral("Put music in the To Add folder of your library, then come back here."));
    QVERIFY(p->sectionTitles().isEmpty());
    p->showInboxButton()->click();
    QCOMPARE(f.opened, QStringList{QDir(f.root).filePath("To Add")});
}

QTEST_MAIN(TestToSortPage)
#include "tst_tosortpage.moc"
