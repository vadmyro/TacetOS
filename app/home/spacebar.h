// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

#pragma once

#include "spaceusage.h"

#include <QList>
#include <QObject>
#include <QStringList>
#include <QWidget>
#include <atomic>
#include <memory>

namespace tacetos {

// The space bar of the card (docs/specs/home-screen.md section 4.3): 6 px high, four parts
// (Music, Photos, Other, then the free part, which is the track), or two (used and free) while
// the volume is being walked. The colours come from the palette of the widget: Highlight,
// Link, LinkVisited and Mid.
class SpaceBar : public QWidget
{
    Q_OBJECT

public:
    explicit SpaceBar(QWidget *parent = nullptr);

    // Four parts.
    void setUsage(const device::SpaceUsage &usage);
    // Two parts: used and free.
    void setSimple(qint64 used, qint64 total);

    // The size of each coloured part in bytes (without the free one), and the capacity.
    QList<qint64> parts() const { return parts_; }
    qint64 total() const { return total_; }
    // The parts of the bar, free one included: 2 while the walk runs, then 4.
    int partCount() const { return parts_.size() + 1; }
    int usedPermille() const;

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QList<qint64> parts_;
    qint64 total_ = 0;
};

// Walks a volume in the background (a thread of the global pool) and says the result on the
// thread of its owner. A new start, cancel() or the end of the object throws away a walk in
// progress.
class SpaceMeter : public QObject
{
    Q_OBJECT

public:
    explicit SpaceMeter(QObject *parent = nullptr);
    ~SpaceMeter() override;

    void start(const QString &mountPoint, qint64 total, qint64 free,
               const QStringList &firmwareFolders);
    void cancel();
    bool running() const { return running_; }
    // How many walks were started: a test waits for a given number.
    int started() const { return started_; }

signals:
    void finished(const tacetos::device::SpaceUsage &usage);

private:
    std::shared_ptr<std::atomic_bool> cancel_;
    std::atomic_int active_{0};
    int generation_ = 0;
    int started_ = 0;
    bool running_ = false;
};

} // namespace tacetos
