// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "library/thumbnails.h"

#include "libraryconstants.h"
#include "style/palette.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QImageWriter>
#include <QPainter>
#include <QPointer>
#include <QRunnable>
#include <QSaveFile>
#include <QThread>

namespace tacetos {

using namespace library;

namespace {

QString ltr(const char *text)
{
    return QCoreApplication::translate("library", text);
}

// The thumbnails are made for a scale of 2: the pixmap says so, so the list shows 32 px.
constexpr qreal kThumbScale = 2.0;
constexpr int kJpegQuality = 85;

QImage decode(QIODevice *device)
{
    QImageReader reader(device);
    reader.setDecideFormatFromContent(true);
    return reader.read();
}

// Section 6.1, point 2: the first file of the folder that has one of the names, then one of the
// extensions, letter case ignored.
QString folderPicture(const QString &absolutePath)
{
    const QDir dir(QFileInfo(absolutePath).absolutePath());
    const QStringList files = dir.entryList(QDir::Files | QDir::Readable);
    for (const QLatin1String name : kFolderPictureNames) {
        for (const QLatin1String extension : kFolderPictureExtensions) {
            const QString wanted = name + QLatin1Char('.') + extension;
            for (const QString &file : files) {
                if (file.compare(wanted, Qt::CaseInsensitive) == 0)
                    return dir.filePath(file);
            }
        }
    }
    return QString();
}

bool darkApp()
{
    return QGuiApplication::palette().color(QPalette::Window).lightness() < 128;
}

} // namespace

// One thumbnail to make. It runs in a thread of the pool and hands its image back to the
// thread of the screens.
class ThumbnailCache::Task : public QRunnable
{
public:
    Task(ThumbnailCache *cache, const QString &name, const QString &path, ArtKind art, int px)
        : cache_(cache), name_(name), path_(path), art_(art), px_(px)
    {
        setAutoDelete(true);
    }

    void run() override
    {
        if (cache_->hook_)
            cache_->hook_();
        QImage image;
        bool wasDropped = false;
        if (!cache_->isWanted(name_)) {
            wasDropped = true;
            cache_->dropped_.fetchAndAddRelaxed(1);
        } else {
            image = make();
            cache_->made_.fetchAndAddRelaxed(1);
        }
        // Queued: the pixmap is made in the thread of the screens.
        ThumbnailCache *cache = cache_;
        const QString name = name_;
        const QString path = path_;
        const int px = px_;
        QMetaObject::invokeMethod(
            cache,
            [cache, name, path, px, image, wasDropped] {
                cache->finished(name, path, px, image, wasDropped);
            },
            Qt::QueuedConnection);
    }

private:
    QImage make()
    {
        const QString file = QDir(cache_->folder_).filePath(name_ + QLatin1String(".jpg"));
        QImage image(file);
        if (!image.isNull())
            return image;
        const QImage source = sourcePicture(path_, art_);
        if (source.isNull())
            return QImage();
        image = cropped(source, px_);
        QDir().mkpath(cache_->folder_);
        QSaveFile save(file);
        if (save.open(QIODevice::WriteOnly)) {
            QImageWriter writer(&save, "jpeg");
            writer.setQuality(kJpegQuality);
            if (writer.write(image))
                save.commit();
            else
                save.cancelWriting();
        }
        return image;
    }

