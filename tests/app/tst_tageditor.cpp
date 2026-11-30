// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "library/librarycontroller.h"
#include "library/tageditor.h"
#include "library/thumbnails.h"
#include "rules.h"
#include "tags.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QProcess>
#include <QPushButton>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace tacetos;
using namespace tacetos::library;

namespace {

constexpr int kSkipExitCode = 77;

CachedTrack track(const QString &path, const QString &format, const QString &area,
                  const TrackInfo &info)
{
    CachedTrack result;
    result.path = path;
    result.format = format;
    result.area = area;
    result.info = info;
    result.info.status = ReadStatus::Ok;
    return result;
}

TrackInfo tags(const QString &title, const QString &artist, const QString &album,
               const QString &number, const QStringList &categories = {})
{
    TrackInfo info;
    info.title = title;
    info.artist = artist;
    info.album = album;
    info.track = number;
    info.grouping = categories;
    return info;
}

} // namespace

class TestTagEditor : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void oneTrackAndSeveral();
    void severalValuesIsNeverWritten();
    void categoriesInThreeStates();
    void readOnlyFormats();
    void m4aNumbers();
    void placementLines();
    void newCategoryAndSave();

private:
    QString copyFixture(const QString &fixture, const QString &relative);
    QString abs(const QString &relative) const { return QDir(m_root).filePath(relative); }
    void openLibrary();
    CachedTrack read(const QString &relative, const QString &area);

    QTemporaryDir m_extra;
    QTemporaryDir m_work;
    QString m_root;
    std::unique_ptr<LibraryController> m_controller;
    std::unique_ptr<ThumbnailCache> m_thumbs;
};

void TestTagEditor::initTestCase()
{
    QVERIFY(m_extra.isValid());
    QString python = QStandardPaths::findExecutable(QStringLiteral("python3"));
    if (python.isEmpty())
        python = QStandardPaths::findExecutable(QStringLiteral("python"));
    if (python.isEmpty())
        QSKIP("python3 is needed to write the fixtures");
    QProcess generator;
    generator.start(python, {QStringLiteral(TACETOS_FIXTURES_DIR "/make_fake_library.py"),
                             QStringLiteral("--set"), QStringLiteral("extra"), m_extra.path()});
    QVERIFY(generator.waitForFinished(180000));
    if (generator.exitCode() == kSkipExitCode)
        QSKIP("ffmpeg is needed to write the fixtures");
    QVERIFY2(generator.exitCode() == 0, generator.readAllStandardError().constData());
}

void TestTagEditor::init()
{
    m_controller.reset();
    m_thumbs.reset();
    m_work.remove();
    m_work = QTemporaryDir();
    QVERIFY(m_work.isValid());
    m_root = m_work.filePath(QStringLiteral("Lib"));
    QVERIFY(QDir().mkpath(m_root));
}

QString TestTagEditor::copyFixture(const QString &fixture, const QString &relative)
{
    const QString target = abs(relative);
    QDir().mkpath(QFileInfo(target).path());
    QFile::copy(m_extra.filePath(fixture), target);
    return target;
}

void TestTagEditor::openLibrary()
{
    m_controller.reset(new LibraryController(m_work.filePath(QStringLiteral("data"))));
    m_thumbs.reset(new ThumbnailCache(m_work.filePath(QStringLiteral("data"))));
    const library::ChooseResult result = m_controller->chooseFolder(m_root, true);
    Q_UNUSED(result);
    QTRY_VERIFY_WITH_TIMEOUT(m_controller->status().state == ScanState::Done, 20000);
}

CachedTrack TestTagEditor::read(const QString &relative, const QString &area)
{
    return track(relative, QFileInfo(relative).suffix(), area, readTrack(abs(relative)));
}

