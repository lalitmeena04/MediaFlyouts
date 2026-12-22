#pragma once

#include <QObject>
#include <QPointer>
#include <QSettings>
#include <QStringList>
#include <QTemporaryDir>
#include <QUrl>
#include <QVariantMap>

#include <memory>

#include "SettingsSchema.h"

class MonitorMapper;

class Settings : public QObject {
        Q_OBJECT
        Q_PROPERTY(bool hasPendingChanges READ hasPendingChanges NOTIFY changed)
        Q_PROPERTY(bool mediaFlyoutEnabled READ mediaFlyoutEnabled WRITE setMediaFlyoutEnabled NOTIFY changed)
        Q_PROPERTY(bool mediaFlyoutOnPlayback READ mediaFlyoutOnPlayback WRITE setMediaFlyoutOnPlayback NOTIFY changed)
        Q_PROPERTY(bool mediaFlyoutOnSeek READ mediaFlyoutOnSeek WRITE setMediaFlyoutOnSeek NOTIFY changed)
        Q_PROPERTY(bool seekbarEnabled READ seekbarEnabled WRITE setSeekbarEnabled NOTIFY changed)
        Q_PROPERTY(bool seekbarInteractive READ seekbarInteractive WRITE setSeekbarInteractive NOTIFY changed)
        Q_PROPERTY(bool mediaFlyoutAlwaysDisplay READ mediaFlyoutAlwaysDisplay WRITE setMediaFlyoutAlwaysDisplay NOTIFY
                       changed)
        Q_PROPERTY(bool centerTitleArtist READ centerTitleArtist WRITE setCenterTitleArtist NOTIFY changed)
        Q_PROPERTY(bool compactLayout READ compactLayout WRITE setCompactLayout NOTIFY changed)
        Q_PROPERTY(bool playerInfoEnabled READ playerInfoEnabled WRITE setPlayerInfoEnabled NOTIFY changed)
        Q_PROPERTY(bool repeatEnabled READ repeatEnabled WRITE setRepeatEnabled NOTIFY changed)
        Q_PROPERTY(bool shuffleEnabled READ shuffleEnabled WRITE setShuffleEnabled NOTIFY changed)
        Q_PROPERTY(bool volumeFlyoutEnabled READ volumeFlyoutEnabled WRITE setVolumeFlyoutEnabled NOTIFY changed)
        Q_PROPERTY(bool volumeFlyoutMixerEnabled READ volumeFlyoutMixerEnabled WRITE setVolumeFlyoutMixerEnabled NOTIFY
                       changed)
        Q_PROPERTY(bool overrideNativeOsd READ overrideNativeOsd WRITE setOverrideNativeOsd NOTIFY changed)
        Q_PROPERTY(bool lockKeysEnabled READ lockKeysEnabled WRITE setLockKeysEnabled NOTIFY changed)
        Q_PROPERTY(bool lockKeysCapsEnabled READ lockKeysCapsEnabled WRITE setLockKeysCapsEnabled NOTIFY changed)
        Q_PROPERTY(bool lockKeysNumEnabled READ lockKeysNumEnabled WRITE setLockKeysNumEnabled NOTIFY changed)
        Q_PROPERTY(bool lockKeysScrollEnabled READ lockKeysScrollEnabled WRITE setLockKeysScrollEnabled NOTIFY changed)
        Q_PROPERTY(bool lockKeysInsertEnabled READ lockKeysInsertEnabled WRITE setLockKeysInsertEnabled NOTIFY changed)
        Q_PROPERTY(bool lockKeysBoldUi READ lockKeysBoldUi WRITE setLockKeysBoldUi NOTIFY changed)
        Q_PROPERTY(int lockKeysDuration READ lockKeysDuration WRITE setLockKeysDuration NOTIFY changed)
        Q_PROPERTY(bool nextUpEnabled READ nextUpEnabled WRITE setNextUpEnabled NOTIFY changed)
        Q_PROPERTY(bool disableOnFullscreen READ disableOnFullscreen WRITE setDisableOnFullscreen NOTIFY changed)
        Q_PROPERTY(bool flyoutSwipeDismissEnabled READ flyoutSwipeDismissEnabled WRITE setFlyoutSwipeDismissEnabled NOTIFY
                       changed)
        Q_PROPERTY(bool launchOnStartup READ launchOnStartup WRITE setLaunchOnStartup NOTIFY changed)
        Q_PROPERTY(bool trayIconHidden READ trayIconHidden WRITE setTrayIconHidden NOTIFY changed)
        Q_PROPERTY(bool trayLeftClickShowsFlyout READ trayLeftClickShowsFlyout WRITE setTrayLeftClickShowsFlyout NOTIFY
                       changed)
        Q_PROPERTY(bool focusMode READ focusMode WRITE setFocusMode NOTIFY changed)
        Q_PROPERTY(bool reduceMotion READ reduceMotion WRITE setReduceMotion NOTIFY changed)
        Q_PROPERTY(bool taskbarWidgetEnabled READ taskbarWidgetEnabled WRITE setTaskbarWidgetEnabled NOTIFY changed)
        Q_PROPERTY(bool discordVoiceChannelEnabled READ discordVoiceChannelEnabled WRITE
                       setDiscordVoiceChannelEnabled NOTIFY changed)
        Q_PROPERTY(bool taskbarWidgetControlsEnabled READ taskbarWidgetControlsEnabled WRITE
                       setTaskbarWidgetControlsEnabled NOTIFY changed)
        Q_PROPERTY(int taskbarWidgetSize READ taskbarWidgetSize WRITE setTaskbarWidgetSize NOTIFY changed)
        Q_PROPERTY(QString shortcutPlayPause READ shortcutPlayPause WRITE setShortcutPlayPause NOTIFY changed)
        Q_PROPERTY(QString shortcutNext READ shortcutNext WRITE setShortcutNext NOTIFY changed)
        Q_PROPERTY(QString shortcutToggleMute READ shortcutToggleMute WRITE setShortcutToggleMute NOTIFY changed)
        Q_PROPERTY(QString shortcutOpenFlyout READ shortcutOpenFlyout WRITE setShortcutOpenFlyout NOTIFY changed)
        Q_PROPERTY(QString shortcutToggleWidget READ shortcutToggleWidget WRITE setShortcutToggleWidget NOTIFY changed)
        Q_PROPERTY(QString shortcutTogglePeripheralsWidget READ shortcutTogglePeripheralsWidget WRITE
                       setShortcutTogglePeripheralsWidget NOTIFY changed)
        Q_PROPERTY(QString shortcutToggleFocusMode READ shortcutToggleFocusMode WRITE setShortcutToggleFocusMode NOTIFY
                       changed)
        Q_PROPERTY(int flyoutPosition READ flyoutPosition WRITE setFlyoutPosition NOTIFY changed)
        Q_PROPERTY(bool flyoutPositionOverrideEnabled READ flyoutPositionOverrideEnabled WRITE
                       setFlyoutPositionOverrideEnabled NOTIFY changed)
        Q_PROPERTY(int mediaFlyoutPosition READ mediaFlyoutPosition WRITE setMediaFlyoutPosition NOTIFY changed)
        Q_PROPERTY(int lockKeysFlyoutPosition READ lockKeysFlyoutPosition WRITE setLockKeysFlyoutPosition NOTIFY changed)
        Q_PROPERTY(int flyoutMonitor READ flyoutMonitor WRITE setFlyoutMonitor NOTIFY changed)
        Q_PROPERTY(bool flyoutMonitorOverrideEnabled READ flyoutMonitorOverrideEnabled WRITE
                       setFlyoutMonitorOverrideEnabled NOTIFY changed)
        Q_PROPERTY(int volumeFlyoutPosition READ volumeFlyoutPosition WRITE setVolumeFlyoutPosition NOTIFY changed)
        Q_PROPERTY(int volumeFlyoutMonitor READ volumeFlyoutMonitor WRITE setVolumeFlyoutMonitor NOTIFY changed)
        Q_PROPERTY(int flyoutDuration READ flyoutDuration WRITE setFlyoutDuration NOTIFY changed)
        Q_PROPERTY(int flyoutAnimationSpeed READ flyoutAnimationSpeed WRITE setFlyoutAnimationSpeed NOTIFY changed)
        Q_PROPERTY(int flyoutAnimationMs READ flyoutAnimationMs NOTIFY changed)
        Q_PROPERTY(int flyoutAnimationEasingStyle READ flyoutAnimationEasingStyle WRITE setFlyoutAnimationEasingStyle
                       NOTIFY changed)
        Q_PROPERTY(int volumeFlyoutDuration READ volumeFlyoutDuration WRITE setVolumeFlyoutDuration NOTIFY changed)
        Q_PROPERTY(int nextUpDuration READ nextUpDuration WRITE setNextUpDuration NOTIFY changed)
        Q_PROPERTY(int nextUpStyle READ nextUpStyle WRITE setNextUpStyle NOTIFY changed)
        Q_PROPERTY(int taskbarWidgetOffset READ taskbarWidgetOffset WRITE setTaskbarWidgetOffset NOTIFY changed)
        Q_PROPERTY(int taskbarWidgetSide READ taskbarWidgetSide WRITE setTaskbarWidgetSide NOTIFY changed)
        Q_PROPERTY(int taskbarWidgetMonitor READ taskbarWidgetMonitor WRITE setTaskbarWidgetMonitor NOTIFY changed)
        Q_PROPERTY(int taskbarWidgetLayout READ taskbarWidgetLayout WRITE setTaskbarWidgetLayout NOTIFY changed)
        Q_PROPERTY(bool taskbarWidgetShowPauseOverlay READ taskbarWidgetShowPauseOverlay WRITE
                       setTaskbarWidgetShowPauseOverlay NOTIFY changed)
        Q_PROPERTY(bool taskbarWidgetScrollingEnabled READ taskbarWidgetScrollingEnabled WRITE
                       setTaskbarWidgetScrollingEnabled NOTIFY changed)
        Q_PROPERTY(bool taskbarWidgetAdaptiveColors READ taskbarWidgetAdaptiveColors WRITE
                       setTaskbarWidgetAdaptiveColors NOTIFY changed)
        Q_PROPERTY(bool taskbarWidgetPauseAllEnabled READ taskbarWidgetPauseAllEnabled WRITE
                       setTaskbarWidgetPauseAllEnabled NOTIFY changed)
        Q_PROPERTY(bool taskbarWidgetPlayAllEnabled READ taskbarWidgetPlayAllEnabled WRITE
                       setTaskbarWidgetPlayAllEnabled NOTIFY changed)
        Q_PROPERTY(bool taskbarVisualizerEnabled READ taskbarVisualizerEnabled WRITE setTaskbarVisualizerEnabled NOTIFY
                       changed)
        Q_PROPERTY(bool taskbarVisualizerCentered READ taskbarVisualizerCentered WRITE setTaskbarVisualizerCentered
                       NOTIFY changed)
        Q_PROPERTY(int visualizerStyle READ visualizerStyle WRITE setVisualizerStyle NOTIFY changed)
        Q_PROPERTY(int proIconStyle READ proIconStyle WRITE setProIconStyle NOTIFY changed)
        Q_PROPERTY(bool peripheralsWidgetEnabled READ peripheralsWidgetEnabled WRITE setPeripheralsWidgetEnabled
                       NOTIFY changed)
        Q_PROPERTY(bool peripheralsWidgetWiredEnabled READ peripheralsWidgetWiredEnabled WRITE
                       setPeripheralsWidgetWiredEnabled NOTIFY changed)
        Q_PROPERTY(bool peripheralsWidgetSeparatePages READ peripheralsWidgetSeparatePages WRITE
                       setPeripheralsWidgetSeparatePages NOTIFY changed)
        Q_PROPERTY(QStringList peripheralsWidgetExcluded READ peripheralsWidgetExcluded NOTIFY changed)
        Q_PROPERTY(QVariantMap peripheralNames READ peripheralNames NOTIFY changed)
        Q_PROPERTY(bool batteryRingUseAccent READ batteryRingUseAccent WRITE setBatteryRingUseAccent NOTIFY changed)
        Q_PROPERTY(bool peripheralFlyoutEnabled READ peripheralFlyoutEnabled WRITE setPeripheralFlyoutEnabled
                       NOTIFY changed)
        Q_PROPERTY(int peripheralFlyoutDuration READ peripheralFlyoutDuration WRITE setPeripheralFlyoutDuration
                       NOTIFY changed)
        Q_PROPERTY(int peripheralFlyoutPosition READ peripheralFlyoutPosition WRITE setPeripheralFlyoutPosition
                       NOTIFY changed)
        Q_PROPERTY(int peripheralFlyoutMonitor READ peripheralFlyoutMonitor WRITE setPeripheralFlyoutMonitor
                       NOTIFY changed)
        Q_PROPERTY(bool peripheralFlyoutOnConnect READ peripheralFlyoutOnConnect WRITE setPeripheralFlyoutOnConnect
                       NOTIFY changed)
        Q_PROPERTY(bool peripheralFlyoutOnDisconnect READ peripheralFlyoutOnDisconnect WRITE
                       setPeripheralFlyoutOnDisconnect NOTIFY changed)
        Q_PROPERTY(bool peripheralFlyoutOnLowBattery READ peripheralFlyoutOnLowBattery WRITE
                       setPeripheralFlyoutOnLowBattery NOTIFY changed)
        Q_PROPERTY(bool peripheralFlyoutOnCharging READ peripheralFlyoutOnCharging WRITE
                       setPeripheralFlyoutOnCharging NOTIFY changed)
        Q_PROPERTY(bool peripheralFlyoutOnWired READ peripheralFlyoutOnWired WRITE setPeripheralFlyoutOnWired
                       NOTIFY changed)
        Q_PROPERTY(bool peripheralLowBatteryToast READ peripheralLowBatteryToast WRITE setPeripheralLowBatteryToast
                       NOTIFY changed)
        Q_PROPERTY(bool chargerFlyoutEnabled READ chargerFlyoutEnabled WRITE setChargerFlyoutEnabled NOTIFY changed)
        Q_PROPERTY(bool chargerFlyoutOnPlug READ chargerFlyoutOnPlug WRITE setChargerFlyoutOnPlug NOTIFY changed)
        Q_PROPERTY(bool chargerFlyoutOnUnplug READ chargerFlyoutOnUnplug WRITE setChargerFlyoutOnUnplug NOTIFY changed)
        Q_PROPERTY(int chargerFlyoutDuration READ chargerFlyoutDuration WRITE setChargerFlyoutDuration NOTIFY changed)
        Q_PROPERTY(int chargerFlyoutPosition READ chargerFlyoutPosition WRITE setChargerFlyoutPosition NOTIFY changed)
        Q_PROPERTY(int chargerFlyoutMonitor READ chargerFlyoutMonitor WRITE setChargerFlyoutMonitor NOTIFY changed)
        Q_PROPERTY(bool onboardingCompleted READ onboardingCompleted WRITE setOnboardingCompleted NOTIFY changed)
        Q_PROPERTY(bool accentFromArt READ accentFromArt WRITE setAccentFromArt NOTIFY changed)
        Q_PROPERTY(bool accentFromArtAppWide READ accentFromArtAppWide WRITE setAccentFromArtAppWide NOTIFY changed)
        Q_PROPERTY(int accentMode READ accentMode WRITE setAccentMode NOTIFY changed)
        Q_PROPERTY(QString customAccent READ customAccent WRITE setCustomAccent NOTIFY changed)
        Q_PROPERTY(int appTheme READ appTheme WRITE setAppTheme NOTIFY changed)
        Q_PROPERTY(int filterMode READ filterMode WRITE setFilterMode NOTIFY changed)
        Q_PROPERTY(QStringList filterList READ filterList NOTIFY changed)
        Q_PROPERTY(bool autoCheckUpdates READ autoCheckUpdates WRITE setAutoCheckUpdates NOTIFY changed)
        Q_PROPERTY(QString skippedUpdateVersion READ skippedUpdateVersion WRITE setSkippedUpdateVersion NOTIFY changed)
        // Last app version that ran. Drives the "What's new" dialog after an update.
        Q_PROPERTY(QString lastSeenVersion READ lastSeenVersion WRITE setLastSeenVersion NOTIFY changed)
        // UI language code such as "de" or "pt_BR". Empty follows the system language.
        Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY changed)

    public:
        explicit Settings(QObject* parent = nullptr);
        void setMonitorMapper(MonitorMapper* monitors);

        Q_INVOKABLE bool exportTo(const QUrl& file) const;
        Q_INVOKABLE bool importFrom(const QUrl& file);
        Q_INVOKABLE int effectiveFlyoutMonitor(int position, int monitor) const;
        Q_INVOKABLE int effectiveFlyoutPosition(int position) const;
        Q_INVOKABLE QObject* createDraft();
        Q_INVOKABLE int saveDraft();
        Q_INVOKABLE void discardDraft();
        bool hasPendingChanges() const;
        // Drops every stored value and reloads the defaults. Onboarding stays completed.
        Q_INVOKABLE void resetToDefaults();
        Q_INVOKABLE QString configDir() const;

