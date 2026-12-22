#include <gtest/gtest.h>

#include <QGuiApplication>
#include <QSignalSpy>

#include "MonitorMapper.h"
#include "Settings.h"
#include "TestSupport/IsolatedSettings.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
MonitorEntry monitor(const QString& name, const QString& id) {
    MonitorEntry entry;
    entry.name = name;
    entry.stableId = id;
    entry.logicalRect = QRect(0, 0, 1920, 1080);
    entry.availableRect = entry.logicalRect;
    entry.nativeRect = entry.logicalRect;
    return entry;
}
} // namespace

TEST(MonitorMapperTest, CoalescesBurstOfRefreshesIntoOneChange) {
    MonitorMapper map(nullptr, 20);
    QSignalSpy changed(&map, &MonitorMapper::changed);

    map.refresh();
    map.refresh();
    map.refresh();
    EXPECT_EQ(changed.count(), 0) << "changed() must wait for the coalesce window";

    ASSERT_TRUE(changed.wait(500));
    EXPECT_EQ(changed.count(), 1);
}

TEST(MonitorMapperTest, NotifiesAgainForALaterBurst) {
    MonitorMapper map(nullptr, 10);
    QSignalSpy changed(&map, &MonitorMapper::changed);

    map.refresh();
    ASSERT_TRUE(changed.wait(500));
    map.refresh();
    ASSERT_TRUE(changed.wait(500));

    EXPECT_EQ(changed.count(), 2);
}

TEST(MonitorMapperTest, RebuildsAfterAReadDuringTheCoalescingWindow) {
    QList<MonitorEntry> screens{monitor("First", "first"), monitor("Second", "second")};
    MonitorMapper map([&] { return screens; }, nullptr, 10);
    QSignalSpy changed(&map, &MonitorMapper::changed);
    EXPECT_EQ(map.idAt(0), QStringLiteral("first"));

    map.refresh();
    EXPECT_EQ(map.idAt(0), QStringLiteral("first"));
    screens.swapItemsAt(0, 1);
    ASSERT_TRUE(changed.wait(500));
    EXPECT_EQ(map.idAt(0), QStringLiteral("second"));
    EXPECT_TRUE(map.names().at(0).contains(QStringLiteral("Second")));
}

#ifdef Q_OS_WIN
TEST(MonitorMapperTest, NativeDisplayChangesRefreshTheMonitorList) {
    QList<MonitorEntry> screens{monitor("First", "first")};
    MonitorMapper map([&] { return screens; }, nullptr, 10);
    QSignalSpy changed(&map, &MonitorMapper::changed);
    EXPECT_EQ(map.count(), 1);
    screens.append(monitor("Second", "second"));

    MSG message{};
    message.message = WM_DISPLAYCHANGE;
    EXPECT_FALSE(map.nativeEventFilter("windows_generic_MSG", &message, nullptr));
    ASSERT_TRUE(changed.wait(500));
    EXPECT_EQ(map.count(), 2);
}
#endif

TEST(MonitorMapperTest, SavedMonitorChoicesFollowDisplaysAcrossTopologyChanges) {
    mftest::clearUserSettings();
    QList<MonitorEntry> screens{monitor("First", "first"), monitor("Second", "second")};
    MonitorMapper map([&] { return screens; }, nullptr, 10);
    QSignalSpy changed(&map, &MonitorMapper::changed);
    {
        Settings live;
        live.setFlyoutMonitor(1);
        live.setTaskbarWidgetMonitor(1);
        live.setVolumeFlyoutMonitor(1);
        live.setPeripheralFlyoutMonitor(1);
        live.setChargerFlyoutMonitor(1);
        live.setMonitorMapper(&map);
        auto* draft = qobject_cast<Settings*>(live.createDraft());
        ASSERT_NE(draft, nullptr);

        screens.swapItemsAt(0, 1);
        map.refresh();
        ASSERT_TRUE(changed.wait(500));
        EXPECT_EQ(live.flyoutMonitor(), 0);
        EXPECT_EQ(live.taskbarWidgetMonitor(), 0);
        EXPECT_EQ(live.volumeFlyoutMonitor(), 0);
        EXPECT_EQ(live.peripheralFlyoutMonitor(), 0);
        EXPECT_EQ(live.chargerFlyoutMonitor(), 0);
        EXPECT_EQ(draft->flyoutMonitor(), 0);
        EXPECT_FALSE(draft->hasPendingChanges());

        screens.removeFirst();
        map.refresh();
        ASSERT_TRUE(changed.wait(500));
        EXPECT_EQ(live.flyoutMonitor(), 0);
        EXPECT_FALSE(draft->hasPendingChanges());

        screens.append(monitor("Second", "second"));
        map.refresh();
        ASSERT_TRUE(changed.wait(500));
        EXPECT_EQ(live.flyoutMonitor(), 1);
        EXPECT_EQ(draft->flyoutMonitor(), 1);
        EXPECT_FALSE(draft->hasPendingChanges());
    }

    Settings restored;
    restored.setMonitorMapper(&map);
    EXPECT_EQ(restored.flyoutMonitor(), 1);
    EXPECT_EQ(restored.taskbarWidgetMonitor(), 1);
    EXPECT_EQ(restored.volumeFlyoutMonitor(), 1);
    EXPECT_EQ(restored.peripheralFlyoutMonitor(), 1);
    EXPECT_EQ(restored.chargerFlyoutMonitor(), 1);
}

