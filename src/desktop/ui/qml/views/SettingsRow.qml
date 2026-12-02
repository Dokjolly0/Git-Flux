import QtQuick
import QtQuick.Layouts
import "../themes"

// One setting: title and description on the left, the editing control on the right.
RowLayout {
    id: root

    readonly property FluxTheme theme: FluxTheme {}

    property string title: ""
    property string description: ""
    // Fixed width for the control column; 0 sizes it to its content.
    property int controlWidth: 0

    default property alias control: controlHolder.data

    spacing: 16

    ColumnLayout {
        Layout.fillWidth: true
        Layout.alignment: Qt.AlignVCenter
        spacing: 2

        Text {
            Layout.fillWidth: true
            text: root.title
            color: root.theme.textPrimary
            font.pixelSize: root.theme.fontBody
            font.bold: true
            elide: Text.ElideRight
        }

        Text {
            Layout.fillWidth: true
            visible: root.description.length > 0
            text: root.description
            color: root.theme.textMuted
            font.pixelSize: root.theme.fontCaption
            wrapMode: Text.WordWrap
        }
    }

    RowLayout {
        id: controlHolder
        Layout.alignment: Qt.AlignVCenter
        Layout.preferredWidth: root.controlWidth > 0 ? root.controlWidth : implicitWidth
        spacing: 8
    }
}
