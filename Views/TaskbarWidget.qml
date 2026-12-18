import QtQuick
import QtQuick.Window
import MediaFlyouts

DockableWidget {
    id: root
    readonly property int pauseAllSlot: 24
    readonly property bool compact: settings.taskbarWidgetSize === 0
    readonly property bool large: settings.taskbarWidgetSize === 2
    readonly property int naturalWidth: (root.compact ? 184 : (root.large ? 260 : 220))
        + (root.pauseAllVisible && nowPlaying.hasMedia ? root.pauseAllSlot : 0)
    readonly property int naturalHeight: root.compact ? 36 : (root.large ? 44 : 40)
    width: root.stacked ? root.stack.frameWidth : root.naturalWidth
    height: root.stacked ? root.stack.frameHeight : root.naturalHeight
    logName: "TaskbarWidget"
    pollActive: settings.taskbarWidgetEnabled && nowPlaying.hasMedia && !settings.focusMode && !root.userHidden

    readonly property bool pauseAllVisible: pro.taskbarWidgetPauseAllEnabled
    readonly property bool showPlayAll: pro.taskbarWidgetPlayAllEnabled && nowPlaying.canResumeAll
    readonly property bool pauseAllButtonShown: root.pauseAllVisible
                && nowPlaying.hasMedia && (pro.taskbarWidgetPlayAllEnabled || !nowPlaying.canResumeAll)

    property var stack: null
    readonly property bool stacked: root.stack !== null && root.stack.enabled

    readonly property bool eligible: settings.onboardingCompleted && settings.taskbarWidgetEnabled
                && nowPlaying.hasMedia && !settings.focusMode && !root.userHidden && !root.blocked
                && settings.playerAllowed(nowPlaying.playerName, nowPlaying.playerDisplayName)
    readonly property bool pageActive: !root.stacked || root.stack.showsMedia
    property bool pageShown: root.pageActive
    property bool userHidden: false
    visible: root.eligible && root.pageShown

    onPageActiveChanged: {
        if(root.pageActive) {
            root.pageShown = true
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

    property int sessionStep: 1
    readonly property int sessionIndex: nowPlaying.selectedSessionIndex
    onSessionIndexChanged: if(root.visible) sessionFx.enter()
    SlideFade {
        id: sessionFx
        target: mediaRow
        distance: 24
        direction: root.sessionStep
    }
    function switchSession(step) {
        root.sessionStep = step
        nowPlaying.cycleSession(step)
    }

    onVisibleChanged: {
        log.debug("TaskbarWidget.visible=" + visible
            + " onboardingCompleted=" + settings.onboardingCompleted
            + " enabled=" + settings.taskbarWidgetEnabled
            + " hasMedia=" + nowPlaying.hasMedia
            + " playerAllowed=" + settings.playerAllowed(nowPlaying.playerName, nowPlaying.playerDisplayName)
            + " blocked=" + root.blocked
            + " monitor=" + settings.taskbarWidgetMonitor)
        if(visible)
            updatePosition()
    }
    onWidthChanged: if(root.visible) updatePosition()

    signal activated()

    function toggleVisibility() {
        root.userHidden = !root.userHidden
    }

    readonly property bool visualizerLive: root.visible && pro.visualizerEnabled && !settings.reduceMotion
    onVisualizerLiveChanged: root.visualizerLive ? audioCapture.start() : audioCapture.stop()

    Component.onCompleted: {
        updatePosition()
        if(root.visualizerLive)
            audioCapture.start()
    }

    property bool scrollCooldown: false
    Timer {
        id: cooldownTimer
        interval: 280
        onTriggered: root.scrollCooldown = false
    }

    WidgetTooltip {
        id: widgetTip
    }

    Rectangle {
        id: card
        anchors.fill: parent
        radius: 6
        color: hover.hovered ? root.hoverBg : "transparent"
        Behavior on color { ColorAnimation { duration: Anim.hoverMs } }

        HoverHandler {
            id: hover
        }

        ClickArea {
            anchors.fill: parent
            property real pressX: 0
            property bool swiped: false
            onPressed: (mouse) => { pressX = mouse.x; swiped = false }
            onPositionChanged: (mouse) => {
                if(!swiped && nowPlaying.sessionCount > 1 && Math.abs(mouse.x - pressX) > 40) {
                    root.switchSession(mouse.x < pressX ? 1 : -1)
                    swiped = true
                }
            }
            onClicked: if(!swiped && nowPlaying.hasMedia) root.activated()
            onWheel: (wheel) => {
                if(root.stacked) {
                    root.stack.cycle(wheel.angleDelta.y > 0 ? -1 : 1)
                    return
                }
                if(nowPlaying.sessionCount > 1 && !root.scrollCooldown) {
                    root.switchSession(wheel.angleDelta.y > 0 ? -1 : 1)
                    root.scrollCooldown = true
                    cooldownTimer.restart()
                }
            }
        }

        Item {
            id: content
            width: root.naturalWidth
            height: root.naturalHeight
            anchors.centerIn: parent
            transform: Translate { y: pageFx.offset }

            TaskbarVisualizer {
                id: visualizer
                visible: pro.visualizerEnabled && !settings.reduceMotion
                accent: root.accent
                anchors.fill: parent
                anchors.margins: 3
                anchors.rightMargin: 3 + (root.pauseAllVisible && nowPlaying.hasMedia ? root.pauseAllSlot : 0)
            }

            Row {
                z: 50
                visible: nowPlaying.sessionCount > 1
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 2
                spacing: 3
                Repeater {
                    model: nowPlaying.sessionCount
                    delegate: Rectangle {
                        required property int index
                        width: 4
                        height: 4
                        radius: 2
                        color: index === nowPlaying.selectedSessionIndex ? root.accent : root.fgMuted
                        Behavior on color { ColorAnimation { duration: Anim.moveMs } }
                    }
                }
            }

            Row {
                id: mediaRow
                anchors.left: parent.left
                anchors.leftMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                transform: Translate { x: sessionFx.offset }

                Rectangle {
                    width: root.compact ? 24 : (root.large ? 34 : 30)
                    height: width
                    radius: 5
                    color: root.artPlaceholder
                    Behavior on color { ColorAnimation { duration: Anim.moveMs } }
                    clip: true
                    anchors.verticalCenter: parent.verticalCenter

                    RoundedArt {
                        anchors.fill: parent
                        source: nowPlaying.artSource
                        visible: nowPlaying.hasArt
                        radius: 5
                    }

                    Text {
                        anchors.centerIn: parent
                        visible: !nowPlaying.hasArt
                        text: Fluent.musicNote
                        font.family: Fluent.fontFamily
                        color: root.accent
                        font.pixelSize: root.compact ? 15 : (root.large ? 20 : 18)
                    }

                    Rectangle {
                        anchors.fill: parent
                        radius: 5
                        visible: pro.taskbarWidgetShowPauseOverlay && nowPlaying.hasMedia && !nowPlaying.isPlaying
                        color: "#99000000"
                        Text {
                            anchors.centerIn: parent
                            text: Fluent.pause
                            font.family: Fluent.fontFamily
                            color: "white"
                            font.pixelSize: 13
                        }
                    }
                }

                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 0
                    width: controlsRow.visible ? (root.compact ? 80 : (root.large ? 148 : 78))
                        : (root.compact ? 120 : (root.large ? 172 : 132))

                    Item {
                        id: titleClip
                        width: parent.width
                        height: titleText.implicitHeight
                        clip: true

                        TextMetrics {
                            id: titleMetrics
                            font: titleText.font
                            text: titleText.text
                        }

                        Text {
                            id: titleText
                            text: nowPlaying.title
                            color: root.fgPrimary
                            Behavior on color { ColorAnimation { duration: Anim.moveMs } }
                            font.pixelSize: root.large ? 13 : (root.compact ? 11 : 12)
                            property bool overflow: !settings.reduceMotion && pro.taskbarWidgetScrollingEnabled
                                && titleMetrics.width > titleClip.width
                            width: overflow ? titleMetrics.width : titleClip.width
                            elide: overflow ? Text.ElideNone : Text.ElideRight
                            onOverflowChanged: if(!overflow) x = 0

                            SequentialAnimation on x {
                                running: titleText.overflow
                                loops: Animation.Infinite
                                PauseAnimation { duration: 1200 }
                                NumberAnimation { from: 0; to: Math.min(0, titleClip.width - titleMetrics.width); duration: 3200 }
                                PauseAnimation { duration: 1200 }
                                NumberAnimation { to: 0; duration: 600 }
                            }
                        }
                    }

                    Text {
                        width: parent.width
                        text: nowPlaying.artist
                        color: root.fgSecondary
                        Behavior on color { ColorAnimation { duration: Anim.moveMs } }
                        font.pixelSize: root.large ? 12 : (root.compact ? 10 : 11)
                        elide: Text.ElideRight
                    }
                }

                Row {
                    id: controlsRow
                    visible: pro.taskbarWidgetControlsEnabled && nowPlaying.hasMedia
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6

                    WidgetButton {
                        glyph: Fluent.previous
                        size: 14
                        idleColor: root.fgControl
                        hoverColor: root.fgPrimary
                        tip: widgetTip
                        tooltip: qsTr("Previous")
                        onClicked: nowPlaying.previous()
                    }
                    WidgetButton {
                        glyph: nowPlaying.isPlaying ? Fluent.pause : Fluent.play
                        size: 16
                        idleColor: root.fgPrimary
                        hoverColor: root.fgPrimary
                        tip: widgetTip
                        tooltip: nowPlaying.isPlaying ? qsTr("Pause") : qsTr("Play")
                        onClicked: nowPlaying.playPause()
                    }
                    WidgetButton {
                        glyph: Fluent.next
                        size: 14
                        idleColor: root.fgControl
                        hoverColor: root.fgPrimary
                        tip: widgetTip
                        tooltip: qsTr("Next")
                        onClicked: nowPlaying.next()
                    }
                }
            }

            WidgetButton {
                id: pauseAllButton
                visible: root.pauseAllVisible && nowPlaying.hasMedia
                opacity: root.pauseAllButtonShown ? 1 : 0
                enabled: root.pauseAllButtonShown
                Behavior on opacity { NumberAnimation { duration: Anim.hoverMs } }
                anchors.right: parent.right
                anchors.rightMargin: 3
                anchors.verticalCenter: parent.verticalCenter
                width: root.pauseAllSlot
                glyph: root.showPlayAll ? Fluent.playCircle : Fluent.pauseCircle
                size: 16
                idleColor: root.fgControl
                hoverColor: root.fgPrimary
                tip: widgetTip
                tooltip: root.showPlayAll ? qsTr("Play all") : qsTr("Pause all")
                onClicked: root.showPlayAll ? nowPlaying.playAll() : nowPlaying.pauseAll()
            }
        }
    }
}
