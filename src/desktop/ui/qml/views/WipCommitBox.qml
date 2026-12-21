import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Rectangle {
    id: commitBox
    readonly property FluxTheme theme: Theme

    property var sessionVm: null
    property int totalFilesCount: 0
    // AiEvidencePreviewViewModel: the AI entry points exist only while AI is on and allowed for the repository
    property var aiEvidenceVm: null
    readonly property string activeRepoId: (commitBox.sessionVm && commitBox.sessionVm.activeRepoId)
        ? commitBox.sessionVm.activeRepoId : ""
    readonly property bool aiAvailable: {
        if (!commitBox.aiEvidenceVm || !commitBox.aiEvidenceVm.aiEnabled || commitBox.draftRepoPath.length === 0) return false;
        commitBox.aiPreferencesRevision; // re-evaluated when the per-repository modes change
        return commitBox.aiEvidenceVm.isAvailableFor(commitBox.activeRepoId);
    }
    property int aiPreferencesRevision: 0
    readonly property bool hasStagedFiles: !!(commitBox.sessionVm && commitBox.sessionVm.workingTree)
        && commitBox.sessionVm.workingTree.stagedCount > 0
    readonly property bool canStartAi: commitBox.aiAvailable && commitBox.hasStagedFiles && commitBox.generatingFor === ""
    readonly property bool generatingHere: commitBox.generatingFor !== "" && commitBox.generatingFor === commitBox.draftRepoPath
    readonly property string generationProgress: {
        if (!commitBox.generatingHere) return "";
        const vm = commitBox.aiEvidenceVm;
        if (vm.isBuilding) return qsTr("Preparing the context…");
        if (vm.localParts > 0) {
            if (vm.localPart > vm.localParts) return qsTr("Writing the message from the summaries…");
            if (vm.localStage === "reading")
                return qsTr("Analyzing part %1 of %2… %3%").arg(vm.localPart).arg(vm.localParts).arg(Math.round(vm.localProgress * 100));
            return qsTr("Analyzing part %1 of %2…").arg(vm.localPart).arg(vm.localParts);
        }
        switch (vm.localStage) {
        case "loading": return qsTr("Starting the local engine…");
        case "reading": return qsTr("Reading the changes… %1%").arg(Math.round(vm.localProgress * 100));
        case "writing": return qsTr("Writing the message…");
        default: return qsTr("Waiting for %1…").arg(vm.destinationText);
        }
    }
    property string generatingFor: ""
    property var generationDraft: null
    property var pendingProposals: ({})
    readonly property var pendingProposal: commitBox.pendingProposals[commitBox.draftRepoPath]
    property var generationErrors: ({})
    readonly property string generationError: commitBox.generationErrors[commitBox.draftRepoPath] || ""
    property var requestedPreview: null

    Connections {
        target: commitBox.aiEvidenceVm
        ignoreUnknownSignals: true
        function onAvailabilityChanged() { commitBox.aiPreferencesRevision++; }
        function onSendStateChanged() {
            const path = commitBox.aiEvidenceVm.busyRepositoryPath || "";
            if (path === commitBox.generatingFor) return;
            commitBox.generatingFor = path;
            commitBox.generationDraft = path ? commitBox.draftFor(path) : null;
            if (path) commitBox.setGenerationError(path, "");
        }
        // A proposal taken in the AI dialog: it changes only the chosen fields, and only the draft of the
        // repository it was generated for (the user may have switched tab meanwhile)
        function onProposalAccepted(repositoryPath, subject, body, includeBody) {
            commitBox.applyProposal(repositoryPath, subject, body, includeBody,
                                    commitBox.aiEvidenceVm.detached ? commitBox.generationDraft : null);
        }
        function onBackgroundFailed(repositoryPath, message) {
            commitBox.setGenerationError(repositoryPath, message);
        }
        function onPreviewNeeded(repositoryPath, repositoryId) {
            commitBox.requestedPreview = { path: repositoryPath, id: repositoryId };
            commitBox.showRequestedPreview();
        }
    }

    function draftFor(repositoryPath) {
        return repositoryPath === commitBox.draftRepoPath
            ? { summary: wipSummaryField.text, description: wipDescriptionField.text }
            : (commitBox.draftsByRepo[repositoryPath] || { summary: "", description: "" });
    }

    function applyProposal(repositoryPath, subject, body, includeBody, originalDraft) {
        const draft = commitBox.draftFor(repositoryPath);
        if (originalDraft && (draft.summary !== originalDraft.summary || draft.description !== originalDraft.description)) {
            commitBox.pendingProposals = Object.assign({}, commitBox.pendingProposals,
                { [repositoryPath]: { subject: subject, body: body } });
            return;
        }
        commitBox.clearPendingProposal(repositoryPath);
        if (repositoryPath === commitBox.draftRepoPath) {
            wipSummaryField.text = subject;
            if (includeBody) wipDescriptionField.text = body;
            return;
        }
        commitBox.draftsByRepo[repositoryPath] = {
            summary: subject, description: includeBody ? body : draft.description
        };
    }

    function clearPendingProposal(repositoryPath) {
        if (!commitBox.pendingProposals[repositoryPath]) return;
        const remaining = Object.assign({}, commitBox.pendingProposals);
        delete remaining[repositoryPath];
        commitBox.pendingProposals = remaining;
    }

    function setGenerationError(repositoryPath, message) {
        if (!message && !commitBox.generationErrors[repositoryPath]) return;
        const errors = Object.assign({}, commitBox.generationErrors);
        if (message) errors[repositoryPath] = message;
        else delete errors[repositoryPath];
        commitBox.generationErrors = errors;
    }

    function showRequestedPreview() {
        const request = commitBox.requestedPreview;
        if (!request || request.path !== commitBox.draftRepoPath || request.id !== commitBox.activeRepoId) return;
        commitBox.requestedPreview = null;
        const vm = commitBox.aiEvidenceVm;
        if (vm && vm.detached && !vm.busyRepositoryPath && vm.repositoryPath === request.path)
            commitBox.openAiPreview("message");
    }

    function generateAiMessage() {
        if (!commitBox.canStartAi) return false;
        commitBox.requestedPreview = null;
        if (!commitBox.aiEvidenceVm.aiQuickGenerate) return commitBox.openAiPreview("message");
        return commitBox.aiEvidenceVm.generateQuickly(commitBox.draftRepoPath, commitBox.activeRepoId,
                                                       wipSummaryField.text, wipDescriptionField.text);
    }

    function openAiPreview(task) {
        if (!commitBox.aiAvailable) return false;
        const busy = commitBox.aiEvidenceVm.busyRepositoryPath;
        if (busy && busy !== commitBox.draftRepoPath) return false;
        if (aiPreviewLoader.item && aiPreviewLoader.item.visible && !aiPreviewLoader.item.closing) return true;
        aiPreviewLoader.active = true;
        if (!aiPreviewLoader.item.openForRepository(commitBox.draftRepoPath, commitBox.activeRepoId)) {
            aiPreviewLoader.active = false;
            return false;
        }
        commitBox.aiEvidenceVm.setCurrentDraft(wipSummaryField.text, wipDescriptionField.text);
        commitBox.aiEvidenceVm.task = task || "message";
        commitBox.setGenerationError(commitBox.draftRepoPath, "");
        return true;
    }

    Loader {
        id: aiPreviewLoader
        active: false
        sourceComponent: Component {
            AiEvidencePreviewModal {
                id: preview
                objectName: "aiEvidencePreviewModal"
                previewVm: commitBox.aiEvidenceVm
                workingTree: commitBox.sessionVm && previewVm && previewVm.repositoryPath === commitBox.draftRepoPath
                    ? commitBox.sessionVm.workingTree : null
                onClosed: {
                    Qt.callLater(function () {
                        if (aiPreviewLoader.item === preview && !preview.visible) aiPreviewLoader.active = false;
                    });
                }
            }
        }
    }

    signal commitRequested(string summary, string description)

    implicitHeight: commitBoxCol.implicitHeight + 20
    radius: 10
    color: commitBox.theme.inputBg
    border.color: commitBox.theme.border
    border.width: 1

    property string pendingCommitRepoPath: ""

    Connections {
        target: (commitBox.sessionVm && commitBox.sessionVm.commitBox) ? commitBox.sessionVm.commitBox : null

        function onCommitSucceeded() {
            const committedRepo = (commitBox.sessionVm && commitBox.sessionVm.commitBox
                                   && commitBox.sessionVm.commitBox.lastCommittedRepoPath)
                ? commitBox.sessionVm.commitBox.lastCommittedRepoPath
                : commitBox.pendingCommitRepoPath;
            commitBox.pendingCommitRepoPath = "";
            if (!committedRepo || committedRepo === commitBox.draftRepoPath) {
                wipSummaryField.text = "";
                wipDescriptionField.text = "";
            }
            if (committedRepo && commitBox.draftsByRepo[committedRepo]) {
                delete commitBox.draftsByRepo[committedRepo];
            }
            if (committedRepo) commitBox.clearPendingProposal(committedRepo);
        }

        function onCommitFailed() {
            commitBox.pendingCommitRepoPath = "";
        }
    }

    // The draft belongs to its repository: switching tab keeps it for that repository and shows the draft of
    // the new one (it used to stay on screen, ready to be committed into the other repository)
    property var draftsByRepo: ({})
    property string draftRepoPath: (commitBox.sessionVm && commitBox.sessionVm.activeRepoPath)
        ? commitBox.sessionVm.activeRepoPath : ""
    property string shownDraftRepoPath: ""
    onDraftRepoPathChanged: {
        if (aiPreviewLoader.item) aiPreviewLoader.item.close();
        if (commitBox.shownDraftRepoPath.length > 0) {
            commitBox.draftsByRepo[commitBox.shownDraftRepoPath] = {
                summary: wipSummaryField.text, description: wipDescriptionField.text
            };
        }
        const draft = commitBox.draftsByRepo[commitBox.draftRepoPath];
        wipSummaryField.text = draft ? draft.summary : "";
        wipDescriptionField.text = draft ? draft.description : "";
        commitBox.shownDraftRepoPath = commitBox.draftRepoPath;
        Qt.callLater(commitBox.showRequestedPreview);
    }

    ColumnLayout {
        id: commitBoxCol
        anchors.fill: parent
        anchors.margins: 10
        spacing: 8

        // Commit Title / Summary
        FluxTextField {
            id: wipSummaryField
            objectName: "wipSummaryField"
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            rightPadding: commitBox.aiAvailable ? aiButtons.width + 9 : 10
            placeholderText: commitBox.generatingHere
                ? qsTr("Generating the commit message…") : qsTr("Commit summary (e.g. feat: new feature)")
            font.pixelSize: 11

            Row {
                id: aiButtons
                anchors.right: parent.right
                anchors.rightMargin: 5
                anchors.verticalCenter: parent.verticalCenter
                visible: commitBox.aiAvailable

                ToolTip.visible: progressHover.hovered && commitBox.generationProgress.length > 0
                ToolTip.text: commitBox.generationProgress
                HoverHandler { id: progressHover }

                FluxIconButton {
                    id: aiGenerateButton
                    property real spinAngle: 0

                    objectName: "aiGenerateButton"
                    width: 26
                    height: 26
                    enabled: commitBox.canStartAi
                    iconName: commitBox.generatingHere ? "loading" : "lightbulb"
                    tooltipText: commitBox.generatingHere ? "" : qsTr("Generate commit message")
                    Accessible.name: commitBox.generatingHere ? wipSummaryField.placeholderText : tooltipText
                    contentItem.rotation: commitBox.generatingHere ? aiGenerateButton.spinAngle : 0
                    onClicked: commitBox.generateAiMessage()

                    NumberAnimation on spinAngle {
                        from: 0
                        to: 360
                        duration: 900
                        loops: Animation.Infinite
                        running: commitBox.generatingHere
                    }
                }

                FluxIconButton {
                    objectName: "aiGenerateMenuButton"
                    width: 18
                    height: 26
                    iconName: "chevron-down"
                    iconSize: 12
                    enabled: commitBox.canStartAi || commitBox.generatingHere
                    tooltipText: commitBox.generatingHere ? "" : qsTr("AI actions")
                    Accessible.name: qsTr("AI actions")
                    onClicked: aiMenu.toggle()
                }

                FluxMenu {
                    id: aiMenu
                    objectName: "aiGenerateMenu"
                    x: aiButtons.width - width
                    y: aiButtons.height

                    FluxMenuItem {
                        text: qsTr("Generate message")
                        enabled: commitBox.canStartAi
                        onTriggered: commitBox.generateAiMessage()
                    }
                    FluxMenuItem {
                        text: qsTr("Preview context…")
                        enabled: commitBox.canStartAi || commitBox.generatingHere
                        onTriggered: commitBox.openAiPreview("message")
                    }
                    FluxMenuItem {
                        text: qsTr("Check draft…")
                        enabled: commitBox.canStartAi
                        onTriggered: commitBox.openAiPreview("review")
                    }
                    FluxMenuItem {
                        text: qsTr("Assess split…")
                        enabled: commitBox.canStartAi
                        onTriggered: commitBox.openAiPreview("split")
                    }
                    FluxMenuItem {
                        text: qsTr("Cancel generation")
                        visible: commitBox.generatingHere
                        onTriggered: commitBox.aiEvidenceVm.cancelSend()
                    }
                }
            }
        }

        // Commit Description (multiline optional): scrolls inside its box instead of drawing over the button
        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: 52
            clip: true

            TextArea {
                id: wipDescriptionField
                objectName: "wipDescriptionField"
                placeholderText: qsTr("Detailed description (optional)...")
                placeholderTextColor: commitBox.theme.textMuted
                color: commitBox.theme.textSecondary
                font.pixelSize: 10
                wrapMode: Text.Wrap
                selectByMouse: true
                background: Rectangle {
                    color: commitBox.theme.card
                    radius: 8
                    border.color: wipDescriptionField.activeFocus ? commitBox.theme.accentCyan : commitBox.theme.border
                    border.width: 1
                    Behavior on border.color {
                        ColorAnimation {
                            duration: commitBox.theme.animFast
                        }
                    }
                }
            }
        }

        RowLayout {
            objectName: "aiPendingProposal"
            Layout.fillWidth: true
            visible: !!commitBox.pendingProposal
            spacing: 5

            Text {
                Layout.fillWidth: true
                text: qsTr("Proposal ready")
                color: commitBox.theme.textSecondary
                font.pixelSize: 11
                wrapMode: Text.Wrap
            }
            FluxActionButton {
                objectName: "aiApplyPendingProposal"
                text: qsTr("Apply")
                onClicked: {
                    const proposal = commitBox.pendingProposal;
                    commitBox.applyProposal(commitBox.draftRepoPath, proposal.subject, proposal.body, true);
                }
            }
            FluxActionButton {
                objectName: "aiDiscardPendingProposal"
                text: qsTr("Discard")
                onClicked: commitBox.clearPendingProposal(commitBox.draftRepoPath)
            }
        }

        RowLayout {
            objectName: "aiGenerationError"
            Layout.fillWidth: true
            visible: commitBox.aiAvailable && commitBox.generationError.length > 0
            spacing: 5

            Text {
                Layout.fillWidth: true
                text: qsTr("Generation failed: %1").arg(commitBox.generationError)
                color: commitBox.theme.warningText
                font.pixelSize: 11
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }
            FluxActionButton {
                text: qsTr("Open preview")
                enabled: commitBox.canStartAi
                onClicked: commitBox.openAiPreview("message")
            }
        }

        // Commit Action Button
        FluxActionButton {
            id: wipCommitButton
            objectName: "wipCommitButton"
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            theme: commitBox.theme
            variant: "success"
            cornerRadius: 8
            fontPixelSize: 11
            iconName: "commit"
            iconSize: 14
            iconColor: enabled ? commitBox.theme.selectionText : commitBox.theme.textMuted
            baseColor: commitBox.theme.success
            hoverColor: commitBox.theme.accentTeal
            baseBorderColor: commitBox.theme.accentTeal
            hoverBorderColor: commitBox.theme.accentTeal
            textColor: commitBox.theme.selectionText
            animDuration: commitBox.theme.animFast
            // Not while a commit is running (a second click started a second commit)
            enabled: wipSummaryField.text.trim().length > 0 && commitBox.totalFilesCount > 0
                && !(commitBox.sessionVm && commitBox.sessionVm.commitBox && commitBox.sessionVm.commitBox.isBusy)
            text: {
                const staged = (commitBox.sessionVm && commitBox.sessionVm.workingTree) ? commitBox.sessionVm.workingTree.stagedCount : 0;
                if (staged > 0) {
                    return qsTr("Create commit (%1 staged files)").arg(staged);
                }
                return qsTr("Stage and create commit (%1 files)").arg(commitBox.totalFilesCount);
            }
            onClicked: {
                commitBox.pendingCommitRepoPath = commitBox.draftRepoPath;
                commitBox.commitRequested(wipSummaryField.text.trim(), wipDescriptionField.text.trim());
            }
        }
    }
}
