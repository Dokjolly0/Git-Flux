import QtQuick
import QtQuick.Layouts
import "../themes"

Item {
    id: overlay
    property string panel: ""
    property string destination: ""
    property rect preview
    property bool inspectorLeft: false
    property bool diffOpen: false
    readonly property bool review: panel === "diff" || (panel === "graph" && diffOpen)
    readonly property bool tool: panel === "staging" || panel === "operations"
    readonly property bool columns: panel === "inspector" || (panel === "graph" && !diffOpen)
    signal cancelled()
    FluxDockOptions { id: dockOptions }

    visible: panel !== ""
    z: 100
    Keys.onShortcutOverride: function(event) {
        if (event.key === Qt.Key_Escape) event.accepted = true;
    }
    Keys.onEscapePressed: overlay.cancelled()

    // The preview is the actual future panel frame. Larger hit areas make narrow targets easy to reach.
    function targetAt(point) {
        if (!contains(point)) return "";
        const left = point.x < width / 2;
        if (columns && panel === "graph") return left ? "beforeInspector" : "afterInspector";
        if (columns) return left ? "left" : "right";
        if (tool) return left === inspectorLeft ? "tabs" : "opposite";
        if (review) {
            if (point.y < height / 4) return "top";
            if (point.y >= height * 3 / 4) return "bottom";
            if (point.x < width / 3) return "left";
            if (point.x >= width * 2 / 3) return "right";
            return "tabs";
        }
        if (point.y < height / 4) return "top";
        if (point.y >= height * 3 / 4) return "bottom";
        const inSide = inspectorLeft ? point.x < width / 3 : point.x >= width * 2 / 3;
        return inSide ? "tabs" : "under";
    }

    Rectangle {
        anchors.fill: parent
        color: Qt.alpha(Theme.canvas, 0.32)
    }

    Rectangle {
        objectName: "dockPreview"
        visible: overlay.destination !== ""
        x: overlay.preview.x
        y: overlay.preview.y
        width: overlay.preview.width
        height: overlay.preview.height
        color: Qt.alpha(Theme.borderFocus, 0.15)
        border.width: 2
        border.color: Theme.borderFocus
        radius: Theme.radiusLg
    }

    Rectangle {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.margins: 12
        width: dragHelp.implicitWidth + 18
        height: 30
        radius: Theme.radiusSm
        color: Theme.surface
        border.color: Theme.borderHighlight

        RowLayout {
            id: dragHelp
            anchors.centerIn: parent
            spacing: 6
            FluxIcon { name: "grip"; size: 13; color: Theme.textSecondary }
            Text {
                text: qsTr("Moving %1 · Esc to cancel").arg(overlay.panel === "diff" ? qsTr("Diff") : dockOptions.title(overlay.panel))
                color: Theme.textPrimary
                font.pixelSize: Theme.fontCaption
            }
        }
    }

    component Zone: Rectangle {
        id: zone
        required property string key
        required property string label
        readonly property bool active: overlay.destination === key
        readonly property string icon: key === "tabs" ? "grid" : key === "under" ? "terminal"
            : key === "top" ? "to-top" : key === "bottom" ? "to-bottom"
            : key === "left" || key === "beforeInspector" ? "chevron-left"
            : key === "right" || key === "afterInspector" ? "chevron-right" : "list"
        color: active ? Theme.infoBg : Theme.surfaceElevated
        border.color: active ? Theme.borderFocus : Theme.borderHighlight
        border.width: active ? 2 : 1
        radius: Theme.radiusSm
        width: zoneContent.implicitWidth + 20
        height: 32

        RowLayout {
            id: zoneContent
            anchors.centerIn: parent
            spacing: 6
            FluxIcon {
                name: zone.icon
                size: 13
                color: zone.active ? Theme.infoText : Theme.textSecondary
            }
            Text {
                text: zone.label
                font.pixelSize: Theme.fontCaption
                font.bold: zone.active
                color: zone.active ? Theme.infoText : Theme.textPrimary
            }
        }
    }

    Zone {
        visible: overlay.columns || overlay.tool || overlay.review
        key: overlay.tool ? (overlay.inspectorLeft ? "tabs" : "opposite")
            : overlay.columns && overlay.panel === "graph" ? "beforeInspector" : "left"
        label: overlay.tool ? (overlay.inspectorLeft ? qsTr("Tab with details") : qsTr("Opposite column")) : qsTr("Left")
        x: parent.width / (overlay.review ? 6 : 4) - width / 2
        anchors.verticalCenter: parent.verticalCenter
    }
    Zone {
        visible: overlay.columns || overlay.tool || overlay.review
        key: overlay.tool ? (overlay.inspectorLeft ? "opposite" : "tabs")
            : overlay.columns && overlay.panel === "graph" ? "afterInspector" : "right"
        label: overlay.tool ? (overlay.inspectorLeft ? qsTr("Opposite column") : qsTr("Tab with details")) : qsTr("Right")
        x: parent.width * (overlay.review ? 5 / 6 : 0.75) - width / 2
        anchors.verticalCenter: parent.verticalCenter
    }
    Zone {
        visible: overlay.panel === "terminal" || overlay.review
        key: "top"
        label: overlay.review ? qsTr("Above") : qsTr("Top · full width")
        y: parent.height / 8 - height / 2
        anchors.horizontalCenter: parent.horizontalCenter
    }
    Zone {
        visible: overlay.panel === "terminal" || overlay.review
        key: "bottom"
        label: overlay.review ? qsTr("Below") : qsTr("Bottom · full width")
        y: parent.height * 7 / 8 - height / 2
        anchors.horizontalCenter: parent.horizontalCenter
    }
    Zone {
        visible: overlay.review
        key: "tabs"
        label: qsTr("History and diff tabs")
        anchors.centerIn: parent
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