TEST(MonitorMapperTest, DraftCanRestoreOrReplaceASelectionAfterReordering) {
    mftest::clearUserSettings();
    QList<MonitorEntry> screens{monitor("First", "first"), monitor("Second", "second")};
    MonitorMapper map([&] { return screens; }, nullptr, 10);
    QSignalSpy changed(&map, &MonitorMapper::changed);
    Settings live;
    live.setFlyoutMonitor(1);
    live.setMonitorMapper(&map);
    auto* draft = qobject_cast<Settings*>(live.createDraft());
    ASSERT_NE(draft, nullptr);

    screens.swapItemsAt(0, 1);
    map.refresh();
    ASSERT_TRUE(changed.wait(500));
    draft->setFlyoutMonitor(1);
    EXPECT_TRUE(draft->hasPendingChanges());
    draft->setFlyoutMonitor(0);
    EXPECT_FALSE(draft->hasPendingChanges());

    screens.removeFirst();
    map.refresh();
    ASSERT_TRUE(changed.wait(500));
    EXPECT_EQ(draft->flyoutMonitor(), 0);
    draft->setFlyoutMonitor(0);
    EXPECT_TRUE(draft->hasPendingChanges());
    ASSERT_EQ(draft->saveDraft(), 0);

    screens.prepend(monitor("Second", "second"));
    map.refresh();
    ASSERT_TRUE(changed.wait(500));
    EXPECT_EQ(live.flyoutMonitor(), 1);
    EXPECT_EQ(draft->flyoutMonitor(), 1);
    EXPECT_FALSE(draft->hasPendingChanges());
}

TEST(MonitorMapperTest, LegacyImportReplacesThePreviousMonitorIdentity) {
    mftest::clearUserSettings();
    QList<MonitorEntry> screens{monitor("First", "first"), monitor("Second", "second")};
    MonitorMapper map([&] { return screens; }, nullptr, 10);
    QSignalSpy changed(&map, &MonitorMapper::changed);
    Settings live;
    live.setMonitorMapper(&map);
    auto* draft = qobject_cast<Settings*>(live.createDraft());
    ASSERT_NE(draft, nullptr);
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString file = dir.filePath(QStringLiteral("legacy.ini"));
    {
        QSettings legacy(file, QSettings::IniFormat);
        legacy.setValue(QStringLiteral("flyoutMonitor"), 1);
        legacy.sync();
        ASSERT_EQ(legacy.status(), QSettings::NoError);
    }

    ASSERT_TRUE(draft->importFrom(QUrl::fromLocalFile(file)));
    EXPECT_EQ(draft->flyoutMonitor(), 1);
    screens.swapItemsAt(0, 1);
    map.refresh();
    ASSERT_TRUE(changed.wait(500));
    EXPECT_EQ(draft->flyoutMonitor(), 0);
    ASSERT_EQ(draft->saveDraft(), 0);
    EXPECT_EQ(live.flyoutMonitor(), 0);
    screens.swapItemsAt(0, 1);
    map.refresh();
    ASSERT_TRUE(changed.wait(500));
    EXPECT_EQ(live.flyoutMonitor(), 1);
}

TEST(MonitorMapperTest, DetectsFirstDisplayAfterStartingWithoutScreens) {
    mftest::clearUserSettings();
    QList<MonitorEntry> screens;
    MonitorMapper map([&] { return screens; }, nullptr, 10);
    QSignalSpy changed(&map, &MonitorMapper::changed);
    Settings live;
    live.setMonitorMapper(&map);
    auto* draft = qobject_cast<Settings*>(live.createDraft());
    ASSERT_NE(draft, nullptr);
    screens.append(monitor("First", "first"));
    map.refresh();
    ASSERT_TRUE(changed.wait(500));
    EXPECT_FALSE(draft->hasPendingChanges());

    screens.prepend(monitor("Second", "second"));
    map.refresh();
    ASSERT_TRUE(changed.wait(500));
    EXPECT_EQ(live.flyoutMonitor(), 1);
    EXPECT_EQ(draft->flyoutMonitor(), 1);
    EXPECT_FALSE(draft->hasPendingChanges());
}

