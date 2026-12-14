import QtQuick
import QtQuick.Controls.Basic

FluxMenu {
    id: layoutMenu
    property var modelVm: null
    signal presetsRequested()
    readonly property bool movable: Boolean(modelVm && !modelVm.locked && !modelVm.diffSidebar)
    objectName: "dockLayoutMenu"

    component Placement: FluxMenuItem {
        required property string panel
        required property string destination
        objectName: "dockMove_" + panel + "_" + destination
        enabled: layoutMenu.movable
        selected: Boolean(layoutMenu.modelVm && (panel === "inspector"
            ? !layoutMenu.modelVm.inspectorHidden && layoutMenu.modelVm.inspectorLeft === (destination === "left")
            : layoutMenu.modelVm[panel + "Position"] === destination))
        onTriggered: layoutMenu.modelVm.movePanel(panel, destination)
    }

    Placement {
        text: qsTr("Details on the left")
        iconName: "chevron-left"
        panel: "inspector"
        destination: "left"
    }
    Placement {
        text: qsTr("Details on the right")
        iconName: "chevron-right"
        panel: "inspector"
        destination: "right"
    }
    FluxMenuItem {
        objectName: "dockToggleInspector"
        enabled: layoutMenu.movable && !layoutMenu.modelVm.inspectorHasTabs
        iconName: layoutMenu.modelVm && layoutMenu.modelVm.inspectorHidden ? "eye" : "eye-off"
        text: layoutMenu.modelVm && layoutMenu.modelVm.inspectorHidden ? qsTr("Show details") : qsTr("Hide details")
        onTriggered: layoutMenu.modelVm.toggleInspector()
    }
    FluxMenuSeparator {}
    FluxMenu {
        title: qsTr("History and diff")
        enabled: layoutMenu.movable
        Placement { panel: "diff"; destination: "replace"; text: qsTr("Replace history with the diff") }
        Placement { panel: "diff"; destination: "tabs"; text: qsTr("History and diff tabs") }
        FluxMenuSeparator {}
        Placement { panel: "diff"; destination: "left"; text: qsTr("Diff to the left of history") }
        Placement { panel: "diff"; destination: "right"; text: qsTr("Diff to the right of history") }
        Placement { panel: "diff"; destination: "top"; text: qsTr("Diff above history") }
        Placement { panel: "diff"; destination: "bottom"; text: qsTr("Diff below history") }
    }
    FluxMenu {
        title: qsTr("Staging")
        objectName: "dockStagingMenu"
        enabled: layoutMenu.movable
        Placement { panel: "staging"; destination: "default"; text: qsTr("Follow working tree selection") }
        Placement { panel: "staging"; destination: "tabs"; text: qsTr("Tab with details") }
        Placement { panel: "staging"; destination: "opposite"; text: qsTr("Opposite column") }
    }
    FluxMenu {
        title: qsTr("Operations")
        enabled: layoutMenu.movable
        Placement { panel: "operations"; destination: "default"; text: qsTr("Hide operations") }
        Placement { panel: "operations"; destination: "tabs"; text: qsTr("Tab with details") }
        Placement { panel: "operations"; destination: "opposite"; text: qsTr("Opposite column") }
    }
    FluxMenuSeparator {}
    Placement {
        text: qsTr("Terminal below graph or diff")
        iconName: "terminal"
        panel: "terminal"
        destination: "under"
    }
    Placement {
        text: qsTr("Terminal at the top · full width")
        iconName: "to-top"
        panel: "terminal"
        destination: "top"
    }
    Placement {
        text: qsTr("Terminal at the bottom · full width")
        iconName: "to-bottom"
        panel: "terminal"
        destination: "bottom"
    }
    Placement {
        text: qsTr("Terminal in a tab with details")
        iconName: "grid"
        panel: "terminal"
        destination: "tabs"
    }
    FluxMenuSeparator {}
    FluxMenuItem {
        objectName: "dockLock"
        iconName: "lock"
        text: layoutMenu.modelVm && layoutMenu.modelVm.locked ? qsTr("Unlock layout") : qsTr("Lock layout")
        onTriggered: layoutMenu.modelVm.locked = !layoutMenu.modelVm.locked
    }
    FluxMenuItem {
        objectName: "dockReset"
        iconName: "restore"
        text: qsTr("Restore Classic layout")
        enabled: layoutMenu.movable
        onTriggered: layoutMenu.modelVm.resetLayout()
    }

    FluxMenuSeparator {}
    FluxMenuItem {
        text: qsTr("Layout presets…")
        iconName: "grid"
        onTriggered: layoutMenu.presetsRequested()
    }
    FluxMenuItem {
        text: layoutMenu.modelVm && layoutMenu.modelVm.workspaceScoped
            ? qsTr("Use shared layout") : qsTr("Restore default preset")
        iconName: "restore"
        enabled: layoutMenu.movable
        onTriggered: layoutMenu.modelVm.restoreDefault()
    }
}
