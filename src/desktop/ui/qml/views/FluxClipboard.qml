import QtQuick

QtObject {
    // When AppBootstrap registers `gfClipboard` (ClipboardBridge), copy() uses QGuiApplication::clipboard().
    readonly property var _live: (typeof gfClipboard !== "undefined" && gfClipboard) ? gfClipboard : null

    function copy(text) {
        if (!text || text.length === 0) return false;
        return _live ? _live.copy(text) : false;
    }
}