TEST(MonitorMapperTest, ResetDraftFollowsItsDefaultDisplayAfterReordering) {
    mftest::clearUserSettings();
    QList<MonitorEntry> screens{monitor("First", "first"), monitor("Second", "second")};
    MonitorMapper map([&] { return screens; }, nullptr, 10);
    QSignalSpy changed(&map, &MonitorMapper::changed);
    Settings live;
    live.setMonitorMapper(&map);
    live.setFlyoutMonitor(1);
    auto* draft = qobject_cast<Settings*>(live.createDraft());
    ASSERT_NE(draft, nullptr);
    draft->resetToDefaults();
    ASSERT_EQ(draft->flyoutMonitor(), 0);
    ASSERT_TRUE(draft->hasPendingChanges());

    screens.swapItemsAt(0, 1);
    map.refresh();
    ASSERT_TRUE(changed.wait(500));
    EXPECT_EQ(draft->flyoutMonitor(), 1);
    EXPECT_TRUE(draft->hasPendingChanges());
    ASSERT_EQ(draft->saveDraft(), 0);
    EXPECT_EQ(live.flyoutMonitor(), 1);
}

TEST(MonitorMapperTest, MirrorsTheHostScreenList) {
    MonitorMapper map;
    const int screens = QGuiApplication::screens().size();
    EXPECT_EQ(map.count(), screens);
    EXPECT_EQ(map.names().size(), screens);
    for(int i = 0; i < screens; ++i) {
        ASSERT_NE(map.entry(i), nullptr) << "monitor " << i;
        EXPECT_FALSE(map.geometry(i).isEmpty()) << "monitor " << i;
        EXPECT_FALSE(map.availableGeometry(i).isEmpty()) << "monitor " << i;
    }
}

TEST(MonitorMapperTest, OutOfRangeIndexFallsBackToTheFirstMonitor) {
    MonitorMapper map;
    const int screens = QGuiApplication::screens().size();
    // Without screens nothing can be returned. With screens, index 0 is the fallback.
    const MonitorEntry* fallback = screens > 0 ? map.entry(0) : nullptr;
    EXPECT_EQ(map.entry(-1), fallback);
    EXPECT_EQ(map.entry(screens), fallback);
    EXPECT_EQ(map.geometry(screens), map.geometry(0));
    EXPECT_EQ(map.availableGeometry(screens + 3), map.availableGeometry(0));
}

TEST(MonitorMapperTest, OutOfRangeIndexFallsBackToZero) {
    MonitorMapper map;
    const int screens = QGuiApplication::screens().size();
    EXPECT_EQ(map.clampIndex(-1), 0);
    EXPECT_EQ(map.clampIndex(0), 0);
    EXPECT_EQ(map.clampIndex(screens + 7), 0);
}

TEST(MonitorMapperTest, ToLogicalUsesTheMonitorsOwnScaleAndOrigin) {
    MonitorEntry monitor;
    monitor.logicalRect = QRect(2560, 0, 1707, 960);
    monitor.nativeRect = QRect(2560, 0, 2560, 1440);
    monitor.devicePixelRatio = 1.5;

    const QRect nativeTray(2560 + 2560 - 300, 1440 - 72, 300, 72);
    const QRect logical = MonitorMapper::toLogical(monitor, nativeTray);

    EXPECT_EQ(logical, QRect(2560 + 1707 - 200, 960 - 48, 200, 48));
}

TEST(MonitorMapperTest, ToLogicalIsIdentityAtOneHundredPercent) {
    MonitorEntry monitor;
    monitor.logicalRect = QRect(0, 0, 1920, 1080);
    monitor.nativeRect = monitor.logicalRect;
    monitor.devicePixelRatio = 1.0;

    const QRect rect(1620, 1032, 300, 48);
    EXPECT_EQ(MonitorMapper::toLogical(monitor, rect), rect);
}

TEST(MonitorMapperTest, ToLogicalHandlesNegativeOrigins) {
    MonitorEntry monitor;
    monitor.logicalRect = QRect(-1920, -1080, 960, 540);
    monitor.nativeRect = QRect(-1920, -1080, 1920, 1080);
    monitor.devicePixelRatio = 2.0;

    const QRect nativeStart(-1920, -1080 + 1080 - 80, 120, 80);
    EXPECT_EQ(MonitorMapper::toLogical(monitor, nativeStart), QRect(-1920, -1080 + 540 - 40, 60, 40));
}

TEST(MonitorMapperTest, ToLogicalMapsNullRectToNull) {
    MonitorEntry monitor;
    monitor.logicalRect = QRect(0, 0, 1920, 1080);
    monitor.nativeRect = monitor.logicalRect;
    EXPECT_TRUE(MonitorMapper::toLogical(monitor, QRect()).isNull());
}

TEST(MonitorMapperTest, ToLogicalTreatsZeroRatioAsOne) {
    MonitorEntry monitor;
    monitor.logicalRect = QRect(0, 0, 100, 100);
    monitor.nativeRect = monitor.logicalRect;
    monitor.devicePixelRatio = 0.0;

    const QRect rect(10, 20, 30, 40);
    EXPECT_EQ(MonitorMapper::toLogical(monitor, rect), rect);
}
