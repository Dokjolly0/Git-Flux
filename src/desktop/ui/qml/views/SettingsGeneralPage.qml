import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

// General area: interface language and the default clone folder. (The tab number mode lives with the tab
// shortcuts, in the Shortcuts area.)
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
