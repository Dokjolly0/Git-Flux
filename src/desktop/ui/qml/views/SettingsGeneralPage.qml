import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

// General area: interface language, the default clone folder and the tab number mode.
ColumnLayout {
    id: page

    readonly property FluxTheme theme: FluxTheme {}

    property var settingsVm: null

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
    }

    SettingsSection {
        Layout.fillWidth: true
        title: qsTr("Tabs")

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Multi-digit tab numbers")
            description: qsTr("Off: Ctrl+1 to Ctrl+8 open the tab at that position and Ctrl+9 the last one. On: Ctrl+digits type the tab number, also beyond 9 (Ctrl+1, Ctrl+2 = tab 12).")

            FluxCheckBox {
                objectName: "multiDigitTabNumbersCheck"
                text: qsTr("Enabled")
                checked: page.settingsVm ? page.settingsVm.multiDigitTabNumbers : false
                onToggled: if (page.settingsVm) page.settingsVm.multiDigitTabNumbers = checked
            }
        }

        SettingsRow {
            Layout.fillWidth: true
            visible: page.settingsVm ? page.settingsVm.multiDigitTabNumbers : false
            title: qsTr("Wait for the second digit")
            description: qsTr("Only when a digit can start a valid number (e.g. Ctrl+1 with 12 tabs open); otherwise the tab opens at once.")
            controlWidth: 360

            FluxSegmentedControl {
                objectName: "tabNumberDelaySelector"
                options: [250, 400, 600, 800, 1000].map(function (ms) { return { value: String(ms), label: qsTr("%1 ms").arg(ms) }; })
                currentValue: page.settingsVm ? String(page.settingsVm.tabNumberDelayMs) : "400"
                onActivated: function (value) {
                    if (page.settingsVm) page.settingsVm.tabNumberDelayMs = Number(value);
                }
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
