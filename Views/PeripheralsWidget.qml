import QtQuick
import QtQuick.Window
import MediaFlyouts

DockableWidget {
    id: root
    logName: "PeripheralsWidget"
    pollActive: pro.peripheralsWidgetEnabled && !settings.focusMode && !root.userHidden
    property var mediaWidget: null
    property var stack: null
    readonly property bool stacked: root.stack !== null && root.stack.enabled
    property bool userHidden: false

    readonly property var devices: {
        var picked = []
        var all = batteryStatus.devices
        var excluded = settings.peripheralsWidgetExcluded
        var wiredOn = settings.peripheralsWidgetWiredEnabled
        for(var i = 0; i < all.length; i++) {
            if(all[i].connectionKind === "usb" && !wiredOn)
                continue
            if(excluded.indexOf(all[i].name) === -1)
                picked.push(all[i])
        }
        return picked
    }
    readonly property var dongleDevices: devices.filter(function(device) {
        return device.connectionKind === "wireless"
    })
    readonly property var bluetoothDevices: devices.filter(function(device) {
        return device.connectionKind === "bluetooth" || device.connectionKind === "ble"
    })
    readonly property var wiredDevices: devices.filter(function(device) {
        return device.connectionKind === "usb"
    })
    readonly property var deviceSections: [
        { "label": qsTr("2.4 GHz"), "devices": dongleDevices },
        { "label": qsTr("Bluetooth"), "devices": bluetoothDevices },
        { "label": qsTr("Wired"), "devices": wiredDevices }
    ].filter(function(section) { return section.devices.length > 0 })
    readonly property string activeSection: root.stacked ? root.stack.activeSection : ""
    property string displayedSection: ""
    readonly property var shownSections: {
        if(root.displayedSection === "")
            return deviceSections
        return deviceSections.filter(function(section) { return section.label === root.displayedSection })
    }

    onStackedChanged: {
        if(!root.stacked) {
            root.displayedSection = ""
            pageFx.reset()
        }
    }
    onActiveSectionChanged: {
        if(!root.pageActive)
            return
        if(!root.pageShown || !root.stacked) {
            root.displayedSection = root.activeSection
            return
        }
        if(root.displayedSection !== root.activeSection)
            pageFx.replace(function() { root.displayedSection = root.activeSection })
    }

    function sectionGlyph(label) {
        if(label === "Bluetooth")
            return Fluent.bluetooth
        if(label === "Wired")
            return Fluent.plugConnected
        return Fluent.usbStick
    }

    function sectionWidth(section) {
        return section.devices.length * (root.naturalHeight - 6 + 6) + 22
    }
    function toggleVisibility() {
        root.userHidden = !root.userHidden
    }
    function sectionsWidth(sections) {
        var total = 0
        for(var i = 0; i < sections.length; i++)
            total += sectionWidth(sections[i])
        return Math.max(32, total + Math.max(0, sections.length - 1) * 14)
    }
    readonly property int naturalWidth: root.sectionsWidth(root.shownSections)
    readonly property int allSectionsWidth: root.sectionsWidth(root.deviceSections)
    readonly property int naturalHeight: settings.taskbarWidgetSize === 0 ? 28
        : (settings.taskbarWidgetSize === 2 ? 40 : 32)
    readonly property int widestSectionWidth: {
        var widest = 32
        for(var i = 0; i < deviceSections.length; i++)
            widest = Math.max(widest, sectionWidth(deviceSections[i]))
        return widest
    }
    width: root.stacked ? root.stack.frameWidth : root.naturalWidth
    height: root.stacked ? root.stack.frameHeight : root.naturalHeight

    readonly property bool eligible: settings.onboardingCompleted && pro.peripheralsWidgetEnabled
        && devices.length > 0 && !settings.focusMode && !root.userHidden && !root.blocked
    readonly property bool pageActive: !root.stacked || root.stack.showsPeripherals
    property bool pageShown: root.pageActive
    visible: root.eligible && root.pageShown

    onPageActiveChanged: {
        if(root.pageActive) {
            root.pageShown = true
            root.displayedSection = root.activeSection
            if(root.stacked)
                pageFx.enter()
            else
                pageFx.reset()
        } else {
            pageFx.leave()
        }
    }

    SlideFade {
        id: pageFx
        target: content
        direction: root.stack ? root.stack.lastStep : 1
        onFinishedLeave: root.pageShown = false
    }

    property bool positioned: false
    Behavior on x {
        enabled: root.positioned
        NumberAnimation { duration: Anim.moveMs; easing.type: Easing.OutQuad }
    }

    function updatePosition() {
        var extraOffset = 0
        if(!root.stacked && root.mediaWidget && root.mediaWidget.visible)
            extraOffset = root.mediaWidget.width + 8
        var p = taskbar.widgetPosition(settings.taskbarWidgetMonitor, settings.taskbarWidgetSide,
                                       settings.taskbarWidgetOffset + extraOffset, width, height)
        root.x = p.x
        root.y = p.y
        if(root.visible)
            taskbar.pinAboveTaskbar(root)
        root.positioned = true
    }

    onVisibleChanged: {
        log.debug("PeripheralsWidget.visible=" + visible
            + " onboardingCompleted=" + settings.onboardingCompleted
            + " enabled=" + pro.peripheralsWidgetEnabled
            + " deviceCount=" + devices.length
            + " userHidden=" + root.userHidden
            + " blocked=" + root.blocked
            + " monitor=" + settings.taskbarWidgetMonitor)
        if(visible)
            updatePosition()
    }

    Connections {
        target: batteryStatus
        function onDevicesChanged() { root.updatePosition() }
    }
    Connections {
        target: root.mediaWidget
        function onVisibleChanged() { root.updatePosition() }
        function onWidthChanged() { root.updatePosition() }
    }

    // Popup or ToolTip would clip to this window bounds.
    WidgetTooltip {
        id: tip
    }

    function showTip(globalPoint, text) {
        tip.showAt(globalPoint, text)
    }
    function hideTip() {
        tip.hide()
    }

    Rectangle {
        anchors.fill: parent
        radius: 6
        color: cardHover.hovered ? root.hoverBg : "transparent"
        Behavior on color { ColorAnimation { duration: Anim.hoverMs } }

        HoverHandler {
            id: cardHover
        }

        WheelHandler {
            enabled: root.stacked
            onWheel: (event) => root.stack.cycle(event.angleDelta.y > 0 ? -1 : 1)
        }

        Row {
            id: content
            anchors.centerIn: parent
            spacing: 7
            transform: Translate { y: pageFx.offset }

            Repeater {
                model: root.shownSections
                delegate: Row {
                    required property int index
                    required property var modelData
                    spacing: 5

                    Rectangle {
                        visible: index > 0
                        width: 1
                        height: root.naturalHeight - 4
                        anchors.verticalCenter: parent.verticalCenter
                        color: root.divider
                    }

                    Row {
                        spacing: 6

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: root.sectionGlyph(modelData.label)
                            font.family: Fluent.fontFamily
                            font.pixelSize: settings.taskbarWidgetSize === 0 ? 15
                                : (settings.taskbarWidgetSize === 2 ? 20 : 17)
                            color: root.accent
                            Behavior on color { ColorAnimation { duration: Anim.moveMs } }
                        }

                        Repeater {
                            model: modelData.devices
                            delegate: BatteryRing {
                                    id: deviceRing
                                    required property var modelData
                                    width: root.naturalHeight - 6
                                    height: width
                                    thickness: 3
                                    percent: modelData.percent
                                    charging: modelData.charging
                                    showGauge: DeviceIcons.hasBattery(modelData.connectionKind, modelData.percent)
                                    trackColor: root.lightBackdrop ? "#C8C8C8" : "#3A3A3A"
                                    outlineColor: root.lightBackdrop ? "#8A8A8A" : theme.textMuted
                                    unknownColor: root.lightBackdrop ? "#8A8A8A" : theme.textMuted
                                    badgeBackground: root.lightBackdrop ? "#F3F3F3" : theme.card

                                    Text {
                                        anchors.centerIn: parent
                                        text: DeviceIcons.glyph(modelData.name, modelData.connectionKind, modelData.category)
                                        font.family: DeviceIcons.family(modelData.name, modelData.connectionKind, modelData.category)
                                        font.pixelSize: 13
                                        color: root.accent
                                        Behavior on color { ColorAnimation { duration: Anim.moveMs } }
                                    }

                                    Item {
                                        anchors.fill: parent

                                        HoverHandler {
                                            onHoveredChanged: {
                                                if(hovered) {
                                                    var tipText = settings.peripheralNames[modelData.name] || modelData.name
                                                    if(DeviceIcons.hasBattery(modelData.connectionKind, modelData.percent)) {
                                                        tipText += modelData.percent >= 0 ? " \u2014 " + modelData.percent + "%" : qsTr(" \u2014 battery unknown")
                                                        if(modelData.charging)
                                                            tipText += " \u26A1"
                                                    }
                                                    var link = DeviceIcons.transport(modelData.connectionKind)
                                                    if(link)
                                                        tipText += "   \u00B7 " + link
                                                    var parts = []
                                                    for(var i = 0; i < modelData.components.length; i++) {
                                                        var c = modelData.components[i]
                                                        parts.push(c.label + " " + c.percent + "%" + (c.charging ? " \u26A1" : ""))
                                                    }
                                                    if(parts.length > 1)
                                                        tipText += "\n" + parts.join("   ")
                                                    root.showTip(deviceRing.mapToGlobal(deviceRing.width / 2, 0), tipText)
                                                } else {
                                                    root.hideTip()
                                                }
                                            }
                                        }
                                    }
                                }
                        }
                    }
                }
            }
        }
    }
}
