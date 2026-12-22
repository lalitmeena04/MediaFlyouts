import QtQuick
import MediaFlyouts

QtObject {
    id: app
    property var liveSettings: settings

    property MediaFlyout flyout: MediaFlyout {
        onVisibleChanged: app.restack()
        onHeightChanged: app.restack()
        onWidthChanged: app.restack()
    }
    property VolumeFlyout volumeFlyout: VolumeFlyout {
        onVisibleChanged: app.restack()
        onHeightChanged: app.restack()
        onWidthChanged: app.restack()
    }
    property LockKeysFlyout lockKeysFlyout: LockKeysFlyout {
        onVisibleChanged: app.restack()
        onHeightChanged: app.restack()
        onWidthChanged: app.restack()
    }
    property PeripheralFlyout peripheralFlyout: PeripheralFlyout {
        onVisibleChanged: app.restack()
        onHeightChanged: app.restack()
        onWidthChanged: app.restack()
    }
    property ChargerFlyout chargerFlyout: ChargerFlyout {
        onVisibleChanged: app.restack()
        onHeightChanged: app.restack()
        onWidthChanged: app.restack()
    }
    property Dashboard dashboard: Dashboard {
        liveSettings: app.liveSettings
        discordControlsAvailable: discordWidget !== null && discordWidget.eligible
        onDiscordControlsRequested: discordWidget.openAccessibleControls(dashboard)
    }
    property VolumeMixerWindow volumeMixerWindow: VolumeMixerWindow {}
    property OnboardingWindow onboarding: OnboardingWindow {}
    property UpdateDialog updateDialog: UpdateDialog {}
    property WhatsNewDialog whatsNewDialog: WhatsNewDialog {}
    property TaskbarWidget taskbarWidget: TaskbarWidget {
        stack: widgetStack
        onActivated: flyout.showFlyout(true, false, "widget")
    }
    property PeripheralsWidget peripheralsWidget: PeripheralsWidget {
        mediaWidget: taskbarWidget
        stack: widgetStack
    }
    property WidgetStack widgetStack: WidgetStack {
        mediaWidget: app.taskbarWidget
        peripheralsWidget: app.peripheralsWidget
        discordWidget: app.discordWidget
    }
    property DiscordWidget discordWidget: DiscordWidget {
        stack: widgetStack
        mediaWidget: app.taskbarWidget
        peripheralsWidget: app.peripheralsWidget
    }

    Component.onCompleted: {
        if(!settings.onboardingCompleted)
            onboarding.show()
        else if(whatsNew.pending)
            whatsNewDialog.open()
    }

    property Connections _whatsNewConn: Connections {
        target: whatsNew
        function onShowRequested() {
            whatsNewDialog.open()
        }
    }

    property Connections mediaEvents: Connections {
        target: nowPlaying
        property int lastCount: nowPlaying.sessionCount
        property int lastIndex: nowPlaying.selectedSessionIndex
        function onActionInvoked(action) {
            log.event("Media.action", "action=" + action)
        }
        function onSessionsChanged() {
            if(lastCount !== nowPlaying.sessionCount || lastIndex !== nowPlaying.selectedSessionIndex) {
                lastCount = nowPlaying.sessionCount
                lastIndex = nowPlaying.selectedSessionIndex
                log.event("Media.sessions", "count=" + lastCount + " selected=" + lastIndex)
            }
        }
    }

    property Connections peripheralEvents: Connections {
        target: peripheralAlerts
        function onAlertsRaised() {
            if(peripheralAlerts.pending.length > 0) {
                var counts = {connected: 0, disconnected: 0, lowBattery: 0, veryLowBattery: 0,
                              chargingStarted: 0, chargingStopped: 0}
                for(var i = 0; i < peripheralAlerts.pending.length; ++i) {
                    var type = peripheralAlerts.pending[i].event
                    if(Object.prototype.hasOwnProperty.call(counts, type))
                        ++counts[type]
                }
                log.event("Peripherals.alerts", "connected=" + counts.connected + " disconnected=" + counts.disconnected
                    + " low=" + counts.lowBattery + " veryLow=" + counts.veryLowBattery
                    + " chargingStarted=" + counts.chargingStarted + " chargingStopped=" + counts.chargingStopped)
            }
        }
    }

    property Timer _updateTimer: Timer {
        interval: 4000
        running: settings.autoCheckUpdates
        onTriggered: updateChecker.check()
    }

    property Connections _updateConn: Connections {
        target: updateChecker
        function onUpdateFound(version) {
            if(version !== settings.skippedUpdateVersion)
                updateDialog.open()
        }
    }

    readonly property var flyoutStack: [flyout, volumeFlyout, lockKeysFlyout, peripheralFlyout, chargerFlyout]

    function positionIndexFor(f) {
        if(f === volumeFlyout)
            return settings.effectiveFlyoutPosition(settings.volumeFlyoutPosition)
        if(f === peripheralFlyout)
            return settings.effectiveFlyoutPosition(settings.peripheralFlyoutPosition)
        if(f === chargerFlyout)
            return settings.effectiveFlyoutPosition(settings.chargerFlyoutPosition)
        if(f === lockKeysFlyout)
            return settings.effectiveFlyoutPosition(settings.lockKeysFlyoutPosition)
        return settings.effectiveFlyoutPosition(settings.mediaFlyoutPosition)
    }
    function monitorFor(f) {
        if(f === volumeFlyout)
            return settings.volumeFlyoutMonitor
        if(f === peripheralFlyout)
            return settings.peripheralFlyoutMonitor
        if(f === chargerFlyout)
            return settings.chargerFlyoutMonitor
        return settings.flyoutMonitor
    }

    // Edge a flyout keeps when it resizes. 0 = left or top, 0.5 = center, 1 = right or bottom.
    function anchorFor(posIndex) {
        if(posIndex === 6)
            return Qt.point(0.5, 1)
        return Qt.point((posIndex % 3) / 2, posIndex <= 2 ? 0 : 1)
    }

    function restack() {
        var gap = 10
        var used = ({})

        for(var i = 0; i < flyoutStack.length; i++) {
            var f = flyoutStack[i]
            if(!f.visible) {
                f.positioned = false
                continue
            }

            var posIndex = positionIndexFor(f)
            var aboveWidget = posIndex === 6 // Dock above taskbar widget.
            var monitor = settings.effectiveFlyoutMonitor(posIndex, monitorFor(f))
            var key = posIndex + ":" + monitor
            var cumulative = used[key] || 0
            var topAligned = posIndex <= 2 // 0..2 are the top positions
            var edge = anchorFor(posIndex)
            f.anchorX = edge.x
            f.anchorY = edge.y

            if(aboveWidget) {
                var anchor = taskbar.widgetPosition(monitor, settings.taskbarWidgetSide,
                                                    settings.taskbarWidgetOffset, taskbarWidget.width,
                                                    taskbarWidget.height)
                var screen = monitors.geometry(monitor)
                var fx = anchor.x + (taskbarWidget.width - f.width) / 2
                fx = Math.max(screen.x + 8, Math.min(fx, screen.x + screen.width - f.width - 8))
                f.placeAt(fx, anchor.y - f.height - 12 - cumulative)
            } else {
                var p = placement.positionAt(f.width, f.height, posIndex, monitor)
                f.placeAt(p.x, topAligned ? (p.y + cumulative) : (p.y - cumulative))
            }
            used[key] = cumulative + f.height + gap
            f.positioned = true
        }
    }

    property Connections settingsConnection: Connections {
        target: settings
        property bool lastFocusMode: settings.focusMode
        function onChanged() {
            app.restack()
            if(settings.focusMode !== lastFocusMode)
                log.event("App.focus", "enabled=" + settings.focusMode)
            if(settings.focusMode && !lastFocusMode) {
                for(var i = 0; i < app.flyoutStack.length; i++)
                    app.flyoutStack[i].hideFlyout("focus-mode")
            }
            lastFocusMode = settings.focusMode
        }
    }

    property Connections shortcutConnection: Connections {
        target: globalShortcuts
        function onActionTriggered(action) {
            log.event("App.shortcut", "action=" + action)
            if(action === "openFlyout")
                flyout.showFlyout(true, false, "shortcut")
            else if(action === "toggleWidget")
                taskbarWidget.toggleVisibility()
            else if(action === "togglePeripheralsWidget")
                peripheralsWidget.toggleVisibility()
            else if(action === "toggleFocusMode")
                settings.focusMode = !settings.focusMode
        }
    }

    property Connections monitorConnection: Connections {
        target: monitors
        function onChanged() {
            log.debug("App: monitor layout changed, restacking " + flyoutStack.length + " flyouts")
            app.restack()
        }
    }

    property Connections trayConnection: Connections {
        target: tray

        function onOpenDashboardRequested() {
            log.event("App.tray", "action=dashboard")
            dashboard.show()
            dashboard.raise()
            dashboard.requestActivate()
        }

        function onShowFlyoutRequested() {
            log.event("App.tray", "action=flyout")
            flyout.showFlyout(true, false, "tray")
        }

        function onOpenMixerRequested() {
            log.event("App.tray", "action=mixer allowed=" + pro.mixerWindowAllowed)
            if(pro.mixerWindowAllowed)
                volumeMixerWindow.open()
            else
                dashboard.showPage("home")
        }

        function onReportBugRequested() {
            log.event("App.tray", "action=report")
            dashboard.showPage("about")
        }

        function onRestartRequested() {
            log.event("App.tray", "action=restart")
            dashboard.requestShutdown("restart")
        }

        function onQuitRequested() {
            log.event("App.tray", "action=quit")
            dashboard.requestShutdown("quit")
        }
    }

    property Connections instanceConnection: Connections {
        target: instance
        function onActivated() {
            log.event("App.instance", "activated trayHidden=" + settings.trayIconHidden)
            if(!settings.trayIconHidden)
                return
            dashboard.show()
            dashboard.raise()
            dashboard.requestActivate()
        }
    }
}
