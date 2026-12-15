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

    Connections {
        target: commitBox.aiEvidenceVm
        function onAvailabilityChanged() { commitBox.aiPreferencesRevision++; }
        // A proposal taken in the AI dialog: it changes only the chosen fields, and only the draft of the
        // repository it was generated for (the user may have switched tab meanwhile)
        function onProposalAccepted(repositoryPath, subject, body, includeBody) {
            commitBox.applyProposal(repositoryPath, subject, body, includeBody);
        }
    }

    function applyProposal(repositoryPath, subject, body, includeBody) {
        if (repositoryPath === commitBox.draftRepoPath) {
            wipSummaryField.text = subject;
            if (includeBody) wipDescriptionField.text = body;
            return;
        }
        const draft = commitBox.draftsByRepo[repositoryPath] || { summary: "", description: "" };
        commitBox.draftsByRepo[repositoryPath] = {
            summary: subject, description: includeBody ? body : draft.description
        };
    }

    function openAiPreview() {
        if (!commitBox.aiAvailable) return false;
        aiPreviewLoader.active = true;
        commitBox.aiEvidenceVm.setCurrentDraft(wipSummaryField.text, wipDescriptionField.text);
        if (!aiPreviewLoader.item.openForRepository(commitBox.draftRepoPath, commitBox.activeRepoId)) {
            aiPreviewLoader.active = false;
            return false;
        }
        return true;
    }

    Loader {
        id: aiPreviewLoader
        active: false
        sourceComponent: Component {
            AiEvidencePreviewModal {
                objectName: "aiEvidencePreviewModal"
                previewVm: commitBox.aiEvidenceVm
                workingTree: commitBox.sessionVm ? commitBox.sessionVm.workingTree : null
                onClosed: Qt.callLater(function () { aiPreviewLoader.active = false; })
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
        if (commitBox.shownDraftRepoPath.length > 0) {
            commitBox.draftsByRepo[commitBox.shownDraftRepoPath] = {
                summary: wipSummaryField.text, description: wipDescriptionField.text
            };
        }
        const draft = commitBox.draftsByRepo[commitBox.draftRepoPath];
        wipSummaryField.text = draft ? draft.summary : "";
        wipDescriptionField.text = draft ? draft.description : "";
        commitBox.shownDraftRepoPath = commitBox.draftRepoPath;
    }

    ColumnLayout {
        id: commitBoxCol
        anchors.fill: parent
        anchors.margins: 10
        spacing: 8

        // Commit Title / Summary
        FluxTextField {
            id: wipSummaryField
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            placeholderText: qsTr("Commit summary (e.g. feat: new feature)")
            font.pixelSize: 11
        }

        // Commit Description (multiline optional): scrolls inside its box instead of drawing over the button
        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: 52
            clip: true

            TextArea {
                id: wipDescriptionField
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

        // AI context preview: only while AI is on and allowed for this repository; runs nothing until clicked
        FluxActionButton {
            id: aiPreviewButton
            objectName: "aiPreviewButton"
            Layout.fillWidth: true
            Layout.preferredHeight: 30
            visible: commitBox.aiAvailable
            enabled: (commitBox.sessionVm && commitBox.sessionVm.workingTree) ? commitBox.sessionVm.workingTree.stagedCount > 0 : false
            theme: commitBox.theme
            cornerRadius: 8
            fontPixelSize: 11
            iconName: "lightbulb"
            iconSize: 13
            text: qsTr("Preview AI context")
            tooltipText: qsTr("Shows what an AI commit message would be based on. Nothing is sent.")
            onClicked: commitBox.openAiPreview()
        }

        // Commit Action Button
        FluxActionButton {
            id: wipCommitButton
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
