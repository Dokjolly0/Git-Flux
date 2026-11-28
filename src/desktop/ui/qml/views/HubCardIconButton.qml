import QtQuick
import QtQuick.Controls
import "../themes"

Button {
    id: iconBtn
    readonly property FluxTheme theme: FluxTheme {}

    property string iconText: ""
    property string tooltipText: ""
    property color iconColor: theme.textPrimary
    property color hoverIconColor: iconColor
    property color hoverBgColor: theme.cardHover
    property int iconPixelSize: 11

    width: 26
    height: 26
    implicitWidth: 26
    implicitHeight: 26
    hoverEnabled: true

    ToolTip.visible: hovered && tooltipText.length > 0
    ToolTip.text: tooltipText

    contentItem: Text {
        text: iconBtn.iconText
        color: iconBtn.hovered ? iconBtn.hoverIconColor : iconBtn.iconColor
        font.pixelSize: iconBtn.iconPixelSize
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }

    background: Rectangle {
        color: iconBtn.hovered ? iconBtn.hoverBgColor : "transparent"
        radius: 7
    }
}
