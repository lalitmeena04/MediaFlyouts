#include "WirelessReceiverProvider.h"

#include "HidCollections.h"
#include "Logging.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QSettings>

#include <chrono>
#include <memory>
#include <utility>

namespace {

constexpr USHORT kAulaVendorId = 0x3554;
constexpr USHORT kAulaProductId = 0xFA09;
constexpr USAGE kAulaUsagePage = 0xFF02;
constexpr USAGE kAulaUsage = 0x0002;
constexpr int kAulaReportLength = 20;

struct HandleCloser {
    void operator()(void* handle) const {
        if(handle && handle != INVALID_HANDLE_VALUE)
            CloseHandle(handle);
    }
};
using Handle = std::unique_ptr<void, HandleCloser>;

QStringList aulaReceiverPaths() {
    QStringList paths;
    for(const HidCollection& collection : enumerateHidCollections(kAulaVendorId)) {
        if(collection.productId == kAulaProductId && collection.usagePage == kAulaUsagePage &&
           collection.usage == kAulaUsage && collection.inputLength == kAulaReportLength)
            paths.append(collection.path);
    }
    return paths;
}

QString receiverProfilesPath() {
    const QSettings store(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("MediaFlyouts"),
                          QStringLiteral("MediaFlyouts"));
    return QDir(QFileInfo(store.fileName()).absolutePath()).filePath(mf::receiverProfilesFileName());
}

// Read once. Editing receivers.json takes effect on the next launch.
QVector<mf::ReceiverProfile> loadProfiles() {
    const QVector<mf::ReceiverProfile> defaults = mf::defaultReceiverProfiles();

    QFile file(receiverProfilesPath());
    if(!file.exists())
        return defaults;
    if(!file.open(QIODevice::ReadOnly)) {
        LOG_WARN("cannot read {}", file.fileName().toStdString());
        return defaults;
    }

    QStringList errors;
    const QVector<mf::ReceiverProfile> userProfiles = mf::parseReceiverProfiles(file.readAll(), &errors);
    for(const QString& error : errors)
        LOG_WARN("receivers.json: {}", error.toStdString());
    LOG_INFO("loaded {} user receiver profiles", userProfiles.size());
    return mf::mergeReceiverProfiles(defaults, userProfiles);
}

const QVector<mf::ReceiverProfile>& receiverProfiles() {
    static const QVector<mf::ReceiverProfile> profiles = loadProfiles();
    return profiles;
}

// The dongle proves only its own presence, never that the peripheral is paired.
bool wiredTwinPresent(const mf::ReceiverProfile& profile) {
    if(profile.wiredVendorId == 0)
        return false;
    const std::vector<HidCollection> collections = enumerateHidCollections(profile.wiredVendorId);
    for(const HidCollection& collection : collections)
        if(collection.productId == profile.wiredProductId)
            return true;
    return false;
}

void appendReceivers(QVector<BatteryDeviceInfo>& result, QSet<QString>& seenNames, quint16 vendorId,
                     const QString& monitoredPath, std::optional<bool> connected) {
    const std::vector<HidCollection> collections = enumerateHidCollections(vendorId);
    bool monitoredPresent = false;
    for(const HidCollection& collection : collections)
        if(collection.path == monitoredPath && !monitoredPath.isEmpty())
            monitoredPresent = true;
    for(const HidCollection& collection : collections) {
        const mf::ReceiverProfile* profile = wirelessReceiverProfile(collection.vendorId, collection.productId);
        if(!profile || seenNames.contains(profile->name))
            continue;
        if(wiredTwinPresent(*profile))
            continue;
        seenNames.insert(profile->name);
        const bool observed = collection.vendorId == kAulaVendorId && collection.productId == kAulaProductId &&
                              monitoredPresent && connected.has_value();
        if(observed && !*connected)
            continue;
        BatteryDeviceInfo device = receiverDevice(*profile);
        device.connectionStateKnown = observed;
        result.append(device);
    }
}

} // namespace

std::optional<bool> aulaReceiverConnectionState(const QByteArray& report) {
    if(report.size() != kAulaReportLength)
        return std::nullopt;
    const auto byte = [&](int index) { return static_cast<unsigned char>(report[index]); };
    if(byte(0) != 0x13 || byte(1) != 0x0A || byte(2) != 0x01 || byte(3) != 0x00 ||
       byte(4) != 0x04 || byte(5) != 0x02 || byte(6) > 1)
        return std::nullopt;
    unsigned int checksum = 0;
    for(int i = 0; i < kAulaReportLength - 1; ++i) {
        if(i >= 7 && byte(i) != 0)
            return std::nullopt;
        checksum += byte(i);
    }
    if((checksum & 0xFF) != byte(19))
        return std::nullopt;
    return byte(6) == 1;
}

BatteryDeviceInfo receiverDevice(const mf::ReceiverProfile& profile) {
    BatteryDeviceInfo device{profile.name, -1, QStringLiteral("wireless"), profile.category};
    device.connectionStateKnown = false;
    device.physicalId = profile.name;
    return device;
}

const mf::ReceiverProfile* wirelessReceiverProfile(quint16 vendorId, quint16 productId) {
    for(const mf::ReceiverProfile& profile : receiverProfiles())
        if(profile.vendorId == vendorId && profile.productId == productId)
            return &profile;
    return nullptr;
}

