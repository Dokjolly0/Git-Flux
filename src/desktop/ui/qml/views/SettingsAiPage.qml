import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import "../themes"

// AI settings are available while AI is enabled in Settings > General.
ColumnLayout {
    id: page

    readonly property FluxTheme theme: Theme

    property var settingsVm: null
    property var aiProviderVm: null
    property var localEngineVm: null
    // RepositoryListModel (roles id, displayName, localPath)
    property var repositoriesModel: null

    readonly property var modeOptions: [
        { value: "send_with_confirmation", label: qsTr("Send with confirmation") },
        { value: "send_without_confirmation", label: qsTr("Send without confirmation") },
        { value: "local_only", label: qsTr("Local only") },
        { value: "disabled", label: qsTr("Disabled") }
    ]

    function formatBytes(bytes) {
        if (bytes >= 1000 * 1000 * 1000)
            return qsTr("%1 GB").arg(Number(bytes / (1000 * 1000 * 1000)).toLocaleString(Qt.locale(), "f", 2));
        return qsTr("%1 MB").arg(Number(bytes / (1000 * 1000)).toLocaleString(Qt.locale(), "f", 0));
    }

    function modeDescription(mode) {
        switch (mode) {
        case "local_only":
            return qsTr("Local analysis, plus the managed local engine once it is installed. Nothing leaves this "
                + "computer, not even for a provider on localhost.");
        case "disabled":
            return qsTr("No AI action in the repository.");
        case "send_without_confirmation":
            return qsTr("Local analysis and, when you ask, sending to the provider approved here without showing the "
                + "content first. Another provider, URL or model, or a secret found by the scan, asks for "
                + "confirmation again. What was sent stays readable in the dialog.");
        default:
            return qsTr("Local analysis and, when you ask, sending to the configured provider. Before each send you "
                + "see the exact data and the destination, and you confirm it.");
        }
    }

    // repositoryId "" = the default mode. "Send without confirmation" is applied only after the dialog below.
    function requestMode(repositoryId, mode) {
        if (!page.settingsVm) return;
        if (mode === "send_without_confirmation") {
            const current = repositoryId === "" ? page.settingsVm.aiDefaultRepositoryMode
                : (page.settingsVm.aiRepositoryModes[repositoryId] || "");
            if (current === mode) return;
            unconfirmedDialog.repositoryId = repositoryId;
            unconfirmedDialog.open();
            return;
        }
        applyMode(repositoryId, mode);
    }

    function applyMode(repositoryId, mode) {
        if (repositoryId === "") page.settingsVm.aiDefaultRepositoryMode = mode;
        else page.settingsVm.setAiRepositoryMode(repositoryId, mode);
    }

    property string currentTab: "general"
    onCurrentTabChanged: tabContent.contentY = 0

    readonly property string localSummary: {
        const vm = page.localEngineVm;
        if (!vm || !vm.ready) return qsTr("Local engine: not installed");
        const mode = page.settingsVm ? page.settingsVm.aiLocalGpu : "auto";
        const device = mode === "off" || (mode === "auto" && vm.gpuFailed)
            ? "cpu" : vm.lastDevice || vm.probedDevice;
        if (device === "") return qsTr("Local engine: %1").arg(vm.modelName);
        if (device === "cpu") return qsTr("Local engine: %1 · processor").arg(vm.modelName);
        return qsTr("Local engine: %1 · GPU %2").arg(vm.modelName).arg(device);
    }

    component SummaryLink: RowLayout {
        id: link
        required property string summary
        required property string tab
        required property string linkName

        Layout.fillWidth: true

        Text {
            Layout.fillWidth: true
            text: link.summary
            color: page.theme.textSecondary
            font.pixelSize: page.theme.fontBody
            elide: Text.ElideRight
            textFormat: Text.PlainText
        }

        FluxIconButton {
            objectName: "aiSettingsLink_" + link.tab
            Layout.preferredWidth: 26
            Layout.preferredHeight: 26
            iconName: "chevron-right"
            tooltipText: link.linkName
            Accessible.name: link.linkName
            onClicked: page.currentTab = link.tab
        }
    }

    spacing: 14

    FluxSegmentedControl {
        objectName: "aiSettingsTabs"
        accessibleName: qsTr("AI settings")
        options: [
            { value: "general", label: qsTr("General") },
            { value: "repositories", label: qsTr("Repository") },
            { value: "local", label: qsTr("Local engine") },
            { value: "provider", label: qsTr("Provider") }
        ]
        currentValue: page.currentTab
        onActivated: function(value) { page.currentTab = value; }
    }

    FluxConfirmDialog {
        id: unconfirmedDialog
        objectName: "aiUnconfirmedDialog"

        property string repositoryId: ""
        readonly property string destination: page.settingsVm ? page.settingsVm.aiProviderDestination : ""

        title: qsTr("Send without confirmation")
        headerText: qsTr("Send without confirmation")
        destructive: true
        confirmEnabled: destination.length > 0
        confirmText: qsTr("Send without confirmation")
        messageText: destination.length > 0
            ? qsTr("AI actions will send diffs, file names and your note to %1 as soon as you ask, without showing them first.")
                .arg(destination)
            : qsTr("Configure a provider first: this mode is approved for one provider, URL and model.")
        detailText: destination.length > 0
            ? qsTr("Another provider, URL or model asks for confirmation again, and so does a send in which the secret "
                + "scan found something. Excluded files and the token limit still apply. What the provider keeps "
                + "depends on the provider.")
            : ""
        onConfirmed: page.applyMode(repositoryId, "send_without_confirmation")
    }

    FluxConfirmDialog {
        id: reapproveDialog
        objectName: "aiUnconfirmedReapproveDialog"
        title: qsTr("Send without confirmation")
        headerText: qsTr("Approve this provider")
        destructive: true
        confirmText: qsTr("Approve")
        messageText: page.settingsVm
            ? qsTr("Repositories in Send without confirmation will send to %1 without showing the content first.")
                .arg(page.settingsVm.aiProviderDestination)
            : ""
        onConfirmed: page.settingsVm.approveAiUnconfirmedDestination()
    }

    Flickable {
        id: tabContent
        objectName: "aiSettingsContent"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        contentWidth: width
        contentHeight: tabSections.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height
        ScrollBar.vertical: FluxScrollBar {}

        ColumnLayout {
            id: tabSections
            width: parent.width - 10
            spacing: 0

            SettingsSection {
                objectName: "aiGeneralSettings"
                Layout.fillWidth: true
                visible: page.currentTab === "general"

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    FluxCheckBox {
                        objectName: "aiQuickGenerateCheck"
                        text: qsTr("Generate without preview")
                        checked: !!page.settingsVm && page.settingsVm.aiQuickGenerate
                        enabled: !!page.settingsVm
                        onToggled: page.settingsVm.aiQuickGenerate = checked
                    }

                    Text {
                        Layout.fillWidth: true
                        text: qsTr("Quick local generation reads the selected excerpts in one pass. Open the preview to analyze large changes in parts. "
                            + "The preview still opens when a provider requires confirmation, the secret scan blocks a send, or no engine is available.")
                        color: page.theme.textSecondary
                        font.pixelSize: page.theme.fontCaption
                        wrapMode: Text.WordWrap
                    }
                }

                SummaryLink {
                    summary: page.localSummary
                    tab: "local"
                    linkName: qsTr("Local engine")
                }

                SummaryLink {
                    summary: page.settingsVm && page.settingsVm.aiProviderDestination.length > 0
                        ? qsTr("Provider: %1").arg(page.settingsVm.aiProviderDestination) : qsTr("Provider: not configured")
                    tab: "provider"
                    linkName: qsTr("Provider")
                }
            }

            ColumnLayout {
                objectName: "aiRepositoriesSettings"
                Layout.fillWidth: true
                visible: page.currentTab === "repositories"
                spacing: 14

                SettingsSection {
                    Layout.fillWidth: true
                    title: qsTr("Repositories")
                    objectName: "aiRepositorySettings"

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

                        FluxComboBox {
                            objectName: "aiDefaultModeControl"
                            accessibleName: qsTr("Default mode")
                            options: page.modeOptions
                            currentValue: page.settingsVm ? page.settingsVm.aiDefaultRepositoryMode : ""
                            onActivated: function (value) { page.requestMode("", value); }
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

                            FluxComboBox {
                                objectName: "aiRepositoryMode_" + repositoryRow.repositoryId
                                // "" = follows the default mode
                                accessibleName: qsTr("Mode for %1").arg(repositoryRow.model.displayName)
                                options: [{ value: "", label: qsTr("Default") }].concat(page.modeOptions)
                                currentValue: repositoryRow.exceptionMode
                                onActivated: function (value) { page.requestMode(repositoryRow.repositoryId, value); }
                            }

                            Text {
                                Layout.fillWidth: true
                                text: page.modeDescription(repositoryRow.exceptionMode || (page.settingsVm ? page.settingsVm.aiDefaultRepositoryMode : ""))
                                color: page.theme.textSecondary
                                font.pixelSize: page.theme.fontCaption
                                wrapMode: Text.WordWrap
                            }
                        }
                    }
                }

                // The provider changed since "Send without confirmation" was approved: every send asks again until approved
                SettingsSection {
                    objectName: "aiUnconfirmedSuspended"
                    Layout.fillWidth: true
                    title: qsTr("Send without confirmation")
                    visible: page.settingsVm !== null && page.settingsVm.aiUsesSendWithoutConfirmation

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Text {
                            objectName: "aiUnconfirmedStatus"
                            Layout.fillWidth: true
                            text: !page.settingsVm ? ""
                                : page.settingsVm.aiUnconfirmedDestinationActive
                                    ? qsTr("Approved for %1. Sends to it from repositories in this mode skip the confirmation.")
                                        .arg(page.settingsVm.aiProviderDestination)
                                : page.settingsVm.aiProviderDestination.length > 0
                                    ? qsTr("The provider changed since you approved it: sends to %1 ask for confirmation until you approve it.")
                                        .arg(page.settingsVm.aiProviderDestination)
                                    : qsTr("No provider is configured: nothing is sent.")
                            color: page.settingsVm && page.settingsVm.aiUnconfirmedDestinationActive
                                ? page.theme.textSecondary : page.theme.warningText
                            font.pixelSize: page.theme.fontCaption
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                        }

                        FluxActionButton {
                            objectName: "aiUnconfirmedApprove"
                            text: qsTr("Approve this provider")
                            visible: page.settingsVm !== null && !page.settingsVm.aiUnconfirmedDestinationActive
                                && page.settingsVm.aiProviderDestination.length > 0
                            onClicked: reapproveDialog.open()
                        }
                    }
                }
            }

            ColumnLayout {
                id: localSection
                objectName: "aiLocalSettings"
                Layout.fillWidth: true
                visible: page.currentTab === "local" && vm !== null
                spacing: 14

                readonly property var vm: page.localEngineVm
                readonly property bool busy: vm !== null && vm.installing.length > 0
                onVmChanged: if (vm) vm.probeDevice()

                Text {
                    objectName: "aiLocalIntro"
                    Layout.fillWidth: true
                    text: qsTr("Generates commit messages on this computer, also in Local only repositories. Nothing is "
                        + "sent anywhere: the model runs in a separate process that GitFlux starts for each request and "
                        + "closes afterwards. It works offline once installed.")
                    color: page.theme.textMuted
                    font.pixelSize: page.theme.fontCaption
                    wrapMode: Text.WordWrap
                    textFormat: Text.PlainText
                }

                SettingsSection {
                    Layout.fillWidth: true
                    title: qsTr("Engine")

                    Text {
                        objectName: "aiLocalWorkerStatus"
                        Layout.fillWidth: true
                        text: {
                            const vm = localSection.vm;
                            if (!vm) return "";
                            switch (vm.workerState) {
                            case "custom": return qsTr("Engine: your gf_llm_worker (%1)").arg(vm.workerPath);
                            case "installed": return qsTr("Engine: installed");
                            case "outdated": return qsTr("Engine: an update is available. It adds the GPU; until then the installed version runs on the processor.");
                            default:
                                return vm.managedWorkerAvailable ? qsTr("Engine: not installed")
                                    : qsTr("Engine: no managed build for this system yet. Choose a gf_llm_worker file.");
                            }
                        }
                        color: page.theme.textPrimary
                        font.pixelSize: page.theme.fontBody
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        FluxActionButton {
                            objectName: "aiLocalInstallWorker"
                            text: localSection.vm && localSection.vm.workerState === "outdated" ? qsTr("Update engine") : qsTr("Install engine")
                            visible: localSection.vm && (localSection.vm.workerState === "missing" || localSection.vm.workerState === "outdated")
                                && localSection.vm.managedWorkerAvailable
                            enabled: !localSection.busy
                            onClicked: localSection.vm.installWorker()
                        }

                        FluxActionButton {
                            objectName: "aiLocalChooseWorker"
                            text: qsTr("Choose file...")
                            tooltipText: qsTr("Use a gf_llm_worker you built yourself instead of the managed one.")
                            enabled: !localSection.busy
                            onClicked: workerDialog.open()
                        }

                        FluxActionButton {
                            objectName: "aiLocalResetWorker"
                            text: qsTr("Use managed")
                            visible: localSection.vm && localSection.vm.workerState === "custom"
                            enabled: !localSection.busy
                            onClicked: workerError.text = page.settingsVm.setAiLocalWorkerPath("")
                        }

                        FluxActionButton {
                            objectName: "aiLocalRemoveWorker"
                            text: qsTr("Remove engine")
                            visible: localSection.vm && (localSection.vm.workerState === "installed" || localSection.vm.workerState === "outdated")
                            enabled: !localSection.busy
                            onClicked: localSection.vm.removeWorker()
                        }
                        Item { Layout.fillWidth: true }
                    }

                    Text {
                        id: workerError
                        objectName: "aiLocalWorkerError"
                        Layout.fillWidth: true
                        visible: text.length > 0
                        color: page.theme.dangerText
                        font.pixelSize: page.theme.fontCaption
                        wrapMode: Text.WordWrap
                        textFormat: Text.PlainText
                    }
                }

                SettingsSection {
                    Layout.fillWidth: true
                    title: qsTr("Model")

                    Text {
                        objectName: "aiLocalModelStatus"
                        Layout.fillWidth: true
                        text: {
                            const vm = localSection.vm;
                            if (!vm) return "";
                            const facts = qsTr("%1 · %2").arg(vm.modelName).arg(vm.modelLicense);
                            switch (vm.modelState) {
                            case "installed": return qsTr("Model: installed. %1").arg(facts);
                            case "partial": return qsTr("Model: download interrupted at %1. %2").arg(page.formatBytes(vm.partialBytes)).arg(facts);
                            default: return qsTr("Model: not installed. %1").arg(facts);
                            }
                        }
                        color: page.theme.textPrimary
                        font.pixelSize: page.theme.fontBody
                        wrapMode: Text.WordWrap
                        textFormat: Text.PlainText
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        FluxActionButton {
                            objectName: "aiLocalInstallModel"
                            text: localSection.vm && localSection.vm.modelState === "partial" ? qsTr("Resume download") : qsTr("Download model")
                            tooltipText: qsTr("Downloads the weights from Hugging Face at a pinned revision and checks their SHA-256.")
                            visible: localSection.vm && localSection.vm.modelState !== "installed"
                            enabled: !localSection.busy
                            onClicked: localSection.vm.installModel()
                        }

                        FluxActionButton {
                            objectName: "aiLocalRemoveModel"
                            text: qsTr("Remove model")
                            visible: localSection.vm && localSection.vm.modelState !== "missing"
                            enabled: !localSection.busy
                            onClicked: localSection.vm.removeModel()
                        }
                        Item { Layout.fillWidth: true }
                    }
                }

                SettingsSection {
                    Layout.fillWidth: true
                    visible: localSection.busy || (localSection.vm && localSection.vm.error.length > 0)

                    // Progress of the running install
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        visible: localSection.busy

                        ProgressBar {
                            objectName: "aiLocalProgress"
                            Accessible.name: localSection.vm && localSection.vm.verifying ? qsTr("Checking the download") : qsTr("Download progress")
                            Layout.fillWidth: true
                            implicitHeight: 6
                            indeterminate: !localSection.vm || localSection.vm.totalBytes <= 0 || localSection.vm.verifying
                            value: localSection.vm && localSection.vm.totalBytes > 0
                                ? localSection.vm.receivedBytes / localSection.vm.totalBytes : 0
                        }

                        Text {
                            objectName: "aiLocalProgressText"
                            text: {
                                const vm = localSection.vm;
                                if (!vm) return "";
                                if (vm.verifying) return qsTr("Checking...");
                                return qsTr("%1 of %2").arg(page.formatBytes(vm.receivedBytes)).arg(page.formatBytes(vm.totalBytes));
                            }
                            color: page.theme.textMuted
                            font.pixelSize: page.theme.fontCaption
                        }

                        FluxActionButton {
                            objectName: "aiLocalCancel"
                            text: qsTr("Cancel")
                            onClicked: localSection.vm.cancelInstall()
                        }
                    }

                    Text {
                        objectName: "aiLocalError"
                        Accessible.role: Accessible.AlertMessage
                        Accessible.name: text
                        Layout.fillWidth: true
                        visible: text.length > 0
                        text: localSection.vm ? localSection.vm.error : ""
                        color: page.theme.dangerText
                        font.pixelSize: page.theme.fontCaption
                        wrapMode: Text.WordWrap
                        textFormat: Text.PlainText
                    }
                }

                SettingsSection {
                    Layout.fillWidth: true
                    title: qsTr("Local models")

                    Repeater {
                        model: localSection.vm ? localSection.vm.models : []

                        delegate: FluxActionButton {
                            id: modelCard
                            required property var modelData
                            readonly property bool selected: !!localSection.vm && modelData.id === localSection.vm.modelId
                            readonly property bool recommended: modelData.suggested && !!localSection.vm && localSection.vm.probedDevice.length > 0

                            objectName: "aiLocalModel_" + modelData.id
                            Layout.fillWidth: true
                            enabled: !localSection.busy
                            text: modelData.name
                            topPadding: 8
                            bottomPadding: 8
                            baseColor: selected ? page.theme.infoBg : page.theme.inputBg
                            baseBorderColor: selected ? page.theme.info : page.theme.border
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: text
                            Accessible.checkable: true
                            Accessible.checked: selected
                            Accessible.description: recommended ? recommendation.text : ""
                            onClicked: localSection.vm.chooseModel(modelData.id)

                            contentItem: ColumnLayout {
                                spacing: 3

                                Text {
                                    Layout.fillWidth: true
                                    text: modelCard.text
                                    font.pixelSize: page.theme.fontBody
                                    font.bold: true
                                    color: page.theme.textPrimary
                                    elide: Text.ElideRight
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: qsTr("%1 download · about %2 of memory")
                                        .arg(page.formatBytes(modelCard.modelData.bytes)).arg(page.formatBytes(modelCard.modelData.memoryBytes))
                                    font.pixelSize: page.theme.fontCaption
                                    color: page.theme.textSecondary
                                    wrapMode: Text.WordWrap
                                }

                                Text {
                                    id: recommendation
                                    Layout.fillWidth: true
                                    visible: modelCard.recommended
                                    text: qsTr("Recommended for this computer")
                                    font.pixelSize: page.theme.fontCaption
                                    color: page.theme.successText
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }
                    }

                    Text {
                        objectName: "aiLocalModelAdvice"
                        Layout.fillWidth: true
                        text: {
                            const vm = localSection.vm;
                            const current = vm ? vm.models.find(m => m.id === vm.modelId) : null;
                            if (!current) return "";
                            return current.recommendedWithGpu
                                ? qsTr("Writes clearly better messages. Needs a GPU with about %1 of free memory: on the processor a large change takes several minutes.")
                                    .arg(page.formatBytes(current.gpuMemoryBytes))
                                : qsTr("Runs on any computer: about a minute per message on the processor, seconds on a GPU. With a GPU, %1 writes better messages.")
                                    .arg(vm.models.filter(m => m.recommendedWithGpu).map(m => m.name).join(", "));
                        }
                        color: page.theme.textSecondary
                        font.pixelSize: page.theme.fontCaption
                        wrapMode: Text.WordWrap
                        textFormat: Text.PlainText
                    }
                }

                SettingsSection {
                    Layout.fillWidth: true
                    title: qsTr("Acceleration")

                    // Acceleration (task 7.9): a GPU through Vulkan (Metal on a Mac), the processor otherwise
                    FluxSegmentedControl {
                        objectName: "aiLocalGpuControl"
                        accessibleName: qsTr("Acceleration")
                        options: [
                            { value: "auto", label: qsTr("Automatic") },
                            { value: "off", label: qsTr("Processor only") },
                            { value: "on", label: qsTr("Always the GPU") }
                        ]
                        currentValue: page.settingsVm ? page.settingsVm.aiLocalGpu : "auto"
                        onActivated: function (value) { page.settingsVm.setAiLocalGpu(value); }
                    }
                    Text {
                        objectName: "aiLocalGpuStatus"
                        Layout.fillWidth: true
                        text: {
                            const vm = localSection.vm;
                            const mode = page.settingsVm ? page.settingsVm.aiLocalGpu : "auto";
                            const device = vm ? vm.lastDevice : "";
                            const last = device === "" ? ""
                                : device === "cpu" ? qsTr("Last run: processor.") : qsTr("Last run: GPU %1.").arg(device);
                            if (vm && vm.gpuFailed && mode === "auto")
                                return qsTr("The GPU failed in this session: the processor answers until you change this setting or restart GitFlux.");
                            switch (mode) {
                            case "off": return qsTr("The model always runs on the processor.") + (last ? " " + last : "");
                            case "on": return qsTr("The model always runs on the GPU: without one, or without enough free memory, generation fails.") + (last ? " " + last : "");
                            }
                            return qsTr("Uses a dedicated GPU when it has the memory for the model, the processor otherwise.") + (last ? " " + last : "");
                        }
                        color: page.theme.textSecondary
                        font.pixelSize: page.theme.fontCaption
                        wrapMode: Text.WordWrap
                        textFormat: Text.PlainText
                    }
                }

                FileDialog {
                    id: workerDialog
                    title: qsTr("Select gf_llm_worker")
                    onAccepted: workerError.text = page.settingsVm.setAiLocalWorkerPath(selectedFile.toString())
                }
            }

            // An OpenAI compatible endpoint (a cloud service or a server on this computer: Ollama, llama.cpp,
            // LM Studio...) or the native API of OpenAI, Gemini or Anthropic
            SettingsSection {
                Layout.fillWidth: true
                objectName: "aiProviderSettings"
                visible: page.currentTab === "provider"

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

                    FluxComboBox {
                        objectName: "aiProviderKind"
                        accessibleName: qsTr("Provider")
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
                            Accessible.name: qsTr("Base URL")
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
                            Accessible.name: qsTr("Model")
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
                            Accessible.name: qsTr("API key")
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
                            Accessible.role: page.aiProviderVm && page.aiProviderVm.statusOk ? Accessible.StaticText : Accessible.AlertMessage
                            Accessible.name: text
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
    }
}
