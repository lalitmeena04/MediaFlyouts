#pragma once

#include <QObject>
#include <QString>

#include <memory>

class WindowsNotifications : public QObject {
    public:
        explicit WindowsNotifications(QObject* parent = nullptr);
        ~WindowsNotifications() override;

        bool initialize();
        bool notify(const QString& title, const QString& message);

        static QString toastXml(const QString& title, const QString& message);

    private:
        class State;
        std::unique_ptr<State> m_state;
};
