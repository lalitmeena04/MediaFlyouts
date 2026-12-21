#pragma once

#define MF_BOOL_SETTINGS(X) \
    X(mediaFlyoutEnabled, setMediaFlyoutEnabled, true) \
    X(mediaFlyoutOnPlayback, setMediaFlyoutOnPlayback, true) \
    X(mediaFlyoutOnSeek, setMediaFlyoutOnSeek, false) \
    X(seekbarEnabled, setSeekbarEnabled, true) \
    X(seekbarInteractive, setSeekbarInteractive, true) \
    X(mediaFlyoutAlwaysDisplay, setMediaFlyoutAlwaysDisplay, false) \
    X(centerTitleArtist, setCenterTitleArtist, false) \
    X(compactLayout, setCompactLayout, false) \
    X(playerInfoEnabled, setPlayerInfoEnabled, true) \
    X(repeatEnabled, setRepeatEnabled, true) \
    X(shuffleEnabled, setShuffleEnabled, true) \
    X(volumeFlyoutEnabled, setVolumeFlyoutEnabled, true) \
    X(volumeFlyoutMixerEnabled, setVolumeFlyoutMixerEnabled, false) \
    X(overrideNativeOsd, setOverrideNativeOsd, true) \
    X(lockKeysEnabled, setLockKeysEnabled, true) \
    X(lockKeysCapsEnabled, setLockKeysCapsEnabled, true) \
    X(lockKeysNumEnabled, setLockKeysNumEnabled, true) \
    X(lockKeysScrollEnabled, setLockKeysScrollEnabled, true) \
    X(lockKeysInsertEnabled, setLockKeysInsertEnabled, false) \
    X(lockKeysBoldUi, setLockKeysBoldUi, true) \
    X(nextUpEnabled, setNextUpEnabled, true) \
    X(disableOnFullscreen, setDisableOnFullscreen, true) \
    X(flyoutSwipeDismissEnabled, setFlyoutSwipeDismissEnabled, true) \
    X(launchOnStartup, setLaunchOnStartup, true) \
    X(trayIconHidden, setTrayIconHidden, false) \
    X(trayLeftClickShowsFlyout, setTrayLeftClickShowsFlyout, true) \
    X(focusMode, setFocusMode, false) \
    X(reduceMotion, setReduceMotion, systemPrefersReducedMotion()) \
    X(taskbarWidgetEnabled, setTaskbarWidgetEnabled, true) \
    X(discordVoiceChannelEnabled, setDiscordVoiceChannelEnabled, false) \
    X(taskbarWidgetControlsEnabled, setTaskbarWidgetControlsEnabled, true) \
    X(flyoutPositionOverrideEnabled, setFlyoutPositionOverrideEnabled, false) \
    X(flyoutMonitorOverrideEnabled, setFlyoutMonitorOverrideEnabled, false) \
    X(taskbarWidgetShowPauseOverlay, setTaskbarWidgetShowPauseOverlay, true) \
    X(taskbarWidgetScrollingEnabled, setTaskbarWidgetScrollingEnabled, true) \
    X(taskbarWidgetAdaptiveColors, setTaskbarWidgetAdaptiveColors, true) \
    X(taskbarWidgetPauseAllEnabled, setTaskbarWidgetPauseAllEnabled, false) \
    X(taskbarWidgetPlayAllEnabled, setTaskbarWidgetPlayAllEnabled, true) \
    X(taskbarVisualizerEnabled, setTaskbarVisualizerEnabled, false) \
    X(taskbarVisualizerCentered, setTaskbarVisualizerCentered, true) \
    X(peripheralsWidgetEnabled, setPeripheralsWidgetEnabled, false) \
    X(peripheralsWidgetWiredEnabled, setPeripheralsWidgetWiredEnabled, false) \
    X(peripheralsWidgetSeparatePages, setPeripheralsWidgetSeparatePages, false) \
    X(batteryRingUseAccent, setBatteryRingUseAccent, false) \
    X(peripheralFlyoutEnabled, setPeripheralFlyoutEnabled, false) \
    X(peripheralFlyoutOnConnect, setPeripheralFlyoutOnConnect, true) \
    X(peripheralFlyoutOnDisconnect, setPeripheralFlyoutOnDisconnect, true) \
    X(peripheralFlyoutOnLowBattery, setPeripheralFlyoutOnLowBattery, true) \
    X(peripheralFlyoutOnCharging, setPeripheralFlyoutOnCharging, false) \
    X(peripheralFlyoutOnWired, setPeripheralFlyoutOnWired, false) \
    X(peripheralLowBatteryToast, setPeripheralLowBatteryToast, true) \
    X(chargerFlyoutEnabled, setChargerFlyoutEnabled, false) \
    X(chargerFlyoutOnPlug, setChargerFlyoutOnPlug, true) \
    X(chargerFlyoutOnUnplug, setChargerFlyoutOnUnplug, true) \
    X(onboardingCompleted, setOnboardingCompleted, false) \
    X(accentFromArt, setAccentFromArt, false) \
    X(accentFromArtAppWide, setAccentFromArtAppWide, true) \
    X(autoCheckUpdates, setAutoCheckUpdates, false)

#define MF_INT_SETTINGS(X) \
    X(flyoutPosition, setFlyoutPosition, 4) \
    MF_OTHER_INT_SETTINGS(X)

#define MF_OTHER_INT_SETTINGS(X) \
    X(lockKeysDuration, setLockKeysDuration, 2000) \
    X(mediaFlyoutPosition, setMediaFlyoutPosition, -1) \
    X(lockKeysFlyoutPosition, setLockKeysFlyoutPosition, -1) \
    X(flyoutMonitor, setFlyoutMonitor, 0) \
    X(volumeFlyoutPosition, setVolumeFlyoutPosition, 4) \
    X(flyoutDuration, setFlyoutDuration, 4500) \
    X(flyoutAnimationSpeed, setFlyoutAnimationSpeed, 2) \
    X(flyoutAnimationEasingStyle, setFlyoutAnimationEasingStyle, 3) \
    X(volumeFlyoutDuration, setVolumeFlyoutDuration, 1800) \
    X(nextUpDuration, setNextUpDuration, 2000) \
    X(nextUpStyle, setNextUpStyle, 0) \
    X(taskbarWidgetOffset, setTaskbarWidgetOffset, 0) \
    X(taskbarWidgetMonitor, setTaskbarWidgetMonitor, 0) \
    X(taskbarWidgetLayout, setTaskbarWidgetLayout, 0) \
    X(visualizerStyle, setVisualizerStyle, 0) \
    X(proIconStyle, setProIconStyle, 0) \
    X(peripheralFlyoutDuration, setPeripheralFlyoutDuration, 3000) \
    X(peripheralFlyoutPosition, setPeripheralFlyoutPosition, 4) \
    X(chargerFlyoutDuration, setChargerFlyoutDuration, 3000) \
    X(chargerFlyoutPosition, setChargerFlyoutPosition, 4) \
    X(accentMode, setAccentMode, 0) \
    X(appTheme, setAppTheme, 0) \
    X(filterMode, setFilterMode, 0)
