// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "entry.h"
#include "tags.h"

#include <QAtomicInt>
#include <QCache>
#include <QColor>
#include <QHash>
#include <QImage>
#include <QLabel>
#include <QMutex>
#include <QObject>
#include <QPixmap>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <functional>

namespace tacetos {

// The cover art of the tracks (docs/specs/library-screens.md section 6): the picture of a track,
// its thumbnails on disk and in memory, and the threads that make them.
//
// A screen asks for `thumbnail` when its view asks for the decoration of a row: the answer is at
// once, the placeholder until the thumbnail is ready. The work (reading the file, decoding,
// cropping, writing the JPEG) is done in a pool of `kThumbThreads` threads, never in the thread
// of the screens, and `thumbnailReady` is then signalled for that picture only.
class ThumbnailCache : public QObject
{
    Q_OBJECT

public:
    explicit ThumbnailCache(const QString &dataFolder, QObject *parent = nullptr);
    ~ThumbnailCache() override;

    // The folder of the JPEG files.
    QString folder() const { return folder_; }

    // The limit of section 6.2 (a test makes it small).
    void setCacheMax(qint64 bytes) { cacheMax_ = bytes; }
    // At start: empties the folder when it holds more than the limit. True when it was emptied.
    bool trimAtStart();

    // Section 6.2: the name of the file of a thumbnail, from the absolute path of the source, its
    // size in bytes, its modification time in milliseconds and the size in pixels.
    static QString thumbnailName(const QString &absolutePath, qint64 size, qint64 modifiedMs,
                                 int px);
    // The same for a file on disk now (the size and the date are read).
    static QString thumbnailName(const QString &absolutePath, int px);

    // Section 6.1: the picture of a track as it is, null when there is none. `art` is what the
    // cache says of the embedded picture. Safe to call from any thread.
    static QImage sourcePicture(const QString &absolutePath, library::ArtKind art);
    // Section 6.2: scaled to fill a square of `px` and cropped in its middle.
    static QImage cropped(const QImage &image, int px);

    // The colours of the placeholder (section 6.1): `border` for the square, `note` for the sign.
    void setPlaceholderColors(const QColor &border, const QColor &note);
    // The placeholder for a thumbnail of `px` pixels, drawn when asked.
    QPixmap placeholder(int px);

    // The thumbnail of the track whose file is `absolutePath`, for `px` (`kThumbListPx` or
    // `kThumbEditorPx`), in the thread of the screens. When it is not in memory the placeholder is
    // returned, `*ready` is false and the work is queued once.
    QPixmap thumbnail(const QString &absolutePath, library::ArtKind art, int px,
                      bool *ready = nullptr);

    // The rows that left the screen: the queued requests whose file is not in `absolutePaths`
    // are dropped.
    void retainOnly(const QStringList &absolutePaths);

    // For the tests: a function called in the thread that makes a thumbnail, before it starts.
    void setWorkHook(std::function<void()> hook) { hook_ = std::move(hook); }
    // Waits for the queued work and returns.
    void waitForDone();
    int requested() const { return requested_.loadRelaxed(); }
    int made() const { return made_.loadRelaxed(); }
    int dropped() const { return dropped_.loadRelaxed(); }

signals:
    void thumbnailReady(const QString &absolutePath, int px);
    void logLine(tacetos::journal::Level level, const QString &text);

private:
    class Task;
    struct Pending
    {
        QString path;
        int px = 0;
    };

    void finished(const QString &name, const QString &path, int px, const QImage &image,
                  bool wasDropped);
    bool isWanted(const QString &name);

    QString folder_;
    qint64 cacheMax_;
    QThreadPool pool_;
    QCache<QString, QPixmap> memory_;
    QHash<QString, Pending> pending_; // by name, in the thread of the screens
    QMutex wantedMutex_;
    QSet<QString> wanted_; // the names still wanted, read by the threads
    QHash<int, QPixmap> placeholders_;
    QColor border_;
    QColor note_;
    std::function<void()> hook_;
    QAtomicInt requested_;
    QAtomicInt made_;
    QAtomicInt dropped_;
};

// The picture of the tag editor (section 7): the thumbnail of one track, 96 px on screen, the
// placeholder until it is ready.
class CoverView : public QLabel
{
    Q_OBJECT

public:
    explicit CoverView(ThumbnailCache *cache, QWidget *parent = nullptr);

    // Shows the thumbnail of this file, or the placeholder when `absolutePath` is empty.
    void setTrack(const QString &absolutePath, library::ArtKind art);

private:
    void showThumbnail(const QString &absolutePath, int px);

    ThumbnailCache *cache_;
    QString path_;
    library::ArtKind art_ = library::ArtKind::None;
};

} // namespace tacetos
