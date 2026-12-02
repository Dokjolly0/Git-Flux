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
            title: qsTr("Selection scope")
            description: qsTr("Which commits can be selected together in the history graph. "
                              + "\"Single branch\" only allows commits on the same line (--first-parent) of one branch; "
                              + "\"Cross-branch\" also lets you select and compare commits of different branches. "
                              + "You can still toggle it from the selection banner.")

            FluxSegmentedControl {
                options: [
                    { value: "single_branch", label: qsTr("Single branch") },
                    { value: "cross_branch", label: qsTr("Cross-branch") }
                ]
                currentValue: page.settingsVm ? page.settingsVm.multiSelectScope : "single_branch"
                onActivated: function (value) {
                    if (page.settingsVm) page.settingsVm.multiSelectScope = value;
                }
            }
        }
    }

    Item { Layout.fillHeight: true }
}
