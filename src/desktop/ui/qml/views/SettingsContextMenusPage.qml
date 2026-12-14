import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import GitFlux.Native
import "../themes"

ColumnLayout {
    id: page
    objectName: "settingsContextMenusPage"
    spacing: 10

    property string requestedContext: "commit"
    property string contextId: "commit"
    property var rows: []
    property string message: ""
    property bool dirty: false
    readonly property var flatRows: flatten(rows)
    readonly property var example: {
        const language = Qt.uiLanguage;
        return ContextActions.normalize(contextId, rows, false);
    }
    readonly property var contexts: [
        { id: "commit", title: qsTr("Commit") },
        { id: "branch", title: qsTr("Branches and tags") },
        { id: "wip", title: qsTr("Working tree") },
        { id: "stash", title: qsTr("Stash") },
        { id: "file", title: qsTr("Files") },
        { id: "repository", title: qsTr("Repositories") }
    ]
    readonly property var actionChoices: {
        const language = Qt.uiLanguage;
        const used = flatRows.map(function (entry) { return entry.row.id; });
        return ContextActions.actions(contextId).filter(function(a) { return !used.includes(a.id); });
    }
    readonly property var groupChoices: {
        const result = [{index: -1, title: qsTr("Main menu")}];
        for (let i = 0; i < rows.length; i++) {
            if (rows[i].kind === "submenu") result.push({index: i, title: labelFor(rows[i])});
        }
        return result;
    }

    Component.onCompleted: openContext()
    onRequestedContextChanged: if (menuPicker) openContext()
    onContextIdChanged: reload()

    function openContext() {
        const index = contexts.findIndex(function(c) { return c.id === requestedContext; });
        if (index >= 0) menuPicker.currentIndex = index;
        contextId = index >= 0 ? requestedContext : "commit";
        reload();
    }

    function reload() {
        rows = ContextActions.editorLayout(contextId);
        dirty = false;
    }

    function labelFor(row) {
        const language = Qt.uiLanguage;
        if (row.kind === "separator") return qsTr("Separator");
        if (row.kind === "submenu") return row.title || qsTr("Reset current branch to this commit");
        return ContextActions.action(row.id).title || row.id;
    }

    function flatten(groups) {
        const result = [];
        for (let i = 0; i < groups.length; i++) {
            const row = groups[i];
            result.push({row: row, group: -1, index: i});
            if (row.kind === "submenu") {
                for (let j = 0; j < row.children.length; j++)
                    result.push({row: row.children[j], group: i, index: j});
            }
        }
        return result;
    }

    function mutate(edit) {
        const copy = JSON.parse(JSON.stringify(rows));
        edit(copy);
        rows = copy;
        dirty = true;
        message = "";
    }

    function siblings(copy, group) { return group < 0 ? copy : copy[group].children; }

    function move(entry, offset) {
        mutate(function(copy) {
            const items = siblings(copy, entry.group);
            const to = entry.index + offset;
            if (to < 0 || to >= items.length) return;
            const item = items.splice(entry.index, 1)[0];
            items.splice(to, 0, item);
        });
    }

    function moveToGroup(entry, destination) {
        if (entry.group === destination) return;
        mutate(function(copy) {
            const item = siblings(copy, entry.group)[entry.index];
            // Save the destination array before removing an earlier root row.
            const to = siblings(copy, destination);
            siblings(copy, entry.group).splice(entry.index, 1);
            to.push(item);
        });
    }

    function save() {
        if (!dirty) return true;
        if (!ContextActions.saveLayout(contextId, rows)) {
            message = qsTr("Could not save this menu.");
            return false;
        }
        reload();
        return true;
    }

    Text {
        Layout.fillWidth: true
        text: qsTr("Context menus")
        font.pixelSize: 17
        font.bold: true
        color: Theme.textPrimary
    }

    RowLayout {
        Layout.fillWidth: true
        ComboBox {
            id: menuPicker
            objectName: "contextMenuPicker"
            Layout.fillWidth: true
            model: page.contexts
            textRole: "title"
            onActivated: function(index) {
                if (page.save()) page.contextId = page.contexts[index].id;
                else currentIndex = page.contexts.findIndex(function(c) { return c.id === page.contextId; });
            }
        }
        FluxActionButton {
            objectName: "saveContextMenu"
            text: qsTr("Save menu")
            enabled: page.dirty
            variant: "primary"
            onClicked: if (page.save()) page.message = qsTr("Menu saved.")
        }
        FluxActionButton {
            text: qsTr("Reset menu")
            onClicked: {
                if (ContextActions.resetLayout(page.contextId)) {
                    page.reload();
                    page.message = qsTr("Menu reset.");
                } else page.message = qsTr("Could not save this menu.");
            }
        }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 235
        color: Theme.inputBg
        border.color: Theme.borderSubtle
        radius: 8

        ListView {
            id: editor
            objectName: "contextMenuEditor"
            anchors.fill: parent
            anchors.margins: 6
            clip: true
            spacing: 4
            model: page.flatRows
            ScrollBar.vertical: FluxScrollBar {}

            delegate: RowLayout {
                id: editorRow
                required property var modelData
                readonly property var entry: modelData
                readonly property var row: entry.row
                readonly property bool inGroup: entry.group >= 0
                readonly property int siblingsCount: inGroup ? page.rows[entry.group].children.length : page.rows.length
                width: editor.width - 12
                height: 33
                spacing: 4

                Item { Layout.preferredWidth: editorRow.inGroup ? 15 : 0 }
                CheckBox {
                    visible: editorRow.row.kind === "action"
                    checked: !editorRow.row.hidden
                    Accessible.name: page.labelFor(editorRow.row)
                    onToggled: page.mutate(function(copy) {
                        page.siblings(copy, editorRow.entry.group)[editorRow.entry.index].hidden = !checked;
                    })
                }
                Text {
                    visible: editorRow.row.kind !== "submenu"
                    Layout.fillWidth: true
                    text: page.labelFor(editorRow.row)
                    textFormat: Text.PlainText
                    color: editorRow.row.hidden ? Theme.textMuted : Theme.textPrimary
                    elide: Text.ElideRight
                    font.pixelSize: 12
                }
                FluxTextField {
                    visible: editorRow.row.kind === "submenu"
                    Layout.fillWidth: true
                    text: editorRow.row.title || ""
                    placeholderText: page.labelFor(editorRow.row)
                    maximumLength: 64
                    Accessible.name: qsTr("Submenu name")
                    onEditingFinished: {
                        const name = text.trim();
                        if (!name || name === editorRow.row.title) return;
                        page.mutate(function(copy) { copy[editorRow.entry.index].title = name; });
                    }
                }
                ComboBox {
                    visible: editorRow.row.kind !== "submenu" && page.groupChoices.length > 1
                    Layout.preferredWidth: 105
                    model: page.groupChoices
                    textRole: "title"
                    currentIndex: page.groupChoices.findIndex(function(group) { return group.index === editorRow.entry.group; })
                    Accessible.name: qsTr("Move to menu")
                    onActivated: function(index) { page.moveToGroup(editorRow.entry, page.groupChoices[index].index); }
                }
                FluxIconButton {
                    Layout.preferredWidth: 25
                    Layout.preferredHeight: 25
                    iconName: "arrow-up"
                    tooltipText: qsTr("Move up")
                    Accessible.name: tooltipText
                    enabled: editorRow.entry.index > 0
                    onClicked: page.move(editorRow.entry, -1)
                }
                FluxIconButton {
                    Layout.preferredWidth: 25
                    Layout.preferredHeight: 25
                    iconName: "arrow-down"
                    tooltipText: qsTr("Move down")
                    Accessible.name: tooltipText
                    enabled: editorRow.entry.index < editorRow.siblingsCount - 1
                    onClicked: page.move(editorRow.entry, 1)
                }
                FluxIconButton {
                    Layout.preferredWidth: 25
                    Layout.preferredHeight: 25
                    iconName: "close"
                    tooltipText: qsTr("Remove menu item")
                    Accessible.name: tooltipText
                    onClicked: page.mutate(function(copy) {
                        page.siblings(copy, editorRow.entry.group).splice(editorRow.entry.index, 1);
                    })
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        ComboBox {
            id: availableActions
            Layout.fillWidth: true
            model: page.actionChoices
            textRole: "title"
            Accessible.name: qsTr("Available actions")
            displayText: count ? currentText : qsTr("All actions are in the menu")
        }
        FluxActionButton {
            text: qsTr("Add action")
            enabled: availableActions.currentIndex >= 0
            onClicked: {
                const id = page.actionChoices[availableActions.currentIndex].id;
                page.mutate(function(copy) { copy.push({kind: "action", id: id}); });
            }
        }
        FluxActionButton {
            text: qsTr("Add separator")
            onClicked: page.mutate(function(copy) { copy.push({kind: "separator"}); })
        }
        FluxActionButton {
            text: qsTr("Add submenu")
            onClicked: page.mutate(function(copy) {
                copy.push({kind: "submenu", title: qsTr("New submenu"), children: []});
            })
        }
    }

    Text {
        text: qsTr("Preview")
        color: Theme.textPrimary
        font.bold: true
        font.pixelSize: 14
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 3
        Repeater {
            model: page.flatten(page.example)
            delegate: RowLayout {
                id: previewRow
                required property var modelData
                readonly property bool submenu: modelData.row.kind === "submenu"
                Layout.fillWidth: true
                Layout.leftMargin: modelData.group >= 0 ? 20 : 2
                Rectangle {
                    visible: modelData.row.kind === "separator"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: Theme.borderSubtle
                }
                FluxIcon {
                    visible: modelData.row.kind !== "separator"
                    name: previewRow.submenu ? "chevron-right" : (ContextActions.action(modelData.row.id).icon || "")
                    size: 12
                }
                Text {
                    Layout.fillWidth: true
                    visible: modelData.row.kind !== "separator"
                    text: page.labelFor(modelData.row)
                    textFormat: Text.PlainText
                    color: Theme.textSecondary
                    font.pixelSize: 12
                }
            }
        }
        Text {
            visible: !page.example.length
            text: qsTr("No actions visible")
            color: Theme.textMuted
        }
    }

    Flow {
        Layout.fillWidth: true
        spacing: 8
        FluxActionButton { text: qsTr("Import menus…"); onClicked: importDialog.open() }
        FluxActionButton { text: qsTr("Export menus…"); onClicked: if (page.save()) exportDialog.open() }
        FluxActionButton { text: qsTr("Reset all menus"); onClicked: resetAllDialog.open() }
    }

    Text {
        Layout.fillWidth: true
        visible: text.length > 0
        text: page.message
        wrapMode: Text.Wrap
        color: Theme.textSecondary
    }

    FileDialog {
        id: importDialog
        title: qsTr("Import menu configuration")
        nameFilters: [qsTr("JSON files (*.json)")]
        onAccepted: {
            if (ContextActions.importFile(selectedFile)) {
                page.reload();
                page.message = qsTr("Menus imported.");
            } else page.message = qsTr("Could not import this menu configuration.");
        }
    }
    FileDialog {
        id: exportDialog
        title: qsTr("Export menu configuration")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "json"
        nameFilters: [qsTr("JSON files (*.json)")]
        onAccepted: page.message = ContextActions.exportFile(selectedFile)
            ? qsTr("Menus exported.") : qsTr("Could not export the menu configuration.")
    }
    FluxConfirmDialog {
        id: resetAllDialog
        headerText: qsTr("Reset all menus")
        messageText: qsTr("Restore the default order and visibility in every context menu?")
        onConfirmed: {
            if (ContextActions.resetAll()) {
                page.reload();
                page.message = qsTr("All menus reset.");
            } else page.message = qsTr("Could not save this menu.");
        }
    }
}
