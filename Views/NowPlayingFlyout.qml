import QtQuick
import MediaFlyouts

Item {
    id: root
    readonly property bool compact: pro.nextUpStyle === 1
    readonly property color accentColor: settings.accentFromArt && nowPlaying.hasArt ? nowPlaying.artAccent : theme.accent
    readonly property int contentWidth: Math.max(titleMetrics.implicitWidth, artistMetrics.implicitWidth, 80)
    implicitWidth: Math.round(Math.max(300, Math.min(560, (root.compact ? 190 : 100) + contentWidth)))
    implicitHeight: root.compact ? 64 : 96

    // The host draws the cover. These values describe the slot kept free for it.
    readonly property int artSize: compact ? 36 : 64
    readonly property int artRadius: compact ? 6 : 8
    readonly property int artIconSize: compact ? 16 : 26
    readonly property real artX: compact ? pill.anchors.leftMargin + nowPlayingLabel.width + pill.spacing : 12
    readonly property real artY: (height - artSize) / 2

    Text { id: titleMetrics; visible: false; text: nowPlaying.title; font.pixelSize: 15; font.bold: true }
    Text { id: artistMetrics; visible: false; text: nowPlaying.artist; font.pixelSize: 12 }

    Item {
        anchors.fill: parent

        Row {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 12
            visible: !root.compact

            Item {
                width: root.artSize
                height: root.artSize
            }

            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - root.artSize - 12
                spacing: 3

                Text {
                    text: qsTr("Now playing")
                    color: root.accentColor
                    font.pixelSize: 11
                    font.bold: true
                }
                Text {
                    width: parent.width
                    text: nowPlaying.title
                    color: theme.textPrimary
                    font.pixelSize: 15
                    font.bold: true
                    elide: Text.ElideRight
                }
                Text {
                    width: parent.width
                    text: nowPlaying.artist
                    color: theme.textSecondary
                    font.pixelSize: 12
                    elide: Text.ElideRight
                }
            }
        }

        Row {
            id: pill
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            spacing: 10
            visible: root.compact

            Row {
                id: nowPlayingLabel
                anchors.verticalCenter: parent.verticalCenter
                spacing: 5
                IconLabel {
                    anchors.verticalCenter: parent.verticalCenter
                    glyph: Fluent.musicNote
                    size: 14
                    color: root.accentColor
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Now playing:")
                    color: root.accentColor
                    font.pixelSize: 12
                    font.bold: true
                }
            }

            Item {
                width: root.artSize
                height: root.artSize
            }

            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - root.artSize - 10 - nowPlayingLabel.width - 10
                spacing: 1

                Text {
                    width: parent.width
                    text: nowPlaying.title
                    color: theme.textPrimary
                    font.pixelSize: 13
                    font.bold: true
                    elide: Text.ElideRight
                }
                Text {
                    width: parent.width
                    text: nowPlaying.artist
                    color: theme.textSecondary
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
            }
        }
    }
}
