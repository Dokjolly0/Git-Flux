import QtQuick
import "FluxIcons.js" as FluxIcons

// Lucide icon tinted with theme colors: FluxIcon { name: "branch"; color: theme.success }.
// `name` is an app icon name from FluxIcons.js, never a file name.
//
// Single-color icons are glyphs of the Lucide icon font (family "lucide", registered once per process by
// FluxIconProvider::install): the icon is a plain Text, as cheap as a text label, with glyphs shared through
// the font cache.
// Two colors: set `accentColor` to paint the SVG elements marked data-layer="accent"; only then a
// FluxIconDuoImage (rendered by the C++ "fluxicon" provider) is created as a child, and destroyed when no longer
// needed. A disabled icon always falls back to a single color.
Text {
    id: root

    // Optional theme for the default color. Not created per icon: the live theme (gfTheme) is used otherwise.
    property var theme: null
    property string name: ""
    property int size: 16
    // Transparent = no accent: the whole icon uses `color`
    property color accentColor: "transparent"

    readonly property bool multiColor: root.enabled && root.accentColor.a > 0
        && !Qt.colorEqual(root.accentColor, root.color)
    // 1 (Ready) once the icon can be drawn: the glyph is known, or the two-color image is loaded
    readonly property int status: multiColor
        ? (duoImage ? duoImage.status : 2)
        : (root.text.length > 0 ? 1 : 0)

    // Two-color layer, created on demand (see updateDuoImage)
    property Item duoImage: null

    visible: name.length > 0
    width: size
    height: size
    text: multiColor ? "" : FluxIcons.glyph(root.name)
    color: root.theme ? root.theme.textSecondary
        : ((typeof gfTheme !== "undefined" && gfTheme) ? gfTheme.textSecondary : "#94A3B8")
    font.family: "lucide"
    font.pixelSize: size
    // Grayscale antialiasing: native (ClearType) rendering leaves colored fringes on icon strokes
    renderType: Text.QtRendering
    font.hintingPreference: Font.PreferNoHinting
    // One line exactly `size` tall: the glyph box matches the icon box
    lineHeightMode: Text.FixedHeight
    lineHeight: size
    horizontalAlignment: Text.AlignHCenter
    verticalAlignment: Text.AlignVCenter

    function updateDuoImage() {
        if (root.multiColor && !root.duoImage) {
            const component = Qt.createComponent("FluxIconDuoImage.qml"); // compiled once, cached by the engine
            root.duoImage = component.createObject(root, {
                iconName: Qt.binding(() => root.name),
                size: Qt.binding(() => root.size),
                primary: Qt.binding(() => root.color),
                accent: Qt.binding(() => root.accentColor)
            });
        } else if (!root.multiColor && root.duoImage) {
            root.duoImage.destroy();
            root.duoImage = null;
        }
    }

    onMultiColorChanged: updateDuoImage()
    Component.onCompleted: updateDuoImage()
}
