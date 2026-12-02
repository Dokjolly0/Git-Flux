import QtQuick
import "../themes"
import GitFlux.Native

Rectangle {
    id: root

    // Reuse the global live theme (gfTheme) instead of instantiating a FluxTheme QObject per avatar delegate.
    property var theme: null
    readonly property var _theme: root.theme ? root.theme
        : ((typeof gfTheme !== "undefined" && gfTheme) ? gfTheme : null)

    property string avatarUrl: ""
    property string initials: "??"
    property color avatarColor: _theme ? _theme.accentBlue : "#2563EB"
    property color maskColor: _theme ? _theme.canvas : "#0B1120"
    property color ringColor: "transparent"
    property real ringWidth: 0
    property int initialsFontSize: 10
    property color initialsColor: _theme ? _theme.selectionText : "#FFFFFF"

    radius: width / 2
    color: avatarImg.status === Image.Ready ? "transparent" : avatarColor
    border.width: 0

    Image {
        id: avatarImg
        anchors.fill: parent
        source: root.avatarUrl
        sourceSize: Qt.size(64, 64)
        asynchronous: true
        fillMode: Image.PreserveAspectCrop
        smooth: true
        mipmap: true
    }

    CircularAvatarMask {
        anchors.fill: parent
        visible: avatarImg.status === Image.Ready
        maskColor: root.maskColor
        ringColor: root.ringColor
        ringWidth: root.ringWidth
    }

    Text {
        anchors.centerIn: parent
        text: root.initials || "??"
        color: root.initialsColor
        font.pixelSize: root.initialsFontSize
        font.bold: true
        visible: avatarImg.status !== Image.Ready
    }
}
