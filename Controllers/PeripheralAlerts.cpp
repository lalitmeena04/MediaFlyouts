#include "PeripheralAlerts.h"

#include "BatteryStatusController.h"
#include "Logging.h"

#include <QDateTime>
#include <QVariantMap>

#include <algorithm>
#include <limits>

namespace {

QString eventName(mf::PeripheralEvent event) {
    switch(event) {
    case mf::PeripheralEvent::Connected:       return QStringLiteral("connected");
    case mf::PeripheralEvent::Disconnected:    return QStringLiteral("disconnected");
    case mf::PeripheralEvent::LowBattery:      return QStringLiteral("lowBattery");
    case mf::PeripheralEvent::VeryLowBattery:  return QStringLiteral("veryLowBattery");
    case mf::PeripheralEvent::ChargingStarted: return QStringLiteral("chargingStarted");
    case mf::PeripheralEvent::ChargingStopped: return QStringLiteral("chargingStopped");
    }
    return {};
}

} // namespace

PeripheralAlerts::PeripheralAlerts(BatteryStatusController* status, QObject* parent)
    : QObject(parent), m_status(status) {
    if(m_status) {
        m_disconnectTimer.setSingleShot(true);
        m_disconnectTimer.setTimerType(Qt::PreciseTimer);
        connect(&m_disconnectTimer, &QTimer::timeout, this, [this] {
            const QSet<QString> due = m_policy.dueDisconnectNames(QDateTime::currentMSecsSinceEpoch());
            const bool needsFullRefresh = std::any_of(due.cbegin(), due.cend(), [this](const QString& name) {
                return !m_status->isQuickProvider(m_lastProviderByName.value(name, -1));
            });
            if(needsFullRefresh) {
                if(m_verificationGeneration == 0) {
                    m_verificationGeneration = m_status->fullRefreshRequestGeneration() + 1;
                    m_status->refresh();
                }
                return;
            }
            if(due.isEmpty())
                return;
            m_quickVerificationGeneration = m_status->quickRefreshRequestGeneration() + 1;
            m_status->refreshQuick();
            if(m_status->quickRefreshGeneration() >= m_quickVerificationGeneration)
                m_quickVerificationGeneration = 0;
            else
                LOG_DEBUG("peripheral alert: waiting for quick refresh generation {}",
                          m_quickVerificationGeneration);
        });
        connect(m_status, &BatteryStatusController::refreshed, this, &PeripheralAlerts::onDevicesRefreshed);
        if(m_status->hasRefreshed())
            onDevicesRefreshed();
    }
}

QVariantList PeripheralAlerts::pending() const {
    return m_pending;
}

QVariantList PeripheralAlerts::visibleDevices() const {
    return m_visibleDevices;
}

void PeripheralAlerts::clear() {
    if(m_pending.isEmpty())
        return;
    m_pending.clear();
    emit alertsRaised();
}

QString PeripheralAlerts::bucketLabel(int percent) {
    return mf::bucketLabel(mf::bucketOf(percent));
}

