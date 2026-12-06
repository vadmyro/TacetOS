// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#include "home/spacebar.h"

#include <QPainter>
#include <QPainterPath>
#include <QThread>
#include <QThreadPool>
#include <algorithm>

namespace tacetos {

namespace {
constexpr int kBarHeight = 6;
}

SpaceBar::SpaceBar(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("spaceBar"));
    setFixedHeight(kBarHeight);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void SpaceBar::setUsage(const device::SpaceUsage &usage)
{
    parts_ = {usage.music, usage.photos, usage.other};
    total_ = usage.total;
    update();
}

void SpaceBar::setSimple(qint64 used, qint64 total)
{
    parts_ = {used};
    total_ = total;
    update();
}

int SpaceBar::usedPermille() const
{
    qint64 used = 0;
    for (qint64 part : parts_)
        used += part;
    return total_ > 0 ? static_cast<int>(used * 1000 / total_) : 0;
}

QSize SpaceBar::sizeHint() const
{
    return QSize(200, kBarHeight);
}

void SpaceBar::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF bar(rect());
    QPainterPath shape;
    shape.addRoundedRect(bar, 3, 3);
    painter.setClipPath(shape);
    // The free part is the track.
    painter.fillRect(bar, palette().color(QPalette::Mid));
    if (total_ <= 0)
        return;
    const QColor colours[] = {palette().color(QPalette::Highlight), palette().color(QPalette::Link),
                              palette().color(QPalette::LinkVisited)};
    // A part is drawn from the left edge of its share; the gap of 1 px is the card colour.
    qint64 before = 0;
    for (qsizetype i = 0; i < parts_.size(); ++i) {
        if (parts_.at(i) <= 0)
            continue;
        const qreal left = bar.width() * before / total_;
        const qreal right = bar.width() * (before + parts_.at(i)) / total_;
        painter.fillRect(QRectF(left, 0, right - left, bar.height()),
                         colours[std::min<qsizetype>(i, 2)]);
        painter.fillRect(QRectF(right - 1, 0, 1, bar.height()), palette().color(QPalette::Base));
        before += parts_.at(i);
    }
}

SpaceMeter::SpaceMeter(QObject *parent)
    : QObject(parent), cancel_(std::make_shared<std::atomic_bool>(false))
{
}

SpaceMeter::~SpaceMeter()
{
    cancel_->store(true);
    // A walk of the pool may be posting its result: wait for it to be done with this object.
    while (active_.load() > 0)
        QThread::msleep(1);
}

void SpaceMeter::cancel()
{
    cancel_->store(true);
    ++generation_;
    running_ = false;
}

void SpaceMeter::start(const QString &mountPoint, qint64 total, qint64 free,
                       const QStringList &firmwareFolders)
{
    cancel();
    ++started_;
    cancel_ = std::make_shared<std::atomic_bool>(false);
    running_ = true;
    const int generation = generation_;
    const std::shared_ptr<std::atomic_bool> flag = cancel_;
    ++active_;
    QThreadPool::globalInstance()->start(
        [this, flag, generation, mountPoint, total, free, firmwareFolders] {
            const std::optional<device::SpaceUsage> usage =
                device::computeSpace(mountPoint, total, free, firmwareFolders, flag.get());
            if (usage && !flag->load()) {
                const device::SpaceUsage value = *usage;
                QMetaObject::invokeMethod(
                    this,
                    [this, generation, value] {
                        // A result of a walk that was thrown away is dropped.
                        if (generation != generation_)
                            return;
                        running_ = false;
                        emit finished(value);
                    },
                    Qt::QueuedConnection);
            }
            --active_;
        });
}

} // namespace tacetos
