#include "BatteryStatusController.h"
#include "Logging.h"

#include <QThread>
#include <QSet>
#include <QVariantMap>

#include <algorithm>
#include <numeric>
#include <utility>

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
    m_providers.push_back(std::make_unique<WirelessReceiverProvider>([this] {
        QMetaObject::invokeMethod(this, &BatteryStatusController::refreshQuick, Qt::QueuedConnection);
    }));
    // Wired devices carry no battery. Listed last so a wireless reading always wins the name.
    m_quickWiredProviderIndex = static_cast<int>(m_providers.size());
    m_providers.push_back(std::make_unique<WiredPeripheralProvider>());
    m_snapshots.resize(static_cast<int>(m_providers.size()));
    m_providerSampleGenerations.resize(m_snapshots.size());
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
                                                   int quickProviderIndex)
    : QObject(parent), m_providers(std::move(providers)), m_quickProviderIndex(quickProviderIndex),
      m_pollOnWorkerThread(pollOnWorkerThread) {
    Q_ASSERT(m_quickProviderIndex >= -1 && m_quickProviderIndex < static_cast<int>(m_providers.size()));
    m_snapshots.resize(static_cast<int>(m_providers.size()));
    m_providerSampleGenerations.resize(m_snapshots.size());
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

int BatteryStatusController::providerIndexForDevice(const QString& name) const {
    return m_deviceProviders.value(name, -1);
}

bool BatteryStatusController::isQuickProvider(int providerIndex) const {
    return providerIndex >= 0 &&
           (providerIndex == m_quickProviderIndex || providerIndex == m_quickWiredProviderIndex);
}

quint64 BatteryStatusController::fullRefreshGeneration() const {
    return m_fullRefreshGeneration;
}

quint64 BatteryStatusController::fullRefreshRequestGeneration() const {
    return m_fullRefreshRequestGeneration;
}

quint64 BatteryStatusController::quickRefreshGeneration() const {
    return m_quickRefreshGeneration;
}

quint64 BatteryStatusController::quickRefreshRequestGeneration() const {
    return m_quickRefreshRequestGeneration;
}

std::vector<int> BatteryStatusController::quickProviderIndexes() const {
    std::vector<int> indexes;
    for(int index : {m_quickProviderIndex, m_quickWiredProviderIndex})
        if(index >= 0)
            indexes.push_back(index);
    return indexes;
}

BatteryStatusController::Snapshots BatteryStatusController::pollProviders(const std::vector<int>& indexes) {
    Snapshots polled;
    for(int index : indexes)
        polled.append(m_providers[index]->poll());
    return polled;
}

void BatteryStatusController::pollOnWorker(std::vector<int> indexes, std::function<void(const Snapshots&)> done) {
    QThread* thread = QThread::create([this, indexes = std::move(indexes), done = std::move(done)] {
        // Real providers use blocking WinRT APIs. Qt main thread is STA.
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        const Snapshots polled = pollProviders(indexes);
        winrt::uninit_apartment();
        QMetaObject::invokeMethod(this, [done, polled] { done(polled); }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

void BatteryStatusController::refreshQuick() {
    if(m_quickProviderIndex < 0) {
        refresh();
        return;
    }
    ++m_quickRefreshRequestGeneration;
    if(m_quickRefreshing) {
        m_quickRefreshPending = true;
        LOG_DEBUG("battery: queued quick refresh generation {}", m_quickRefreshRequestGeneration);
        return;
    }
    startQuickRefresh();
}

void BatteryStatusController::startQuickRefresh() {
    const quint64 requestGeneration = m_quickRefreshRequestGeneration;
    const quint64 sampleGeneration = ++m_sampleGeneration;
    const std::vector<int> indexes = quickProviderIndexes();
    // Device enumeration can block. Do not run it on the GUI thread.
    if(m_pollOnWorkerThread) {
        m_quickRefreshing = true;
        pollOnWorker(indexes, [this, indexes, requestGeneration, sampleGeneration](const Snapshots& polled) {
            applyQuick(indexes, polled, requestGeneration, sampleGeneration);
            m_quickRefreshing = false;
            if(m_quickRefreshPending) {
                m_quickRefreshPending = false;
                startQuickRefresh();
            }
        });
        return;
    }
    applyQuick(indexes, pollProviders(indexes), requestGeneration, sampleGeneration);
}

void BatteryStatusController::applyQuick(const std::vector<int>& indexes, const Snapshots& polled,
                                         quint64 requestGeneration, quint64 sampleGeneration) {
    bool accepted = false;
    for(int i = 0; i < polled.size(); ++i) {
        const int index = indexes[static_cast<size_t>(i)];
        if(sampleGeneration < m_providerSampleGenerations[index]) {
            LOG_DEBUG("battery: dropped stale quick sample {} for provider {} (newer sample {})", sampleGeneration,
                      index, m_providerSampleGenerations[index]);
            continue;
        }
        m_providerSampleGenerations[index] = sampleGeneration;
        m_snapshots[index] = polled[i];
        accepted = true;
    }
    if(!accepted)
        return;
    m_quickRefreshGeneration = qMax(m_quickRefreshGeneration, requestGeneration);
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
    const quint64 quickRequestGeneration = m_quickRefreshRequestGeneration;
    const quint64 sampleGeneration = ++m_sampleGeneration;
    std::vector<int> indexes(m_providers.size());
    std::iota(indexes.begin(), indexes.end(), 0);
    if(m_pollOnWorkerThread) {
        m_refreshing = true;
        pollOnWorker(std::move(indexes),
                     [this, requestGeneration, quickRequestGeneration, sampleGeneration](const Snapshots& polled) {
                         applyFull(polled, requestGeneration, quickRequestGeneration, sampleGeneration);
                         m_refreshing = false;
                         if(m_refreshPending) {
                             m_refreshPending = false;
                             startFullRefresh();
                         }
                     });
        return;
    }
    applyFull(pollProviders(indexes), requestGeneration, quickRequestGeneration, sampleGeneration);
}

void BatteryStatusController::applyFull(Snapshots polled, quint64 requestGeneration,
                                        quint64 quickRequestGeneration, quint64 sampleGeneration) {
    m_fullRefreshGeneration = requestGeneration;
    for(int index = 0; index < polled.size(); ++index) {
        if(sampleGeneration < m_providerSampleGenerations[index]) {
            LOG_DEBUG("battery: dropped stale full sample {} for provider {} (newer sample {})", sampleGeneration,
                      index, m_providerSampleGenerations[index]);
            continue;
        }
        m_providerSampleGenerations[index] = sampleGeneration;
        m_snapshots[index] = std::move(polled[index]);
    }
    m_quickRefreshGeneration = qMax(m_quickRefreshGeneration, quickRequestGeneration);
    applyPolled();
}

void BatteryStatusController::applyPolled() {
    QVariantList devices;
    QSet<QString> seen;
    struct SourcedDevice {
            BatteryDeviceInfo info;
            int providerIndex;
    };
    QVector<SourcedDevice> ordered;
    for(int index = 0; index < m_snapshots.size(); ++index)
        for(const auto& info : m_snapshots[index])
            ordered.append({info, index});
    std::stable_sort(ordered.begin(), ordered.end(), [](const SourcedDevice& left, const SourcedDevice& right) {
        const int folded = QString::compare(left.info.name, right.info.name, Qt::CaseInsensitive);
        return folded == 0 ? left.info.name < right.info.name : folded < 0;
    });
    QHash<QString, int> deviceProviders;
    for(const SourcedDevice& sourced : ordered) {
        const BatteryDeviceInfo& info = sourced.info;
        if(seen.contains(info.name))
            continue;
        seen.insert(info.name);
        deviceProviders.insert(info.name, sourced.providerIndex);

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

    m_deviceProviders = std::move(deviceProviders);
    m_hasRefreshed = true;
    if(devices != m_devices) {
        m_devices = devices;
        emit devicesChanged();
    }
    emit refreshed();
}


