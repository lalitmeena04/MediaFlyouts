#pragma once

#include <QList>
#include <QObject>
#include <QString>

#include <memory>

class QAction;
class QSystemTrayIcon;
class QMenu;
class QTimer;
class Settings;
class Capabilities;
#ifdef Q_OS_WIN
class WindowsNotifications;
#endif

class TrayController : public QObject {
        Q_OBJECT

    public:
        explicit TrayController(const QString& iconFamily, Settings* settings, QObject* parent = nullptr);
        ~TrayController() override;

        void show();
        void notify(const QString& title, const QString& message);
#ifdef Q_OS_WIN
        void initializeNotifications();
#endif
        void trackCapabilities(Capabilities* capabilities);
        Q_INVOKABLE void quitApplication();

    public slots:
        void refreshIcon();
        // Swaps the tray icon, e.g. to the Pro mark for a licence holder.
        void setIconResource(const QString& resource);
        // Re-applies menu and tooltip text after a language switch.
        void retranslate();

    signals:
        void openDashboardRequested();
        void showFlyoutRequested();
        void openMixerRequested();
        void reportBugRequested();
        void restartRequested();
        void quitRequested();

    private:
        void applyVisibility();
        void applyToolTip();

        QSystemTrayIcon* m_tray = nullptr;
        QMenu* m_menu = nullptr;
        QString m_iconFamily;
        Settings* m_settings = nullptr;
        Capabilities* m_capabilities = nullptr;
        QTimer* m_singleClickTimer = nullptr;
        QList<QAction*> m_actions;
        QString m_iconResource;
#ifdef Q_OS_WIN
        std::unique_ptr<WindowsNotifications> m_notifications;
#endif
};
