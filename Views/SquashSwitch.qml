import QtQuick
import QtQuick.Controls
import MediaFlyouts

Switch {
    id: control

    transform: Scale {
        id: squash
        origin.x: control.width / 2
        origin.y: control.height / 2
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
