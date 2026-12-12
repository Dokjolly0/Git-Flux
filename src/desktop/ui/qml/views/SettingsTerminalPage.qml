import QtQuick
import QtQuick.Layouts
import "../themes"

// Terminal area: what the integrated terminal remembers between sessions.
ColumnLayout {
    id: page

    readonly property FluxTheme theme: Theme

    property var settingsVm: null
    // terminalSessionVm is a context property; injectable for tests
    property var terminalVm: typeof terminalSessionVm !== "undefined" ? terminalSessionVm : null
    property bool customLimitExpanded: false
    property bool clearArmed: false

    readonly property bool historyEnabled: page.settingsVm ? page.settingsVm.terminalHistoryEnabled : true
    readonly property int currentMaxEntries: page.settingsVm ? page.settingsVm.terminalHistoryMaxEntries : 10000
    readonly property var presetValues: [1000, 10000, 50000, 0]
    readonly property bool isPresetValue: presetValues.indexOf(currentMaxEntries) >= 0
    readonly property bool showingCustomLimit: customLimitExpanded || !isPresetValue
    readonly property string selectedLimitMode: showingCustomLimit ? "custom" : String(currentMaxEntries)

    function applyCustomLimit() {
        if (!page.settingsVm) return;
        const parsed = parseInt(customLimitField.text.trim(), 10);
        if (isNaN(parsed)) {
            customLimitField.text = String(page.currentMaxEntries > 0 ? page.currentMaxEntries : 10000);
            return;
        }
        const clamped = Math.max(100, Math.min(1000000, parsed));
        page.settingsVm.terminalHistoryMaxEntries = clamped;
        customLimitField.text = String(clamped);
        page.customLimitExpanded = (page.presetValues.indexOf(clamped) < 0);
    }

    spacing: 20

    SettingsSection {
        Layout.fillWidth: true
        title: qsTr("Command history")

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Save command history")
            description: qsTr("Remembers the commands run in each repository's terminal, shared by all its tabs and "
                              + "restored at the next start. Commands starting with a space and commands that "
                              + "contain a password or token are never saved.")

            FluxCheckBox {
                objectName: "terminalHistoryEnabledCheck"
                text: qsTr("Enabled")
                checked: page.historyEnabled
                onToggled: if (page.settingsVm) page.settingsVm.terminalHistoryEnabled = checked
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 10
            enabled: page.historyEnabled
            opacity: enabled ? 1.0 : 0.5

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Commands kept per repository")
                    color: page.theme.textPrimary
                    font.pixelSize: page.theme.fontBody
                    font.bold: true
                    elide: Text.ElideRight
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Distinct commands saved for each repository; the least recently used are removed first. "
                               + "Up/Down and suggestions use the latest 1,000; Ctrl+R searches all of them.")
                    color: page.theme.textMuted
                    font.pixelSize: page.theme.fontCaption
                    wrapMode: Text.WordWrap
                }
            }

            FluxSegmentedControl {
                objectName: "terminalHistoryMaxEntriesControl"
                options: [
                    { value: "1000", label: "1,000" },
                    { value: "10000", label: "10,000" },
                    { value: "50000", label: "50,000" },
                    { value: "0", label: qsTr("Unlimited") },
                    { value: "custom", label: qsTr("Custom") }
                ]
                currentValue: page.selectedLimitMode
                onActivated: function (value) {
                    if (value === "custom") {
                        page.customLimitExpanded = true;
                        if (customLimitField.text.trim().length === 0 || page.currentMaxEntries === 0) {
                            customLimitField.text = String(page.currentMaxEntries > 0 ? page.currentMaxEntries : 10000);
                        }
                        customLimitField.forceActiveFocus();
                        customLimitField.selectAll();
                        return;
                    }
                    page.customLimitExpanded = false;
                    if (page.settingsVm) {
                        page.settingsVm.terminalHistoryMaxEntries = parseInt(value, 10);
                    }
                }
            }

            SettingsRow {
                Layout.fillWidth: true
                visible: page.showingCustomLimit
                title: qsTr("Custom limit")
                description: qsTr("Allowed range: 100 – 1,000,000 commands.")

                FluxTextField {
                    id: customLimitField
                    objectName: "terminalHistoryCustomField"
                    Layout.preferredWidth: 130
                    placeholderText: "10000"
                    validator: IntValidator { bottom: 100; top: 1000000 }
                    onEditingFinished: page.applyCustomLimit()

                    Binding {
                        target: customLimitField
                        property: "text"
                        value: page.currentMaxEntries > 0 ? String(page.currentMaxEntries) : "10000"
                        when: !customLimitField.activeFocus
                    }
                }

                FluxActionButton {
                    objectName: "terminalHistoryApplyButton"
                    text: qsTr("Apply")
                    Layout.preferredHeight: 34
                    fontPixelSize: 12
                    onClicked: page.applyCustomLimit()
                }
            }
        }

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Clear history")
            description: qsTr("Forgets the commands of every repository, both saved and in open terminals.")

            FluxActionButton {
                objectName: "terminalHistoryClearAllButton"
                // Two clicks: the first arms the button, the second clears
                text: page.clearArmed ? qsTr("Click again to clear") : qsTr("Clear all history")
                Layout.preferredHeight: 34
                fontPixelSize: 12
                enabled: page.terminalVm !== null
                onClicked: {
                    if (!page.clearArmed) {
                        page.clearArmed = true;
                        disarmTimer.restart();
                        return;
                    }
                    disarmTimer.stop();
                    page.clearArmed = false;
                    page.terminalVm.clearAllHistory();
                }
            }

            Timer {
                id: disarmTimer
                interval: 4000
                onTriggered: page.clearArmed = false
            }
        }
    }

    Item { Layout.fillHeight: true }
}
