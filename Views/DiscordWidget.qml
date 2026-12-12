import QtQuick
import QtQuick.Window
import QtQuick.Controls.Basic
import MediaFlyouts

DockableWidget {
    id: root
    logName: "DiscordWidget"
    property var mediaWidget: null
    property var peripheralsWidget: null
    property var stack: null
    property var controlsReturnWindow: null
    readonly property bool stacked: root.stack !== null && root.stack.enabled
    readonly property int avatarSize: settings.taskbarWidgetSize === 0 ? 24
        : (settings.taskbarWidgetSize === 2 ? 34 : 28)
    readonly property bool eligible: settings.onboardingCompleted && root.pollActive && !root.blocked
    readonly property bool pageActive: !root.stacked || root.stack.showsDiscord
    property bool pageShown: root.pageActive
    visible: root.eligible && root.pageShown
    pollActive: pro.discordVoiceChannelEnabled && discordVoice.channelActive && !settings.focusMode
    readonly property int naturalWidth: 116 + Math.min(avatars.count, 8) * (root.avatarSize + 6)
    readonly property int naturalHeight: root.avatarSize + 10
    width: root.stacked ? root.stack.frameWidth : root.naturalWidth
    height: root.stacked ? root.stack.frameHeight : root.naturalHeight
    precedingWidget: {
        if(root.stacked)
            return null
        if(root.peripheralsWidget && root.peripheralsWidget.visible)
            return root.peripheralsWidget
        return root.mediaWidget && root.mediaWidget.visible ? root.mediaWidget : null
    }

    onPageActiveChanged: {
        if(root.pageActive) {
            root.pageShown = true
            if(root.stacked)
                pageFx.enter()
            else
                pageFx.reset()
        } else {
            controlsMenu.close()
            tip.hide()
            pageFx.leave()
        }
    }

    SlideFade {
        id: pageFx
        target: content
        direction: root.stack ? root.stack.lastStep : 1
        onFinishedLeave: root.pageShown = false
    }

    WheelHandler {
        parent: root.contentItem
        enabled: root.pageActive
        onWheel: (event) => {
            if(root.stacked && event.angleDelta.y !== 0) {
                root.stack.cycle(event.angleDelta.y > 0 ? -1 : 1)
            } else {
                viewport.contentX = Math.max(0, Math.min(viewport.contentWidth - viewport.width,
                    viewport.contentX - (event.angleDelta.x || event.angleDelta.y) / 3))
            }
            event.accepted = true
        }
    }

    onVisibleChanged: {
        log.debug("DiscordWidget.visible=" + visible + " enabled=" + pro.discordVoiceChannelEnabled
            + " channelActive=" + discordVoice.channelActive + " blocked=" + root.blocked)
        if(visible)
            root.updatePosition()
        else {
            controlsMenu.close()
            tip.hide()
        }
    }

    WidgetTooltip { id: tip }
    Timer {
        id: errorTimer
        interval: 6000
        onTriggered: tip.hide()
    }
    Connections {
        target: discordVoice
        function onControlErrorOccurred(message) {
            if(root.visible) {
                tip.showAt(root.contentItem.mapToGlobal(root.width / 2, 0), message)
                errorTimer.restart()
            }
        }
    }
    Connections {
        target: discordVoice.participants
        function onModelReset() { controlsMenu.close() }
        function onRowsRemoved() { controlsMenu.close() }
    }

    function openControls(participant) {
        tip.hide()
        controlsMenu.targetParticipant = participant
        var anchor = root.contentItem.mapToGlobal(0, 0)
        var monitor = monitors.geometry(root.dockMonitor)
        controlsWindow.x = Math.max(monitor.x + 4, Math.min(anchor.x, monitor.x + monitor.width - controlsWindow.width - 4))
        controlsWindow.y = Math.max(monitor.y + 4, Math.min(anchor.y - controlsWindow.height - 8,
            monitor.y + monitor.height - controlsWindow.height - 4))
        controlsWindow.show()
        controlsMenu.open()
        controlsWindow.requestActivate()
    }

    function openAccessibleControls(returnWindow) {
        if(!root.eligible)
            return
        if(root.stacked)
            root.stack.wanted = root.stack.discordPage
        root.controlsReturnWindow = returnWindow
        root.openControls(null)
    }

    Window {
        id: controlsWindow
        objectName: "discordControlsWindow"
        transientParent: root
        flags: Qt.Popup | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
        color: "transparent"
        width: controlsMenu.width
        height: controlsMenu.implicitHeight
        onClosing: controlsMenu.close()
        onActiveChanged: {
            if(!active && visible) {
                root.controlsReturnWindow = null
                controlsMenu.close()
            }
        }
    }

    component VoiceMenuItem: MenuItem {
        id: action
        property string glyph: ""
        property bool destructive: false
        implicitHeight: Math.max(40, actionLabel.implicitHeight + 20)
        height: visible ? implicitHeight : 0
        leftPadding: 12
        rightPadding: 12
        topPadding: 10
        bottomPadding: 10
        readonly property color foreground: !enabled ? theme.textSecondary
            : (destructive ? (theme.dark ? "#FF9C9C" : "#B42332") : theme.textPrimary)
        background: Rectangle {
            radius: 7
            color: action.highlighted || action.hovered ? theme.cardHover : "transparent"
            border.width: action.visualFocus ? 1 : 0
            border.color: theme.accentSoft
            Behavior on color { ColorAnimation { duration: settings.reduceMotion ? 0 : Anim.hoverMs } }
        }
        contentItem: Item {
            implicitHeight: actionLabel.implicitHeight
            IconLabel {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                glyph: action.glyph
                size: 17
                color: action.foreground
            }
            Text {
                id: actionLabel
                objectName: "menuActionLabel"
                anchors.left: parent.left
                anchors.leftMargin: 29
                width: parent.width - 29
                text: action.text
                textFormat: Text.PlainText
                font.pixelSize: 13
                color: action.foreground
                wrapMode: Text.WordWrap
            }
        }
    }

    Menu {
        id: controlsMenu
        objectName: "discordControlsMenu"
        parent: controlsWindow.contentItem
        width: 300
        padding: 8
        margins: 0
        onClosed: {
            controlsWindow.hide()
            if(root.controlsReturnWindow) {
                var returnWindow = root.controlsReturnWindow
                root.controlsReturnWindow = null
                returnWindow.raise()
                returnWindow.requestActivate()
            }
        }
        background: Rectangle {
            objectName: "voiceMenuBackground"
            radius: 12
            color: theme.card
            border.color: theme.border
            border.width: 1
        }
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: settings.reduceMotion ? 0 : 100 }
        }
        exit: Transition {
            NumberAnimation { property: "opacity"; to: 0; duration: settings.reduceMotion ? 0 : 70 }
        }
        property var targetParticipant: null
        readonly property bool selfContext: targetParticipant === null
            || (discordVoice.currentUserId.length > 0 && targetParticipant.userId === discordVoice.currentUserId)
        readonly property bool otherParticipant: targetParticipant !== null
            && discordVoice.currentUserId.length > 0
            && targetParticipant.userId !== discordVoice.currentUserId

        MenuItem {
            enabled: false
            implicitHeight: 76
            padding: 10
            background: Item {}
            contentItem: Row {
                spacing: 12
                Rectangle {
                    width: 38
                    height: 38
                    radius: 19
                    anchors.verticalCenter: parent.verticalCenter
                    color: theme.accentBadge
                    IconLabel {
                        anchors.centerIn: parent
                        glyph: Fluent.headset
                        color: theme.accentSoft
                        size: 20
                    }
                    RoundedArt {
                        anchors.fill: parent
                        source: controlsMenu.targetParticipant ? controlsMenu.targetParticipant.avatarUrl : ""
                        radius: 19
                    }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 50
                    spacing: 5
                    Text {
                        width: parent.width
                        text: controlsMenu.targetParticipant ? controlsMenu.targetParticipant.displayName : discordVoice.channelName
                        textFormat: Text.PlainText
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                        color: theme.textPrimary
                        elide: Text.ElideRight
                    }
                    Text {
                        width: parent.width
                        text: discordVoice.voiceControlsAuthorized ? qsTr("Voice controls enabled") : qsTr("Read-only")
                        color: theme.textSecondary
                        font.pixelSize: 11
                        wrapMode: Text.WordWrap
                    }
                }
            }
        }
        Menu {
            id: participantsMenu
            objectName: "discordParticipantsMenu"
            title: qsTr("Participants")
            enabled: avatars.count > 0
            width: controlsMenu.width
            height: Math.min(implicitHeight, controlsWindow.height)
            overlap: width
            delegate: MenuItem {
                contentItem: Text {
                    text: parent.text
                    textFormat: Text.PlainText
                    color: theme.textPrimary
                    elide: Text.ElideRight
                }
            }
            Instantiator {
                model: discordVoice.participants
                delegate: Menu {
                    id: participantAction
                    required property string userId
                    required property string displayName
                    required property bool locallyMuted
                    objectName: "discordParticipantMenu-" + userId
                    title: displayName
                    enabled: discordVoice.currentUserId.length > 0
                        && userId !== discordVoice.currentUserId
                    width: controlsMenu.width
                    height: Math.min(implicitHeight, controlsWindow.height)
                    overlap: width
                    VoiceMenuItem {
                        objectName: "discordParticipantMenuAction-" + participantAction.userId
                        glyph: Fluent.headphones
                        text: participantAction.locallyMuted ? qsTr("Unmute for me") : qsTr("Mute for me")
                        enabled: discordVoice.canControlVoice
                        onTriggered: discordVoice.setParticipantMuted(participantAction.userId,
                            !participantAction.locallyMuted)
                    }
                }
                onObjectAdded: (index, object) => participantsMenu.insertMenu(index, object)
                onObjectRemoved: (index, object) => participantsMenu.removeMenu(object)
            }
        }
        VoiceMenuItem {
            objectName: "authorizeVoiceControls"
            text: discordVoice.connected ? qsTr("Enable voice controls") : qsTr("Reconnect")
            glyph: discordVoice.connected ? Fluent.flash : Fluent.repeatAll
            visible: !discordVoice.voiceControlsAuthorized
            enabled: !discordVoice.voiceControlsAuthorized && pro.discordVoiceChannelEnabled && !discordVoice.connectionBusy
            onTriggered: discordVoice.connected ? discordVoice.authorizeVoiceControls() : discordVoice.reconnect()
        }
        VoiceMenuItem {
            objectName: "selfMuteControl"
            visible: controlsMenu.selfContext
            glyph: discordVoice.selfMuted ? Fluent.speakerMute : Fluent.speaker2
            text: discordVoice.selfMuted ? qsTr("Unmute microphone") : qsTr("Mute microphone")
            enabled: controlsMenu.selfContext && discordVoice.canControlVoice && discordVoice.voiceSettingsKnown
            onTriggered: discordVoice.setSelfMuted(!discordVoice.selfMuted)
        }
        VoiceMenuItem {
            objectName: "selfDeafenControl"
            visible: controlsMenu.selfContext
            glyph: Fluent.headset
            text: discordVoice.selfDeafened ? qsTr("Undeafen myself") : qsTr("Deafen myself")
            enabled: controlsMenu.selfContext && discordVoice.canControlVoice && discordVoice.voiceSettingsKnown
            onTriggered: discordVoice.setSelfDeafened(!discordVoice.selfDeafened)
        }
        VoiceMenuItem {
            objectName: "unmuteAndUndeafenControl"
            visible: controlsMenu.selfContext
            glyph: Fluent.speaker2
            text: qsTr("Unmute & undeafen")
            enabled: controlsMenu.selfContext && discordVoice.canControlVoice && discordVoice.voiceSettingsKnown
                && discordVoice.selfMuted && discordVoice.selfDeafened
            onTriggered: discordVoice.unmuteAndUndeafen()
        }
        VoiceMenuItem {
            objectName: "participantMuteControl"
            glyph: Fluent.headphones
            visible: controlsMenu.otherParticipant
            text: controlsMenu.otherParticipant && controlsMenu.targetParticipant.locallyMuted
                ? qsTr("Unmute for me") : qsTr("Mute for me")
            enabled: controlsMenu.otherParticipant && discordVoice.canControlVoice
            onTriggered: discordVoice.setParticipantMuted(controlsMenu.targetParticipant.userId,
                !controlsMenu.targetParticipant.locallyMuted)
        }
        MenuSeparator {
            objectName: "selfControlsSeparator"
            visible: controlsMenu.selfContext
            height: visible ? implicitHeight : 0
            topPadding: 6
            bottomPadding: 6
            contentItem: Rectangle { implicitHeight: 1; color: theme.border }
        }
        VoiceMenuItem {
            objectName: "leaveVoiceControl"
            visible: controlsMenu.selfContext
            glyph: Fluent.dismiss
            destructive: true
            text: qsTr("Leave voice channel")
            enabled: controlsMenu.selfContext && discordVoice.canControlVoice
            onTriggered: discordVoice.leaveVoiceChannel()
        }
    }

    Rectangle {
        id: content
        width: root.naturalWidth
        height: root.naturalHeight
        anchors.centerIn: parent
        transform: Translate { y: pageFx.offset }
        radius: 6
        color: hover.hovered ? root.hoverBg : "transparent"
        Behavior on color { ColorAnimation { duration: Anim.hoverMs } }
        HoverHandler { id: hover }

        Row {
            id: channel
            anchors.left: parent.left
            anchors.leftMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            spacing: 5

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: Fluent.headset
                font.family: Fluent.fontFamily
                font.pixelSize: 16
                color: root.accent
            }
            Column {
                width: 80
                anchors.verticalCenter: parent.verticalCenter
                Text {
                    objectName: "discordChannelName"
                    width: parent.width
                    text: discordVoice.channelName
                    textFormat: Text.PlainText
                    color: root.fgPrimary
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
                Text {
                    objectName: "discordGuildName"
                    width: parent.width
                    text: discordVoice.guildName.length > 0 ? discordVoice.guildName : qsTr("Discord")
                    textFormat: Text.PlainText
                    color: root.fgSecondary
                    font.pixelSize: 9
                    elide: Text.ElideRight
                }
            }
        }
        MouseArea {
            objectName: "discordChannelControl"
            anchors.fill: channel
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            cursorShape: Qt.PointingHandCursor
            Accessible.role: Accessible.Button
            Accessible.name: discordVoice.guildName.length > 0
                ? discordVoice.guildName + " - " + discordVoice.channelName : discordVoice.channelName
            Accessible.onPressAction: root.openControls(null)
            onClicked: root.openControls(null)
            onEntered: tip.showAt(mapToGlobal(width / 2, 0),
                discordVoice.guildName.length > 0
                    ? qsTr("%1 - %2").arg(discordVoice.guildName).arg(discordVoice.channelName)
                    : discordVoice.channelName)
            onExited: tip.hide()
        }

        Flickable {
            id: viewport
            objectName: "discordAvatarViewport"
            anchors.left: parent.left
            anchors.leftMargin: 112
            anchors.right: parent.right
            anchors.rightMargin: 4
            anchors.verticalCenter: parent.verticalCenter
            height: root.avatarSize + 6
            contentWidth: avatarRow.width
            contentHeight: height
            flickableDirection: Flickable.HorizontalFlick
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }
            Row {
                id: avatarRow
                spacing: 6
                Repeater {
                    id: avatars
                    model: discordVoice.participants
                    delegate: Item {
                        id: participant
                        required property string userId
                        required property string displayName
                        required property string avatarUrl
                        required property bool muted
                        required property bool deafened
                        required property bool speaking
                        required property bool locallyMuted
                        objectName: "discordParticipant-" + userId
                        width: root.avatarSize
                        height: root.avatarSize + 6

                        Rectangle {
                            id: speakingRing
                            objectName: "speakingRing"
                            anchors.centerIn: parent
                            width: root.avatarSize
                            height: width
                            radius: width / 2
                            color: root.artPlaceholder
                            border.width: participant.speaking ? 2 : 1
                            border.color: participant.speaking ? "#43B581" : root.divider
                            Behavior on border.color {
                                ColorAnimation { duration: settings.reduceMotion ? 0 : Anim.hoverMs }
                            }
                            Text {
                                anchors.centerIn: parent
                                text: participant.displayName.slice(0, 1).toUpperCase()
                                textFormat: Text.PlainText
                                color: root.fgPrimary
                                font.pixelSize: 12
                            }
                            RoundedArt {
                                anchors.fill: parent
                                anchors.margins: 3
                                source: participant.avatarUrl
                                radius: width / 2
                            }
                        }
                        Rectangle {
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            width: 12
                            height: 12
                            radius: 6
                            visible: participant.muted || participant.deafened
                            color: "#ED4245"
                            Text {
                                anchors.centerIn: parent
                                text: participant.deafened ? Fluent.headset : Fluent.speakerMute
                                font.family: Fluent.fontFamily
                                font.pixelSize: 9
                                color: "white"
                            }
                        }
                        MouseArea {
                            objectName: "discordParticipantControl-" + participant.userId
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            cursorShape: Qt.PointingHandCursor
                            Accessible.role: Accessible.Button
                            Accessible.name: participant.displayName
                            Accessible.onPressAction: root.openControls(participant)
                            onClicked: root.openControls(participant)
                            onEntered: tip.showAt(mapToGlobal(width / 2, 0), participant.displayName
                                + (participant.deafened ? qsTr(" (Deafened)")
                                    : (participant.muted ? qsTr(" (Muted)") : "")))
                            onExited: tip.hide()
                        }
                    }
                }
            }
        }
    }
}
