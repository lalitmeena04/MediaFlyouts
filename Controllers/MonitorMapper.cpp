#include "MonitorMapper.h"

#include <cstdint>

#include <QGuiApplication>
#include <QScreen>
#include <QSet>

#ifdef Q_OS_WIN
#include <QtGui/qscreen_platform.h>
#include <windows.h>
#endif

#include "Logging.h"

namespace {

// Ask Qt for the native monitor. Skip name or size matching, which
// breaks when QScreen::name() is the model string or monitors are twins.
void fillNative(MonitorEntry& entry) {
#ifdef Q_OS_WIN
    auto* native = entry.screen->nativeInterface<QNativeInterface::QWindowsScreen>();
    HMONITOR handle = native ? native->handle() : nullptr;
    entry.nativeHandle = handle;

    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if(handle && GetMonitorInfoW(handle, reinterpret_cast<MONITORINFO*>(&info))) {
        const RECT& r = info.rcMonitor;
        entry.nativeRect = QRect(r.left, r.top, r.right - r.left, r.bottom - r.top);
        DISPLAY_DEVICEW device{};
        device.cb = sizeof(device);
        if(EnumDisplayDevicesW(info.szDevice, 0, &device, EDD_GET_DEVICE_INTERFACE_NAME)
           && device.DeviceID[0] != L'\0')
            entry.stableId = QString::fromWCharArray(device.DeviceID).toCaseFolded();
        else
            LOG_WARN("monitor: cannot find stable identity for {}", entry.name.toStdString());
        return;
    }
    LOG_WARN("monitor: cannot resolve native monitor for {}", entry.name.toStdString());
#endif
    // Qt keeps a screen origin equal in native and logical space.
    entry.nativeRect = QRect(entry.logicalRect.topLeft(), entry.logicalRect.size() * entry.devicePixelRatio);
}

} // namespace

MonitorMapper::MonitorMapper(QObject* parent, int coalesceMs) : QObject(parent) {
    m_coalesce.setSingleShot(true);
    m_coalesce.setInterval(coalesceMs);
    connect(&m_coalesce, &QTimer::timeout, this, [this] {
        m_dirty = true;
        LOG_DEBUG("monitor layout changed; notifying listeners ({} monitors)", count());
        emit changed();
    });

    if(QGuiApplication* app = qGuiApp) {
#ifdef Q_OS_WIN
        app->installNativeEventFilter(this);
#endif
        connect(app, &QGuiApplication::screenAdded, this, [this](QScreen* screen) {
            watchScreen(screen);
            refresh();
        });
        connect(app, &QGuiApplication::screenRemoved, this, &MonitorMapper::refresh);
        connect(app, &QGuiApplication::primaryScreenChanged, this, &MonitorMapper::refresh);
        for(QScreen* screen : QGuiApplication::screens())
            watchScreen(screen);
    }
}

MonitorMapper::MonitorMapper(std::function<QList<MonitorEntry>()> enumerate, QObject* parent, int coalesceMs)
    : MonitorMapper(parent, coalesceMs) {
    m_enumerate = std::move(enumerate);
}

MonitorMapper::~MonitorMapper() {
#ifdef Q_OS_WIN
    if(qGuiApp)
        qGuiApp->removeNativeEventFilter(this);
#endif
}

#ifdef Q_OS_WIN
bool MonitorMapper::nativeEventFilter(const QByteArray& eventType, void* message, qintptr*) {
    if((eventType == "windows_generic_MSG" || eventType == "windows_dispatcher_MSG")
       && message && static_cast<const MSG*>(message)->message == WM_DISPLAYCHANGE)
        refresh();
    return false;
}
#endif

void MonitorMapper::watchScreen(QScreen* screen) {
    connect(screen, &QScreen::geometryChanged, this, &MonitorMapper::refresh);
    connect(screen, &QScreen::availableGeometryChanged, this, &MonitorMapper::refresh);
    connect(screen, &QScreen::virtualGeometryChanged, this, &MonitorMapper::refresh);
    connect(screen, &QScreen::logicalDotsPerInchChanged, this, &MonitorMapper::refresh);
    connect(screen, &QScreen::physicalDotsPerInchChanged, this, &MonitorMapper::refresh);
}

void MonitorMapper::refresh() {
    m_dirty = true;
    m_coalesce.start();
}

