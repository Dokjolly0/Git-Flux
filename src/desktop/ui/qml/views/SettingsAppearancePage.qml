import QtQuick
import QtQuick.Layouts
import "../themes"

// Appearance area: colour theme and which sections the Home hub shows.
ColumnLayout {
    id: page

    readonly property FluxTheme theme: FluxTheme {}

    property var settingsVm: null

    spacing: 20

    SettingsSection {
        Layout.fillWidth: true
        title: qsTr("Theme")

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Color theme")
            description: qsTr("Applied immediately to the whole application.")
            controlWidth: 200

            FluxSegmentedControl {
                objectName: "themeSelector"
                options: [
                    { value: "dark", label: qsTr("Dark") },
                    { value: "light", label: qsTr("Light") }
                ]
                currentValue: page.settingsVm ? page.settingsVm.theme : "dark"
                onActivated: value => {
                    if (page.settingsVm) page.settingsVm.theme = value;
                }
            }
        }
    }

    SettingsSection {
        Layout.fillWidth: true
        title: qsTr("Home")

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Visible sections")
            description: qsTr("Choose which columns the Home screen shows. At least one must stay visible.")
            controlWidth: 200

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6

                FluxCheckBox {
                    text: qsTr("Repositories")
                    checked: page.settingsVm ? page.settingsVm.showRepositories : true
                    onToggled: if (page.settingsVm) page.settingsVm.showRepositories = checked
                }

                FluxCheckBox {
                    text: qsTr("Groups")
                    checked: page.settingsVm ? page.settingsVm.showGroups : true
                    onToggled: if (page.settingsVm) page.settingsVm.showGroups = checked
                }

                FluxCheckBox {
                    text: qsTr("Workspaces")
                    checked: page.settingsVm ? page.settingsVm.showWorkspaces : true
                    onToggled: if (page.settingsVm) page.settingsVm.showWorkspaces = checked
                }
            }
        }

        Text {
            Layout.fillWidth: true
            visible: Boolean(page.settingsVm && page.settingsVm.lastError.length > 0)
            text: page.settingsVm ? page.settingsVm.lastError : ""
            color: page.theme.danger
            font.pixelSize: page.theme.fontCaption
            wrapMode: Text.WordWrap
        }
    }

    Item { Layout.fillHeight: true }
}
