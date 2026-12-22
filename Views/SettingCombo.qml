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
    property bool showToggle: false
    property bool toggleValue: false
    property string toggleLabel: ""
    signal activated(int index)
    signal toggled(bool value)

    readonly property string detail: root.locked ? qsTr("Pro feature. Get Pro on the Home page to use it.") : root.description
    readonly property bool usable: !root.locked && !root.parentLocked

    width: parent ? parent.width : 400
    height: Math.max(detail.length > 0 ? 58 : 44, content.implicitHeight)
    enabled: root.usable
    opacity: root.usable ? 1.0 : 0.5

    Column {
        id: content
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(0, parent.width - combo.width - (toggle.visible ? toggle.width + 8 : 0) - 24)
        spacing: 3

        Row {
            spacing: 8
            Text {
                text: root.label
                color: theme.textPrimary
                font.pixelSize: 14
            }
            ProBadge {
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

    SquashSwitch {
        id: toggle
        objectName: "settingComboToggle"
        visible: root.showToggle
        anchors.right: combo.left
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        checked: root.toggleValue
        Accessible.name: root.toggleLabel
        Accessible.description: root.description
        onToggled: root.toggled(checked)
    }

    ComboBox {
        id: combo
        objectName: "settingDropDown"
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        width: Math.min(200, parent.width)
        model: root.model
        currentIndex: root.currentIndex
        palette.light: theme.accent
        enabled: !root.showToggle || root.toggleValue
        Accessible.name: root.label
        onModelChanged: currentIndex = Qt.binding(function() { return root.currentIndex })
        onActivated: root.activated(currentIndex)
    }
}
