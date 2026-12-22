#include <gtest/gtest.h>

#include <atomic>
#include <atomic>
#include <functional>
#include <memory>

#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>

#include "BatteryProviders/IBatteryProvider.h"
#include "BatteryStatusController.h"
#include "PeripheralAlerts.h"

namespace {

class FakeProvider : public IBatteryProvider {
    public:
        explicit FakeProvider(std::function<QVector<BatteryDeviceInfo>()> poller) : m_poller(std::move(poller)) {}
        QVector<BatteryDeviceInfo> poll() override { return m_poller(); }

    private:
        std::function<QVector<BatteryDeviceInfo>()> m_poller;
};

std::vector<std::unique_ptr<IBatteryProvider>> providersOf(std::function<QVector<BatteryDeviceInfo>()> poller) {
    std::vector<std::unique_ptr<IBatteryProvider>> providers;
    providers.push_back(std::make_unique<FakeProvider>(std::move(poller)));
    return providers;
}

QString eventOf(const QVariantList& alerts, int index) {
    return alerts.at(index).toMap().value(QStringLiteral("event")).toString();
}

} // namespace

TEST(PeripheralAlertsTest, StaysQuietForDevicesAlreadyConnectedAtStartup) {
    BatteryStatusController status(
        providersOf([] { return QVector<BatteryDeviceInfo>{{"Headset", 80, "bluetooth", "headset"}}; }));
    PeripheralAlerts alerts(&status);

    EXPECT_TRUE(alerts.pending().isEmpty());
}