void TestTagEditor::oneTrackAndSeveral()
{
    copyFixture("Grouping/one.mp3", "Music/Pop/US/Nova/Blue/01 A.mp3");
    openLibrary();
    const QList<CachedTrack> two = {
        track("Music/Pop/US/Nova/Blue/01 A.mp3", "mp3", "music", tags("A", "Nova", "Blue", "1")),
        track("Music/Pop/US/Nova/Blue/02 B.mp3", "mp3", "music",
              tags("B", "Nova", "Blue (Deluxe)", "2"))};

    TagEditor one(m_controller.get(), m_thumbs.get(), {two.first()});
    QCOMPARE(one.edit(TagEditor::Title)->text(), QStringLiteral("A"));
    QVERIFY(one.edit(TagEditor::Title)->isEnabled());
    QVERIFY(one.edit(TagEditor::Track)->isEnabled());
    QVERIFY(!one.saveButton()->isEnabled());

    TagEditor several(m_controller.get(), m_thumbs.get(), two);
    QCOMPARE(several.edit(TagEditor::Artist)->text(), QStringLiteral("Nova"));
    QCOMPARE(several.edit(TagEditor::Album)->text(), QString());
    QCOMPARE(several.edit(TagEditor::Album)->placeholderText(), QStringLiteral("Several values"));
    QVERIFY(!several.edit(TagEditor::Title)->isEnabled());
    QVERIFY(!several.edit(TagEditor::Track)->isEnabled());
    QVERIFY(several.edit(TagEditor::Disc)->isEnabled());
}

void TestTagEditor::severalValuesIsNeverWritten()
{
    openLibrary();
    const QList<CachedTrack> two = {
        track("Music/Pop/US/Nova/Blue/01 A.mp3", "mp3", "music", tags("A", "Nova", "Blue", "1")),
        track("Music/Pop/US/Nova/Blue/02 B.mp3", "mp3", "music", tags("B", "Zed", "Blue", "2"))};
    TagEditor editor(m_controller.get(), m_thumbs.get(), two);
    QVERIFY(editor.changes().isEmpty());
    editor.edit(TagEditor::Disc)->setText(QStringLiteral("2"));
    const TagChanges changes = editor.changes();
    QVERIFY(!changes.artist);
    QVERIFY(!changes.album);
    QCOMPARE(*changes.disc, QStringLiteral("2"));
    // Left empty, "Several values" stays out; an emptied single value removes the tag.
    editor.edit(TagEditor::Disc)->clear();
    QVERIFY(editor.changes().isEmpty());
    TagEditor single(m_controller.get(), m_thumbs.get(), {two.first()});
    single.edit(TagEditor::Album)->clear();
    QCOMPARE(*single.changes().album, QString());
}

void TestTagEditor::categoriesInThreeStates()
{
    openLibrary();
    LibrarySettings settings = LibrarySettings::defaults();
    settings.categories = {QStringLiteral("Chill"), QStringLiteral("Night"),
                           QStringLiteral("Party")};
    QVERIFY(LibrarySettings::save(m_root, settings));
    const QList<CachedTrack> two = {
        track("Music/Pop/US/Nova/Blue/01 A.mp3", "mp3", "music",
              tags("A", "Nova", "Blue", "1", {"Chill", "Night", "Odd"})),
        track("Music/Pop/US/Nova/Blue/02 B.mp3", "mp3", "music",
              tags("B", "Nova", "Blue", "2", {"Chill"}))};
    TagEditor editor(m_controller.get(), m_thumbs.get(), two);
    QCOMPARE(editor.categoryBox("Chill")->checkState(), Qt::Checked);
    QCOMPARE(editor.categoryBox("Night")->checkState(), Qt::PartiallyChecked);
    QCOMPARE(editor.categoryBox("Party")->checkState(), Qt::Unchecked);
    QVERIFY(editor.categoryBox("Odd")->font().italic());
    QCOMPARE(editor.categoryBoxes().last()->text(), QStringLiteral("Odd"));

    QVERIFY(editor.edits().isEmpty());
    editor.categoryBox("Night")->click();
    QCOMPARE(editor.categoryBox("Night")->checkState(), Qt::Checked);
    QCOMPARE(editor.edits().size(), 1); // only the track that lacked it
    QCOMPARE(*editor.edits().first().changes.grouping, (QStringList{"Chill", "Night"}));
    editor.categoryBox("Night")->click();
    QCOMPARE(editor.categoryBox("Night")->checkState(), Qt::Unchecked);
    QCOMPARE(editor.edits().size(), 1);
    QCOMPARE(*editor.edits().first().changes.grouping, (QStringList{"Chill", "Odd"}));
    // Categories never move a track.
    QVERIFY(editor.placement()->text().isEmpty());
}

