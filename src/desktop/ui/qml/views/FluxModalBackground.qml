import QtQuick
import "../themes"

Rectangle {
    readonly property FluxTheme theme: Theme

    color: theme.surfaceElevated
    radius: theme.radiusLg
    border.color: theme.borderHighlight
    border.width: 1

    Rectangle {
        z: -2
        anchors.fill: parent
        anchors.margins: -8
        radius: 20
        color: theme.shadowBase
        opacity: 0.30
    }
    Rectangle {
        z: -1
        anchors.fill: parent
        anchors.margins: -2
        radius: 16
        color: theme.shadowBase
        opacity: 0.40
    }
}