void PeripheralAlerts::onDevicesRefreshed() {
    if(!m_status)
        return;

    QVector<mf::PeripheralSnapshot> snapshot;
    const QVariantList devices = m_status->devices();
    for(const QVariant& entry : devices) {
        const QVariantMap device = entry.toMap();
        mf::PeripheralSnapshot item;
        item.name = device.value(QStringLiteral("name")).toString();
        item.percent = device.value(QStringLiteral("percent"), -1).toInt();
        item.charging = device.value(QStringLiteral("charging")).toBool();
        item.category = device.value(QStringLiteral("category")).toString();
        item.connectionKind = device.value(QStringLiteral("connectionKind")).toString();
        item.connectionStateKnown = device.value(QStringLiteral("connectionStateKnown"), true).toBool();
        snapshot.append(item);
        m_lastProviderByName.insert(item.name, m_status->providerIndexForDevice(item.name));
    }

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if(m_verificationGeneration != 0 && m_status->fullRefreshGeneration() >= m_verificationGeneration)
        m_verificationGeneration = 0;
    const bool quickVerificationCompleted = m_quickVerificationGeneration != 0 &&
        m_status->quickRefreshGeneration() >= m_quickVerificationGeneration;
    if(quickVerificationCompleted && !m_status->quickRefreshOnly())
        m_quickVerificationGeneration = 0;
    // A poll that started before the check was requested cannot confirm a disconnect.
    const QSet<QString>* confirmable = nullptr;
    static const QSet<QString> noDevices;
    QSet<QString> verifiedDevices;
    if(m_status->quickRefreshOnly()) {
        if(quickVerificationCompleted) {
            for(const QString& name : m_policy.pendingDisconnectNames())
                if(m_status->isQuickProvider(m_lastProviderByName.value(name, -1)))
                    verifiedDevices.insert(name);
            confirmable = &verifiedDevices;
        } else {
            confirmable = &noDevices;
        }
    } else if(m_verificationGeneration != 0) {
        confirmable = &noDevices;
    } else if(m_quickVerificationGeneration != 0) {
        for(const QString& name : m_policy.pendingDisconnectNames())
            if(!m_status->isQuickProvider(m_lastProviderByName.value(name, -1)))
                verifiedDevices.insert(name);
        confirmable = &verifiedDevices;
    }
    const QVector<mf::PeripheralAlert> alerts = m_policy.update(snapshot, now, confirmable);
    if(quickVerificationCompleted && m_status->quickRefreshOnly())
        m_quickVerificationGeneration = 0;
    QVariantList visibleDevices = devices;
    const QSet<QString> pendingDisconnects = m_policy.pendingDisconnectNames();
    QSet<QString> presentNames;
    for(const mf::PeripheralSnapshot& device : snapshot)
        presentNames.insert(device.name);
    for(auto it = m_lastProviderByName.begin(); it != m_lastProviderByName.end();) {
        if(!presentNames.contains(it.key()) && !pendingDisconnects.contains(it.key()))
            it = m_lastProviderByName.erase(it);
        else
            ++it;
    }
    QSet<QString> presentPhysicalIds;
    for(const QVariant& device : devices) {
        const QString id = device.toMap().value(QStringLiteral("physicalId")).toString();
        if(!id.isEmpty())
            presentPhysicalIds.insert(id);
    }
    for(const QVariant& previous : m_visibleDevices) {
        const QString name = previous.toMap().value(QStringLiteral("name")).toString();
        const QString id = previous.toMap().value(QStringLiteral("physicalId")).toString();
        if(pendingDisconnects.contains(name) && (id.isEmpty() || !presentPhysicalIds.contains(id)))
            visibleDevices.append(previous);
    }
    std::stable_sort(visibleDevices.begin(), visibleDevices.end(), [](const QVariant& left, const QVariant& right) {
        const QString leftName = left.toMap().value(QStringLiteral("name")).toString();
        const QString rightName = right.toMap().value(QStringLiteral("name")).toString();
        const int folded = QString::compare(leftName, rightName, Qt::CaseInsensitive);
        return folded == 0 ? leftName < rightName : folded < 0;
    });
    if(visibleDevices != m_visibleDevices) {
        m_visibleDevices = visibleDevices;
        emit visibleDevicesChanged();
    }
    const qint64 nextDisconnect = m_policy.nextPendingDisconnectMs();
    const bool verifying = m_verificationGeneration != 0 || m_quickVerificationGeneration != 0;
    if(nextDisconnect >= 0 && (!verifying || nextDisconnect > now)) {
        const qint64 delay = qBound(qint64{1}, nextDisconnect - now, qint64{std::numeric_limits<int>::max()});
        m_disconnectTimer.start(static_cast<int>(delay));
    } else {
        m_disconnectTimer.stop();
    }
    if(alerts.isEmpty())
        return;

    m_pending.clear();
    for(const mf::PeripheralAlert& alert : alerts) {
        LOG_INFO("peripheral alert: event={} device={} percent={} transport={}",
                 eventName(alert.event).toStdString(), alert.deviceName.toStdString(), alert.percent,
                 alert.connectionKind.toStdString());
        QVariantMap entry;
        entry[QStringLiteral("event")] = eventName(alert.event);
        entry[QStringLiteral("name")] = alert.deviceName;
        entry[QStringLiteral("percent")] = alert.percent;
        entry[QStringLiteral("bucket")] = mf::bucketLabel(alert.bucket);
        entry[QStringLiteral("category")] = alert.category;
        entry[QStringLiteral("connectionKind")] = alert.connectionKind;
        entry[QStringLiteral("charging")] = alert.charging;
        m_pending.append(entry);

        if(alert.event == mf::PeripheralEvent::LowBattery || alert.event == mf::PeripheralEvent::VeryLowBattery)
            emit lowBattery(alert.deviceName, alert.percent,
                            alert.event == mf::PeripheralEvent::VeryLowBattery);
    }
    emit alertsRaised();
}