void TestTagEditor::readOnlyFormats()
{
    openLibrary();
    const CachedTrack wav =
        track("Music/Pop/US/Nova/Blue/01 A.wav", "wav", "music", tags("A", "Nova", "Blue", "1"));
    const CachedTrack mp3 =
        track("Music/Pop/US/Nova/Blue/02 B.mp3", "mp3", "music", tags("B", "Nova", "Blue", "2"));
    TagEditor only(m_controller.get(), m_thumbs.get(), {wav});
    for (int field = 0; field < TagEditor::FieldCount; ++field)
        QVERIFY(!only.edit(TagEditor::Field(field))->isEnabled());
    QCOMPARE(only.notice()->text(),
             QStringLiteral("TacetOS can read the tags of WAV files, but not write them."));
    QVERIFY(!only.saveButton()->isEnabled());

    TagEditor mixed(m_controller.get(), m_thumbs.get(), {wav, mp3});
    QCOMPARE(mixed.writableCount(), 1);
    QCOMPARE(mixed.notice()->text(),
             QStringLiteral("1 of these tracks cannot be changed (WAV files)."));
    QVERIFY(mixed.edit(TagEditor::Artist)->isEnabled());
}

void TestTagEditor::m4aNumbers()
{
    openLibrary();
    TagEditor editor(
        m_controller.get(), m_thumbs.get(),
        {track("Music/Pop/US/Nova/Blue/01 A.m4a", "m4a", "music", tags("A", "Nova", "Blue", "1"))});
    editor.edit(TagEditor::Track)->setText(QStringLiteral("A3"));
    QVERIFY(!editor.fieldMessage(TagEditor::Track)->isHidden());
    QVERIFY(editor.edit(TagEditor::Track)->property("invalid").toBool());
    QVERIFY(!editor.saveButton()->isEnabled());
    editor.edit(TagEditor::Track)->setText(QStringLiteral("3/12"));
    QVERIFY(editor.fieldMessage(TagEditor::Track)->isHidden());
    QVERIFY(editor.saveButton()->isEnabled());
    editor.edit(TagEditor::Disc)->setText(QStringLiteral("70000"));
    QVERIFY(!editor.saveButton()->isEnabled());
}

