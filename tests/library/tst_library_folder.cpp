// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Folder" of docs/specs/library.md section 12: the checks of a chosen folder, the
// confirmation, the skeleton, the states and the file `location.json`.

#include "location.h"
#include "skeleton.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

using namespace tacetos::library;

namespace {

void touch(const QString &path, const QByteArray &content = "x")
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
}

QByteArray readAll(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

} // namespace

class TestLibraryFolder : public QObject
{
    Q_OBJECT

private slots:
    void init();

    void refusalsInOrder();
    void readOnlyIsRefused();
    void homeAndFileSystemRootAreTooBroad();
    void iPodMountIsRefused();
    void needsConfirmation();
    void notNeededWhenAnEntryIsThere();
    void skeletonWithRnB();
    void skeletonLeavesWhatExists();
    void skeletonUsesTheSettingsOfTheFolder();
    void brokenSettingsMakeEntriesOnly();
    void nothingCreatedInAMissingRoot();
    void statesAndLocationFile();
    void locationFileMissingBrokenOrOtherFormat_data();
    void locationFileMissingBrokenOrOtherFormat();
    void changeOfFolderKeepsTheOldOneAndDeletesTheCache();
    void sameFolderKeepsTheCache();

private:
    FolderContext context() const
    {
        FolderContext c;
        c.dataFolder = m_base->filePath(QStringLiteral("data"));
        c.homeFolder = m_base->filePath(QStringLiteral("home"));
        return c;
    }
    QString make(const QString &relative) const
    {
        const QString path = m_base->filePath(relative);
        QDir().mkpath(path);
        return path;
    }

    std::unique_ptr<QTemporaryDir> m_base;
};

void TestLibraryFolder::init()
{
    m_base = std::make_unique<QTemporaryDir>();
    QVERIFY(m_base->isValid());
    make(QStringLiteral("data"));
    make(QStringLiteral("home"));
}

void TestLibraryFolder::refusalsInOrder()
{
    FolderContext c = context();
    const QString mount = make(QStringLiteral("ipod"));
    c.ipodMounts = {mount};

    // 1: missing, even for a folder that would fail every other check.
    QCOMPARE(checkFolder(c, m_base->filePath(QStringLiteral("data/nothing"))).refusal,
             FolderRefusal::Missing);
    QCOMPARE(checkFolder(c, m_base->filePath(QStringLiteral("ipod/none"))).refusal,
             FolderRefusal::Missing);
    QCOMPARE(checkFolder(c, QString()).refusal, FolderRefusal::Missing);
    touch(m_base->filePath(QStringLiteral("plain.txt")));
    QCOMPARE(checkFolder(c, m_base->filePath(QStringLiteral("plain.txt"))).refusal,
             FolderRefusal::Missing);

    // 3 before 4 and 5: the home folder, also given as a data folder and an iPod.
    c.dataFolder = c.homeFolder;
    c.ipodMounts = {c.homeFolder};
    QCOMPARE(checkFolder(c, c.homeFolder).refusal, FolderRefusal::TooBroad);

    // 4 before 5.
    c = context();
    c.ipodMounts = {c.dataFolder};
    QCOMPARE(checkFolder(c, c.dataFolder).refusal, FolderRefusal::AppData);

    // 5.
    c = context();
    c.ipodMounts = {mount};
    QCOMPARE(checkFolder(c, mount).refusal, FolderRefusal::OnIpod);

    // The refusals carry a refused verdict, and a good folder none.
    QCOMPARE(checkFolder(c, mount).verdict, FolderVerdict::Refused);
    const QString good = make(QStringLiteral("good"));
    QCOMPARE(checkFolder(c, good).verdict, FolderVerdict::Accepted);
    QCOMPARE(checkFolder(c, good).refusal, FolderRefusal::None);
    QCOMPARE(folderRefusalName(FolderRefusal::Missing), QStringLiteral("missing"));
    QCOMPARE(folderRefusalName(FolderRefusal::ReadOnly), QStringLiteral("read-only"));
    QCOMPARE(folderRefusalName(FolderRefusal::TooBroad), QStringLiteral("too-broad"));
    QCOMPARE(folderRefusalName(FolderRefusal::AppData), QStringLiteral("app-data"));
    QCOMPARE(folderRefusalName(FolderRefusal::OnIpod), QStringLiteral("on-ipod"));
    // The test of writing leaves nothing behind.
    QVERIFY(QDir(good).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden));
}

