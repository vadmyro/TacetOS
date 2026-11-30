// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "cache.h"
#include "library/thumbnails.h"
#include "library/trackmodel.h"
#include "libraryconstants.h"
#include "walk.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHeaderView>
#include <QImage>
#include <QMutex>
#include <QPainter>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTableView>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <attachedpictureframe.h>
#include <id3v2tag.h>
#include <mpegfile.h>
#include <tbytevector.h>

using namespace tacetos;
using namespace tacetos::library;

namespace {

QByteArray pictureBytes(const QColor &color, const char *format, int w = 40, int h = 40)
{
    QImage image(w, h, QImage::Format_RGB32);
    image.fill(color);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, format);
    return bytes;
}

bool writeFile(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(bytes);
    return true;
}

bool near(const QColor &a, const QColor &b)
{
    return qAbs(a.red() - b.red()) < 24 && qAbs(a.green() - b.green()) < 24 &&
           qAbs(a.blue() - b.blue()) < 24;
}

// A file that TagLib reads as an MP3 and that has an embedded picture.
bool writeMp3WithPicture(const QString &path, const QByteArray &picture)
{
    if (!writeFile(path, QByteArray(64, '\0')))
        return false;
    const QByteArray native = QFile::encodeName(path);
    TagLib::MPEG::File file(native.constData());
    if (!file.isValid())
        return false;
    auto *frame = new TagLib::ID3v2::AttachedPictureFrame;
    frame->setType(TagLib::ID3v2::AttachedPictureFrame::FrontCover);
    frame->setPicture(TagLib::ByteVector(picture.constData(), picture.size()));
    file.ID3v2Tag(true)->addFrame(frame);
    return file.save();
}

} // namespace

class TestThumbnails : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void nameChangesWithTheFile();
    void embeddedThenFolderPictures();
    void folderNamesAndExtensionsInOrder();
    void unusablePictures();
    void squareCropInTheMiddle();
    void placeholderWithoutPicture();
    void jpegOnDiskAndReuse();
    void limitEmptiesTheFolder();
    void nothingIsMadeInTheScreenThread();
    void rowsThatLeftAreDropped();
    void listAsksForVisibleRowsOnly();
    void editorPicture();

private:
    QString track(const QString &name = QStringLiteral("song.mp3"))
    {
        const QString path = QDir(album_.path()).filePath(name);
        writeFile(path, "0123456789");
        return path;
    }

    QTemporaryDir data_;
    QTemporaryDir album_;
};

void TestThumbnails::init()
{
    QVERIFY(data_.isValid());
    QVERIFY(album_.isValid());
    QDir(data_.path()).removeRecursively();
    QDir(album_.path()).removeRecursively();
    QDir().mkpath(data_.path());
    QDir().mkpath(album_.path());
}

void TestThumbnails::nameChangesWithTheFile()
{
    const QString path = track();
    const QString name = ThumbnailCache::thumbnailName(path, 10, 1000, 64);
    QCOMPARE(name.size(), 40); // the hex of a SHA-1
    QCOMPARE(ThumbnailCache::thumbnailName(path, 10, 1000, 64), name);
    QVERIFY(ThumbnailCache::thumbnailName(path + QLatin1Char('x'), 10, 1000, 64) != name);
    QVERIFY(ThumbnailCache::thumbnailName(path, 11, 1000, 64) != name);
    QVERIFY(ThumbnailCache::thumbnailName(path, 10, 1001, 64) != name);
    QVERIFY(ThumbnailCache::thumbnailName(path, 10, 1000, 192) != name);

    // On the real file: another size or another date gives another name.
    const QString before = ThumbnailCache::thumbnailName(path, 64);
    QCOMPARE(ThumbnailCache::thumbnailName(path, 64), before);
    QFile file(path);
    QVERIFY(file.open(QIODevice::Append));
    file.write("more");
    file.close();
    QVERIFY(ThumbnailCache::thumbnailName(path, 64) != before);
}

