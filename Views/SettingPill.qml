import QtQuick
import QtQuick.Controls.Basic

Item {
    id: root
    property string label: ""
    property string description: ""
    property var model: []
    property int currentIndex: 0
    property bool locked: false
    property bool parentLocked: false
    signal activated(int index)

    readonly property string detail: root.locked ? qsTr("Pro feature. Get Pro on the Home page to use it.") : root.description
    readonly property bool usable: !root.locked && !root.parentLocked
    readonly property bool stacked: width < capsule.width
        + Math.max(120, title.implicitWidth + (root.locked ? badge.width + labelRow.spacing : 0)) + 24

    width: parent ? parent.width : 400
    height: stacked ? labels.implicitHeight + 8 + capsule.height
                    : Math.max(detail.length > 0 ? 58 : 44, labels.implicitHeight, capsule.height)
    enabled: root.usable
    opacity: root.usable ? 1.0 : 0.5

    Column {
        id: labels
        objectName: "settingPillLabels"
        y: root.stacked ? 0 : (root.height - height) / 2
        width: root.stacked ? root.width : Math.max(0, root.width - capsule.width - 24)
        spacing: 3

        Row {
            id: labelRow
            spacing: 8
            Text {
                id: title
                width: Math.min(implicitWidth, Math.max(0, labels.width
                                - (root.locked ? badge.width + labelRow.spacing : 0)))
                text: root.label
                color: theme.textPrimary
                font.pixelSize: 14
                wrapMode: Text.Wrap
            }
            ProBadge {
                id: badge
                visible: root.locked
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        Text {
            visible: root.detail.length > 0
            width: parent.width
            text: root.detail
            color: theme.textTertiary
            font.pixelSize: 11
            wrapMode: Text.WordWrap
        }
    }

    Rectangle {
        id: capsule
        objectName: "settingPillCapsule"
        property var buttons: []
        readonly property real naturalWidth: {
            var total = 0
            for(var i = 0; i < buttons.length; ++i)
                total += buttons[i].implicitWidth
            return total
        }
        x: root.width - width
        y: root.stacked ? labels.implicitHeight + 8 : (root.height - height) / 2
        width: Math.min(root.width, naturalWidth + 8)
        height: pills.implicitHeight + 8
        radius: Math.min(width, height) / 2
        color: theme.dark ? theme.track : theme.sidebar

        Rectangle {
            id: selection
            objectName: "settingPillSelection"
            readonly property var target: {
                for(var i = 0; i < capsule.buttons.length; ++i) {
                    if(capsule.buttons[i].index === root.currentIndex)
                        return capsule.buttons[i]
                }
                return null
            }
            readonly property real targetLeft: target ? target.x : 0
            readonly property real targetRight: target ? target.x + target.width : 0
            property real leftEdge: targetLeft
            property real rightEdge: targetRight
            visible: target !== null
            x: 4 + Math.min(leftEdge, rightEdge)
            y: 4 + (target ? target.y : 0)
            width: Math.abs(rightEdge - leftEdge)
            height: target ? target.height : 0
            radius: height / 2
            color: theme.accentControl
            border.color: theme.textSecondary
            border.width: 1
            Behavior on leftEdge {
                enabled: !settings.reduceMotion
                NumberAnimation { duration: selection.targetLeft > selection.leftEdge ? 220 : 140; easing.type: Easing.OutCubic }
            }
            Behavior on rightEdge {
                enabled: !settings.reduceMotion
                NumberAnimation { duration: selection.targetRight > selection.rightEdge ? 140 : 220; easing.type: Easing.OutCubic }
            }
            Behavior on y {
                enabled: !settings.reduceMotion
                NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
            }
        }

        Flow {
            id: pills
            x: 4
            y: 4
            width: Math.max(0, parent.width - 8)
            spacing: 0
            Repeater {
                id: pillRepeater
                model: root.model
                onItemAdded: (index, item) => {
                    var buttons = capsule.buttons.slice()
                    buttons.push(item)
                    capsule.buttons = buttons
                }
                onItemRemoved: (index, item) => {
                    var buttons = capsule.buttons.slice()
                    var position = buttons.indexOf(item)
                    if(position >= 0) {
                        buttons.splice(position, 1)
                        capsule.buttons = buttons
                    }
                }
                delegate: Button {
                    id: pill
                    required property int index
                    required property var modelData
                    objectName: "settingPill-" + index
                    readonly property bool selected: index === root.currentIndex
                    width: Math.min(pills.width, implicitWidth)
                    height: Math.max(36, contentItem.contentHeight + topPadding + bottomPadding)
                    text: String(modelData)
                    Accessible.name: root.label + ": " + text
                    onClicked: root.activated(index)

                    background: Rectangle {
                        radius: height / 2
                        color: !pill.selected && (pill.down || pill.hovered) ? theme.cardHover : "transparent"
                        border.color: pill.visualFocus ? theme.accentControl : "transparent"
                    }
                    contentItem: Text {
                        text: pill.text
                        color: pill.selected ? theme.accentControlText : theme.textSecondary
                        font: pill.font
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        wrapMode: Text.Wrap
                    }
                }
            }
        }
    }
}