    ThumbnailCache *cache_;
    QString name_;
    QString path_;
    ArtKind art_;
    int px_;
};

ThumbnailCache::ThumbnailCache(const QString &dataFolder, QObject *parent)
    : QObject(parent), folder_(QDir(dataFolder).filePath(kThumbnailsFolder)),
      cacheMax_(kThumbCacheMax), memory_(kThumbMemoryItems)
{
    pool_.setMaxThreadCount(kThumbThreads);
    const Palette palette = darkApp() ? Palette::dark() : Palette::light();
    border_ = palette.border;
    note_ = palette.textSecondary;
}

ThumbnailCache::~ThumbnailCache()
{
    {
        const QMutexLocker locker(&wantedMutex_);
        wanted_.clear();
    }
    pool_.clear();
    pool_.waitForDone();
}

bool ThumbnailCache::trimAtStart()
{
    const QDir dir(folder_);
    const QFileInfoList files = dir.entryInfoList(QDir::Files);
    qint64 total = 0;
    for (const QFileInfo &info : files)
        total += info.size();
    if (total <= cacheMax_)
        return false;
    for (const QFileInfo &info : files)
        QFile::remove(info.absoluteFilePath());
    emit logLine(journal::Level::Info,
                 QStringLiteral("Thumbnail folder emptied (%1 files, %2 bytes)")
                     .arg(files.size())
                     .arg(total));
    return true;
}

QString ThumbnailCache::thumbnailName(const QString &absolutePath, qint64 size, qint64 modifiedMs,
                                      int px)
{
    const QString key = absolutePath + QLatin1Char('\t') + QString::number(size) +
                        QLatin1Char('\t') + QString::number(modifiedMs) + QLatin1Char('\t') +
                        QString::number(px);
    return QString::fromLatin1(
        QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex());
}

QString ThumbnailCache::thumbnailName(const QString &absolutePath, int px)
{
    const QFileInfo info(absolutePath);
    return thumbnailName(absolutePath, info.size(), info.lastModified().toMSecsSinceEpoch(), px);
}

QImage ThumbnailCache::sourcePicture(const QString &absolutePath, ArtKind art)
{
    // 1. The embedded art, when the cache says there is one.
    if (art == ArtKind::Jpeg || art == ArtKind::Png) {
        const EmbeddedArt embedded = readEmbeddedArt(absolutePath);
        if (embedded.kind != ArtKind::None && embedded.bytes.size() <= kArtMaxBytes) {
            const QImage image = QImage::fromData(embedded.bytes);
            if (!image.isNull())
                return image;
        }
    }
    // 2. A picture in the folder.
    const QString file = folderPicture(absolutePath);
    if (!file.isEmpty()) {
        QFile device(file);
        if (device.size() <= kArtMaxBytes && device.open(QIODevice::ReadOnly))
            return decode(&device);
    }
    // 3. None.
    return QImage();
}

QImage ThumbnailCache::cropped(const QImage &image, int px)
{
    if (image.isNull())
        return QImage();
    const QImage scaled =
        image.scaled(px, px, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    const QImage square =
        scaled.copy((scaled.width() - px) / 2, (scaled.height() - px) / 2, px, px);
    // A JPEG has no transparency: what is clear shows on white.
    QImage result(px, px, QImage::Format_RGB32);
    result.fill(Qt::white);
    QPainter painter(&result);
    painter.drawImage(0, 0, square);
    return result;
}

void ThumbnailCache::setPlaceholderColors(const QColor &border, const QColor &note)
{
    border_ = border;
    note_ = note;
    placeholders_.clear();
}

QPixmap ThumbnailCache::placeholder(int px)
{
    const auto found = placeholders_.constFind(px);
    if (found != placeholders_.constEnd())
        return found.value();
    QPixmap pixmap(px, px);
    pixmap.fill(border_);
    {
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::TextAntialiasing);
        painter.setPen(note_);
        QFont font = painter.font();
        font.setPixelSize(px / 2);
        painter.setFont(font);
        painter.drawText(QRect(0, 0, px, px), Qt::AlignCenter, QString(QChar(0x266A)));
    }
    pixmap.setDevicePixelRatio(kThumbScale);
    placeholders_.insert(px, pixmap);
    return pixmap;
}

QPixmap ThumbnailCache::thumbnail(const QString &absolutePath, ArtKind art, int px, bool *ready)
{
    if (ready)
        *ready = false;
    const QString name = thumbnailName(absolutePath, px);
    if (const QPixmap *cached = memory_.object(name)) {
        if (ready)
            *ready = !cached->isNull();
        return cached->isNull() ? placeholder(px) : *cached;
    }
    if (!pending_.contains(name)) {
        pending_.insert(name, Pending{absolutePath, px});
        {
            const QMutexLocker locker(&wantedMutex_);
            wanted_.insert(name);
        }
        requested_.fetchAndAddRelaxed(1);
        pool_.start(new Task(this, name, absolutePath, art, px));
    }
    return placeholder(px);
}

void ThumbnailCache::retainOnly(const QStringList &absolutePaths)
{
    const QSet<QString> keep(absolutePaths.begin(), absolutePaths.end());
    const QMutexLocker locker(&wantedMutex_);
    for (auto it = pending_.cbegin(); it != pending_.cend(); ++it) {
        if (!keep.contains(it.value().path))
            wanted_.remove(it.key());
    }
}

bool ThumbnailCache::isWanted(const QString &name)
{
    const QMutexLocker locker(&wantedMutex_);
    return wanted_.contains(name);
}

void ThumbnailCache::finished(const QString &name, const QString &path, int px, const QImage &image,
                              bool wasDropped)
{
    pending_.remove(name);
    {
        const QMutexLocker locker(&wantedMutex_);
        wanted_.remove(name);
    }
    if (wasDropped)
        return;
    if (image.isNull()) {
        // No picture: remembered, so the view does not ask again at each paint.
        memory_.insert(name, new QPixmap());
        return;
    }
    auto *pixmap = new QPixmap(QPixmap::fromImage(image));
    pixmap->setDevicePixelRatio(kThumbScale);
    memory_.insert(name, pixmap);
    emit thumbnailReady(path, px);
}

void ThumbnailCache::waitForDone()
{
    pool_.waitForDone();
    QCoreApplication::sendPostedEvents(this);
}

CoverView::CoverView(ThumbnailCache *cache, QWidget *parent) : QLabel(parent), cache_(cache)
{
    setObjectName(QStringLiteral("coverView"));
    setFixedSize(kThumbEditorPx / 2, kThumbEditorPx / 2);
    setAccessibleName(ltr("Cover art"));
    setPixmap(cache_->placeholder(kThumbEditorPx));
    connect(cache_, &ThumbnailCache::thumbnailReady, this, [this](const QString &path, int px) {
        if (px == kThumbEditorPx && path == path_)
            showThumbnail(path_, px);
    });
}

void CoverView::setTrack(const QString &absolutePath, ArtKind art)
{
    path_ = absolutePath;
    art_ = art;
    if (path_.isEmpty())
        setPixmap(cache_->placeholder(kThumbEditorPx));
    else
        showThumbnail(path_, kThumbEditorPx);
}

void CoverView::showThumbnail(const QString &absolutePath, int px)
{
    setPixmap(cache_->thumbnail(absolutePath, art_, px));
}

} // namespace tacetos
