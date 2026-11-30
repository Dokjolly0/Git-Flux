import QtQuick
import QtQuick.Controls.Basic
import "../themes"

TextField {
    id: control

    property FluxTheme theme: FluxTheme {}

    property color backgroundColor: theme.inputBg
    property color borderColor: theme.border
    property color focusBorderColor: theme.borderFocus
    property int borderWidth: 1
    property int cornerRadius: theme.radiusSm
    property bool showClearButton: false

    implicitHeight: 36
    leftPadding: 10
    rightPadding: (showClearButton && control.text.length > 0) ? 30 : 10
    color: theme.textPrimary
    placeholderTextColor: theme.textMuted
    selectionColor: theme.selectionBg
    selectedTextColor: theme.selectionText
    selectByMouse: true
    font.pixelSize: 12

    background: Rectangle {
        color: control.backgroundColor
        radius: control.cornerRadius
        border.color: control.activeFocus ? control.focusBorderColor : control.borderColor
        border.width: control.borderWidth

        Behavior on border.color {
            ColorAnimation { duration: control.theme.animFast }
        }
    }

    FluxIconButton {
        visible: control.showClearButton && control.text.length > 0
        anchors.right: parent.right
        anchors.rightMargin: 6
        anchors.verticalCenter: parent.verticalCenter
        width: 20
        height: 20
        iconName: "close"
        iconSize: 12
        cornerRadius: 10
        onClicked: {
            control.text = "";
            control.forceActiveFocus();
        }
    }
}