void TestLibraryFolder::readOnlyIsRefused()
{
#ifdef Q_OS_WIN
    QSKIP("Folder permissions work differently on Windows");
#endif
    const QString folder = make(QStringLiteral("locked"));
    QVERIFY(QFile::setPermissions(folder, QFileDevice::ReadOwner | QFileDevice::ExeOwner));
    const FolderCheck check = checkFolder(context(), folder);
    QFile::setPermissions(folder,
                          QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    if (check.refusal != FolderRefusal::ReadOnly && check.verdict == FolderVerdict::Accepted)
        QSKIP("The test runs with rights that ignore permissions (root)");
    QCOMPARE(check.refusal, FolderRefusal::ReadOnly);
}

void TestLibraryFolder::homeAndFileSystemRootAreTooBroad()
{
    QCOMPARE(checkFolder(context(), context().homeFolder).refusal, FolderRefusal::TooBroad);
    // A folder in the home folder is fine.
    const QString inHome = make(QStringLiteral("home/Music/iPod"));
    QCOMPARE(checkFolder(context(), inHome).verdict, FolderVerdict::Accepted);
    // The root of a file system: refused as too broad, or earlier as read only when the
    // test is not allowed to write there.
    const FolderCheck root = checkFolder(context(), QDir::rootPath());
    QCOMPARE(root.verdict, FolderVerdict::Refused);
    QVERIFY(root.refusal == FolderRefusal::TooBroad || root.refusal == FolderRefusal::ReadOnly);
}

void TestLibraryFolder::iPodMountIsRefused()
{
    FolderContext c = context();
    const QString mount = make(QStringLiteral("media/IPOD"));
    const QString inside = make(QStringLiteral("media/IPOD/Music/Library"));
    const QString sibling = make(QStringLiteral("media/IPOD2"));
    c.ipodMounts = {mount, QString()};
    QCOMPARE(checkFolder(c, inside).refusal, FolderRefusal::OnIpod);
    QCOMPARE(checkFolder(c, mount).refusal, FolderRefusal::OnIpod);
    // A folder that only starts with the same letters is not on the iPod.
    QCOMPARE(checkFolder(c, sibling).verdict, FolderVerdict::Accepted);
    // The parent of a mount point is not refused either.
    QCOMPARE(checkFolder(c, m_base->filePath(QStringLiteral("media"))).refusal,
             FolderRefusal::None);
}

void TestLibraryFolder::needsConfirmation()
{
    const QString dir = make(QStringLiteral("holiday"));
    QCOMPARE(checkFolder(context(), dir).verdict, FolderVerdict::Accepted); // empty
    touch(dir + QStringLiteral("/photo.jpg"));
    FolderCheck check = checkFolder(context(), dir);
    QCOMPARE(check.verdict, FolderVerdict::NeedsConfirmation);
    QCOMPARE(check.refusal, FolderRefusal::None);

    // A hidden file counts as a file already there.
    const QString hidden = make(QStringLiteral("hidden"));
    touch(hidden + QStringLiteral("/.config"));
    QCOMPARE(checkFolder(context(), hidden).verdict, FolderVerdict::NeedsConfirmation);

    // Without the confirmation nothing is applied: not the skeleton, not the file.
    ChooseResult result = chooseFolder(context(), dir, false);
    QVERIFY(!result.applied);
    QCOMPARE(result.check.verdict, FolderVerdict::NeedsConfirmation);
    QVERIFY(!QFileInfo::exists(dir + QStringLiteral("/Music")));
    QCOMPARE(libraryStatus(context().dataFolder).state, LibraryState::NotSet);

    // With it the folders are added next to the files, which are not touched.
    result = chooseFolder(context(), dir, true);
    QVERIFY2(result.applied, qPrintable(result.error));
    QVERIFY(QFileInfo(dir + QStringLiteral("/Music/Rap")).isDir());
    QCOMPARE(readAll(dir + QStringLiteral("/photo.jpg")), QByteArray("x"));
}

void TestLibraryFolder::notNeededWhenAnEntryIsThere()
{
    for (const QString &entry : entryNames()) {
        const QString dir = make(QStringLiteral("lib-") + entry);
        touch(dir + QStringLiteral("/notes.txt"));
        if (entry == QStringLiteral("Artists.tsv"))
            touch(dir + QLatin1Char('/') + entry);
        else
            make(QStringLiteral("lib-") + entry + QLatin1Char('/') + entry);
        QCOMPARE(checkFolder(context(), dir).verdict, FolderVerdict::Accepted);
    }
}

void TestLibraryFolder::skeletonWithRnB()
{
    const QString root = make(QStringLiteral("lib"));
    const LibrarySettings settings = LibrarySettings::defaults();
    const SkeletonResult result = createSkeleton(root, settings);
    QVERIFY2(result.ok, qPrintable(result.error));

    for (const QString &name : areaNames() + QStringList{QStringLiteral("Playlists")})
        QVERIFY2(QFileInfo(root + QLatin1Char('/') + name).isDir(), qPrintable(name));
    QVERIFY(QFileInfo(root + QStringLiteral("/Artists.tsv")).isFile());
    QCOMPARE(QFileInfo(root + QStringLiteral("/Artists.tsv")).size(), 0);

    // `R&B`, as it is written in the table (Q4).
    QVERIFY(QFileInfo(root + QStringLiteral("/Music/R&B")).isDir());
    QVERIFY(QFileInfo(root + QStringLiteral("/To Add/R&B/FR")).isDir());
    int pairs = 0;
    for (const QString &genre : settings.genres) {
        QVERIFY(QFileInfo(root + QStringLiteral("/Music/") + genre).isDir());
        for (const QString &language : settings.languages) {
            QVERIFY(
                QFileInfo(root + QStringLiteral("/To Add/") + genre + QLatin1Char('/') + language)
                    .isDir());
            ++pairs;
        }
    }
    QCOMPARE(pairs, 70);
    // The language folders of Music/ are only made when a file needs them.
    QVERIFY(QDir(root + QStringLiteral("/Music/Rap")).isEmpty());
    // 5 entry folders and the file, 10 genre folders in Music/, 70 pairs in To Add/.
    QCOMPARE(result.created, 5 + 1 + 10 + 70);
}

void TestLibraryFolder::skeletonLeavesWhatExists()
{
    const QString root = make(QStringLiteral("lib"));
    touch(root + QStringLiteral("/Artists.tsv"), "Drake\tRap\tUS\n");
    touch(root + QStringLiteral("/Music/Rap/US/Drake/Album/01.mp3"), "audio");
    touch(root + QStringLiteral("/To Add/Rap/FR/new.mp3"), "new");
    const SkeletonResult result = createSkeleton(root, LibrarySettings::defaults());
    QVERIFY(result.ok);
    QCOMPARE(readAll(root + QStringLiteral("/Artists.tsv")), QByteArray("Drake\tRap\tUS\n"));
    QCOMPARE(readAll(root + QStringLiteral("/Music/Rap/US/Drake/Album/01.mp3")),
             QByteArray("audio"));
    QCOMPARE(readAll(root + QStringLiteral("/To Add/Rap/FR/new.mp3")), QByteArray("new"));

    // A second call has nothing left to make.
    const SkeletonResult again = createSkeleton(root, LibrarySettings::defaults());
    QVERIFY(again.ok);
    QCOMPARE(again.created, 0);
}

void TestLibraryFolder::skeletonUsesTheSettingsOfTheFolder()
{
    const QString root = make(QStringLiteral("lib"));
    LibrarySettings settings;
    settings.genres = {QStringLiteral("Jazz"), QStringLiteral("R&B")};
    settings.languages = {QStringLiteral("FR")};
    QVERIFY(LibrarySettings::save(root, settings));

    const ChooseResult result =
        chooseFolder(context(), root, true); // `Library.json` alone is not an entry
    QVERIFY2(result.applied, qPrintable(result.error));
    QVERIFY(result.settingsReason.isEmpty());
    QVERIFY(QFileInfo(root + QStringLiteral("/Music/Jazz")).isDir());
    QVERIFY(QFileInfo(root + QStringLiteral("/To Add/R&B/FR")).isDir());
    QVERIFY(!QFileInfo::exists(root + QStringLiteral("/Music/Rap")));
    QVERIFY(!QFileInfo::exists(root + QStringLiteral("/To Add/Jazz/US")));
}

void TestLibraryFolder::brokenSettingsMakeEntriesOnly()
{
    const QString root = make(QStringLiteral("lib"));
    touch(root + QStringLiteral("/Library.json"), "{ not json");
    const ChooseResult result = chooseFolder(context(), root, true);
    QVERIFY2(result.applied, qPrintable(result.error));
    QCOMPARE(result.settingsReason, QStringLiteral("not-json"));
    QVERIFY(QFileInfo(root + QStringLiteral("/To Add")).isDir());
    QVERIFY(QFileInfo(root + QStringLiteral("/Artists.tsv")).isFile());
    QVERIFY(!QFileInfo::exists(root + QStringLiteral("/Music/Rap")));
    QCOMPARE(readAll(root + QStringLiteral("/Library.json")), QByteArray("{ not json"));
}

void TestLibraryFolder::nothingCreatedInAMissingRoot()
{
    const QString missing = m_base->filePath(QStringLiteral("mnt/disk"));
    SkeletonResult result = createSkeleton(missing, LibrarySettings::defaults());
    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("root-missing"));
    QCOMPARE(result.created, 0);
    result = createEntries(missing);
    QVERIFY(!result.ok);
    QVERIFY(!QFileInfo::exists(m_base->filePath(QStringLiteral("mnt"))));

    // A root that is a file is not a folder either.
    touch(m_base->filePath(QStringLiteral("file")));
    QVERIFY(
        !createSkeleton(m_base->filePath(QStringLiteral("file")), LibrarySettings::defaults()).ok);

    // Choosing it is refused and writes no `location.json`.
    const ChooseResult chosen = chooseFolder(context(), missing, true);
    QVERIFY(!chosen.applied);
    QCOMPARE(chosen.check.refusal, FolderRefusal::Missing);
    QVERIFY(!QFileInfo::exists(m_base->filePath(QStringLiteral("mnt"))));
    QVERIFY(!QFileInfo::exists(locationFilePath(context().dataFolder)));
}

