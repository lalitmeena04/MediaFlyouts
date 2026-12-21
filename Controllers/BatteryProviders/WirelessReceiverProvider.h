#pragma once

#include "IBatteryProvider.h"
#include "ReceiverProfiles.h"

#include <QByteArray>
#include <QSet>

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>

const mf::ReceiverProfile* wirelessReceiverProfile(quint16 vendorId, quint16 productId);
const mf::ReceiverProfile* wirelessReceiverProfileForWired(quint16 vendorId, quint16 productId);
QSet<QString> wirelessReceiverNames();
BatteryDeviceInfo receiverDevice(const mf::ReceiverProfile& profile);
std::optional<bool> aulaReceiverConnectionState(const QByteArray& report);

class WirelessReceiverProvider : public IBatteryProvider {
    public:
        explicit WirelessReceiverProvider(std::function<void()> changed = {});
        ~WirelessReceiverProvider() override;
        QVector<BatteryDeviceInfo> poll() override;

    private:
        void monitor();
        void setMonitorState(const QString& path, std::optional<bool> connected);
        bool waitToRetry();

        std::function<void()> m_changed;
        std::mutex m_mutex;
        std::condition_variable m_retry;
        QString m_monitoredPath;
        std::optional<bool> m_connected;
        std::atomic<bool> m_stop{false};
        std::thread m_thread;
};
