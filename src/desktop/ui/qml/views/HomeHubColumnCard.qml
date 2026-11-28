import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../themes"

Rectangle {
    id: panelCard

    required property FluxTheme theme
    property string titleText: ""
    property int count: 0
    property color countBgColor: theme.infoBg
    property color countBorderColor: theme.info
    property color countTextColor: theme.accentCyan
    property color addHoverBorderColor: theme.accentCyan
    default property alias content: innerCol.data

    signal addClicked()

    color: panelCard.theme.surface
    radius: 14
    border.color: panelCard.theme.borderSubtle
    border.width: 1

    ColumnLayout {
        id: innerCol
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        RowLayout {
            Layout.fillWidth: true

            Text {
                text: panelCard.titleText
                color: panelCard.theme.textPrimary
                font.pixelSize: 15
                font.bold: true
            }

            Rectangle {
                height: 22
                width: countTxt.implicitWidth + 14
                radius: 11
                color: panelCard.countBgColor
                border.color: panelCard.countBorderColor
                border.width: 1

                Text {
                    id: countTxt
                    anchors.centerIn: parent
                    text: panelCard.count
                    color: panelCard.countTextColor
                    font.pixelSize: 11
                    font.bold: true
                }
            }

            Item { Layout.fillWidth: true }

            FluxIconButton {
                Layout.preferredWidth: 28
                Layout.preferredHeight: 28
                iconText: "+"
                iconPixelSize: 15
                iconBold: true
                cornerRadius: 8
                baseColor: panelCard.theme.surfaceElevated
                hoverColor: panelCard.theme.cardHover
                borderColor: panelCard.theme.border
                hoverBorderColor: panelCard.addHoverBorderColor
                iconColor: panelCard.theme.textMuted
                hoverIconColor: panelCard.theme.textPrimary
                animDuration: panelCard.theme.animFast
                onClicked: panelCard.addClicked()
            }
        }
    }
}