void TestLibraryFolder::statesAndLocationFile()
{
    const FolderContext c = context();
    QCOMPARE(libraryStatus(c.dataFolder).state, LibraryState::NotSet);
    QCOMPARE(libraryStateName(LibraryState::NotSet), QStringLiteral("not-set"));
    QCOMPARE(libraryStateName(LibraryState::Unavailable), QStringLiteral("unavailable"));
    QCOMPARE(libraryStateName(LibraryState::Ready), QStringLiteral("ready"));

    const QString root = make(QStringLiteral("disk/lib"));
    const QString messy = root + QStringLiteral("/../lib/");
    const ChooseResult chosen = chooseFolder(c, messy, false);
    QVERIFY2(chosen.applied, qPrintable(chosen.error));
    QCOMPARE(chosen.root, root);

    // The file, as the spec shows it: format first, a clean absolute path with `/`.
    QCOMPARE(readAll(locationFilePath(c.dataFolder)),
             QByteArray("{\n  \"format\": 1,\n  \"folder\": \"") + root.toUtf8() + "\"\n}\n");
    QVERIFY(locationFilePath(c.dataFolder).endsWith(QStringLiteral("/library/location.json")));

    LibraryStatus status = libraryStatus(c.dataFolder);
    QCOMPARE(status.state, LibraryState::Ready);
    QCOMPARE(status.folder, root);

    // The disk goes: unavailable, and nothing is created at the next job.
    QVERIFY(QDir(m_base->filePath(QStringLiteral("disk"))).removeRecursively());
    status = libraryStatus(c.dataFolder);
    QCOMPARE(status.state, LibraryState::Unavailable);
    QCOMPARE(status.folder, root);
    QVERIFY(!createSkeleton(status.folder, LibrarySettings::defaults()).ok);
    QVERIFY(!QFileInfo::exists(m_base->filePath(QStringLiteral("disk"))));

    // The disk is back.
    QDir().mkpath(root);
    QCOMPARE(libraryStatus(c.dataFolder).state, LibraryState::Ready);
}

