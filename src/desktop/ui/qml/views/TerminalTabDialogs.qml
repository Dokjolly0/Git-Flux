import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Item {
    id: dialogsRoot
    readonly property FluxTheme fluxTheme: Theme

    property var terminalVm: null
    property color defaultTabAccent: fluxTheme.defaultTabAccent
    property var defaultColorPalette: fluxTheme.accentPalette

    signal focusInputRequested()

    // The dialogs remember the tab by its stable id, not by its position: tabs closed or reordered while a
    // dialog is open would otherwise make it rename, recolor or close another tab
    function tabIdAt(index) {
        const tabs = dialogsRoot.terminalVm ? dialogsRoot.terminalVm.tabs : [];
        return (index >= 0 && index < tabs.length) ? tabs[index].id : -1;
    }
    function indexOfTabId(tabId) {
        const tabs = dialogsRoot.terminalVm ? dialogsRoot.terminalVm.tabs : [];
        for (let i = 0; i < tabs.length; ++i) {
            if (tabs[i].id === tabId) return i;
        }
        return -1;
    }

    function openCloseRunning(index, title) {
        closeRunningTabDialog.pendingTabId = dialogsRoot.tabIdAt(index);
        closeRunningTabDialog.pendingTabTitle = title || "Terminal";
        closeRunningTabDialog.open();
    }

    function openRename(index, title, color) {
        renameTabDialog.targetTabId = dialogsRoot.tabIdAt(index);
        renameTabDialog.initialTitle = title || "Terminal";
        renameTabDialog.initialColor = color || "";
        renameTabDialog.open();
    }

    function openColorPicker(index, title, color) {
        tabColorDialog.targetTabId = dialogsRoot.tabIdAt(index);
        tabColorDialog.targetTabTitle = title || "Terminal";
        tabColorDialog.selectedColor = color || "";
        tabColorDialog.open();
    }

    Dialog {
        id: closeRunningTabDialog
        objectName: "closeRunningTabDialog"
        property int pendingTabId: -1
        property string pendingTabTitle: ""

        anchors.centerIn: Overlay.overlay
        width: 430
        modal: true
        padding: 18
        header: null
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        onOpened: cancelCloseTabBtn.forceActiveFocus()
        onClosed: {
            pendingTabId = -1;
            if (dialogsRoot.terminalVm && dialogsRoot.terminalVm.isVisible) {
                dialogsRoot.focusInputRequested();
            }
        }

        background: FluxModalBackground {}

        contentItem: ColumnLayout {
            spacing: 14

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Rectangle {
                    width: 36
                    height: 36
                    radius: 10
                    color: dialogsRoot.fluxTheme.warningBg
                    border.color: dialogsRoot.fluxTheme.warning
                    border.width: 1

                    FluxIcon {
                        anchors.centerIn: parent
                        theme: dialogsRoot.fluxTheme
                        name: "warning"
                        size: 18
                        color: dialogsRoot.fluxTheme.warningText
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3

                    Text {
                        text: qsTr("Command running")
                        color: dialogsRoot.fluxTheme.textPrimary
                        font.pixelSize: 14
                        font.bold: true
                    }

                    Text {
                        text: qsTr("The tab \"%1\" still has an active process.\nDo you want to terminate it and close the tab?").arg(closeRunningTabDialog.pendingTabTitle)
                        color: dialogsRoot.fluxTheme.textSecondary
                        font.pixelSize: 12
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Item { Layout.fillWidth: true }

                FluxActionButton {
                    id: cancelCloseTabBtn
                    objectName: "cancelCloseTabBtn"
                    text: qsTr("Cancel")
                    Layout.preferredHeight: 30
                    onClicked: closeRunningTabDialog.close()
                }

                FluxActionButton {
                    id: confirmCloseTabBtn
                    objectName: "confirmCloseTabBtn"
                    text: qsTr("Terminate and close")
                    Layout.preferredHeight: 30
                    baseColor: dialogsRoot.fluxTheme.dangerBg
                    hoverColor: dialogsRoot.fluxTheme.danger
                    baseBorderColor: dialogsRoot.fluxTheme.danger
                    textColor: dialogsRoot.fluxTheme.dangerText
                    hoverTextColor: dialogsRoot.fluxTheme.selectionText
                    fontBold: true
                    onClicked: {
                        const idx = dialogsRoot.indexOfTabId(closeRunningTabDialog.pendingTabId);
                        closeRunningTabDialog.close();
                        if (dialogsRoot.terminalVm && idx >= 0 && idx < dialogsRoot.terminalVm.tabs.length) {
                            dialogsRoot.terminalVm.closeTab(idx);
                            if (dialogsRoot.terminalVm.isVisible) {
                                dialogsRoot.focusInputRequested();
                            }
                        }
                    }
                }
            }
        }
    }

    Dialog {
        id: renameTabDialog
        objectName: "renameTabDialog"
        property int targetTabId: -1
        property string initialTitle: ""
        property string initialColor: ""

        anchors.centerIn: Overlay.overlay
        width: 410
        modal: true
        padding: 18
        header: null
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        function submitRename() {
            const trimmed = renameTabInput.text.trim();
            if (trimmed.length === 0) return;
            const idx = dialogsRoot.indexOfTabId(targetTabId);
            const nextColor = renameColorSwatches.selectedColor;
            close();
            if (dialogsRoot.terminalVm && idx >= 0) {
                dialogsRoot.terminalVm.renameTab(idx, trimmed);
                dialogsRoot.terminalVm.setTabColor(idx, nextColor);
            }
        }

        onOpened: {
            renameTabInput.text = initialTitle;
            renameColorSwatches.selectedColor = initialColor;
            renameTabInput.forceActiveFocus();
            renameTabInput.selectAll();
        }
        onClosed: {
            targetTabId = -1;
            if (dialogsRoot.terminalVm && dialogsRoot.terminalVm.isVisible) {
                dialogsRoot.focusInputRequested();
            }
        }

        background: FluxModalBackground {}

        contentItem: ColumnLayout {
            spacing: 12

            Text {
                text: qsTr("Rename and customize tab")
                color: dialogsRoot.fluxTheme.textPrimary
                font.pixelSize: 13
                font.bold: true
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 34
                radius: 7
                color: dialogsRoot.fluxTheme.inputBg
                border.color: renameTabInput.activeFocus ? dialogsRoot.fluxTheme.borderFocus : dialogsRoot.fluxTheme.borderHighlight
                border.width: 1

                TextInput {
                    id: renameTabInput
                    objectName: "renameTabInput"
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    verticalAlignment: TextInput.AlignVCenter
                    color: dialogsRoot.fluxTheme.textPrimary
                    selectionColor: dialogsRoot.fluxTheme.selectionBg
                    selectedTextColor: dialogsRoot.fluxTheme.selectionText
                    font.pixelSize: 12
                    selectByMouse: true
                    clip: true

                    Keys.onReturnPressed: renameTabDialog.submitRename()
                    Keys.onEnterPressed: renameTabDialog.submitRename()
                    Keys.onEscapePressed: renameTabDialog.close()
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6

                Text {
                    text: qsTr("Tab color")
                    color: dialogsRoot.fluxTheme.textSecondary
                    font.pixelSize: 11
                }

                FluxColorSwatchRow {
                    id: renameColorSwatches
                    showDefaultOption: true
                    swatchSize: 22
                    defaultAccentColor: dialogsRoot.defaultTabAccent
                    paletteColors: (dialogsRoot.terminalVm && dialogsRoot.terminalVm.tabColorPalette && dialogsRoot.terminalVm.tabColorPalette.length > 0)
                        ? dialogsRoot.terminalVm.tabColorPalette
                        : dialogsRoot.defaultColorPalette
                    objectNamePrefix: "renameTabSwatch_"
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Item { Layout.fillWidth: true }

                FluxActionButton {
                    id: cancelRenameTabBtn
                    objectName: "cancelRenameTabBtn"
                    text: qsTr("Cancel")
                    Layout.preferredHeight: 30
                    onClicked: renameTabDialog.close()
                }

                FluxActionButton {
                    id: confirmRenameTabBtn
                    objectName: "confirmRenameTabBtn"
                    text: qsTr("Save")
                    enabled: renameTabInput.text.trim().length > 0
                    Layout.preferredHeight: 30
                    baseColor: dialogsRoot.fluxTheme.infoBg
                    hoverColor: dialogsRoot.fluxTheme.surfaceGlass
                    baseBorderColor: dialogsRoot.fluxTheme.borderFocus
                    textColor: dialogsRoot.fluxTheme.textPrimary
                    fontBold: true
                    onClicked: renameTabDialog.submitRename()
                }
            }
        }
    }

    Dialog {
        id: tabColorDialog
        objectName: "tabColorDialog"
        property int targetTabId: -1
        property string targetTabTitle: ""
        property string selectedColor: ""

        anchors.centerIn: Overlay.overlay
        width: 400
        modal: true
        padding: 18
        header: null
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        onOpened: colorPickerSwatches.selectedColor = selectedColor
        onClosed: {
            targetTabId = -1;
            if (dialogsRoot.terminalVm && dialogsRoot.terminalVm.isVisible) {
                dialogsRoot.focusInputRequested();
            }
        }

        background: FluxModalBackground {}

        contentItem: ColumnLayout {
            spacing: 12

            Text {
                text: qsTr("Tab color: %1").arg(tabColorDialog.targetTabTitle)
                color: dialogsRoot.fluxTheme.textPrimary
                font.pixelSize: 13
                font.bold: true
                elide: Text.ElideRight
                Layout.fillWidth: true
            }

            FluxColorSwatchRow {
                id: colorPickerSwatches
                showDefaultOption: true
                swatchSize: 22
                defaultAccentColor: dialogsRoot.defaultTabAccent
                paletteColors: (dialogsRoot.terminalVm && dialogsRoot.terminalVm.tabColorPalette && dialogsRoot.terminalVm.tabColorPalette.length > 0)
                    ? dialogsRoot.terminalVm.tabColorPalette
                    : dialogsRoot.defaultColorPalette
                objectNamePrefix: "quickTabSwatch_"
                onColorPicked: function (hexColor) {
                    const idx = dialogsRoot.indexOfTabId(tabColorDialog.targetTabId);
                    tabColorDialog.close();
                    if (dialogsRoot.terminalVm && idx >= 0) {
                        dialogsRoot.terminalVm.setTabColor(idx, hexColor);
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }

                FluxActionButton {
                    text: qsTr("Close")
                    Layout.preferredHeight: 28
                    onClicked: tabColorDialog.close()
                }
            }
        }
    }
}
