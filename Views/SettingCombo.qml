import QtQuick
import QtQuick.Controls.Basic

Item {
    id: root
    property string label: ""
    property string description: ""
    property var model: []
    property int currentIndex: 0
    property bool dropDown: false
    property bool locked: false
    property bool parentLocked: false
    signal activated(int index)

    readonly property string detail: root.locked ? qsTr("Pro feature. Get Pro on the Home page to use it.") : root.description
    readonly property bool usable: !root.locked && !root.parentLocked

    width: parent ? parent.width : 400
    height: dropDown ? Math.max(detail.length > 0 ? 58 : 44, content.implicitHeight) : content.implicitHeight
    enabled: root.usable
    opacity: root.usable ? 1.0 : 0.5

    Column {
        id: content
        anchors.verticalCenter: root.dropDown ? parent.verticalCenter : undefined
        width: root.dropDown ? Math.max(0, parent.width - combo.width - 24) : parent.width
        spacing: root.dropDown ? 3 : 8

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
        Flow {
            id: pills
            visible: !root.dropDown
            width: parent.width
            spacing: 6
            Repeater {
                model: root.dropDown ? [] : root.model
                delegate: Button {
                    id: pill
                    required property int index
                    required property var modelData
                    objectName: "settingPill-" + index
                    readonly property bool selected: index === root.currentIndex
                    width: Math.min(pills.width, implicitWidth)
                    text: String(modelData)
                    Accessible.name: root.label + ": " + text
                    onClicked: root.activated(index)

                    background: Rectangle {
                        radius: height / 2
                        color: pill.selected ? theme.accentBadge
                              : (pill.down || pill.hovered ? theme.cardHover : theme.card)
                        border.color: pill.selected || pill.visualFocus ? theme.accent : theme.border
                        border.width: 1
                    }
                    contentItem: Text {
                        text: pill.text
                        color: theme.textPrimary
                        font: pill.font
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                    }
                }
            }
        }
    }

    ComboBox {
        id: combo
        objectName: "settingDropDown"
        visible: root.dropDown
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        width: Math.min(200, parent.width)
        model: root.dropDown ? root.model : []
        currentIndex: root.currentIndex
        palette.light: theme.accent
        Accessible.name: root.label
        onModelChanged: currentIndex = Qt.binding(function() { return root.currentIndex })
        onActivated: root.activated(currentIndex)
    }
}