void TestLibraryFolder::locationFileMissingBrokenOrOtherFormat_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<QString>("reason");

    QTest::newRow("not json") << QByteArray("{ folder") << "not-json";
    QTest::newRow("array") << QByteArray("[]") << "unsupported-format";
    QTest::newRow("format 2") << QByteArray(R"({"format": 2, "folder": "/x"})")
                              << "unsupported-format";
    QTest::newRow("no format") << QByteArray(R"({"folder": "/x"})") << "unsupported-format";
    QTest::newRow("no folder") << QByteArray(R"({"format": 1})") << "no-folder";
    QTest::newRow("folder number") << QByteArray(R"({"format": 1, "folder": 3})") << "no-folder";
    QTest::newRow("folder empty") << QByteArray(R"({"format": 1, "folder": ""})") << "no-folder";
}

void TestLibraryFolder::locationFileMissingBrokenOrOtherFormat()
{
    QFETCH(QByteArray, content);
    QFETCH(QString, reason);
    const QString data = context().dataFolder;

    QVERIFY(loadLocation(data).folder.isEmpty());
    QVERIFY(loadLocation(data).reason.isEmpty()); // missing: no warning

    touch(locationFilePath(data), content);
    const LocationLoad load = loadLocation(data);
    QVERIFY(load.folder.isEmpty());
    QCOMPARE(load.reason, reason);
    const LibraryStatus status = libraryStatus(data);
    QCOMPARE(status.state, LibraryState::NotSet);
    QCOMPARE(status.reason, reason);
}

