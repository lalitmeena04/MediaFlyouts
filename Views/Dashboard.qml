import QtQuick
import QtQuick.Window
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import MediaFlyouts

Window {
    id: dash
    width: 920
    height: 620
    minimumWidth: 760
    minimumHeight: 480
    visible: false
    title: "MediaFlyouts"
    color: theme.window
    palette: ThemePalette {}

    property var liveSettings
    property var draftSettings: null
    readonly property var settings: draftSettings || liveSettings
    property string settingsError: ""
    property string closeAction: "close"
    readonly property bool hasPendingChanges: draftSettings !== null && draftSettings.hasPendingChanges

    readonly property var flyoutPositionOptions: [qsTr("Top left"), qsTr("Top center"), qsTr("Top right"),
        qsTr("Bottom left"), qsTr("Bottom center"), qsTr("Bottom right"), qsTr("Above taskbar widget")]
    readonly property bool individualMonitorTargets: effectivePosition(settings.volumeFlyoutPosition) !== 6
        || effectivePosition(settings.peripheralFlyoutPosition) !== 6
        || effectivePosition(settings.chargerFlyoutPosition) !== 6
    readonly property bool commonMonitorTargets: effectivePosition(settings.mediaFlyoutPosition) !== 6
        || effectivePosition(settings.lockKeysFlyoutPosition) !== 6
        || (settings.flyoutMonitorOverrideEnabled && individualMonitorTargets)

    function effectivePosition(position) {
        return settings.flyoutPositionOverrideEnabled || position < 0 ? settings.flyoutPosition : position
    }

    function applyChrome() {
        windowEffects.setDarkFrame(dash, theme.dark)
    }
    Component.onCompleted: applyChrome()
    onVisibleChanged: {
        log.event("Dashboard.visibility", "visible=" + visible)
        if(visible) {
            applyChrome()
            if(!draftSettings) {
                draftSettings = liveSettings.createDraft()
                if(!draftSettings) {
                    settingsError = qsTr("Could not open settings for editing. Close and reopen the dashboard to try again.")
                    settingsErrorDialog.open()
                }
            }
        }
    }
    property Connections _chromeThemeConn: Connections {
        target: theme
        function onChanged() { dash.applyChrome() }
    }

    property int currentIndex: 0
    property int browserIndex: 0
    property string userGuideContent: ""
    property bool discordControlsAvailable: false
    signal discordControlsRequested()
    readonly property var browserIds: ["chrome", "msedge", "firefox", "brave"]
    component DiscordAction: Button {
        id: action
        property string glyph: ""
        property bool primary: false
        padding: 11
        leftPadding: 14
        rightPadding: 14
        implicitHeight: 38
        implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
        background: Rectangle {
            radius: 7
            color: action.down || action.hovered ? theme.cardHover
                : (action.primary ? theme.accentBadge : "transparent")
            border.color: action.visualFocus ? theme.accentSoft : theme.border
            border.width: 1
            Behavior on color { ColorAnimation { duration: Anim.hoverMs } }
        }
        contentItem: Row {
            spacing: 8
            IconLabel {
                anchors.verticalCenter: parent.verticalCenter
                glyph: action.glyph
                size: 15
                color: action.enabled ? theme.textPrimary : theme.textSecondary
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: action.text
                font.pixelSize: 12
                font.weight: action.primary ? Font.DemiBold : Font.Normal
                color: action.enabled ? theme.textPrimary : theme.textSecondary
            }
        }
    }
    onCurrentIndexChanged: {
        log.event("Dashboard.page", "index=" + currentIndex)
        pageScroll.contentItem.contentY = 0
    }
    // Pages are found by their stable key, not their translated name.
    function showPage(key) {
        for(var i = 0; i < pages.length; i++) {
            if(pages[i].key === key) {
                currentIndex = i
                break
            }
        }
        show()
        raise()
        requestActivate()
    }
    function openSettings(page, section) {
        currentIndex = page
        if(page !== 1 || !section) {
            pageScroll.contentItem.contentY = 0
            return
        }
        var sections = {
            "media": mediaFlyoutSection,
            "volume": volumeFlyoutSection,
            "lockKeys": lockKeysFlyoutSection,
            "peripheral": peripheralFlyoutSection,
            "charger": chargerFlyoutSection
        }
        var target = sections[section]
        if(!target) {
            console.warn("Unknown flyout settings section:", section)
            return
        }
        target.expanded = true
        Qt.callLater(function() {
            flyoutsPage.forceLayout()
            pageContent.forceLayout()
            var top = target.mapToItem(pageContent, 0, 0).y
            pageScroll.contentItem.contentY = Math.max(0, Math.min(top,
                pageScroll.contentItem.contentHeight - pageScroll.availableHeight))
        })
    }
    function showUserGuide() {
        userGuideContent = userGuideText
        if(userGuideContent === "") {
            console.warn("Could not load the bundled user guide.")
            userGuideContent = qsTr("Could not load the user guide.")
        }
        userGuideDialog.open()
    }
    readonly property var wirelessDevices: alphabeticalDevices.filter(function(device) {
        return device.connectionKind !== "usb"
    })
    readonly property var wiredDevices: alphabeticalDevices.filter(function(device) {
        return device.connectionKind === "usb"
    })
    readonly property var shownDevices: {
        var excluded = settings.peripheralsWidgetExcluded
        return alphabeticalDevices.filter(function(device) {
            return excluded.indexOf(device.name) === -1
        })
    }
    readonly property var alphabeticalDevices: {
        var names = settings.peripheralNames
        return settings.sortedPeripherals(batteryStatus.devices)
    }
    readonly property var peripheralSections: [
        { "label": qsTr("2.4 GHz"), "devices": shownDevices.filter(function(device) {
            return device.connectionKind === "wireless"
        }) },
        { "label": qsTr("Bluetooth"), "devices": shownDevices.filter(function(device) {
            return device.connectionKind === "bluetooth" || device.connectionKind === "ble"
        }) },
        { "label": qsTr("Wired"), "devices": shownDevices.filter(function(device) {
            return device.connectionKind === "usb"
        }) }
    ].filter(function(section) { return section.devices.length > 0 })
    readonly property var pages: [
        { "icon": Fluent.home,      "key": "home",        "name": qsTr("Home"),         "desc": qsTr("Overview of MediaFlyouts and what's currently playing.") },
        { "icon": Fluent.play,      "key": "flyouts",     "name": qsTr("Flyouts"), "desc": qsTr("Configure media, volume, lock-key, peripheral and charger flyouts.") },
        { "icon": Fluent.musicNote, "key": "taskbarWidget", "name": qsTr("Taskbar Widget"), "desc": qsTr("Configure the media and peripheral widgets docked on the taskbar.") },
        { "icon": Fluent.filter,    "key": "filtering",   "name": qsTr("App Filtering"), "desc": qsTr("Choose which media apps are allowed to show flyouts.") },
        { "icon": Fluent.settings,  "key": "additional",  "name": qsTr("Additional Settings"), "desc": qsTr("Language, theme, accent, startup, tray and settings backup.") },
        { "icon": Fluent.flash,     "key": "support",     "name": qsTr("Support"),      "desc": qsTr("Say thanks with a donation.") },
        { "icon": Fluent.info,      "key": "about",       "name": qsTr("About"),        "desc": qsTr("App info, updates and error reports.") }
    ]

    readonly property var searchIndex: [
        { "label": qsTr("Seekbar"), "page": 1, "section": "media" }, { "label": qsTr("Interactive seekbar"), "page": 1, "section": "media" },
        { "label": qsTr("Compact layout"), "page": 1, "section": "media" }, { "label": qsTr("Center title and artist"), "page": 1, "section": "media" },
        { "label": qsTr("Always display"), "page": 1, "section": "media" }, { "label": qsTr("Show player name"), "page": 1, "section": "media" },
        { "label": qsTr("Accent from album art"), "page": 1, "section": "media" }, { "label": qsTr("Apply accent app-wide"), "page": 1, "section": "media" }, { "label": qsTr("Repeat button"), "page": 1, "section": "media" },
        { "label": qsTr("Browser artwork"), "page": 2 },
        { "label": qsTr("Shuffle button"), "page": 1, "section": "media" }, { "label": qsTr("Now Playing flyout"), "page": 1, "section": "media" },
        { "label": qsTr("Hide during fullscreen"), "page": 1 }, { "label": qsTr("Flyout position"), "page": 1 },
        { "label": qsTr("Monitor"), "page": 1 }, { "label": qsTr("Flyout duration"), "page": 1, "section": "media" },
        { "label": qsTr("Animation speed"), "page": 1 }, { "label": qsTr("Animation easing"), "page": 1 },
        { "label": qsTr("Volume flyout"), "page": 1, "section": "volume" }, { "label": qsTr("Override native OSD"), "page": 1, "section": "volume" },
        { "label": qsTr("Volume flyout duration"), "page": 1, "section": "volume" }, { "label": qsTr("Lock keys flyout"), "page": 1, "section": "lockKeys" },
        { "label": qsTr("Caps lock"), "page": 1, "section": "lockKeys" }, { "label": qsTr("Num lock"), "page": 1, "section": "lockKeys" },
        { "label": qsTr("Scroll lock"), "page": 1, "section": "lockKeys" }, { "label": qsTr("Insert key"), "page": 1, "section": "lockKeys" },
        { "label": qsTr("Bold indicator text"), "page": 1, "section": "lockKeys" }, { "label": qsTr("Lock keys duration"), "page": 1, "section": "lockKeys" },
        { "label": qsTr("Media widget"), "page": 2 }, { "label": qsTr("Widget controls"), "page": 2 },
        { "label": qsTr("Discord Widget"), "page": 2 }, { "label": qsTr("Discord voice channel"), "page": 2 },
        { "label": qsTr("Widget alignment"), "page": 2 }, { "label": qsTr("Widget offset"), "page": 2 },
        { "label": qsTr("Widget layout"), "page": 2 }, { "label": qsTr("Stack"), "page": 2 },
        { "label": qsTr("Peripheral pages"), "page": 2 },
        { "label": qsTr("Widget size"), "page": 2 },
        { "label": qsTr("Pause overlay"), "page": 2 }, { "label": qsTr("Scroll long titles"), "page": 2 },
        { "label": qsTr("Audio visualizer"), "page": 2 },
        { "label": qsTr("Peripheral flyout"), "page": 1, "section": "peripheral" }, { "label": qsTr("Low battery warning"), "page": 1, "section": "peripheral" },
        { "label": qsTr("Wired devices"), "page": 1, "section": "peripheral" },
        { "label": qsTr("Charger flyout"), "page": 1, "section": "charger" }, { "label": qsTr("On plug in"), "page": 1, "section": "charger" },
        { "label": qsTr("On unplug"), "page": 1, "section": "charger" }, { "label": qsTr("Charger flyout duration"), "page": 1, "section": "charger" },
        { "label": qsTr("Peripherals widget"), "page": 2 }, { "label": qsTr("Battery rings"), "page": 2 },
        { "label": qsTr("Wired devices in widget"), "page": 2 },
        { "label": qsTr("Blacklist"), "page": 3 },
        { "label": qsTr("Whitelist"), "page": 3 }, { "label": qsTr("Filter mode"), "page": 3 },
        { "label": qsTr("Language"), "page": 4 },
        { "label": qsTr("Theme"), "page": 4 }, { "label": qsTr("Accent color"), "page": 4 }, { "label": qsTr("Pro icon"), "page": 4 },
        { "label": qsTr("Focus mode"), "page": 4 }, { "label": qsTr("Reduce motion"), "page": 4 },
        { "label": qsTr("Keyboard shortcuts"), "page": 4 }, { "label": qsTr("Play / pause"), "page": 4 },
        { "label": qsTr("Next track"), "page": 4 }, { "label": qsTr("Mute"), "page": 4 },
        { "label": qsTr("Open media flyout"), "page": 4 },
        { "label": qsTr("Show / hide media widget"), "page": 4 },
        { "label": qsTr("Show / hide peripheral widget"), "page": 4 },
        { "label": qsTr("Toggle focus mode"), "page": 4 },
        { "label": qsTr("Launch on startup"), "page": 4 }, { "label": qsTr("Hide tray icon"), "page": 4 },
        { "label": qsTr("Export settings"), "page": 4 }, { "label": qsTr("Import settings"), "page": 4 },
        { "label": qsTr("Restore default settings"), "page": 4 },
        { "label": qsTr("Donate"), "page": 5 },
        { "label": qsTr("Check for updates"), "page": 6 }, { "label": qsTr("Version"), "page": 6 },
        { "label": qsTr("What's new"), "page": 6 },
        { "label": qsTr("Report a problem"), "page": 6 }, { "label": qsTr("Error report"), "page": 6 }
    ]

    readonly property var searchIndexNorm: searchIndex.map(function(e) {
        return { "label": e.label, "lower": e.label.toLowerCase(), "page": e.page, "section": e.section }
    })

    readonly property var searchResults: {
        var q = searchQuery.toLowerCase()
        if(q.length === 0)
            return []
        return searchIndexNorm.filter(function(e) { return e.lower.indexOf(q) >= 0 })
    }
    property string searchQuery: ""
    property bool sidebarSearchOpen: false

    onClosing: (event) => {
        event.accepted = false
        requestShutdown("close")
    }

    function requestShutdown(action) {
        closeAction = action
        if(draftSettings && draftSettings.hasPendingChanges) {
            show()
            raise()
            requestActivate()
            closeSettingsDialog.open()
        } else {
            finishEditing()
        }
    }

    function finishEditing() {
        var oldDraft = draftSettings
        draftSettings = null
        if(oldDraft)
            oldDraft.discardDraft()
        dash.hide()
        var action = closeAction
        closeAction = "close"
        if(action === "restart")
            restarter.restart()
        else if(action === "quit")
            tray.quitApplication()
    }

    function saveSettings() {
        if(!draftSettings)
            return false
        var result = draftSettings.saveDraft()
        if(result !== 0) {
            settingsError = result === 1
                ? qsTr("Settings changed elsewhere. Discard your changes and try again.")
                : qsTr("Could not save settings. Your changes are still open.")
            settingsErrorDialog.open()
            return false
        }
        return true
    }

    function discardSettings() {
        var replacement = liveSettings.createDraft()
        if(!replacement) {
            settingsError = qsTr("Could not reload settings. Your changes are still open.")
            settingsErrorDialog.open()
            return
        }
        var oldDraft = draftSettings
        draftSettings = replacement
        oldDraft.discardDraft()
    }

    Row {
        anchors.fill: parent

        Rectangle {
            id: sidebar
            property bool collapsed: false
            width: collapsed ? 64 : 240
            height: parent.height
            color: theme.sidebar

            Behavior on width {
                NumberAnimation { duration: Anim.moveMs; easing.type: Easing.OutQuad }
            }

            Item {
                id: sidebarContent
                anchors.fill: parent
                anchors.leftMargin: sidebar.collapsed ? 8 : 18
                anchors.topMargin: 18
                anchors.rightMargin: sidebar.collapsed ? 8 : 18
                anchors.bottomMargin: 48

                Row {
                    id: sidebarHeader
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.leftMargin: sidebar.collapsed ? 8 : 9
                    spacing: 12
                    bottomPadding: 12
                    AppLogo {
                        size: 24
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Text {
                        visible: !sidebar.collapsed
                        text: "MediaFlyouts"
                        color: theme.textPrimary
                        font.pixelSize: 18
                        font.bold: true
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }

                TextField {
                    id: searchField
                    visible: !sidebar.collapsed
                    anchors.top: sidebarHeader.bottom
                    anchors.topMargin: 8
                    width: parent.width
                    placeholderText: qsTr("Search settings…")
                    color: theme.textPrimary
                    placeholderTextColor: theme.textMuted
                    background: Card {
                        radius: 6
                    }
                    onTextChanged: dash.searchQuery = text
                }

                Rectangle {
                    id: sidebarSearchButton
                    visible: sidebar.collapsed
                    anchors.top: sidebarHeader.bottom
                    anchors.topMargin: 8
                    width: 40
                    height: 32
                    radius: 8
                    color: sidebarSearchMouse.containsMouse ? theme.card : "transparent"

                    IconLabel {
                        anchors.centerIn: parent
                        glyph: Fluent.search
                        size: 16
                        color: theme.textSecondary
                    }
                    ClickArea {
                        id: sidebarSearchMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            dash.sidebarSearchOpen = !dash.sidebarSearchOpen
                            if(dash.sidebarSearchOpen) {
                                popupSearchField.text = ""
                                sidebarSearchPopup.open()
                            } else {
                                sidebarSearchPopup.close()
                            }
                        }
                        InfoTooltip {
                            text: qsTr("Search settings")
                            hovered: sidebar.collapsed && sidebarSearchMouse.containsMouse
                        }
                    }                }

                ScrollView {
                    id: navigationScroll
                    anchors.top: sidebar.collapsed ? sidebarSearchButton.bottom : searchField.bottom
                    anchors.topMargin: 8
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    clip: true

                    Column {
                    width: navigationScroll.availableWidth
                    spacing: 4
                    Column {
                        width: parent.width
                        visible: dash.searchQuery.length > 0 && !sidebar.collapsed
                        spacing: 4
                        Repeater {
                            model: dash.searchResults
                            delegate: Rectangle {
                            required property var modelData
                            width: parent.width
                            height: 38
                            radius: 8
                            color: resMouse.containsMouse ? theme.cardHover : "transparent"
                            Column {
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.left: parent.left
                                anchors.leftMargin: 12
                                Text {
                                    text: modelData.label
                                    color: theme.textPrimary
                                    font.pixelSize: 13
                                }
                                Text {
                                    text: dash.pages[modelData.page].name
                                    color: theme.textMuted
                                    font.pixelSize: 10
                                }
                            }
                            ClickArea {
                                id: resMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: {
                                    dash.openSettings(modelData.page, modelData.section)
                                    searchField.text = ""
                                }
                            }
                            }
                        }
                        Text {
                            visible: dash.searchResults.length === 0
                            text: qsTr("No matching settings.")
                            color: theme.textMuted
                            font.pixelSize: 12
                            leftPadding: 12
                        }
                    }

                    Column {
                        width: parent.width
                        visible: dash.searchQuery.length === 0 || sidebar.collapsed
                        spacing: 4
                        Repeater {
                            model: dash.pages

                            delegate: Rectangle {
                        required property int index
                        required property var modelData

                        width: sidebar.collapsed ? 40 : sidebar.width - 36
                        visible: dash.searchQuery.length === 0
                        height: visible ? 40 : 0
                        radius: 8
                        color: dash.currentIndex === index ? theme.cardHover : (navMouse.containsMouse ? theme.card : "transparent")

                        Row {
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.left: parent.left
                            anchors.leftMargin: sidebar.collapsed ? 11 : 12
                            spacing: 12
                            IconLabel {
                                glyph: modelData.icon
                                size: 18
                                width: 18
                                height: 18
                                color: dash.currentIndex === index ? theme.accentControl : theme.textSecondary
                            }
                            Text {
                                visible: !sidebar.collapsed
                                text: modelData.name
                                color: theme.textPrimary
                                font.pixelSize: 14
                                anchors.verticalCenter: parent.verticalCenter
                            }
                        }

                        ClickArea {
                            id: navMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: dash.currentIndex = index
                            InfoTooltip {
                                text: modelData.name
                                hovered: sidebar.collapsed && navMouse.containsMouse
                            }
                        }
                            }
                        }
                    }
                    }
                }

            }

            Rectangle {
                id: collapseButton
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 8
                anchors.left: parent.left
                anchors.leftMargin: 8
                width: sidebar.collapsed ? 40 : sidebar.width - 16
                height: 32
                radius: 8
                color: collapseMouse.containsMouse ? theme.card : "transparent"

                IconLabel {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.leftMargin: 11
                    glyph: sidebar.collapsed ? Fluent.chevronDoubleRight : Fluent.chevronDoubleLeft
                    size: 16
                    color: theme.textSecondary
                }
                Text {
                    visible: !sidebar.collapsed
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.leftMargin: 40
                    color: theme.textMuted
                    font.pixelSize: 12
                }
                ClickArea {
                    id: collapseMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    InfoTooltip {
                        text: qsTr("Expand")
                        hovered: sidebar.collapsed && collapseMouse.containsMouse
                    }
                    onClicked: {
                        sidebar.collapsed = !sidebar.collapsed
                        if(sidebar.collapsed) {
                            searchField.text = ""
                            dash.searchQuery = ""
                            sidebarSearchPopup.close()
                        }
                    }
                }
            }
        }

    Popup {
        id: sidebarSearchPopup
        parent: sidebarSearchButton
        x: sidebarSearchButton.width + 8
        y: 0
        width: 280
        height: Math.min(360, dash.height - 120)
        padding: 8
        modal: false
        focus: true
        clip: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        transformOrigin: Popup.TopLeft
        enter: Transition {
            NumberAnimation { property: "width"; from: sidebarSearchButton.width; to: 280; duration: Anim.moveMs; easing.type: Easing.OutCubic }
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Anim.moveMs }
        }
        exit: Transition {
            NumberAnimation { property: "width"; from: 280; to: sidebarSearchButton.width; duration: Anim.moveMs; easing.type: Easing.InCubic }
            NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Anim.moveMs }
        }
        onOpened: popupSearchField.forceActiveFocus()
        onClosed: {
            dash.sidebarSearchOpen = false
            dash.searchQuery = ""
        }
        background: Card {
            radius: 8
        }
        contentItem: Column {
            spacing: 8
            TextField {
                id: popupSearchField
                width: parent.width
                placeholderText: qsTr("Search settings…")
                leftPadding: 32
                color: theme.textPrimary
                placeholderTextColor: theme.textMuted
                IconLabel {
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    glyph: Fluent.search
                    size: 15
                    color: theme.textSecondary
                }
                background: Rectangle {
                    radius: 6
                    color: theme.window
                    border.color: theme.border
                }
                onTextChanged: dash.searchQuery = text
            }
            ScrollView {
                id: popupResultsScroll
                width: parent.width
                height: parent.height - popupSearchField.height - parent.spacing
                clip: true
                Column {
                    width: popupResultsScroll.availableWidth
                    spacing: 4
                    Repeater {
                        model: dash.searchResults
                        delegate: Rectangle {
                            required property var modelData
                            width: parent.width
                            height: 38
                            radius: 6
                            color: popupResultMouse.containsMouse ? theme.cardHover : "transparent"
                            Column {
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.left: parent.left
                                anchors.leftMargin: 12
                                Text {
                                    text: modelData.label
                                    color: theme.textPrimary
                                    font.pixelSize: 13
                                }
                                Text {
                                    text: dash.pages[modelData.page].name
                                    color: theme.textMuted
                                    font.pixelSize: 10
                                }
                            }
                            ClickArea {
                                id: popupResultMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: {
                                    dash.openSettings(modelData.page, modelData.section)
                                    sidebarSearchPopup.close()
                                }
                            }
                        }
                    }
                    Text {
                        visible: dash.searchResults.length === 0
                        text: qsTr("No matching settings.")
                        color: theme.textMuted
                        font.pixelSize: 12
                        leftPadding: 12
                    }
                }
            }

        }
    }

    Popup {
        id: closeSettingsDialog
        objectName: "closeSettingsDialog"
        anchors.centerIn: parent
        width: Math.min(420, dash.width - 40)
        modal: true
        focus: true
        padding: 20
        closePolicy: Popup.CloseOnEscape
        background: Card { radius: 8 }
        contentItem: Column {
            spacing: 16
            Text {
                    text: qsTr("Save your changes?")
                    color: theme.textPrimary
                    font.pixelSize: 16
                    font.bold: true
            }
            Text {
                    width: parent.width
                    text: qsTr("Your settings have unsaved changes.")
                    color: theme.textSecondary
                    wrapMode: Text.WordWrap
            }
            Row {
                    spacing: 8
                    Button {
                        objectName: "closeSettingsSave"
                        text: qsTr("Save")
                        onClicked: {
                            if(dash.saveSettings()) {
                                closeSettingsDialog.close()
                                dash.finishEditing()
                            }
                        }
                    }
                    Button {
                        objectName: "closeSettingsDiscard"
                        text: qsTr("Discard")
                        onClicked: {
                            closeSettingsDialog.close()
                            dash.finishEditing()
                        }
                    }
                    Button {
                        objectName: "closeSettingsKeepEditing"
                        text: qsTr("Keep editing")
                        onClicked: closeSettingsDialog.close()
                    }
            }
        }
    }

    Popup {
        id: settingsErrorDialog
        objectName: "settingsErrorDialog"
        anchors.centerIn: parent
        width: Math.min(420, dash.width - 40)
        modal: true
        focus: true
        padding: 20
        background: Card { radius: 8 }
        contentItem: Column {
            spacing: 16
            Text {
                    width: parent.width
                    text: dash.settingsError
                    color: theme.textPrimary
                    wrapMode: Text.WordWrap
            }
            Button {
                    text: qsTr("OK")
                    onClicked: settingsErrorDialog.close()
            }
        }
    }

        Rectangle {
            width: dash.width - sidebar.width
            height: parent.height
            color: theme.window

            IconLabel {
                id: pageIcon
                anchors.left: parent.left
                anchors.leftMargin: 32
                anchors.verticalCenter: pageTitle.verticalCenter
                glyph: dash.pages[dash.currentIndex].icon
                size: 26
                color: theme.accentControl
            }

            Text {
                id: pageTitle
                anchors.top: parent.top
                anchors.left: pageIcon.right
                anchors.right: parent.right
                anchors.topMargin: 32
                anchors.leftMargin: 12
                anchors.rightMargin: 32
                text: dash.pages[dash.currentIndex].name
                color: theme.textPrimary
                font.pixelSize: 26
                font.bold: true
            }

            Text {
                id: pageDesc
                anchors.top: pageTitle.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: 32
                anchors.rightMargin: 32
                anchors.topMargin: 12
                text: dash.pages[dash.currentIndex].desc
                color: theme.textSecondary
                font.pixelSize: 14
                wrapMode: Text.WordWrap
            }

            Rectangle {
                id: statusBanner
                anchors.top: pageDesc.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: 32
                anchors.rightMargin: 32
                anchors.topMargin: visible ? 16 : 0
                visible: capabilities.degraded
                height: visible ? bannerRow.implicitHeight + 24 : 0
                radius: 8
                color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.12)
                border.width: 1
                border.color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.35)

                Row {
                    id: bannerRow
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 10

                    IconLabel {
                        glyph: "\uE9CE"
                        size: 18
                        color: theme.accent
                        anchors.verticalCenter: parent.verticalCenter
                    }

                    Text {
                        width: parent.width - 28
                        text: qsTr("Some features are unavailable because Windows did not provide: %1. Related settings are disabled.")
                              .arg(capabilities.unavailableNames.join(", "))
                        color: theme.textPrimary
                        font.pixelSize: 13
                        wrapMode: Text.WordWrap
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }

            ScrollView {
                id: pageScroll
                objectName: "dashboardPageScroll"
                enabled: dash.draftSettings !== null
                anchors.top: statusBanner.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.leftMargin: 32
                anchors.rightMargin: 32
                anchors.topMargin: 16
                anchors.bottomMargin: 18
                clip: true
                contentWidth: availableWidth

                Column {
                    id: pageContent
                    objectName: "dashboardPageContent"
                    width: pageScroll.availableWidth
                    spacing: 16

                    Column {
                        id: homePage
                        objectName: "dashboardHomePage"
                        visible: dash.currentIndex === 0
                        width: parent.width
                        spacing: 16

                        function featureOn(key) {
                            switch(key) {
                            case "media": return settings.mediaFlyoutEnabled
                            case "volume": return settings.volumeFlyoutEnabled
                            case "lock": return settings.lockKeysEnabled
                            case "widget": return settings.taskbarWidgetEnabled
                            case "nextup": return settings.nextUpEnabled
                            case "osd": return settings.overrideNativeOsd
                            case "charger": return settings.chargerFlyoutEnabled
                            }
                            return false
                        }

                        Card {
                            width: parent.width
                            height: 176
                            radius: 12

                            Row {
                                anchors.fill: parent
                                anchors.margins: 18
                                spacing: 18

                                Rectangle {
                                    width: 108
                                    height: 108
                                    radius: 10
                                    color: theme.artPlaceholder
                                    clip: true
                                    anchors.verticalCenter: parent.verticalCenter
                                    RoundedArt {
                                        anchors.fill: parent
                                        source: nowPlaying.artSource
                                        visible: nowPlaying.hasArt
                                        radius: 10
                                    }
                                    IconLabel {
                                        anchors.centerIn: parent
                                        visible: !nowPlaying.hasArt
                                        glyph: Fluent.musicNote
                                        size: 44
                                        color: theme.textTertiary
                                    }
                                    Rectangle {
                                        anchors.fill: parent
                                        radius: 10
                                        visible: nowPlaying.hasMedia && !nowPlaying.isPlaying
                                        color: "#88000000"
                                        IconLabel {
                                            anchors.centerIn: parent
                                            glyph: Fluent.pause
                                            size: 24
                                            color: "white"
                                        }
                                    }
                                }

                                Column {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - 108 - 18
                                    spacing: 6

                                    Text {
                                        width: parent.width
                                        text: nowPlaying.hasMedia ? nowPlaying.title : qsTr("Nothing playing")
                                        color: theme.textPrimary
                                        font.pixelSize: 20
                                        font.bold: true
                                        elide: Text.ElideRight
                                    }
                                    Text {
                                        width: parent.width
                                        text: nowPlaying.hasMedia ? nowPlaying.artist : qsTr("Start media in any app to control it here")
                                        color: theme.textSecondary
                                        font.pixelSize: 14
                                        elide: Text.ElideRight
                                    }

                                    Rectangle {
                                        visible: nowPlaying.hasMedia && nowPlaying.playerDisplayName.length > 0
                                        radius: 4
                                        color: theme.accentBadge
                                        height: playerText.implicitHeight + 6
                                        width: playerText.implicitWidth + 14
                                        Text {
                                            id: playerText
                                            anchors.centerIn: parent
                                            text: nowPlaying.playerDisplayName
                                            color: theme.accentSoft
                                            font.pixelSize: 11
                                        }
                                    }

                                    Column {
                                        width: parent.width
                                        spacing: 4
                                        topPadding: 6
                                        visible: nowPlaying.hasMedia

                                        Rectangle {
                                            id: dashboardSeekTrack
                                            width: parent.width
                                            height: 4
                                            radius: 2
                                            color: theme.track

                                            property real dragFraction: -1
                                            readonly property real shownFraction: dragFraction >= 0 ? dragFraction : nowPlaying.progress

                                            Rectangle {
                                                width: dashboardSeekTrack.width * dashboardSeekTrack.shownFraction
                                                height: parent.height
                                                radius: parent.radius
                                                color: theme.accent
                                            }

                                            Rectangle {
                                                id: dashboardSeekThumb
                                                visible: nowPlaying.canSeek && settings.seekbarInteractive
                                                width: (dashboardSeekArea.containsMouse || dashboardSeekArea.pressed) ? 13 : 10
                                                height: width
                                                radius: width / 2
                                                color: theme.textPrimary
                                                border.color: theme.accent
                                                border.width: 2
                                                y: (parent.height - height) / 2
                                                x: Math.max(0, Math.min(dashboardSeekTrack.width - width,
                                                    dashboardSeekTrack.width * dashboardSeekTrack.shownFraction - width / 2))
                                            }

                                            ScrubArea {
                                                id: dashboardSeekArea
                                                anchors.topMargin: -8
                                                anchors.bottomMargin: -8
                                                trackWidth: dashboardSeekTrack.width
                                                hoverEnabled: true
                                                preventStealing: true
                                                enabled: nowPlaying.canSeek && settings.seekbarInteractive
                                                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor

                                                onScrubStarted: (fraction) => dashboardSeekTrack.dragFraction = fraction
                                                onScrubMoved: (fraction) => dashboardSeekTrack.dragFraction = fraction
                                                onScrubEnded: (fraction) => {
                                                    nowPlaying.seekToFraction(fraction)
                                                    dashboardSeekTrack.dragFraction = -1
                                                }
                                                onScrubCanceled: dashboardSeekTrack.dragFraction = -1
                                            }
                                        }
                                        Item {
                                            width: parent.width
                                            height: elapsedText.implicitHeight
                                            Text {
                                                id: elapsedText
                                                anchors.left: parent.left
                                                text: nowPlaying.elapsed
                                                color: theme.textTertiary
                                                font.pixelSize: 11
                                            }
                                            Text {
                                                anchors.right: parent.right
                                                text: nowPlaying.duration
                                                color: theme.textTertiary
                                                font.pixelSize: 11
                                            }
                                        }
                                    }

                                    Row {
                                        spacing: 22
                                        topPadding: 8
                                        visible: nowPlaying.hasMedia
                                        TransportButton {
                                            glyph: Fluent.previous
                                            size: 18
                                            hoverColor: theme.textPrimary
                                            onClicked: nowPlaying.previous()
                                        }
                                        TransportButton {
                                            glyph: nowPlaying.isPlaying ? Fluent.pause : Fluent.play
                                            size: 22
                                            idleColor: theme.accent
                                            hoverColor: theme.textPrimary
                                            onClicked: nowPlaying.playPause()
                                        }
                                        TransportButton {
                                            glyph: Fluent.next
                                            size: 18
                                            hoverColor: theme.textPrimary
                                            onClicked: nowPlaying.next()
                                        }
                                    }
                                }
                            }
                        }

                        UpgradeCard {
                            width: parent.width
                            ownerWindow: dash
                        }

                        Text {
                            text: qsTr("At a glance")
                            color: theme.textPrimary
                            font.pixelSize: 16
                            font.bold: true
                            topPadding: 4
                        }

                        Flow {
                            width: parent.width
                            spacing: 12

                            Repeater {
                                model: [
                                    { "name": qsTr("Media flyout"), "icon": Fluent.play, "key": "media", "page": 1, "section": "media" },
                                    { "name": qsTr("Volume flyout"), "icon": Fluent.speaker2, "key": "volume", "page": 1, "section": "volume" },
                                    { "name": qsTr("Lock keys"), "icon": Fluent.keyboard, "key": "lock", "page": 1, "section": "lockKeys" },
                                    { "name": qsTr("Media widget"), "icon": Fluent.musicNote, "key": "widget", "page": 2 },
                                    { "name": qsTr("Now Playing"), "icon": Fluent.next, "key": "nextup", "page": 1, "section": "media" },
                                    { "name": qsTr("Native OSD override"), "icon": Fluent.speaker2, "key": "osd", "page": 1, "section": "volume" },
                                    { "name": qsTr("Charger flyout"), "icon": Fluent.charge, "key": "charger", "page": 1, "section": "charger" }
                                ]
                                delegate: Rectangle {
                                    required property var modelData
                                    objectName: "homeFeatureCard-" + modelData.key
                                    width: (homePage.width - 24) / 3
                                    height: 76
                                    radius: 10
                                    color: cardMa.containsMouse ? theme.cardHover : theme.card
                                    border.color: theme.border

                                    Row {
                                        anchors.fill: parent
                                        anchors.margins: 12
                                        spacing: 10
                                        IconLabel {
                                            objectName: "homeFeatureIcon-" + modelData.key
                                            anchors.verticalCenter: parent.verticalCenter
                                            glyph: modelData.icon
                                            size: 22
                                            color: homePage.featureOn(modelData.key) ? theme.accent : theme.textMuted
                                        }
                                        Column {
                                            anchors.verticalCenter: parent.verticalCenter
                                            spacing: 4
                                            width: parent.width - 32
                                            Text {
                                                width: parent.width
                                                text: modelData.name
                                                color: theme.textPrimary
                                                font.pixelSize: 13
                                                font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            Text {
                                                text: homePage.featureOn(modelData.key) ? qsTr("On") : qsTr("Off")
                                                color: homePage.featureOn(modelData.key) ? "#6FCF7F" : theme.textMuted
                                                font.pixelSize: 11
                                            }
                                        }
                                    }
                                    ClickArea {
                                        id: cardMa
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        onClicked: dash.openSettings(modelData.page, modelData.section)
                                    }
                                }
                            }
                        }

                        Text {
                            visible: dash.peripheralSections.length > 0
                            text: qsTr("Peripherals")
                            color: theme.textPrimary
                            font.pixelSize: 16
                            font.bold: true
                            topPadding: 4
                        }

                        Repeater {
                            width: parent.width
                            model: dash.peripheralSections
                            delegate: Column {
                                required property var modelData
                                width: parent.width
                                spacing: 8

                                Text {
                                    text: modelData.label
                                    color: theme.textSecondary
                                    font.pixelSize: 13
                                    font.bold: true
                                }

                                Flow {
                                    width: parent.width
                                    spacing: 12

                                    Repeater {
                                        model: modelData.devices
                                        delegate: Card {
                                    required property var modelData
                                    readonly property bool hasBattery: DeviceIcons.hasBattery(modelData.connectionKind, modelData.percent)
                                    width: 108
                                    height: modelData.components.length > 1 ? 168 : (hasBattery ? 128 : 112)
                                    radius: 12

                                    Column {
                                        anchors.centerIn: parent
                                        spacing: 6

                                        BatteryRing {
                                            id: ring
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            width: 64
                                            height: 64
                                            thickness: 5
                                            percent: modelData.percent
                                            charging: modelData.charging
                                            showGauge: hasBattery

                                            Text {
                                                anchors.centerIn: parent
                                                text: DeviceIcons.glyph(modelData.name, modelData.connectionKind, modelData.category)
                                                font.family: DeviceIcons.family(modelData.name, modelData.connectionKind, modelData.category)
                                                font.pixelSize: 26
                                                color: theme.accent
                                            }
                                        }

                                        Row {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            spacing: 4
                                            visible: hasBattery
                                            BatteryIcon {
                                                anchors.verticalCenter: parent.verticalCenter
                                                implicitWidth: 8
                                                implicitHeight: 13
                                                level: modelData.percent >= 0 ? modelData.percent / 100 : 1
                                                color: modelData.percent >= 0 ? ring.progressColor : theme.textMuted
                                            }
                                            Text {
                                                text: modelData.percent >= 0
                                                          ? modelData.percent + "%" + (modelData.charging ? " \u26A1" : "")
                                                          : "Unknown"
                                                color: theme.textPrimary
                                                font.pixelSize: 12
                                                font.bold: true
                                            }
                                        }

                                        Row {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            spacing: 8
                                            visible: modelData.components.length > 1

                                            Repeater {
                                                model: modelData.components
                                                delegate: Column {
                                                    required property var modelData
                                                    spacing: 1

                                                    BatteryRing {
                                                        anchors.horizontalCenter: parent.horizontalCenter
                                                        width: 22
                                                        height: 22
                                                        thickness: 2
                                                        percent: modelData.percent
                                                        charging: modelData.charging
                                                    }
                                                    Text {
                                                        anchors.horizontalCenter: parent.horizontalCenter
                                                        text: modelData.label + (modelData.charging ? " \u26A1" : "")
                                                        color: theme.textMuted
                                                        font.pixelSize: 9
                                                    }
                                                    Text {
                                                        anchors.horizontalCenter: parent.horizontalCenter
                                                        text: modelData.percent >= 0 ? modelData.percent + "%" : qsTr("Unknown")
                                                        color: theme.textPrimary
                                                        font.pixelSize: 9
                                                    }
                                                }
                                            }
                                        }

                                        Text {
                                            width: 100
                                            horizontalAlignment: Text.AlignHCenter
                                            text: settings.peripheralNames[modelData.name] || modelData.name
                                            color: theme.textMuted
                                            font.pixelSize: 10
                                            elide: Text.ElideRight
                                        }
                                    }
                                }
                            }
                                }
                            }
                        }

                        Text {
                            width: parent.width
                            wrapMode: Text.WordWrap
                            text: qsTr("Tip: press a media or volume key, or click the tray icon, to preview the flyouts.")
                            color: theme.textMuted
                            font.pixelSize: 12
                            topPadding: 4
                        }
                    }

                Column {
                    id: flyoutsPage
                    visible: dash.currentIndex === 1
                    width: parent.width
                    spacing: 12

                    SettingRow {
                        objectName: "fullscreenSetting"
                        width: parent.width
                        label: qsTr("Hide during fullscreen")
                        description: qsTr("Suppress flyouts while a fullscreen video game is in the foreground.")
                        value: settings.disableOnFullscreen
                        onToggled: settings.disableOnFullscreen = value
                    }
                    SettingRow {
                        width: parent.width
                        label: qsTr("Swipe to dismiss")
                        description: qsTr("Drag a flyout quickly in any direction, with the mouse or a finger, to close it.")
                        value: settings.flyoutSwipeDismissEnabled
                        onToggled: settings.flyoutSwipeDismissEnabled = value
                    }
                    SettingCombo {
                        objectName: "commonFlyoutPosition"
                        width: parent.width
                        label: qsTr("Flyout position")
                        description: qsTr("Use one position for all flyouts. Turn this off to set positions on each flyout card.")
                        showToggle: true
                        toggleLabel: qsTr("Use common position")
                        toggleValue: settings.flyoutPositionOverrideEnabled
                        onToggled: settings.flyoutPositionOverrideEnabled = value
                        model: dash.flyoutPositionOptions
                        currentIndex: settings.flyoutPosition
                        onActivated: settings.flyoutPosition = index
                    }
                    SettingRow {
                        objectName: "commonFlyoutMonitorToggle"
                        width: parent.width
                        label: qsTr("Use common monitor")
                        description: qsTr("Use the common monitor setting for all flyouts.")
                        value: settings.flyoutMonitorOverrideEnabled
                        onToggled: settings.flyoutMonitorOverrideEnabled = value
                        visible: dash.individualMonitorTargets
                    }
                    SettingCombo {
                        objectName: "commonFlyoutMonitor"
                        width: parent.width
                        label: qsTr("Monitor")
                        description: qsTr("Which display flyouts are shown on.")
                        model: monitors.names
                        currentIndex: settings.flyoutMonitor
                        onActivated: settings.flyoutMonitor = index
                        visible: dash.commonMonitorTargets
                    }
                    SettingPill {
                        width: parent.width
                        label: qsTr("Animation speed")
                        description: qsTr("Flyout fade-in / fade-out speed.")
                        model: [qsTr("Off"), "0.5x", "1x", "1.5x", "2x", "3x"]
                        currentIndex: settings.flyoutAnimationSpeed
                        onActivated: settings.flyoutAnimationSpeed = index
                    }
                    SettingPill {
                        visible: settings.flyoutAnimationSpeed !== 0
                        width: parent.width
                        label: qsTr("Animation easing")
                        description: qsTr("The easing curve used for flyout animations.")
                        model: [qsTr("Linear"), qsTr("Sine"), qsTr("Quadratic"), qsTr("Cubic")]
                        currentIndex: settings.flyoutAnimationEasingStyle
                        onActivated: settings.flyoutAnimationEasingStyle = index
                    }

                    SettingSection {
                        id: mediaFlyoutSection
                        width: parent.width
                        text: qsTr("Media Flyout")
                        description: qsTr("Configure the now-playing flyout that appears on media keys.")
                        glyph: Fluent.play
                        expanded: false
                        available: capabilities.mediaSessionAvailable
                        unavailableNote: qsTr("Unavailable: no system media session was detected on this PC.")
                        value: settings.mediaFlyoutEnabled
                        onToggled: settings.mediaFlyoutEnabled = value

                        Column {
                            width: parent.width
                            spacing: 12
                            visible: settings.mediaFlyoutEnabled

                            SettingCombo {
                                objectName: "mediaFlyoutPosition"
                                visible: !settings.flyoutPositionOverrideEnabled
                                width: parent.width
                                label: qsTr("Flyout position")
                                description: qsTr("Which side of the monitor flyouts appear on, or docked above the taskbar widget.")
                                model: dash.flyoutPositionOptions
                                currentIndex: dash.effectivePosition(settings.mediaFlyoutPosition)
                                onActivated: settings.mediaFlyoutPosition = index
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Show controls on play, pause or skip")
                                value: settings.mediaFlyoutOnPlayback
                                onToggled: settings.mediaFlyoutOnPlayback = value
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Show controls after seeking")
                                value: settings.mediaFlyoutOnSeek
                                onToggled: settings.mediaFlyoutOnSeek = value
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Seekbar")
                                description: qsTr("Show the progress bar and elapsed / total time.")
                                value: settings.seekbarEnabled
                                onToggled: settings.seekbarEnabled = value
                            }
                            SettingRow {
                                visible: settings.seekbarEnabled
                                x: 16
                                width: parent.width - 16
                                label: qsTr("Interactive seekbar")
                                description: qsTr("Allow clicking and dragging the seekbar to seek.")
                                value: settings.seekbarInteractive
                                onToggled: settings.seekbarInteractive = value
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Compact layout")
                                description: qsTr("Use a smaller, denser media flyout.")
                                value: settings.compactLayout
                                onToggled: settings.compactLayout = value
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Center title and artist")
                                description: qsTr("Center-align the track title and artist text.")
                                value: settings.centerTitleArtist
                                onToggled: settings.centerTitleArtist = value
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Always display")
                                description: qsTr("Keep the media flyout on screen instead of auto-hiding.")
                                value: settings.mediaFlyoutAlwaysDisplay
                                onToggled: settings.mediaFlyoutAlwaysDisplay = value
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Show player name")
                                description: qsTr("Show the name of the app playing the media.")
                                value: settings.playerInfoEnabled
                                onToggled: settings.playerInfoEnabled = value
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Accent from album art")
                                description: qsTr("Tint the flyout accents using the current album art's dominant color.")
                                value: settings.accentFromArt
                                onToggled: settings.accentFromArt = value
                            }
                            SettingRow {
                                visible: settings.accentFromArt
                                x: 16
                                width: parent.width - 16
                                label: qsTr("Apply accent app-wide")
                                description: qsTr("Also tint the dashboard and other windows, not just the flyouts.")
                                value: settings.accentFromArtAppWide
                                onToggled: settings.accentFromArtAppWide = value
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Repeat button")
                                description: qsTr("Show a repeat control on the media flyout.")
                                value: settings.repeatEnabled
                                onToggled: settings.repeatEnabled = value
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Shuffle button")
                                description: qsTr("Show a shuffle control on the media flyout.")
                                value: settings.shuffleEnabled
                                onToggled: settings.shuffleEnabled = value
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Now Playing flyout")
                                description: qsTr("Show a compact card with the next track when one auto-advances.")
                                available: capabilities.mediaSessionAvailable
                                unavailableNote: qsTr("Unavailable: no system media session was detected on this PC.")
                                value: settings.nextUpEnabled
                                onToggled: settings.nextUpEnabled = value
                            }

                            SettingSlider {
                                visible: !settings.mediaFlyoutAlwaysDisplay
                                width: parent.width
                                label: qsTr("Flyout duration")
                                description: qsTr("How long the media flyout stays on screen.")
                                from: 1000
                                to: 10000
                                stepSize: 500
                                value: settings.flyoutDuration
                                valueText: qsTr("%1 s").arg((settings.flyoutDuration / 1000).toFixed(1))
                                onMoved: settings.flyoutDuration = Math.round(value)
                            }

                            SettingSlider {
                                visible: settings.nextUpEnabled
                                width: parent.width
                                label: qsTr("Now Playing duration")
                                description: qsTr("How long the now playing flyout stays on screen.")
                                from: 1000
                                to: 10000
                                stepSize: 500
                                value: settings.nextUpDuration
                                valueText: qsTr("%1 s").arg((settings.nextUpDuration / 1000).toFixed(1))
                                onMoved: settings.nextUpDuration = Math.round(value)
                            }
                            SettingPill {
                                visible: settings.nextUpEnabled
                                width: parent.width
                                label: qsTr("Now Playing style")
                                description: qsTr("How the now playing flyout is laid out.")
                                model: [qsTr("Now playing card"), qsTr("Compact pill")]
                                currentIndex: settings.nextUpStyle
                                onActivated: settings.nextUpStyle = index
                                locked: entitlement.locked.nowPlayingStyles
                            }
                        }
                    }

                    SettingSection {
                        id: volumeFlyoutSection
                        width: parent.width
                        text: qsTr("Volume")
                        description: qsTr("Configure the volume flyout and native OSD override.")
                        glyph: Fluent.speaker2
                        expanded: false
                        available: capabilities.audioAvailable
                        unavailableNote: qsTr("Unavailable: no audio output device was detected.")
                        value: settings.volumeFlyoutEnabled
                        onToggled: settings.volumeFlyoutEnabled = value

                        Column {
                            width: parent.width
                            spacing: 12
                            visible: settings.volumeFlyoutEnabled

                            SettingRow {
                                width: parent.width
                                label: qsTr("Override native volume OSD")
                                description: qsTr("Replace the built-in Windows volume overlay with this one.")
                                value: settings.overrideNativeOsd
                                onToggled: settings.overrideNativeOsd = value
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("App mixer in volume flyout")
                                description: qsTr("Show a button on the volume flyout to expand a per-app volume mixer.")
                                value: settings.volumeFlyoutMixerEnabled
                                onToggled: settings.volumeFlyoutMixerEnabled = value
                                locked: entitlement.locked.perAppMixer
                            }
                            SettingCombo {
                                objectName: "volumeFlyoutPosition"
                                visible: !settings.flyoutPositionOverrideEnabled
                                width: parent.width
                                label: qsTr("Volume flyout position")
                                description: qsTr("Place the volume flyout independently of the media flyout.")
                                model: dash.flyoutPositionOptions
                                currentIndex: settings.volumeFlyoutPosition
                                onActivated: settings.volumeFlyoutPosition = index
                            }
                            SettingCombo {
                                objectName: "volumeFlyoutMonitor"
                                width: parent.width
                                label: qsTr("Volume flyout monitor")
                                description: qsTr("Which display the volume flyout is shown on.")
                                visible: !settings.flyoutMonitorOverrideEnabled
                                    && dash.effectivePosition(settings.volumeFlyoutPosition) !== 6
                                model: monitors.names
                                currentIndex: settings.volumeFlyoutMonitor
                                onActivated: settings.volumeFlyoutMonitor = index
                            }
                            SettingSlider {
                                width: parent.width
                                label: qsTr("Volume flyout duration")
                                description: qsTr("How long the volume flyout stays on screen.")
                                from: 1000
                                to: 10000
                                stepSize: 500
                                value: settings.volumeFlyoutDuration
                                valueText: qsTr("%1 s").arg((settings.volumeFlyoutDuration / 1000).toFixed(1))
                                onMoved: settings.volumeFlyoutDuration = Math.round(value)
                            }
                        }
                    }

                    SettingSection {
                        id: lockKeysFlyoutSection
                        width: parent.width
                        text: qsTr("Lock Keys")
                        description: qsTr("Caps / Num / Scroll lock indicator flyouts.")
                        glyph: Fluent.keyboard
                        expanded: false
                        available: capabilities.lockKeysAvailable
                        unavailableNote: qsTr("Unavailable: the keyboard hook could not be installed.")
                        value: settings.lockKeysEnabled
                        onToggled: settings.lockKeysEnabled = value

                        Column {
                            width: parent.width
                            spacing: 12
                            visible: settings.lockKeysEnabled

                            SettingCombo {
                                objectName: "lockKeysFlyoutPosition"
                                visible: !settings.flyoutPositionOverrideEnabled
                                width: parent.width
                                label: qsTr("Flyout position")
                                description: qsTr("Which side of the monitor flyouts appear on, or docked above the taskbar widget.")
                                model: dash.flyoutPositionOptions
                                currentIndex: dash.effectivePosition(settings.lockKeysFlyoutPosition)
                                onActivated: settings.lockKeysFlyoutPosition = index
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Caps Lock")
                                value: settings.lockKeysCapsEnabled
                                onToggled: settings.lockKeysCapsEnabled = value
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Num Lock")
                                value: settings.lockKeysNumEnabled
                                onToggled: settings.lockKeysNumEnabled = value
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Scroll Lock")
                                value: settings.lockKeysScrollEnabled
                                onToggled: settings.lockKeysScrollEnabled = value
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Insert")
                                value: settings.lockKeysInsertEnabled
                                onToggled: settings.lockKeysInsertEnabled = value
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Bold text")
                                description: qsTr("Use a bold font for the key name.")
                                value: settings.lockKeysBoldUi
                                onToggled: settings.lockKeysBoldUi = value
                            }
                            SettingSlider {
                                width: parent.width
                                label: qsTr("Duration")
                                description: qsTr("How long the lock keys flyout stays on screen.")
                                from: 1000
                                to: 10000
                                stepSize: 500
                                value: settings.lockKeysDuration
                                valueText: qsTr("%1 s").arg((settings.lockKeysDuration / 1000).toFixed(1))
                                onMoved: settings.lockKeysDuration = Math.round(value)
                            }
                        }
                    }

                    SettingSection {
                        id: peripheralFlyoutSection
                        width: parent.width
                        text: qsTr("Peripheral Flyout")
                        description: qsTr("Announce peripherals as they connect, disconnect or run low on battery.")
                        glyph: Fluent.plugConnected
                        expanded: false
                        value: settings.peripheralFlyoutEnabled
                        onToggled: settings.peripheralFlyoutEnabled = value
                        locked: entitlement.locked.peripheralBattery

                        Column {
                            width: parent.width
                            spacing: 12
                            visible: settings.peripheralFlyoutEnabled

                            SettingRow {
                                width: parent.width
                                label: qsTr("On connect")
                                description: qsTr("Announce a peripheral when it connects.")
                                value: settings.peripheralFlyoutOnConnect
                                onToggled: settings.peripheralFlyoutOnConnect = value
                                parentLocked: entitlement.locked.peripheralBattery
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("On disconnect")
                                description: qsTr("Announce a peripheral when it disconnects.")
                                value: settings.peripheralFlyoutOnDisconnect
                                onToggled: settings.peripheralFlyoutOnDisconnect = value
                                parentLocked: entitlement.locked.peripheralBattery
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("On low battery")
                                description: qsTr("Warn once when a battery drops below 20%, and again below 10%.")
                                value: settings.peripheralFlyoutOnLowBattery
                                onToggled: settings.peripheralFlyoutOnLowBattery = value
                                parentLocked: entitlement.locked.peripheralBattery
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("On charging")
                                description: qsTr("Announce when a peripheral starts or stops charging.")
                                value: settings.peripheralFlyoutOnCharging
                                onToggled: settings.peripheralFlyoutOnCharging = value
                                parentLocked: entitlement.locked.peripheralBattery
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Wired devices")
                                description: qsTr("Announce USB peripherals as they are plugged in or removed.")
                                value: settings.peripheralFlyoutOnWired
                                onToggled: settings.peripheralFlyoutOnWired = value
                                parentLocked: entitlement.locked.peripheralBattery
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Low battery notification")
                                description: qsTr("Also show a tray notification for a low battery, so it isn't missed.")
                                value: settings.peripheralLowBatteryToast
                                onToggled: settings.peripheralLowBatteryToast = value
                                locked: entitlement.locked.peripheralBattery
                            }

                            SettingCombo {
                                objectName: "peripheralFlyoutPosition"
                                visible: !settings.flyoutPositionOverrideEnabled
                                width: parent.width
                                label: qsTr("Peripheral flyout position")
                                description: qsTr("Place the peripheral flyout independently of the other flyouts.")
                                model: dash.flyoutPositionOptions
                                currentIndex: settings.peripheralFlyoutPosition
                                onActivated: settings.peripheralFlyoutPosition = index
                                parentLocked: entitlement.locked.peripheralBattery
                            }
                            SettingCombo {
                                objectName: "peripheralFlyoutMonitor"
                                width: parent.width
                                label: qsTr("Peripheral flyout monitor")
                                description: qsTr("Which display the peripheral flyout is shown on.")
                                visible: !settings.flyoutMonitorOverrideEnabled
                                    && dash.effectivePosition(settings.peripheralFlyoutPosition) !== 6
                                model: monitors.names
                                currentIndex: settings.peripheralFlyoutMonitor
                                onActivated: settings.peripheralFlyoutMonitor = index
                                parentLocked: entitlement.locked.peripheralBattery
                            }
                            SettingSlider {
                                width: parent.width
                                label: qsTr("Peripheral flyout duration")
                                description: qsTr("How long the peripheral flyout stays on screen.")
                                from: 1000
                                to: 10000
                                stepSize: 500
                                value: settings.peripheralFlyoutDuration
                                valueText: qsTr("%1 s").arg((settings.peripheralFlyoutDuration / 1000).toFixed(1))
                                onMoved: settings.peripheralFlyoutDuration = Math.round(value)
                                parentLocked: entitlement.locked.peripheralBattery
                            }
                        }
                    }

                    SettingSection {
                        id: chargerFlyoutSection
                        width: parent.width
                        text: qsTr("Charger Flyout")
                        description: qsTr("Announce the charger as it is plugged in or unplugged.")
                        glyph: Fluent.charge
                        expanded: false
                        available: capabilities.chargerAvailable
                        unavailableNote: qsTr("Unavailable: this PC has no battery, so it never changes power source.")
                        value: settings.chargerFlyoutEnabled
                        onToggled: settings.chargerFlyoutEnabled = value

                        Column {
                            width: parent.width
                            spacing: 12
                            visible: settings.chargerFlyoutEnabled

                            SettingRow {
                                width: parent.width
                                label: qsTr("On plug in")
                                description: qsTr("Announce when the charger is connected.")
                                available: capabilities.chargerAvailable
                                value: settings.chargerFlyoutOnPlug
                                onToggled: settings.chargerFlyoutOnPlug = value
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("On unplug")
                                description: qsTr("Announce when the charger is disconnected.")
                                available: capabilities.chargerAvailable
                                value: settings.chargerFlyoutOnUnplug
                                onToggled: settings.chargerFlyoutOnUnplug = value
                            }

                            SettingCombo {
                                objectName: "chargerFlyoutPosition"
                                visible: !settings.flyoutPositionOverrideEnabled
                                width: parent.width
                                label: qsTr("Charger flyout position")
                                description: qsTr("Place the charger flyout independently of the other flyouts.")
                                model: dash.flyoutPositionOptions
                                currentIndex: settings.chargerFlyoutPosition
                                onActivated: settings.chargerFlyoutPosition = index
                            }
                            SettingCombo {
                                objectName: "chargerFlyoutMonitor"
                                width: parent.width
                                label: qsTr("Charger flyout monitor")
                                description: qsTr("Which display the charger flyout is shown on.")
                                visible: !settings.flyoutMonitorOverrideEnabled
                                    && dash.effectivePosition(settings.chargerFlyoutPosition) !== 6
                                model: monitors.names
                                currentIndex: settings.chargerFlyoutMonitor
                                onActivated: settings.chargerFlyoutMonitor = index
                            }
                            SettingSlider {
                                width: parent.width
                                label: qsTr("Charger flyout duration")
                                description: qsTr("How long the charger flyout stays on screen.")
                                from: 1000
                                to: 10000
                                stepSize: 500
                                value: settings.chargerFlyoutDuration
                                valueText: qsTr("%1 s").arg((settings.chargerFlyoutDuration / 1000).toFixed(1))
                                onMoved: settings.chargerFlyoutDuration = Math.round(value)
                            }
                        }
                    }
                }

                Column {
                    id: taskbarWidgetPage
                    visible: dash.currentIndex === 2
                    width: parent.width
                    spacing: 12

                    readonly property bool widgetsEnabled: settings.taskbarWidgetEnabled
                        || settings.discordVoiceChannelEnabled
                        || settings.peripheralsWidgetEnabled

                    // Polled: the taskbar edge has no change signal of its own.
                    property bool verticalTaskbar: false
                    Timer {
                        interval: 1000
                        running: taskbarWidgetPage.visible
                        repeat: true
                        triggeredOnStart: true
                        onTriggered: taskbarWidgetPage.verticalTaskbar = !taskbar.widgetFits(settings.taskbarWidgetMonitor)
                    }

                    Card {
                        visible: taskbarWidgetPage.verticalTaskbar
                        width: parent.width
                        height: verticalNote.implicitHeight + 20
                        radius: 8
                        border.width: 1
                        Text {
                            id: verticalNote
                            anchors.fill: parent
                            anchors.margins: 10
                            wrapMode: Text.WordWrap
                            text: qsTr("The taskbar on the chosen display is on the left or right. The widgets need a horizontal taskbar (top or bottom) and stay hidden until it moves back.")
                            color: theme.textSecondary
                            font.pixelSize: 12
                        }
                    }

                    SettingPill {
                        visible: taskbarWidgetPage.widgetsEnabled
                        width: parent.width
                        label: qsTr("Widget side")
                        description: qsTr("Which part of the taskbar the widget docks to.")
                        model: [qsTr("Left"), qsTr("Center"), qsTr("Right")]
                        currentIndex: settings.taskbarWidgetSide
                        onActivated: settings.taskbarWidgetSide = index
                    }
                    SettingPill {
                        visible: taskbarWidgetPage.widgetsEnabled
                        width: parent.width
                        label: qsTr("Widget layout")
                        description: settings.taskbarWidgetLayout === 1
                            ? qsTr("Media, Discord and peripheral widgets share one slot. Scroll over the widget to switch pages.")
                            : qsTr("Media, Discord and peripheral widgets sit next to each other on the taskbar.")
                        model: [qsTr("Side by side"), qsTr("Stack")]
                        currentIndex: settings.taskbarWidgetLayout
                        onActivated: settings.taskbarWidgetLayout = index
                        locked: entitlement.locked.taskbarWidgetOptions
                    }
                    SettingPill {
                        visible: taskbarWidgetPage.widgetsEnabled && settings.taskbarWidgetLayout === 1
                        width: parent.width
                        label: qsTr("Peripheral pages")
                        description: qsTr("Show connection types on separate pages or together in one row.")
                        model: [qsTr("One row"), qsTr("Separate pages")]
                        currentIndex: settings.peripheralsWidgetSeparatePages ? 1 : 0
                        onActivated: settings.peripheralsWidgetSeparatePages = index === 1
                        locked: entitlement.locked.taskbarWidgetOptions
                    }
                    SettingPill {
                        visible: taskbarWidgetPage.widgetsEnabled
                        width: parent.width
                        label: qsTr("Widget size")
                        description: qsTr("Choose a compact size for small taskbars or a larger size for easier reading.")
                        model: [qsTr("Compact"), qsTr("Standard"), qsTr("Large")]
                        currentIndex: settings.taskbarWidgetSize
                        onActivated: settings.taskbarWidgetSize = index
                    }
                    SettingCombo {
                        visible: taskbarWidgetPage.widgetsEnabled
                        width: parent.width
                        label: qsTr("Widget monitor")
                        description: qsTr("Which display's taskbar the widget docks to.")
                        model: monitors.names
                        currentIndex: settings.taskbarWidgetMonitor
                        onActivated: settings.taskbarWidgetMonitor = index
                    }
                    SettingSlider {
                        visible: taskbarWidgetPage.widgetsEnabled
                        width: parent.width
                        label: qsTr("Widget offset")
                        description: settings.taskbarWidgetSide === 1
                            ? qsTr("Shift the centered widget left or right along the taskbar.")
                            : qsTr("Fine-tune the widget's horizontal position on the taskbar.")
                        from: settings.taskbarWidgetSide === 1 ? -600 : 0
                        to: 600
                        stepSize: 10
                        value: settings.taskbarWidgetOffset
                        valueText: qsTr("%1 px").arg(settings.taskbarWidgetOffset)
                        onMoved: settings.taskbarWidgetOffset = Math.round(value)
                    }

                    SettingSection {
                        id: mediaWidgetSection
                        width: parent.width
                        text: qsTr("Media Widget")
                        description: qsTr("Dock a compact now-playing widget on the taskbar near the tray.")
                        glyph: Fluent.musicNote
                        value: settings.taskbarWidgetEnabled
                        onToggled: settings.taskbarWidgetEnabled = value

                        Column {
                            width: parent.width
                            spacing: 12
                            visible: settings.taskbarWidgetEnabled

                            SettingPill {
                                width: parent.width
                                label: qsTr("Browser artwork")
                                description: qsTr("Use the website icon when album art is unavailable.")
                                model: ["Chrome", "Edge", "Firefox", "Brave"]
                                currentIndex: dash.browserIndex
                                onActivated: dash.browserIndex = index
                            }
                            Row {
                                spacing: 12
                                Button {
                                    text: qsTr("Install browser extension")
                                    enabled: browserIntegration.canInstall(dash.browserIds[dash.browserIndex])
                                        || (!browserIntegration.developmentAvailable
                                            && browserIntegration.manualSetupAvailable(dash.browserIds[dash.browserIndex]))
                                    onClicked: {
                                        if(browserIntegration.canInstall(dash.browserIds[dash.browserIndex]))
                                            browserIntegration.install(dash.browserIds[dash.browserIndex])
                                        else
                                            browserIntegration.openExtensionSetup(dash.browserIds[dash.browserIndex])
                                    }
                                }
                                Button {
                                    visible: browserIntegration.developmentAvailable
                                    text: qsTr("Open development extension")
                                    onClicked: browserIntegration.openExtensionSetup(dash.browserIds[dash.browserIndex])
                                }
                            }
                            Button {
                                text: qsTr("How to install")
                                onClicked: browserGuideDialog.open()
                            }
                            Text {
                                width: parent.width
                                wrapMode: Text.WordWrap
                                color: theme.textTertiary
                                font.pixelSize: 12
                                text: browserIntegration.status !== "" ? browserIntegration.status
                                      : (browserIntegration.canInstall(dash.browserIds[dash.browserIndex])
                                         || browserIntegration.manualSetupAvailable(dash.browserIds[dash.browserIndex])) ? ""
                                      : qsTr("The browser extension is not published yet.")
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Widget transport controls")
                                description: qsTr("Show previous / play-pause / next buttons on the widget.")
                                value: settings.taskbarWidgetControlsEnabled
                                onToggled: settings.taskbarWidgetControlsEnabled = value
                                locked: entitlement.locked.taskbarWidgetOptions
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Pause all button")
                                description: qsTr("Show a button that pauses every playing media source at once.")
                                value: settings.taskbarWidgetPauseAllEnabled
                                onToggled: settings.taskbarWidgetPauseAllEnabled = value
                                locked: entitlement.locked.taskbarWidgetOptions
                            }
                            SettingRow {
                                visible: settings.taskbarWidgetPauseAllEnabled
                                x: 16
                                width: parent.width - 16
                                label: qsTr("Play all after pausing")
                                description: qsTr("When every source is paused, the same button becomes Play all and resumes them. When off, the button hides until something plays again.")
                                value: settings.taskbarWidgetPlayAllEnabled
                                onToggled: settings.taskbarWidgetPlayAllEnabled = value
                                locked: entitlement.locked.taskbarWidgetOptions
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Pause overlay")
                                description: qsTr("Dim the album art with a pause glyph when playback is paused.")
                                value: settings.taskbarWidgetShowPauseOverlay
                                onToggled: settings.taskbarWidgetShowPauseOverlay = value
                                locked: entitlement.locked.taskbarWidgetOptions
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Scroll long titles")
                                description: qsTr("Marquee-scroll the track title when it is too long to fit.")
                                value: settings.taskbarWidgetScrollingEnabled
                                onToggled: settings.taskbarWidgetScrollingEnabled = value
                                locked: entitlement.locked.taskbarWidgetOptions
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Adapt colors to the taskbar")
                                description: qsTr("Read the taskbar next to the widgets and switch between light and dark text. Keeps the widgets readable over a transparent taskbar or a live wallpaper.")
                                value: settings.taskbarWidgetAdaptiveColors
                                onToggled: settings.taskbarWidgetAdaptiveColors = value
                                locked: entitlement.locked.taskbarWidgetOptions
                            }
                            SettingRow {
                                width: parent.width
                                label: qsTr("Audio visualizer")
                                description: qsTr("Show a live spectrum of the system audio behind the widget. Hidden while Reduce motion is on.")
                                available: capabilities.audioAvailable
                                unavailableNote: qsTr("Unavailable: no audio output device was detected.")
                                value: settings.taskbarVisualizerEnabled
                                onToggled: settings.taskbarVisualizerEnabled = value
                                locked: entitlement.locked.visualizer
                            }
                            SettingPill {
                                visible: settings.taskbarVisualizerEnabled
                                x: 16
                                width: parent.width - 16
                                label: qsTr("Visualizer style")
                                description: qsTr("How the audio is drawn behind the widget.")
                                model: [qsTr("Bars"), qsTr("Radial"), qsTr("Waveform"), qsTr("Particles")]
                                currentIndex: settings.visualizerStyle
                                onActivated: settings.visualizerStyle = index
                                locked: entitlement.locked.visualizer
                            }
                            SettingRow {
                                visible: settings.taskbarVisualizerEnabled && settings.visualizerStyle === 0
                                x: 16
                                width: parent.width - 16
                                label: qsTr("Mirror the equalizer")
                                description: qsTr("Grow the bars symmetrically from the middle instead of the bottom.")
                                value: settings.taskbarVisualizerCentered
                                onToggled: settings.taskbarVisualizerCentered = value
                                locked: entitlement.locked.visualizer
                            }
                        }
                    }

                    SettingSection {
                        id: discordWidgetSection
                        readonly property bool connectionEnabled: discordVoice.configured && pro.discordVoiceChannelEnabled
                        width: parent.width
                        text: qsTr("Discord Widget")
                        description: qsTr("Show channel participants and live speaking activity in a separate taskbar widget.")
                        glyph: Fluent.headset
                        value: settings.discordVoiceChannelEnabled
                        onToggled: settings.discordVoiceChannelEnabled = value
                        available: discordVoice.configured
                        unavailableNote: qsTr("Discord RPC is not configured for this build.")
                        locked: entitlement.locked.taskbarWidgetOptions

                        Column {
                            width: parent.width
                            spacing: 14
                            visible: settings.discordVoiceChannelEnabled

                            Rectangle {
                                visible: discordWidgetSection.connectionEnabled && discordVoice.status.length > 0
                                width: parent.width
                                height: connectionInfo.implicitHeight + 24
                                radius: 8
                                color: theme.window
                                Row {
                                    id: connectionInfo
                                    x: 12
                                    y: 12
                                    width: parent.width - 24
                                    spacing: 10
                                    Rectangle {
                                        width: 8
                                        height: 8
                                        radius: 4
                                        y: 5
                                        color: discordVoice.connected ? (theme.dark ? "#6BD6A2" : "#167345") : theme.textSecondary
                                    }
                                    Column {
                                        width: parent.width - 18
                                        spacing: 6
                                        Text {
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            textFormat: Text.PlainText
                                            color: theme.textPrimary
                                            font.pixelSize: 13
                                            font.weight: Font.DemiBold
                                            text: discordVoice.status
                                        }
                                        Text {
                                            visible: discordVoice.connected
                                            width: parent.width
                                            wrapMode: Text.WordWrap
                                            color: theme.textSecondary
                                            font.pixelSize: 12
                                            text: discordVoice.voiceControlsAuthorized ? qsTr("Voice controls enabled") : qsTr("Read-only")
                                        }
                                    }
                                }
                            }
                            Rectangle {
                                visible: discordWidgetSection.connectionEnabled && discordVoice.controlError.length > 0
                                width: parent.width
                                height: errorText.implicitHeight + 24
                                radius: 8
                                color: theme.dark ? "#302A20" : "#FFF3DC"
                                border.width: 1
                                border.color: theme.dark ? "#594829" : "#D8BA80"
                                IconLabel {
                                    x: 12
                                    y: 12
                                    glyph: Fluent.info
                                    size: 16
                                    color: theme.dark ? "#F3C77A" : "#805500"
                                }
                                Text {
                                    id: errorText
                                    x: 38
                                    y: 12
                                    width: parent.width - 50
                                    wrapMode: Text.WordWrap
                                    textFormat: Text.PlainText
                                    color: theme.textPrimary
                                    font.pixelSize: 12
                                    text: discordVoice.controlError
                                }
                            }
                            Flow {
                                width: parent.width
                                spacing: 10
                                DiscordAction {
                                    objectName: "openDiscordControls"
                                    visible: discordWidgetSection.connectionEnabled
                                    enabled: dash.discordControlsAvailable
                                    glyph: Fluent.headset
                                    text: qsTr("Open voice controls")
                                    onClicked: dash.discordControlsRequested()
                                }
                                DiscordAction {
                                    visible: discordWidgetSection.connectionEnabled && !discordVoice.voiceControlsAuthorized
                                    primary: true
                                    glyph: discordVoice.connected ? Fluent.flash : Fluent.repeatAll
                                    enabled: pro.discordVoiceChannelEnabled && !discordVoice.connectionBusy
                                    text: discordVoice.connected ? qsTr("Enable voice controls") : qsTr("Reconnect")
                                    onClicked: discordVoice.connected ? discordVoice.authorizeVoiceControls() : discordVoice.reconnect()
                                }
                                DiscordAction {
                                    visible: discordVoice.configured
                                    glyph: Fluent.dismiss
                                    text: qsTr("Forget Discord authorization")
                                    onClicked: {
                                        discordVoice.forgetAuthorization()
                                        liveSettings.discordVoiceChannelEnabled = false
                                        settings.discordVoiceChannelEnabled = false
                                    }
                                }
                            }
                            Text {
                                visible: discordVoice.configured && !discordWidgetSection.locked
                                width: parent.width
                                wrapMode: Text.WordWrap
                                color: theme.textTertiary
                                font.pixelSize: 12
                                text: discordWidgetSection.connectionEnabled
                                    ? qsTr("Click the channel or an avatar for voice controls. Muting others affects only what you hear, not the server.")
                                    : qsTr("Turn on Discord Widget to connect.")
                            }
                        }
                    }

                    SettingSection {
                        id: peripheralWidgetSection
                        width: parent.width
                        text: qsTr("Peripheral Widget")
                        description: qsTr("Dock a battery widget for selected wireless peripherals on the taskbar.")
                        glyph: Fluent.plugConnected
                        value: settings.peripheralsWidgetEnabled
                        onToggled: settings.peripheralsWidgetEnabled = value
                        locked: entitlement.locked.peripheralBattery

                        Column {
                            width: parent.width
                            spacing: 12

                            SettingRow {
                                visible: settings.peripheralsWidgetEnabled
                                width: parent.width
                                label: qsTr("Match app accent")
                                description: qsTr("Color the battery rings using the app accent (or album art, if that's enabled) instead of green/yellow/red by charge level.")
                                value: settings.batteryRingUseAccent
                                onToggled: settings.batteryRingUseAccent = value
                                parentLocked: entitlement.locked.peripheralBattery
                            }

                            Text {
                                visible: settings.peripheralsWidgetEnabled
                                width: parent.width
                                wrapMode: Text.WordWrap
                                text: qsTr("Choose which detected peripherals MediaFlyouts should show. Hidden devices are left out of the widget, the home page and the flyouts:")
                                color: theme.textSecondary
                                font.pixelSize: 12
                                topPadding: 4
                            }
                            Text {
                                visible: settings.peripheralsWidgetEnabled && dash.wirelessDevices.length === 0
                                width: parent.width
                                wrapMode: Text.WordWrap
                                text: qsTr("No peripherals are currently connected.")
                                color: theme.textMuted
                                font.pixelSize: 12
                            }
                            Repeater {
                                model: settings.peripheralsWidgetEnabled ? dash.wirelessDevices : []
                                delegate: PeripheralRow {
                                    required property var modelData
                                    settings: dash.settings
                                    width: parent.width
                                    deviceName: modelData.name
                                    description: {
                                        var text = modelData.percent >= 0 ? qsTr("Currently at %1%").arg(modelData.percent) : qsTr("Battery level unknown")
                                        var parts = []
                                        for(var i = 0; i < modelData.components.length; i++)
                                            parts.push(modelData.components[i].label + " " + modelData.components[i].percent + "%")
                                        if(parts.length > 1)
                                            text += " (" + parts.join(", ") + ")"
                                        var link = DeviceIcons.transport(modelData.connectionKind)
                                        return link ? qsTr("%1, over %2.").arg(text).arg(link) : text + "."
                                    }
                                    value: settings.peripheralSelected(modelData.name)
                                    onToggled: settings.setPeripheralSelected(modelData.name, value)
                                    parentLocked: entitlement.locked.peripheralBattery
                                }
                            }

                            Rectangle {
                                visible: settings.peripheralsWidgetEnabled
                                width: parent.width
                                height: 1
                                color: theme.border
                            }
                            SettingRow {
                                visible: settings.peripheralsWidgetEnabled
                                width: parent.width
                                label: qsTr("Wired devices")
                                description: qsTr("List plugged-in USB peripherals.")
                                value: settings.peripheralsWidgetWiredEnabled
                                onToggled: settings.peripheralsWidgetWiredEnabled = value
                                parentLocked: entitlement.locked.peripheralBattery
                            }
                            Text {
                                visible: settings.peripheralsWidgetEnabled && settings.peripheralsWidgetWiredEnabled
                                         && dash.wiredDevices.length === 0
                                width: parent.width
                                wrapMode: Text.WordWrap
                                text: qsTr("No wired peripherals are currently plugged in.")
                                color: theme.textMuted
                                font.pixelSize: 12
                            }
                            Repeater {
                                model: settings.peripheralsWidgetEnabled && settings.peripheralsWidgetWiredEnabled
                                       ? dash.wiredDevices : []
                                delegate: PeripheralRow {
                                    required property var modelData
                                    settings: dash.settings
                                    width: parent.width
                                    deviceName: modelData.name
                                    description: qsTr("Plugged in over USB.")
                                    value: settings.peripheralSelected(modelData.name)
                                    onToggled: settings.setPeripheralSelected(modelData.name, value)
                                    parentLocked: entitlement.locked.peripheralBattery
                                }
                            }

                        }
                    }
                }

                Column {
                    visible: dash.currentIndex === 3
                    width: parent.width
                    spacing: 12

                    SettingCombo {
                        width: parent.width
                        label: qsTr("Filter mode")
                        description: qsTr("Off shows every app. Blacklist hides the listed apps; whitelist shows only the listed apps.")
                        model: [qsTr("Off"), qsTr("Blacklist (hide these)"), qsTr("Whitelist (show only these)")]
                        currentIndex: settings.filterMode
                        onActivated: settings.filterMode = index
                    }

                    Row {
                        visible: settings.filterMode !== 0
                        width: parent.width
                        spacing: 8

                        TextField {
                            id: filterInput
                            width: parent.width - addBtn.width - 8
                            placeholderText: nowPlaying.playerDisplayName.length > 0
                                ? qsTr("App name (e.g. %1)").arg(nowPlaying.playerDisplayName)
                                : qsTr("App name (e.g. Spotify, chrome)")
                            color: theme.textPrimary
                            placeholderTextColor: theme.textMuted
                            background: Card {
                                radius: 6
                            }
                            onAccepted: { settings.addFilterEntry(text); text = "" }
                        }
                        Button {
                            id: addBtn
                            text: qsTr("Add")
                            onClicked: { settings.addFilterEntry(filterInput.text); filterInput.text = "" }
                        }
                    }

                    Text {
                        visible: settings.filterMode !== 0 && nowPlaying.playerDisplayName.length > 0
                        width: parent.width
                        text: qsTr("Now playing app: %1").arg(nowPlaying.playerDisplayName)
                        color: theme.textMuted
                        font.pixelSize: 12
                    }

                    Column {
                        visible: settings.filterMode !== 0
                        width: parent.width
                        spacing: 6

                        Text {
                            visible: settings.filterList.length === 0
                            text: qsTr("No apps added yet.")
                            color: theme.textMuted
                            font.pixelSize: 12
                        }

                        Repeater {
                            model: settings.filterList
                            delegate: Card {
                                required property string modelData
                                width: parent.width
                                height: 40
                                radius: 8

                                Text {
                                    anchors.left: parent.left
                                    anchors.leftMargin: 12
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: modelData
                                    color: theme.textPrimary
                                    font.pixelSize: 13
                                }
                                IconLabel {
                                    anchors.right: parent.right
                                    anchors.rightMargin: 12
                                    anchors.verticalCenter: parent.verticalCenter
                                    glyph: Fluent.dismiss
                                    size: 14
                                    color: rmArea.containsMouse ? theme.textPrimary : theme.textTertiary
                                    ClickArea {
                                        id: rmArea
                                        anchors.fill: parent
                                        anchors.margins: -8
                                        hoverEnabled: true
                                        onClicked: settings.removeFilterEntry(modelData)
                                    }
                                }
                            }
                        }
                    }
                }

                Column {
                    visible: dash.currentIndex === 4
                    width: parent.width
                    spacing: 12

                    SettingCombo {
                        id: languageCombo
                        width: parent.width
                        label: qsTr("Language")
                        description: qsTr("Pick the language for flyouts, widgets and this dashboard.")
                        // Codes stay fixed. Only the first label is translated: it names the system default.
                        readonly property var languageCodes: i18n.languages.map(function(entry) { return entry.code })
                        model: i18n.languages.map(function(entry) {
                            return entry.code === "" ? qsTr("System default") : entry.name
                        })
                        currentIndex: Math.max(0, languageCodes.indexOf(settings.language))
                        onActivated: settings.language = languageCodes[index]
                    }
                    SettingPill {
                        width: parent.width
                        label: qsTr("Theme")
                        description: qsTr("Match the system theme, or force light or dark.")
                        model: [qsTr("Use system setting"), qsTr("Light"), qsTr("Dark")]
                        currentIndex: settings.appTheme
                        onActivated: settings.appTheme = index
                    }
                    SettingPill {
                        width: parent.width
                        label: qsTr("Accent color")
                        description: qsTr("Use the built-in accent, match the Windows accent, or pick a custom color.")
                        model: [qsTr("Default"), qsTr("Match system"), qsTr("Custom")]
                        currentIndex: settings.accentMode
                        onActivated: settings.accentMode = index
                    }
                    SettingPill {
                        // Only a licence holder has a Pro mark to choose.
                        visible: entitlement.licensed
                        width: parent.width
                        label: qsTr("Pro icon")
                        description: qsTr("Which Pro mark the tray, window frames and this dashboard show.")
                        model: [qsTr("Side bar"), qsTr("Corner ribbon")]
                        currentIndex: settings.proIconStyle
                        onActivated: settings.proIconStyle = index
                    }
                    Row {
                        visible: settings.accentMode === 2
                        x: 16
                        width: parent.width - 16
                        spacing: 12
                        Rectangle {
                            objectName: "customAccentSwatch"
                            width: 28
                            height: 28
                            radius: 6
                            color: settings.customAccent
                            border.color: theme.border
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Button {
                            objectName: "chooseCustomAccent"
                            text: qsTr("Choose color…")
                            anchors.verticalCenter: parent.verticalCenter
                            onClicked: {
                                accentDialog.selectedColor = settings.customAccent
                                accentDialog.open()
                            }
                        }
                    }
                    SettingRow {
                        width: parent.width
                        label: qsTr("Focus mode")
                        description: qsTr("Suppress automatic flyouts and hide taskbar widgets until turned off. Manual media flyout access still works.")
                        value: settings.focusMode
                        onToggled: settings.focusMode = value
                    }
                    SettingRow {
                        width: parent.width
                        label: qsTr("Reduce motion")
                        description: qsTr("Use shorter transitions and stop decorative motion. The default follows the Windows animation setting.")
                        value: settings.reduceMotion
                        onToggled: settings.reduceMotion = value
                    }

                    Text {
                        text: qsTr("Keyboard shortcuts")
                        color: theme.textPrimary
                        font.pixelSize: 15
                        font.bold: true
                        topPadding: 8
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.WordWrap
                        text: qsTr("Assign a modifier and one key. Shortcuts work while MediaFlyouts is in the background. A shortcut already used by another app will be reported below.")
                        color: theme.textSecondary
                        font.pixelSize: 13
                    }
                    Repeater {
                        model: [
                            { "label": qsTr("Play / pause"), "setting": "shortcutPlayPause" },
                            { "label": qsTr("Next track"), "setting": "shortcutNext" },
                            { "label": qsTr("Mute"), "setting": "shortcutToggleMute" },
                            { "label": qsTr("Open media flyout"), "setting": "shortcutOpenFlyout" },
                            { "label": qsTr("Show / hide media widget"), "setting": "shortcutToggleWidget" },
                            { "label": qsTr("Show / hide peripheral widget"), "setting": "shortcutTogglePeripheralsWidget" },
                            { "label": qsTr("Toggle focus mode"), "setting": "shortcutToggleFocusMode" }
                        ]
                        delegate: Row {
                            required property var modelData
                            width: parent.width
                            spacing: 8

                            Text {
                                width: 210
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.label
                                color: theme.textPrimary
                                font.pixelSize: 13
                                elide: Text.ElideRight
                            }
                            Button {
                                text: settings[modelData.setting] || qsTr("Not set")
                                onClicked: {
                                    shortcutDialog.settingName = modelData.setting
                                    shortcutDialog.actionLabel = modelData.label
                                    shortcutDialog.open()
                                }
                            }
                            Button {
                                visible: settings[modelData.setting] !== ""
                                text: qsTr("Clear")
                                onClicked: settings[modelData.setting] = ""
                            }
                        }
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.WordWrap
                        text: globalShortcuts.status
                        color: theme.textTertiary
                        font.pixelSize: 12
                    }

                    Dialog {
                        id: shortcutDialog
                        property string settingName: ""
                        property string actionLabel: ""
                        modal: true
                        title: qsTr("Set shortcut for %1").arg(actionLabel)
                        standardButtons: Dialog.Cancel
                        onOpened: {
                            globalShortcuts.setCaptureMode(true)
                            shortcutCapture.forceActiveFocus()
                        }
                        onClosed: globalShortcuts.setCaptureMode(false)
                        contentItem: Column {
                            width: 340
                            spacing: 10
                            Text {
                                width: parent.width
                                wrapMode: Text.WordWrap
                                text: qsTr("Press a modifier and one key. Press Escape to cancel.")
                                color: theme.textSecondary
                            }
                            Item {
                                id: shortcutCapture
                                width: parent.width
                                height: 44
                                focus: true
                                Keys.onPressed: function(event) {
                                    if(event.key === Qt.Key_Escape && event.modifiers === Qt.NoModifier) {
                                        shortcutDialog.reject()
                                        event.accepted = true
                                        return
                                    }
                                    if(event.key === Qt.Key_Control || event.key === Qt.Key_Alt
                                        || event.key === Qt.Key_Shift || event.key === Qt.Key_Meta) {
                                        event.accepted = true
                                        return
                                    }
                                    var keyName = ""
                                    if(event.key >= Qt.Key_A && event.key <= Qt.Key_Z)
                                        keyName = String.fromCharCode(event.key)
                                    else if(event.key >= Qt.Key_0 && event.key <= Qt.Key_9)
                                        keyName = String.fromCharCode(event.key)
                                    else if(event.key >= Qt.Key_F1 && event.key <= Qt.Key_F24)
                                        keyName = "F" + (event.key - Qt.Key_F1 + 1)
                                    else {
                                        var names = ({})
                                        names[Qt.Key_Space] = "Space"
                                        names[Qt.Key_Tab] = "Tab"
                                        names[Qt.Key_Backspace] = "Backspace"
                                        names[Qt.Key_Return] = "Return"
                                        names[Qt.Key_Enter] = "Enter"
                                        names[Qt.Key_Insert] = "Insert"
                                        names[Qt.Key_Delete] = "Delete"
                                        names[Qt.Key_Home] = "Home"
                                        names[Qt.Key_End] = "End"
                                        names[Qt.Key_PageUp] = "PgUp"
                                        names[Qt.Key_PageDown] = "PgDown"
                                        names[Qt.Key_Left] = "Left"
                                        names[Qt.Key_Up] = "Up"
                                        names[Qt.Key_Right] = "Right"
                                        names[Qt.Key_Down] = "Down"
                                        keyName = names[event.key] || ""
                                    }
                                    if(keyName === "" || event.modifiers === Qt.NoModifier) {
                                        event.accepted = true
                                        return
                                    }
                                    var parts = []
                                    if(event.modifiers & Qt.ControlModifier) parts.push("Ctrl")
                                    if(event.modifiers & Qt.AltModifier) parts.push("Alt")
                                    if(event.modifiers & Qt.ShiftModifier) parts.push("Shift")
                                    if(event.modifiers & Qt.MetaModifier) parts.push("Meta")
                                    parts.push(keyName)
                                    settings[shortcutDialog.settingName] = parts.join("+")
                                    shortcutDialog.accept()
                                    event.accepted = true
                                }
                                Rectangle {
                                    anchors.fill: parent
                                    radius: 6
                                    color: theme.card
                                    border.color: shortcutCapture.activeFocus ? theme.accent : theme.border
                                    Text {
                                        anchors.centerIn: parent
                                        text: qsTr("Waiting for a key…")
                                        color: theme.textMuted
                                    }
                                }
                            }
                        }
                    }

                    SettingRow {
                        width: parent.width
                        label: qsTr("Launch on startup")
                        description: qsTr("Start MediaFlyouts automatically when you sign in.")
                        value: settings.launchOnStartup
                        onToggled: settings.launchOnStartup = value
                    }
                    SettingRow {
                        width: parent.width
                        label: qsTr("Tray left-click shows media flyout")
                        description: qsTr("Left-clicking the tray icon shows the media flyout instead of the dashboard.")
                        value: settings.trayLeftClickShowsFlyout
                        onToggled: settings.trayLeftClickShowsFlyout = value
                    }
                    SettingRow {
                        width: parent.width
                        label: qsTr("Hide tray icon")
                        description: qsTr("Hide the notification-area icon (re-launch the app to reopen the dashboard).")
                        value: settings.trayIconHidden
                        onToggled: settings.trayIconHidden = value
                    }

                    Row {
                        spacing: 12
                        topPadding: 8
                        Button {
                            text: qsTr("Export settings…")
                            onClicked: exportDialog.open()
                        }
                        Button {
                            text: qsTr("Import settings…")
                            onClicked: importDialog.open()
                        }
                    }

                    Text {
                        text: qsTr("Restore defaults")
                        color: theme.textPrimary
                        font.pixelSize: 15
                        font.bold: true
                        topPadding: 12
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.WordWrap
                        text: qsTr("Puts every setting back to its factory value, including flyout positions, widget options, player filters and peripheral names. Export your settings first if you may want them back. The first-run wizard does not show again.")
                        color: theme.textSecondary
                        font.pixelSize: 13
                    }
                    Row {
                        spacing: 12
                        Button {
                            text: qsTr("Restore default settings…")
                            onClicked: resetConfirm.open()
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: dash.resetStatus
                            color: theme.textTertiary
                            font.pixelSize: 12
                        }
                    }
                }

                SupportPage {
                    visible: dash.currentIndex === 5 && donate.available
                    width: parent.width
                    ownerWindow: dash
                }

                Column {
                    visible: dash.currentIndex === 6
                    width: parent.width
                    spacing: 12

                    Row {
                        spacing: 12
                        AppLogo {
                            anchors.verticalCenter: parent.verticalCenter
                            size: 40
                        }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 2
                            Text {
                                text: "MediaFlyouts"
                                color: theme.textPrimary
                                font.pixelSize: 20
                                font.bold: true
                            }
                            Text {
                                text: qsTr("Version %1").arg(updateChecker.currentVersion) + " · " + updateChecker.installKindLabel
                                color: theme.textMuted
                                font.pixelSize: 12
                            }
                        }
                    }

                    Text {
                        width: parent.width
                        wrapMode: Text.WordWrap
                        text: qsTr("Fluent-style media, volume, lock-key and peripheral overlays for Windows, built with Qt 6.")
                        color: theme.textSecondary
                        font.pixelSize: 13
                        topPadding: 4
                    }

                    Row {
                        spacing: 12
                        topPadding: 8
                        Button {
                            text: qsTr("Check for updates")
                            enabled: !updateChecker.checking
                            onClicked: {
                                liveSettings.skippedUpdateVersion = ""
                                updateChecker.check()
                            }
                        }
                        Button {
                            visible: updateChecker.updateAvailable
                            text: qsTr("Get %1").arg(updateChecker.latestVersion)
                            onClicked: updateChecker.notifyUpdate()
                        }
                        Button {
                            text: qsTr("What's new")
                            onClicked: whatsNew.requestShow()
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: updateChecker.status
                            color: updateChecker.updateAvailable ? theme.accent : theme.textTertiary
                            font.pixelSize: 13
                        }
                    }

                    Button {
                        text: qsTr("User guide")
                        onClicked: dash.showUserGuide()
                    }

                    Text {
                        visible: updateChecker.updateAvailable
                        width: parent.width
                        wrapMode: Text.WordWrap
                        text: updateChecker.installKind === "store"
                              ? qsTr("This copy updates through the Microsoft Store.")
                              : updateChecker.installKind === "portable"
                              ? qsTr("Portable version: download the new ZIP from the release page and replace the app folder.")
                              : qsTr("The installer downloads inside the app. Click Install when it is ready. Your settings are kept.")
                        color: theme.textTertiary
                        font.pixelSize: 12
                    }

                    SettingRow {
                        width: parent.width
                        label: qsTr("Check for updates on launch")
                        description: qsTr("Automatically look for a newer release shortly after startup.")
                        value: settings.autoCheckUpdates
                        onToggled: settings.autoCheckUpdates = value
                    }

                    Text {
                        text: qsTr("Report a problem")
                        color: theme.textPrimary
                        font.pixelSize: 15
                        font.bold: true
                        topPadding: 12
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.WordWrap
                        text: qsTr("Create a report with the app log, your settings and system details, then attach it to a new GitHub issue. The issue page opens with a blank template. Nothing is sent until you post the issue. You can open the report and check its contents first.")
                        color: theme.textSecondary
                        font.pixelSize: 13
                    }
                    Row {
                        spacing: 12
                        Button {
                            text: qsTr("Create error report")
                            onClicked: errorReporter.createReport()
                        }
                        Button {
                            visible: errorReporter.lastReportPath !== ""
                            text: qsTr("Show report")
                            onClicked: errorReporter.revealReport()
                        }
                        Button {
                            visible: errorReporter.lastReportPath !== ""
                            text: qsTr("Open new issue")
                            onClicked: errorReporter.openIssuePage()
                        }
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.WordWrap
                        text: errorReporter.lastReportPath !== ""
                              ? errorReporter.status + " " + errorReporter.lastReportPath
                              : errorReporter.status
                        color: theme.textTertiary
                        font.pixelSize: 12
                    }

                    Text {
                        text: qsTr("Restart")
                        color: theme.textPrimary
                        font.pixelSize: 15
                        font.bold: true
                        topPadding: 12
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.WordWrap
                        text: qsTr("Saves an error report, then closes and reopens the app. Use it when a flyout or widget looks wrong: the report keeps the log of this session so the problem can be traced after the restart.")
                        color: theme.textSecondary
                        font.pixelSize: 13
                    }
                    Row {
                        spacing: 12
                        Button {
                            text: qsTr("Save report and restart")
                            onClicked: dash.requestShutdown("restart")
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: restarter.status
                            color: theme.textTertiary
                            font.pixelSize: 12
                        }
                    }

                    Rectangle {
                        width: 40
                        height: 40
                        radius: 8
                        color: repoHover.containsMouse ? theme.cardHover : theme.card
                        border.color: theme.border

                        Image {
                            anchors.centerIn: parent
                            width: 18
                            height: 18
                            source: theme.dark
                                     ? "qrc:/qt/qml/MediaFlyouts/Views/assets/github-mark-light.svg"
                                     : "qrc:/qt/qml/MediaFlyouts/Views/assets/github-mark-dark.svg"
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                            mipmap: true
                        }
                        ClickArea {
                            id: repoHover
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: Qt.openUrlExternally("https://github.com/lalitmeena04/MediaFlyouts-Releases")
                        }
                    }
                }
                Item {
                    objectName: "dashboardActionSpacer"
                    width: 1
                    height: dash.hasPendingChanges ? settingsActions.height + 18 : 0
                }
                }
            }
            Rectangle {
                id: settingsActions
                objectName: "dashboardSettingsActions"
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.rightMargin: 32
                anchors.bottomMargin: 18
                width: actionButtons.implicitWidth + 24
                height: actionButtons.implicitHeight + 16
                radius: 10
                color: theme.sidebar
                border.color: theme.border
                property real reveal: dash.hasPendingChanges ? 1 : 0
                visible: dash.hasPendingChanges || reveal > 0
                enabled: dash.hasPendingChanges
                opacity: reveal
                transform: Translate { y: (1 - settingsActions.reveal) * 20 }
                Behavior on reveal {
                    enabled: liveSettings && !liveSettings.reduceMotion
                    NumberAnimation { duration: 200; easing.type: Easing.OutCubic }
                }

                Row {
                    id: actionButtons
                    anchors.centerIn: parent
                    spacing: 12

                    Button {
                        id: discardButton
                        objectName: "discardSettingsButton"
                        property real progress: 0
                        enabled: dash.draftSettings !== null && dash.draftSettings.hasPendingChanges
                        text: qsTr("Cancel")
                        onPressedChanged: {
                            if(pressed)
                                discardProgress.restart()
                            else {
                                discardProgress.stop()
                                progress = 0
                            }
                        }
                        background: Rectangle {
                            radius: 6
                            color: theme.card
                            border.color: discardButton.visualFocus ? theme.accentControl : theme.border
                            clip: true
                            Rectangle {
                                objectName: "discardSettingsProgress"
                                width: parent.width * discardButton.progress
                                height: parent.height
                                radius: parent.radius
                                color: theme.accentControl
                            }
                        }
                        contentItem: Item {
                            implicitWidth: discardLabel.implicitWidth
                            implicitHeight: discardLabel.implicitHeight
                            Text {
                                id: discardLabel
                                anchors.fill: parent
                                text: discardButton.text
                                color: discardButton.enabled ? theme.textPrimary : theme.textMuted
                                font: discardButton.font
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                            Item {
                                objectName: "discardSettingsProgressTextClip"
                                width: Math.max(0, Math.min(parent.width,
                                    discardButton.width * discardButton.progress - discardButton.leftPadding))
                                height: parent.height
                                clip: true
                                Text {
                                    objectName: "discardSettingsProgressText"
                                    width: discardLabel.width
                                    height: discardLabel.height
                                    text: discardLabel.text
                                    color: theme.accentControlText
                                    font: discardLabel.font
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                        }
                        Behavior on progress {
                            enabled: !discardProgress.running && !liveSettings.reduceMotion
                            NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
                        }
                        NumberAnimation {
                            id: discardProgress
                            target: discardButton
                            property: "progress"
                            from: 0
                            to: 1
                            duration: 800
                            onFinished: {
                                dash.discardSettings()
                                discardButton.progress = 0
                            }
                        }
                    }

                    Button {
                        id: saveButton
                        objectName: "saveSettingsButton"
                        enabled: dash.draftSettings !== null && dash.draftSettings.hasPendingChanges
                        text: qsTr("Save")
                        onClicked: dash.saveSettings()
                        HoverHandler { id: saveHover }
                        transform: Translate {
                            x: saveButton.enabled && saveHover.hovered && !liveSettings.reduceMotion
                               ? Math.max(-4, Math.min(4, (saveHover.point.position.x - saveButton.width / 2) * 0.08)) : 0
                            y: saveButton.enabled && saveHover.hovered && !liveSettings.reduceMotion
                               ? Math.max(-3, Math.min(3, (saveHover.point.position.y - saveButton.height / 2) * 0.08)) : 0
                            Behavior on x { NumberAnimation { duration: Anim.hoverMs } }
                            Behavior on y { NumberAnimation { duration: Anim.hoverMs } }
                        }
                        background: Rectangle {
                            objectName: "saveSettingsBackground"
                            radius: 6
                            color: saveButton.enabled ? theme.accentControl : theme.card
                            border.color: saveButton.visualFocus ? theme.accentControl : theme.border
                        }
                        contentItem: Text {
                            text: saveButton.text
                            color: saveButton.enabled ? theme.accentControlText : theme.textMuted
                            font: saveButton.font
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            transform: Translate {
                                x: saveButton.enabled && saveHover.hovered && !liveSettings.reduceMotion
                                   ? Math.max(-2, Math.min(2, (saveHover.point.position.x - saveButton.width / 2) * 0.04)) : 0
                                y: saveButton.enabled && saveHover.hovered && !liveSettings.reduceMotion
                                   ? Math.max(-1, Math.min(1, (saveHover.point.position.y - saveButton.height / 2) * 0.04)) : 0
                                Behavior on x { NumberAnimation { duration: Anim.hoverMs } }
                                Behavior on y { NumberAnimation { duration: Anim.hoverMs } }
                            }
                        }
                    }
                }
            }
        }
    }

    FileDialog {
        id: exportDialog
        title: qsTr("Export settings")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("Settings files (*.ini)")]
        defaultSuffix: "ini"
        onAccepted: {
            if(!settings.exportTo(selectedFile)) {
                dash.settingsError = qsTr("Could not export settings.")
                settingsErrorDialog.open()
            }
        }
    }
    FileDialog {
        id: importDialog
        title: qsTr("Import settings")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Settings files (*.ini)")]
        onAccepted: {
            if(!settings.importFrom(selectedFile)) {
                dash.settingsError = qsTr("Could not import settings.")
                settingsErrorDialog.open()
            }
        }
    }
    ColorDialog {
        id: accentDialog
        objectName: "customAccentDialog"
        title: qsTr("Choose accent color")
        onAccepted: settings.customAccent = selectedColor
    }

    Popup {
        id: browserGuideDialog
        anchors.centerIn: parent
        width: Math.min(580, dash.width - 40)
        height: Math.min(500, dash.height - 40)
        modal: true
        focus: true
        padding: 20
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Card {
            radius: 8
        }
        contentItem: Column {
            spacing: 12

            Text {
                text: qsTr("Browser extension guide")
                color: theme.textPrimary
                font.pixelSize: 17
                font.bold: true
            }
            ScrollView {
                id: browserGuideScroll
                width: parent.width
                height: browserGuideDialog.height - 116
                clip: true

                Text {
                    width: browserGuideScroll.availableWidth
                    wrapMode: Text.WordWrap
                    text: qsTr("Chrome, Edge, and Brave (manual setup)\n1. Under Taskbar Widget > Browser artwork, select your browser and click Install browser extension.\n2. Turn on Developer mode on the browser extensions page.\n3. Click Load unpacked and select the opened chromium folder (not manifest.json).\n4. Confirm the warning. Keep MediaFlyouts in the same folder; repeat setup if it moves.\n\nFirefox: Select Firefox and click Install browser extension, then confirm in Mozilla Add-ons.\n\nThe extension shows tab icons when artwork is missing and lets Pause all pause audible tabs. Tab titles and favicons go to MediaFlyouts on your device, not the developer.")
                    color: theme.textSecondary
                    font.pixelSize: 13
                }
            }
            Item {
                width: parent.width
                height: guideClose.implicitHeight
                Button {
                    id: guideClose
                    text: qsTr("Cancel")
                    anchors.right: parent.right
                    onClicked: browserGuideDialog.close()
                }
            }
        }
    }

    Popup {
        id: userGuideDialog
        anchors.centerIn: parent
        width: Math.min(700, dash.width - 40)
        height: Math.min(560, dash.height - 40)
        modal: true
        focus: true
        padding: 20
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Card {
            radius: 8
        }
        contentItem: Column {
            spacing: 12

            Text {
                text: qsTr("User guide")
                color: theme.textPrimary
                font.pixelSize: 17
                font.bold: true
            }
            ScrollView {
                id: userGuideScroll
                width: parent.width
                height: userGuideDialog.height - 116
                clip: true

                Text {
                    width: userGuideScroll.availableWidth
                    wrapMode: Text.WordWrap
                    textFormat: Text.MarkdownText
                    text: dash.userGuideContent
                    color: theme.textSecondary
                    font.pixelSize: 13
                    onLinkActivated: function(link) {
                        if(link.startsWith("https://") || link.startsWith("http://"))
                            Qt.openUrlExternally(link)
                    }
                }
            }
            Item {
                width: parent.width
                height: userGuideClose.implicitHeight
                Button {
                    id: userGuideClose
                    text: qsTr("Cancel")
                    anchors.right: parent.right
                    onClicked: userGuideDialog.close()
                }
            }
        }
    }

    property string resetStatus: ""
    Timer {
        id: resetStatusTimer
        interval: 4000
        onTriggered: dash.resetStatus = ""
    }
    function resetToDefaults() {
        log.info("Dashboard: user restored default settings")
        settings.resetToDefaults()
        dash.resetStatus = qsTr("Defaults ready to save.")
        resetStatusTimer.restart()
    }

    // Reset drops every stored value. Ask first.
    Popup {
        id: resetConfirm
        anchors.centerIn: parent
        width: 380
        modal: true
        focus: true
        padding: 20
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Card {
            radius: 8
        }
        contentItem: Column {
            spacing: 12
            Text {
                text: qsTr("Restore default settings?")
                color: theme.textPrimary
                font.pixelSize: 15
                font.bold: true
            }
            Text {
                width: parent.width
                wrapMode: Text.WordWrap
                text: qsTr("All settings will return to their factory values when you save.")
                color: theme.textSecondary
                font.pixelSize: 13
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                topPadding: 4
                Button {
                    text: qsTr("Cancel")
                    onClicked: resetConfirm.close()
                }
                Button {
                    text: qsTr("Restore defaults")
                    onClicked: {
                        resetConfirm.close()
                        dash.resetToDefaults()
                    }
                }
            }
        }
    }
}
