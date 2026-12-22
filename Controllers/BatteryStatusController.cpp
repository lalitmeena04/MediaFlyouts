#include "BatteryStatusController.h"
#include "Logging.h"

#include <QThread>
#include <QSet>
#include <QVariantMap>

#include <algorithm>

#include <winrt/base.h>

#include "BatteryProviders/BluetoothClassicBatteryProvider.h"
#include "BatteryProviders/BluetoothLeBatteryProvider.h"
#include "BatteryProviders/FastPairBatteryProvider.h"
#include "BatteryProviders/GameControllerBatteryProvider.h"
#include "BatteryProviders/HidCollections.h"
#include "BatteryProviders/IBatteryProvider.h"
#include "BatteryProviders/JabraBatteryProvider.h"
#include "BatteryProviders/LogitechBatteryProvider.h"
#include "BatteryProviders/PlayStationControllerBatteryProvider.h"
#include "BatteryProviders/RazerBatteryProvider.h"
#include "BatteryProviders/WiredPeripheralProvider.h"
#include "BatteryProviders/WirelessReceiverProvider.h"

BatteryStatusController::BatteryStatusController(QObject* parent) : QObject(parent) {
    // Add Fast Pair first. It has higher priority. It reports live component levels.
    m_providers.push_back(std::make_unique<FastPairBatteryProvider>());
    m_providers.push_back(std::make_unique<BluetoothClassicBatteryProvider>());
    m_providers.push_back(std::make_unique<BluetoothLeBatteryProvider>());
    m_providers.push_back(std::make_unique<GameControllerBatteryProvider>());
    m_providers.push_back(std::make_unique<PlayStationControllerBatteryProvider>());
    m_providers.push_back(std::make_unique<RazerBatteryProvider>());
    m_providers.push_back(std::make_unique<LogitechBatteryProvider>());
    m_providers.push_back(std::make_unique<JabraBatteryProvider>());
    m_quickProviderIndex = static_cast<int>(m_providers.size());
    m_quickNames = wirelessReceiverNames();
    m_providers.push_back(std::make_unique<WirelessReceiverProvider>([this] {
        QMetaObject::invokeMethod(this, &BatteryStatusController::refreshQuick, Qt::QueuedConnection);
    }));
    // Wired devices carry no battery. Listed last so a wireless reading always wins the name.
    m_quickWiredProviderIndex = static_cast<int>(m_providers.size());
    m_providers.push_back(std::make_unique<WiredPeripheralProvider>());
    m_snapshots.resize(static_cast<int>(m_providers.size()));
    m_pollOnWorkerThread = true;

    m_timer.setInterval(15 * 1000);
    connect(&m_timer, &QTimer::timeout, this, &BatteryStatusController::refresh);
    m_timer.start();

    connect(&m_bluetoothWatcher, &BluetoothConnectionWatcher::deviceChanged, this,
            &BatteryStatusController::refresh);
    connect(&m_hidWatcher, &HidChangeWatcher::deviceChanged, this, [this] {
        invalidateHidCollectionCache();
        refreshQuick();
        refresh();
    });
    m_bluetoothWatcher.start();
    m_hidWatcher.start();

    refresh();
}

BatteryStatusController::BatteryStatusController(std::vector<std::unique_ptr<IBatteryProvider>> providers,
                                                   QObject* parent, bool pollOnWorkerThread,
                                                   int quickProviderIndex, QSet<QString> quickNames)
    : QObject(parent), m_providers(std::move(providers)), m_quickProviderIndex(quickProviderIndex),
      m_quickNames(std::move(quickNames)), m_pollOnWorkerThread(pollOnWorkerThread) {
    Q_ASSERT(m_quickProviderIndex >= -1 && m_quickProviderIndex < static_cast<int>(m_providers.size()));
    m_snapshots.resize(static_cast<int>(m_providers.size()));
    refresh();
}

BatteryStatusController::~BatteryStatusController() = default;

QVariantList BatteryStatusController::devices() const {
    return m_devices;
}

bool BatteryStatusController::hasRefreshed() const {
    return m_hasRefreshed;
}

bool BatteryStatusController::quickRefreshOnly() const {
    return m_quickRefreshOnly;
}

const QSet<QString>& BatteryStatusController::quickNames() const {
    return m_quickNames;
}

quint64 BatteryStatusController::fullRefreshGeneration() const {
    return m_fullRefreshGeneration;
}

quint64 BatteryStatusController::fullRefreshRequestGeneration() const {
    return m_fullRefreshRequestGeneration;
}

