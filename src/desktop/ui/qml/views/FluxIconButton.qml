import QtQuick
import QtQuick.Controls.Basic
import "../themes"

Button {
    id: control

    property FluxTheme theme: FluxTheme {}

    // App icon name (FluxIcons catalog). Preferred over iconText, which only remains for text labels such as "A+".
    property string iconName: ""
    property int iconSize: 14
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

    readonly property color effectiveIconColor: !control.enabled
        ? control.disabledIconColor
        : (control.hovered ? control.hoverIconColor : control.iconColor)

    contentItem: Item {
        implicitWidth: control.iconName.length > 0 ? control.iconSize : glyph.implicitWidth
        implicitHeight: control.iconName.length > 0 ? control.iconSize : glyph.implicitHeight

        FluxIcon {
            anchors.centerIn: parent
            theme: control.theme
            name: control.iconName
            size: control.iconSize
            color: control.effectiveIconColor
        }

        Text {
            id: glyph
            anchors.fill: parent
            visible: control.iconName.length === 0
            text: control.iconText.length > 0 ? control.iconText : control.text
            color: control.effectiveIconColor
            font.pixelSize: control.iconPixelSize
            font.bold: control.iconBold
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }
}