#define MF_DECLARE_BOOL_SETTING(name, setter, defaultValue) \
        bool name() const; \
        void setter(bool value);
        MF_BOOL_SETTINGS(MF_DECLARE_BOOL_SETTING)
#undef MF_DECLARE_BOOL_SETTING

#define MF_DECLARE_INT_SETTING(name, setter, defaultValue) \
        int name() const; \
        void setter(int value);
        MF_INT_SETTINGS(MF_DECLARE_INT_SETTING)
#undef MF_DECLARE_INT_SETTING

        int taskbarWidgetSize() const;
        int taskbarWidgetSide() const;
        int volumeFlyoutMonitor() const;
        int peripheralFlyoutMonitor() const;
        int chargerFlyoutMonitor() const;

        QString shortcutPlayPause() const;
        QString shortcutNext() const;
        QString shortcutToggleMute() const;
        QString shortcutOpenFlyout() const;
        QString shortcutToggleWidget() const;
        QString shortcutTogglePeripheralsWidget() const;
        QString shortcutToggleFocusMode() const;
        int flyoutAnimationMs() const;
        QStringList peripheralsWidgetExcluded() const;
        Q_INVOKABLE bool peripheralSelected(const QString& name) const;
        Q_INVOKABLE void setPeripheralSelected(const QString& name, bool selected);
        QVariantMap peripheralNames() const;
        Q_INVOKABLE QString peripheralDisplayName(const QString& name) const;
        Q_INVOKABLE QVariantList sortedPeripherals(const QVariantList& devices) const;
        Q_INVOKABLE void setPeripheralDisplayName(const QString& name, const QString& custom);
        QString customAccent() const;
        QStringList filterList() const;
        QString skippedUpdateVersion() const;
        QString lastSeenVersion() const;
        QString language() const;
        Q_INVOKABLE bool playerAllowed(const QString& player, const QString& displayName = QString()) const;

        void setTaskbarWidgetSize(int v);
        void setShortcutPlayPause(const QString& v);
        void setShortcutNext(const QString& v);
        void setShortcutToggleMute(const QString& v);
        void setShortcutOpenFlyout(const QString& v);
        void setShortcutToggleWidget(const QString& v);
        void setShortcutTogglePeripheralsWidget(const QString& v);
        void setShortcutToggleFocusMode(const QString& v);
        void setVolumeFlyoutMonitor(int v);
        void setTaskbarWidgetSide(int v);
        void setPeripheralFlyoutMonitor(int v);
        void setChargerFlyoutMonitor(int v);
        void setCustomAccent(const QString& v);
        void setSkippedUpdateVersion(const QString& v);
        void setLastSeenVersion(const QString& v);
        void setLanguage(const QString& v);
        Q_INVOKABLE void addFilterEntry(const QString& name);
        Q_INVOKABLE void removeFilterEntry(const QString& name);

    signals:
        void changed();

    private:
        Settings(const QString& fileName, QObject* parent);
        template <typename T>
        void assign(const char* key, T& field, const T& value);
        void assignString(const char* key, QString& field, const QString& v);
        void assignStringList(const char* key, QStringList& field, const QStringList& value);
        void assignSerializedMap(const char* key, QVariantMap& field, const QVariantMap& value);
        int resolvedMonitor(int index, const QString& id) const;
        void assignMonitor(const char* key, int& index, QString& id, int value);
        void bindMissingMonitorIdentities();
        void reload();

        std::unique_ptr<QTemporaryDir> m_draftDir;
        QPointer<Settings> m_liveSettings;
        QPointer<MonitorMapper> m_monitors;
        QVariantMap m_draftBaseline;
        QVariantMap m_draftImplicitValues;
        QSettings m_store;
        QString m_flyoutMonitorId;
        QString m_taskbarWidgetMonitorId;
        QString m_volumeFlyoutMonitorId;
        QString m_peripheralFlyoutMonitorId;
        QString m_chargerFlyoutMonitorId;
#define MF_DECLARE_BOOL_MEMBER(name, setter, defaultValue) bool m_##name;
        MF_BOOL_SETTINGS(MF_DECLARE_BOOL_MEMBER)
#undef MF_DECLARE_BOOL_MEMBER

#define MF_DECLARE_INT_MEMBER(name, setter, defaultValue) int m_##name;
        MF_INT_SETTINGS(MF_DECLARE_INT_MEMBER)
#undef MF_DECLARE_INT_MEMBER

        int m_taskbarWidgetSize;
        int m_taskbarWidgetSide;
        int m_volumeFlyoutMonitor;
        int m_peripheralFlyoutMonitor;
        int m_chargerFlyoutMonitor;

        QString m_shortcutPlayPause;
        QString m_shortcutNext;
        QString m_shortcutToggleMute;
        QString m_shortcutOpenFlyout;
        QString m_shortcutToggleWidget;
        QString m_shortcutTogglePeripheralsWidget;
        QString m_shortcutToggleFocusMode;
        QStringList m_peripheralsWidgetExcluded;
        QVariantMap m_peripheralNames;
        QString m_customAccent;
        QStringList m_filterList;
        QString m_skippedUpdateVersion;
        QString m_lastSeenVersion;
        QString m_language;
};
