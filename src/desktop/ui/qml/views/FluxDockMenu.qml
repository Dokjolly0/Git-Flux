import QtQuick

// A grip opens just the destinations for that panel.
FluxMenu {
    id: dockMenu
    required property var modelVm
    property string panel: "inspector"
    property bool openEditorAfterClose: false
    signal layoutRequested(string panel)
    objectName: "dockLayoutMenu"

    FluxDockOptions { id: dockOptions }
    onClosed: {
        if (openEditorAfterClose) {
            openEditorAfterClose = false;
            layoutRequested(panel);
        }
    }

    Instantiator {
        model: dockOptions.forPanel(dockMenu.panel, Boolean(dockMenu.modelVm && dockMenu.modelVm.diffOpen))
        delegate: FluxMenuItem {
            required property var modelData
            objectName: "dockMove_" + dockMenu.panel + "_" + modelData.id
            iconName: modelData.icon
            text: modelData.label
            enabled: dockOptions.available(dockMenu.modelVm, dockMenu.panel, modelData.id)
            selected: Boolean(dockMenu.modelVm && dockOptions.current(dockMenu.modelVm, dockMenu.panel) === modelData.id)
            onTriggered: dockOptions.place(dockMenu.modelVm, dockMenu.panel, modelData.id)
        }
        onObjectAdded: (index, item) => dockMenu.insertItem(index, item)
        onObjectRemoved: (index, item) => dockMenu.removeItem(item)
    }

    FluxMenuSeparator {}

    FluxMenuItem {
        text: qsTr("Customize layout…")
        iconName: "grid"
        onTriggered: {
            if (!dockMenu.visible) dockMenu.layoutRequested(dockMenu.panel);
            else {
                dockMenu.openEditorAfterClose = true;
                dockMenu.close();
            }
        }
    }
}
