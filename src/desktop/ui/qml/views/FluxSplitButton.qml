import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Rectangle {
    id: root

    readonly property FluxTheme theme: FluxTheme {}

    property string text: ""
    property string iconName: "" // the FluxIcons catalog, shown before the main label
    property bool mainEnabled: true
    property color textColor: theme.textPrimary
    property string tooltipText: ""
    default property alias menuItems: splitMenu.contentData

    signal mainClicked()

    Layout.preferredHeight: 32
    implicitWidth: splitRow.implicitWidth + 2
    height: 32
    radius: 9
    color: theme.surfaceElevated
    border.color: (mainBtn.hovered || arrowBtn.hovered || splitMenu.opened)
        ? theme.borderHighlight
        : theme.border
    border.width: 1

    Behavior on border.color {
        ColorAnimation { duration: theme.animFast }
    }

    RowLayout {
        id: splitRow
        anchors.centerIn: parent
        spacing: 0

        Button {
            id: mainBtn
            text: root.text
            enabled: root.mainEnabled
            Layout.preferredHeight: 30
            leftPadding: 12
            rightPadding: 10
            hoverEnabled: true
            ToolTip.visible: root.tooltipText.length > 0 && hovered
            ToolTip.text: root.tooltipText
            background: Rectangle {
                color: mainBtn.down ? theme.cardHover : (mainBtn.hovered ? theme.card : "transparent")
                radius: theme.radiusSm
                Behavior on color { ColorAnimation { duration: theme.animFast } }
            }
            contentItem: Row {
                spacing: 6

                FluxIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: root.iconName.length > 0
                    name: root.iconName
                    size: 14
                    color: mainBtn.enabled ? root.textColor : root.theme.textMuted
                }

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: mainBtn.text
                    color: mainBtn.enabled ? root.textColor : theme.textMuted
                    font.pixelSize: 11
                    font.bold: true
                }
            }
            onClicked: root.mainClicked()
        }

        Rectangle {
            Layout.preferredWidth: 1
            Layout.preferredHeight: 16
            color: theme.borderHighlight
        }

        Button {
            id: arrowBtn
            Layout.preferredHeight: 30
            Layout.preferredWidth: 24
            hoverEnabled: true
            // The menu runs the same kind of action: not while the main one is disabled (operation running)
            enabled: root.mainEnabled
            background: Rectangle {
                color: (arrowBtn.down || splitMenu.opened)
                    ? theme.cardHover
                    : (arrowBtn.hovered ? theme.card : "transparent")
                radius: theme.radiusSm
                Behavior on color { ColorAnimation { duration: theme.animFast } }
            }
            contentItem: Item {
                FluxIcon {
                    anchors.centerIn: parent
                    name: "chevron-down"
                    size: 12
                    color: splitMenu.opened ? root.theme.borderFocus : root.theme.textSecondary
                }
            }
            onClicked: splitMenu.toggle()

            FluxMenu {
                id: splitMenu
                y: arrowBtn.height + 4
                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
            }
        }
    }
}
