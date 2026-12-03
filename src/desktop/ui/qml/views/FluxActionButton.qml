import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Button {
    id: control

    property FluxTheme theme: FluxTheme {}

    property string variant: "" // "", "primary", "danger", "success", "guide"
    // App icon name (FluxIcons catalog) shown before the text
    property string iconName: ""
    property int iconSize: Math.max(12, fontPixelSize + 2)
    property string iconText: ""
    property int iconPixelSize: fontPixelSize
    property color iconColor: textColor
    property color hoverIconColor: iconColor
    property string tooltipText: ""
    property int contentSpacing: 5
    property int borderWidth: 1

    property color baseColor: variant === "primary" ? theme.accentBlue
        : (variant === "danger" ? theme.dangerBg
        : (variant === "success" ? theme.successBg
        : (variant === "guide" ? theme.inputBg : theme.surfaceElevated)))
    property color hoverColor: variant === "primary" ? theme.accentBlueHover
        : (variant === "danger" ? theme.danger
        : (variant === "success" ? theme.success
        : (variant === "guide" ? theme.infoBg : theme.cardHover)))
    property color downColor: hoverColor
    property color disabledColor: theme.surface
    property color baseBorderColor: variant === "primary" ? theme.borderFocus
        : (variant === "danger" ? theme.danger
        : (variant === "success" ? theme.success
        : (variant === "guide" ? theme.accentCyan : theme.borderHighlight)))
    property color hoverBorderColor: baseBorderColor
    property color disabledBorderColor: theme.border
    property color textColor: variant === "primary" ? theme.selectionText
        : (variant === "danger" ? theme.dangerText
        : (variant === "success" ? theme.successText
        : (variant === "guide" ? theme.accentCyan : theme.textPrimary)))
    property color hoverTextColor: variant === "guide" ? theme.textPrimary : textColor
    property color disabledTextColor: theme.textPlaceholder
    // Colors actually drawn: the requested ones, swapped for white / near-black when they would not read
    // on the background of that state (e.g. dangerText on a solid danger hover, white on a pale tint).
    readonly property color shownTextColor: theme.readableOn(textColor, baseColor)
    readonly property color shownHoverTextColor: theme.readableOn(hoverTextColor, hoverColor)
    readonly property color shownIconColor: theme.readableOn(iconColor, baseColor)
    readonly property color shownHoverIconColor: theme.readableOn(hoverIconColor, hoverColor)
    property int cornerRadius: variant === "guide" ? 4 : theme.radiusSm
    property int fontPixelSize: theme.fontCaption
    property bool fontBold: variant === "guide"
    property int animDuration: theme.animFast

    // Icon-only button: callers give it a small fixed width (24-32 px), which the text paddings would eat up
    // entirely, leaving the icon off-center. No padding then, and the icon is centered.
    readonly property bool iconOnly: iconName.length > 0 && text.length === 0 && iconText.length === 0

    hoverEnabled: true
    horizontalPadding: iconOnly ? 0 : (variant === "guide" ? 10 : 14)

    ToolTip.visible: control.hovered && control.tooltipText.length > 0
    ToolTip.text: control.tooltipText

    background: Rectangle {
        color: control.enabled
            ? (control.down ? control.downColor : (control.hovered ? control.hoverColor : control.baseColor))
            : control.disabledColor
        radius: control.cornerRadius
        border.color: control.enabled
            ? (control.hovered ? control.hoverBorderColor : control.baseBorderColor)
            : control.disabledBorderColor
        border.width: control.borderWidth

        Behavior on color {
            ColorAnimation { duration: control.animDuration }
        }
    }

    contentItem: RowLayout {
        spacing: control.contentSpacing

        FluxIcon {
            visible: control.iconName.length > 0
            theme: control.theme
            name: control.iconName
            size: control.iconSize
            color: control.enabled
                ? ((control.hovered || control.down) ? control.shownHoverIconColor : control.shownIconColor)
                : control.disabledTextColor
            Layout.alignment: control.iconOnly ? Qt.AlignCenter : Qt.AlignVCenter
        }

        Text {
            visible: control.iconText.length > 0 && control.iconName.length === 0
            text: control.iconText
            color: control.enabled
                ? ((control.hovered || control.down) ? control.shownHoverIconColor : control.shownIconColor)
                : control.disabledTextColor
            font.pixelSize: control.iconPixelSize
            Layout.alignment: Qt.AlignVCenter
        }

        Text {
            visible: control.text.length > 0
            text: control.text
            color: control.enabled
                ? ((control.hovered || control.down) ? control.shownHoverTextColor : control.shownTextColor)
                : control.disabledTextColor
            font.pixelSize: control.fontPixelSize
            font.bold: control.fontBold
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
        }
    }
}
