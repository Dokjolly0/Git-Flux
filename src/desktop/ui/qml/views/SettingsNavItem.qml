import QtQuick
import QtQuick.Layouts
import "../themes"

// Entry of the settings sidebar (one per settings area).
Rectangle {
    id: root

    readonly property FluxTheme theme: Theme

    property string iconName: "" // the FluxIcons catalog
    property string label: ""
    property bool selected: false
    // Optional count shown on the right (e.g. items configured in that area).
    property string badgeText: ""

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

        Rectangle {
            visible: root.badgeText.length > 0
            implicitHeight: 16
            implicitWidth: Math.max(16, badgeLabel.implicitWidth + 10)
            radius: 8
            color: root.selected ? root.theme.accentCyan : root.theme.surfaceElevated

            Text {
                id: badgeLabel
                anchors.centerIn: parent
                text: root.badgeText
                color: root.selected ? root.theme.canvas : root.theme.textSecondary
                font.pixelSize: 10
                font.bold: true
            }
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
