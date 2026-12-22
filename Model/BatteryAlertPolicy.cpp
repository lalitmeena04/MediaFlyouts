#include "BatteryAlertPolicy.h"
#include "Logging.h"

#include <QSet>

#include <algorithm>

namespace mf {

BatteryBucket bucketOf(int percent) {
    if(percent < 0)
        return BatteryBucket::Unknown;
    if(percent <= 10)
        return BatteryBucket::VeryLow;
    if(percent <= 20)
        return BatteryBucket::Low;
    if(percent <= 40)
        return BatteryBucket::Half;
    if(percent <= 89)
        return BatteryBucket::Good;
    return BatteryBucket::Full;
}

QString bucketLabel(BatteryBucket bucket) {
    switch(bucket) {
    case BatteryBucket::VeryLow: return QStringLiteral("Very low");
    case BatteryBucket::Low:     return QStringLiteral("Low");
    case BatteryBucket::Half:    return QStringLiteral("Half");
    case BatteryBucket::Good:    return QStringLiteral("Good");
    case BatteryBucket::Full:    return QStringLiteral("Full");
    case BatteryBucket::Unknown: break;
    }
    return QStringLiteral("Unknown");
}

qint64 BatteryAlertPolicy::nextPendingDisconnectMs() const {
    qint64 next = -1;
    for(auto it = m_devices.cbegin(); it != m_devices.cend(); ++it) {
        if(it.value().present || it.value().disconnectReported)
            continue;
        const qint64 deadline = it.value().absentSinceMs + m_debounceMs;
        if(next < 0 || deadline < next)
            next = deadline;
    }
    return next;
}

QSet<QString> BatteryAlertPolicy::pendingDisconnectNames() const {
    QSet<QString> names;
    for(auto it = m_devices.cbegin(); it != m_devices.cend(); ++it)
        if(!it.value().present && !it.value().disconnectReported)
            names.insert(it.key());
    return names;
}

QSet<QString> BatteryAlertPolicy::dueDisconnectNames(qint64 timestampMs) const {
    QSet<QString> names;
    for(auto it = m_devices.cbegin(); it != m_devices.cend(); ++it)
        if(!it.value().present && !it.value().disconnectReported &&
           timestampMs - it.value().absentSinceMs >= m_debounceMs)
            names.insert(it.key());
    return names;
}

QVector<PeripheralAlert> BatteryAlertPolicy::update(const QVector<PeripheralSnapshot>& snapshot,
                                                     qint64 timestampMs, const QSet<QString>* confirmableNames) {
    QVector<PeripheralAlert> alerts;
    QSet<QString> present;

    for(const PeripheralSnapshot& device : snapshot) {
        present.insert(device.name);
        const bool known = m_devices.contains(device.name);
        DeviceState state = m_devices.value(device.name);
        const bool reappeared = known && !state.present;
        const bool wasUncertain = known && !state.connectionStateKnown;

        if(!device.connectionStateKnown) {
            if(!wasUncertain)
                LOG_INFO("peripheral alert: device={} connection state unknown", device.name.toStdString());
            state.present = true;
            state.disconnectReported = false;
            state.connectionStateKnown = false;
            state.absentSinceMs = 0;
            m_devices.insert(device.name, state);
            continue;
        }

        if(!wasUncertain && (!known || (reappeared && state.disconnectReported)) && m_seeded) {
            if((reappeared && state.disconnectReported) ||
               timestampMs - state.lastConnectionEventMs >= m_debounceMs) {
                alerts.append({PeripheralEvent::Connected, device.name, device.percent, bucketOf(device.percent),
                               device.category, device.connectionKind, device.charging});
                state.lastConnectionEventMs = timestampMs;
            }
        }
        state.present = true;
        state.disconnectReported = false;
        state.connectionStateKnown = true;
        state.absentSinceMs = 0;

        if(known && !reappeared && !wasUncertain && device.charging != state.charging) {
            alerts.append({device.charging ? PeripheralEvent::ChargingStarted : PeripheralEvent::ChargingStopped,
                           device.name, device.percent, bucketOf(device.percent), device.category,
                           device.connectionKind, device.charging});
        }

        // Charging above threshold arms alert again.
        if(device.percent > kLowThreshold)
            state.lowAlerted = false;
        if(device.percent > kVeryLowThreshold)
            state.veryLowAlerted = false;

        if(m_seeded && !device.charging && device.percent >= 0) {
            if(device.percent <= kVeryLowThreshold && !state.veryLowAlerted) {
                alerts.append({PeripheralEvent::VeryLowBattery, device.name, device.percent,
                               bucketOf(device.percent), device.category, device.connectionKind});
                state.veryLowAlerted = true;
                state.lowAlerted = true;
            } else if(device.percent <= kLowThreshold && !state.lowAlerted) {
                alerts.append({PeripheralEvent::LowBattery, device.name, device.percent, bucketOf(device.percent),
                               device.category, device.connectionKind});
                state.lowAlerted = true;
            }
        }

        state.percent = device.percent;
        state.charging = device.charging;
        state.category = device.category;
        state.connectionKind = device.connectionKind;
        m_devices.insert(device.name, state);
    }

    for(auto it = m_devices.begin(); it != m_devices.end();) {
        if(present.contains(it.key())) {
            ++it;
            continue;
        }
        if(!it.value().connectionStateKnown) {
            it = m_devices.erase(it);
            continue;
        }
        if(!it.value().present) {
            if(!it.value().disconnectReported &&
               timestampMs - it.value().absentSinceMs >= m_debounceMs &&
               (!confirmableNames || confirmableNames->contains(it.key()))) {
                alerts.append({PeripheralEvent::Disconnected, it.key(), it.value().percent,
                               bucketOf(it.value().percent), it.value().category, it.value().connectionKind,
                               it.value().charging});
                it.value().disconnectReported = true;
                it.value().lastConnectionEventMs = timestampMs;
            } else if(it.value().disconnectReported &&
                      timestampMs - it.value().lastConnectionEventMs >= m_debounceMs) {
                it = m_devices.erase(it);
            } else {
                ++it;
            }
            continue;
        }
        it.value().present = false;
        it.value().absentSinceMs = timestampMs;
        ++it;
    }

    std::stable_sort(alerts.begin(), alerts.end(), [](const PeripheralAlert& left, const PeripheralAlert& right) {
        const int folded = QString::compare(left.deviceName, right.deviceName, Qt::CaseInsensitive);
        return folded == 0 ? left.deviceName < right.deviceName : folded < 0;
    });
    m_seeded = true;
    return alerts;
}

} // namespace mf
