import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

// What an AI commit action would read (task 7.2c), backed by AiEvidencePreviewViewModel. No model runs here:
// the preview shows coverage, the excerpts, the files left out, the commit style and the secret check, and lets
// the user include an excerpt that did not fit. Nothing is computed until openForRepository() is called.
// With openForCommit() or openForHunk() the same dialog explains a selection (task 7b.2): it reads only that
// commit or block, stays beside the diff (not modal) so the links of the explanation can show their lines.
// With openForRange() it summarizes a branch before push (task 7b.3): the commits after a local base, shown before
// any model runs; nothing is fetched or pushed.
// With the "Assess two commits" action (task 7b.4) it proposes two groups of staged files; it then stays beside the
// staging list (not modal), where a click on a group highlights its files. Nothing is staged or unstaged for it.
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

    function openForCommit(repoPath, repoId, sha) {
        if (!root.previewVm || !root.previewVm.openCommit(repoPath, repoId, sha)) return false;
        root.open();
        return true;
    }

    // `hunk`: {source, commit, path, oldPath, oldStart, oldCount, newStart, newCount}
    function openForHunk(repoPath, repoId, hunk) {
        if (!root.previewVm || !root.previewVm.openHunk(repoPath, repoId, hunk)) return false;
        root.open();
        return true;
    }

    function openForRange(repoPath, repoId, branch) {
        if (!root.previewVm || !root.previewVm.openRange(repoPath, repoId, branch)) return false;
        root.open();
        return true;
    }

    readonly property bool reviewing: root.previewVm !== null && root.previewVm.task === "review"
    readonly property bool explaining: root.previewVm !== null && root.previewVm.source === "selection"
    readonly property bool summarizing: root.explaining && root.previewVm.selectionKind === "range"
    readonly property bool splitting: !root.explaining && root.previewVm !== null && root.previewVm.task === "split"
    readonly property FluxClipboard clipboard: FluxClipboard {}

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

    title: root.summarizing ? qsTr("Summarize before push with AI")
        : root.explaining ? qsTr("Explain selection with AI") : qsTr("AI context preview")
    // An explanation sits on the right, over the diff's right side, and leaves the diff usable for its links. An
    // assessment sits on the left and leaves the staging list usable, where its groups are highlighted.
    readonly property bool beside: root.explaining || root.splitting
    // Positioned in window coordinates (x, y below): the owner (WipCommitBox, CommitHistoryPanel) sits anywhere
    parent: Overlay.overlay
    readonly property bool generating: !!root.previewVm && root.previewVm.busyRepositoryPath.length > 0
    modal: !root.beside && !root.generating
    closePolicy: root.beside || root.generating ? Popup.CloseOnEscape : (Popup.CloseOnEscape | Popup.CloseOnPressOutside)
    width: Math.min(root.beside ? 560 : 820, (Overlay.overlay ? Overlay.overlay.width : 820) - 40)
    height: Math.min(640, (Overlay.overlay ? Overlay.overlay.height : 640) - 40)
    padding: 0
    x: Overlay.overlay ? (root.explaining ? Overlay.overlay.width - root.width - 20
                          : root.splitting ? 20 : (Overlay.overlay.width - root.width) / 2) : 0
    y: Overlay.overlay ? (Overlay.overlay.height - root.height) / 2 : 0
    focus: true

    property bool closing: false
    onAboutToShow: root.closing = false
    onOpened: {
        root.excerptsShown = false;
        refreshButton.forceActiveFocus();
    }
    // The excerpts stay folded (task 7.8): who commits knows the changes, and the confirmation before a send
    // shows the exact text. Folded, their cards are not even created.
    property bool excerptsShown: false
    // A provider can be used: the mode allows sends and one is set. Without it nothing about providers is shown.
    readonly property bool providerShown: !!root.previewVm && root.previewVm.providerReady
        && (root.previewVm.mode === "send_with_confirmation" || root.previewVm.mode === "send_without_confirmation")
    // Include changes only the pack: with a digest the local engine reads every excerpt anyway
    readonly property bool includeMatters: !root.previewVm || root.previewVm.localDigestParts === 0
        || (root.previewVm.mode !== "local_only" && root.previewVm.providerReady)

    Connections {
        target: root.previewVm
        function onSendStateChanged() {
            // Focus on Back, not on Send: Enter must never approve a send by accident
            if (root.visible && root.previewVm && root.previewVm.sendPhase === "confirm") confirmBackButton.forceActiveFocus();
        }
    }
    onAboutToHide: {
        root.closing = true;
        if (root.previewVm) root.previewVm.close();
    }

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
            if (root.visible && !root.closing && root.previewVm && root.previewVm.repositoryPath.length === 0) root.close();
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

                // What an explanation reads: this selection, never the staging or the rest of the working tree
                Text {
                    objectName: "aiSelectionText"
                    Layout.fillWidth: true
                    visible: root.explaining
                    text: root.explaining ? root.previewVm.selectionText : ""
                    color: root.theme.textPrimary
                    font.pixelSize: 12
                    font.bold: true
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                }
                Text {
                    Layout.fillWidth: true
                    visible: root.explaining
                    text: root.summarizing
                        ? qsTr("Only these commits are read, with their subjects, from local refs: nothing is fetched or pushed, and the staging and the working tree are not read.")
                        : qsTr("Only this selection is read: not the staging, not the rest of the working tree, not the commit message.")
                    color: root.theme.textSecondary
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                }
                // The range: what it is compared with, and why when it is not the upstream's local copy
                Text {
                    objectName: "aiRangeUpstream"
                    Layout.fillWidth: true
                    visible: root.summarizing && root.previewVm.upstreamNotice.length > 0
                    text: root.summarizing ? root.previewVm.upstreamNotice : ""
                    color: root.summarizing && root.previewVm.upstreamState !== "present" ? root.theme.warningText : root.theme.textSecondary
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: root.summarizing && root.previewVm.rangeBases.length > 1
                    spacing: 8
                    Text {
                        text: qsTr("Compare with")
                        color: root.theme.textSecondary
                        font.pixelSize: 11
                    }
                    FluxSegmentedControl {
                        objectName: "aiRangeBaseControl"
                        accessibleName: qsTr("Base to compare the branch with")
                        enabled: root.previewVm && !root.previewVm.isBuilding && root.previewVm.sendPhase !== "generating"
                        options: {
                            const list = root.summarizing ? root.previewVm.rangeBases : [];
                            return list.map(function (b) { return { value: b.ref, label: b.name }; });
                        }
                        currentValue: root.summarizing ? root.previewVm.rangeBase : ""
                        onActivated: function (value) { root.previewVm.setBase(value); }
                    }
                }
                ListView {
                    id: rangeCommitList
                    objectName: "aiRangeCommits"
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(contentHeight, 96)
                    visible: root.summarizing && count > 0
                    clip: true
                    interactive: contentHeight > height
                    boundsBehavior: Flickable.StopAtBounds
                    model: root.summarizing ? root.previewVm.rangeCommits : []
                    ScrollBar.vertical: ScrollBar { policy: rangeCommitList.contentHeight > rangeCommitList.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
                    delegate: Text {
                        required property var modelData
                        width: ListView.view.width - 8
                        text: modelData.shortId + "  " + modelData.subject
                        color: root.theme.textPrimary
                        font.pixelSize: 11
                        font.family: "monospace"
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                    }
                }
                Text {
                    Layout.fillWidth: true
                    visible: root.summarizing && root.previewVm.rangeTotal > root.previewVm.rangeCommits.length
                    text: root.summarizing ? qsTr("The %1 most recent of %2 commits are listed and sent with their subjects.")
                        .arg(root.previewVm.rangeCommits.length).arg(root.previewVm.rangeTotal) : ""
                    color: root.theme.textSecondary
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                }
                // A merge: the user chooses the parent to compare with
                RowLayout {
                    Layout.fillWidth: true
                    visible: root.explaining && root.previewVm.parents.length > 1
                    spacing: 8
                    Text {
                        text: qsTr("Compare with parent")
                        color: root.theme.textSecondary
                        font.pixelSize: 11
                    }
                    FluxSegmentedControl {
                        objectName: "aiParentControl"
                        accessibleName: qsTr("Parent to compare with")
                        enabled: root.previewVm && !root.previewVm.isBuilding && root.previewVm.sendPhase !== "generating"
                        options: {
                            const list = root.explaining ? root.previewVm.parents : [];
                            return list.map(function (p, i) { return { value: p.id, label: (i + 1) + ". " + p.shortId }; });
                        }
                        currentValue: root.explaining ? root.previewVm.parent : ""
                        onActivated: function (value) { root.previewVm.setParent(value); }
                    }
                }

                Text {
                    objectName: "aiPreviewCoverage"
                    Layout.fillWidth: true
                    text: !root.previewVm ? ""
                        : root.previewVm.isBuilding && !root.previewVm.hasPack
                            ? (root.summarizing ? qsTr("Reading the branch...")
                               : root.explaining ? qsTr("Reading the selection...") : qsTr("Reading the staged changes..."))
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
                    text: root.summarizing ? qsTr("The branch changed after this preview was built. Refresh to read it again.")
                        : root.explaining ? qsTr("The files changed after this preview was built. Refresh to read the block again.")
                                          : qsTr("The staging changed after this preview was built. Refresh to see the current content.")
                    color: root.theme.warningText
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                }

                // Tests: what GitFlux sees in the paths. Nothing here ran a test
                Text {
                    objectName: "aiSelectionTests"
                    Layout.fillWidth: true
                    visible: root.explaining && root.previewVm.hasPack
                    text: !root.explaining ? ""
                        : root.previewVm.testFiles.length === 0 ? qsTr("Tests: the selection changes no test file.")
                        : qsTr("Test files added or changed in the selection: %1. Not run: GitFlux runs no test.")
                            .arg(root.previewVm.testFiles.map(function (t) { return t.path; }).join(", "))
                    color: root.theme.textSecondary
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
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
            // The scan guards a send: without a provider there is nothing to guard
            visible: state_.length > 0 && (state_ === "not_needed" || root.providerShown)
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
                && (root.previewVm.mode === "send_with_confirmation" || root.previewVm.mode === "send_without_confirmation"
                    || root.previewVm.mode === "local_only")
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
                    visible: !root.explaining
                    accessibleName: qsTr("AI action")
                    options: [
                        { value: "message", label: qsTr("Write a message") },
                        { value: "review", label: qsTr("Check my draft") },
                        { value: "split", label: qsTr("Assess two commits") }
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

                // A split is by whole file: GitFlux says so before any model runs
                Text {
                    objectName: "aiSplitIntro"
                    Layout.fillWidth: true
                    visible: root.splitting
                    text: !root.previewVm ? ""
                        : root.previewVm.canSplitFiles
                            ? qsTr("Proposes whether the staged files make one commit or two independent ones, file by file. Nothing is staged or unstaged for you.")
                            : qsTr("A split needs at least two staged files the model may see.")
                    color: root.previewVm && root.previewVm.canSplitFiles ? root.theme.textSecondary : root.theme.warningText
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    FluxTextField {
                        id: noteField
                        objectName: "aiNoteField"
                        // An explanation sends the selection only
                        visible: !root.explaining
                        Accessible.name: qsTr("Reason for the change")
                        Accessible.description: placeholderText
                        Layout.fillWidth: true
                        placeholderText: qsTr("Why was this change made? (optional, sent with the changes)")
                        text: root.previewVm ? root.previewVm.note : ""
                        onTextEdited: root.previewVm.note = text
                    }
                    FluxSegmentedControl {
                        objectName: "aiLanguageControl"
                        accessibleName: root.explaining ? qsTr("Explanation language") : qsTr("Message language")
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
                    objectName: "aiProviderRow"
                    Layout.fillWidth: true
                    visible: root.providerShown
                    spacing: 8
                    Text {
                        Layout.fillWidth: true
                        text: !root.previewVm ? ""
                            : root.previewVm.sendsWithoutConfirmation
                                ? qsTr("Provider: %1, sent without confirmation").arg(root.previewVm.destinationText)
                                : qsTr("Provider: %1").arg(root.previewVm.destinationText)
                        color: root.theme.textSecondary
                        font.pixelSize: 11
                        elide: Text.ElideRight
                    }
                    FluxActionButton {
                        objectName: "aiGenerateButton"
                        // No ellipsis when nothing is asked before sending
                        text: root.previewVm && root.previewVm.sendsWithoutConfirmation
                            ? (root.summarizing ? qsTr("Summarize") : root.explaining ? qsTr("Explain")
                                : root.reviewing ? qsTr("Check draft") : root.splitting ? qsTr("Assess") : qsTr("Generate message"))
                            : (root.summarizing ? qsTr("Summarize...") : root.explaining ? qsTr("Explain...")
                                : root.reviewing ? qsTr("Check draft...") : root.splitting ? qsTr("Assess...") : qsTr("Generate message..."))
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
                        objectName: "aiLocalModelLine"
                        Layout.fillWidth: true
                        // Which model, where and with how much context (task 7.9): the pack's size follows them
                        text: !root.previewVm ? ""
                            : root.previewVm.localReady
                                ? qsTr("Local engine: %1 on %2, with a context of %3 tokens. Nothing is sent.")
                                    .arg(root.previewVm.localModelName)
                                    .arg(root.previewVm.localDevice === "cpu" ? qsTr("the processor")
                                        : root.previewVm.localDevice.length > 0 ? qsTr("the GPU %1").arg(root.previewVm.localDevice)
                                        : qsTr("this computer"))
                                    .arg(root.previewVm.localContextTokens.toLocaleString(Qt.locale(), "f", 0))
                            : root.providerShown || root.previewVm.mode === "local_only"
                                ? qsTr("Local engine not installed: install it in Settings > AI.")
                                : qsTr("No AI ready: install the local engine, or set a provider, in Settings > AI.")
                        color: root.theme.textSecondary
                        font.pixelSize: 11
                        wrapMode: Text.Wrap
                    }
                    FluxActionButton {
                        objectName: "aiGenerateLocalButton"
                        text: root.summarizing ? qsTr("Summarize locally") : root.explaining ? qsTr("Explain locally")
                            : root.reviewing ? qsTr("Check locally") : root.splitting ? qsTr("Assess locally") : qsTr("Generate locally")
                        iconName: "lightbulb"
                        enabled: root.previewVm && root.previewVm.canGenerateLocally
                        Layout.preferredHeight: 30
                        fontPixelSize: 11
                        onClicked: root.previewVm.generateLocally()
                    }
                }
                Text {
                    objectName: "aiLocalDigestNote"
                    Layout.fillWidth: true
                    visible: root.previewVm && root.previewVm.localReady && root.previewVm.localDigestParts > 0
                    // The device of the last run (task 7.9): on a GPU the parts take seconds each
                    text: !root.previewVm ? ""
                        : root.previewVm.localOnGpu
                            ? qsTr("Large change: the local engine reads it in %1 parts, then writes the message.")
                                .arg(root.previewVm.localDigestParts)
                            : qsTr("Large change: the local engine reads it in %1 parts, then writes the message. On the processor this takes a few minutes.")
                                .arg(root.previewVm.localDigestParts)
                    color: root.theme.textSecondary
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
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
                    objectName: "aiLocalSplitWarning"
                    Layout.fillWidth: true
                    visible: root.splitting && root.previewVm && root.previewVm.localReady && !root.previewVm.localSplitReliable
                    text: qsTr("The installed local model rarely finds the right groups: in our tests it split 1 pair of independent commits right in 14. A provider or a larger model assesses better.")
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
                    text: root.reviewing ? qsTr("Send and check") : root.splitting ? qsTr("Send and assess") : qsTr("Send and generate")
                    variant: "primary"
                    Layout.preferredHeight: 32
                    onClicked: root.previewVm.confirmSend()
                }
            }
        }

        // Sent without confirmation ("Send without confirmation"): what left the computer stays readable
        ColumnLayout {
            id: unconfirmedPanel
            objectName: "aiSentUnconfirmedPanel"
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            visible: root.previewVm && root.previewVm.sentWithoutConfirmation && root.previewVm.sendPhase !== ""
                && root.previewVm.sendPhase !== "confirm"
            spacing: 6

            property bool expanded: false

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Text {
                    objectName: "aiSentUnconfirmedText"
                    Layout.fillWidth: true
                    text: root.previewVm
                        ? qsTr("Sent to %1 without confirmation (%2 bytes).").arg(root.previewVm.sendUrl).arg(root.previewVm.sendBytes)
                        : ""
                    color: root.theme.warningText
                    font.pixelSize: 11
                    elide: Text.ElideMiddle
                }
                FluxActionButton {
                    objectName: "aiSentUnconfirmedToggle"
                    text: unconfirmedPanel.expanded ? qsTr("Hide") : qsTr("Show what was sent")
                    Layout.preferredHeight: 26
                    fontPixelSize: 11
                    onClicked: unconfirmedPanel.expanded = !unconfirmedPanel.expanded
                }
            }

            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: 160
                visible: unconfirmedPanel.expanded
                clip: true
                TextArea {
                    objectName: "aiSentUnconfirmedContent"
                    Accessible.name: qsTr("What was sent")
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
                    const vm = root.previewVm;
                    if (vm.localParts > 0) {
                        // A digest (task 7.8): the parts, then the message from their summaries
                        const left = vm.localRemainingSeconds < 0 ? ""
                            : vm.localRemainingSeconds < 60 ? qsTr("less than a minute left")
                            : qsTr("about %1 min left").arg(Math.round(vm.localRemainingSeconds / 60));
                        const step = vm.localPart > vm.localParts
                            ? qsTr("Writing the message from the summaries...")
                            : qsTr("Reading part %1 of %2...").arg(vm.localPart).arg(vm.localParts);
                        return left.length > 0 ? step + " " + left : step;
                    }
                    switch (root.previewVm.localStage) {
                    case "reading": return qsTr("Reading the changes... %1%").arg(Math.round(root.previewVm.localProgress * 100));
                    case "writing":
                        return root.summarizing ? qsTr("Writing the summary...")
                            : root.explaining ? qsTr("Writing the explanation...")
                            : root.reviewing ? qsTr("Writing the review...")
                            : root.splitting ? qsTr("Writing the assessment...") : qsTr("Writing the message...");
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
                text: root.previewVm && root.previewVm.localParts > 0
                    ? qsTr("Large change: every changed line is read once, in parts, so that the message covers all of it.")
                    : qsTr("On the processor this can take about a minute for many changes.")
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

        // Over any local answer (task 7.9): the GPU failed and the processor answered
        Text {
            objectName: "aiLocalFellBack"
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            visible: root.previewVm && root.previewVm.generatingLocally && root.previewVm.localFellBack
                && root.previewVm.sendPhase !== "" && root.previewVm.sendPhase !== "generating"
            text: qsTr("The GPU failed: this answer comes from the processor, and so will the next ones in this session.")
            color: root.theme.warningText
            font.pixelSize: 11
            wrapMode: Text.Wrap
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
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
                objectName: "aiProposalLongSubject"
                Layout.fillWidth: true
                visible: root.previewVm && root.previewVm.proposalSubject.length > 72
                text: root.previewVm
                    ? qsTr("The subject is %1 characters long, over 72: shorten it after using it.")
                        .arg(root.previewVm.proposalSubject.length)
                    : ""
                color: root.theme.warningText
                font.pixelSize: 11
                wrapMode: Text.Wrap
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

        // The assessment (task 7b.4): two groups of whole staged files checked by GitFlux, or one commit. A click on a
        // group highlights its files in the staging list; nothing changes the index
        ColumnLayout {
            objectName: "aiSplitPanel"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            visible: root.previewVm && root.previewVm.sendPhase === "split"
            spacing: 8

            Text {
                objectName: "aiSplitVerdict"
                Layout.fillWidth: true
                text: !root.previewVm ? ""
                    : root.previewVm.splitVerdict === "split" ? qsTr("Two independent commits are possible. Click a group to highlight its files in the staging.")
                    : root.previewVm.splitVerdict === "unclear" ? qsTr("No usable split: the proposed groups did not match the staged files.")
                    : qsTr("One commit: the staged changes belong together.")
                color: root.theme.textPrimary
                font.pixelSize: 12
                font.bold: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }
            Text {
                objectName: "aiSplitReason"
                Layout.fillWidth: true
                visible: text.length > 0
                text: root.previewVm ? root.previewVm.splitReason : ""
                color: root.theme.textSecondary
                font.pixelSize: 11
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }

            ScrollView {
                id: splitScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                ColumnLayout {
                    width: splitScroll.availableWidth - 4
                    spacing: 6

                    Repeater {
                        model: root.previewVm ? root.previewVm.splitGroups : []
                        delegate: Rectangle {
                            id: groupCard
                            required property var modelData
                            required property int index
                            readonly property bool highlighted: root.previewVm && root.previewVm.highlightedGroup === groupCard.index
                            objectName: "aiSplitGroup_" + index
                            Layout.fillWidth: true
                            Layout.preferredHeight: groupCol.implicitHeight + 14
                            radius: 8
                            color: groupCard.highlighted ? Qt.alpha(root.theme.accentTeal, 0.14)
                                : groupMouse.containsMouse ? root.theme.cardHover : root.theme.card
                            border.color: groupCard.highlighted || groupCard.activeFocus ? root.theme.accentTeal : root.theme.border
                            border.width: 1
                            activeFocusOnTab: true
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Commit %1: %2 files").arg(groupCard.index + 1).arg(groupCard.modelData.paths.length)
                            Accessible.description: groupCard.modelData.reason
                            Accessible.onPressAction: root.previewVm.highlightGroup(groupCard.index)
                            Keys.onSpacePressed: root.previewVm.highlightGroup(groupCard.index)
                            Keys.onReturnPressed: root.previewVm.highlightGroup(groupCard.index)

                            MouseArea {
                                id: groupMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.previewVm.highlightGroup(groupCard.index)
                            }

                            ColumnLayout {
                                id: groupCol
                                anchors.fill: parent
                                anchors.margins: 7
                                spacing: 3
                                Text {
                                    Layout.fillWidth: true
                                    text: groupCard.highlighted ? qsTr("Commit %1 · highlighted in the staging").arg(groupCard.index + 1)
                                                                : qsTr("Commit %1").arg(groupCard.index + 1)
                                    color: root.theme.accentTeal
                                    font.pixelSize: 11
                                    font.bold: true
                                }
                                Text {
                                    Layout.fillWidth: true
                                    visible: groupCard.modelData.onlyTests
                                    text: qsTr("Only tests: they usually go in the same commit as the code they test.")
                                    color: root.theme.warningText
                                    font.pixelSize: 11
                                    wrapMode: Text.Wrap
                                }
                                Text {
                                    Layout.fillWidth: true
                                    visible: text.length > 0
                                    text: groupCard.modelData.reason
                                    color: root.theme.textPrimary
                                    font.pixelSize: 11
                                    wrapMode: Text.Wrap
                                    textFormat: Text.PlainText
                                }
                                Repeater {
                                    model: groupCard.modelData.paths
                                    delegate: Text {
                                        required property string modelData
                                        Layout.fillWidth: true
                                        text: modelData
                                        color: root.theme.textSecondary
                                        font.pixelSize: 11
                                        font.family: "monospace"
                                        elide: Text.ElideMiddle
                                        textFormat: Text.PlainText
                                    }
                                }
                            }
                        }
                    }

                    Text {
                        objectName: "aiSplitUnassigned"
                        Layout.fillWidth: true
                        visible: root.previewVm && root.previewVm.splitUnassigned.length > 0
                        text: root.previewVm
                            ? qsTr("Not placed by the model, decide yourself: %1").arg(root.previewVm.splitUnassigned.join(", "))
                            : ""
                        color: root.theme.warningText
                        font.pixelSize: 11
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                    }
                    Text {
                        objectName: "aiSplitNotShown"
                        Layout.fillWidth: true
                        visible: root.previewVm && root.previewVm.splitNotShown.length > 0
                        text: root.previewVm
                            ? qsTr("Not shown to the model: %1").arg(root.previewVm.splitNotShown.join(", "))
                            : ""
                        color: root.theme.textMuted
                        font.pixelSize: 11
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                    }
                    Text {
                        objectName: "aiSplitDiscarded"
                        Layout.fillWidth: true
                        visible: root.previewVm && root.previewVm.splitDiscarded > 0
                        text: root.previewVm
                            ? qsTr("Parts of the answer left out because they did not match the staged files: %1.")
                                .arg(root.previewVm.splitDiscarded)
                            : ""
                        color: root.theme.textMuted
                        font.pixelSize: 11
                        wrapMode: Text.Wrap
                    }
                    Text {
                        Layout.fillWidth: true
                        visible: root.previewVm && root.previewVm.splitVerdict === "split"
                        text: qsTr("Groups are whole files. To commit them apart, unstage one group, commit, then stage it again.")
                        color: root.theme.textMuted
                        font.pixelSize: 11
                        wrapMode: Text.Wrap
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                visible: root.previewVm && root.previewVm.stale
                text: qsTr("The staging changed after this assessment: it may no longer match.")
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
                    objectName: "aiSplitClose"
                    text: qsTr("Done")
                    Layout.preferredHeight: 32
                    onClicked: root.previewVm.discardProposal()
                }
                FluxActionButton {
                    objectName: "aiSplitAgain"
                    text: qsTr("Assess again")
                    iconName: "refresh"
                    Layout.preferredHeight: 32
                    enabled: root.previewVm && (root.previewVm.generatingLocally ? root.previewVm.canGenerateLocally
                                                                                  : root.previewVm.canSend)
                    onClicked: root.previewVm.regenerate()
                }
                Item { Layout.fillWidth: true }
                FluxActionButton {
                    objectName: "aiSplitCopy"
                    text: qsTr("Copy")
                    iconName: "copy"
                    Layout.preferredHeight: 32
                    onClicked: root.clipboard.copy(root.previewVm.splitText())
                }
            }
        }

        // The explanation (task 7b.2): every line tied by GitFlux to a line of the selection
        ColumnLayout {
            objectName: "aiExplanationPanel"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            visible: root.previewVm && root.previewVm.sendPhase === "explanation"
            spacing: 8

            Text {
                objectName: "aiExplanationSummary"
                Layout.fillWidth: true
                text: !root.previewVm ? ""
                    : root.previewVm.explanationSummary.length > 0 ? root.previewVm.explanationSummary
                    : qsTr("No summary: the explanation below is what checked out.")
                color: root.theme.textPrimary
                font.pixelSize: 12
                font.bold: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }

            ScrollView {
                id: explanationScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                ColumnLayout {
                    width: explanationScroll.availableWidth - 4
                    spacing: 6

                    Repeater {
                        model: root.previewVm ? root.previewVm.explanationItems : []
                        delegate: Rectangle {
                            id: itemCard
                            required property var modelData
                            required property int index
                            readonly property string where: itemCard.modelData.path + ":" + itemCard.modelData.line
                                + (itemCard.modelData.oldSide ? " " + qsTr("(removed)") : "")
                            objectName: "aiExplanationItem_" + index
                            Layout.fillWidth: true
                            Layout.preferredHeight: itemCol.implicitHeight + 14
                            radius: 8
                            color: root.theme.card
                            border.color: itemCard.modelData.kind === "check" ? root.theme.warningText : root.theme.border
                            border.width: 1

                            ColumnLayout {
                                id: itemCol
                                anchors.fill: parent
                                anchors.margins: 7
                                spacing: 3
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Text {
                                        text: itemCard.modelData.kind === "check" ? qsTr("To verify") : qsTr("Change")
                                        color: itemCard.modelData.kind === "check" ? root.theme.warningText : root.theme.textSecondary
                                        font.pixelSize: 11
                                        font.bold: true
                                    }
                                    Item { Layout.fillWidth: true }
                                    // The link to the line: shows it in the diff beside the dialog
                                    FluxActionButton {
                                        objectName: "aiExplanationLink_" + itemCard.index
                                        text: itemCard.where
                                        iconName: "view-hunk"
                                        Accessible.name: qsTr("Show %1 in the diff").arg(itemCard.where)
                                        Layout.preferredHeight: 24
                                        Layout.maximumWidth: 300
                                        fontPixelSize: 10
                                        onClicked: root.previewVm.openLine(itemCard.index)
                                    }
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: itemCard.modelData.text
                                    color: root.theme.textPrimary
                                    font.pixelSize: 11
                                    wrapMode: Text.Wrap
                                    textFormat: Text.PlainText
                                }
                            }
                        }
                    }

                    // Tests added are not tests run: GitFlux lists the first from the paths and never claims the second
                    Text {
                        Layout.topMargin: 6
                        text: qsTr("Tests")
                        color: root.theme.textSecondary
                        font.pixelSize: 11
                        font.bold: true
                    }
                    Repeater {
                        model: root.previewVm ? root.previewVm.testFiles : []
                        delegate: Text {
                            required property var modelData
                            Layout.fillWidth: true
                            text: qsTr("Added or changed: %1 (+%2 -%3)").arg(modelData.path).arg(modelData.added).arg(modelData.removed)
                            color: root.theme.textPrimary
                            font.pixelSize: 11
                            font.family: "monospace"
                            elide: Text.ElideMiddle
                        }
                    }
                    Text {
                        objectName: "aiExplanationTestsRun"
                        Layout.fillWidth: true
                        text: root.previewVm && root.previewVm.testFiles.length === 0
                            ? qsTr("The selection changes no test file. Run: none, GitFlux runs no test.")
                            : qsTr("Run: none. GitFlux runs no test, and a diff cannot show whether a test passes.")
                        color: root.theme.textSecondary
                        font.pixelSize: 11
                        wrapMode: Text.Wrap
                    }

                    Text {
                        objectName: "aiExplanationDiscarded"
                        Layout.fillWidth: true
                        visible: root.previewVm && root.previewVm.explanationDiscarded > 0
                        text: !root.previewVm ? ""
                            : root.previewVm.explanationTestClaims > 0
                                ? qsTr("Parts of the answer left out: %1, of which %2 said that tests ran or passed.")
                                    .arg(root.previewVm.explanationDiscarded).arg(root.previewVm.explanationTestClaims)
                                : qsTr("Parts of the answer left out because they cited no line of the selection: %1.")
                                    .arg(root.previewVm.explanationDiscarded)
                        color: root.theme.textMuted
                        font.pixelSize: 11
                        wrapMode: Text.Wrap
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                visible: root.previewVm && root.previewVm.stale
                text: qsTr("The files changed after this explanation: it may no longer match.")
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
                    objectName: "aiExplanationClose"
                    text: qsTr("Done")
                    Layout.preferredHeight: 32
                    onClicked: root.previewVm.discardProposal()
                }
                FluxActionButton {
                    objectName: "aiExplanationAgain"
                    text: qsTr("Explain again")
                    iconName: "refresh"
                    Layout.preferredHeight: 32
                    enabled: root.previewVm && (root.previewVm.generatingLocally ? root.previewVm.canGenerateLocally
                                                                                  : root.previewVm.canSend)
                    onClicked: root.previewVm.regenerate()
                }
                Item { Layout.fillWidth: true }
                FluxActionButton {
                    objectName: "aiExplanationCopy"
                    text: qsTr("Copy")
                    iconName: "copy"
                    variant: "primary"
                    Layout.preferredHeight: 32
                    onClicked: root.clipboard.copy(root.previewVm.explanationText())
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

                RowLayout {
                    Layout.topMargin: 8
                    Layout.fillWidth: true
                    visible: root.previewVm && (root.previewVm.excerpts.length + root.previewVm.omittedExcerpts.length) > 0
                    Text {
                        Layout.fillWidth: true
                        text: root.previewVm
                            ? qsTr("Excerpts: %1 in the pack, %2 left out for lack of space")
                                .arg(root.previewVm.excerpts.length).arg(root.previewVm.omittedExcerpts.length)
                            : ""
                        color: root.theme.textSecondary
                        font.pixelSize: 11
                        font.bold: true
                        elide: Text.ElideRight
                    }
                    FluxActionButton {
                        objectName: "aiPreviewExcerptsToggle"
                        text: root.excerptsShown ? qsTr("Hide excerpts") : qsTr("Show excerpts")
                        Layout.preferredHeight: 24
                        fontPixelSize: 10
                        onClicked: root.excerptsShown = !root.excerptsShown
                    }
                }
                Text {
                    objectName: "aiPreviewDigestExcerpts"
                    Layout.fillWidth: true
                    visible: root.previewVm && root.previewVm.localDigestParts > 0
                        && root.previewVm.omittedExcerpts.length > 0
                    text: root.includeMatters
                        ? qsTr("The local engine reads every excerpt, those left out too, in its parts. Include changes only what a provider receives.")
                        : qsTr("The local engine reads every excerpt, those left out too, in its parts.")
                    color: root.theme.textSecondary
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                }

                Text {
                    Layout.topMargin: 4
                    visible: root.excerptsShown && root.previewVm && root.previewVm.excerpts.length > 0
                    text: qsTr("Excerpts the model would read")
                    color: root.theme.textSecondary
                    font.pixelSize: 11
                    font.bold: true
                }

                Repeater {
                    model: root.excerptsShown && root.previewVm ? root.previewVm.excerpts : []
                    delegate: excerptDelegate
                }

                Text {
                    Layout.topMargin: 8
                    visible: root.excerptsShown && root.previewVm && root.previewVm.omittedExcerpts.length > 0
                    text: qsTr("Left out for lack of space (%1)").arg(root.previewVm ? root.previewVm.omittedExcerpts.length : 0)
                    color: root.theme.textSecondary
                    font.pixelSize: 11
                    font.bold: true
                }

                Repeater {
                    model: root.excerptsShown && root.previewVm ? root.previewVm.omittedExcerpts : []
                    delegate: excerptDelegate
                }

                Text {
                    Layout.topMargin: 8
                    // The commit style matters to a message, not to an explanation
                    visible: root.previewVm && root.previewVm.hasPack && !root.explaining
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
                        visible: excerptCard.included || (excerptCard.omitted && root.includeMatters)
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
            text: !root.previewVm ? ""
                : root.previewVm.mode === "local_only" ? qsTr("This repository allows local AI only.")
                : !root.previewVm.providerReady ? qsTr("No provider is set: the AI runs only on this computer.")
                : root.previewVm.sendsWithoutConfirmation
                    ? qsTr("Sends to the approved provider do not ask for confirmation, unless the scan finds a secret.")
                : root.previewVm.confirmationSuspended
                    ? qsTr("The provider changed since it was approved: every send asks for confirmation.")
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
