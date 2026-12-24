import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

// General area: interface language, what opens at startup, the default clone folder and the AI switch. (The tab
// number mode lives with the tab shortcuts, in the Shortcuts area.)
ColumnLayout {
    id: page

    readonly property FluxTheme theme: Theme

    property var settingsVm: null

    property bool customAutoFetchIntervalExpanded: false
    readonly property string currentAutoFetchScope: page.settingsVm ? page.settingsVm.autoFetchScope : "off"
    readonly property int currentAutoFetchInterval: page.settingsVm ? page.settingsVm.autoFetchIntervalMinutes : 5
    readonly property var autoFetchIntervalPresets: [1, 5, 10, 15, 30]
    readonly property bool isAutoFetchIntervalPreset: autoFetchIntervalPresets.indexOf(currentAutoFetchInterval) >= 0
    readonly property bool showingCustomAutoFetchInterval: customAutoFetchIntervalExpanded || !isAutoFetchIntervalPreset
    readonly property string selectedAutoFetchIntervalMode: showingCustomAutoFetchInterval
        ? "custom"
        : String(currentAutoFetchInterval)

    function applyCustomAutoFetchInterval() {
        if (!page.settingsVm) return;
        const parsed = parseInt(customAutoFetchIntervalField.text.trim(), 10);
        if (isNaN(parsed)) {
            customAutoFetchIntervalField.text = String(page.currentAutoFetchInterval);
            return;
        }
        const clamped = Math.max(1, Math.min(1440, parsed));
        page.settingsVm.autoFetchIntervalMinutes = clamped;
        customAutoFetchIntervalField.text = String(clamped);
        page.customAutoFetchIntervalExpanded = (page.autoFetchIntervalPresets.indexOf(clamped) < 0);
    }

    spacing: 20

    SettingsSection {
        Layout.fillWidth: true
        title: qsTr("Language")

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Interface language")
            description: qsTr("The language is applied immediately, no restart needed.")

            FluxSegmentedControl {
                options: page.settingsVm
                    ? page.settingsVm.availableLanguages.map(function (l) { return { value: l.code, label: l.name }; })
                    : []
                currentValue: page.settingsVm ? page.settingsVm.language : ""
                onActivated: function (value) {
                    if (page.settingsVm) page.settingsVm.language = value;
                }
            }
        }
    }

    SettingsSection {
        Layout.fillWidth: true
        title: qsTr("Startup")

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Reopen last session")
            description: qsTr("At startup, reopen the tabs that were open when Git Flux was closed. Otherwise it starts from the Home.")

            FluxCheckBox {
                objectName: "restoreLastSessionCheck"
                text: qsTr("Enabled")
                checked: page.settingsVm ? page.settingsVm.restoreLastSession : true
                onToggled: if (page.settingsVm) page.settingsVm.restoreLastSession = checked
            }
        }
    }

    SettingsSection {
        Layout.fillWidth: true
        title: qsTr("Repositories")

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Default clone folder")
            description: qsTr("Parent folder suggested when cloning a repository. It follows the last folder you used.")
            controlWidth: 360

            FluxTextField {
                id: cloneFolderField
                Layout.fillWidth: true
                placeholderText: qsTr("Choose a folder...")
                onEditingFinished: {
                    if (page.settingsVm) page.settingsVm.cloneDefaultParentFolder = text;
                }

                // Keep the field in sync with the setting without breaking the binding while typing.
                Binding {
                    target: cloneFolderField
                    property: "text"
                    value: page.settingsVm ? page.settingsVm.cloneDefaultParentFolder : ""
                    when: !cloneFolderField.activeFocus
                }
            }

            FluxActionButton {
                text: qsTr("Browse...")
                Layout.preferredHeight: 36
                fontPixelSize: 12
                onClicked: cloneFolderDialog.open()
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 10

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Automatic background fetch")
                    color: page.theme.textPrimary
                    font.pixelSize: page.theme.fontBody
                    font.bold: true
                    elide: Text.ElideRight
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Periodically runs a silent fetch in the background to keep remote branches and ahead/behind indicators up to date.")
                    color: page.theme.textMuted
                    font.pixelSize: page.theme.fontCaption
                    wrapMode: Text.WordWrap
                }
            }

            FluxSegmentedControl {
                objectName: "autoFetchScopeControl"
                options: [
                    { value: "off", label: qsTr("Off") },
                    { value: "active_repository", label: qsTr("Active repository") },
                    { value: "open_tabs", label: qsTr("Open tabs") },
                    { value: "all_managed", label: qsTr("All managed") }
                ]
                currentValue: page.currentAutoFetchScope
                onActivated: function (value) {
                    if (page.settingsVm) page.settingsVm.autoFetchScope = value;
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: page.currentAutoFetchScope !== "off"
            spacing: 10

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Auto-fetch interval")
                    color: page.theme.textPrimary
                    font.pixelSize: page.theme.fontBody
                    font.bold: true
                    elide: Text.ElideRight
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("How often each repository is fetched in the background. Busy repositories are skipped until the next check.")
                    color: page.theme.textMuted
                    font.pixelSize: page.theme.fontCaption
                    wrapMode: Text.WordWrap
                }
            }

            FluxSegmentedControl {
                objectName: "autoFetchIntervalControl"
                options: [
                    { value: "1", label: qsTr("1 min") },
                    { value: "5", label: qsTr("5 min") },
                    { value: "10", label: qsTr("10 min") },
                    { value: "15", label: qsTr("15 min") },
                    { value: "30", label: qsTr("30 min") },
                    { value: "custom", label: qsTr("Custom") }
                ]
                currentValue: page.selectedAutoFetchIntervalMode
                onActivated: function (value) {
                    if (value === "custom") {
                        page.customAutoFetchIntervalExpanded = true;
                        if (customAutoFetchIntervalField.text.trim().length === 0) {
                            customAutoFetchIntervalField.text = String(page.currentAutoFetchInterval);
                        }
                        customAutoFetchIntervalField.forceActiveFocus();
                        customAutoFetchIntervalField.selectAll();
                        return;
                    }
                    page.customAutoFetchIntervalExpanded = false;
                    if (page.settingsVm) {
                        page.settingsVm.autoFetchIntervalMinutes = parseInt(value, 10);
                    }
                }
            }

            SettingsRow {
                Layout.fillWidth: true
                visible: page.showingCustomAutoFetchInterval
                title: qsTr("Custom interval (minutes)")
                description: qsTr("Allowed range: 1 – 1,440 minutes (24 hours).")

                FluxTextField {
                    id: customAutoFetchIntervalField
                    objectName: "autoFetchCustomIntervalField"
                    Layout.preferredWidth: 110
                    placeholderText: "5"
                    validator: IntValidator { bottom: 1; top: 1440 }
                    onEditingFinished: page.applyCustomAutoFetchInterval()

                    Binding {
                        target: customAutoFetchIntervalField
                        property: "text"
                        value: String(page.currentAutoFetchInterval)
                        when: !customAutoFetchIntervalField.activeFocus
                    }
                }

                FluxActionButton {
                    objectName: "autoFetchCustomIntervalApplyButton"
                    text: qsTr("Apply")
                    Layout.preferredHeight: 34
                    fontPixelSize: 12
                    onClicked: page.applyCustomAutoFetchInterval()
                }
            }
        }
    }

    // The only AI control shown while AI is off: everything else appears in its own area once enabled
    SettingsSection {
        Layout.fillWidth: true
        title: qsTr("AI assistance")

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Enable AI features")
            description: qsTr("Adds the AI settings and, where useful, actions such as suggesting a commit message. "
                + "Nothing runs until you ask, and no data is sent without your confirmation. "
                + "While off, Git Flux does no AI work at all.")

            FluxCheckBox {
                objectName: "aiEnabledCheck"
                text: qsTr("Enabled")
                checked: page.settingsVm ? page.settingsVm.aiEnabled : false
                onToggled: if (page.settingsVm) page.settingsVm.aiEnabled = checked
            }
        }
    }

    Item { Layout.fillHeight: true }

    FolderDialog {
        id: cloneFolderDialog
        title: qsTr("Select the default clone folder")
        currentFolder: page.settingsVm ? UiUtils.localPathToUrl(page.settingsVm.cloneDefaultParentFolder) : ""
        onAccepted: {
            if (page.settingsVm) page.settingsVm.cloneDefaultParentFolder = UiUtils.urlToLocalPath(selectedFolder);
        }
    }
}
