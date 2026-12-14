import QtQuick
import "../themes"

Item {
    id: overlay
    property string panel: ""
    property string destination: ""
    property rect preview
    property bool inspectorLeft: false
    signal cancelled()

    visible: panel !== ""
    z: 100
    Keys.onShortcutOverride: function(event) {
        if (event.key === Qt.Key_Escape) event.accepted = true;
    }
    Keys.onEscapePressed: overlay.cancelled()

    // The preview is the actual future panel frame. Larger hit areas make narrow targets easy to reach.
    function targetAt(point) {
        if (!contains(point)) return "";
        if (panel === "inspector") return point.x < width / 2 ? "left" : "right";
        if (point.y < height / 4) return "top";
        if (point.y >= height * 3 / 4) return "bottom";
        const inSide = inspectorLeft ? point.x < width / 3 : point.x >= width * 2 / 3;
        return inSide ? "tabs" : "under";
    }

    Rectangle {
        anchors.fill: parent
        color: Qt.alpha(Theme.canvas, 0.48)
    }

    Rectangle {
        objectName: "dockPreview"
        visible: overlay.destination !== ""
        x: overlay.preview.x
        y: overlay.preview.y
        width: overlay.preview.width
        height: overlay.preview.height
        color: Qt.alpha(Theme.borderFocus, 0.18)
        border.width: 2
        border.color: Theme.borderFocus
        radius: Theme.radiusLg
    }

    component Zone: Rectangle {
        required property string key
        required property string label
        readonly property bool active: overlay.destination === key
        color: active ? Theme.infoBg : Theme.surfaceElevated
        border.color: active ? Theme.accentCyan : Theme.borderHighlight
        radius: Theme.radiusMd
        width: title.implicitWidth + 28
        height: 36
        Text {
            id: title
            anchors.centerIn: parent
            text: parent.label
            font.pixelSize: 12
            font.bold: true
            color: parent.active ? Theme.infoText : Theme.textPrimary
        }
    }

    Zone {
        visible: overlay.panel === "inspector"
        key: "left"
        label: qsTr("Left")
        x: (parent.width / 2 - width) / 2
        anchors.verticalCenter: parent.verticalCenter
    }
    Zone {
        visible: overlay.panel === "inspector"
        key: "right"
        label: qsTr("Right")
        x: (parent.width * 1.5 - width) / 2
        anchors.verticalCenter: parent.verticalCenter
    }
    Zone {
        visible: overlay.panel === "terminal"
        key: "top"
        label: qsTr("Top · full width")
        y: parent.height / 8 - height / 2
        anchors.horizontalCenter: parent.horizontalCenter
    }
    Zone {
        visible: overlay.panel === "terminal"
        key: "bottom"
        label: qsTr("Bottom · full width")
        y: parent.height * 7 / 8 - height / 2
        anchors.horizontalCenter: parent.horizontalCenter
    }
    Zone {
        visible: overlay.panel === "terminal"
        key: "tabs"
        label: qsTr("Tab with details")
        x: parent.width * (overlay.inspectorLeft ? 1 : 5) / 6 - width / 2
        anchors.verticalCenter: parent.verticalCenter
    }
    Zone {
        visible: overlay.panel === "terminal"
        key: "under"
        label: qsTr("Below graph or diff")
        x: parent.width * (overlay.inspectorLeft ? 2 : 1) / 3 - width / 2
        anchors.verticalCenter: parent.verticalCenter
    }
}