void TestThumbnails::embeddedThenFolderPictures()
{
    const QString mp3 = QDir(album_.path()).filePath(QStringLiteral("with.mp3"));
    if (!writeMp3WithPicture(mp3, pictureBytes(Qt::red, "JPG")))
        QSKIP("TagLib cannot write a picture on this system");
    QVERIFY(writeFile(QDir(album_.path()).filePath(QStringLiteral("cover.png")),
                      pictureBytes(Qt::blue, "PNG")));
    // The cache says there is an embedded picture: it wins over the folder.
    const QImage embedded = ThumbnailCache::sourcePicture(mp3, ArtKind::Jpeg);
    QVERIFY(!embedded.isNull());
    QVERIFY(near(embedded.pixelColor(5, 5), Qt::red));
    // The cache says there is none: the folder.
    const QImage folder = ThumbnailCache::sourcePicture(mp3, ArtKind::None);
    QVERIFY(!folder.isNull());
    QVERIFY(near(folder.pixelColor(5, 5), Qt::blue));
}

void TestThumbnails::folderNamesAndExtensionsInOrder()
{
    const QString song = track();
    const QDir dir(album_.path());
    const auto colorOfPicture = [&] {
        const QImage image = ThumbnailCache::sourcePicture(song, ArtKind::None);
        return image.isNull() ? QColor() : image.pixelColor(5, 5);
    };
    QVERIFY(!colorOfPicture().isValid());

    QVERIFY(writeFile(dir.filePath(QStringLiteral("AlbumArt.png")), pictureBytes(Qt::cyan, "PNG")));
    QVERIFY(near(colorOfPicture(), Qt::cyan));
    QVERIFY(writeFile(dir.filePath(QStringLiteral("front.jpeg")), pictureBytes(Qt::yellow, "JPG")));
    QVERIFY(near(colorOfPicture(), Qt::yellow));
    QVERIFY(writeFile(dir.filePath(QStringLiteral("Folder.PNG")), pictureBytes(Qt::green, "PNG")));
    QVERIFY(near(colorOfPicture(), Qt::green));
    // For one name, jpg comes before jpeg before png, whatever the letter case.
    QVERIFY(writeFile(dir.filePath(QStringLiteral("cover.png")), pictureBytes(Qt::blue, "PNG")));
    QVERIFY(near(colorOfPicture(), Qt::blue));
    QVERIFY(
        writeFile(dir.filePath(QStringLiteral("COVER.JPEG")), pictureBytes(Qt::magenta, "JPG")));
    QVERIFY(near(colorOfPicture(), Qt::magenta));
    QVERIFY(writeFile(dir.filePath(QStringLiteral("Cover.Jpg")), pictureBytes(Qt::red, "JPG")));
    QVERIFY(near(colorOfPicture(), Qt::red));
    // A name that is not one of the four is not a cover.
    QVERIFY(QFile::remove(dir.filePath(QStringLiteral("Cover.Jpg"))));
    QVERIFY(QFile::remove(dir.filePath(QStringLiteral("COVER.JPEG"))));
    QVERIFY(QFile::remove(dir.filePath(QStringLiteral("cover.png"))));
    QVERIFY(QFile::remove(dir.filePath(QStringLiteral("Folder.PNG"))));
    QVERIFY(QFile::remove(dir.filePath(QStringLiteral("front.jpeg"))));
    QVERIFY(QFile::remove(dir.filePath(QStringLiteral("AlbumArt.png"))));
    QVERIFY(writeFile(dir.filePath(QStringLiteral("back.jpg")), pictureBytes(Qt::red, "JPG")));
    QVERIFY(!colorOfPicture().isValid());
}

void TestThumbnails::unusablePictures()
{
    const QString song = track();
    const QDir dir(album_.path());
    // Does not decode.
    QVERIFY(writeFile(dir.filePath(QStringLiteral("cover.jpg")), "this is not a picture"));
    QVERIFY(ThumbnailCache::sourcePicture(song, ArtKind::None).isNull());
    // Over the limit.
    QFile big(dir.filePath(QStringLiteral("cover.jpg")));
    QVERIFY(big.open(QIODevice::WriteOnly));
    big.write(pictureBytes(Qt::red, "JPG"));
    QVERIFY(big.resize(kArtMaxBytes + 1));
    big.close();
    QVERIFY(ThumbnailCache::sourcePicture(song, ArtKind::None).isNull());
    // An embedded picture that the cache does not know is not read.
    QVERIFY(ThumbnailCache::sourcePicture(song, ArtKind::Jpeg).isNull());
}

