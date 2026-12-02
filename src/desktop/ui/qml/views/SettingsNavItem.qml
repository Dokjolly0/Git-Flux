import QtQuick
import QtQuick.Layouts
import "../themes"

// Entry of the settings sidebar (one per settings area).
Rectangle {
    id: root

    readonly property FluxTheme theme: FluxTheme {}

    property string iconName: "" // the FluxIcons catalog
    property string label: ""
    property bool selected: false

    signal clicked()

    implicitHeight: 34
    radius: theme.radiusSm
    color: root.selected ? theme.infoBg : (navMouse.containsMouse ? theme.cardHover : "transparent")
    border.color: root.selected ? theme.info : "transparent"
    border.width: 1

    Behavior on color {
        ColorAnimation { duration: root.theme.animFast }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        spacing: 8

        FluxIcon {
            theme: root.theme
            name: root.iconName
            size: 15
            color: root.selected ? root.theme.accentCyan : root.theme.textSecondary
        }

        Text {
            Layout.fillWidth: true
            text: root.label
            color: root.selected ? root.theme.accentCyan : root.theme.textSecondary
            font.pixelSize: root.theme.fontBody
            font.bold: root.selected
            elide: Text.ElideRight
        }
    }

    MouseArea {
        id: navMouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }
}
