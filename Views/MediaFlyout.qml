import QtQuick
import QtQuick.Window
import MediaFlyouts

FlyoutBase {
    id: root
    logName: "MediaFlyout"
    property bool showingNowPlaying: false
    snapOnResize: true
    hideInterval: showingNowPlaying ? settings.nextUpDuration : settings.flyoutDuration

    readonly property bool compact: settings.compactLayout
    readonly property int artSize: compact ? 52 : 76
    readonly property int cardMargin: 8
    readonly property int contentMargin: 14

    readonly property color accentColor: settings.accentFromArt && nowPlaying.hasArt ? nowPlaying.artAccent : theme.accent

    // 0 = Now Playing view. 1 = controls view. This one value drives the whole transition.
    readonly property real morphTarget: showingNowPlaying ? 0 : 1
    property real morph: morphTarget
    readonly property bool morphing: morph !== morphTarget
    Behavior on morph {
        enabled: root.visible && Anim.morphMs > 0
        NumberAnimation {
            duration: Anim.morphMs
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Anim.softLanding
        }
    }

    readonly property int summaryWidth: summary.implicitWidth
    readonly property int summaryHeight: summary.implicitHeight
    readonly property int controlsWidth: compact ? 330 : 380
    readonly property int controlsHeight: Math.max(compact ? 96 : (settings.seekbarEnabled ? 150 : 112),
                                                   Math.ceil(Math.max(artSize, mediaDetails.implicitHeight))
                                                   + 2 * (cardMargin + contentMargin))
    readonly property real frameWidth: mix(summaryWidth, controlsWidth)
    readonly property real frameHeight: mix(summaryHeight, controlsHeight)

    // Native resizes are not smooth. The window takes both sizes during the
    // transition and the card animates inside it.
    readonly property real windowWidth: morphing ? Math.max(summaryWidth, controlsWidth) : frameWidth
    readonly property real windowHeight: morphing ? Math.max(summaryHeight, controlsHeight) : frameHeight
    width: windowWidth
    height: windowHeight

    function mix(from, to) {
        return from + (to - from) * root.morph
    }

    // Progress of one part of the transition, between two morph values.
    function phase(from, to) {
        return Math.max(0, Math.min(1, (root.morph - from) / (to - from)))
    }

    // The Now Playing view leaves first. Then the control rows come in one after another.
    function reveal(row) {
        return phase(0.3 + row * 0.07, 1)
    }

    property bool prevAlwaysDisplay: settings.mediaFlyoutAlwaysDisplay

    function showFlyout(force, summaryRequested, reason) {
        var trigger = reason || (summaryRequested ? "next-up" : (force === true ? "manual" : "media"))
        if(settings.focusMode && force !== true)
            return logBlocked("focus-mode", trigger)
        if(!settings.onboardingCompleted)
            return logBlocked("onboarding", trigger)
        if(summaryRequested ? !settings.nextUpEnabled || !nowPlaying.hasMedia : !settings.mediaFlyoutEnabled)
            return logBlocked("disabled-or-no-media", trigger)
        if(!capabilities.mediaSessionAvailable)
            return logBlocked("media-unavailable", trigger)
        if(fullscreen.shouldBlock(settings.disableOnFullscreen,
                                  settings.effectiveFlyoutMonitor(settings.effectiveFlyoutPosition(settings.mediaFlyoutPosition), settings.flyoutMonitor)))
            return logBlocked("fullscreen", trigger)
        if(nowPlaying.hasMedia && !settings.playerAllowed(nowPlaying.playerName, nowPlaying.playerDisplayName))
            return logBlocked("player-filtered", trigger)
        showingNowPlaying = summaryRequested === true && !(settings.mediaFlyoutEnabled && settings.mediaFlyoutAlwaysDisplay)
        present(trigger)
        if(!showingNowPlaying && settings.mediaFlyoutAlwaysDisplay)
            stopAutoHide("always-display")
    }

    Connections {
        target: nowPlaying
        function onTrackUpdated() {
            log.event(root.logName + ".trigger", "event=track-updated hasMedia=" + nowPlaying.hasMedia
                + " playbackEnabled=" + settings.mediaFlyoutOnPlayback)
            if(!nowPlaying.hasMedia)
                root.hideFlyout("media-ended")
            else if(settings.mediaFlyoutOnPlayback)
                root.showFlyout(false, false, "playback")
        }
        function onNextUpRequested() {
            log.event(root.logName + ".trigger", "event=next-up")
            root.showFlyout(false, true)
        }
        function onSeekDetected() {
            log.event(root.logName + ".trigger", "event=seek hasMedia=" + nowPlaying.hasMedia
                + " seekEnabled=" + settings.mediaFlyoutOnSeek)
            if(settings.mediaFlyoutOnSeek && nowPlaying.hasMedia)
                root.showFlyout(false, false, "seek")
        }
    }

    Connections {
        target: settings
        function onChanged() {
            if(!root.prevAlwaysDisplay && settings.mediaFlyoutAlwaysDisplay && settings.mediaFlyoutEnabled && root.visible) {
                root.showingNowPlaying = false
                root.stopAutoHide("always-display")
            }
            if(root.prevAlwaysDisplay && !settings.mediaFlyoutAlwaysDisplay && root.visible)
                root.restartAutoHide("always-display-disabled")
            root.prevAlwaysDisplay = settings.mediaFlyoutAlwaysDisplay
        }
    }

    Rectangle {
        id: card
        objectName: "card"
        // Uses the requested window size. The window reports its real size one event loop pass later.
        x: root.cardMargin + root.anchorX * (root.windowWidth - root.frameWidth)
        y: root.cardMargin + root.anchorY * (root.windowHeight - root.frameHeight)
        width: root.frameWidth - 2 * root.cardMargin
        height: root.frameHeight - 2 * root.cardMargin
        radius: 14
        color: theme.flyout
        border.color: theme.flyoutBorder
        border.width: 1
        clip: true

        PeekArea {
            flyout: root
            pinned: settings.mediaFlyoutAlwaysDisplay && !root.showingNowPlaying
        }

        IconLabel {
            id: closeButton
            z: 100
            visible: settings.mediaFlyoutAlwaysDisplay && !root.showingNowPlaying
            glyph: Fluent.dismiss
            size: 13
            color: closeArea.containsMouse ? theme.textPrimary : theme.textTertiary
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.topMargin: 9
            anchors.rightMargin: 11
            ClickArea {
                id: closeArea
                anchors.fill: parent
                anchors.margins: -6
                hoverEnabled: true
                onClicked: root.hideFlyout("close")
            }
        }

        // Both views keep their final size and ride along with the cover, so no text reflows or sits under it.
        NowPlayingFlyout {
            id: summary
            x: cover.x - artX
            y: cover.y + (cover.height - height) / 2
            width: root.summaryWidth - 2 * root.cardMargin
            height: root.summaryHeight - 2 * root.cardMargin
            opacity: 1 - root.phase(0, 0.25)
            visible: opacity > 0
        }

        Item {
            id: controlsView
            x: cover.x + cover.width - root.contentMargin - root.artSize
            y: cover.y + (cover.height - height) / 2
            width: root.controlsWidth - 2 * root.cardMargin
            height: root.controlsHeight - 2 * root.cardMargin
            visible: root.morph > 0
            enabled: !root.showingNowPlaying
            // Grows with the card from the cover's edge, so the rows never cross the card border.
            transform: Scale {
                origin.x: root.contentMargin + root.artSize
                origin.y: controlsView.height / 2
                xScale: Math.min(1, card.height / controlsView.height)
                yScale: xScale
            }

            Column {
                id: mediaDetails
                objectName: "mediaDetails"
                x: root.contentMargin + root.artSize + 14
                width: parent.width - x - root.contentMargin
                anchors.verticalCenter: parent.verticalCenter
                spacing: root.compact ? 3 : 6

                Text {
                    width: parent.width
                    opacity: root.reveal(0)
                    text: nowPlaying.hasMedia ? nowPlaying.title : qsTr("Nothing playing")
                    color: theme.textPrimary
                    font.pixelSize: root.compact ? 14 : 16
                    font.bold: true
                    elide: Text.ElideRight
                    horizontalAlignment: settings.centerTitleArtist ? Text.AlignHCenter : Text.AlignLeft
                }

                Text {
                    width: parent.width
                    opacity: root.reveal(1)
                    text: nowPlaying.hasMedia ? nowPlaying.artist : qsTr("Start media to see it here")
                    color: theme.textSecondary
                    font.pixelSize: root.compact ? 12 : 13
                    elide: Text.ElideRight
                    horizontalAlignment: settings.centerTitleArtist ? Text.AlignHCenter : Text.AlignLeft
                }

                Text {
                    visible: settings.playerInfoEnabled && nowPlaying.playerDisplayName.length > 0 && !root.compact
                    width: parent.width
                    opacity: root.reveal(2)
                    text: nowPlaying.playerDisplayName
                    color: theme.textMuted
                    font.pixelSize: 11
                    elide: Text.ElideRight
                    horizontalAlignment: settings.centerTitleArtist ? Text.AlignHCenter : Text.AlignLeft
                }

                Item {
                    width: parent.width
                    height: controls.height
                    opacity: root.reveal(3)
                    Row {
                        id: controls
                        anchors.left: settings.centerTitleArtist ? undefined : parent.left
                        anchors.horizontalCenter: settings.centerTitleArtist ? parent.horizontalCenter : undefined
                        spacing: 16

                        TransportButton {
                            visible: settings.shuffleEnabled && nowPlaying.canShuffle
                            glyph: Fluent.shuffle
                            size: root.compact ? 14 : 16
                            active: nowPlaying.shuffle
                            activeColor: root.accentColor
                            onClicked: nowPlaying.toggleShuffle()
                        }
                        TransportButton {
                            glyph: Fluent.previous
                            size: root.compact ? 16 : 18
                            hoverColor: theme.textPrimary
                            onClicked: nowPlaying.previous()
                        }
                        TransportButton {
                            glyph: nowPlaying.isPlaying ? Fluent.pause : Fluent.play
                            size: root.compact ? 18 : 20
                            idleColor: theme.textPrimary
                            onClicked: nowPlaying.playPause()
                        }
                        TransportButton {
                            glyph: Fluent.next
                            size: root.compact ? 16 : 18
                            hoverColor: theme.textPrimary
                            onClicked: nowPlaying.next()
                        }
                        TransportButton {
                            visible: settings.repeatEnabled && nowPlaying.canRepeat
                            glyph: nowPlaying.repeatMode === 1 ? Fluent.repeatOne : Fluent.repeatAll
                            size: root.compact ? 14 : 16
                            active: nowPlaying.repeatMode !== 0
                            activeColor: root.accentColor
                            onClicked: nowPlaying.cycleRepeat()
                        }
                    }
                }

                Column {
                    width: parent.width
                    visible: settings.seekbarEnabled && !root.compact
                    opacity: root.reveal(4)
                    spacing: 4

                    Rectangle {
                        id: seekTrack
                        objectName: "mediaSeekTrack"
                        width: parent.width
                        height: 5
                        radius: 2.5
                        color: theme.track

                        property real dragFraction: -1
                        readonly property real shownFraction: dragFraction >= 0 ? dragFraction : nowPlaying.progress

                        Rectangle {
                            width: seekTrack.width * seekTrack.shownFraction
                            height: parent.height
                            radius: parent.radius
                            color: root.accentColor
                            Behavior on width { enabled: seekTrack.dragFraction < 0; NumberAnimation { duration: Anim.fillMs } }
                        }

                        Rectangle {
                            id: seekThumb
                            visible: nowPlaying.canSeek && settings.seekbarInteractive
                            width: (seekArea.containsMouse || seekArea.pressed) ? 13 : 10
                            height: width
                            radius: width / 2
                            color: theme.textPrimary
                            border.color: root.accentColor
                            border.width: 2
                            y: (parent.height - height) / 2
                            x: Math.max(0, Math.min(seekTrack.width - width,
                                        seekTrack.width * seekTrack.shownFraction - width / 2))
                            Behavior on width { NumberAnimation { duration: Anim.hoverMs } }
                        }

                        ScrubArea {
                            id: seekArea
                            objectName: "mediaSeekArea"
                            anchors.topMargin: -8
                            anchors.bottomMargin: -8
                            trackWidth: seekTrack.width
                            hoverEnabled: true
                            preventStealing: true
                            enabled: nowPlaying.canSeek && settings.seekbarInteractive
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor

                            onEntered: root.stopAutoHide()
                            onExited: if(!settings.mediaFlyoutAlwaysDisplay && !pressed) root.restartAutoHide()
                            onScrubStarted: (fraction) => { root.stopAutoHide(); seekTrack.dragFraction = fraction }
                            onScrubMoved: (fraction) => seekTrack.dragFraction = fraction
                            onScrubEnded: (fraction) => {
                                nowPlaying.seekToFraction(fraction)
                                seekTrack.dragFraction = -1
                                if(!settings.mediaFlyoutAlwaysDisplay)
                                    root.restartAutoHide()
                            }
                            onScrubCanceled: {
                                seekTrack.dragFraction = -1
                                if(!settings.mediaFlyoutAlwaysDisplay)
                                    root.restartAutoHide("seek-canceled")
                            }
                        }
                    }

                    Item {
                        width: parent.width
                        height: 14
                        Text {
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
            }
        }

        // One cover for both views. It glides between the two art slots.
        Rectangle {
            id: cover
            objectName: "cover"
            x: root.mix(summary.artX, root.contentMargin)
            y: root.mix(summary.artY, (controlsView.height - root.artSize) / 2)
            width: root.mix(summary.artSize, root.artSize)
            height: width
            radius: root.mix(summary.artRadius, 8)
            color: theme.artPlaceholder

            RoundedArt {
                anchors.fill: parent
                source: nowPlaying.artSource
                visible: nowPlaying.hasArt
                radius: cover.radius
            }

            IconLabel {
                anchors.centerIn: parent
                visible: !nowPlaying.hasArt
                glyph: Fluent.musicNote
                size: Math.round(root.mix(summary.artIconSize, root.compact ? 24 : 34))
                color: theme.textTertiary
            }
        }
    }
}