void TestThumbnails::squareCropInTheMiddle()
{
    QImage wide(200, 100, QImage::Format_RGB32);
    wide.fill(Qt::red);
    {
        QPainter painter(&wide);
        painter.fillRect(100, 0, 100, 100, Qt::blue);
    }
    const QImage square = ThumbnailCache::cropped(wide, kThumbListPx);
    QCOMPARE(square.size(), QSize(kThumbListPx, kThumbListPx));
    QVERIFY(near(square.pixelColor(6, 32), Qt::red));
    QVERIFY(near(square.pixelColor(kThumbListPx - 6, 32), Qt::blue));

    QImage tall(100, 300, QImage::Format_RGB32);
    tall.fill(Qt::green);
    {
        QPainter painter(&tall);
        painter.fillRect(0, 0, 100, 100, Qt::red);
        painter.fillRect(0, 200, 100, 100, Qt::red);
    }
    const QImage middle = ThumbnailCache::cropped(tall, kThumbEditorPx);
    QCOMPARE(middle.size(), QSize(kThumbEditorPx, kThumbEditorPx));
    QVERIFY(near(middle.pixelColor(96, 96), Qt::green));
    QVERIFY(near(middle.pixelColor(96, 4), Qt::green));
    QVERIFY(near(middle.pixelColor(96, kThumbEditorPx - 4), Qt::green));
}

void TestThumbnails::placeholderWithoutPicture()
{
    ThumbnailCache cache(data_.path());
    cache.setPlaceholderColors(Qt::darkGray, Qt::white);
    const QString song = track();
    QSignalSpy ready(&cache, &ThumbnailCache::thumbnailReady);
    bool isReady = true;
    const QPixmap first = cache.thumbnail(song, ArtKind::None, kThumbListPx, &isReady);
    QVERIFY(!isReady);
    QCOMPARE(first.size(), QSize(kThumbListPx, kThumbListPx));
    QCOMPARE(first.toImage().pixelColor(1, 1), QColor(Qt::darkGray));
    QCOMPARE(first.toImage().size(), cache.placeholder(kThumbListPx).toImage().size());
    // The sign is drawn in the middle.
    bool sign = false;
    const QImage image = first.toImage();
    for (int y = 20; y < 44 && !sign; ++y) {
        for (int x = 20; x < 44; ++x)
            sign = sign || image.pixelColor(x, y) != QColor(Qt::darkGray);
    }
    QVERIFY(sign);
    cache.waitForDone();
    QCOMPARE(cache.made(), 1);
    QCOMPARE(ready.count(), 0);
    // Remembered: no new work for the same file.
    cache.thumbnail(song, ArtKind::None, kThumbListPx, &isReady);
    cache.waitForDone();
    QCOMPARE(cache.requested(), 1);
    QVERIFY(!QDir(cache.folder()).exists() ||
            QDir(cache.folder()).entryList(QDir::Files).isEmpty());
}

void TestThumbnails::jpegOnDiskAndReuse()
{
    const QString song = track();
    const QString cover = QDir(album_.path()).filePath(QStringLiteral("cover.png"));
    QVERIFY(writeFile(cover, pictureBytes(Qt::red, "PNG", 300, 200)));
    {
        ThumbnailCache cache(data_.path());
        QSignalSpy ready(&cache, &ThumbnailCache::thumbnailReady);
        bool isReady = true;
        cache.thumbnail(song, ArtKind::None, kThumbListPx, &isReady);
        QVERIFY(!isReady);
        QTRY_COMPARE(ready.count(), 1);
        QCOMPARE(ready.first().at(0).toString(), song);
        QCOMPARE(ready.first().at(1).toInt(), kThumbListPx);
        const QPixmap pixmap = cache.thumbnail(song, ArtKind::None, kThumbListPx, &isReady);
        QVERIFY(isReady);
        QCOMPARE(pixmap.size(), QSize(kThumbListPx, kThumbListPx));
        QCOMPARE(pixmap.devicePixelRatio(), 2.0);
        QVERIFY(near(pixmap.toImage().pixelColor(30, 30), Qt::red));

        const QString file = QDir(cache.folder())
                                 .filePath(ThumbnailCache::thumbnailName(song, kThumbListPx) +
                                           QLatin1String(".jpg"));
        QVERIFY(QFile::exists(file));
        QImage onDisk(file);
        QCOMPARE(onDisk.size(), QSize(kThumbListPx, kThumbListPx));
        QCOMPARE(QDir(cache.folder()).entryList(QDir::Files).size(), 1);
    }
    // Another run: the picture is gone but the thumbnail is still found by its name.
    QVERIFY(QFile::remove(cover));
    ThumbnailCache again(data_.path());
    QSignalSpy ready(&again, &ThumbnailCache::thumbnailReady);
    again.thumbnail(song, ArtKind::None, kThumbListPx);
    QTRY_COMPARE(ready.count(), 1);
    QVERIFY(near(again.thumbnail(song, ArtKind::None, kThumbListPx).toImage().pixelColor(30, 30),
                 Qt::red));
    // A changed file is another name: the old thumbnail is not used.
    QFile file(song);
    QVERIFY(file.open(QIODevice::Append));
    file.write("changed");
    file.close();
    bool isReady = true;
    again.thumbnail(song, ArtKind::None, kThumbListPx, &isReady);
    QVERIFY(!isReady);
    again.waitForDone();
}

