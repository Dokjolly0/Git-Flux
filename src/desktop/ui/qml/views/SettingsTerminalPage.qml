import QtQuick
import QtQuick.Layouts
import "../themes"

// Terminal area: when the integrated terminal opens, its shell, look and behaviour, and the command history.
ColumnLayout {
    id: page

    readonly property FluxTheme theme: Theme

    property var settingsVm: null
    // terminalSessionVm is a context property; injectable for tests
    property var terminalVm: typeof terminalSessionVm !== "undefined" ? terminalSessionVm : null
    property bool customLimitExpanded: false
    property bool clearArmed: false

    readonly property var limits: page.settingsVm ? page.settingsVm.terminalLimits : ({})
    // Shells the terminal detected on this computer, after "Automatic" (the first one detected)
    readonly property var shellOptions: {
        const options = [{ value: "", label: qsTr("Automatic") }];
        const shells = page.terminalVm ? page.terminalVm.availableShells : [];
        for (let i = 0; i < shells.length; ++i) {
            options.push({ value: shells[i].id, label: shells[i].displayName });
        }
        // A preferred shell that is not installed here any more stays visible (new tabs use "Automatic")
        const current = page.settingsVm ? page.settingsVm.terminalDefaultShell : "";
        if (current.length > 0 && !options.some(function (o) { return o.value === current; })) {
            options.push({ value: current, label: qsTr("%1 (not found)").arg(current) });
        }
        return options;
    }

    function limit(name, key, fallback) {
        const entry = page.limits[name];
        return entry !== undefined ? entry[key] : fallback;
    }

    // Number setting edited as text: clamped to [minimum, maximum] when editing ends, reset if not a number
    component IntSettingField: FluxTextField {
        id: field
        property int value: 0
        property int minimum: 0
        property int maximum: 0
        signal committed(int value)

        Layout.preferredWidth: 110
        // Only digits; the range is checked on commit (a validator range would block editingFinished)
        validator: IntValidator { bottom: 0 }
        onEditingFinished: {
            const parsed = parseInt(text.trim(), 10);
            if (isNaN(parsed)) {
                text = String(field.value);
                return;
            }
            const clamped = Math.max(field.minimum, Math.min(field.maximum, parsed));
            text = String(clamped);
            if (clamped !== field.value) field.committed(clamped);
        }

        Binding on text {
            value: String(field.value)
            when: !field.activeFocus
        }
    }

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
        title: qsTr("Opening")

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("At startup")
            description: qsTr("Whether the terminal is shown when GitFlux starts. \"As last time\" reopens it only "
                              + "if it was open when GitFlux was closed, maximized or not.")

            FluxSegmentedControl {
                objectName: "terminalStartupModeControl"
                options: [
                    { value: "hidden", label: qsTr("Closed") },
                    { value: "restore", label: qsTr("As last time") },
                    { value: "open", label: qsTr("Open") }
                ]
                currentValue: page.settingsVm ? page.settingsVm.terminalStartupMode : "hidden"
                onActivated: function (value) {
                    if (page.settingsVm) page.settingsVm.terminalStartupMode = value;
                }
            }
        }

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("When opening a repository")
            description: qsTr("Shows the terminal when you open a repository, group or workspace in new tabs. "
                              + "Switching between open tabs leaves it as it is.")

            FluxCheckBox {
                objectName: "terminalOpenOnRepositoryCheck"
                text: qsTr("Open the terminal")
                checked: page.settingsVm ? page.settingsVm.terminalOpenOnRepositoryOpen : false
                onToggled: if (page.settingsVm) page.settingsVm.terminalOpenOnRepositoryOpen = checked
            }
        }
    }

    SettingsSection {
        Layout.fillWidth: true
        title: qsTr("Shell")

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Default shell")
            description: qsTr("Shell of new terminal tabs. Open tabs keep theirs; the tab menu changes it for one tab.")

            FluxSegmentedControl {
                objectName: "terminalDefaultShellControl"
                options: page.shellOptions
                currentValue: page.settingsVm ? page.settingsVm.terminalDefaultShell : ""
                onActivated: function (value) {
                    if (page.settingsVm) page.settingsVm.terminalDefaultShell = value;
                }
            }
        }
    }

    SettingsSection {
        Layout.fillWidth: true
        title: qsTr("Appearance")

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Font size")
            description: qsTr("Size of the terminal output and of the command line, in pixels (%1 – %2).")
                .arg(page.limit("fontSize", "min", 9)).arg(page.limit("fontSize", "max", 20))

            IntSettingField {
                objectName: "terminalFontSizeField"
                Layout.preferredWidth: 70
                value: page.settingsVm ? page.settingsVm.terminalFontSize : 12
                minimum: page.limit("fontSize", "min", 9)
                maximum: page.limit("fontSize", "max", 20)
                onCommitted: function (value) { page.settingsVm.terminalFontSize = value; }
            }
        }
    }

    SettingsSection {
        Layout.fillWidth: true
        title: qsTr("Behaviour")

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Built-in pager")
            description: qsTr("Long output of commands such as git log, git diff or git show opens in a scrollable "
                              + "pager (q closes it) instead of filling the terminal.")

            FluxCheckBox {
                objectName: "terminalPagerEnabledCheck"
                text: qsTr("Enabled")
                checked: page.settingsVm ? page.settingsVm.terminalPagerEnabled : true
                onToggled: if (page.settingsVm) page.settingsVm.terminalPagerEnabled = checked
            }
        }

        SettingsRow {
            Layout.fillWidth: true
            enabled: page.settingsVm ? page.settingsVm.terminalPagerEnabled : true
            opacity: enabled ? 1.0 : 0.5
            title: qsTr("Open the pager after")
            description: qsTr("Lines of output past which the pager opens (%1 – %2).")
                .arg(page.limit("pagerThreshold", "min", 5)).arg(page.limit("pagerThreshold", "max", 1000))

            IntSettingField {
                objectName: "terminalPagerThresholdField"
                Layout.preferredWidth: 80
                value: page.settingsVm ? page.settingsVm.terminalPagerThreshold : 28
                minimum: page.limit("pagerThreshold", "min", 5)
                maximum: page.limit("pagerThreshold", "max", 1000)
                onCommitted: function (value) { page.settingsVm.terminalPagerThreshold = value; }
            }
        }

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Lines kept per tab")
            description: qsTr("Output lines each terminal tab keeps; the oldest are removed past it (%1 – %2).")
                .arg(page.limit("scrollbackLines", "min", 500)).arg(page.limit("scrollbackLines", "max", 100000))

            IntSettingField {
                objectName: "terminalScrollbackField"
                value: page.settingsVm ? page.settingsVm.terminalScrollbackLines : 5000
                minimum: page.limit("scrollbackLines", "min", 500)
                maximum: page.limit("scrollbackLines", "max", 100000)
                onCommitted: function (value) { page.settingsVm.terminalScrollbackLines = value; }
            }
        }

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Inline suggestions")
            description: qsTr("While you type, shows in grey the most recent matching command of the history; "
                              + "Right arrow accepts it.")

            FluxCheckBox {
                objectName: "terminalInlineSuggestionsCheck"
                text: qsTr("Enabled")
                checked: page.settingsVm ? page.settingsVm.terminalInlineSuggestions : true
                onToggled: if (page.settingsVm) page.settingsVm.terminalInlineSuggestions = checked
            }
        }

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Continue unfinished commands")
            // The backslash is an argument: lupdate drops it from the source text, which then never matches
            description: qsTr("Enter starts a new line when the command is not finished yet: a trailing %1, an "
                              + "open quote or a trailing && or |. Ctrl+Enter always runs the command.").arg("\\")

            FluxCheckBox {
                objectName: "terminalSmartEnterCheck"
                text: qsTr("Enabled")
                checked: page.settingsVm ? page.settingsVm.terminalSmartEnter : true
                onToggled: if (page.settingsVm) page.settingsVm.terminalSmartEnter = checked
            }
        }
    }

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
