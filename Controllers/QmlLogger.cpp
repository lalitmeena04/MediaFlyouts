#include "QmlLogger.h"

#include "Logging.h"

QmlLogger::QmlLogger(QObject* parent) : QObject(parent) {
    m_eventTimer.setInterval(60000);
    m_eventTimer.setSingleShot(true);
    connect(&m_eventTimer, &QTimer::timeout, this, &QmlLogger::flushEvents);
}

QmlLogger::~QmlLogger() {
    flushEvents();
}

void QmlLogger::debug(const QString& message) const {
    LOG_DEBUG("[qml] {}", message.toStdString());
}

void QmlLogger::info(const QString& message) const {
    LOG_INFO("[qml] {}", message.toStdString());
}

void QmlLogger::warn(const QString& message) const {
    LOG_WARN("[qml] {}", message.toStdString());
}

void QmlLogger::error(const QString& message) const {
    LOG_ERROR("[qml] {}", message.toStdString());
}

void QmlLogger::event(const QString& category, const QString& message) {
    constexpr int kMaxEventsPerMinute = 20;
    if(!m_eventTimer.isActive())
        m_eventTimer.start();
    EventCounts& counts = m_events[category];
    if(counts.logged >= kMaxEventsPerMinute) {
        ++counts.suppressed;
        if(counts.suppressed == 1)
            LOG_INFO("[event] {}: further events suppressed until the next interval", category.toStdString());
        return;
    }
    ++counts.logged;
    LOG_INFO("[event] {}: {}", category.toStdString(), message.toStdString());
}

void QmlLogger::flushEvents() {
    m_eventTimer.stop();
    for(auto it = m_events.cbegin(); it != m_events.cend(); ++it) {
        if(it->suppressed > 0)
            LOG_INFO("[event] {}: suppressed {} additional events", it.key().toStdString(), it->suppressed);
    }
    m_events.clear();
}