void TestThumbnails::limitEmptiesTheFolder()
{
    ThumbnailCache cache(data_.path());
    cache.setCacheMax(1000);
    QVERIFY(!cache.trimAtStart()); // no folder yet
    QVERIFY(
        writeFile(QDir(cache.folder()).filePath(QStringLiteral("a.jpg")), QByteArray(400, 'a')));
    QVERIFY(
        writeFile(QDir(cache.folder()).filePath(QStringLiteral("b.jpg")), QByteArray(400, 'b')));
    QVERIFY(!cache.trimAtStart());
    QCOMPARE(QDir(cache.folder()).entryList(QDir::Files).size(), 2);
    QVERIFY(
        writeFile(QDir(cache.folder()).filePath(QStringLiteral("c.jpg")), QByteArray(400, 'c')));
    QSignalSpy log(&cache, &ThumbnailCache::logLine);
    QVERIFY(cache.trimAtStart());
    QVERIFY(QDir(cache.folder()).entryList(QDir::Files).isEmpty());
    QCOMPARE(log.count(), 1);
    QVERIFY(!log.first().at(1).toString().contains(QStringLiteral(".jpg")));
}

void TestThumbnails::nothingIsMadeInTheScreenThread()
{
    QVERIFY(writeFile(QDir(album_.path()).filePath(QStringLiteral("cover.jpg")),
                      pictureBytes(Qt::red, "JPG")));
    ThumbnailCache cache(data_.path());
    QMutex mutex;
    QList<QThread *> threads;
    cache.setWorkHook([&] {
        const QMutexLocker locker(&mutex);
        threads.append(QThread::currentThread());
    });
    QSignalSpy ready(&cache, &ThumbnailCache::thumbnailReady);
    for (int i = 0; i < 6; ++i)
        cache.thumbnail(track(QStringLiteral("t%1.mp3").arg(i)), ArtKind::None, kThumbListPx);
    QTRY_COMPARE(ready.count(), 6);
    QCOMPARE(threads.size(), 6);
    QSet<QThread *> distinct;
    for (QThread *thread : threads) {
        QVERIFY(thread != QThread::currentThread());
        distinct.insert(thread);
    }
    QVERIFY(distinct.size() <= kThumbThreads);
}

void TestThumbnails::rowsThatLeftAreDropped()
{
    QVERIFY(writeFile(QDir(album_.path()).filePath(QStringLiteral("cover.jpg")),
                      pictureBytes(Qt::red, "JPG")));
    ThumbnailCache cache(data_.path());
    QSemaphore gate;
    cache.setWorkHook([&] { gate.acquire(); });
    QStringList songs;
    for (int i = 0; i < 6; ++i) {
        songs.append(track(QStringLiteral("t%1.mp3").arg(i)));
        cache.thumbnail(songs.last(), ArtKind::None, kThumbListPx);
    }
    QCOMPARE(cache.requested(), 6);
    // Two rows stay on screen, the others left before their turn.
    cache.retainOnly({songs.at(0), songs.at(1)});
    gate.release(6);
    cache.waitForDone();
    QCOMPARE(cache.made(), 2);
    QCOMPARE(cache.dropped(), 4);
    // A dropped row can be asked again.
    cache.setWorkHook({});
    QSignalSpy ready(&cache, &ThumbnailCache::thumbnailReady);
    cache.thumbnail(songs.at(5), ArtKind::None, kThumbListPx);
    QTRY_COMPARE(ready.count(), 1);
}

