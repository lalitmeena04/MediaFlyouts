#pragma once

#include <QObject>
#include <QHash>
#include <QTimer>
#include <QVariantList>

#include "BatteryAlertPolicy.h"

class BatteryStatusController;

class PeripheralAlerts : public QObject {
        Q_OBJECT
        Q_PROPERTY(QVariantList pending READ pending NOTIFY alertsRaised)
        Q_PROPERTY(QVariantList visibleDevices READ visibleDevices NOTIFY visibleDevicesChanged)

    public:
        explicit PeripheralAlerts(BatteryStatusController* status, QObject* parent = nullptr);

        QVariantList pending() const;
        QVariantList visibleDevices() const;

        Q_INVOKABLE void clear();

        Q_INVOKABLE static QString bucketLabel(int percent);

    signals:
        void alertsRaised();
        void visibleDevicesChanged();
        void lowBattery(const QString& deviceName, int percent, bool veryLow);

    private slots:
        void onDevicesRefreshed();

    private:
        BatteryStatusController* m_status = nullptr;
        mf::BatteryAlertPolicy m_policy;
        QVariantList m_pending;
        QVariantList m_visibleDevices;
        QTimer m_disconnectTimer;
        QHash<QString, int> m_lastProviderByName;
        quint64 m_verificationGeneration = 0;
        quint64 m_quickVerificationGeneration = 0;
};
