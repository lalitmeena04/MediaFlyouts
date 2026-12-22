#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <functional>

#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>
#include <QThread>

#include "BatteryProviders/IBatteryProvider.h"
#include "BatteryStatusController.h"

namespace {

class FakeProvider : public IBatteryProvider {
    public:
        explicit FakeProvider(std::function<QVector<BatteryDeviceInfo>()> poller) : m_poller(std::move(poller)) {}

        QVector<BatteryDeviceInfo> poll() override {
            return m_poller();
        }

    private:
        std::function<QVector<BatteryDeviceInfo>()> m_poller;
};

std::vector<std::unique_ptr<IBatteryProvider>> providersOf(std::function<QVector<BatteryDeviceInfo>()> poller) {
    std::vector<std::unique_ptr<IBatteryProvider>> providers;
    providers.push_back(std::make_unique<FakeProvider>(std::move(poller)));
    return providers;
}

} // namespace

TEST(BatteryStatusControllerTest, AggregatesDevicesFromAllProviders) {
    std::vector<std::unique_ptr<IBatteryProvider>> providers;
    providers.push_back(std::make_unique<FakeProvider>(
        [] { return QVector<BatteryDeviceInfo>{{"Headset", 40, "bluetooth"}}; }));
    providers.push_back(
        std::make_unique<FakeProvider>([] { return QVector<BatteryDeviceInfo>{{"Keyboard", 70, "ble"}}; }));

    BatteryStatusController controller(std::move(providers));
    const QVariantList devices = controller.devices();

    ASSERT_EQ(devices.size(), 2);
    EXPECT_EQ(devices[0].toMap()[QStringLiteral("name")].toString(), QStringLiteral("Headset"));
    EXPECT_EQ(devices[0].toMap()[QStringLiteral("percent")].toInt(), 40);
    EXPECT_EQ(devices[1].toMap()[QStringLiteral("name")].toString(), QStringLiteral("Keyboard"));
}

TEST(BatteryStatusControllerTest, EmptyWhenNoProviderReportsAnything) {
    BatteryStatusController controller(providersOf([] { return QVector<BatteryDeviceInfo>{}; }));
    EXPECT_TRUE(controller.devices().isEmpty());
}

TEST(BatteryStatusControllerTest, ExposesUnknownBatteryDevicesForConnectionAlerts) {
    BatteryStatusController controller(
        providersOf([] { return QVector<BatteryDeviceInfo>{{"AULA wireless keyboard", -1, "wireless", "keyboard"}}; }));

    const QVariantMap device = controller.devices().at(0).toMap();
    EXPECT_EQ(device[QStringLiteral("name")].toString(), QStringLiteral("AULA wireless keyboard"));
    EXPECT_EQ(device[QStringLiteral("percent")].toInt(), -1);
    EXPECT_EQ(device[QStringLiteral("connectionKind")].toString(), QStringLiteral("wireless"));
    EXPECT_EQ(device[QStringLiteral("category")].toString(), QStringLiteral("keyboard"));
}

TEST(BatteryStatusControllerTest, RefreshUpdatesDevicesAndEmitsSignalOnChange) {
    int percent = 40;
    BatteryStatusController controller(
        providersOf([&percent] { return QVector<BatteryDeviceInfo>{{"Headset", percent, "bluetooth"}}; }));

    int changedCount = 0;
    QObject::connect(&controller, &BatteryStatusController::devicesChanged, [&] { ++changedCount; });

    controller.refresh();
    EXPECT_EQ(changedCount, 0);

    percent = 35;
    controller.refresh();
    EXPECT_EQ(changedCount, 1);
    EXPECT_EQ(controller.devices()[0].toMap()[QStringLiteral("percent")].toInt(), 35);
}

TEST(BatteryStatusControllerTest, KeepsOnlyTheFirstProviderReportingADevice) {
    std::vector<std::unique_ptr<IBatteryProvider>> providers;
    providers.push_back(std::make_unique<FakeProvider>([] {
        BatteryDeviceInfo fastPair{"Ear (2)", 80, "bluetooth", "headset"};
        fastPair.components = {{"L", 100, false}, {"R", 80, false}, {"Case", 100, true}};
        return QVector<BatteryDeviceInfo>{fastPair};
    }));
    providers.push_back(std::make_unique<FakeProvider>(
        [] { return QVector<BatteryDeviceInfo>{{"Ear (2)", 60, "bluetooth", "headset"}}; }));

    BatteryStatusController controller(std::move(providers));
    const QVariantList devices = controller.devices();

    ASSERT_EQ(devices.size(), 1);
    EXPECT_EQ(devices[0].toMap()[QStringLiteral("percent")].toInt(), 80);
}

