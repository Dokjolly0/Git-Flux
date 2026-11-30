import QtQuick
import QtQuick.Controls.impl
import "../themes"
import "FluxIcons.js" as FluxIcons

// Lucide icon tinted with theme colors: FluxIcon { name: "branch"; color: theme.success }.
// `name` is an app icon name from FluxIcons.js, never a file name.
//
// Two colors: set `accentColor` (e.g. theme.success) to paint the elements marked data-layer="accent" in the
// SVG. Single-color icons (the default) are tinted by IconImage; two-color icons are rendered by the C++
// "fluxicon" image provider. A disabled icon always falls back to a single color.
// (An Item wrapping the images: IconImage's own FINAL `name` is the system icon-theme name.)
Item {
    id: root

    property FluxTheme theme: FluxTheme {}
    property string name: ""
    property int size: 16
    property color color: theme.textSecondary
    // Transparent = no accent: the whole icon uses `color`
    property color accentColor: "transparent"

    readonly property bool multiColor: root.enabled && root.accentColor.a > 0
        && !Qt.colorEqual(root.accentColor, root.color)
    readonly property url svgUrl: FluxIcons.url(root.name)
    readonly property int status: multiColor ? multiImage.status : monoImage.status
    readonly property url source: multiColor ? multiImage.source : svgUrl

    visible: name.length > 0
    width: size
    height: size
    implicitWidth: size
    implicitHeight: size

    IconImage {
        id: monoImage
        anchors.fill: parent
        visible: !root.multiColor
        sourceSize: Qt.size(root.size, root.size)
        fillMode: Image.PreserveAspectFit
        source: root.multiColor ? "" : root.svgUrl
        color: root.color
    }

    Image {
        id: multiImage
        anchors.fill: parent
        visible: root.multiColor
        // Rendered at the physical pixel size so it stays sharp on high-DPI screens
        sourceSize: Qt.size(Math.ceil(root.size * Screen.devicePixelRatio), Math.ceil(root.size * Screen.devicePixelRatio))
        fillMode: Image.PreserveAspectFit
        smooth: true
        source: (root.multiColor && root.svgUrl.toString().length > 0)
            ? ("image://fluxicon/" + encodeURIComponent(root.svgUrl.toString())
                + "?p=" + encodeURIComponent(root.color.toString())
                + "&a=" + encodeURIComponent(root.accentColor.toString()))
            : ""
    }
}
