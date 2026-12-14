import QtQuick
import QtQuick.Controls.Basic

FluxMenu {
    id: menu
    property var modelVm: null
    readonly property bool movable: Boolean(modelVm && !modelVm.locked && !modelVm.diffSidebar)
    objectName: "dockLayoutMenu"

    component Placement: FluxMenuItem {
        required property string panel
        required property string destination
        objectName: "dockMove_" + destination
        enabled: menu.movable
        selected: Boolean(menu.modelVm && (panel === "terminal"
            ? menu.modelVm.terminalPosition === destination
            : !menu.modelVm.inspectorHidden && menu.modelVm.inspectorLeft === (destination === "left")))
        onTriggered: menu.modelVm.movePanel(panel, destination)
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
        enabled: menu.movable && menu.modelVm.terminalPosition !== "tabs"
        iconName: menu.modelVm && menu.modelVm.inspectorHidden ? "eye" : "eye-off"
        text: menu.modelVm && menu.modelVm.inspectorHidden ? qsTr("Show details") : qsTr("Hide details")
        onTriggered: menu.modelVm.toggleInspector()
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
        text: menu.modelVm && menu.modelVm.locked ? qsTr("Unlock layout") : qsTr("Lock layout")
        onTriggered: menu.modelVm.locked = !menu.modelVm.locked
    }
    FluxMenuItem {
        objectName: "dockReset"
        iconName: "restore"
        text: qsTr("Restore Classic layout")
        enabled: menu.movable
        onTriggered: menu.modelVm.resetLayout()
    }
}
