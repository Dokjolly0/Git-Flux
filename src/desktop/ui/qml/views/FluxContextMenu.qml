import QtQuick
import GitFlux.Native

FluxMenu {
    id: root
    required property string contextId
    required property string currentTarget
    property string capturedTarget: ""
    property var definitions: ({})
    property var rendered: []
    property string confirming: ""
    property bool editAfterClose: false
    readonly property bool acceptsTarget: !visible && !confirmation.visible && confirming === ""

    onClosed: {
        if (editAfterClose) {
            editAfterClose = false;
            ContextActions.requestEditor(contextId);
        }
    }

    onCurrentTargetChanged: {
        if (capturedTarget !== currentTarget) {
            close();
            confirmation.close();
            confirming = "";
        }
    }

    function allowed(id) {
        const entry = definitions[id];
        return ContextActions.canDispatch(contextId, id, capturedTarget, currentTarget,
            Boolean(entry && (!entry.available || entry.available())));
    }

    function invoke(id, confirmed) {
        if (!allowed(id)) return;
        const entry = definitions[id];
        const action = ContextActions.action(id);
        if (!confirmed && action.confirm) {
            confirming = id;
            confirmation.headerText = entry.label ? entry.label() : action.title;
            confirmation.open();
        } else entry.run();
    }

    function usableRows(rows) {
        const result = [];
        for (const row of rows) {
            if (row.kind === "separator") {
                if (result.length && result[result.length - 1].kind !== "separator") result.push(row);
            } else if (row.kind === "action") {
                if (allowed(row.id)) result.push(row);
            } else if (row.kind === "submenu") {
                const children = usableRows(row.children);
                if (children.length) result.push({kind: "submenu", title: row.title, children: children});
            }
        }
        if (result.length && result[result.length - 1].kind === "separator") result.pop();
        return result;
    }

    function populate(menu, rows, track) {
        for (const row of rows) {
            if (row.kind === "submenu") {
                const sub = submenuComponent.createObject(menu, {title: row.title});
                populate(sub, row.children, false);
                menu.addMenu(sub);
                if (track) rendered.push({ submenu: sub });
            } else {
                const component = row.kind === "separator" ? separatorComponent : actionComponent;
                const properties = row.kind === "separator" ? {} : { actionId: row.id };
                const item = component.createObject(menu.contentItem, properties);
                menu.addItem(item);
                if (track) rendered.push({ item: item });
            }
        }
    }

    function openForTarget(x, y) {
        if (!currentTarget || visible || confirmation.visible) return;
        capturedTarget = currentTarget;
        for (const obj of rendered) {
            if (obj.submenu) removeMenu(obj.submenu);
            else removeItem(obj.item);
        }
        rendered = [];
        const rows = usableRows(ContextActions.layout(contextId));
        populate(root, rows, true);
        if (rows.length) populate(root, [{kind: "separator"}], true);
        const edit = customizeComponent.createObject(root.contentItem);
        addItem(edit);
        rendered.push({item: edit});
        if (x === undefined) popup();
        else popup(x, y);
    }

    Connections {
        target: ContextActions
        function onLayoutsChanged() { root.close(); }
    }

    Component {
        id: customizeComponent
        FluxMenuItem {
            objectName: "customizeContextMenu"
            text: qsTr("Customize this menu…")
            iconName: "settings"
            onTriggered: {
                if (!root.visible) ContextActions.requestEditor(root.contextId);
                else {
                    root.editAfterClose = true;
                    root.close();
                }
            }
        }
    }

    Component { id: submenuComponent; FluxMenu {} }
    Component { id: separatorComponent; FluxMenuSeparator {} }
    Component {
        id: actionComponent
        FluxMenuItem {
            required property string actionId
            readonly property var actionInfo: ContextActions.action(actionId)
            readonly property var implementation: root.definitions[actionId]
            objectName: "contextAction_" + actionId
            text: implementation.label ? implementation.label() : actionInfo.title
            iconName: actionInfo.icon
            destructive: Boolean(actionInfo.confirm || implementation.destructive)
            font.pixelSize: 11
            onTriggered: root.invoke(actionId, false)
        }
    }
    FluxConfirmDialog {
        id: confirmation
        objectName: "contextActionConfirmation"
        messageText: qsTr("Apply this change to the selected target?")
        onCancelled: root.confirming = ""
        onConfirmed: {
            const id = root.confirming;
            root.confirming = "";
            root.invoke(id, true);
        }
    }
}
