import QtQuick
import QtQuick.Controls.Basic
import "../themes"

// An explicit grip keeps panel drags separate from branch drags, text selection and terminal tabs.
// A click (or Space/Enter) opens the placement menu for this panel.
FluxIconButton {
    id: grip
    property Item dockHost: null
    property string panelId: ""
    objectName: "dockGrip_" + panelId
    visible: Boolean(dockHost && dockHost.canMove)
    iconName: "grip"
    iconColor: pointer.containsMouse || visualFocus ? theme.accentCyan : theme.textSecondary
    baseColor: pointer.containsMouse || visualFocus ? theme.cardHover : "transparent"
    focusPolicy: Qt.TabFocus
    Accessible.name: {
        switch (panelId) {
        case "graph": return qsTr("Move history");
        case "diff": return qsTr("Move diff");
        case "staging": return qsTr("Move staging");
        case "operations": return qsTr("Move operations");
        case "terminal": return qsTr("Move terminal");
        default: return qsTr("Move details");
        }
    }
    ToolTip.visible: pointer.containsMouse && !pointer.pressed
    ToolTip.text: qsTr("Drag to move or click for layout options")
    onClicked: dockHost.openMenu(grip, grip.panelId)
    Keys.onReturnPressed: dockHost.openMenu(grip, grip.panelId)
    Keys.onEnterPressed: dockHost.openMenu(grip, grip.panelId)

    MouseArea {
        id: pointer
        anchors.fill: parent
        hoverEnabled: true
        preventStealing: true
        cursorShape: started && pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        property point origin
        property bool started: false

        onPressed: function(mouse) {
            origin = Qt.point(mouse.x, mouse.y);
            started = false;
        }
        onPositionChanged: function(mouse) {
            if (!pressed || !grip.dockHost) return;
            if (!started) {
                if (Math.hypot(mouse.x - origin.x, mouse.y - origin.y) < Qt.styleHints.startDragDistance) return;
                started = true;
                grip.dockHost.beginDrag(grip.panelId);
            }
            grip.dockHost.updateDrag(mapToItem(grip.dockHost, mouse.x, mouse.y));
        }
        onReleased: function(mouse) {
            if (!grip.dockHost) return;
            if (started) grip.dockHost.finishDrag(mapToItem(grip.dockHost, mouse.x, mouse.y));
            else if (containsMouse) grip.dockHost.openMenu(grip, grip.panelId);
        }
        onCanceled: if (grip.dockHost) grip.dockHost.cancelDrag()
    }
}
