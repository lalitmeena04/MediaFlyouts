#pragma once

#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QSet>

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
                                          int quickProviderIndex = -1, QSet<QString> quickNames = {});
        ~BatteryStatusController() override;

        QVariantList devices() const;
        bool hasRefreshed() const;
        bool quickRefreshOnly() const;
        const QSet<QString>& quickNames() const;
        quint64 fullRefreshGeneration() const;
        quint64 fullRefreshRequestGeneration() const;

    public slots:
        void refresh();
        void refreshQuick();

    signals:
        void devicesChanged();
        void refreshed();

    private:
        void startFullRefresh();
        void applyPolled();

        std::vector<std::unique_ptr<IBatteryProvider>> m_providers;
        QVector<QVector<BatteryDeviceInfo>> m_snapshots;
        int m_quickProviderIndex = -1;
        int m_quickWiredProviderIndex = -1;
        QSet<QString> m_quickNames;
        bool m_quickRefreshOnly = false;
        QVariantList m_devices;
        QTimer m_timer;
        BluetoothConnectionWatcher m_bluetoothWatcher;
        HidChangeWatcher m_hidWatcher;
        bool m_pollOnWorkerThread = false;
        bool m_hasRefreshed = false;
        bool m_refreshing = false;
        bool m_refreshPending = false;
        quint64 m_quickGeneration = 0;
        quint64 m_fullRefreshGeneration = 0;
        quint64 m_fullRefreshRequestGeneration = 0;
};