TEST(PeripheralAlertsTest, FirstAsynchronousPollSeedsTheBaseline) {
    int polls = 0;
    BatteryStatusController status(providersOf([&polls] {
        ++polls;
        QVector<BatteryDeviceInfo> devices{{"Keyboard", 70, "wireless", "keyboard"}};
        if(polls > 1)
            devices.append({"Mouse", 53, "wireless", "mouse"});
        return devices;
    }), nullptr, true);
    PeripheralAlerts alerts(&status);
    QSignalSpy refreshed(&status, &BatteryStatusController::refreshed);
    QSignalSpy raised(&alerts, &PeripheralAlerts::alertsRaised);

    EXPECT_FALSE(status.hasRefreshed());
    ASSERT_TRUE(refreshed.wait(6000));
    EXPECT_TRUE(raised.isEmpty());
    EXPECT_TRUE(alerts.pending().isEmpty());

    status.refresh();
    ASSERT_TRUE(refreshed.wait(6000));
    ASSERT_EQ(alerts.pending().size(), 1);
    EXPECT_EQ(eventOf(alerts.pending(), 0), QStringLiteral("connected"));
    EXPECT_EQ(alerts.pending().at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Mouse"));
}

TEST(PeripheralAlertsTest, ReceiverPresenceAloneDoesNotAnnounceAConnection) {
    QVector<BatteryDeviceInfo> devices;
    BatteryStatusController status(providersOf([&devices] { return devices; }));
    PeripheralAlerts alerts(&status);
    QSignalSpy raised(&alerts, &PeripheralAlerts::alertsRaised);

    BatteryDeviceInfo keyboard{"Keyboard", -1, "wireless", "keyboard"};
    keyboard.connectionStateKnown = false;
    devices.append(keyboard);
    status.refresh();
    EXPECT_TRUE(raised.isEmpty());
    ASSERT_EQ(status.devices().size(), 1);
    EXPECT_EQ(alerts.visibleDevices().size(), 1);
    EXPECT_FALSE(status.devices()[0].toMap().value(QStringLiteral("connectionStateKnown")).toBool());
    devices.clear();
    status.refresh();
    EXPECT_TRUE(raised.isEmpty());
    EXPECT_TRUE(alerts.visibleDevices().isEmpty());
}

TEST(PeripheralAlertsTest, ConfirmedWirelessLinkUpdatesWidgetAndAlertsTogether) {
    BatteryDeviceInfo keyboard{"Keyboard", -1, "wireless", "keyboard"};
    keyboard.connectionStateKnown = false;
    QVector<BatteryDeviceInfo> devices{keyboard};
    BatteryStatusController status(providersOf([&devices] { return devices; }));
    PeripheralAlerts alerts(&status);
    QSignalSpy raised(&alerts, &PeripheralAlerts::alertsRaised);

    devices[0].connectionStateKnown = true;
    status.refresh();
    EXPECT_TRUE(raised.isEmpty());
    EXPECT_EQ(alerts.visibleDevices().size(), 1);

    devices.clear();
    status.refresh();
    EXPECT_TRUE(raised.isEmpty());
    EXPECT_EQ(alerts.visibleDevices().size(), 1);
    ASSERT_TRUE(raised.wait(6000));
    ASSERT_EQ(alerts.pending().size(), 1);
    EXPECT_EQ(eventOf(alerts.pending(), 0), QStringLiteral("disconnected"));
    EXPECT_TRUE(alerts.visibleDevices().isEmpty());

    alerts.clear();
    devices.append(keyboard);
    devices[0].connectionStateKnown = true;
    status.refresh();
    ASSERT_EQ(alerts.pending().size(), 1);
    EXPECT_EQ(eventOf(alerts.pending(), 0), QStringLiteral("connected"));
    EXPECT_EQ(alerts.visibleDevices().size(), 1);
}

TEST(PeripheralAlertsTest, HidesOldModeWhenTheSameDeviceSwitchesTransport) {
    BatteryDeviceInfo wired{"Gaming Keyboard", -1, "usb", "keyboard"};
    wired.physicalId = QStringLiteral("aula");
    BatteryDeviceInfo wireless{"AULA wireless keyboard", -1, "wireless", "keyboard"};
    wireless.physicalId = wired.physicalId;
    QVector<BatteryDeviceInfo> devices{wired};
    BatteryStatusController status(providersOf([&devices] { return devices; }));
    PeripheralAlerts alerts(&status);

    devices = {wireless};
    status.refresh();
    ASSERT_EQ(alerts.visibleDevices().size(), 1);
    EXPECT_EQ(alerts.visibleDevices()[0].toMap().value(QStringLiteral("name")).toString(), wireless.name);
    ASSERT_EQ(alerts.pending().size(), 1);
    EXPECT_EQ(eventOf(alerts.pending(), 0), QStringLiteral("connected"));
}

TEST(PeripheralAlertsTest, RaisesAnAlertWhenADeviceAppears) {
    QVector<BatteryDeviceInfo> devices{{"Headset", 80, "bluetooth", "headset"}};
    BatteryStatusController status(providersOf([&devices] { return devices; }));
    PeripheralAlerts alerts(&status);

    int raised = 0;
    QVariantList visibleAtAlert;
    QObject::connect(&alerts, &PeripheralAlerts::alertsRaised, [&] {
        ++raised;
        visibleAtAlert = alerts.visibleDevices();
    });

    devices.append({"Mouse", 53, "wireless", "mouse"});
    status.refresh();

    ASSERT_EQ(alerts.pending().size(), 1);
    EXPECT_EQ(eventOf(alerts.pending(), 0), QStringLiteral("connected"));
    EXPECT_EQ(alerts.pending().at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Mouse"));
    EXPECT_EQ(raised, 1);
    ASSERT_EQ(visibleAtAlert.size(), 2);
    EXPECT_EQ(visibleAtAlert[1].toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Mouse"));
}

TEST(PeripheralAlertsTest, DefersAnAlertWhenADeviceFirstGoesAway) {
    QVector<BatteryDeviceInfo> devices{{"Headset", 80, "bluetooth", "headset"},
                                       {"Mouse", 53, "wireless", "mouse"}};
    BatteryStatusController status(providersOf([&devices] { return devices; }));
    PeripheralAlerts alerts(&status);

    devices.removeLast();
    status.refresh();

    EXPECT_TRUE(alerts.pending().isEmpty());
}

TEST(PeripheralAlertsTest, ConfirmsDisconnectWithoutWaitingForAnotherDeviceChange) {
    QVector<BatteryDeviceInfo> devices{{"Keyboard", 70, "wireless", "keyboard"},
                                       {"Mouse", 53, "wireless", "mouse"}};
    BatteryStatusController status(providersOf([&devices] { return devices; }));
    PeripheralAlerts alerts(&status);
    QSignalSpy raised(&alerts, &PeripheralAlerts::alertsRaised);
    QSignalSpy visibleChanged(&alerts, &PeripheralAlerts::visibleDevicesChanged);
    QVariantList visibleAtAlert;
    QObject::connect(&alerts, &PeripheralAlerts::alertsRaised, [&] { visibleAtAlert = alerts.visibleDevices(); });

    devices.removeLast();
    status.refresh();
    ASSERT_EQ(alerts.visibleDevices().size(), 2);
    EXPECT_TRUE(visibleChanged.isEmpty());
    ASSERT_TRUE(raised.wait(6000));
    ASSERT_EQ(alerts.pending().size(), 1);
    EXPECT_EQ(eventOf(alerts.pending(), 0), QStringLiteral("disconnected"));
    EXPECT_EQ(alerts.pending().at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Mouse"));
    ASSERT_EQ(visibleAtAlert.size(), 1);
    EXPECT_EQ(visibleAtAlert[0].toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Keyboard"));
    EXPECT_EQ(visibleChanged.size(), 1);

    alerts.clear();
    devices.removeFirst();
    status.refresh();
    EXPECT_TRUE(alerts.pending().isEmpty());
}

TEST(PeripheralAlertsTest, ChecksProviderAgainBeforeReportingDisconnect) {
    QVector<BatteryDeviceInfo> devices{{"Mouse", 53, "wireless", "mouse"}};
    int polls = 0;
    BatteryStatusController status(providersOf([&] { ++polls; return devices; }));
    PeripheralAlerts alerts(&status);
    QSignalSpy raised(&alerts, &PeripheralAlerts::alertsRaised);
    QSignalSpy visibleChanged(&alerts, &PeripheralAlerts::visibleDevicesChanged);

    devices.clear();
    status.refresh();
    devices.append({"Mouse", 53, "wireless", "mouse"});
    QTest::qWait(3500);
    EXPECT_GE(polls, 3);
    EXPECT_TRUE(raised.isEmpty());
    EXPECT_TRUE(visibleChanged.isEmpty());
    EXPECT_EQ(alerts.visibleDevices().size(), 1);
}

TEST(PeripheralAlertsTest, OverlappingRefreshesCompleteDisconnectVerification) {
    std::atomic<int> polls{0};
    std::atomic<bool> timedOut{false};
    QSemaphore started;
    QSemaphore release;
    BatteryStatusController status(providersOf([&] {
        const int poll = ++polls;
        if(poll == 3 || poll == 4) {
            started.release();
            if(!release.tryAcquire(1, 10000))
                timedOut = true;
        }
        return poll == 1 ? QVector<BatteryDeviceInfo>{{"Mouse", 53, "bluetooth", "mouse"}}
                         : QVector<BatteryDeviceInfo>{};
    }), nullptr, true);
    PeripheralAlerts alerts(&status);
    QSignalSpy raised(&alerts, &PeripheralAlerts::alertsRaised);
    ASSERT_TRUE(QTest::qWaitFor([&] { return status.hasRefreshed(); }, 6000));

    status.refresh();
    ASSERT_TRUE(QTest::qWaitFor([&] { return status.fullRefreshGeneration() == 2; }, 6000));
    ASSERT_EQ(alerts.visibleDevices().size(), 1);
    status.refresh();
    const quint64 staleGeneration = status.fullRefreshRequestGeneration();
    const bool staleStarted = QTest::qWaitFor([&] { return started.tryAcquire(); }, 6000);
    if(staleStarted) {
        status.refresh();
        status.refresh();
    }
    const quint64 beforeVerification = status.fullRefreshRequestGeneration();
    const bool requested = staleStarted && QTest::qWaitFor([&] {
        return status.fullRefreshRequestGeneration() > beforeVerification;
    }, 6000);
    const quint64 verificationGeneration = status.fullRefreshRequestGeneration();
    release.release();
    const bool verificationStarted = requested && QTest::qWaitFor([&] { return started.tryAcquire(); }, 6000);
    if(verificationStarted) {
        EXPECT_EQ(status.fullRefreshGeneration(), staleGeneration);
        EXPECT_TRUE(raised.isEmpty());
        EXPECT_EQ(alerts.visibleDevices().size(), 1);
        QTest::qWait(100);
        EXPECT_EQ(status.fullRefreshRequestGeneration(), verificationGeneration);
    }
    release.release(2);
    const bool completed = QTest::qWaitFor([&] {
        return status.fullRefreshGeneration() >= verificationGeneration;
    }, 6000);

    EXPECT_TRUE(staleStarted);
    EXPECT_TRUE(requested);
    EXPECT_TRUE(verificationStarted);
    EXPECT_TRUE(completed);
    EXPECT_FALSE(timedOut.load());
    EXPECT_EQ(status.fullRefreshGeneration(), verificationGeneration);
    ASSERT_EQ(alerts.pending().size(), 1);
    EXPECT_EQ(eventOf(alerts.pending(), 0), QStringLiteral("disconnected"));
    EXPECT_TRUE(alerts.visibleDevices().isEmpty());
}

TEST(PeripheralAlertsTest, WorkerQuickRefreshConfirmsDisconnect) {
    std::atomic<bool> present{true};
    BatteryStatusController status(providersOf([&present] {
        return present.load() ? QVector<BatteryDeviceInfo>{{"Keyboard", -1, "wireless", "keyboard"}}
                              : QVector<BatteryDeviceInfo>{};
    }), nullptr, true, 0);
    PeripheralAlerts alerts(&status);
    QSignalSpy raised(&alerts, &PeripheralAlerts::alertsRaised);
    ASSERT_TRUE(QTest::qWaitFor([&] { return status.hasRefreshed(); }, 6000));

    present = false;
    status.refreshQuick();
    ASSERT_TRUE(QTest::qWaitFor([&] { return status.quickRefreshGeneration() == 1; }, 6000));
    EXPECT_TRUE(raised.isEmpty());
    EXPECT_EQ(alerts.visibleDevices().size(), 1);

    ASSERT_TRUE(raised.wait(6000));
    ASSERT_EQ(alerts.pending().size(), 1);
    EXPECT_EQ(eventOf(alerts.pending(), 0), QStringLiteral("disconnected"));
    EXPECT_TRUE(alerts.visibleDevices().isEmpty());
    EXPECT_EQ(status.quickRefreshGeneration(), status.quickRefreshRequestGeneration());
}

TEST(PeripheralAlertsTest, StaleFullRefreshCannotConfirmAQuickDisconnect) {
    std::atomic<bool> present{true};
    std::atomic<bool> holdQuick{false};
    std::atomic<bool> holdSlow{false};
    std::atomic<bool> timedOut{false};
    QSemaphore quickHeld;
    QSemaphore slowHeld;
    QSemaphore releaseQuick;
    QSemaphore releaseSlow;
    std::vector<std::unique_ptr<IBatteryProvider>> providers;
    providers.push_back(std::make_unique<FakeProvider>([&] {
        const bool connected = present.load();
        if(holdQuick.exchange(false)) {
            quickHeld.release();
            if(!releaseQuick.tryAcquire(1, 10000))
                timedOut = true;
        }
        return connected ? QVector<BatteryDeviceInfo>{{"Keyboard", -1, "wireless", "keyboard"}}
                         : QVector<BatteryDeviceInfo>{};
    }));
    providers.push_back(std::make_unique<FakeProvider>([&] {
        if(holdSlow.exchange(false)) {
            slowHeld.release();
            if(!releaseSlow.tryAcquire(1, 10000))
                timedOut = true;
        }
        return QVector<BatteryDeviceInfo>{};
    }));
    BatteryStatusController status(std::move(providers), nullptr, true, 0);
    PeripheralAlerts alerts(&status);
    QSignalSpy raised(&alerts, &PeripheralAlerts::alertsRaised);
    ASSERT_TRUE(QTest::qWaitFor([&] { return status.hasRefreshed(); }, 6000));

    present = false;
    status.refreshQuick();
    ASSERT_TRUE(QTest::qWaitFor([&] { return status.quickRefreshGeneration() == 1; }, 6000));

    // This full poll reads the keyboard as missing, then stalls.
    holdSlow = true;
    status.refresh();
    const bool stalled = QTest::qWaitFor([&] { return slowHeld.tryAcquire(); }, 6000);
    present = true;
    holdQuick = true;
    const bool verifying = stalled && QTest::qWaitFor([&] { return quickHeld.tryAcquire(); }, 6000);
    releaseSlow.release();
    const bool staleApplied = verifying && QTest::qWaitFor([&] { return status.fullRefreshGeneration() == 2; }, 6000);
    const bool quietAfterStalePoll = raised.isEmpty();
    releaseQuick.release();
    const bool verified = QTest::qWaitFor([&] {
        return status.quickRefreshGeneration() == status.quickRefreshRequestGeneration();
    }, 6000);

    EXPECT_TRUE(stalled);
    EXPECT_TRUE(verifying);
    EXPECT_TRUE(staleApplied);
    EXPECT_TRUE(verified);
    EXPECT_FALSE(timedOut.load());
    EXPECT_TRUE(quietAfterStalePoll);
    EXPECT_TRUE(raised.isEmpty());
    EXPECT_EQ(alerts.visibleDevices().size(), 1);
}

TEST(PeripheralAlertsTest, SameNameTransportSwitchUsesTheLastProviderForVerification) {
    std::atomic<bool> bluetoothConnected{false};
    std::atomic<bool> usbConnected{true};
    const auto keyboard = [] (const QString& transport) {
        return BatteryDeviceInfo{"Keyboard", -1, transport, "keyboard"};
    };
    std::vector<std::unique_ptr<IBatteryProvider>> providers;
    providers.push_back(std::make_unique<FakeProvider>([&] {
        return bluetoothConnected.load() ? QVector<BatteryDeviceInfo>{keyboard(QStringLiteral("bluetooth"))}
                                         : QVector<BatteryDeviceInfo>{};
    }));
    providers.push_back(std::make_unique<FakeProvider>([&] {
        return usbConnected.load() ? QVector<BatteryDeviceInfo>{keyboard(QStringLiteral("usb"))}
                                   : QVector<BatteryDeviceInfo>{};
    }));
    BatteryStatusController status(std::move(providers), nullptr, true, 1);
    PeripheralAlerts alerts(&status);
    QSignalSpy raised(&alerts, &PeripheralAlerts::alertsRaised);
    ASSERT_TRUE(QTest::qWaitFor([&] { return status.fullRefreshGeneration() == 1; }, 6000));
    ASSERT_EQ(status.providerIndexForDevice(QStringLiteral("Keyboard")), 1);
    EXPECT_TRUE(status.isQuickProvider(status.providerIndexForDevice(QStringLiteral("Keyboard"))));

    usbConnected = false;
    bluetoothConnected = true;
    status.refresh();
    ASSERT_TRUE(QTest::qWaitFor([&] { return status.fullRefreshGeneration() == 2; }, 6000));
    ASSERT_EQ(status.providerIndexForDevice(QStringLiteral("Keyboard")), 0);
    EXPECT_FALSE(status.isQuickProvider(status.providerIndexForDevice(QStringLiteral("Keyboard"))));

    bluetoothConnected = false;
    status.refresh();
    ASSERT_TRUE(QTest::qWaitFor([&] { return status.fullRefreshGeneration() == 3; }, 6000));
    EXPECT_TRUE(alerts.pending().isEmpty());
    ASSERT_EQ(alerts.visibleDevices().size(), 1);

    // Bluetooth reconnects during the debounce without an immediate poll. The
    // disconnect check must perform a full refresh, not trust the old USB result.
    bluetoothConnected = true;
    QTest::qWait(3500);

    EXPECT_TRUE(raised.isEmpty());
    EXPECT_TRUE(alerts.pending().isEmpty());
    ASSERT_EQ(alerts.visibleDevices().size(), 1);
    EXPECT_EQ(status.providerIndexForDevice(QStringLiteral("Keyboard")), 0);
    EXPECT_TRUE(status.fullRefreshGeneration() > 3);
}

TEST(PeripheralAlertsTest, ReportsSeveralDevicesFromOneSnapshot) {
    QVector<BatteryDeviceInfo> devices{{"Headset", 80, "bluetooth", "headset"}};
    BatteryStatusController status(providersOf([&devices] { return devices; }));
    PeripheralAlerts alerts(&status);

    devices.append({"Mouse", 53, "wireless", "mouse"});
    devices.append({"Keyboard", 90, "wireless", "keyboard"});
    status.refresh();

    EXPECT_EQ(alerts.pending().size(), 2);
}

TEST(PeripheralAlertsTest, WarnsOnceWhenTheBatteryCrossesTheLowThreshold) {
    QVector<BatteryDeviceInfo> devices{{"Mouse", 25, "wireless", "mouse"}};
    BatteryStatusController status(providersOf([&devices] { return devices; }));
    PeripheralAlerts alerts(&status);

    devices[0].percent = 18;
    status.refresh();
    ASSERT_EQ(alerts.pending().size(), 1);
    EXPECT_EQ(eventOf(alerts.pending(), 0), QStringLiteral("lowBattery"));

    alerts.clear();
    devices[0].percent = 17;
    status.refresh();
    EXPECT_TRUE(alerts.pending().isEmpty());
}

TEST(PeripheralAlertsTest, ReportsChargingTransitions) {
    QVector<BatteryDeviceInfo> devices{{"Earbuds", 50, "bluetooth", "headset"}};
    BatteryStatusController status(providersOf([&devices] { return devices; }));
    PeripheralAlerts alerts(&status);

    devices[0].charging = true;
    status.refresh();

    ASSERT_EQ(alerts.pending().size(), 1);
    EXPECT_EQ(eventOf(alerts.pending(), 0), QStringLiteral("chargingStarted"));
    EXPECT_TRUE(alerts.pending().at(0).toMap().value(QStringLiteral("charging")).toBool());
}

TEST(PeripheralAlertsTest, ExposesBucketLabels) {
    EXPECT_EQ(PeripheralAlerts::bucketLabel(95), QStringLiteral("Full"));
    EXPECT_EQ(PeripheralAlerts::bucketLabel(30), QStringLiteral("Half"));
    EXPECT_EQ(PeripheralAlerts::bucketLabel(15), QStringLiteral("Low"));
    EXPECT_EQ(PeripheralAlerts::bucketLabel(5), QStringLiteral("Very low"));
    EXPECT_EQ(PeripheralAlerts::bucketLabel(-1), QStringLiteral("Unknown"));
}

TEST(PeripheralAlertsTest, CarriesTheDeviceTypeAndTransportToTheCard) {
    QVector<BatteryDeviceInfo> devices{{"Headset", 80, "bluetooth", "headset"}};
    BatteryStatusController status(providersOf([&devices] { return devices; }));
    PeripheralAlerts alerts(&status);

    devices.append({"Razer Basilisk V3 X", 51, "wireless", "mouse"});
    status.refresh();

    ASSERT_EQ(alerts.pending().size(), 1);
    const QVariantMap alert = alerts.pending().at(0).toMap();
    EXPECT_EQ(alert.value(QStringLiteral("category")).toString(), QStringLiteral("mouse"));
    EXPECT_EQ(alert.value(QStringLiteral("connectionKind")).toString(), QStringLiteral("wireless"));
}

TEST(PeripheralAlertsTest, ClearingEmptiesThePendingList) {
    QVector<BatteryDeviceInfo> devices{{"Headset", 80, "bluetooth", "headset"}};
    BatteryStatusController status(providersOf([&devices] { return devices; }));
    PeripheralAlerts alerts(&status);

    devices.append({"Mouse", 53, "wireless", "mouse"});
    status.refresh();
    ASSERT_FALSE(alerts.pending().isEmpty());

    alerts.clear();
    EXPECT_TRUE(alerts.pending().isEmpty());
}
