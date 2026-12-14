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
    property string compactView: "items"
    readonly property bool compact: width < 610
    readonly property var flatRows: flatten(rows)
    readonly property var example: {
        const language = Qt.uiLanguage;
        return ContextActions.normalize(contextId, rows, false);
    }
    readonly property var contexts: [
        { id: "commit", icon: "commit", title: qsTr("Commit") },
        { id: "branch", icon: "branch", title: qsTr("Branches and tags") },
        { id: "wip", icon: "list", title: qsTr("Working tree") },
        { id: "stash", icon: "stash", title: qsTr("Stash") },
        { id: "file", icon: "file-code", title: qsTr("Files") },
        { id: "repository", icon: "repository", title: qsTr("Repositories") },
        { id: "toolbar", icon: "grid", title: qsTr("Repository toolbar") }
    ]
    readonly property bool toolbarContext: contextId === "toolbar"
    // The current workspace may keep its own toolbar (Layout presets): this editor changes the shared one.
    readonly property var layoutCoordinator: (typeof workspaceSessionVm !== "undefined" && workspaceSessionVm)
        ? workspaceSessionVm.layoutCoordinator : null
    readonly property var toolbarGroups: {
        if (!toolbarContext) return {center: [], end: []};
        const spacer = example.findIndex(function(row) { return row.kind === "spacer"; });
        return {center: spacer < 0 ? example : example.slice(0, spacer), end: spacer < 0 ? [] : example.slice(spacer + 1)};
    }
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
        contextId = contexts.some(function(c) { return c.id === requestedContext; }) ? requestedContext : "commit";
        reload();
    }

    function reload() {
        rows = ContextActions.editorLayout(contextId);
        dirty = false;
    }

    function labelFor(row) {
        const language = Qt.uiLanguage;
        if (row.kind === "separator") return qsTr("Separator");
        if (row.kind === "spacer") return qsTr("Right side starts here");
        if (row.kind === "submenu") return row.title || qsTr("Reset current branch to this commit");
        return ContextActions.action(row.id).title || row.id;
    }

    function iconFor(row) {
        if (row.kind === "separator") return "remove";
        if (row.kind === "spacer") return "chevron-right";
        if (row.kind === "submenu") return "folder";
        return ContextActions.action(row.id).icon || "";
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

    function reorderByKey(entry, offset) {
        const to = entry.index + offset;
        if (to < 0 || to >= siblings(rows, entry.group).length) return;
        move(entry, offset);
        const moved = flatRows.findIndex(function(position) {
            return position.group === entry.group && position.index === to;
        });
        editor.positionViewAtIndex(moved, ListView.Contain);
        Qt.callLater(function() {
            const row = editor.itemAtIndex(moved);
            if (row) row.reorderControl.forceActiveFocus();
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

    component Heading: Text {
        Layout.fillWidth: true
        color: Theme.textPrimary
        font.pixelSize: Theme.fontSection
        font.bold: true
    }

    component HelpText: Text {
        Layout.fillWidth: true
        color: Theme.textSecondary
        font.pixelSize: Theme.fontCaption
        wrapMode: Text.Wrap
    }

    component RowButton: FluxIconButton {
        Layout.preferredWidth: 27
        Layout.preferredHeight: 27
        borderColor: visualFocus ? Theme.borderFocus : "transparent"
        Accessible.name: tooltipText
    }

    property int dragTarget: -1
    property int dragSource: -1
    property var editedEntry: null
    property string editingSubmenu: ""
    property bool renameSubmenu: false
    readonly property var pickedContext: contexts.find(function(entry) { return entry.id === page.contextId; }) || contexts[0]

    function addRow(row) {
        mutate(function(copy) { copy.push(row); });
        Qt.callLater(function() { editor.positionViewAtEnd(); });
    }

    function submenuTitle(title) {
        if (renameSubmenu && editedEntry) {
            mutate(function(copy) { copy[editedEntry.index].title = title; });
        } else {
            addRow({kind: "submenu", title: title, children: []});
        }
    }

    RowLayout {
        Layout.fillWidth: true

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            Heading { text: page.toolbarContext ? qsTr("Repository toolbar") : qsTr("Context menus") }
            HelpText {
                text: page.toolbarContext ? qsTr("Choose the buttons above the repository history and their order.")
                                          : qsTr("Choose what appears when you right-click in GitFlux.")
            }
        }

        FluxActionButton {
            id: menuPicker
            objectName: "contextMenuPicker"
            Layout.preferredHeight: 32
            text: page.pickedContext.title
            iconName: "chevron-down"
            Accessible.name: qsTr("Menu to customize")
            onClicked: contextMenu.toggle()

            FluxMenu {
                id: contextMenu
                y: menuPicker.height + 5
                Instantiator {
                    model: page.contexts
                    delegate: FluxMenuItem {
                        required property var modelData
                        text: modelData.title
                        iconName: modelData.icon
                        selected: modelData.id === page.contextId
                        onTriggered: if (page.save()) page.contextId = modelData.id
                    }
                    onObjectAdded: (index, item) => contextMenu.insertItem(index, item)
                    onObjectRemoved: (index, item) => contextMenu.removeItem(item)
                }
            }
        }
        FluxActionButton {
            id: manageButton
            text: qsTr("Manage")
            iconName: "settings"
            Layout.preferredHeight: 32
            tooltipText: qsTr("Import, export, or reset menus")
            onClicked: manageMenu.toggle()

            FluxMenu {
                id: manageMenu
                y: manageButton.height + 5
                FluxMenuItem {
                    text: qsTr("Import menus…")
                    iconName: "download"
                    onTriggered: importDialog.open()
                }
                FluxMenuItem {
                    text: qsTr("Export menus…")
                    iconName: "upload"
                    onTriggered: if (page.save()) exportDialog.open()
                }
                FluxMenuSeparator {}
                FluxMenuItem {
                    text: qsTr("Reset menu")
                    iconName: "restore"
                    onTriggered: {
                        if (ContextActions.resetLayout(page.contextId)) {
                            page.reload();
                            page.message = qsTr("Menu reset.");
                        } else page.message = qsTr("Could not save this menu.");
                    }
                }
                FluxMenuItem {
                    text: qsTr("Reset all menus")
                    iconName: "restore"
                    onTriggered: resetAllDialog.open()
                }
            }
        }
    }

    RowLayout {
        objectName: "toolbarOverrideNotice"
        visible: page.toolbarContext && Boolean(page.layoutCoordinator && page.layoutCoordinator.toolbarOverridden)
        Layout.fillWidth: true
        spacing: 8
        HelpText {
            color: Theme.warningText
            text: page.layoutCoordinator
                ? qsTr("The workspace %1 uses its own toolbar. Changes here apply to the shared toolbar.").arg(page.layoutCoordinator.targetName)
                : ""
        }
        FluxActionButton {
            objectName: "toolbarUseShared"
            text: qsTr("Use the shared toolbar in this workspace")
            Layout.preferredHeight: 30
            onClicked: page.layoutCoordinator.resetSection("toolbar")
        }
    }

    FluxSegmentedControl {
        visible: page.compact
        options: [{value: "items", label: qsTr("Menu items")}, {value: "preview", label: qsTr("Preview")}]
        currentValue: page.compactView
        onActivated: function(value) { page.compactView = value; }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 14

        Rectangle {
            objectName: "contextEditPane"
            visible: !page.compact || page.compactView === "items"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: page.compact ? 0 : 300
            radius: Theme.radiusMd
            color: Theme.card
            border.color: Theme.borderSubtle

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 7

                RowLayout {
                    Layout.fillWidth: true
                    Heading { visible: !page.compact; text: qsTr("Menu items") }
                    Item { visible: page.compact; Layout.fillWidth: true }
                    FluxActionButton {
                        id: addButton
                        objectName: "contextAddItem"
                        Layout.preferredHeight: 29
                        text: qsTr("Add item")
                        iconName: "add"
                        onClicked: addMenu.toggle()

                        FluxMenu {
                            id: addMenu
                            y: addButton.height + 5
                            FluxMenu {
                                id: addActionMenu
                                title: qsTr("Action")
                                enabled: page.actionChoices.length > 0
                                Instantiator {
                                    model: page.actionChoices
                                    delegate: FluxMenuItem {
                                        required property var modelData
                                        text: modelData.title
                                        iconName: modelData.icon
                                        onTriggered: page.addRow({kind: "action", id: modelData.id})
                                    }
                                    onObjectAdded: (index, item) => addActionMenu.insertItem(index, item)
                                    onObjectRemoved: (index, item) => addActionMenu.removeItem(item)
                                }
                            }
                            FluxMenuItem {
                                text: qsTr("Separator")
                                iconName: "remove"
                                onTriggered: page.addRow({kind: "separator"})
                            }
                            FluxMenuItem {
                                visible: !page.toolbarContext
                                height: visible ? implicitHeight : 0
                                text: qsTr("Submenu…")
                                iconName: "folder"
                                onTriggered: {
                                    page.renameSubmenu = false;
                                    page.editingSubmenu = "";
                                    Qt.callLater(function() { submenuDialog.open(); });
                                }
                            }
                        }
                    }
                }

                HelpText {
                    text: page.toolbarContext
                        ? qsTr("Drag to reorder. Buttons after “Right side starts here” appear on the right.")
                        : qsTr("Drag to reorder. Use the eye to show or hide an action.")
                }

                ListView {
                    id: editor
                    objectName: "contextMenuEditor"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 3
                    model: page.flatRows
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: FluxScrollBar {}

                    Text {
                        visible: !editor.count
                        anchors.centerIn: parent
                        text: qsTr("Add an item to start.")
                        color: Theme.textMuted
                        font.pixelSize: Theme.fontBody
                    }

                    delegate: Rectangle {
                        id: rowCard
                        required property int index
                        required property var modelData
                        readonly property alias reorderControl: grip
                        readonly property var entry: modelData
                        readonly property var row: entry.row
                        readonly property bool inGroup: entry.group >= 0
                        readonly property bool action: row.kind === "action"
                        readonly property bool submenu: row.kind === "submenu"
                        readonly property bool movable: inGroup ? page.rows[entry.group].children.length > 1 : page.rows.length > 1
                        width: editor.width - 9
                        height: 37
                        radius: Theme.radiusSm
                        color: page.dragSource === index ? Theme.infoBg
                            : rowHover.hovered || grip.activeFocus || rowAction.activeFocus ? Theme.cardHover : Theme.surfaceElevated
                        border.color: page.dragTarget === index ? Theme.borderFocus : Theme.borderSubtle

                        HoverHandler { id: rowHover }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: rowCard.inGroup ? 20 : 5
                            anchors.rightMargin: 5
                            spacing: 5

                            RowButton {
                                id: grip
                                objectName: rowCard.action ? "contextGrip_" + rowCard.row.id : ""
                                iconName: "grip"
                                tooltipText: qsTr("Drag or use arrow keys to reorder")
                                enabled: rowCard.movable

                                Keys.onUpPressed: page.reorderByKey(rowCard.entry, -1)
                                Keys.onDownPressed: page.reorderByKey(rowCard.entry, 1)

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                                    preventStealing: true
                                    property real startY: 0

                                    onPressed: function(mouse) {
                                        startY = mapToItem(editor, mouse.x, mouse.y).y;
                                    }
                                    onPositionChanged: function(mouse) {
                                        if (!pressed) return;
                                        const point = mapToItem(editor, mouse.x, mouse.y);
                                        if (page.dragSource < 0 && Math.abs(point.y - startY) < Qt.styleHints.startDragDistance)
                                            return;
                                        page.dragSource = rowCard.index;
                                        const hit = editor.indexAt(point.x, point.y + editor.contentY);
                                        const target = page.flatRows[hit];
                                        page.dragTarget = target && target.group === rowCard.entry.group ? hit : -1;
                                    }
                                    onReleased: {
                                        const target = page.flatRows[page.dragTarget];
                                        page.dragSource = -1;
                                        page.dragTarget = -1;
                                        if (target && target.index !== rowCard.entry.index)
                                            page.move(rowCard.entry, target.index - rowCard.entry.index);
                                    }
                                    onCanceled: {
                                        page.dragSource = -1;
                                        page.dragTarget = -1;
                                    }
                                }
                            }

                            FluxIcon {
                                name: page.iconFor(rowCard.row)
                                size: 14
                                color: rowCard.row.hidden ? Theme.textPlaceholder : Theme.textSecondary
                            }

                            Text {
                                Layout.fillWidth: true
                                text: page.labelFor(rowCard.row)
                                textFormat: Text.PlainText
                                color: rowCard.row.hidden ? Theme.textMuted : Theme.textPrimary
                                font.bold: rowCard.submenu
                                font.pixelSize: Theme.fontBody
                                elide: Text.ElideRight
                            }

                            RowButton {
                                objectName: rowCard.action ? "contextVisibility_" + rowCard.row.id : ""
                                visible: rowCard.action
                                iconName: rowCard.row.hidden ? "eye-off" : "eye"
                                tooltipText: rowCard.row.hidden ? qsTr("Show %1").arg(page.labelFor(rowCard.row))
                                    : qsTr("Hide %1").arg(page.labelFor(rowCard.row))
                                onClicked: page.mutate(function(copy) {
                                    page.siblings(copy, rowCard.entry.group)[rowCard.entry.index].hidden = !rowCard.row.hidden;
                                })
                            }
                            RowButton {
                                id: rowAction
                                iconName: "chevron-down"
                                tooltipText: qsTr("Options for %1").arg(page.labelFor(rowCard.row))
                                onClicked: {
                                    page.editedEntry = rowCard.entry;
                                    const pos = mapToItem(page, 0, height + 4);
                                    itemMenu.popup(pos.x, pos.y);
                                }
                            }
                        }
                    }
                }
            }
        }

        Rectangle {
            objectName: "contextPreviewPane"
            visible: !page.compact || page.compactView === "preview"
            Layout.preferredWidth: 236
            Layout.fillWidth: page.compact
            Layout.fillHeight: true
            radius: Theme.radiusMd
            color: Theme.card
            border.color: Theme.borderSubtle

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 7

                Heading { visible: !page.compact; text: qsTr("Preview") }
                HelpText {
                    text: page.toolbarContext ? qsTr("Stash, Pop and Plugins appear only when they are available.")
                                              : qsTr("Some actions appear only when they apply to the selection.")
                }

                // Toolbar: the two groups, in order, as they appear above the history.
                Repeater {
                    model: page.toolbarContext ? [{title: qsTr("Centered"), rows: page.toolbarGroups.center},
                                                  {title: qsTr("Right side"), rows: page.toolbarGroups.end}] : []
                    delegate: ColumnLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 4
                        Text {
                            text: modelData.title
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontCaption
                            font.bold: true
                        }
                        Flow {
                            objectName: "toolbarPreviewGroup"
                            Layout.fillWidth: true
                            spacing: 5
                            Repeater {
                                model: modelData.rows
                                delegate: Rectangle {
                                    required property var modelData
                                    readonly property bool separator: modelData.kind === "separator"
                                    width: separator ? 1 : chip.implicitWidth + 14
                                    height: 25
                                    radius: separator ? 0 : 8
                                    color: separator ? Theme.borderSubtle : Theme.surfaceElevated
                                    border.color: separator ? "transparent" : Theme.border
                                    RowLayout {
                                        id: chip
                                        visible: !parent.separator
                                        anchors.centerIn: parent
                                        spacing: 4
                                        FluxIcon { name: page.iconFor(parent.parent.modelData); size: 12; color: Theme.textSecondary }
                                        Text {
                                            text: page.labelFor(parent.parent.modelData)
                                            color: Theme.textPrimary
                                            font.pixelSize: 11
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                Item { visible: page.toolbarContext; Layout.fillHeight: true }

                Rectangle {
                    visible: !page.toolbarContext
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: Theme.radiusMd
                    color: Theme.surface
                    border.color: Theme.borderHighlight

                    ListView {
                        id: preview
                        anchors.fill: parent
                        anchors.margins: 5
                        clip: true
                        model: page.flatten(page.example)
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: FluxScrollBar {}

                        Text {
                            visible: !preview.count
                            anchors.centerIn: parent
                            text: qsTr("No actions visible")
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontCaption
                        }

                        delegate: Item {
                            id: previewRow
                            required property var modelData
                            readonly property var row: modelData.row
                            readonly property bool separator: row.kind === "separator"
                            readonly property bool submenu: row.kind === "submenu"
                            width: preview.width - 7
                            height: separator ? 9 : 27

                            Rectangle {
                                visible: previewRow.separator
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.margins: 7
                                height: 1
                                color: Theme.borderSubtle
                            }
                            RowLayout {
                                visible: !previewRow.separator
                                anchors.fill: parent
                                anchors.leftMargin: previewRow.modelData.group >= 0 ? 21 : 8
                                anchors.rightMargin: 5
                                spacing: 6
                                FluxIcon {
                                    name: page.iconFor(previewRow.row)
                                    size: 13
                                    color: Theme.textSecondary
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: page.labelFor(previewRow.row)
                                    textFormat: Text.PlainText
                                    color: Theme.textPrimary
                                    elide: Text.ElideRight
                                    font.pixelSize: 12
                                }
                                FluxIcon {
                                    visible: previewRow.submenu
                                    name: "chevron-right"
                                    size: 12
                                    color: Theme.textMuted
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true

        HelpText { text: page.message || (page.dirty ? qsTr("Unsaved changes") : "") }

        FluxActionButton {
            text: qsTr("Discard changes")
            visible: page.dirty
            Layout.preferredHeight: 32
            onClicked: page.reload()
        }
        FluxActionButton {
            objectName: "saveContextMenu"
            text: qsTr("Save menu")
            iconName: "check"
            enabled: page.dirty
            variant: "primary"
            Layout.preferredHeight: 32
            onClicked: if (page.save()) page.message = qsTr("Menu saved.")
        }
    }

    FluxMenu {
        id: itemMenu
        readonly property var entry: page.editedEntry
        FluxMenuItem {
            text: qsTr("Move up")
            iconName: "arrow-up"
            enabled: itemMenu.entry && itemMenu.entry.index > 0
            onTriggered: page.move(itemMenu.entry, -1)
        }
        FluxMenuItem {
            text: qsTr("Move down")
            iconName: "arrow-down"
            enabled: itemMenu.entry && itemMenu.entry.index + 1 < page.siblings(page.rows, itemMenu.entry.group).length
            onTriggered: page.move(itemMenu.entry, 1)
        }
        FluxMenu {
            id: moveToMenu
            title: qsTr("Move to menu")
            enabled: itemMenu.entry && itemMenu.entry.row.kind !== "submenu" && page.groupChoices.length > 1
            Instantiator {
                model: page.groupChoices
                delegate: FluxMenuItem {
                    required property var modelData
                    text: modelData.title
                    enabled: itemMenu.entry && modelData.index !== itemMenu.entry.group
                    onTriggered: page.moveToGroup(itemMenu.entry, modelData.index)
                }
                onObjectAdded: (index, item) => moveToMenu.insertItem(index, item)
                onObjectRemoved: (index, item) => moveToMenu.removeItem(item)
            }
        }
        FluxMenuItem {
            text: qsTr("Rename submenu…")
            iconName: "edit"
            visible: itemMenu.entry && itemMenu.entry.row.kind === "submenu"
            onTriggered: {
                page.renameSubmenu = true;
                page.editingSubmenu = page.labelFor(itemMenu.entry.row);
                Qt.callLater(function() { submenuDialog.open(); });
            }
        }
        FluxMenuSeparator {}
        FluxMenuItem {
            text: qsTr("Remove menu item")
            iconName: "close"
            // The toolbar always keeps the point where the right side starts.
            enabled: Boolean(itemMenu.entry) && itemMenu.entry.row.kind !== "spacer"
            onTriggered: page.mutate(function(copy) {
                page.siblings(copy, itemMenu.entry.group).splice(itemMenu.entry.index, 1);
            })
        }
    }

    Dialog {
        id: submenuDialog
        modal: true
        anchors.centerIn: Overlay.overlay
        width: 415
        padding: 14
        background: FluxModalBackground {}
        onOpened: {
            submenuName.text = page.editingSubmenu;
            submenuName.forceActiveFocus();
            submenuName.selectAll();
        }
        header: FluxModalHeader {
            titleText: page.renameSubmenu ? qsTr("Rename submenu…") : qsTr("Submenu…")
            iconName: "folder"
            onCloseRequested: submenuDialog.close()
        }
        contentItem: FluxTextField {
            id: submenuName
            placeholderText: qsTr("Submenu name")
            maximumLength: 64
            onAccepted: if (submenuSave.enabled) submenuSave.clicked()
        }
        footer: FluxModalFooter {
            Item { Layout.fillWidth: true }
            FluxActionButton {
                text: qsTr("Cancel")
                Layout.preferredHeight: 32
                onClicked: submenuDialog.close()
            }
            FluxActionButton {
                id: submenuSave
                text: page.renameSubmenu ? qsTr("Save") : qsTr("Add submenu")
                variant: "primary"
                Layout.preferredHeight: 32
                enabled: submenuName.text.trim().length > 0
                onClicked: {
                    page.submenuTitle(submenuName.text.trim());
                    submenuDialog.close();
                }
            }
        }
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
