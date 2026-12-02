import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Rectangle {
    id: root

    readonly property FluxTheme theme: FluxTheme {}

    property string titleText: ""
    // App icon name (FluxIcons catalog) shown before the title
    property string iconName: ""
    property color iconColor: theme.textSecondary
    property color titleColor: theme.textPrimary

    signal closeRequested()

    color: theme.headerBg
    implicitHeight: 46
    height: 46
    radius: theme.radiusLg

    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: root.radius
        color: root.color
    }

    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: theme.border
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 14
        spacing: 8

        FluxIcon {
            visible: root.iconName.length > 0
            theme: root.theme
            name: root.iconName
            size: 16
            color: root.iconColor
            Layout.alignment: Qt.AlignVCenter
        }

        Text {
            text: root.titleText
            color: root.titleColor
            font.bold: true
            font.pixelSize: theme.fontBody
        }

        Item {
            Layout.fillWidth: true
        }

        FluxIconButton {
            id: closeBtn
            Layout.preferredWidth: 26
            Layout.preferredHeight: 26
            iconName: "close"
            iconSize: 14
            cornerRadius: 7
            hoverColor: root.theme.cardHover
            iconColor: root.theme.textSecondary
            hoverIconColor: root.theme.textPrimary
            onClicked: root.closeRequested()
        }
    }
}
