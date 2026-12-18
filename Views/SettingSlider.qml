import QtQuick
import QtQuick.Controls.Basic

Item {
    id: root
    property string label: ""
    property string description: ""
    property real from: 0
    property real to: 100
    property real stepSize: 1
    property real value: 0
    property string valueText: ""
    property bool parentLocked: false
    property real valueTilt: 0
    signal moved(real value)

    width: parent ? parent.width : 400
    height: description.length > 0 ? 58 : 44
    enabled: !root.parentLocked
    opacity: root.parentLocked ? 0.5 : 1.0

    Column {
        anchors.left: parent.left
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width - slider.width - valueBubble.width - 32
        spacing: 3

        Text {
            text: root.label
            color: theme.textPrimary
            font.pixelSize: 14
        }
        Text {
            visible: root.description.length > 0
            width: parent.width
            text: root.description
            color: theme.textTertiary
            font.pixelSize: 11
            wrapMode: Text.WordWrap
        }
    }

    Rectangle {
        id: valueBubble
        objectName: "settingValueLabel"
        anchors.right: slider.left
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(36, valueLabel.implicitWidth + 12)
        height: 28
        radius: height / 2
        color: theme.cardHover
        Text {
            id: valueLabel
            objectName: "settingValueText"
            anchors.centerIn: parent
            text: root.valueText
            color: theme.textTertiary
            font.pixelSize: 12
        }
    }

    Popup {
        id: dragBubble
        objectName: "settingDragPopup"
        parent: slider.handle
        x: (parent.width - width) / 2
        y: -height - 6
        width: Math.max(36, dragValue.implicitWidth + 12)
        height: 28
        padding: 0
        visible: slider.pressed
        closePolicy: Popup.NoAutoClose

        background: null
        contentItem: Rectangle {
            objectName: "settingValueBubble"
            radius: height / 2
            color: theme.cardHover
            border.color: theme.border
            rotation: settings.reduceMotion ? 0 : root.valueTilt
            Behavior on rotation {
                enabled: !settings.reduceMotion
                NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
            }
            Text {
                id: dragValue
                objectName: "settingDragValueText"
                anchors.centerIn: parent
                text: root.valueText
                color: theme.textPrimary
                font.pixelSize: 12
            }
        }
    }

    Timer {
        id: tiltReset
        interval: 120
        onTriggered: root.valueTilt = 0
    }

    Slider {
        id: slider
        objectName: "settingSlider"
        property real lastPosition: 0
        property double lastMovedAt: 0
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        width: 180
        from: root.from
        to: root.to
        stepSize: root.stepSize
        value: root.value
        onPressedChanged: {
            lastPosition = position
            lastMovedAt = Date.now()
            if(!pressed) {
                tiltReset.stop()
                root.valueTilt = 0
            }
        }
        onMoved: {
            if(pressed && !settings.reduceMotion) {
                var now = Date.now()
                var elapsed = Math.max(1, now - lastMovedAt)
                root.valueTilt = Math.max(-15, Math.min(15, (position - lastPosition) * width * 14 / elapsed))
                lastPosition = position
                lastMovedAt = now
                tiltReset.restart()
            }
            root.moved(value)
        }
    }
}