void TestThumbnails::listAsksForVisibleRowsOnly()
{
    QVERIFY(
        writeFile(QDir(album_.path()).filePath(QStringLiteral("Music/Pop/US/Nova/Blue/cover.jpg")),
                  pictureBytes(Qt::red, "JPG")));
    const QString cacheFile = QDir(data_.path()).filePath(kCacheFile);
    const int count = 120;
    {
        LibraryCache writer;
        QVERIFY(writer.openWriter(cacheFile, album_.path()));
        for (int i = 0; i < count; ++i) {
            WalkedFile file;
            file.path =
                QStringLiteral("Music/Pop/US/Nova/Blue/%1.mp3").arg(i, 3, 10, QLatin1Char('0'));
            file.area = Area::Music;
            file.format = QStringLiteral("mp3");
            TrackInfo info;
            info.status = ReadStatus::Ok;
            info.title = QStringLiteral("Song %1").arg(i);
            QVERIFY(writer.refreshTrack(file, info));
            QVERIFY(writeFile(QDir(album_.path()).filePath(file.path), "0123456789"));
        }
    }
    ThumbnailCache cache(data_.path());
    TrackModel model;
    model.setCacheFile(cacheFile);
    model.setThumbnails(&cache, album_.path());
    QVERIFY(model.reload());
    QCOMPARE(model.rowCount(), count);
    QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);

    QTableView view;
    view.setModel(&model);
    view.verticalHeader()->setDefaultSectionSize(40);
    view.resize(400, 200);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QTRY_VERIFY(cache.requested() > 0);
    QTRY_VERIFY(changed.count() > 0);
    // Some rows are on screen, nowhere near all of them.
    QVERIFY(cache.requested() < 20);
    cache.waitForDone();
    for (const QList<QVariant> &arguments : changed) {
        const QModelIndex first = arguments.at(0).value<QModelIndex>();
        const QModelIndex last = arguments.at(1).value<QModelIndex>();
        QCOMPARE(first, last);
        QCOMPARE(first.column(), int(TrackColumn::Art));
        QCOMPARE(arguments.at(2).value<QList<int>>(), QList<int>{Qt::DecorationRole});
    }
    // The picture is there for a row that was shown, with the size of the list.
    const QVariant decoration = model.index(0, int(TrackColumn::Art)).data(Qt::DecorationRole);
    QCOMPARE(decoration.value<QPixmap>().size(), QSize(kThumbListPx, kThumbListPx));
    // The other columns have no picture.
    QVERIFY(!model.index(0, int(TrackColumn::Title)).data(Qt::DecorationRole).isValid());
    QCOMPARE(model.index(0, int(TrackColumn::Art)).data(Qt::DisplayRole).toString(), QString());
}

void TestThumbnails::editorPicture()
{
    const QString song = track();
    QVERIFY(writeFile(QDir(album_.path()).filePath(QStringLiteral("front.png")),
                      pictureBytes(Qt::red, "PNG", 400, 400)));
    ThumbnailCache cache(data_.path());
    CoverView view(&cache);
    QCOMPARE(view.size(), QSize(96, 96));
    const QImage placeholder = view.pixmap().toImage();
    view.setTrack(song, ArtKind::None);
    QTRY_VERIFY(view.pixmap().toImage() != placeholder);
    QVERIFY(near(view.pixmap().toImage().pixelColor(90, 90), Qt::red));
    // The file of the editor is the big one.
    const QString name =
        ThumbnailCache::thumbnailName(song, kThumbEditorPx) + QLatin1String(".jpg");
    QCOMPARE(QImage(QDir(cache.folder()).filePath(name)).size(),
             QSize(kThumbEditorPx, kThumbEditorPx));
    view.setTrack(QString(), ArtKind::None);
    QCOMPARE(view.pixmap().toImage(), placeholder);
}

QTEST_MAIN(TestThumbnails)
#include "tst_thumbnails.moc"