const mf::ReceiverProfile* wirelessReceiverProfileForWired(quint16 vendorId, quint16 productId) {
    for(const mf::ReceiverProfile& profile : receiverProfiles())
        if(profile.wiredVendorId != 0 && profile.wiredVendorId == vendorId && profile.wiredProductId == productId)
            return &profile;
    return nullptr;
}

QSet<QString> wirelessReceiverNames() {
    QSet<QString> names;
    for(const mf::ReceiverProfile& profile : receiverProfiles())
        names.insert(profile.name);
    return names;
}

WirelessReceiverProvider::WirelessReceiverProvider(std::function<void()> changed)
    : m_changed(std::move(changed)), m_thread(&WirelessReceiverProvider::monitor, this) {}

WirelessReceiverProvider::~WirelessReceiverProvider() {
    m_stop = true;
    m_retry.notify_all();
    if(m_thread.joinable())
        m_thread.join();
}

void WirelessReceiverProvider::setMonitorState(const QString& path, std::optional<bool> connected) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if(m_monitoredPath == path && m_connected == connected)
            return;
        m_monitoredPath = path;
        m_connected = connected;
    }
    if(connected)
        LOG_INFO("AULA receiver link {}", *connected ? "active" : "inactive");
    if(m_changed)
        m_changed();
}

bool WirelessReceiverProvider::waitToRetry() {
    std::unique_lock<std::mutex> lock(m_mutex);
    return m_retry.wait_for(lock, std::chrono::seconds(2), [this] { return m_stop.load(); });
}

void WirelessReceiverProvider::monitor() {
    bool warnedMultiple = false;
    bool warnedOpen = false;
    while(!m_stop) {
        const QStringList paths = aulaReceiverPaths();
        if(paths.size() != 1) {
            setMonitorState({}, std::nullopt);
            if(paths.size() > 1 && !warnedMultiple)
                LOG_WARN("AULA receiver monitoring disabled: {} matching interfaces", paths.size());
            warnedMultiple = paths.size() > 1;
            if(waitToRetry())
                break;
            continue;
        }
        const QString path = paths.first();
        warnedMultiple = false;
        Handle device(CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()), GENERIC_READ,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                  FILE_FLAG_OVERLAPPED, nullptr));
        if(!device || device.get() == INVALID_HANDLE_VALUE) {
            if(!warnedOpen)
                LOG_WARN("AULA receiver open failed: {}", GetLastError());
            warnedOpen = true;
            setMonitorState({}, std::nullopt);
            if(waitToRetry())
                break;
            continue;
        }
        warnedOpen = false;
        Handle event(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        if(!event) {
            LOG_WARN("AULA receiver read event creation failed: {}", GetLastError());
            setMonitorState({}, std::nullopt);
            if(waitToRetry())
                break;
            continue;
        }
        LOG_INFO("AULA receiver monitoring started");
        setMonitorState(path, std::nullopt);
        auto nextInventoryCheck = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while(!m_stop) {
            if(std::chrono::steady_clock::now() >= nextInventoryCheck) {
                const QStringList current = aulaReceiverPaths();
                if(current.size() != 1 || current.first() != path)
                    break;
                nextInventoryCheck = std::chrono::steady_clock::now() + std::chrono::seconds(2);
            }
            QByteArray report(kAulaReportLength, '\0');
            OVERLAPPED operation{};
            operation.hEvent = event.get();
            ResetEvent(event.get());
            DWORD bytesRead = 0;
            if(!ReadFile(device.get(), report.data(), static_cast<DWORD>(report.size()), &bytesRead, &operation)) {
                const DWORD error = GetLastError();
                if(error != ERROR_IO_PENDING) {
                    LOG_WARN("AULA receiver read failed: {}", error);
                    break;
                }
                const DWORD wait = WaitForSingleObject(event.get(), 500);
                if(wait != WAIT_OBJECT_0) {
                    if(!CancelIoEx(device.get(), &operation) && GetLastError() != ERROR_NOT_FOUND)
                        LOG_WARN("AULA receiver read cancellation failed: {}", GetLastError());
                    const BOOL completed = GetOverlappedResult(device.get(), &operation, &bytesRead, TRUE);
                    if(wait == WAIT_TIMEOUT && !completed && GetLastError() == ERROR_OPERATION_ABORTED)
                        continue;
                    if(wait != WAIT_TIMEOUT || !completed) {
                        LOG_WARN("AULA receiver read wait failed: {}", GetLastError());
                        break;
                    }
                } else if(!GetOverlappedResult(device.get(), &operation, &bytesRead, FALSE)) {
                    LOG_WARN("AULA receiver read completion failed: {}", GetLastError());
                    break;
                }
            }
            report.truncate(static_cast<int>(bytesRead));
            const auto connected = aulaReceiverConnectionState(report);
            if(connected)
                setMonitorState(path, connected);
        }
        setMonitorState({}, std::nullopt);
        if(!m_stop && waitToRetry())
            break;
    }
}

QVector<BatteryDeviceInfo> WirelessReceiverProvider::poll() {
    QVector<BatteryDeviceInfo> result;
    QSet<QString> seenNames;
    QSet<quint16> polledVendors;
    QString monitoredPath;
    std::optional<bool> connected;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        monitoredPath = m_monitoredPath;
        connected = m_connected;
    }
    for(const mf::ReceiverProfile& profile : receiverProfiles()) {
        if(polledVendors.contains(profile.vendorId))
            continue;
        polledVendors.insert(profile.vendorId);
        appendReceivers(result, seenNames, profile.vendorId, monitoredPath, connected);
    }
    return result;
}
