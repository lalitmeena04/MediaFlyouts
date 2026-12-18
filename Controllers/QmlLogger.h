#pragma once

#include <QObject>
#include <QHash>
#include <QString>
#include <QTimer>

class QmlLogger : public QObject {
        Q_OBJECT

    public:
        explicit QmlLogger(QObject* parent = nullptr);
        ~QmlLogger() override;

        Q_INVOKABLE void debug(const QString& message) const;
        Q_INVOKABLE void info(const QString& message) const;
        Q_INVOKABLE void warn(const QString& message) const;
        Q_INVOKABLE void error(const QString& message) const;
        Q_INVOKABLE void event(const QString& category, const QString& message);

    private slots:
        void flushEvents();

    private:
        struct EventCounts {
                int logged = 0;
                int suppressed = 0;
        };
        QHash<QString, EventCounts> m_events;
        QTimer m_eventTimer;
};
