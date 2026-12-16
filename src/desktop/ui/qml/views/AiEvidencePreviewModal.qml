import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

// What an AI commit action would read (task 7.2c), backed by AiEvidencePreviewViewModel. No model runs here:
// the preview shows coverage, the excerpts, the files left out, the commit style and the secret check, and lets
// the user include an excerpt that did not fit. Nothing is computed until openForRepository() is called.
Dialog {
    id: root

    readonly property FluxTheme theme: Theme
    property var previewVm: null
    // The working tree of the repository: a status change only marks the preview as out of date
    property var workingTree: null

    function openForRepository(repoPath, repoId) {
        if (!root.previewVm || !root.previewVm.open(repoPath, repoId)) return false;
        root.open();
        return true;
    }

    readonly property bool reviewing: root.previewVm !== null && root.previewVm.task === "review"

    function findingLabel(kind) {
        if (kind === "unsupported") return qsTr("Not shown by the changes");
        if (kind === "missing") return qsTr("Not mentioned in the draft");
        return qsTr("Not in the staging");
    }

    function kindLabel(kind) {
        if (kind === "evidence") return qsTr("Excerpts");
        if (kind === "excluded") return qsTr("Excluded");
        return qsTr("Metadata only");
    }

    title: qsTr("AI context preview")
    modal: true
    width: Math.min(820, (Overlay.overlay ? Overlay.overlay.width : 820) - 40)
    height: Math.min(640, (Overlay.overlay ? Overlay.overlay.height : 640) - 40)
    padding: 0
    anchors.centerIn: Overlay.overlay
    focus: true

    onOpened: refreshButton.forceActiveFocus()

    Connections {
        target: root.previewVm
        function onSendStateChanged() {
            // Focus on Back, not on Send: Enter must never approve a send by accident
            if (root.visible && root.previewVm && root.previewVm.sendPhase === "confirm") confirmBackButton.forceActiveFocus();
        }
    }
    onClosed: if (root.previewVm) root.previewVm.close()

    Connections {
        target: root.workingTree
        ignoreUnknownSignals: true
        function onStatusChanged() {
            if (root.previewVm) root.previewVm.markStale();
        }
    }

    // AI switched off while open: the view model dropped the content, close the dialog too
    Connections {
        target: root.previewVm
        function onStateChanged() {
            if (root.visible && root.previewVm && root.previewVm.repositoryPath.length === 0) root.close();
        }
    }

    background: FluxModalBackground {}

    header: FluxModalHeader {
        iconName: "lightbulb"
        titleText: root.title
        onCloseRequested: root.close()
    }

    contentItem: ColumnLayout {
        spacing: 10

        // Coverage, budget and state
        Rectangle {
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            Layout.topMargin: 12
            Layout.preferredHeight: coverageCol.implicitHeight + 16
            radius: 9
            color: root.theme.inputBg
            border.color: root.theme.border
            border.width: 1

            ColumnLayout {
                id: coverageCol
                anchors.fill: parent
                anchors.margins: 8
                anchors.leftMargin: 12
                spacing: 4

                Text {
                    objectName: "aiPreviewCoverage"
                    Layout.fillWidth: true
                    text: !root.previewVm ? ""
                        : root.previewVm.isBuilding && !root.previewVm.hasPack ? qsTr("Reading the staged changes...")
                        : root.previewVm.coverageText
                    color: root.theme.textPrimary
                    font.pixelSize: 12
                    font.bold: true
                    wrapMode: Text.Wrap
                }

                Text {
                    Layout.fillWidth: true
                    visible: root.previewVm && root.previewVm.hasPack
                    text: root.previewVm
                        ? qsTr("About %1 of %2 tokens. Only this content would be read; nothing is sent from this preview.")
                            .arg(root.previewVm.estimatedTokens).arg(root.previewVm.budgetTokens)
                        : ""
                    color: root.theme.textSecondary
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                }

                Text {
                    objectName: "aiPreviewStale"
                    Layout.fillWidth: true
                    visible: root.previewVm && root.previewVm.stale
                    text: qsTr("The staging changed after this preview was built. Refresh to see the current content.")
                    color: root.theme.warningText
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                }

                Text {
                    objectName: "aiPreviewError"
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: text
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: root.previewVm ? root.previewVm.errorMessage : ""
                    color: root.theme.dangerText
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                }
            }
        }

        // Secret check
        Rectangle {
            id: secretBanner
            objectName: "aiPreviewSecrets"
            readonly property string state_: root.previewVm ? root.previewVm.secretState : ""
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            Layout.preferredHeight: secretCol.implicitHeight + 16
            visible: state_.length > 0
            radius: 9
            color: state_ === "blocked" || state_ === "failed" ? root.theme.dangerBg
                : state_ === "not_scanned" ? root.theme.warningBg : root.theme.successBg
            border.color: root.theme.border
            border.width: 1

            ColumnLayout {
                id: secretCol
                anchors.fill: parent
                anchors.margins: 8
                anchors.leftMargin: 12
                spacing: 4

                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    font.pixelSize: 11
                    color: root.theme.textPrimary
                    text: {
                        switch (secretBanner.state_) {
                        case "not_needed": return qsTr("Local only: the content stays on this device, no secret scan is needed.");
                        case "not_scanned": return qsTr("Gitleaks is not installed or not enabled: the content was not scanned for secrets.");
                        case "clear": return qsTr("Gitleaks found no secrets in this content.");
                        case "failed": return qsTr("The secret scan failed, so this content cannot be sent: %1").arg(root.previewVm.secretMessage);
                        case "blocked":
                            return root.previewVm.secretsAcknowledged
                                ? qsTr("You accepted these findings for this exact content. Any change scans again.")
                                : qsTr("Gitleaks found possible secrets in this content. Sending stays blocked until you accept them.");
                        }
                        return "";
                    }
                }

                Repeater {
                    model: root.previewVm ? root.previewVm.secretFindings : []
                    delegate: Text {
                        required property var modelData
                        Layout.fillWidth: true
                        text: qsTr("%1, line %2: %3").arg(modelData.path).arg(modelData.startLine).arg(modelData.description || modelData.ruleId)
                        color: root.theme.textSecondary
                        font.pixelSize: 11
                        font.family: "monospace"
                        elide: Text.ElideMiddle
                    }
                }

                FluxActionButton {
                    objectName: "aiPreviewSendAnyway"
                    visible: secretBanner.state_ === "blocked" && root.previewVm && !root.previewVm.secretsAcknowledged
                    enabled: root.previewVm && !root.previewVm.stale && !root.previewVm.isBuilding
                    text: qsTr("Send anyway (false positive)")
                    variant: "danger"
                    Layout.preferredHeight: 28
                    fontPixelSize: 11
                    onClicked: root.previewVm.acknowledgeSecrets()
                }
            }
        }

        // Generation: note, language and destination; the send itself always goes through the confirmation
        Rectangle {
            objectName: "aiGeneratePanel"
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            Layout.preferredHeight: generateCol.implicitHeight + 16
            visible: root.previewVm && root.previewVm.hasPack && root.previewVm.sendPhase === ""
                && (root.previewVm.mode === "send_with_confirmation" || root.previewVm.mode === "local_only")
            radius: 9
            color: root.theme.inputBg
            border.color: root.theme.border
            border.width: 1

            ColumnLayout {
                id: generateCol
                anchors.fill: parent
                anchors.margins: 8
                anchors.leftMargin: 12
                spacing: 6

                // What to ask: a message for the staging, or a check of the draft already in the commit box
                FluxSegmentedControl {
                    objectName: "aiTaskControl"
                    accessibleName: qsTr("AI action")
                    options: [
                        { value: "message", label: qsTr("Write a message") },
                        { value: "review", label: qsTr("Check my draft") }
                    ]
                    currentValue: root.previewVm ? root.previewVm.task : "message"
                    onActivated: function (value) { root.previewVm.task = value; }
                }

                // The draft that will be checked, and GitFlux's own check of it (no model)
                ColumnLayout {
                    objectName: "aiDraftCheckSection"
                    Layout.fillWidth: true
                    visible: root.reviewing
                    spacing: 4
                    Text {
                        objectName: "aiDraftToCheck"
                        Layout.fillWidth: true
                        text: !root.previewVm ? ""
                            : root.previewVm.hasDraft ? qsTr("Draft to check: %1").arg(root.previewVm.draftSubject)
                            : qsTr("The commit box is empty: write a subject first, then check it here.")
                        color: root.previewVm && root.previewVm.hasDraft ? root.theme.textPrimary : root.theme.warningText
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                    }
                    Repeater {
                        model: root.previewVm && root.reviewing ? root.previewVm.draftChecks : []
                        delegate: Text {
                            required property var modelData
                            Layout.fillWidth: true
                            text: qsTr("Not in the staging: %1").arg(modelData.quote)
                            color: root.theme.warningText
                            font.pixelSize: 11
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                            Accessible.role: Accessible.AlertMessage
                            Accessible.name: text
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    FluxTextField {
                        id: noteField
                        objectName: "aiNoteField"
                        Accessible.name: qsTr("Reason for the change")
                        Accessible.description: placeholderText
                        Layout.fillWidth: true
                        placeholderText: qsTr("Why was this change made? (optional, sent with the changes)")
                        text: root.previewVm ? root.previewVm.note : ""
                        onTextEdited: root.previewVm.note = text
                    }
                    FluxSegmentedControl {
                        objectName: "aiLanguageControl"
                        accessibleName: qsTr("Message language")
                        options: [
                            { value: "auto", label: qsTr("Automatic") },
                            { value: "en", label: "English" },
                            { value: "it", label: "Italiano" }
                        ]
                        currentValue: root.previewVm ? root.previewVm.language : "auto"
                        onActivated: function (value) { root.previewVm.language = value; }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: root.previewVm && root.previewVm.mode === "send_with_confirmation"
                    spacing: 8
                    Text {
                        Layout.fillWidth: true
                        text: !root.previewVm ? ""
                            : root.previewVm.providerReady ? qsTr("Provider: %1").arg(root.previewVm.destinationText)
                            : qsTr("No provider ready: set the endpoint and the model in Settings > AI (and the API key for OpenAI, Gemini or Anthropic).")
                        color: root.theme.textSecondary
                        font.pixelSize: 11
                        elide: Text.ElideRight
                    }
                    FluxActionButton {
                        objectName: "aiGenerateButton"
                        text: root.reviewing ? qsTr("Check draft...") : qsTr("Generate message...")
                        iconName: "lightbulb"
                        variant: "primary"
                        enabled: root.previewVm && root.previewVm.canSend
                        Layout.preferredHeight: 30
                        fontPixelSize: 11
                        onClicked: root.previewVm.prepareSend()
                    }
                }

                // Managed local engine (task 7.5c): no confirmation, nothing leaves this computer
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Text {
                        Layout.fillWidth: true
                        text: !root.previewVm ? ""
                            : root.previewVm.localReady ? qsTr("Local engine: runs on this computer, nothing is sent.")
                            : qsTr("Local engine not installed: install it in Settings > AI.")
                        color: root.theme.textSecondary
                        font.pixelSize: 11
                        elide: Text.ElideRight
                    }
                    FluxActionButton {
                        objectName: "aiGenerateLocalButton"
                        text: root.reviewing ? qsTr("Check locally") : qsTr("Generate locally")
                        iconName: "lightbulb"
                        enabled: root.previewVm && root.previewVm.canGenerateLocally
                        Layout.preferredHeight: 30
                        fontPixelSize: 11
                        onClicked: root.previewVm.generateLocally()
                    }
                }
                Text {
                    objectName: "aiLocalReviewWarning"
                    Layout.fillWidth: true
                    visible: root.reviewing && root.previewVm && root.previewVm.localReady && !root.previewVm.localReviewReliable
                    text: qsTr("The installed local model often misses statements the changes do not show: in our tests it found 1 invented sentence in 8. A provider or a larger model checks better.")
                    color: root.theme.warningText
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: text
                }

                Text {
                    objectName: "aiSendError"
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: text
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: root.previewVm ? root.previewVm.sendError : ""
                    color: root.theme.dangerText
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                }
            }
        }

        // Confirmation: the exact content and its destination
        ColumnLayout {
            objectName: "aiConfirmPanel"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            visible: root.previewVm && root.previewVm.sendPhase === "confirm"
            spacing: 8

            Text {
                Layout.fillWidth: true
                text: root.previewVm
                    ? qsTr("This exact text will be sent to %1 (%2 bytes)%3. Nothing else from the repository is sent. "
                        + "What the provider keeps depends on the provider.")
                        .arg(root.previewVm.sendUrl).arg(root.previewVm.sendBytes)
                        .arg(root.previewVm.sendsApiKey ? qsTr(", with your API key") : "")
                    : ""
                color: root.theme.textPrimary
                font.pixelSize: 12
                font.bold: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }

            ScrollView {
                id: confirmScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                TextArea {
                    objectName: "aiSendText"
                    Accessible.name: qsTr("Exactly what will be sent")
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.WrapAnywhere
                    textFormat: TextEdit.PlainText
                    text: root.previewVm ? root.previewVm.sendText : ""
                    color: root.theme.textPrimary
                    font.pixelSize: 10
                    font.family: "monospace"
                    background: Rectangle { color: root.theme.card; radius: 8; border.color: root.theme.border; border.width: 1 }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Item { Layout.fillWidth: true }
                FluxActionButton {
                    id: confirmBackButton
                    objectName: "aiConfirmBack"
                    text: qsTr("Back")
                    Layout.preferredHeight: 32
                    onClicked: root.previewVm.cancelSend()
                }
                FluxActionButton {
                    objectName: "aiConfirmSend"
                    text: root.reviewing ? qsTr("Send and check") : qsTr("Send and generate")
                    variant: "primary"
                    Layout.preferredHeight: 32
                    onClicked: root.previewVm.confirmSend()
                }
            }
        }

        // Waiting for the provider
        ColumnLayout {
            objectName: "aiGeneratingPanel"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            visible: root.previewVm && root.previewVm.sendPhase === "generating"
            spacing: 10
            Item { Layout.fillHeight: true }
            Text {
                objectName: "aiGeneratingText"
                Layout.alignment: Qt.AlignHCenter
                text: {
                    if (!root.previewVm) return "";
                    if (!root.previewVm.generatingLocally) return qsTr("Waiting for %1...").arg(root.previewVm.destinationText);
                    switch (root.previewVm.localStage) {
                    case "reading": return qsTr("Reading the changes... %1%").arg(Math.round(root.previewVm.localProgress * 100));
                    case "writing": return root.reviewing ? qsTr("Writing the review...") : qsTr("Writing the message...");
                    default: return qsTr("Starting the local engine...");
                    }
                }
                color: root.theme.textSecondary
                font.pixelSize: 12
            }
            ProgressBar {
                objectName: "aiLocalGenerationProgress"
                Accessible.name: qsTr("Local generation progress")
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 240
                implicitHeight: 6
                visible: root.previewVm && root.previewVm.generatingLocally
                indeterminate: !root.previewVm || root.previewVm.localStage !== "reading"
                value: root.previewVm ? root.previewVm.localProgress : 0
            }
            Text {
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: 420
                visible: root.previewVm && root.previewVm.generatingLocally
                text: qsTr("On the processor this can take about a minute for many changes.")
                color: root.theme.textMuted
                font.pixelSize: 11
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignHCenter
            }
            FluxActionButton {
                objectName: "aiCancelGeneration"
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("Cancel")
                onClicked: root.previewVm.cancelSend()
            }
            Item { Layout.fillHeight: true }
        }

        // The proposal: the draft changes only on "Use subject" or "Use message"
        ColumnLayout {
            objectName: "aiProposalPanel"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            visible: root.previewVm && root.previewVm.sendPhase === "proposal"
            spacing: 8

            Text {
                text: qsTr("Proposal")
                color: root.theme.textSecondary
                font.pixelSize: 11
                font.bold: true
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: proposalText.implicitHeight + 16
                radius: 8
                color: root.theme.card
                border.color: root.theme.accentCyan
                border.width: 1
                Text {
                    id: proposalText
                    objectName: "aiProposalText"
                    anchors.fill: parent
                    anchors.margins: 8
                    text: root.previewVm ? root.previewVm.proposalSubject
                        + (root.previewVm.proposalBody.length > 0 ? "\n\n" + root.previewVm.proposalBody : "") : ""
                    color: root.theme.textPrimary
                    font.pixelSize: 11
                    font.family: "monospace"
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                }
            }

            Text {
                visible: root.previewVm && root.previewVm.draftSubject.length > 0
                text: qsTr("Your current draft")
                color: root.theme.textSecondary
                font.pixelSize: 11
                font.bold: true
            }
            Rectangle {
                visible: root.previewVm && root.previewVm.draftSubject.length > 0
                Layout.fillWidth: true
                Layout.preferredHeight: draftText.implicitHeight + 16
                radius: 8
                color: root.theme.card
                border.color: root.theme.border
                border.width: 1
                Text {
                    id: draftText
                    anchors.fill: parent
                    anchors.margins: 8
                    text: root.previewVm ? root.previewVm.draftSubject
                        + (root.previewVm.draftBody.length > 0 ? "\n\n" + root.previewVm.draftBody : "") : ""
                    color: root.theme.textSecondary
                    font.pixelSize: 11
                    font.family: "monospace"
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                }
            }

            Text {
                Layout.fillWidth: true
                visible: root.previewVm && root.previewVm.stale
                text: qsTr("The staging changed after this proposal: it may no longer match.")
                color: root.theme.warningText
                font.pixelSize: 11
                wrapMode: Text.Wrap
            }
            Text {
                Layout.fillWidth: true
                visible: text.length > 0
                text: root.previewVm ? root.previewVm.sendError : ""
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
                color: root.theme.dangerText
                font.pixelSize: 11
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }

            Item { Layout.fillHeight: true }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                FluxActionButton {
                    objectName: "aiDiscardProposal"
                    text: qsTr("Discard")
                    Layout.preferredHeight: 32
                    onClicked: root.previewVm.discardProposal()
                }
                FluxActionButton {
                    objectName: "aiRegenerate"
                    text: qsTr("Regenerate")
                    iconName: "refresh"
                    Layout.preferredHeight: 32
                    enabled: root.previewVm && (root.previewVm.generatingLocally ? root.previewVm.canGenerateLocally
                                                                                  : root.previewVm.canSend)
                    onClicked: root.previewVm.regenerate()
                }
                Item { Layout.fillWidth: true }
                FluxActionButton {
                    objectName: "aiUseSubject"
                    text: qsTr("Use subject")
                    Layout.preferredHeight: 32
                    onClicked: if (root.previewVm.applyProposal(false)) root.close()
                }
                FluxActionButton {
                    objectName: "aiUseMessage"
                    text: qsTr("Use message")
                    variant: "primary"
                    Layout.preferredHeight: 32
                    onClicked: if (root.previewVm.applyProposal(true)) root.close()
                }
            }
        }

        // The review of the draft (task 7b.1): findings GitFlux checked, and a correction only on request
        ColumnLayout {
            objectName: "aiReviewPanel"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            visible: root.previewVm && root.previewVm.sendPhase === "review"
            spacing: 8

            Text {
                objectName: "aiReviewSummary"
                Layout.fillWidth: true
                text: !root.previewVm ? ""
                    : root.previewVm.reviewFindings.length === 0
                        ? qsTr("No problem found in the draft. A model can miss things: the changes are still worth a look.")
                        : qsTr("Problems found in the draft: %1. Your draft has not been changed.").arg(root.previewVm.reviewFindings.length)
                color: root.theme.textPrimary
                font.pixelSize: 12
                font.bold: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }

            ScrollView {
                id: reviewScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                ColumnLayout {
                    width: reviewScroll.availableWidth - 4
                    spacing: 6

                    Repeater {
                        model: root.previewVm ? root.previewVm.reviewFindings : []
                        delegate: Rectangle {
                            id: findingCard
                            required property var modelData
                            required property int index
                            objectName: "aiReviewFinding_" + index
                            Layout.fillWidth: true
                            Layout.preferredHeight: findingCol.implicitHeight + 14
                            radius: 8
                            color: root.theme.card
                            border.color: findingCard.modelData.kind === "missing" ? root.theme.border : root.theme.warningText
                            border.width: 1
                            Accessible.role: Accessible.StaticText
                            Accessible.name: root.findingLabel(findingCard.modelData.kind) + ": "
                                + (findingCard.modelData.kind === "missing" ? findingCard.modelData.path : findingCard.modelData.quote)
                            Accessible.description: findingCard.modelData.reason

                            ColumnLayout {
                                id: findingCol
                                anchors.fill: parent
                                anchors.margins: 7
                                spacing: 3
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Text {
                                        text: root.findingLabel(findingCard.modelData.kind)
                                        color: findingCard.modelData.kind === "missing" ? root.theme.textSecondary : root.theme.warningText
                                        font.pixelSize: 11
                                        font.bold: true
                                    }
                                    Text {
                                        visible: findingCard.modelData.fromGitFlux
                                        text: qsTr("checked by GitFlux, no model")
                                        color: root.theme.textMuted
                                        font.pixelSize: 10
                                    }
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: findingCard.modelData.kind === "missing" ? findingCard.modelData.path
                                                                                  : "“" + findingCard.modelData.quote + "”"
                                    color: root.theme.textPrimary
                                    font.pixelSize: 11
                                    font.family: findingCard.modelData.kind === "missing" ? "monospace" : Qt.application.font.family
                                    wrapMode: Text.Wrap
                                    textFormat: Text.PlainText
                                }
                                Text {
                                    Layout.fillWidth: true
                                    visible: text.length > 0
                                    text: findingCard.modelData.reason
                                    color: root.theme.textSecondary
                                    font.pixelSize: 11
                                    wrapMode: Text.Wrap
                                    textFormat: Text.PlainText
                                }
                            }
                        }
                    }

                    Text {
                        objectName: "aiReviewDiscarded"
                        Layout.fillWidth: true
                        visible: root.previewVm && root.previewVm.reviewDiscarded > 0
                        text: root.previewVm
                            ? qsTr("Parts of the answer left out because they did not match the draft or the staging: %1.")
                                .arg(root.previewVm.reviewDiscarded)
                            : ""
                        color: root.theme.textMuted
                        font.pixelSize: 11
                        wrapMode: Text.Wrap
                    }

                    Text {
                        objectName: "aiReviewUnchecked"
                        Layout.fillWidth: true
                        visible: root.previewVm && root.previewVm.reviewUnchecked > 0
                        text: root.previewVm
                            ? qsTr("Statements of the draft not confirmed, because no changed file was named for them: %1.")
                                .arg(root.previewVm.reviewUnchecked)
                            : ""
                        color: root.theme.warningText
                        font.pixelSize: 11
                        wrapMode: Text.Wrap
                    }

                    Text {
                        visible: root.previewVm && root.previewVm.proposalSubject.length > 0
                        text: qsTr("Your draft without the statements the changes do not show")
                        color: root.theme.textSecondary
                        font.pixelSize: 11
                        font.bold: true
                    }
                    Rectangle {
                        visible: root.previewVm && root.previewVm.proposalSubject.length > 0
                        Layout.fillWidth: true
                        Layout.preferredHeight: suggestionText.implicitHeight + 16
                        radius: 8
                        color: root.theme.card
                        border.color: root.theme.accentCyan
                        border.width: 1
                        Text {
                            id: suggestionText
                            objectName: "aiReviewSuggestion"
                            anchors.fill: parent
                            anchors.margins: 8
                            text: root.previewVm ? root.previewVm.proposalSubject
                                + (root.previewVm.proposalBody.length > 0 ? "\n\n" + root.previewVm.proposalBody : "") : ""
                            color: root.theme.textPrimary
                            font.pixelSize: 11
                            font.family: "monospace"
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                        }
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                visible: root.previewVm && root.previewVm.stale
                text: qsTr("The staging changed after this check: it may no longer match.")
                color: root.theme.warningText
                font.pixelSize: 11
                wrapMode: Text.Wrap
            }
            Text {
                Layout.fillWidth: true
                visible: text.length > 0
                text: root.previewVm ? root.previewVm.sendError : ""
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
                color: root.theme.dangerText
                font.pixelSize: 11
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                FluxActionButton {
                    objectName: "aiReviewClose"
                    text: qsTr("Done")
                    Layout.preferredHeight: 32
                    onClicked: root.previewVm.discardProposal()
                }
                FluxActionButton {
                    objectName: "aiReviewAgain"
                    text: qsTr("Check again")
                    iconName: "refresh"
                    Layout.preferredHeight: 32
                    enabled: root.previewVm && (root.previewVm.generatingLocally ? root.previewVm.canGenerateLocally
                                                                                  : root.previewVm.canSend)
                    onClicked: root.previewVm.regenerate()
                }
                Item { Layout.fillWidth: true }
                FluxActionButton {
                    objectName: "aiReviewUseMessage"
                    visible: root.previewVm && root.previewVm.proposalSubject.length > 0
                    text: qsTr("Use this message")
                    variant: "primary"
                    Layout.preferredHeight: 32
                    onClicked: if (root.previewVm.applyProposal(true)) root.close()
                }
            }
        }

        // Files, excerpts and the excerpts left out
        ScrollView {
            id: detailsScroll
            visible: !root.previewVm || root.previewVm.sendPhase === ""
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 16
            Layout.rightMargin: 6
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            ColumnLayout {
                width: detailsScroll.availableWidth - 10
                spacing: 6

                Text {
                    text: qsTr("Files")
                    color: root.theme.textSecondary
                    font.pixelSize: 11
                    font.bold: true
                }

                Repeater {
                    model: root.previewVm ? root.previewVm.files : []
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 8
                        Text {
                            Layout.fillWidth: true
                            text: modelData.path
                            color: modelData.kind === "excluded" ? root.theme.textMuted : root.theme.textPrimary
                            font.pixelSize: 11
                            font.family: "monospace"
                            elide: Text.ElideMiddle
                        }
                        Text {
                            text: modelData.binary ? qsTr("binary") : ("+" + modelData.added + " -" + modelData.removed)
                            color: root.theme.textSecondary
                            font.pixelSize: 10
                            font.family: "monospace"
                        }
                        Text {
                            Layout.preferredWidth: 96
                            text: root.kindLabel(modelData.kind)
                            color: modelData.kind === "evidence" ? root.theme.accentCyan : root.theme.textMuted
                            font.pixelSize: 10
                            horizontalAlignment: Text.AlignRight
                        }
                    }
                }

                Text {
                    Layout.topMargin: 8
                    text: qsTr("Excerpts the model would read")
                    color: root.theme.textSecondary
                    font.pixelSize: 11
                    font.bold: true
                }

                Repeater {
                    model: root.previewVm ? root.previewVm.excerpts : []
                    delegate: excerptDelegate
                }

                Text {
                    Layout.topMargin: 8
                    visible: root.previewVm && root.previewVm.omittedExcerpts.length > 0
                    text: qsTr("Left out for lack of space (%1)").arg(root.previewVm ? root.previewVm.omittedExcerpts.length : 0)
                    color: root.theme.textSecondary
                    font.pixelSize: 11
                    font.bold: true
                }

                Repeater {
                    model: root.previewVm ? root.previewVm.omittedExcerpts : []
                    delegate: excerptDelegate
                }

                Text {
                    Layout.topMargin: 8
                    visible: root.previewVm && root.previewVm.hasPack
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: {
                        if (!root.previewVm || !root.previewVm.hasPack) return "";
                        const style = root.previewVm.style;
                        if (!style.sampled) return qsTr("Commit style: no earlier commits to learn from.");
                        const parts = [style.sampled === 1 ? qsTr("Commit style from the last commit")
                                                            : qsTr("Commit style from the last %1 commits").arg(style.sampled)];
                        parts.push(style.expectScope ? qsTr("scope expected (%1)").arg(style.suggestedScope) : qsTr("no scope"));
                        parts.push(style.expectBody ? qsTr("with a body") : qsTr("subject only"));
                        if (style.types.length > 0) parts.push(qsTr("types: %1").arg(style.types.slice(0, 4).join(", ")));
                        return parts.join(" · ");
                    }
                    color: root.theme.textSecondary
                    font.pixelSize: 11
                }
            }
        }
    }

    Component {
        id: excerptDelegate

        Rectangle {
            id: excerptCard
            required property var modelData
            readonly property bool included: modelData.pinned === true
            readonly property bool omitted: modelData.omitted === true
            Layout.fillWidth: true
            Layout.preferredHeight: excerptCol.implicitHeight + 12
            radius: 8
            color: root.theme.card
            border.color: excerptCard.included ? root.theme.accentCyan : root.theme.border
            border.width: 1

            ColumnLayout {
                id: excerptCol
                anchors.fill: parent
                anchors.margins: 6
                anchors.leftMargin: 10
                spacing: 4

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        text: excerptCard.modelData.path + "  " + excerptCard.modelData.location
                        color: root.theme.textSecondary
                        font.pixelSize: 10
                        font.family: "monospace"
                        elide: Text.ElideMiddle
                    }
                    FluxActionButton {
                        objectName: "aiPreviewInclude_" + excerptCard.modelData.path + "_" + excerptCard.modelData.excerptId
                        visible: excerptCard.omitted || excerptCard.included
                        enabled: root.previewVm && !root.previewVm.isBuilding
                        text: excerptCard.included ? qsTr("Remove inclusion") : qsTr("Include")
                        // Every card has this button: say which excerpt it acts on
                        Accessible.description: excerptCard.modelData.path + " " + excerptCard.modelData.location
                        iconName: excerptCard.included ? "remove" : "add"
                        Layout.preferredHeight: 24
                        fontPixelSize: 10
                        onClicked: {
                            if (excerptCard.included) root.previewVm.removeInclusion(excerptCard.modelData.path, excerptCard.modelData.excerptId);
                            else root.previewVm.includeExcerpt(excerptCard.modelData.path, excerptCard.modelData.excerptId);
                        }
                    }
                }

                Text {
                    Layout.fillWidth: true
                    text: excerptCard.modelData.text
                    color: excerptCard.omitted ? root.theme.textMuted : root.theme.textPrimary
                    font.pixelSize: 10
                    font.family: "monospace"
                    wrapMode: Text.WrapAnywhere
                    maximumLineCount: excerptCard.omitted ? 4 : 40
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
            }
        }
    }

    footer: FluxModalFooter {
        footerHeight: 54
        horizontalMargin: 16
        buttonSpacing: 10

        Text {
            Layout.fillWidth: true
            text: root.previewVm && root.previewVm.mode === "local_only"
                ? qsTr("This repository allows local AI only.")
                : qsTr("Sending to a provider will always ask for confirmation.")
            color: root.theme.textMuted
            font.pixelSize: 10
            elide: Text.ElideRight
        }

        FluxActionButton {
            id: refreshButton
            objectName: "aiPreviewRefresh"
            text: root.previewVm && root.previewVm.isBuilding ? qsTr("Reading...") : qsTr("Refresh")
            iconName: "refresh"
            enabled: root.previewVm && !root.previewVm.isBuilding
            Layout.preferredHeight: 34
            fontPixelSize: 12
            onClicked: root.previewVm.refresh()
        }

        FluxActionButton {
            text: qsTr("Close")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            onClicked: root.close()
        }
    }
}