void TestTagEditor::placementLines()
{
    openLibrary();
    const CachedTrack a =
        track("Music/Pop/US/Nova/Blue/" + trackFileName("A", "1", QString(), "x.mp3"), "mp3",
              "music", tags("A", "Nova", "Blue", "1"));
    const CachedTrack b =
        track("Music/Pop/US/Nova/Blue/" + trackFileName("B", "2", QString(), "x.mp3"), "mp3",
              "music", tags("B", "Nova", "Blue (Deluxe)", "2"));
    const CachedTrack inbox =
        track("To Add/x.mp3", "mp3", "inbox", tags("X", "Nobody", "Alone", "1"));
    const LibrarySettings settings = LibrarySettings::defaults();
    const ArtistTable table;
    TagChanges artist;
    artist.artist = QStringLiteral("Zed");

    QCOMPARE(placementLine({a}, artist, settings, table),
             QStringLiteral("Moves to Music/Pop/US/Zed/Blue/"));
    TagChanges album;
    album.album = QStringLiteral("Blue");
    QCOMPARE(placementLine({a, b}, album, settings, table), QString());
    TagChanges deluxe;
    deluxe.album = QStringLiteral("Blue (Deluxe)");
    QCOMPARE(placementLine({a, b}, deluxe, settings, table),
             QStringLiteral("Moves to Music/Pop/US/Nova/Blue (Deluxe)/"));
    const CachedTrack there =
        track("Music/Pop/US/Nova/Blue (Deluxe)/" + trackFileName("B", "2", QString(), "x.mp3"),
              "mp3", "music", tags("B", "Nova", "Blue", "2"));
    QCOMPARE(placementLine({a, there}, deluxe, settings, table),
             QStringLiteral("1 tracks move, 1 stay where they are"));
    TagChanges none;
    QCOMPARE(placementLine({a}, none, settings, table), QString());
    QCOMPARE(
        placementLine({track("Podcasts/Show/e.mp3", "mp3", "podcasts", tags("E", "H", "S", "1"))},
                      artist, settings, table),
        QString());
    QCOMPARE(placementLine({inbox}, none, settings, table),
             QStringLiteral("Stays in To Add: Nobody is not in the artist table."));
    const CachedTrack placed =
        track("To Add/Pop/US/x.mp3", "mp3", "inbox", tags("X", "Nobody", "Alone", "1"));
    QCOMPARE(placementLine({placed}, none, settings, table),
             QStringLiteral("Will be sorted to Music/Pop/US/Nobody/Alone/"));
}

void TestTagEditor::newCategoryAndSave()
{
    const QString musicPath = QStringLiteral("Music/Pop/US/Nova/Blue/old.mp3");
    copyFixture("Grouping/one.mp3", musicPath);
    copyFixture("Numbers/numbers.mp3", "To Add/Pop/US/in.mp3");
    openLibrary();
    QString failure;
    const CachedTrack music = read(musicPath, "music");
    const CachedTrack inbox = read("To Add/Pop/US/in.mp3", "inbox");

    TagEditor editor(m_controller.get(), m_thumbs.get(), {music, inbox});
    editor.setFailureReporter([&failure](const QString &text) { failure = text; });
    editor.edit(TagEditor::Artist)->setText(QStringLiteral("Zed"));
    editor.edit(TagEditor::Album)->setText(QStringLiteral("Night"));
    editor.newCategoryEdit()->setText(QStringLiteral("Late;"));
    QVERIFY(editor.saveButton()->isEnabled() || !editor.newCategoryMessage()->isHidden());
    editor.newCategoryEdit()->setText(QStringLiteral("Late"));
    QVERIFY(editor.addNewCategory());
    QCOMPARE(editor.categoryBox("Late")->checkState(), Qt::Checked);
    QVERIFY(editor.saveButton()->isEnabled());

    editor.save();
    QVERIFY(!editor.isVisible());
    const QString moved = abs(QStringLiteral("Music/Pop/US/Zed/Night/") +
                              trackFileName(music.info.title, music.info.track, music.info.disc,
                                            QStringLiteral("old.mp3")));
    const CachedTrack inboxTrack = read("To Add/Pop/US/in.mp3", "inbox");
    const QString sorted = abs(QStringLiteral("Music/Pop/US/Zed/Night/") +
                               trackFileName(inboxTrack.info.title, inboxTrack.info.track,
                                             inboxTrack.info.disc, QStringLiteral("in.mp3")));
    QTRY_VERIFY2_WITH_TIMEOUT(QFileInfo::exists(moved) && QFileInfo::exists(sorted),
                              qPrintable(failure + moved + sorted), 20000);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
    QVERIFY(LibrarySettings::load(m_root).settings.categories.contains(QStringLiteral("Late")));
    const TrackInfo after = readTrack(moved);
    QCOMPARE(after.artist, QStringLiteral("Zed"));
    QCOMPARE(after.album, QStringLiteral("Night"));
    QVERIFY(after.grouping.contains(QStringLiteral("Late")));
    QVERIFY(!QFileInfo::exists(abs(musicPath)));
}

QTEST_MAIN(TestTagEditor)
#include "tst_tageditor.moc"
