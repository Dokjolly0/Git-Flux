import QtQuick
import "FluxIcons.js" as FluxIcons

// Two-color layer of a FluxIcon, created by FluxIcon only while it needs two colors (never for single-color
// icons, so they do not pay for an extra object). Rendered by the C++ "fluxicon" image provider.
Image {
    id: duo

    property string iconName: ""
    property int size: 16
    property color primary: "white"
    property color accent: "white"

    anchors.fill: parent
    // Rendered at the physical pixel size so it stays sharp on high-DPI screens
    sourceSize: Qt.size(Math.ceil(duo.size * Screen.devicePixelRatio), Math.ceil(duo.size * Screen.devicePixelRatio))
    fillMode: Image.PreserveAspectFit
    source: duo.iconName.length === 0 ? ""
        : ("image://fluxicon/" + encodeURIComponent(FluxIcons.url(duo.iconName).toString())
            + "?p=" + encodeURIComponent(duo.primary.toString())
            + "&a=" + encodeURIComponent(duo.accent.toString()))
}
