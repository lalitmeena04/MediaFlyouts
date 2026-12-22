#pragma once

#include <QObject>
#include <QTimer>
#include <QHash>
#include <QVariantList>

#include <functional>
#include <memory>
#include <vector>

#include "BluetoothConnectionWatcher.h"
#include "HidChangeWatcher.h"
#include "BatteryProviders/IBatteryProvider.h"

class BatteryStatusController : public QObject {
        Q_OBJECT
        Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)

    public:
        explicit BatteryStatusController(QObject* parent = nullptr);
        explicit BatteryStatusController(std::vector<std::unique_ptr<IBatteryProvider>> providers,
                                          QObject* parent = nullptr, bool pollOnWorkerThread = false,
                                          int quickProviderIndex = -1);
        ~BatteryStatusController() override;

        QVariantList devices() const;
        bool hasRefreshed() const;
        bool quickRefreshOnly() const;
        int providerIndexForDevice(const QString& name) const;
        bool isQuickProvider(int providerIndex) const;
        quint64 fullRefreshGeneration() const;
        quint64 fullRefreshRequestGeneration() const;
        // The quick request that the current quick snapshots answer.
        quint64 quickRefreshGeneration() const;
        quint64 quickRefreshRequestGeneration() const;

    public slots:
        void refresh();
        void refreshQuick();

    signals:
        void devicesChanged();
        void refreshed();

    private:
        using Snapshots = QVector<QVector<BatteryDeviceInfo>>;

        void startFullRefresh();
        void startQuickRefresh();
        void pollOnWorker(std::vector<int> indexes, std::function<void(const Snapshots&)> done);
        Snapshots pollProviders(const std::vector<int>& indexes);
        std::vector<int> quickProviderIndexes() const;
        void applyFull(Snapshots polled, quint64 requestGeneration, quint64 quickRequestGeneration,
                       quint64 sampleGeneration);
        void applyQuick(const std::vector<int>& indexes, const Snapshots& polled, quint64 requestGeneration,
                        quint64 sampleGeneration);
        void applyPolled();

        std::vector<std::unique_ptr<IBatteryProvider>> m_providers;
        QVector<QVector<BatteryDeviceInfo>> m_snapshots;
        int m_quickProviderIndex = -1;
        int m_quickWiredProviderIndex = -1;
        QHash<QString, int> m_deviceProviders;
        bool m_quickRefreshOnly = false;
        QVariantList m_devices;
        QTimer m_timer;
        BluetoothConnectionWatcher m_bluetoothWatcher;
        HidChangeWatcher m_hidWatcher;
        bool m_pollOnWorkerThread = false;
        bool m_hasRefreshed = false;
        bool m_refreshing = false;
        bool m_refreshPending = false;
        bool m_quickRefreshing = false;
        bool m_quickRefreshPending = false;
        quint64 m_quickRefreshGeneration = 0;
        quint64 m_quickRefreshRequestGeneration = 0;
        quint64 m_sampleGeneration = 0;
        quint64 m_fullRefreshGeneration = 0;
        quint64 m_fullRefreshRequestGeneration = 0;
        QVector<quint64> m_providerSampleGenerations;
};
