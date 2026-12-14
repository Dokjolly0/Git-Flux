import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Dialog {
    id: dialog

    required property var modelVm
    // LayoutCoordinator: presets made of sections and the scope they apply to. Null without a session.
    property var coordinator: null
    objectName: "dockPresetsDialog"
    modal: true
    focus: true
    anchors.centerIn: Overlay.overlay
    width: Math.min(780, Overlay.overlay ? Overlay.overlay.width - 44 : 780)
    height: Math.min(578, Overlay.overlay ? Overlay.overlay.height - 44 : 578)
    title: qsTr("Panel layout")
    padding: 16
    background: FluxModalBackground {}
    header: FluxModalHeader {
        iconName: "grid"
        titleText: dialog.title
        onCloseRequested: dialog.close()
    }

    property string page: "panels"
    property string selectedPanel: "diff"
    property string selectedId: ""
    property string hoveredPosition: ""
    property string feedback: ""
    property bool savingPreset: false
    // Sections of the selected preset to apply, and those to capture when saving.
    property var sectionChoice: []
    property var saveSections: ["dock", "diff", "toolbar"]
    readonly property var choices: coordinator ? coordinator.presets : []
    readonly property var selectedPreset: choices.find(function(p) { return p.id === dialog.selectedId; }) || null
    readonly property bool canChange: Boolean(modelVm && !modelVm.locked && !modelVm.diffSidebar)
    readonly property bool readOnly: Boolean(coordinator && coordinator.readOnly)
    // Same plan the coordinator applies: recomputed when the layout, the diff profile or the toolbar change.
    readonly property var plan: {
        if (!dialog.visible || !dialog.showingPresets || !coordinator || dialog.selectedId === "") return null;
        modelVm.frames;
        coordinator.diffProfile;
        coordinator.toolbarItems;
        coordinator.readOnly;
        return coordinator.preview(dialog.selectedId, dialog.requested(dialog.sectionChoice));
    }

    // An empty list means "all sections" for the coordinator: send a value that matches none instead.
    function requested(list) { return list.length ? list : ["none"]; }

    function toggled(list, section, on) {
        const next = list.filter(function(entry) { return entry !== section; });
        if (on) next.push(section);
        return next;
    }

    function sectionLabel(section) {
        switch (section) {
        case "dock": return qsTr("Panels");
        case "diff": return qsTr("Diff");
        case "toolbar": return qsTr("Toolbar");
        default: return section;
        }
    }

    function valueLabel(section, field, value) {
        if (value === undefined || value === null) return "";
        if (typeof value === "boolean") {
            if (field === "inspectorLeft") return value ? qsTr("Left") : qsTr("Right");
            if (field === "inspectorHidden") return value ? qsTr("Hidden") : qsTr("Shown");
            return value ? qsTr("On") : qsTr("Off");
        }
        if (field === "contextLines") return value < 0 ? qsTr("Full file") : String(value);
        if (field === "items") return qsTr("Buttons: %1").arg(value.filter(function(id) { return id.indexOf(".") > 0; }).length);
        switch (value) {
        case "inline": return qsTr("Inline");
        case "split": return qsTr("Split");
        case "hunk": return qsTr("Hunks");
        case "left": return qsTr("Left");
        case "right": return qsTr("Right");
        case "top": return qsTr("Top");
        case "bottom": return qsTr("Bottom");
        case "under": return qsTr("Below the history");
        case "tabs": return qsTr("Tabs");
        case "replace": return qsTr("Replaces history");
        case "default": return field === "staging" ? qsTr("Follows working tree") : qsTr("Hidden");
        case "opposite": return qsTr("Opposite side");
        default: return String(value);
        }
    }

    function fieldLabel(section, field) {
        switch (field) {
        case "inspectorLeft":
        case "inspectorHidden": return qsTr("Details");
        case "terminal": return qsTr("Terminal");
        case "diff": return qsTr("Diff position");
        case "staging": return qsTr("Staging");
        case "operations": return qsTr("Operations");
        case "layout": return qsTr("Panels");
        case "mode": return qsTr("Diff mode");
        case "contextLines": return qsTr("Context lines");
        case "wrapCode": return qsTr("Wrap code");
        case "wrapMarkdown": return qsTr("Wrap Markdown");
        case "markdownPreview": return qsTr("Markdown preview");
        case "svgPreview": return qsTr("SVG preview");
        case "sidebarSide": return qsTr("File history sidebar");
        case "items": return qsTr("Toolbar");
        default: return field;
        }
    }

    function changeText(change) {
        const label = fieldLabel(change.section, change.field);
        const from = valueLabel(change.section, change.field, change.from);
        const to = valueLabel(change.section, change.field, change.to);
        if (change.kind === "pin")
            return to ? qsTr("%1: %2, now fixed in this workspace").arg(label).arg(to)
                      : qsTr("%1: now fixed in this workspace").arg(label);
        if (change.kind === "viewer") {
            if (change.field === "mode") return qsTr("The open diff will return to %1").arg(to);
            return qsTr("The open diff will change. %1: %2 → %3").arg(label).arg(from).arg(to);
        }
        return qsTr("%1: %2 → %3").arg(label).arg(from).arg(to);
    }

    onSelectedPresetChanged: sectionChoice = selectedPreset ? selectedPreset.sections.slice() : []
    readonly property bool showingPresets: page === "presets"
    readonly property string currentPosition: modelVm ? dockOptions.current(modelVm, selectedPanel) : ""
    readonly property var diagram: {
        if (!dialog.visible || !modelVm) return [];
        modelVm.frames;
        return modelVm.layoutDiagram(showingPresets ? selectedId : "",
            showingPresets ? "" : selectedPanel, showingPresets ? "" : hoveredPosition);
    }

    FluxDockOptions { id: dockOptions }

    function openForPanel(panel) {
        page = "panels";
        selectedPanel = !panel || panel === "graph" ? "diff" : panel;
        open();
    }

    onAboutToShow: {
        selectedId = coordinator ? coordinator.defaultPreset : "";
        savingPreset = false;
        feedback = "";
        hoveredPosition = "";
    }

    function labelFor(choice) {
        switch (choice.id) {
        case "classic": return qsTr("Classic");
        case "review": return qsTr("Code Review");
        case "development": return qsTr("Development");
        case "focus": return qsTr("Focus");
        default: return choice.name || choice.id;
        }
    }

    function descriptionFor(preset) {
        switch (preset) {
        case "classic": return qsTr("The original GitFlux layout");
        case "review": return qsTr("History and diff side by side");
        case "development": return qsTr("Full-width terminal and pinned staging");
        case "focus": return qsTr("More room for history and diff");
        default: return dialog.selectedPreset && !dialog.selectedPreset.applicable
            ? qsTr("Not applicable with this version") : qsTr("Saved from your layout");
        }
    }

    function saveNamed() {
        if (!coordinator || !coordinator.savePreset(nameInput.text, requested(saveSections))) {
            feedback = qsTr("Choose an unused name and check that presets can be saved.");
            return;
        }
        const updated = coordinator.presets;
        selectedId = updated[updated.length - 1].id;
        savingPreset = false;
        feedback = qsTr("Preset saved.");
    }

    component ChoiceButton: FluxActionButton {
        id: choiceButton
        required property bool selected
        Layout.fillWidth: true
        Layout.preferredHeight: 33
        horizontalPadding: 8
        baseColor: selected ? Theme.infoBg : "transparent"
        baseBorderColor: selected || visualFocus ? Theme.borderFocus : "transparent"
        textColor: selected ? Theme.infoText : Theme.textSecondary
        fontBold: selected
        Accessible.selected: selected

        contentItem: RowLayout {
            spacing: 7

            FluxIcon {
                name: choiceButton.iconName
                size: 14
                color: choiceButton.enabled ? choiceButton.shownIconColor : Theme.textPlaceholder
            }
            Text {
                Layout.fillWidth: true
                text: choiceButton.text
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: choiceButton.enabled ? choiceButton.shownTextColor : Theme.textPlaceholder
                font.pixelSize: Theme.fontCaption
                font.bold: choiceButton.selected
            }
            FluxIcon {
                visible: choiceButton.selected
                name: "check"
                size: 11
                color: choiceButton.shownIconColor
            }
        }
    }

    component SectionTitle: Text {
        Layout.fillWidth: true
        color: Theme.textSecondary
        font.pixelSize: Theme.fontCaption
        font.bold: true
        font.capitalization: Font.AllUppercase
    }

    contentItem: ColumnLayout {
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            FluxSegmentedControl {
                options: [{value: "panels", label: qsTr("Panels")}, {value: "presets", label: qsTr("Presets")}]
                currentValue: dialog.page
                onActivated: function(value) {
                    dialog.page = value;
                    dialog.hoveredPosition = "";
                    dialog.feedback = "";
                }
            }
            Item { Layout.fillWidth: true }
            FluxActionButton {
                objectName: "dockLock"
                iconName: "lock"
                text: dialog.modelVm.locked ? qsTr("Unlock layout") : qsTr("Lock layout")
                baseColor: dialog.modelVm.locked ? Theme.infoBg : Theme.surfaceElevated
                textColor: dialog.modelVm.locked ? Theme.infoText : Theme.textSecondary
                Layout.preferredHeight: 30
                onClicked: dialog.modelVm.locked = !dialog.modelVm.locked
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Text {
                objectName: "dockScopeNotice"
                Layout.fillWidth: true
                text: dialog.readOnly ? qsTr("This workspace layout was saved by a newer version of GitFlux. Changes are not saved until you use the shared layout.")
                    : dialog.modelVm.diffSidebar ? qsTr("Close file history to change the layout.")
                    : dialog.modelVm.locked ? qsTr("Unlock the layout to move panels or apply a preset.")
                    : dialog.coordinator && dialog.coordinator.workspaceScoped
                        ? qsTr("Changes apply to the workspace %1.").arg(dialog.coordinator.targetName)
                    : qsTr("Changes apply to the shared layout.")
                color: dialog.readOnly || dialog.modelVm.diffSidebar || dialog.modelVm.locked ? Theme.warningText : Theme.textSecondary
                font.pixelSize: Theme.fontCaption
                wrapMode: Text.Wrap
            }
            FluxActionButton {
                objectName: "dockReadOnlyUseShared"
                visible: dialog.readOnly
                text: qsTr("Use shared layout")
                Layout.preferredHeight: 28
                onClicked: dialog.coordinator.useShared()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 14

            ColumnLayout {
                visible: !dialog.showingPresets
                Layout.preferredWidth: 140
                Layout.alignment: Qt.AlignTop
                spacing: 4
                SectionTitle { text: qsTr("Panel") }
                Repeater {
                    model: dockOptions.panels
                    delegate: ChoiceButton {
                        required property var modelData
                        objectName: "dockPanel_" + modelData.id
                        text: modelData.label
                        iconName: modelData.icon
                        selected: dialog.selectedPanel === modelData.id
                        onClicked: {
                            dialog.selectedPanel = modelData.id;
                            dialog.hoveredPosition = "";
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 225
                spacing: 7

                SectionTitle {
                    text: dialog.showingPresets ? qsTr("Preset preview") : qsTr("Layout preview")
                }
                FluxDockDiagram {
                    objectName: "dockLayoutPreview"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    cells: dialog.diagram
                    highlightedPanel: dialog.showingPresets ? "" : dialog.selectedPanel
                }
                Text {
                    Layout.fillWidth: true
                    text: dialog.showingPresets ? dialog.descriptionFor(dialog.selectedId)
                        : dialog.selectedPanel === "inspector" && dialog.modelVm.inspectorHasTabs
                            ? qsTr("Move the other tabs before hiding Details.")
                            : qsTr("Select a position to apply it immediately. You can also drag a panel by its handle.")
                    color: Theme.textMuted
                    wrapMode: Text.Wrap
                    font.pixelSize: Theme.fontCaption
                }

                // Parts of the preset to apply. A part the preset does not hold is left as it is.
                RowLayout {
                    visible: dialog.showingPresets && !dialog.savingPreset && Boolean(dialog.selectedPreset)
                        && dialog.selectedPreset.applicable
                    Layout.fillWidth: true
                    spacing: 10
                    Text {
                        text: qsTr("Apply:")
                        color: Theme.textSecondary
                        font.pixelSize: Theme.fontCaption
                    }
                    Repeater {
                        model: dialog.selectedPreset ? dialog.selectedPreset.sections : []
                        delegate: FluxCheckBox {
                            required property string modelData
                            objectName: "dockPresetSection_" + modelData
                            text: dialog.sectionLabel(modelData)
                            checked: dialog.sectionChoice.indexOf(modelData) >= 0
                            onToggled: dialog.sectionChoice = dialog.toggled(dialog.sectionChoice, modelData, checked)
                        }
                    }
                    Item { Layout.fillWidth: true }
                }

                Text {
                    objectName: "dockPresetTarget"
                    visible: dialog.showingPresets && !dialog.savingPreset && Boolean(dialog.plan)
                    Layout.fillWidth: true
                    text: !dialog.plan ? ""
                        : dialog.plan.workspace ? qsTr("Target: workspace %1").arg(dialog.plan.target)
                        : qsTr("Target: shared layout")
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontCaption
                    font.bold: true
                    elide: Text.ElideRight
                }

                // Effects of the preset, from the same plan the coordinator applies.
                ListView {
                    id: changeList
                    objectName: "dockPresetChanges"
                    visible: dialog.showingPresets && !dialog.savingPreset && Boolean(dialog.plan)
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(contentHeight, 92)
                    clip: true
                    interactive: contentHeight > height
                    spacing: 2
                    ScrollBar.vertical: FluxScrollBar {}
                    model: {
                        if (!dialog.plan) return [];
                        const rows = [];
                        if (!dialog.plan.ok) rows.push({text: dialog.plan.reason, warning: true});
                        for (const excluded of dialog.plan.excluded)
                            rows.push({text: qsTr("%1 not applied: %2").arg(dialog.sectionLabel(excluded.section)).arg(excluded.reason), warning: true});
                        for (const change of dialog.plan.changes)
                            rows.push({text: dialog.changeText(change), warning: false, kind: change.kind});
                        if (dialog.plan.ok && rows.length === 0) rows.push({text: qsTr("No visible changes."), warning: false});
                        return rows;
                    }
                    delegate: Text {
                        required property var modelData
                        width: changeList.width
                        text: "• " + modelData.text
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: modelData.warning ? Theme.warningText
                            : modelData.kind === "viewer" ? Theme.infoText : Theme.textSecondary
                        font.pixelSize: Theme.fontCaption
                    }
                }

                RowLayout {
                    visible: dialog.showingPresets && dialog.savingPreset
                    Layout.fillWidth: true
                    spacing: 10
                    Text {
                        text: qsTr("Include:")
                        color: Theme.textSecondary
                        font.pixelSize: Theme.fontCaption
                    }
                    Repeater {
                        model: ["dock", "diff", "toolbar"]
                        delegate: FluxCheckBox {
                            required property string modelData
                            objectName: "dockSaveSection_" + modelData
                            text: dialog.sectionLabel(modelData)
                            checked: dialog.saveSections.indexOf(modelData) >= 0
                            onToggled: dialog.saveSections = dialog.toggled(dialog.saveSections, modelData, checked)
                        }
                    }
                    Item { Layout.fillWidth: true }
                }

                RowLayout {
                    visible: dialog.showingPresets && dialog.savingPreset
                    Layout.fillWidth: true
                    FluxTextField {
                        id: nameInput
                        Layout.fillWidth: true
                        maximumLength: 64
                        placeholderText: qsTr("Name for the current layout")
                        onAccepted: if (saveButton.enabled) dialog.saveNamed()
                    }
                    FluxActionButton {
                        id: saveButton
                        text: qsTr("Save")
                        variant: "primary"
                        enabled: nameInput.text.trim().length > 0 && dialog.saveSections.length > 0
                            && !(dialog.modelVm.diffSidebar && dialog.saveSections.indexOf("dock") >= 0)
                        onClicked: dialog.saveNamed()
                    }
                }
            }

            ColumnLayout {
                visible: !dialog.showingPresets
                Layout.preferredWidth: 199
                Layout.alignment: Qt.AlignTop
                spacing: 4
                SectionTitle { text: qsTr("Position") }
                Repeater {
                    model: dockOptions.forPanel(dialog.selectedPanel, dialog.modelVm.diffOpen)
                    delegate: ChoiceButton {
                        id: position
                        required property var modelData
                        objectName: "dockPosition_" + modelData.id
                        text: modelData.label
                        iconName: modelData.icon
                        enabled: dockOptions.available(dialog.modelVm, dialog.selectedPanel, modelData.id)
                        selected: dialog.currentPosition === modelData.id
                        onHoveredChanged: {
                            if (hovered) dialog.hoveredPosition = modelData.id;
                            else if (dialog.hoveredPosition === modelData.id) dialog.hoveredPosition = "";
                        }
                        onClicked: dockOptions.place(dialog.modelVm, dialog.selectedPanel, modelData.id)
                    }
                }
            }

            ColumnLayout {
                visible: dialog.showingPresets
                Layout.preferredWidth: 224
                Layout.fillHeight: true
                spacing: 6
                SectionTitle { text: qsTr("Presets") }

                ListView {
                    id: presetList
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    objectName: "dockPresetList"
                    model: dialog.choices
                    clip: true
                    spacing: 4
                    ScrollBar.vertical: FluxScrollBar {}

                    delegate: ChoiceButton {
                        required property var modelData
                        width: presetList.width
                        height: 34
                        text: dialog.labelFor(modelData)
                            + (dialog.coordinator && dialog.coordinator.defaultPreset === modelData.id ? qsTr(" · Default") : "")
                        selected: dialog.selectedId === modelData.id
                        iconName: !modelData.applicable ? "warning" : modelData.id.startsWith("custom/") ? "save" : "grid"
                        onClicked: dialog.selectedId = modelData.id
                    }
                }

                FluxActionButton {
                    text: qsTr("Save current layout…")
                    iconName: "add"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 30
                    objectName: "dockSaveCurrent"
                    enabled: Boolean(dialog.coordinator)
                    onClicked: {
                        dialog.saveSections = ["dock", "diff", "toolbar"];
                        dialog.savingPreset = true;
                        nameInput.clear();
                        nameInput.forceActiveFocus();
                    }
                }
            }
        }

        Text {
            Layout.fillWidth: true
            visible: text.length > 0
            text: (dialog.coordinator && dialog.coordinator.saveError) || dialog.feedback
            wrapMode: Text.Wrap
            color: dialog.coordinator && dialog.coordinator.saveError ? Theme.dangerText : Theme.textSecondary
            font.pixelSize: Theme.fontCaption
        }
    }

    footer: FluxModalFooter {
        FluxActionButton {
            id: restoreButton
            objectName: "dockRestoreButton"
            visible: !dialog.showingPresets
            // Using the shared layout is always possible in a workspace, a newer (read-only) layout included.
            enabled: dialog.canChange || Boolean(dialog.coordinator && dialog.coordinator.workspaceScoped)
            text: qsTr("Restore layout")
            iconName: "chevron-down"
            Layout.preferredHeight: 32
            onClicked: restoreMenu.toggle()

            FluxMenu {
                id: restoreMenu
                y: -height - 5
                FluxMenuItem {
                    objectName: "dockRestoreDefault"
                    visible: Boolean(dialog.coordinator)
                    enabled: Boolean(dialog.coordinator && (dialog.coordinator.workspaceScoped || dialog.canChange))
                    text: dialog.coordinator && dialog.coordinator.workspaceScoped ? qsTr("Use shared layout")
                                                                                   : qsTr("Restore default preset")
                    onTriggered: dialog.coordinator.restoreDefault()
                }
                FluxMenuItem {
                    enabled: dialog.canChange && !dialog.readOnly
                    text: qsTr("Restore Classic layout")
                    onTriggered: dialog.modelVm.resetLayout()
                }
            }
        }
        FluxActionButton {
            visible: dialog.showingPresets
            text: qsTr("Set as default")
            enabled: Boolean(dialog.coordinator && dialog.selectedPreset && dialog.selectedPreset.applicable)
                && dialog.coordinator.defaultPreset !== dialog.selectedId
            Layout.preferredHeight: 32
            onClicked: dialog.feedback = dialog.coordinator.setDefaultPreset(dialog.selectedId)
                ? qsTr("Default preset saved.") : qsTr("Could not save the default preset.")
        }
        FluxActionButton {
            visible: dialog.showingPresets && dialog.selectedId.startsWith("custom/")
            text: qsTr("Remove preset")
            Layout.preferredHeight: 32
            onClicked: {
                if (dialog.coordinator.removePreset(dialog.selectedId)) {
                    dialog.selectedId = dialog.coordinator.defaultPreset;
                    dialog.feedback = "";
                } else dialog.feedback = qsTr("Could not remove the preset.");
            }
        }
        Item { Layout.fillWidth: true }
        FluxActionButton {
            visible: dialog.showingPresets
            objectName: "dockApplyPreset"
            text: qsTr("Apply preset")
            iconName: "check"
            variant: "primary"
            Layout.preferredHeight: 32
            enabled: Boolean(dialog.plan && dialog.plan.ok)
            onClicked: {
                if (dialog.coordinator.apply(dialog.selectedId, dialog.requested(dialog.sectionChoice))) dialog.close();
            }
        }
        FluxActionButton {
            visible: !dialog.showingPresets
            text: qsTr("Done")
            iconName: "check"
            variant: "primary"
            Layout.preferredHeight: 32
            onClicked: dialog.close()
        }
    }
}
