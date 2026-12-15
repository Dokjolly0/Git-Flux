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
    property var aiProviderVm: null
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

    // An OpenAI compatible endpoint (a cloud service or a server on this computer: Ollama, llama.cpp,
    // LM Studio...) or the native API of OpenAI, Gemini or Anthropic
    SettingsSection {
        Layout.fillWidth: true
        title: qsTr("Provider")

        ColumnLayout {
            id: providerSection
            Layout.fillWidth: true
            spacing: 8

            // Kind chosen in the selector; saved together with URL and model
            property string pendingKind: page.settingsVm ? page.settingsVm.aiProviderKind : "openai_compatible"

            Connections {
                target: page.settingsVm
                function onAiProviderChanged() { providerSection.pendingKind = page.settingsVm.aiProviderKind }
            }

            FluxSegmentedControl {
                objectName: "aiProviderKind"
                options: [
                    { value: "openai_compatible", label: qsTr("OpenAI compatible") },
                    { value: "openai", label: "OpenAI" },
                    { value: "gemini", label: "Gemini" },
                    { value: "anthropic", label: "Anthropic" }
                ]
                currentValue: providerSection.pendingKind
                onActivated: function(value) {
                    if (!page.settingsVm) return;
                    const previousDefault = page.settingsVm.aiProviderDefaultBaseUrl(providerSection.pendingKind);
                    const current = baseUrlField.text.trim();
                    // Propose the provider's address unless the user typed one of their own
                    if (current.length === 0 || current === previousDefault)
                        baseUrlField.text = page.settingsVm.aiProviderDefaultBaseUrl(value);
                    providerSection.pendingKind = value;
                    endpointError.text = "";
                }
            }

            Text {
                objectName: "aiProviderIntro"
                Layout.fillWidth: true
                text: {
                    switch (providerSection.pendingKind) {
                    case "openai":
                        return qsTr("OpenAI Responses API. GitFlux calls <base URL>/responses once, with "
                            + "\"store\": false and no tools. An API key is required.");
                    case "gemini":
                        return qsTr("Gemini API. GitFlux calls <base URL>/models/<model>:generateContent; the key "
                            + "travels in a header, never in the URL. An API key is required.");
                    case "anthropic":
                        return qsTr("Anthropic Messages API. GitFlux calls <base URL>/messages with an explicit "
                            + "API version. An API key is required.");
                    default:
                        return qsTr("OpenAI compatible endpoint. GitFlux calls <base URL>/chat/completions. Use https://; "
                            + "http:// is accepted only on this computer. Even a local server is treated as an external "
                            + "service: it may forward what it receives.");
                    }
                }
                color: page.theme.textMuted
                font.pixelSize: page.theme.fontCaption
                wrapMode: Text.WordWrap
                textFormat: Text.PlainText
            }

            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 10
                rowSpacing: 8

                Text {
                    text: qsTr("Base URL")
                    color: page.theme.textPrimary
                    font.pixelSize: page.theme.fontBody
                }
                FluxTextField {
                    id: baseUrlField
                    objectName: "aiProviderBaseUrl"
                    Layout.fillWidth: true
                    placeholderText: "https://api.example.com/v1"
                    text: page.settingsVm ? page.settingsVm.aiProviderBaseUrl : ""
                    onAccepted: saveEndpointButton.clicked()
                }

                Text {
                    text: qsTr("Model")
                    color: page.theme.textPrimary
                    font.pixelSize: page.theme.fontBody
                }
                FluxTextField {
                    id: modelField
                    objectName: "aiProviderModel"
                    Layout.fillWidth: true
                    placeholderText: {
                        switch (providerSection.pendingKind) {
                        case "anthropic": return qsTr("e.g. claude-opus-5-5");
                        case "openai":
                        case "gemini": return qsTr("Model id, as the provider lists it");
                        default: return qsTr("e.g. qwen3:4b");
                        }
                    }
                    text: page.settingsVm ? page.settingsVm.aiProviderModel : ""
                    onAccepted: saveEndpointButton.clicked()
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                FluxActionButton {
                    id: saveEndpointButton
                    objectName: "aiProviderSaveEndpoint"
                    text: qsTr("Save endpoint")
                    enabled: page.settingsVm
                        && (baseUrlField.text.trim() !== page.settingsVm.aiProviderBaseUrl
                            || modelField.text.trim() !== page.settingsVm.aiProviderModel
                            || providerSection.pendingKind !== page.settingsVm.aiProviderKind)
                    onClicked: endpointError.text = page.settingsVm.setAiProviderEndpoint(baseUrlField.text, modelField.text,
                                                                                           providerSection.pendingKind)
                }

                Text {
                    id: endpointError
                    objectName: "aiProviderEndpointError"
                    Layout.fillWidth: true
                    color: page.theme.dangerText
                    font.pixelSize: page.theme.fontCaption
                    wrapMode: Text.WordWrap
                    visible: text.length > 0
                }
            }

            Text {
                Layout.fillWidth: true
                Layout.topMargin: 6
                text: page.settingsVm && page.settingsVm.aiProviderHasKey
                    ? qsTr("An API key is saved, encrypted, for this URL. Changing the URL removes it.")
                    : (page.settingsVm && page.settingsVm.aiProviderKind !== "openai_compatible"
                        ? qsTr("No API key saved. This provider needs one.")
                        : qsTr("No API key saved. Leave it empty for local servers without authentication."))
                color: page.theme.textSecondary
                font.pixelSize: page.theme.fontCaption
                wrapMode: Text.WordWrap
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                FluxTextField {
                    id: keyField
                    objectName: "aiProviderKey"
                    Layout.fillWidth: true
                    echoMode: TextInput.Password
                    placeholderText: qsTr("API key")
                    enabled: page.settingsVm && page.settingsVm.aiProviderBaseUrl.length > 0
                    onAccepted: saveKeyButton.clicked()
                }

                FluxActionButton {
                    id: saveKeyButton
                    objectName: "aiProviderSaveKey"
                    text: qsTr("Save key")
                    enabled: page.aiProviderVm && !page.aiProviderVm.isBusy && keyField.text.trim().length > 0
                        && page.settingsVm && page.settingsVm.aiProviderBaseUrl.length > 0
                    onClicked: {
                        if (page.aiProviderVm.saveKey(keyField.text)) keyField.text = "";
                    }
                }

                FluxActionButton {
                    objectName: "aiProviderRemoveKey"
                    text: qsTr("Remove key")
                    visible: page.settingsVm && page.settingsVm.aiProviderHasKey
                    enabled: page.aiProviderVm && !page.aiProviderVm.isBusy
                    onClicked: page.aiProviderVm.removeKey()
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                FluxActionButton {
                    objectName: "aiProviderTest"
                    text: page.aiProviderVm && page.aiProviderVm.isBusy ? qsTr("Working...") : qsTr("Test connection")
                    tooltipText: qsTr("Sends a short fixed question, with no repository data. The provider may charge for it.")
                    enabled: page.aiProviderVm && !page.aiProviderVm.isBusy && page.settingsVm
                        && page.settingsVm.aiProviderBaseUrl.length > 0 && page.settingsVm.aiProviderModel.length > 0
                    onClicked: page.aiProviderVm.testConnection()
                }

                Text {
                    objectName: "aiProviderStatus"
                    Layout.fillWidth: true
                    text: page.aiProviderVm ? page.aiProviderVm.statusText : ""
                    color: page.aiProviderVm && page.aiProviderVm.statusOk ? page.theme.successText : page.theme.dangerText
                    font.pixelSize: page.theme.fontCaption
                    wrapMode: Text.WordWrap
                    textFormat: Text.PlainText
                }
            }
        }
    }
}
