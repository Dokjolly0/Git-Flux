import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

// One key combination drawn as a keycap ("Ctrl+Shift+K"). With `editable` it can be clicked (re-record the key)
// and shows a remove button while hovered.
Rectangle {
    id: root

    property FluxTheme theme: FluxTheme {}

    property string text: ""
    property bool editable: false
    property string tooltipText: ""

    signal clicked()
    signal removeClicked()

    readonly property bool hovered: chipMouse.containsMouse || removeMouse.containsMouse

    implicitWidth: row.implicitWidth + 14
    implicitHeight: 22
    radius: theme.radiusXs
    color: root.editable && root.hovered ? theme.cardHover : theme.surfaceElevated
    border.color: root.editable && root.hovered ? theme.borderFocus : theme.borderHighlight
    border.width: 1

    RowLayout {
        id: row
        anchors.centerIn: parent
        spacing: 4

        Text {
            text: root.text
            color: root.theme.textPrimary
            font.pixelSize: root.theme.fontCaption
            font.bold: true
        }

        Text {
            visible: root.editable && root.hovered
            text: "×"
            color: removeMouse.containsMouse ? root.theme.dangerText : root.theme.textMuted
            font.pixelSize: root.theme.fontBody
            font.bold: true

            MouseArea {
                id: removeMouse
                anchors.fill: parent
                anchors.margins: -3
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.removeClicked()
            }
        }
    }

    MouseArea {
        id: chipMouse
        anchors.fill: parent
        z: -1
        enabled: root.editable
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }

    ToolTip.visible: root.tooltipText.length > 0 && chipMouse.containsMouse
    ToolTip.text: root.tooltipText
    ToolTip.delay: 500
}