TEST(BatteryStatusControllerTest, KeepsDevicesAlphabeticalWhenProviderOrderAndPresenceChange) {
    QVector<BatteryDeviceInfo> polled{{"Mouse", 53, "wireless"}, {"keyboard", 70, "wireless"}};
    BatteryStatusController controller(providersOf([&polled] { return polled; }));
    auto names = [&controller] {
        QStringList result;
        for(const QVariant& device : controller.devices())
            result.append(device.toMap().value(QStringLiteral("name")).toString());
        return result;
    };

    EXPECT_EQ(names(), (QStringList{"keyboard", "Mouse"}));
    std::reverse(polled.begin(), polled.end());
    int changedCount = 0;
    QObject::connect(&controller, &BatteryStatusController::devicesChanged, [&] { ++changedCount; });
    controller.refresh();
    EXPECT_EQ(names(), (QStringList{"keyboard", "Mouse"}));
    EXPECT_EQ(changedCount, 0);

    polled.removeFirst();
    controller.refresh();
    polled.append({"keyboard", 70, "wireless"});
    controller.refresh();
    EXPECT_EQ(names(), (QStringList{"keyboard", "Mouse"}));
}

TEST(BatteryStatusControllerTest, ExposesComponentsAndChargingToQml) {
    BatteryStatusController controller(providersOf([] {
        BatteryDeviceInfo earbuds{"Ear (2)", 80, "bluetooth", "headset"};
        earbuds.charging = true;
        earbuds.components = {{"L", 100, false}, {"R", 80, false}, {"Case", 100, true}};
        return QVector<BatteryDeviceInfo>{earbuds};
    }));

    const QVariantMap device = controller.devices().at(0).toMap();
    EXPECT_TRUE(device[QStringLiteral("charging")].toBool());

    const QVariantList components = device[QStringLiteral("components")].toList();
    ASSERT_EQ(components.size(), 3);
    EXPECT_EQ(components[0].toMap()[QStringLiteral("label")].toString(), QStringLiteral("L"));
    EXPECT_EQ(components[1].toMap()[QStringLiteral("percent")].toInt(), 80);
    EXPECT_TRUE(components[2].toMap()[QStringLiteral("charging")].toBool());
}

TEST(BatteryStatusControllerTest, SingleBatteryDevicesReportNoComponents) {
    BatteryStatusController controller(
        providersOf([] { return QVector<BatteryDeviceInfo>{{"Mouse", 53, "wireless", "mouse"}}; }));

    const QVariantMap device = controller.devices().at(0).toMap();
    EXPECT_TRUE(device[QStringLiteral("components")].toList().isEmpty());
    EXPECT_FALSE(device[QStringLiteral("charging")].toBool());
    EXPECT_EQ(device[QStringLiteral("connectionKind")].toString(), QStringLiteral("wireless"));
}

