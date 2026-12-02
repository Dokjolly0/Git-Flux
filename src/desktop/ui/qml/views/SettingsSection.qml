import QtQuick
import QtQuick.Layouts
import "../themes"

// Titled group of settings rows rendered inside a card.
ColumnLayout {
    id: root

    readonly property FluxTheme theme: FluxTheme {}

    property string title: ""

    default property alias rows: rowsColumn.data

    spacing: 8

    Text {
        Layout.fillWidth: true
        visible: root.title.length > 0
        text: root.title
        color: root.theme.textSecondary
        font.pixelSize: root.theme.fontCaption
        font.bold: true
        font.capitalization: Font.AllUppercase
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: rowsColumn.implicitHeight + 28
        radius: root.theme.radiusMd
        color: root.theme.card
        border.color: root.theme.borderSubtle
        border.width: 1

        ColumnLayout {
            id: rowsColumn
            anchors.fill: parent
            anchors.margins: 14
            spacing: 16
        }
    }
}
