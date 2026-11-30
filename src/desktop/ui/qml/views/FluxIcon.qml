import QtQuick
import QtQuick.Controls.impl
import "../themes"
import "FluxIcons.js" as FluxIcons

// Monochrome Lucide icon tinted with a theme color: FluxIcon { name: "branch"; color: theme.success }.
// `name` is an app icon name from FluxIcons.js, never a file name.
// (An Item wrapping IconImage: IconImage's own FINAL `name` is the system icon-theme name.)
Item {
    id: root

    property FluxTheme theme: FluxTheme {}
    property string name: ""
    property int size: 16
    property color color: theme.textSecondary

    readonly property alias status: image.status
    readonly property alias source: image.source

    visible: name.length > 0
    width: size
    height: size
    implicitWidth: size
    implicitHeight: size

    IconImage {
        id: image
        anchors.fill: parent
        sourceSize: Qt.size(root.size, root.size)
        fillMode: Image.PreserveAspectFit
        source: FluxIcons.url(root.name)
        color: root.color
    }
}
