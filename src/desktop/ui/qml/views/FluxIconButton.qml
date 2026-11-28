import QtQuick
import QtQuick.Controls
import "../themes"

Button {
    id: control

    property FluxTheme theme: FluxTheme {}

    property string iconText: ""
    property string tooltipText: ""
    property color baseColor: "transparent"
    property color hoverColor: theme.cardHover
    property color downColor: hoverColor
    property color borderColor: "transparent"
    property color hoverBorderColor: borderColor
    property int borderWidth: borderColor.a > 0 ? 1 : 0
    property color iconColor: theme.textSecondary
    property color hoverIconColor: theme.textPrimary
    property color disabledIconColor: theme.textPlaceholder
    property int cornerRadius: theme.radiusXs
    property int iconPixelSize: 12
    property bool iconBold: false
    property int animDuration: theme.animFast

    hoverEnabled: true
    padding: 0

    ToolTip.visible: control.hovered && control.tooltipText.length > 0
    ToolTip.text: control.tooltipText

    background: Rectangle {
        color: !control.enabled
            ? "transparent"
            : (control.down ? control.downColor : (control.hovered ? control.hoverColor : control.baseColor))
        radius: control.cornerRadius
        border.color: !control.enabled
            ? "transparent"
            : (control.hovered ? control.hoverBorderColor : control.borderColor)
        border.width: control.borderWidth

        Behavior on color {
            ColorAnimation { duration: control.animDuration }
        }
    }

    contentItem: Text {
        text: control.iconText.length > 0 ? control.iconText : control.text
        color: !control.enabled
            ? control.disabledIconColor
            : (control.hovered ? control.hoverIconColor : control.iconColor)
        font.pixelSize: control.iconPixelSize
        font.bold: control.iconBold
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}
