import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

// AI area, created only while AI is enabled (SettingsModal): which AI actions each repository allows. The modes
// only decide whether an action is offered; every send to a provider still asks for confirmation.
ColumnLayout {
    id: page

    readonly property FluxTheme theme: Theme

    property var settingsVm: null
    // RepositoryListModel (roles id, displayName, localPath)
    property var repositoriesModel: null

    readonly property var modeOptions: [
        { value: "send_with_confirmation", label: qsTr("Send with confirmation") },
        { value: "local_only", label: qsTr("Local only") },
        { value: "disabled", label: qsTr("Disabled") }
    ]

    function modeDescription(mode) {
        switch (mode) {
        case "local_only":
            return qsTr("Local analysis, plus the managed local engine once it is installed. Nothing leaves this "
                + "computer, not even for a provider on localhost.");
        case "disabled":
            return qsTr("No AI action in the repository.");
        default:
            return qsTr("Local analysis and, when you ask, sending to the configured provider. Before each send you "
                + "see the exact data and the destination, and you confirm it.");
        }
    }

    spacing: 20

    SettingsSection {
        Layout.fillWidth: true
        title: qsTr("Repositories")

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                Layout.fillWidth: true
                text: qsTr("Default mode")
                color: page.theme.textPrimary
                font.pixelSize: page.theme.fontBody
                font.bold: true
            }

            Text {
                Layout.fillWidth: true
                text: qsTr("Applies to every repository without an exception below.")
                color: page.theme.textMuted
                font.pixelSize: page.theme.fontCaption
                wrapMode: Text.WordWrap
            }

            FluxSegmentedControl {
                objectName: "aiDefaultModeControl"
                options: page.modeOptions
                currentValue: page.settingsVm ? page.settingsVm.aiDefaultRepositoryMode : ""
                onActivated: function (value) {
                    if (page.settingsVm) page.settingsVm.aiDefaultRepositoryMode = value;
                }
            }

            Text {
                objectName: "aiDefaultModeDescription"
                Layout.fillWidth: true
                text: page.modeDescription(page.settingsVm ? page.settingsVm.aiDefaultRepositoryMode : "")
                color: page.theme.textSecondary
                font.pixelSize: page.theme.fontCaption
                wrapMode: Text.WordWrap
            }
        }
    }

    SettingsSection {
        Layout.fillWidth: true
        title: qsTr("Exceptions")

        Text {
            Layout.fillWidth: true
            visible: !page.repositoriesModel || repositoryRepeater.count === 0
            text: qsTr("No repositories yet. Add one from the Home to set its own mode.")
            color: page.theme.textMuted
            font.pixelSize: page.theme.fontCaption
            wrapMode: Text.WordWrap
        }

        Repeater {
            id: repositoryRepeater
            model: page.repositoriesModel

            delegate: ColumnLayout {
                id: repositoryRow

                required property var model
                readonly property string repositoryId: repositoryRow.model.id
                readonly property string exceptionMode: page.settingsVm
                    ? (page.settingsVm.aiRepositoryModes[repositoryRow.repositoryId] || "") : ""

                objectName: "aiRepositoryRow_" + repositoryRow.repositoryId
                Layout.fillWidth: true
                spacing: 6

                Text {
                    Layout.fillWidth: true
                    text: repositoryRow.model.displayName
                    color: page.theme.textPrimary
                    font.pixelSize: page.theme.fontBody
                    font.bold: true
                    elide: Text.ElideRight
                }

                Text {
                    Layout.fillWidth: true
                    text: repositoryRow.model.localPath
                    color: page.theme.textMuted
                    font.pixelSize: page.theme.fontCaption
                    elide: Text.ElideMiddle
                }

                FluxSegmentedControl {
                    // "" = follows the default mode
                    options: [{ value: "", label: qsTr("Default") }].concat(page.modeOptions)
                    currentValue: repositoryRow.exceptionMode
                    onActivated: function (value) {
                        if (page.settingsVm) page.settingsVm.setAiRepositoryMode(repositoryRow.repositoryId, value);
                    }
                }
            }
        }
    }

    Item { Layout.fillHeight: true }
}
