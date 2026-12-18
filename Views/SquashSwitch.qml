import QtQuick
import QtQuick.Controls
import MediaFlyouts

Switch {
    id: control

    indicator: Rectangle {
        objectName: "switchTrack"
        implicitWidth: 48
        implicitHeight: 26
        x: control.leftPadding + (control.availableWidth - width) / 2
        y: control.topPadding + (control.availableHeight - height) / 2
        radius: height / 2
        color: control.checked ? theme.accent : theme.track
        border.color: control.visualFocus ? theme.accent : theme.textSecondary
        border.width: 1

        Rectangle {
            id: thumb
            objectName: "switchThumb"
            x: control.visualPosition * (parent.width - width)
            anchors.verticalCenter: parent.verticalCenter
            width: 26
            height: 26
            radius: width / 2
            color: control.checked ? theme.accentText : theme.textPrimary
            border.color: control.visualFocus ? theme.accent : theme.border
            border.width: control.visualFocus ? 2 : 1

            Behavior on x {
                enabled: !control.down && !settings.reduceMotion
                NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
            }
            transform: Scale {
                id: squash
                origin.x: thumb.width / 2
                origin.y: thumb.height / 2
            }
        }
    }

    Connections {
        target: control
        function onToggled() {
            if(!settings.reduceMotion)
                squashAnimation.restart()
        }
    }

    Connections {
        target: settings
        function onChanged() {
            if(settings.reduceMotion) {
                squashAnimation.stop()
                squash.xScale = 1
                squash.yScale = 1
            }
        }
    }

    SequentialAnimation {
        id: squashAnimation
        ParallelAnimation {
            NumberAnimation { target: squash; property: "xScale"; to: 1.12; duration: 75 }
            NumberAnimation { target: squash; property: "yScale"; to: 0.86; duration: 75 }
        }
        ParallelAnimation {
            NumberAnimation { target: squash; property: "xScale"; to: 1; duration: 140; easing.type: Easing.OutBack }
            NumberAnimation { target: squash; property: "yScale"; to: 1; duration: 140; easing.type: Easing.OutBack }
        }
    }
}
