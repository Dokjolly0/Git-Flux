import QtQuick
import QtQuick.Layouts
import "../themes"

ColumnLayout {
    id: dockContainer

    required property FluxTheme theme
    property var terminalVm: null
    property Item hostItem: dockContainer
    property real terminalHeight: 280
    readonly property bool isTerminalVisible: Boolean(terminalVm && terminalVm.isVisible)

    signal terminalHeightChangedRequested(real nextHeight)

    spacing: 0

    // Vertical Drag Resize Handle between Graph/Diff and Bottom Terminal
    Rectangle {
        visible: dockContainer.isTerminalVisible
        Layout.fillWidth: true
        Layout.preferredHeight: 6
        color: "transparent"
        z: 20

        Rectangle {
            anchors.centerIn: parent
            width: 44
            height: 2
            radius: 1
            color: (resizeHandleMa.containsMouse || resizeHandleMa.pressed) ? dockContainer.theme.accentCyan : dockContainer.theme.borderSubtle
            Behavior on color { ColorAnimation { duration: dockContainer.theme.animFast } }
        }

        MouseArea {
            id: resizeHandleMa
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.SizeVerCursor
            property real dragStartY: 0
            property real dragStartHeight: 280

            onPressed: function (mouse) {
                dragStartY = mapToItem(dockContainer.hostItem, 0, mouse.y).y;
                dragStartHeight = terminalDock.height;
                if (dockContainer.terminalVm && dockContainer.terminalVm.isMaximized) {
                    dockContainer.terminalVm.isMaximized = false;
                }
            }

            onPositionChanged: function (mouse) {
                if (!pressed) return;
                const currentY = mapToItem(dockContainer.hostItem, 0, mouse.y).y;
                const delta = dragStartY - currentY;
                const maxH = Math.max(220, dockContainer.hostItem.height - 166);
                dockContainer.terminalHeightChangedRequested(Math.max(150, Math.min(maxH, dragStartHeight + delta)));
            }
        }
    }

    TerminalDockPanel {
        id: terminalDock
        visible: dockContainer.isTerminalVisible
        terminalVm: dockContainer.terminalVm
        Layout.fillWidth: true
        Layout.preferredHeight: (dockContainer.terminalVm && dockContainer.terminalVm.isMaximized)
            ? Math.max(260, dockContainer.hostItem.height * 0.70)
            : Math.max(150, Math.min(dockContainer.terminalHeight, Math.max(220, dockContainer.hostItem.height - 166)))
        z: 30
    }
}