void TestLibraryFolder::changeOfFolderKeepsTheOldOneAndDeletesTheCache()
{
    const FolderContext c = context();
    const QString oldRoot = make(QStringLiteral("old"));
    const QString newRoot = make(QStringLiteral("new"));
    QVERIFY(chooseFolder(c, oldRoot, false).applied);
    touch(oldRoot + QStringLiteral("/Music/Rap/US/A/B/01.mp3"), "music");

    const QString cache = QDir(c.dataFolder).filePath(kCacheFile);
    touch(cache);
    touch(cache + QStringLiteral("-wal"));
    touch(cache + QStringLiteral("-shm"));

    const ChooseResult result = chooseFolder(c, newRoot, false);
    QVERIFY2(result.applied, qPrintable(result.error));
    QCOMPARE(libraryStatus(c.dataFolder).folder, newRoot);
    QVERIFY(!QFileInfo::exists(cache));
    QVERIFY(!QFileInfo::exists(cache + QStringLiteral("-wal")));
    QVERIFY(!QFileInfo::exists(cache + QStringLiteral("-shm")));

    // The old folder is as it was: its music and its folders are all there.
    QCOMPARE(readAll(oldRoot + QStringLiteral("/Music/Rap/US/A/B/01.mp3")), QByteArray("music"));
    QVERIFY(QFileInfo(oldRoot + QStringLiteral("/To Add/Pop/DE")).isDir());
    QVERIFY(QFileInfo(newRoot + QStringLiteral("/To Add/Pop/DE")).isDir());
}

void TestLibraryFolder::sameFolderKeepsTheCache()
{
    const FolderContext c = context();
    const QString root = make(QStringLiteral("lib"));
    QVERIFY(chooseFolder(c, root, false).applied);
    const QString cache = QDir(c.dataFolder).filePath(kCacheFile);
    touch(cache);
    QVERIFY(chooseFolder(c, root + QStringLiteral("/"), false).applied);
    QVERIFY(QFileInfo::exists(cache));
}

QTEST_GUILESS_MAIN(TestLibraryFolder)
#include "tst_library_folder.moc"
