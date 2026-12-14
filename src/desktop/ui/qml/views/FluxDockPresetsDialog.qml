import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Dialog {
    id: dialog

    required property var modelVm
    objectName: "dockPresetsDialog"
    modal: true
    focus: true
    anchors.centerIn: Overlay.overlay
    width: Math.min(780, Overlay.overlay ? Overlay.overlay.width - 44 : 780)
    height: Math.min(518, Overlay.overlay ? Overlay.overlay.height - 44 : 518)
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
    readonly property var choices: modelVm ? modelVm.presets : []
    readonly property bool canChange: Boolean(modelVm && !modelVm.locked && !modelVm.diffSidebar)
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
        selectedId = modelVm.defaultPreset;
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
        default: return qsTr("Saved from your layout");
        }
    }

    function saveNamed() {
        if (!modelVm.savePreset(nameInput.text)) {
            feedback = qsTr("Choose an unused name and check that presets can be saved.");
            return;
        }
        const updated = modelVm.presets;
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

        Text {
            Layout.fillWidth: true
            text: dialog.modelVm.diffSidebar ? qsTr("Close file history to change the layout.")
                : dialog.modelVm.locked ? qsTr("Unlock the layout to move panels or apply a preset.")
                : dialog.modelVm.workspaceScoped ? qsTr("Changes apply to this workspace.")
                : qsTr("Changes apply to the shared layout.")
            color: dialog.modelVm.diffSidebar || dialog.modelVm.locked ? Theme.warningText : Theme.textSecondary
            font.pixelSize: Theme.fontCaption
            wrapMode: Text.Wrap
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
                        enabled: nameInput.text.trim().length > 0 && !dialog.modelVm.diffSidebar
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
                    model: dialog.choices
                    clip: true
                    spacing: 4
                    ScrollBar.vertical: FluxScrollBar {}

                    delegate: ChoiceButton {
                        required property var modelData
                        width: presetList.width
                        height: 34
                        text: dialog.labelFor(modelData)
                            + (dialog.modelVm.defaultPreset === modelData.id ? qsTr(" · Default") : "")
                        selected: dialog.selectedId === modelData.id
                        iconName: modelData.id.startsWith("custom/") ? "save" : "grid"
                        onClicked: dialog.selectedId = modelData.id
                    }
                }

                FluxActionButton {
                    text: qsTr("Save current layout…")
                    iconName: "add"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 30
                    enabled: !dialog.modelVm.diffSidebar
                    onClicked: {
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
            text: dialog.modelVm.saveError || dialog.feedback
            wrapMode: Text.Wrap
            color: dialog.modelVm.saveError ? Theme.dangerText : Theme.textSecondary
            font.pixelSize: Theme.fontCaption
        }
    }

    footer: FluxModalFooter {
        FluxActionButton {
            id: restoreButton
            visible: !dialog.showingPresets
            enabled: dialog.canChange
            text: qsTr("Restore layout")
            iconName: "chevron-down"
            Layout.preferredHeight: 32
            onClicked: restoreMenu.toggle()

            FluxMenu {
                id: restoreMenu
                y: -height - 5
                FluxMenuItem {
                    text: dialog.modelVm.workspaceScoped ? qsTr("Use shared layout") : qsTr("Restore default preset")
                    onTriggered: dialog.modelVm.restoreDefault()
                }
                FluxMenuItem {
                    text: qsTr("Restore Classic layout")
                    onTriggered: dialog.modelVm.resetLayout()
                }
            }
        }
        FluxActionButton {
            visible: dialog.showingPresets
            text: qsTr("Set as default")
            enabled: dialog.selectedId !== "" && dialog.modelVm.defaultPreset !== dialog.selectedId
            Layout.preferredHeight: 32
            onClicked: dialog.feedback = dialog.modelVm.setDefaultPreset(dialog.selectedId)
                ? qsTr("Default preset saved.") : qsTr("Could not save the default preset.")
        }
        FluxActionButton {
            visible: dialog.showingPresets && dialog.selectedId.startsWith("custom/")
            text: qsTr("Remove preset")
            Layout.preferredHeight: 32
            onClicked: {
                if (dialog.modelVm.removePreset(dialog.selectedId)) {
                    dialog.selectedId = dialog.modelVm.defaultPreset;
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
            enabled: dialog.canChange && dialog.selectedId !== ""
            onClicked: {
                if (dialog.modelVm.applyPreset(dialog.selectedId)) dialog.close();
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