void BatteryStatusController::refreshQuick() {
    if(m_quickProviderIndex < 0) {
        refresh();
        return;
    }
    ++m_quickGeneration;
    m_snapshots[m_quickProviderIndex] = m_providers[m_quickProviderIndex]->poll();
    if(m_quickWiredProviderIndex >= 0)
        m_snapshots[m_quickWiredProviderIndex] = m_providers[m_quickWiredProviderIndex]->poll();
    for(int index : {m_quickProviderIndex, m_quickWiredProviderIndex})
        if(index >= 0)
            for(const auto& device : m_snapshots[index])
                m_quickNames.insert(device.name);
    if(!m_hasRefreshed)
        return;
    m_quickRefreshOnly = true;
    applyPolled();
    m_quickRefreshOnly = false;
}

void BatteryStatusController::refresh() {
    ++m_fullRefreshRequestGeneration;
    if(m_refreshing) {
        m_refreshPending = true;
        LOG_DEBUG("battery: queued full refresh generation {}", m_fullRefreshRequestGeneration);
        return;
    }
    startFullRefresh();
}

void BatteryStatusController::startFullRefresh() {
    const quint64 requestGeneration = m_fullRefreshRequestGeneration;
    // Real providers use blocking WinRT APIs. Qt main thread is STA.
    if(m_pollOnWorkerThread) {
        m_refreshing = true;

        auto* providers = &m_providers;
        const quint64 quickGeneration = m_quickGeneration;
        QThread* thread = QThread::create([this, providers, quickGeneration, requestGeneration] {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            QVector<QVector<BatteryDeviceInfo>> polled;
            for(auto& provider : *providers)
                polled.append(provider->poll());
            winrt::uninit_apartment();

            QMetaObject::invokeMethod(
                this,
                [this, polled, quickGeneration, requestGeneration] {
                    m_fullRefreshGeneration = requestGeneration;
                    const bool quickChanged = m_quickGeneration != quickGeneration;
                    QVector<BatteryDeviceInfo> quickSnapshot;
                    if(m_quickProviderIndex >= 0 && quickChanged)
                        quickSnapshot = m_snapshots[m_quickProviderIndex];
                    QVector<BatteryDeviceInfo> wiredSnapshot;
                    if(m_quickWiredProviderIndex >= 0 && quickChanged)
                        wiredSnapshot = m_snapshots[m_quickWiredProviderIndex];
                    m_snapshots = polled;
                    if(quickChanged) {
                        if(m_quickProviderIndex >= 0)
                            m_snapshots[m_quickProviderIndex] = quickSnapshot;
                        if(m_quickWiredProviderIndex >= 0)
                            m_snapshots[m_quickWiredProviderIndex] = wiredSnapshot;
                    }
                    for(int index : {m_quickProviderIndex, m_quickWiredProviderIndex})
                        if(index >= 0)
                            for(const auto& device : m_snapshots[index])
                                m_quickNames.insert(device.name);
                    applyPolled();
                    m_refreshing = false;
                    if(m_refreshPending) {
                        m_refreshPending = false;
                        startFullRefresh();
                    }
                },
                Qt::QueuedConnection);
        });
        connect(thread, &QThread::finished, thread, &QObject::deleteLater);
        thread->start();
        return;
    }

    QVector<QVector<BatteryDeviceInfo>> polled;
    for(auto& provider : m_providers)
        polled.append(provider->poll());
    m_snapshots = polled;
    m_fullRefreshGeneration = requestGeneration;
    applyPolled();
}

void BatteryStatusController::applyPolled() {
    QVariantList devices;
    QSet<QString> seen;
    QVector<BatteryDeviceInfo> ordered;
    for(const auto& snapshot : m_snapshots)
        ordered += snapshot;
    std::stable_sort(ordered.begin(), ordered.end(), [](const BatteryDeviceInfo& left, const BatteryDeviceInfo& right) {
        const int folded = QString::compare(left.name, right.name, Qt::CaseInsensitive);
        return folded == 0 ? left.name < right.name : folded < 0;
    });
    for(const BatteryDeviceInfo& info : ordered) {
        if(seen.contains(info.name))
            continue;
        seen.insert(info.name);

        QVariantMap entry;
        entry[QStringLiteral("name")] = info.name;
        entry[QStringLiteral("percent")] = info.percent;
        entry[QStringLiteral("connectionKind")] = info.connectionKind;
        entry[QStringLiteral("category")] = info.category;
        entry[QStringLiteral("charging")] = info.charging;
        entry[QStringLiteral("connectionStateKnown")] = info.connectionStateKnown;
        entry[QStringLiteral("physicalId")] = info.physicalId;
        QVariantList components;
        for(const BatteryComponentInfo& component : info.components) {
            QVariantMap part;
            part[QStringLiteral("label")] = component.label;
            part[QStringLiteral("percent")] = component.percent;
            part[QStringLiteral("charging")] = component.charging;
            components.append(part);
        }
        entry[QStringLiteral("components")] = components;
        devices.append(entry);
    }

    m_hasRefreshed = true;
    if(devices != m_devices) {
        m_devices = devices;
        emit devicesChanged();
    }
    emit refreshed();
}


