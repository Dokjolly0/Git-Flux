import QtQuick
import QtQuick.Controls.Basic
import "../themes"

Button {
    id: pillRoot
    readonly property FluxTheme theme: FluxTheme {}

    property bool active: false
    property string iconName: "" // the FluxIcons catalog
    property color activeBg: theme.infoBg
    property color activeBorder: theme.accentCyan
    property color activeText: theme.infoText

    hoverEnabled: true
    implicitHeight: 24
    leftPadding: 9
    rightPadding: 9
    topPadding: 0
    bottomPadding: 0

    background: Rectangle {
        radius: 5
        color: pillRoot.active ? pillRoot.activeBg : (pillRoot.hovered ? pillRoot.theme.cardHover : "transparent")
        border.color: pillRoot.active ? pillRoot.activeBorder : (pillRoot.hovered ? pillRoot.theme.borderHighlight : "transparent")
        border.width: 1
    }
    readonly property color contentColor: pillRoot.active ? pillRoot.activeText
        : (pillRoot.hovered ? pillRoot.theme.textPrimary : pillRoot.theme.textMuted)

    contentItem: Row {
        spacing: 5

        FluxIcon {
            anchors.verticalCenter: parent.verticalCenter
            visible: pillRoot.iconName.length > 0
            theme: pillRoot.theme
            name: pillRoot.iconName
            size: 13
            color: pillRoot.contentColor
        }

        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: pillRoot.text.length > 0
            text: pillRoot.text
            color: pillRoot.contentColor
            font.pixelSize: 11
            font.bold: pillRoot.active
        }
    }
}
