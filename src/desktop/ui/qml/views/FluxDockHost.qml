import QtQuick
import QtQuick.Controls.Basic
import GitFlux.Native
import "../themes"

// A stable visual tree: moving a panel only changes its frame. In particular a terminal never
// detaches from its text document and a diff Loader stays active across a move.
Item {
    id: host
    objectName: "repositoryDockHost"

    property var terminalVm: null
    property var layoutVm: null
    property bool diffSidebar: false
    property bool diffSidebarRight: false
    readonly property alias mainPane: mainHolder
    readonly property alias sidebarPane: sidebarGraphHolder
    readonly property alias inspectorPane: inspectorHolder
    readonly property bool canMove: !dockModel.locked && !diffSidebar
    readonly property bool tabbed: !diffSidebar && dockModel.terminalPosition === "tabs"
    readonly property bool terminalVisible: Boolean(terminalVm && terminalVm.isVisible)
    readonly property int tabHeight: tabbed ? 32 : 0
    readonly property var frames: dockModel.frames
    property Item priorFocus: null

    DockLayoutViewModel {
        id: dockModel
        objectName: "dockLayoutVm"
        viewport: Qt.size(host.width, host.height)
        inspectorWidth: host.diffSidebar ? (host.layoutVm ? host.layoutVm.diffSidebarWidth : 0)
                                        : (host.layoutVm ? host.layoutVm.inspectorWidth : 420)
        terminalHeight: host.layoutVm ? host.layoutVm.terminalHeight : 280
        terminalVisible: host.terminalVisible
        terminalMaximized: Boolean(host.terminalVm && host.terminalVm.isMaximized)
        diffSidebar: host.diffSidebar
        diffSidebarRight: host.diffSidebarRight
    }

    function openMenu(anchor) {
        const pos = anchor.mapToItem(host, 0, anchor.height + 4);
        layoutMenu.popup(pos.x, pos.y);
    }

    function beginDrag(panel) {
        if (!canMove) return;
        priorFocus = host.Window.activeFocusItem;
        dropOverlay.panel = panel;
        dropOverlay.forceActiveFocus();
    }

    function updateDrag(point) {
        if (!dropOverlay.panel) return;
        const dest = dropOverlay.targetAt(point);
        if (dest === dropOverlay.destination) return;
        dropOverlay.destination = dest;
        dropOverlay.preview = dockModel.preview(dropOverlay.panel, dest);
    }

    function cancelDrag() {
        if (!dropOverlay.panel) return;
        const restore = dropOverlay.activeFocus && priorFocus && priorFocus.visible;
        dropOverlay.panel = "";
        dropOverlay.destination = "";
        if (restore) priorFocus.forceActiveFocus();
        priorFocus = null;
    }

    function finishDrag(point) {
        if (!dropOverlay.panel) return;
        const panel = dropOverlay.panel;
        const dest = dropOverlay.targetAt(point);
        cancelDrag();
        if (dest !== "") dockModel.movePanel(panel, dest);
    }

    onCanMoveChanged: if (!canMove) cancelDrag()
    onVisibleChanged: {
        if (!visible) {
            cancelDrag();
            layoutMenu.close();
        }
    }

    component GraphHolder: Rectangle {
        color: Theme.surface
        radius: 12
        border.color: Theme.borderSubtle
        clip: true
    }

    GraphHolder {
        id: mainHolder
        objectName: "dockMain"
        x: host.frames.main.x
        y: host.frames.main.y
        width: host.frames.main.width
        height: host.frames.main.height
    }

    // Only the file/line history sidebar needs an internal split. Its saved proportions are
    // independent of the normal inspector and of the terminal.
    SplitView {
        id: sideColumn
        objectName: "dockInspector"
        x: host.frames.inspector.x
        y: host.frames.inspector.y + host.tabHeight
        width: host.frames.inspector.width
        height: Math.max(0, host.frames.inspector.height - host.tabHeight)
        visible: width > 0 && !(host.tabbed && host.terminalVisible)
        orientation: Qt.Vertical

        onResizingChanged: {
            if (!resizing && host.diffSidebar && host.layoutVm)
                host.layoutVm.setDiffSidebarListHeight(sidebarGraphHolder.height, height);
        }
        handle: Rectangle {
            implicitHeight: 6
            color: "transparent"
            Rectangle {
                anchors.centerIn: parent
                width: 36
                height: 2
                radius: 1
                color: SplitHandle.hovered || SplitHandle.pressed ? Theme.accentCyan : Theme.borderSubtle
            }
        }

        GraphHolder {
            id: sidebarGraphHolder
            objectName: "dockSidebarGraph"
            visible: host.diffSidebar
            SplitView.minimumHeight: 140
            SplitView.preferredHeight: Math.round(sideColumn.height *
                (host.layoutVm ? host.layoutVm.diffSidebarListPermille : 500) / 1000)
        }

        Item {
            id: inspectorHolder
            SplitView.minimumHeight: 160
            SplitView.fillHeight: true

            // The inspector already has a 16 px top margin. Leave the file filters and WIP editor
            // all of their existing vertical space.
            FluxDockGrip {
                dockHost: host
                panelId: "inspector"
                anchors.horizontalCenter: parent.horizontalCenter
                width: 52
                height: 16
                contentItem.rotation: 90
                z: 1
            }
        }
    }

    // Visibility on TerminalSessionViewModel is also the active tab. The toolbar and terminal
    // shortcut therefore still work when the terminal shares the inspector.
    Row {
        visible: host.tabbed
        x: host.frames.inspector.x
        y: host.frames.inspector.y
        spacing: 4

        FluxActionButton {
            objectName: "dockDetailsTab"
            height: 28
            text: qsTr("Details")
            iconName: "list"
            baseColor: host.terminalVisible ? Theme.surface : Theme.infoBg
            textColor: host.terminalVisible ? Theme.textSecondary : Theme.infoText
            onClicked: if (host.terminalVm) host.terminalVm.isVisible = false
        }
        FluxActionButton {
            objectName: "dockTerminalTab"
            height: 28
            text: qsTr("Terminal")
            iconName: "terminal"
            baseColor: host.terminalVisible ? Theme.infoBg : Theme.surface
            textColor: host.terminalVisible ? Theme.infoText : Theme.textSecondary
            onClicked: if (host.terminalVm && !host.terminalVisible) host.terminalVm.toggleVisible()
        }
    }

    TerminalDockPanel {
        objectName: "dockTerminal"
        dockHost: host
        terminalVm: host.terminalVm
        visible: host.terminalVisible
        x: host.frames.terminal.x
        y: host.frames.terminal.y + host.tabHeight
        width: host.frames.terminal.width
        height: Math.max(0, host.frames.terminal.height - host.tabHeight)
        z: 2
    }

    FluxDockSplitter {
        objectName: "dockInspectorHandle"
        frame: host.frames.inspectorHandle
        reversed: host.diffSidebar ? host.diffSidebarRight : !dockModel.inspectorLeft
        paneSize: host.frames.inspector.width
        enabled: !dockModel.locked
        onResizeRequested: function(size) {
            const fitted = dockModel.fittedInspectorWidth(size);
            if (!host.layoutVm) dockModel.inspectorWidth = fitted;
            else if (host.diffSidebar) host.layoutVm.setDiffSidebarWidth(fitted);
            else host.layoutVm.setInspectorWidth(fitted);
        }
    }

    FluxDockSplitter {
        objectName: "dockTerminalHandle"
        frame: host.frames.terminalHandle
        horizontal: true
        reversed: host.diffSidebar || dockModel.terminalPosition !== "top"
        paneSize: host.frames.terminal.height
        enabled: !dockModel.locked
        onResizeRequested: function(size) {
            const fitted = dockModel.fittedTerminalHeight(size);
            if (host.terminalVm) host.terminalVm.isMaximized = false;
            if (host.layoutVm) host.layoutVm.setTerminalHeight(fitted);
            else dockModel.terminalHeight = fitted;
        }
    }

    FluxDockMenu { id: layoutMenu; modelVm: dockModel }
    FluxDockDropOverlay {
        id: dropOverlay
        objectName: "dockDropOverlay"
        anchors.fill: parent
        inspectorLeft: dockModel.inspectorLeft
        onCancelled: host.cancelDrag()
    }
}