void MonitorMapper::rebuildIfDirty() const {
    if(!m_dirty)
        return;
    m_dirty = false;
    m_entries.clear();

    if(m_enumerate) {
        m_entries = m_enumerate();
        for(int i = 0; i < m_entries.size(); ++i)
            m_entries[i].index = i;
        return;
    }

    const QList<QScreen*> screens = QGuiApplication::screens();
    const QScreen* primary = QGuiApplication::primaryScreen();
    for(int i = 0; i < screens.size(); ++i) {
        MonitorEntry entry;
        entry.index = i;
        entry.screen = screens.at(i);
        entry.name = entry.screen->name();
        entry.logicalRect = entry.screen->geometry();
        entry.availableRect = entry.screen->availableGeometry();
        entry.devicePixelRatio = entry.screen->devicePixelRatio() > 0 ? entry.screen->devicePixelRatio() : 1.0;
        entry.primary = entry.screen == primary;
        fillNative(entry);
#ifndef Q_OS_WIN
        if(!entry.screen->serialNumber().isEmpty())
            entry.stableId = entry.screen->manufacturer() + QLatin1Char('|') + entry.screen->model()
                + QLatin1Char('|') + entry.screen->serialNumber();
#endif
        m_entries.append(entry);

        LOG_DEBUG("monitor {} '{}' logical=({},{} {}x{}) available=({},{} {}x{}) native=({},{} {}x{}) dpr={} "
                  "handle={:#x} primary={}",
                  i, entry.screen->name().toStdString(), entry.logicalRect.x(), entry.logicalRect.y(),
                  entry.logicalRect.width(), entry.logicalRect.height(), entry.availableRect.x(),
                  entry.availableRect.y(), entry.availableRect.width(), entry.availableRect.height(),
                  entry.nativeRect.x(), entry.nativeRect.y(), entry.nativeRect.width(), entry.nativeRect.height(),
                  entry.devicePixelRatio, reinterpret_cast<std::uintptr_t>(entry.nativeHandle), entry.primary);
    }
    QSet<QString> duplicates;
    QSet<QString> seen;
    for(const MonitorEntry& entry : m_entries) {
        if(entry.stableId.isEmpty())
            continue;
        if(seen.contains(entry.stableId))
            duplicates.insert(entry.stableId);
        seen.insert(entry.stableId);
    }
    for(MonitorEntry& entry : m_entries) {
        if(duplicates.contains(entry.stableId)) {
            LOG_WARN("monitor: ambiguous identity for {}", entry.name.toStdString());
            entry.stableId.clear();
        }
    }
}

int MonitorMapper::count() const {
    rebuildIfDirty();
    return m_entries.size();
}

QStringList MonitorMapper::names() const {
    rebuildIfDirty();
    QStringList names;
    for(const MonitorEntry& entry : m_entries) {
        // Native resolution. Same as Windows display settings. Stable across scale changes.
        names << QStringLiteral("%1. %2 (%3x%4)")
                     .arg(entry.index + 1)
                     .arg(entry.name)
                     .arg(entry.nativeRect.width())
                     .arg(entry.nativeRect.height());
    }
    return names;
}

QString MonitorMapper::idAt(int index) const {
    rebuildIfDirty();
    return index >= 0 && index < m_entries.size() ? m_entries.at(index).stableId : QString();
}

int MonitorMapper::indexOfId(const QString& id) const {
    rebuildIfDirty();
    if(id.isEmpty())
        return -1;
    for(int i = 0; i < m_entries.size(); ++i)
        if(m_entries.at(i).stableId == id)
            return i;
    return -1;
}

int MonitorMapper::clampIndex(int index) const {
    rebuildIfDirty();
    if(index < 0 || index >= m_entries.size())
        return 0;
    return index;
}

const MonitorEntry* MonitorMapper::entry(int index) const {
    rebuildIfDirty();
    if(m_entries.isEmpty())
        return nullptr;
    return &m_entries.at(clampIndex(index));
}

QRect MonitorMapper::geometry(int index) const {
    const MonitorEntry* e = entry(index);
    return e ? e->logicalRect : QRect();
}

QRect MonitorMapper::availableGeometry(int index) const {
    const MonitorEntry* e = entry(index);
    return e ? e->availableRect : QRect();
}

QRect MonitorMapper::toLogical(const MonitorEntry& monitor, const QRect& nativeRect) {
    if(nativeRect.isNull())
        return QRect();
    const qreal dpr = monitor.devicePixelRatio > 0 ? monitor.devicePixelRatio : 1.0;
    return QRect(monitor.logicalRect.left() + qRound((nativeRect.left() - monitor.nativeRect.left()) / dpr),
                 monitor.logicalRect.top() + qRound((nativeRect.top() - monitor.nativeRect.top()) / dpr),
                 qRound(nativeRect.width() / dpr), qRound(nativeRect.height() / dpr));
}
