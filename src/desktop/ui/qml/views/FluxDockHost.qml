import QtQuick
import QtQuick.Controls.Basic
import GitFlux.Native
import "../themes"

// A stable visual tree: moving a panel only changes its frame. In particular a terminal never
// detaches from its text document and a diff Loader stays active across a move.
Item {
    id: host
    objectName: "repositoryDockHost"

    property var sessionVm: null
    readonly property DockLayoutViewModel dockModel: (host.sessionVm && host.sessionVm.dockLayout)
        ? host.sessionVm.dockLayout : localDock
    property int scopeRevision: 0
    property var terminalVm: null
    property bool diffOpen: false
    property bool wipSelected: false
    readonly property alias diffPane: diffHolder
    readonly property alias stagingPane: stagingHolder
    property var layoutVm: null
    property bool diffSidebar: false
    property bool diffSidebarRight: false
    readonly property alias mainPane: mainHolder
    readonly property alias sidebarPane: sidebarGraphHolder
    readonly property alias inspectorPane: inspectorHolder
    readonly property bool canMove: !dockModel.locked && !diffSidebar
    readonly property bool tabbed: !diffSidebar && dockModel.terminalPosition === "tabs"
    readonly property bool terminalVisible: Boolean(terminalVm && terminalVm.isVisible)
    readonly property bool stagingPinned: !diffSidebar && dockModel.stagingPosition !== "default"
    readonly property bool sideTabs: !diffSidebar && dockModel.inspectorHasTabs
    readonly property bool auxTabs: !diffSidebar && dockModel.operationsPosition === "opposite"
        && dockModel.stagingPosition === "opposite"
    readonly property int tabHeight: sideTabs ? 32 : 0
    readonly property bool reviewTabs: diffOpen && !diffSidebar && (dockModel.diffPosition === "tabs"
        || (dockModel.diffPosition === "replace" && graphActive))
    readonly property bool diffVisible: diffOpen && (!reviewTabs || !graphActive)
    readonly property bool diffHasOwnPane: !diffSidebar && dockModel.diffPosition !== "replace"
    readonly property int reviewTabHeight: reviewTabs ? 32 : 0
    property bool graphActive: false
    property string selectedSide: "inspector"
    property string selectedAux: "staging"
    readonly property string activeSide: tabbed && terminalVisible ? "terminal"
        : positionOf(selectedSide) === "tabs" ? selectedSide : "inspector"
    readonly property string activeAux: auxTabs ? selectedAux
        : dockModel.stagingPosition === "opposite" ? "staging" : "operations"
    readonly property var frames: dockModel.frames
    property Item priorFocus: null

    DockLayoutViewModel { id: localDock; objectName: "localDockLayout" }

    Binding { target: host.dockModel; property: "viewport"; value: Qt.size(host.width, host.height) }
    Binding {
        target: host.dockModel
        property: "inspectorWidth"
        value: host.diffSidebar ? (host.layoutVm ? host.layoutVm.diffSidebarWidth : 0)
                                : (host.layoutVm ? host.layoutVm.inspectorWidth : 420)
    }
    Binding { target: host.dockModel; property: "terminalHeight"; value: host.layoutVm ? host.layoutVm.terminalHeight : 280 }
    Binding { target: host.dockModel; property: "terminalVisible"; value: host.terminalVisible }
    Binding { target: host.dockModel; property: "terminalMaximized"; value: Boolean(host.terminalVm && host.terminalVm.isMaximized) }
    Binding { target: host.dockModel; property: "diffOpen"; value: host.diffOpen }
    Binding { target: host.dockModel; property: "diffSidebar"; value: host.diffSidebar }
    Binding { target: host.dockModel; property: "diffSidebarRight"; value: host.diffSidebarRight }

    Connections {
        target: host.dockModel
        function onScopeChanged() {
            ++host.scopeRevision;
            host.cancelDrag();
            layoutMenu.close();
            presetsDialog.close();
        }
        function onLayoutReset() {
            host.graphActive = false;
            host.selectedSide = "inspector";
            host.selectedAux = "staging";
        }
        function onPanelPlaced(panel, destination) {
            if (panel === "diff" || panel === "graph")
                host.graphActive = panel === "graph" && destination === "tabs";
            if ((panel === "staging" || panel === "operations") && destination !== "default")
                host.showTool(panel);
            if (panel === "staging" && destination === "default" && host.wipSelected)
                host.showTool("inspector");
        }
    }

    function positionOf(panel) {
        if (panel === "operations") return dockModel.operationsPosition;
        if (panel === "staging") return dockModel.stagingPosition;
        return "tabs";
    }

    function showTool(panel) {
        if (positionOf(panel) === "opposite") {
            selectedAux = panel;
        } else if (panel === "terminal") {
            if (terminalVm && !terminalVisible) terminalVm.toggleVisible();
        } else {
            selectedSide = panel;
            if (tabbed && terminalVisible) terminalVm.isVisible = false;
        }
    }

    function showGraph() { graphActive = true; }
    function showDiff() { graphActive = false; }

    onDiffOpenChanged: {
        cancelDrag();
        graphActive = false;
    }

    function openLayoutSettings(panel) {
        presetsDialog.openForPanel(panel);
    }

    function openMenu(anchor, panel) {
        layoutMenu.panel = panel;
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

    onFramesChanged: {
        if (dropOverlay && dropOverlay.panel && dropOverlay.destination)
            dropOverlay.preview = dockModel.preview(dropOverlay.panel, dropOverlay.destination);
    }
    onCanMoveChanged: if (!canMove) cancelDrag()
    Connections {
        target: host.Window.window
        function onActiveChanged() {
            if (!host.Window.active) host.cancelDrag();
        }
    }
    onVisibleChanged: {
        if (!visible) {
            cancelDrag();
            layoutMenu.close();
            presetsDialog.close();
        }
    }

    component GraphHolder: Rectangle {
        color: Theme.surface
        radius: 12
        border.color: Theme.borderSubtle
        clip: true
    }

    component DockTab: FluxActionButton {
        required property bool current
        height: 28
        horizontalPadding: 8
        fontPixelSize: 11
        fontBold: current
        baseColor: current ? Theme.infoBg : Theme.surface
        baseBorderColor: current || visualFocus ? Theme.borderFocus : Theme.borderSubtle
        textColor: current ? Theme.infoText : Theme.textSecondary
        Accessible.role: Accessible.PageTab
        Accessible.selected: current
    }

    Row {
        visible: host.reviewTabs
        x: host.frames.main.x
        y: host.frames.main.y
        spacing: 4
        DockTab {
            objectName: "dockGraphTab"
            text: qsTr("History")
            current: host.graphActive
            onClicked: host.showGraph()
        }
        DockTab {
            objectName: "dockDiffTab"
            text: qsTr("Diff")
            current: !host.graphActive
            onClicked: host.showDiff()
        }
    }

    GraphHolder {
        id: mainHolder
        objectName: "dockMain"
        visible: !host.diffOpen || (!host.diffSidebar && (host.reviewTabs
            ? host.graphActive : dockModel.diffPosition !== "replace"))
        x: host.frames.main.x
        y: host.frames.main.y + host.reviewTabHeight
        width: host.frames.main.width
        height: Math.max(0, host.frames.main.height - host.reviewTabHeight)
    }

    GraphHolder {
        id: diffHolder
        objectName: "dockDiff"
        visible: host.diffVisible
        x: host.frames.diff.x
        y: host.frames.diff.y + host.reviewTabHeight
        width: host.frames.diff.width
        height: Math.max(0, host.frames.diff.height - host.reviewTabHeight)
    }

    FluxDockSplitter {
        scopeRevision: host.scopeRevision
        objectName: "dockReviewHandle"
        label: qsTr("Resize history and diff")
        frame: host.frames.reviewHandle
        horizontal: host.frames.reviewStacked
        reversed: dockModel.diffPosition === "right" || dockModel.diffPosition === "bottom"
        paneSize: horizontal ? host.frames.diff.height : host.frames.diff.width
        enabled: host.canMove
        onResizeRequested: function(size) { dockModel.resizeReview(size); }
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
        visible: width > 0 && (host.diffSidebar || host.activeSide === "inspector")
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

    // The terminal shortcut and the toolbar still control the active terminal tab.
    Row {
        visible: host.sideTabs
        x: host.frames.inspector.x
        y: host.frames.inspector.y
        spacing: 3
        DockTab {
            objectName: "dockDetailsTab"
            text: qsTr("Details")
            current: host.activeSide === "inspector"
            onClicked: host.showTool("inspector")
        }
        DockTab {
            objectName: "dockStagingTab"
            visible: dockModel.stagingPosition === "tabs"
            text: qsTr("Staging")
            current: host.activeSide === "staging"
            onClicked: host.showTool("staging")
        }
        DockTab {
            objectName: "dockOperationsTab"
            visible: dockModel.operationsPosition === "tabs"
            text: qsTr("Operations")
            current: host.activeSide === "operations"
            onClicked: host.showTool("operations")
        }
        DockTab {
            objectName: "dockTerminalTab"
            visible: host.tabbed
            text: qsTr("Terminal")
            current: host.activeSide === "terminal"
            onClicked: host.showTool("terminal")
        }
    }

    Row {
        visible: host.auxTabs
        x: host.frames.auxiliary.x
        y: host.frames.auxiliary.y
        spacing: 4
        DockTab {
            objectName: "dockAuxStagingTab"
            text: qsTr("Staging")
            current: host.activeAux === "staging"
            onClicked: host.showTool("staging")
        }
        DockTab {
            objectName: "dockAuxOperationsTab"
            text: qsTr("Operations")
            current: host.activeAux === "operations"
            onClicked: host.showTool("operations")
        }
    }

    component ToolHolder: Item {
        required property string panel
        readonly property rect frame: host.frames[panel]
        readonly property bool opposite: host.positionOf(panel) === "opposite"
        readonly property int offset: opposite ? (host.auxTabs ? 32 : 0) : host.tabHeight
        visible: !host.diffSidebar && frame.width > 0 && (opposite ? host.activeAux : host.activeSide) === panel
        x: frame.x
        y: frame.y + offset
        width: frame.width
        height: Math.max(0, frame.height - offset)
    }

    ToolHolder { id: stagingHolder; panel: "staging" }
    ToolHolder {
        panel: "operations"
        FluxDockOperations {
            anchors.fill: parent
            dockHost: host
            sessionVm: host.sessionVm
            onCloseRequested: dockModel.movePanel("operations", "default")
        }
    }

    FluxDockSplitter {
        scopeRevision: host.scopeRevision
        objectName: "dockAuxiliaryHandle"
        label: qsTr("Resize opposite column")
        frame: host.frames.auxiliaryHandle
        reversed: dockModel.inspectorLeft
        paneSize: host.frames.auxiliary.width
        enabled: host.canMove
        onResizeRequested: function(size) { dockModel.resizeAuxiliary(size); }
    }

    TerminalDockPanel {
        objectName: "dockTerminal"
        dockHost: host
        terminalVm: host.terminalVm
        visible: host.terminalVisible
        x: host.frames.terminal.x
        y: host.frames.terminal.y + (host.tabbed ? host.tabHeight : 0)
        width: host.frames.terminal.width
        height: Math.max(0, host.frames.terminal.height - (host.tabbed ? host.tabHeight : 0))
        z: 2
    }

    FluxDockSplitter {
        scopeRevision: host.scopeRevision
        objectName: "dockInspectorHandle"
        label: qsTr("Resize details")
        frame: host.frames.inspectorHandle
        reversed: host.diffSidebar ? host.diffSidebarRight : !dockModel.inspectorLeft
        paneSize: host.frames.inspector.width
        enabled: !dockModel.locked
        onResizeRequested: function(size) {
            const fitted = dockModel.fittedInspectorWidth(size);
            if (host.diffSidebar && host.layoutVm) host.layoutVm.setDiffSidebarWidth(fitted);
            else dockModel.resizeInspector(fitted);
        }
    }

    FluxDockSplitter {
        scopeRevision: host.scopeRevision
        objectName: "dockTerminalHandle"
        label: qsTr("Resize terminal")
        frame: host.frames.terminalHandle
        horizontal: true
        reversed: host.diffSidebar || dockModel.terminalPosition !== "top"
        paneSize: host.frames.terminal.height
        enabled: !dockModel.locked
        onResizeRequested: function(size) {
            const fitted = dockModel.fittedTerminalHeight(size);
            if (host.terminalVm) host.terminalVm.isMaximized = false;
            if (host.diffSidebar && host.layoutVm) host.layoutVm.setTerminalHeight(fitted);
            else dockModel.resizeTerminal(fitted);
        }
    }

    FluxDockMenu {
        id: layoutMenu
        modelVm: host.dockModel
        onLayoutRequested: function(panel) { host.openLayoutSettings(panel); }
    }
    FluxDockPresetsDialog {
        id: presetsDialog
        modelVm: host.dockModel
        coordinator: host.sessionVm && host.sessionVm.layoutCoordinator ? host.sessionVm.layoutCoordinator : null
    }
    FluxDockDropOverlay {
        id: dropOverlay
        objectName: "dockDropOverlay"
        anchors.fill: parent
        inspectorLeft: dockModel.inspectorLeft
        diffOpen: host.diffOpen
        onCancelled: host.cancelDrag()
    }
}