TEST(BatteryStatusControllerTest, QuickProviderUpdatesWhileAnotherProviderIsBlocked) {
    QSemaphore started;
    QSemaphore release;
    std::atomic<int> polls{0};
    std::atomic<bool> connected{true};
    std::vector<std::unique_ptr<IBatteryProvider>> providers;
    providers.push_back(std::make_unique<FakeProvider>([&] {
        if(++polls > 1) {
            started.release();
            release.acquire();
        }
        return QVector<BatteryDeviceInfo>{{"Mouse", 50, "bluetooth"}};
    }));
    providers.push_back(std::make_unique<FakeProvider>([&] {
        return connected.load() ? QVector<BatteryDeviceInfo>{{"Keyboard", -1, "wireless"}} :
                                  QVector<BatteryDeviceInfo>{};
    }));
    BatteryStatusController controller(std::move(providers), nullptr, true, 1);
    ASSERT_TRUE(QTest::qWaitFor([&] { return controller.hasRefreshed(); }, 6000));
    controller.refresh();
    const bool blocked = started.tryAcquire(1, 6000);
    connected = false;
    QSignalSpy refreshed(&controller, &BatteryStatusController::refreshed);
    controller.refreshQuick();
    const bool quickReported = QTest::qWaitFor([&] { return refreshed.size() == 1; }, 6000);
    const QVariantList devices = controller.devices();
    release.release();
    if(blocked)
        ASSERT_TRUE(QTest::qWaitFor([&] { return refreshed.size() >= 2; }, 6000));
    ASSERT_TRUE(blocked);
    EXPECT_TRUE(quickReported);
    ASSERT_EQ(devices.size(), 1);
    EXPECT_EQ(devices[0].toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Mouse"));
    EXPECT_EQ(controller.devices().size(), 1);
}

TEST(BatteryStatusControllerTest, WorkerRefreshDoesNotPollQuickProvidersAgain) {
    std::atomic<int> quickPolls{0};
    std::vector<std::unique_ptr<IBatteryProvider>> providers;
    providers.push_back(std::make_unique<FakeProvider>([&quickPolls] {
        ++quickPolls;
        return QVector<BatteryDeviceInfo>{{"Keyboard", -1, "wireless"}};
    }));

    BatteryStatusController controller(std::move(providers), nullptr, true, 0);
    ASSERT_TRUE(QTest::qWaitFor([&] { return controller.hasRefreshed(); }, 6000));
    EXPECT_EQ(quickPolls.load(), 1);

    controller.refreshQuick();
    ASSERT_TRUE(QTest::qWaitFor([&] { return controller.quickRefreshGeneration() == 1; }, 6000));
    EXPECT_EQ(quickPolls.load(), 2);

    QSignalSpy refreshed(&controller, &BatteryStatusController::refreshed);
    controller.refresh();
    ASSERT_TRUE(QTest::qWaitFor([&] { return refreshed.size() >= 1; }, 6000));
    EXPECT_EQ(quickPolls.load(), 3);
}

TEST(BatteryStatusControllerTest, WorkerQuickRefreshNeverPollsOnTheCallingThread) {
    QThread* const caller = QThread::currentThread();
    std::atomic<int> polls{0};
    std::atomic<int> callerPolls{0};
    BatteryStatusController controller(providersOf([&] {
        ++polls;
        if(QThread::currentThread() == caller)
            ++callerPolls;
        return QVector<BatteryDeviceInfo>{{"Keyboard", -1, "wireless"}};
    }), nullptr, true, 0);
    ASSERT_TRUE(QTest::qWaitFor([&] { return controller.hasRefreshed(); }, 6000));

    QSignalSpy refreshed(&controller, &BatteryStatusController::refreshed);
    controller.refreshQuick();
    controller.refreshQuick();
    EXPECT_TRUE(refreshed.isEmpty());
    EXPECT_EQ(controller.quickRefreshGeneration(), 0u);
    EXPECT_EQ(controller.quickRefreshRequestGeneration(), 2u);

    // The second request arrived mid-poll. It gets its own poll.
    ASSERT_TRUE(QTest::qWaitFor([&] { return controller.quickRefreshGeneration() == 2; }, 6000));
    EXPECT_EQ(refreshed.size(), 2);
    EXPECT_EQ(polls.load(), 3);
    EXPECT_EQ(callerPolls.load(), 0);
}

TEST(BatteryStatusControllerTest, OlderQuickPollCannotOverwriteANewerFullPoll) {
    std::atomic<bool> connected{true};
    std::atomic<bool> holdQuick{false};
    QSemaphore quickStarted;
    QSemaphore releaseQuick;
    QSemaphore quickReturned;
    BatteryStatusController controller(providersOf([&] {
        const bool sample = connected.load();
        if(holdQuick.exchange(false)) {
            quickStarted.release();
            releaseQuick.acquire();
            quickReturned.release();
        }
        return sample ? QVector<BatteryDeviceInfo>{{"Keyboard", -1, "wireless"}} : QVector<BatteryDeviceInfo>{};
    }), nullptr, true, 0);
    ASSERT_TRUE(QTest::qWaitFor([&] { return controller.fullRefreshGeneration() == 1; }, 6000));

    connected = false;
    holdQuick = true;
    controller.refreshQuick();
    ASSERT_TRUE(quickStarted.tryAcquire(1, 6000));

    connected = true;
    QSignalSpy refreshed(&controller, &BatteryStatusController::refreshed);
    controller.refresh();
    ASSERT_TRUE(QTest::qWaitFor([&] { return controller.fullRefreshGeneration() == 2; }, 6000));
    ASSERT_EQ(controller.devices().size(), 1);
    EXPECT_EQ(controller.devices().first().toMap().value(QStringLiteral("name")).toString(),
              QStringLiteral("Keyboard"));
    EXPECT_EQ(controller.providerIndexForDevice(QStringLiteral("Keyboard")), 0);

    releaseQuick.release();
    ASSERT_TRUE(quickReturned.tryAcquire(1, 6000));
    QTest::qWait(50);
    EXPECT_EQ(controller.devices().size(), 1);
    EXPECT_EQ(controller.providerIndexForDevice(QStringLiteral("Keyboard")), 0);
    EXPECT_TRUE(refreshed.size() >= 1);
    EXPECT_EQ(controller.quickRefreshGeneration(), controller.quickRefreshRequestGeneration());
}

TEST(BatteryStatusControllerTest, ReportsTheWinningProviderForDuplicateNames) {
    std::vector<std::unique_ptr<IBatteryProvider>> providers;
    providers.push_back(std::make_unique<FakeProvider>([] {
        return QVector<BatteryDeviceInfo>{{"Keyboard", -1, "bluetooth"}};
    }));
    providers.push_back(std::make_unique<FakeProvider>([] {
        return QVector<BatteryDeviceInfo>{{"Keyboard", -1, "usb"}};
    }));
    BatteryStatusController controller(std::move(providers), nullptr, false, 1);

    EXPECT_EQ(controller.providerIndexForDevice(QStringLiteral("Keyboard")), 0);
    EXPECT_FALSE(controller.isQuickProvider(controller.providerIndexForDevice(QStringLiteral("Keyboard"))));
}
