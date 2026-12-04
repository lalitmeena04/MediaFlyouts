import QtQuick

IconLabel {
    id: button

    property color idleColor: theme.textSecondary
    property color hoverColor: idleColor
    property color activeColor: idleColor
    property bool active: false
    property string tooltip: ""
    property var tip: null
    signal clicked()

    color: active ? activeColor : (area.containsMouse ? hoverColor : idleColor)
    Behavior on color { ColorAnimation { duration: Anim.hoverMs } }

    function refreshTip() {
        if(!button.tip)
            return
        if(area.containsMouse && button.tooltip.length > 0)
            button.tip.showAt(button.mapToGlobal(button.width / 2, 0), button.tooltip)
        else
            button.tip.hide()
    }

    onTooltipChanged: refreshTip()

    ClickArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        onClicked: button.clicked()
        onContainsMouseChanged: button.refreshTip()
    }
}
