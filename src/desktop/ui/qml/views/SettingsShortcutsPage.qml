// No "pragma ComponentBehavior: Bound": on Qt 6.4 (Ubuntu 24.04) a Loader creates its item in a child
// context, and a bound component refuses to be created outside its own, so every Loader here would fail.
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

// Keyboard shortcuts area: every command of the FluxShortcuts catalog with its keys, grouped by category.
// Click a key to record it again, "+" to add an alternative key, the cross of a key to remove it. A recording
// ends by itself at the first key that is not a modifier (Esc cancels). Keys used by another command of the
// same context ask before being moved. Import / export use a JSON file of the customizations.
// The "Repository tabs" category also holds the tab number mode, which changes what the digit keys do.
ColumnLayout {
    id: page

    readonly property FluxTheme theme: Theme

    property var settingsVm: null

    // Command being recorded and the position of the key it replaces (-1: a new alternative)
    property string recordingId: ""
    property int recordingIndex: -1
    // Key refused because another command of the same context uses it: {id, index, key, owners}
    property var pendingConflict: null
    property string message: ""
    property bool messageIsError: false

    readonly property string filterText: searchField.text.trim().toLowerCase()

    // Defer group-model rebuilds when a filter is active, and only rebuild when the set of visible
    // command ids actually changed (editing a shortcut while filtering by title must not tear down
    // the Repeater delegates mid-interaction).
    property int _filterRevision: 0
    property string _lastVisibleIdsKey: ""
    function computeVisibleIdsKey() {
        const ids = FluxShortcuts.ids();
        return FluxShortcuts.categories.map(function (category) {
            const matched = ids.filter(function (id) {
                return FluxShortcuts.category(id) === category && page.matchesFilter(id);
            });
            const showTabNumbers = category === "tabs" && page.tabNumbersMatchFilter;
            return matched.length > 0 || showTabNumbers
                ? category + ":" + matched.join(",") + (showTabNumbers ? "|tn" : "")
                : "";
        }).join(";");
    }
    Connections {
        target: FluxShortcuts
        function onBindingsChanged() {
            if (page.filterText.length > 0) {
                Qt.callLater(function () {
                    const nextKey = page.computeVisibleIdsKey();
                    if (nextKey !== page._lastVisibleIdsKey) {
                        page._lastVisibleIdsKey = nextKey;
                        page._filterRevision++;
                    }
                });
            }
        }
    }

    // Categories with their visible commands; follows the filter, the language, and (when filtered) customizations
    readonly property var groups: {
        page._filterRevision;
        if (page.settingsVm) page.settingsVm.language;
        const ids = FluxShortcuts.ids();
        const result = FluxShortcuts.categories.map(function (category) {
            return {
                category: category,
                title: FluxShortcuts.categoryTitle(category),
                ids: ids.filter(function (id) {
                    return FluxShortcuts.category(id) === category && page.matchesFilter(id);
                })
            };
        }).filter(function (group) {
            return group.ids.length > 0 || (group.category === "tabs" && page.tabNumbersMatchFilter);
        });
        page._lastVisibleIdsKey = result.map(function (g) {
            const showTabNumbers = g.category === "tabs" && page.tabNumbersMatchFilter;
            return g.category + ":" + g.ids.join(",") + (showTabNumbers ? "|tn" : "");
        }).join(";");
        return result;
    }

    // ---- Tab number mode (setting tabs.multi_digit_numbers), shown with the tab commands

    function keyOf(id) {
        const label = FluxShortcuts.labels[id];
        return label && label.length > 0 ? label : "—";
    }

    readonly property string tabNumbersTitle: qsTr("Multi-digit tab numbers")
    readonly property string tabNumbersDescription:
        qsTr("Off: %1 to %2 open the tab at that position and %3 the last one. On: the same keys type the tab number, also beyond 9 (%1, %4 = tab 12).")
            .arg(page.keyOf("tabs.goTo1")).arg(page.keyOf("tabs.goTo8")).arg(page.keyOf("tabs.goToLast")).arg(page.keyOf("tabs.goTo2"))
    readonly property bool tabNumbersMatchFilter: page.filterText.length === 0
        || page.tabNumbersTitle.toLowerCase().indexOf(page.filterText) >= 0
        || page.tabNumbersDescription.toLowerCase().indexOf(page.filterText) >= 0

    function matchesFilter(id) {
        if (page.filterText.length === 0) return true;
        if (FluxShortcuts.title(id).toLowerCase().indexOf(page.filterText) >= 0) return true;
        return FluxShortcuts.editableKeys(id).some(function (key) {
            return FluxShortcuts.keyLabel(key).toLowerCase().indexOf(page.filterText) >= 0
                || key.toLowerCase().indexOf(page.filterText) >= 0;
        });
    }

    function showMessage(text, isError) {
        page.message = text;
        page.messageIsError = isError;
    }

    function report(error) {
        if (error.length > 0) page.showMessage(error, true);
        return error.length === 0;
    }

    function startRecording(id, index) {
        page.pendingConflict = null;
        page.message = "";
        page.recordingId = id;
        page.recordingIndex = index;
    }

    function stopRecording() {
        page.recordingId = "";
        page.recordingIndex = -1;
    }

    function isRecording(id, index) {
        return page.recordingId === id && page.recordingIndex === index;
    }

    // A key recorded for `id`: assigned at once unless it is invalid (the recording goes on) or another command
    // of the same context uses it (the user decides).
    function keyRecorded(id, index, key) {
        const invalid = FluxShortcuts.validateKey(id, key);
        if (invalid.length > 0) {
            page.showMessage(invalid, true);
            return;
        }
        page.stopRecording();
        const conflicts = FluxShortcuts.conflicts(id, key);
        const blocking = conflicts.filter(function (c) { return c.blocking; });
        if (blocking.length > 0) {
            page.pendingConflict = {
                id: id,
                index: index,
                key: key,
                owners: blocking.map(function (c) { return "“" + c.title + "”"; }).join(", ")
            };
            return;
        }
        if (page.report(FluxShortcuts.assignKey(id, index, key, false))) {
            const shared = conflicts.map(function (c) { return "“" + c.title + "”"; }).join(", ");
            page.showMessage(shared.length > 0
                ? qsTr("%1 is also used by %2: while the terminal has focus, the terminal command runs.").arg(FluxShortcuts.keyLabel(key)).arg(shared)
                : "", false);
        }
    }

    function resolveConflict(replace) {
        const pending = page.pendingConflict;
        page.pendingConflict = null;
        if (replace && pending) {
            page.report(FluxShortcuts.assignKey(pending.id, pending.index, pending.key, true));
        }
    }

    spacing: 12

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        FluxTextField {
            id: searchField
            objectName: "shortcutSearchField"
            Layout.fillWidth: true
            Layout.preferredHeight: 32
            placeholderText: qsTr("Search by command or key...")
            showClearButton: true
        }

        FluxActionButton {
            objectName: "shortcutImportButton"
            text: qsTr("Import...")
            iconName: "download"
            Layout.preferredHeight: 32
            fontPixelSize: 12
            tooltipText: qsTr("Load the shortcuts from a file")
            onClicked: importDialog.open()
        }

        FluxActionButton {
            objectName: "shortcutExportButton"
            text: qsTr("Export...")
            iconName: "upload"
            Layout.preferredHeight: 32
            fontPixelSize: 12
            tooltipText: qsTr("Save your customized shortcuts to a file")
            onClicked: exportDialog.open()
        }

        FluxActionButton {
            objectName: "shortcutResetAllButton"
            text: qsTr("Reset all")
            iconName: "reset"
            Layout.preferredHeight: 32
            fontPixelSize: 12
            enabled: { FluxShortcuts.revision; return FluxShortcuts.hasCustomizations(); }
            onClicked: resetAllDialog.open()
        }
    }

    Rectangle {
        Layout.fillWidth: true
        visible: page.message.length > 0
        implicitHeight: messageText.implicitHeight + 14
        radius: page.theme.radiusSm
        color: page.messageIsError ? page.theme.dangerBg : page.theme.infoBg
        border.color: page.messageIsError ? page.theme.danger : page.theme.info
        border.width: 1

        Text {
            id: messageText
            objectName: "shortcutMessage"
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            verticalAlignment: Text.AlignVCenter
            text: page.message
            color: page.messageIsError ? page.theme.dangerText : page.theme.infoText
            font.pixelSize: page.theme.fontCaption
            wrapMode: Text.WordWrap
        }
    }

    Flickable {
        id: listFlick
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        contentWidth: width
        contentHeight: groupsColumn.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: FluxScrollBar {}

        ColumnLayout {
            id: groupsColumn
            width: listFlick.width - 12
            spacing: 16

            Text {
                Layout.fillWidth: true
                visible: page.groups.length === 0
                text: qsTr("No command matches the search.")
                color: page.theme.textMuted
                font.pixelSize: page.theme.fontBody
            }

            Repeater {
                model: page.groups

                delegate: SettingsSection {
                    id: section
                    required property var modelData

                    Layout.fillWidth: true
                    title: section.modelData.title

                    // Whenever the tab commands are listed: the mode decides what their digit keys do
                    Loader {
                        Layout.fillWidth: true
                        active: section.modelData.category === "tabs"
                        visible: active
                        sourceComponent: tabNumbersComponent
                    }

                    Repeater {
                        model: section.modelData.ids

                        delegate: ColumnLayout {
                            id: commandRow
                            required property string modelData
                            readonly property string commandId: commandRow.modelData
                            readonly property var keys: { FluxShortcuts.revision; return FluxShortcuts.editableKeys(commandRow.commandId); }
                            readonly property bool customized: { FluxShortcuts.revision; return FluxShortcuts.isCustomized(commandRow.commandId); }
                            readonly property bool conflictHere: page.pendingConflict !== null && page.pendingConflict.id === commandRow.commandId

                            objectName: "shortcutRow_" + commandRow.commandId
                            Layout.fillWidth: true
                            spacing: 6

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.alignment: Qt.AlignVCenter
                                    spacing: 1

                                    Text {
                                        Layout.fillWidth: true
                                        text: FluxShortcuts.title(commandRow.commandId)
                                        color: page.theme.textPrimary
                                        font.pixelSize: page.theme.fontBody
                                        elide: Text.ElideRight
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        visible: FluxShortcuts.context(commandRow.commandId) === "terminal"
                                        text: qsTr("While the terminal has focus")
                                        color: page.theme.textMuted
                                        font.pixelSize: page.theme.fontCaption
                                        elide: Text.ElideRight
                                    }
                                }

                                Row {
                                    Layout.alignment: Qt.AlignVCenter | Qt.AlignRight
                                    spacing: 6

                                    Text {
                                        visible: commandRow.keys.length === 0 && !page.isRecording(commandRow.commandId, -1)
                                        height: 22
                                        verticalAlignment: Text.AlignVCenter
                                        text: qsTr("No key")
                                        color: page.theme.textPlaceholder
                                        font.pixelSize: page.theme.fontCaption
                                        font.italic: true
                                    }

                                    Repeater {
                                        model: commandRow.keys

                                        delegate: Item {
                                            id: keySlot
                                            required property string modelData
                                            required property int index
                                            readonly property bool recordingThis: page.isRecording(commandRow.commandId, keySlot.index)

                                            width: keySlot.recordingThis ? slotRecorder.implicitWidth : chip.implicitWidth
                                            height: 22

                                            FluxKeyChip {
                                                id: chip
                                                objectName: "keyChip_" + commandRow.commandId + "_" + keySlot.index
                                                visible: !keySlot.recordingThis
                                                text: FluxShortcuts.keyLabel(keySlot.modelData)
                                                editable: true
                                                tooltipText: qsTr("Click to change the key")
                                                onClicked: {
                                                    const cmdId = commandRow.commandId;
                                                    const idx = keySlot.index;
                                                    Qt.callLater(function () { page.startRecording(cmdId, idx); });
                                                }
                                                onRemoveClicked: {
                                                    const cmdId = commandRow.commandId;
                                                    const idx = keySlot.index;
                                                    Qt.callLater(function () {
                                                        page.pendingConflict = null;
                                                        page.message = "";
                                                        page.report(FluxShortcuts.removeKey(cmdId, idx));
                                                    });
                                                }
                                            }

                                            Loader {
                                                id: slotRecorder
                                                active: keySlot.recordingThis
                                                sourceComponent: recorderComponent
                                                onLoaded: {
                                                    const recorder = item as FluxKeyRecorder;
                                                    const cmdId = commandRow.commandId;
                                                    const idx = keySlot.index;
                                                    recorder.objectName = "keyRecorder_" + cmdId;
                                                    recorder.canClear = true;
                                                    recorder.recorded.connect(function (key) {
                                                        Qt.callLater(function () {
                                                            if (page.isRecording(cmdId, idx)) page.keyRecorded(cmdId, idx, key);
                                                        });
                                                    });
                                                    recorder.clearRequested.connect(function () {
                                                        Qt.callLater(function () {
                                                            page.stopRecording();
                                                            page.report(FluxShortcuts.removeKey(cmdId, idx));
                                                        });
                                                    });
                                                    recorder.cancelled.connect(function () {
                                                        Qt.callLater(function () {
                                                            if (page.isRecording(cmdId, idx)) page.stopRecording();
                                                        });
                                                    });
                                                }
                                            }
                                        }
                                    }

                                    Loader {
                                        active: page.isRecording(commandRow.commandId, -1)
                                        visible: active
                                        sourceComponent: recorderComponent
                                        onLoaded: {
                                            const recorder = item as FluxKeyRecorder;
                                            const cmdId = commandRow.commandId;
                                            recorder.objectName = "keyRecorder_" + cmdId;
                                            recorder.recorded.connect(function (key) {
                                                Qt.callLater(function () {
                                                    if (page.isRecording(cmdId, -1)) page.keyRecorded(cmdId, -1, key);
                                                });
                                            });
                                            recorder.cancelled.connect(function () {
                                                Qt.callLater(function () {
                                                    if (page.isRecording(cmdId, -1)) page.stopRecording();
                                                });
                                            });
                                        }
                                    }

                                    FluxIconButton {
                                        objectName: "addKeyButton_" + commandRow.commandId
                                        width: 22
                                        height: 22
                                        iconName: "add"
                                        iconSize: 13
                                        borderColor: page.theme.borderHighlight
                                        tooltipText: qsTr("Add a key")
                                        visible: !page.isRecording(commandRow.commandId, -1)
                                        onClicked: {
                                            const cmdId = commandRow.commandId;
                                            Qt.callLater(function () { page.startRecording(cmdId, -1); });
                                        }
                                    }
                                }

                                FluxIconButton {
                                    objectName: "resetKeysButton_" + commandRow.commandId
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 22
                                    Layout.alignment: Qt.AlignVCenter
                                    iconName: "reset"
                                    iconSize: 12
                                    opacity: commandRow.customized ? 1 : 0
                                    enabled: commandRow.customized
                                    tooltipText: qsTr("Restore the default keys (%1)").arg(
                                        FluxShortcuts.defaultKeys(commandRow.commandId).map(function (k) { return FluxShortcuts.keyLabel(k); }).join(", ") || qsTr("none"))
                                    onClicked: {
                                        const cmdId = commandRow.commandId;
                                        Qt.callLater(function () {
                                            page.pendingConflict = null;
                                            page.message = "";
                                            page.report(FluxShortcuts.resetKeys(cmdId));
                                        });
                                    }
                                }
                            }

                            // A key already used in the same context: move it here or keep things as they are
                            Rectangle {
                                Layout.fillWidth: true
                                visible: commandRow.conflictHere
                                implicitHeight: conflictRow.implicitHeight + 12
                                radius: page.theme.radiusSm
                                color: page.theme.warningBg
                                border.color: page.theme.warning
                                border.width: 1

                                RowLayout {
                                    id: conflictRow
                                    anchors.fill: parent
                                    anchors.margins: 6
                                    anchors.leftMargin: 10
                                    spacing: 8

                                    Text {
                                        Layout.fillWidth: true
                                        text: commandRow.conflictHere
                                            ? qsTr("%1 is already used by %2. Move it to this command?").arg(FluxShortcuts.keyLabel(page.pendingConflict.key)).arg(page.pendingConflict.owners)
                                            : ""
                                        color: page.theme.warningText
                                        font.pixelSize: page.theme.fontCaption
                                        wrapMode: Text.WordWrap
                                    }

                                    FluxActionButton {
                                        objectName: "replaceConflictButton_" + commandRow.commandId
                                        text: qsTr("Replace")
                                        variant: "primary"
                                        Layout.preferredHeight: 26
                                        fontPixelSize: 11
                                        onClicked: Qt.callLater(function () { page.resolveConflict(true); })
                                    }

                                    FluxActionButton {
                                        text: qsTr("Cancel")
                                        Layout.preferredHeight: 26
                                        fontPixelSize: 11
                                        onClicked: Qt.callLater(function () { page.resolveConflict(false); })
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Component {
        id: tabNumbersComponent

        ColumnLayout {
            spacing: 12

            SettingsRow {
                Layout.fillWidth: true
                title: page.tabNumbersTitle
                description: page.tabNumbersDescription

                FluxCheckBox {
                    objectName: "multiDigitTabNumbersCheck"
                    text: qsTr("Enabled")
                    checked: page.settingsVm ? page.settingsVm.multiDigitTabNumbers : false
                    onToggled: if (page.settingsVm) page.settingsVm.multiDigitTabNumbers = checked
                }
            }

            // Stacked: the five options leave no room for the text beside them
            ColumnLayout {
                Layout.fillWidth: true
                visible: page.settingsVm ? page.settingsVm.multiDigitTabNumbers : false
                spacing: 2

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Wait for the second digit")
                    color: page.theme.textPrimary
                    font.pixelSize: page.theme.fontBody
                    font.bold: true
                    elide: Text.ElideRight
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Only when a digit can start a valid number (e.g. tab 1 with 12 tabs open); otherwise the tab opens at once.")
                    color: page.theme.textMuted
                    font.pixelSize: page.theme.fontCaption
                    wrapMode: Text.WordWrap
                }

                FluxSegmentedControl {
                    objectName: "tabNumberDelaySelector"
                    Layout.topMargin: 6
                    options: [250, 400, 600, 800, 1000].map(function (ms) { return { value: String(ms), label: qsTr("%1 ms").arg(ms) }; })
                    currentValue: page.settingsVm ? String(page.settingsVm.tabNumberDelayMs) : "400"
                    onActivated: function (value) {
                        if (page.settingsVm) page.settingsVm.tabNumberDelayMs = Number(value);
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                visible: page.groups.some(function (g) { return g.category === "tabs" && g.ids.length > 0; })
                color: page.theme.borderSubtle
            }
        }
    }

    Component {
        id: recorderComponent
        FluxKeyRecorder {}
    }

    FileDialog {
        id: exportDialog
        title: qsTr("Export keyboard shortcuts")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "json"
        nameFilters: [qsTr("Shortcut files (*.json)")]
        onAccepted: {
            const error = FluxShortcuts.exportToFile(selectedFile);
            page.showMessage(error.length > 0 ? error : qsTr("Shortcuts exported to %1").arg(UiUtils.urlToLocalPath(selectedFile)),
                             error.length > 0);
        }
    }

    FileDialog {
        id: importDialog
        title: qsTr("Import keyboard shortcuts")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Shortcut files (*.json)")]
        onAccepted: {
            page.stopRecording();
            page.pendingConflict = null;
            const result = FluxShortcuts.importFromFile(selectedFile);
            page.showMessage(result.message, !result.ok);
        }
    }

    FluxConfirmDialog {
        id: resetAllDialog
        objectName: "resetAllShortcutsDialog"
        headerText: qsTr("Reset all shortcuts")
        messageText: qsTr("Every command goes back to its default keys. Your customizations are lost unless you exported them.")
        confirmText: qsTr("Reset all")
        onConfirmed: {
            page.stopRecording();
            page.pendingConflict = null;
            if (page.report(FluxShortcuts.resetAll())) page.showMessage(qsTr("Every shortcut is back to its default keys."), false);
        }
    }
}
