import QtQuick
import QtQuick.Layouts
import "../themes"

// Commits area: behaviour of the commit history.
ColumnLayout {
    id: page

    readonly property FluxTheme theme: FluxTheme {}

    property var settingsVm: null

    spacing: 20

    SettingsSection {
        Layout.fillWidth: true
        title: qsTr("Multi-commit selection")

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Default view")
            description: qsTr("How changed files are listed when you select several commits, even on different branches. "
                              + "\"Total\" merges them into one list, \"By commit\" groups them per commit.")

            FluxSegmentedControl {
                options: [
                    { value: "total", label: qsTr("Total") },
                    { value: "by_commit", label: qsTr("By commit") }
                ]
                currentValue: page.settingsVm ? page.settingsVm.multiSelectViewMode : "total"
                onActivated: function (value) {
                    if (page.settingsVm) page.settingsVm.multiSelectViewMode = value;
                }
            }
        }
    }

    Item { Layout.fillHeight: true }
}
