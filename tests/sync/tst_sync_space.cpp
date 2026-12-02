// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 vadmyro

// "Space" of docs/specs/sync.md section 5: needed, peak and margin.

#include "plan.h"
#include "syncconstants.h"

#include <QTest>

using namespace tacetos::sync;

namespace {

constexpr qint64 kCluster = 4096;

PlannedFile planned(qint64 size, qint64 oldSize = 0)
{
    PlannedFile f;
    f.path = QStringLiteral("Music/a.mp3");
    f.size = size;
    f.oldSize = oldSize;
    return f;
}

} // namespace

class TestSyncSpace : public QObject
{
    Q_OBJECT

private slots:
    void sizesAreRoundedUpToClusters()
    {
        SyncPlan plan;
        plan.copies = {planned(1), planned(kCluster), planned(kCluster + 1), planned(0)};
        plan.folders = {QStringLiteral("Music/x")};
        const SpaceCheck check = checkSpace(plan, kSpaceMargin + 10 * kCluster, kCluster);
        QCOMPARE(check.needed, kCluster * (1 + 1 + 2) + kCluster);
        QCOMPARE(check.peak, 0);
        QCOMPARE(check.margin, kSpaceMargin);
    }
    void replaceCountsTheDifferenceAndThePeak()
    {
        SyncPlan plan;
        plan.replaces = {planned(10 * kCluster, 4 * kCluster), planned(kCluster, 3 * kCluster)};
        const SpaceCheck check = checkSpace(plan, 1LL << 40, kCluster);
        QCOMPARE(check.needed, 6 * kCluster - 2 * kCluster);
        QCOMPARE(check.peak, 10 * kCluster);
    }
    void peakTakesTheOldFileWhenItIsLarger()
    {
        SyncPlan plan;
        plan.replaces = {planned(2 * kCluster, 7 * kCluster)};
        const SpaceCheck check = checkSpace(plan, 1LL << 40, kCluster);
        QCOMPARE(check.needed, -5 * kCluster);
        QCOMPARE(check.peak, 7 * kCluster);
    }
    void nothingToWriteAlwaysFits()
    {
        SyncPlan plan;
        plan.same = 12;
        PlannedRemoval removal;
        removal.path = QStringLiteral("Music/old.mp3");
        removal.size = kCluster;
        plan.removals = {removal};
        plan.leftovers = {{QStringLiteral("Music/.a.tacetos-part"), kCluster}};
        const SpaceCheck check = checkSpace(plan, 0, kCluster);
        QVERIFY(check.fits);
        QCOMPARE(check.missing, 0);
        QCOMPARE(check.margin, 0);
    }
    void fitsByOneClusterAndMissesByOne()
    {
        SyncPlan plan;
        plan.copies = {planned(3 * kCluster)};
        const qint64 exact = 3 * kCluster + kSpaceMargin;
        const SpaceCheck fits = checkSpace(plan, exact, kCluster);
        QVERIFY(fits.fits);
        QCOMPARE(fits.missing, 0);
        const SpaceCheck misses = checkSpace(plan, exact - kCluster, kCluster);
        QVERIFY(!misses.fits);
        QCOMPARE(misses.missing, kCluster);
        QVERIFY(checkSpace(plan, exact + kCluster, kCluster).fits);
    }
    void removalsAndLeftoversMakeItFit()
    {
        SyncPlan plan;
        plan.copies = {planned(10 * kCluster)};
        const qint64 free = 4 * kCluster + kSpaceMargin;
        QVERIFY(!checkSpace(plan, free, kCluster).fits);
        PlannedRemoval removal;
        removal.path = QStringLiteral("Music/old.mp3");
        removal.size = 5 * kCluster + 1; // rounds up to 6 clusters
        plan.removals = {removal};
        QVERIFY(checkSpace(plan, free, kCluster).fits);
        plan.removals.clear();
        plan.leftovers = {{QStringLiteral("Music/.a.tacetos-part"), 6 * kCluster}};
        QVERIFY(checkSpace(plan, free, kCluster).fits);
    }
    void defaultClusterWhenUnknown()
    {
        SyncPlan plan;
        plan.copies = {planned(1)};
        QCOMPARE(checkSpace(plan, 1LL << 40, 0).needed, kClusterDefault);
    }
};

QTEST_GUILESS_MAIN(TestSyncSpace)
#include "tst_sync_space.moc"
