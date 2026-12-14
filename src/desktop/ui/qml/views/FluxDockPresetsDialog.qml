import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Dialog {
    id: dialog
    required property var modelVm
    objectName: "dockPresetsDialog"
    modal: true
    anchors.centerIn: Overlay.overlay
    width: 475
    title: qsTr("Layout presets")
    padding: 18
    background: FluxModalBackground {}
    header: FluxModalHeader {
        iconName: "grid"
        titleText: dialog.title
        onCloseRequested: dialog.close()
    }

    property string selectedId: ""
    property string feedback: ""
    readonly property var choices: modelVm ? modelVm.presets : []
    readonly property bool canApply: Boolean(modelVm && !modelVm.locked && !modelVm.diffSidebar && selectedId)
    onAboutToShow: {
        selectedId = modelVm.defaultPreset;
        nameInput.clear();
        feedback = "";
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

    function saveNamed() {
        if (!modelVm.savePreset(nameInput.text)) {
            feedback = qsTr("Choose an unused name and check that presets can be saved.");
            return;
        }
        const updated = modelVm.presets;
        selectedId = updated[updated.length - 1].id;
        nameInput.clear();
        feedback = qsTr("Preset saved.");
    }

    contentItem: ColumnLayout {
        spacing: 10
        Text {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: dialog.modelVm.workspaceScoped
                ? qsTr("Changes apply to this workspace. Presets are available across workspaces.")
                : qsTr("Changes apply to the shared layout used by repositories and quick groups.")
            color: Theme.textSecondary
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: 180
            clip: true
            ListView {
                id: presetList
                model: dialog.choices
                spacing: 4
                delegate: FluxActionButton {
                    required property var modelData
                    width: presetList.width
                    height: 32
                    text: dialog.labelFor(modelData) + (dialog.modelVm.defaultPreset === modelData.id
                        ? qsTr(" · Default") : "")
                    fontBold: dialog.selectedId === modelData.id
                    variant: dialog.selectedId === modelData.id ? "guide" : ""
                    onClicked: dialog.selectedId = modelData.id
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            FluxActionButton {
                text: qsTr("Apply preset")
                enabled: dialog.canApply
                onClicked: {
                    if (dialog.modelVm.applyPreset(dialog.selectedId)) dialog.close();
                }
            }
            FluxActionButton {
                text: qsTr("Set as default")
                enabled: dialog.selectedId !== "" && dialog.modelVm.defaultPreset !== dialog.selectedId
                onClicked: dialog.feedback = dialog.modelVm.setDefaultPreset(dialog.selectedId)
                    ? qsTr("Default preset saved.") : qsTr("Could not save the default preset.")
            }
            FluxActionButton {
                text: qsTr("Remove preset")
                enabled: dialog.selectedId.startsWith("custom/")
                onClicked: {
                    if (dialog.modelVm.removePreset(dialog.selectedId)) {
                        dialog.selectedId = dialog.modelVm.defaultPreset;
                        dialog.feedback = "";
                    } else dialog.feedback = qsTr("Could not remove the preset.");
                }
            }
        }
        RowLayout {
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
                text: qsTr("Save current layout")
                enabled: nameInput.text.trim().length > 0 && !dialog.modelVm.diffSidebar
                onClicked: dialog.saveNamed()
            }
        }
        Text {
            Layout.fillWidth: true
            visible: text.length > 0
            text: dialog.modelVm.saveError || dialog.feedback
            wrapMode: Text.Wrap
            color: dialog.modelVm.saveError ? Theme.dangerText : Theme.textSecondary
        }
    }
}
