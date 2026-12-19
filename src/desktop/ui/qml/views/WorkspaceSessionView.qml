import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

Rectangle {
    id: root
    readonly property FluxTheme theme: Theme
    color: theme.canvas

    property var sessionVm: null
    property var aiEvidenceVm: null
    // "Explain selection" (task 7b.2): its own instance, never the commit box's
    property var aiExplainVm: null
    property var pluginsVm: null
    property var codeStatsVm: null
    property var secretScanVm: null
    property var changelogVm: null
    property var codeSearchVm: null
    property var historyRewriteVm: null
    // Network operation in progress ("fetch", "pull", "push" or ""): runs in the background, the
    // window stays usable; the buttons only wait for it (not for local operations or reloads).
    readonly property string remoteOperation: (sessionVm && sessionVm.branchManager) ? sessionVm.branchManager.remoteOperation : ""
    readonly property bool hasWipChanges: Boolean(sessionVm && sessionVm.workingTree && !sessionVm.workingTree.isClean)
    readonly property int stashCount: (sessionVm && sessionVm.stashManager) ? sessionVm.stashManager.stashCount : 0
    readonly property bool hasStashes: stashCount > 0
    readonly property var terminalVm: (sessionVm && sessionVm.terminal) ? sessionVm.terminal : null
    readonly property bool isTerminalVisible: Boolean(terminalVm && terminalVm.isVisible)

    // Network operation just completed ("pull", "fetch", "push" or ""): its toolbar button shows
    // a check for a moment instead of a banner. Failures go to the floating toast.
    property string remoteDoneKind: ""
    property string remoteDoneMessage: ""
    readonly property bool pullDone: remoteOperation === "" && (remoteDoneKind === "pull" || remoteDoneKind === "fetch")
    readonly property bool pushDone: remoteOperation === "" && remoteDoneKind === "push"
    // Operation id -> network kind, until the operation finishes
    property var remoteOperationKinds: ({})
    // operationCompleted outcome waiting for its operationFinished (which carries the id)
    property var pendingOutcome: null

    function showOutcome(outcome) {
        if (outcome.success) {
            operationToast.showSuccess(outcome.message);
        } else {
            operationToast.showError(outcome.message);
        }
    }

    // Outcome reported without an operation id (no operationFinished followed it)
    function flushPendingOutcome() {
        if (pendingOutcome) {
            const outcome = pendingOutcome;
            pendingOutcome = null;
            showOutcome(outcome);
        }
    }

    signal returnToHomeRequested()

    signal quickOpenRequested()
    signal settingsRequested()
    signal openPluginSettingsRequested()

    function unloadLazyModal(loader) {
        Qt.callLater(function () {
            if (loader && loader.active && (!loader.item || !loader.item.opened)) {
                loader.active = false;
                modalMemoryReclaimTimer.restart();
            }
        });
    }

    function openBranchModal() {
        branchModalLoader.active = true;
        if (branchModalLoader.item) branchModalLoader.item.open();
    }

    function openStashModal() {
        stashModalLoader.active = true;
        if (stashModalLoader.item) stashModalLoader.item.open();
    }

    function openConflictModal() {
        conflictModalLoader.active = true;
        if (conflictModalLoader.item) conflictModalLoader.item.open();
    }

    function openCodeStats() {
        if (root.sessionVm && root.sessionVm.activeRepoPath.length > 0) {
            codeStatsModalLoader.active = true;
            if (codeStatsModalLoader.item) {
                codeStatsModalLoader.item.openForRepository(root.sessionVm.activeRepoPath, root.sessionVm.activeRepoName);
            }
        }
    }

    function openSecretScan() {
        if (root.sessionVm && root.sessionVm.activeRepoPath.length > 0) {
            secretScanModalLoader.active = true;
            if (secretScanModalLoader.item) {
                secretScanModalLoader.item.openForRepository(root.sessionVm.activeRepoPath, root.sessionVm.activeRepoName);
            }
        }
    }

    function openChangelog() {
        if (root.sessionVm && root.sessionVm.activeRepoPath.length > 0) {
            changelogModalLoader.active = true;
            if (changelogModalLoader.item) {
                changelogModalLoader.item.openForRepository(root.sessionVm.activeRepoPath, root.sessionVm.activeRepoName);
            }
        }
    }

    function openHistoryRewrite() {
        if (root.sessionVm && root.sessionVm.activeRepoPath.length > 0) {
            historyRewriteModalLoader.active = true;
            if (historyRewriteModalLoader.item) {
                historyRewriteModalLoader.item.openForRepository(root.sessionVm.activeRepoPath, root.sessionVm.activeRepoName);
            }
        }
    }

    function openCodeSearch() {
        if (root.sessionVm && root.sessionVm.activeRepoPath.length > 0) {
            codeSearchModalLoader.active = true;
            if (codeSearchModalLoader.item) {
                codeSearchModalLoader.item.openSearch();
            }
        }
    }

    component TopBarCapsuleButton: FluxActionButton {
        theme: root.theme
        Layout.preferredHeight: 32
        horizontalPadding: 12
        cornerRadius: 9
        fontPixelSize: 11
        baseColor: root.theme.surfaceElevated
        hoverColor: root.theme.card
        downColor: root.theme.cardHover
        baseBorderColor: root.theme.border
        hoverBorderColor: root.theme.borderHighlight
        textColor: root.theme.textPrimary
        animDuration: root.theme.animFast
    }

    // Toolbar profile: buttons before the spacer are centered, the others are on the right.
    readonly property var toolbarItems: (sessionVm && sessionVm.layoutCoordinator)
        ? sessionVm.layoutCoordinator.toolbarItems : ContextActions.layout("toolbar")
    readonly property int toolbarSpacerIndex: toolbarItems.findIndex(function(row) { return row.kind === "spacer"; })
    readonly property var centerToolbarItems: toolbarSpacerIndex < 0 ? toolbarItems : toolbarItems.slice(0, toolbarSpacerIndex)
    readonly property var endToolbarItems: toolbarSpacerIndex < 0 ? [] : toolbarItems.slice(toolbarSpacerIndex + 1)

    function toolbarComponent(row) {
        if (row.kind === "separator") return toolbarSeparator;
        switch (row.id) {
        case "toolbar.pull": return toolbarPull;
        case "toolbar.push": return toolbarPush;
        case "toolbar.branch": return toolbarBranch;
        case "toolbar.stash": return toolbarStash;
        case "toolbar.pop": return toolbarPop;
        case "toolbar.terminal": return toolbarTerminal;
        case "toolbar.plugins": return toolbarPlugins;
        case "toolbar.branchSync": return toolbarBranchSync;
        default: return null;
        }
    }

    // Same conditions as the buttons themselves: a hidden button leaves no gap in the row.
    function toolbarItemShown(row) {
        switch (row.id) {
        case "toolbar.stash": return root.hasWipChanges;
        case "toolbar.pop": return root.hasStashes;
        case "toolbar.plugins": return Boolean(root.pluginsVm && root.pluginsVm.hasAnyEnabledPlugin);
        default: return true;
        }
    }

    // Toolbar buttons by action id (ContextActions, context "toolbar"). Their order and visibility come from the
    // toolbar profile of the session (LayoutCoordinator); availability rules stay those of each button.
    Component {
        id: toolbarPull
        FluxSplitButton {
            iconName: (root.remoteOperation === "pull" || root.remoteOperation === "fetch") ? "loading" : (root.pullDone ? "check" : "pull")
            textColor: root.pullDone ? root.theme.success : root.theme.textPrimary
            tooltipText: root.pullDone ? root.remoteDoneMessage : ""
            text: root.remoteOperation === "pull" ? "Pull..." : (root.remoteOperation === "fetch" ? "Fetch..." : "Pull")
            mainEnabled: root.remoteOperation === ""
            onMainClicked: {
                if (root.sessionVm && root.sessionVm.branchManager) {
                    root.sessionVm.branchManager.pullRemote("", "default");
                }
            }

            FluxMenuItem {
                iconName: "pull"
                text: qsTr("Pull (Default: Fast-Forward)")
                font.pixelSize: 11
                onClicked: {
                    if (root.sessionVm && root.sessionVm.branchManager) {
                        root.sessionVm.branchManager.pullRemote("", "default");
                    }
                }
            }
            FluxMenuItem {
                iconName: "rebase"
                text: qsTr("Pull with rebase (--rebase)")
                font.pixelSize: 11
                onClicked: {
                    if (root.sessionVm && root.sessionVm.branchManager) {
                        root.sessionVm.branchManager.pullRemote("", "rebase");
                    }
                }
            }
            FluxMenuItem {
                iconName: "fast-forward"
                text: qsTr("Pull fast-forward only (--ff-only)")
                font.pixelSize: 11
                onClicked: {
                    if (root.sessionVm && root.sessionVm.branchManager) {
                        root.sessionVm.branchManager.pullRemote("", "ff-only");
                    }
                }
            }
            FluxMenuSeparator {}
            FluxMenuItem {
                iconName: "fetch"
                text: qsTr("Fetch from all remotes (--all)")
                font.pixelSize: 11
                onClicked: {
                    if (root.sessionVm && root.sessionVm.branchManager) {
                        root.sessionVm.branchManager.fetchRemote("", true);
                    }
                }
            }
        }
    }
    Component {
        id: toolbarPush
        FluxSplitButton {
            iconName: root.remoteOperation === "push" ? "loading" : (root.pushDone ? "check" : "push")
            textColor: root.pushDone ? root.theme.success : root.theme.textPrimary
            tooltipText: root.pushDone ? root.remoteDoneMessage : ""
            text: root.remoteOperation === "push" ? "Push..." : "Push"
            mainEnabled: root.remoteOperation === ""
            onMainClicked: {
                if (root.sessionVm && root.sessionVm.branchManager) {
                    root.sessionVm.branchManager.pushRemote("", false, false, false);
                }
            }

            FluxMenuItem {
                iconName: "push"
                text: qsTr("Push (Default)")
                font.pixelSize: 11
                onClicked: {
                    if (root.sessionVm && root.sessionVm.branchManager) {
                        root.sessionVm.branchManager.pushRemote("", false, false, false);
                    }
                }
            }
            FluxMenuItem {
                iconName: "upload"
                text: qsTr("Push & set upstream (-u)")
                font.pixelSize: 11
                onClicked: {
                    if (root.sessionVm && root.sessionVm.branchManager) {
                        root.sessionVm.branchManager.pushRemote("", true, false, false);
                    }
                }
            }
            FluxMenuItem {
                iconName: "warning"
                text: qsTr("Safe push with force-with-lease")
                font.pixelSize: 11
                onClicked: {
                    if (root.sessionVm && root.sessionVm.branchManager) {
                        root.sessionVm.branchManager.pushRemote("", false, true, false);
                    }
                }
            }
            FluxMenuItem {
                iconName: "tag"
                text: qsTr("Push with all tags (--tags)")
                font.pixelSize: 11
                onClicked: {
                    if (root.sessionVm && root.sessionVm.branchManager) {
                        root.sessionVm.branchManager.pushRemote("", false, false, true);
                    }
                }
            }
        }
    }
    Component {
        id: toolbarBranch
        TopBarCapsuleButton {
            iconName: "branch-create"
            text: "Branch"
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Create a new branch from the current branch (HEAD)")
            onClicked: {
                createBranchModal.openWithStartPoint("");
            }
        }
    }
    Component {
        id: toolbarStash
        FluxSplitButton {
            objectName: "topbarStashButton"
            visible: root.hasWipChanges
            iconName: "stash"
            text: "Stash"
            textColor: root.theme.textPrimary
            tooltipText: qsTr("Save local changes (WIP) to the stash")
            onMainClicked: {
                if (root.sessionVm && root.sessionVm.stashManager) {
                    root.sessionVm.stashManager.refresh();
                }
                root.openStashModal();
            }

            FluxMenuItem {
                iconName: "stash"
                text: qsTr("Save current changes ( including untracked )")
                font.pixelSize: 11
                onClicked: {
                    if (root.sessionVm && root.sessionVm.stashManager) {
                        root.sessionVm.stashManager.push("", true, false);
                    }
                }
            }
            FluxMenuItem {
                iconName: "edit"
                text: qsTr("New stash with custom message...")
                font.pixelSize: 11
                onClicked: {
                    if (root.sessionVm && root.sessionVm.stashManager) {
                        root.sessionVm.stashManager.refresh();
                    }
                    root.openStashModal();
                }
            }
            FluxMenuSeparator {}
            FluxMenuItem {
                iconName: "settings"
                text: qsTr("Full stash management...")
                font.pixelSize: 11
                onClicked: {
                    if (root.sessionVm && root.sessionVm.stashManager) {
                        root.sessionVm.stashManager.refresh();
                    }
                    root.openStashModal();
                }
            }
        }
    }
    Component {
        id: toolbarPop
        FluxSplitButton {
            objectName: "topbarPopButton"
            visible: root.hasStashes
            iconName: "stash-pop"
            text: root.stashCount > 1 ? ("Pop (" + root.stashCount + ")") : "Pop"
            textColor: root.theme.textPrimary
            tooltipText: qsTr("Apply and remove the most recent stash commit (pop stash@{0})")
            onMainClicked: {
                if (root.sessionVm && root.sessionVm.stashManager) {
                    root.sessionVm.stashManager.pop(0);
                }
            }

            FluxMenuItem {
                iconName: "stash-pop"
                text: qsTr("Pop latest stash (stash@{0})")
                font.pixelSize: 11
                onClicked: {
                    if (root.sessionVm && root.sessionVm.stashManager) {
                        root.sessionVm.stashManager.pop(0);
                    }
                }
            }
            FluxMenuItem {
                iconName: "stash-apply"
                text: qsTr("Apply latest stash without removing it (Apply)")
                font.pixelSize: 11
                onClicked: {
                    if (root.sessionVm && root.sessionVm.stashManager) {
                        root.sessionVm.stashManager.apply(0, false);
                    }
                }
            }
            FluxMenuSeparator {}
            FluxMenuItem {
                iconName: "settings"
                text: qsTr("Full stash management (%1)...").arg(root.stashCount)
                font.pixelSize: 11
                onClicked: {
                    if (root.sessionVm && root.sessionVm.stashManager) {
                        root.sessionVm.stashManager.refresh();
                    }
                    root.openStashModal();
                }
            }
        }
    }
    Component {
        id: toolbarTerminal
        Button {
            id: terminalToggleBtn
            Layout.preferredHeight: 32
            leftPadding: 12
            rightPadding: 12
            hoverEnabled: true
            background: Rectangle {
                color: root.isTerminalVisible
                    ? (terminalToggleBtn.hovered ? root.theme.surfaceGlass : root.theme.infoBg)
                    : (terminalToggleBtn.down ? root.theme.cardHover : (terminalToggleBtn.hovered ? root.theme.card : root.theme.surfaceElevated))
                radius: 9
                border.color: root.isTerminalVisible
                    ? root.theme.accentCyan
                    : (terminalToggleBtn.hovered ? root.theme.borderHighlight : root.theme.border)
                border.width: 1

                Behavior on color { ColorAnimation { duration: root.theme.animFast } }
                Behavior on border.color { ColorAnimation { duration: root.theme.animFast } }
            }
            contentItem: RowLayout {
                spacing: 6
                FluxIcon {
                    theme: root.theme
                    name: "terminal"
                    size: 14
                    color: root.isTerminalVisible ? root.theme.accentCyan : root.theme.borderFocus
                }
                Text {
                    text: qsTr("Terminal")
                    color: root.isTerminalVisible ? root.theme.textPrimary : root.theme.textSecondary
                    font.pixelSize: 11
                    font.bold: true
                }
                Rectangle {
                    visible: Boolean(root.terminalVm && root.terminalVm.anyTabRunning)
                    width: 6
                    height: 6
                    radius: 3
                    color: root.theme.warning
                }
            }
            ToolTip.visible: hovered
            ToolTip.text: root.isTerminalVisible
                ? qsTr("Hide integrated terminal (%1)").arg(FluxShortcuts.labels["terminal.toggle"])
                : qsTr("Open the integrated terminal in the repository root (%1)").arg(FluxShortcuts.labels["terminal.toggle"])
            onClicked: {
                if (root.terminalVm) {
                    root.terminalVm.toggleVisible();
                }
            }
        }
    }
    Component {
        id: toolbarPlugins
        TopBarCapsuleButton {
            id: pluginsMenuBtn
            objectName: "topbarPluginsButton"
            visible: Boolean(root.pluginsVm && root.pluginsVm.hasAnyEnabledPlugin)
            iconName: "grid"
            text: qsTr("Plugins")
            textColor: root.theme.textSecondary
            ToolTip.visible: hovered && !pluginsMenu.opened
            ToolTip.text: qsTr("Open enabled repository plugins")
            onClicked: pluginsMenu.popup(pluginsMenuBtn, 0, pluginsMenuBtn.height + 4)

            FluxMenu {
                id: pluginsMenu

                FluxMenuItem {
                    visible: Boolean(root.pluginsVm && root.pluginsVm.hasEnabledCodeStatsPlugin)
                    height: visible ? implicitHeight : 0
                    iconName: "lang-code"
                    text: qsTr("Code Statistics (%1)").arg(FluxShortcuts.labels["repo.codeStats"])
                    font.pixelSize: 11
                    onClicked: root.openCodeStats()
                }
                FluxMenuItem {
                    visible: Boolean(root.pluginsVm && root.pluginsVm.hasEnabledSecretScannerPlugin)
                    height: visible ? implicitHeight : 0
                    iconName: "lock"
                    text: qsTr("Secret Scanner (%1)").arg(FluxShortcuts.labels["repo.secretScan"])
                    font.pixelSize: 11
                    onClicked: root.openSecretScan()
                }
                FluxMenuItem {
                    visible: Boolean(root.pluginsVm && root.pluginsVm.hasEnabledChangelogPlugin)
                    height: visible ? implicitHeight : 0
                    iconName: "file-text"
                    text: qsTr("Changelog Generator (%1)").arg(FluxShortcuts.labels["repo.changelog"])
                    font.pixelSize: 11
                    onClicked: root.openChangelog()
                }
                FluxMenuItem {
                    visible: Boolean(root.pluginsVm && root.pluginsVm.hasEnabledCodeSearchPlugin)
                    height: visible ? implicitHeight : 0
                    iconName: "search"
                    text: qsTr("Code Search (%1)").arg(FluxShortcuts.labels["repo.codeSearch"])
                    font.pixelSize: 11
                    onClicked: root.openCodeSearch()
                }
                FluxMenuItem {
                    objectName: "pluginsMenuHistoryRewrite"
                    visible: Boolean(root.pluginsVm && root.pluginsVm.hasEnabledHistoryRewriterPlugin)
                    height: visible ? implicitHeight : 0
                    iconName: "history"
                    text: qsTr("History Cleanup...")
                    font.pixelSize: 11
                    onClicked: root.openHistoryRewrite()
                }
                FluxMenuSeparator {}
                FluxMenuItem {
                    iconName: "settings"
                    text: qsTr("Plugin Settings...")
                    font.pixelSize: 11
                    onClicked: root.openPluginSettingsRequested()
                }
            }
        }
    }
    Component {
        id: toolbarBranchSync
        TopBarCapsuleButton {
            iconName: "settings"
            text: qsTr("Branch & Sync...")
            textColor: root.theme.textSecondary
            onClicked: {
                root.openBranchModal();
            }
        }
    }
    Component {
        id: toolbarSeparator
        Rectangle {
            implicitWidth: 1
            implicitHeight: 22
            color: root.theme.borderSubtle
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ==========================================
        // 1. REPO TABS BAR (Upper Bar / Chrome & Arc Style Tab Groups)
        // ==========================================
        SessionTabBar {
            Layout.fillWidth: true
            sessionVm: root.sessionVm
            onReturnToHomeRequested: root.returnToHomeRequested()
            onQuickOpenRequested: root.quickOpenRequested()
            onSettingsRequested: root.settingsRequested()
            onLayoutSettingsRequested: historyPanel.openLayoutSettings()
        }

        // ==========================================
        // 1.1 MAIN GIT ACTIONS TOOLBAR (Modern Floating Capsule Controls)
        // ==========================================
        Rectangle {
            id: actionsToolbar
            Layout.fillWidth: true
            Layout.preferredHeight: 48
            color: root.theme.surface

            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: root.theme.borderSubtle
            }

            // LEFT SIDE: Branch Selector Dropdown
            RowLayout {
                anchors.left: parent.left
                anchors.leftMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                BranchSwitcherDropdown {
                    Layout.preferredHeight: 32
                    branchManager: (root.sessionVm && root.sessionVm.branchManager) ? root.sessionVm.branchManager : null
                }
            }

            // CENTER: the buttons before the spacer of the toolbar profile
            RowLayout {
                objectName: "toolbarCenterGroup"
                anchors.centerIn: parent
                spacing: 8

                Repeater {
                    model: root.centerToolbarItems
                    delegate: Loader {
                        required property var modelData
                        objectName: "toolbarSlot_" + (modelData.id || modelData.kind)
                        visible: root.toolbarItemShown(modelData)
                        Layout.preferredHeight: modelData.kind === "separator" ? 22 : 32
                        Layout.alignment: Qt.AlignVCenter
                        sourceComponent: root.toolbarComponent(modelData)
                    }
                }
            }

            // RIGHT SIDE: the buttons after the spacer, then the background progress indicator
            RowLayout {
                objectName: "toolbarEndGroup"
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                Repeater {
                    model: root.endToolbarItems
                    delegate: Loader {
                        required property var modelData
                        objectName: "toolbarSlot_" + (modelData.id || modelData.kind)
                        visible: root.toolbarItemShown(modelData)
                        Layout.preferredHeight: modelData.kind === "separator" ? 22 : 32
                        Layout.alignment: Qt.AlignVCenter
                        sourceComponent: root.toolbarComponent(modelData)
                    }
                }

                // Background Activity / Batch Runner Indicator
                Rectangle {
                    visible: batchOperationsVm && batchOperationsVm.isRunning
                    Layout.preferredHeight: 30
                    Layout.preferredWidth: batchIndicatorRow.implicitWidth + 18
                    radius: 15
                    color: root.theme.infoBg
                    border.color: root.theme.borderFocus
                    border.width: 1

                    RowLayout {
                        id: batchIndicatorRow
                        anchors.centerIn: parent
                        spacing: 6

                        FluxIcon {
                            theme: root.theme
                            name: "quick-open"
                            size: 14
                            color: root.theme.borderFocus
                        }

                        Text {
                            text: (batchOperationsVm ? batchOperationsVm.progressPercentage : 0) + "% " + (batchOperationsVm ? batchOperationsVm.currentRepoName : "")
                            color: root.theme.borderFocus
                            font.bold: true
                            font.pixelSize: 11
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: batchProgressModal.open()
                    }
                }
            }
        }

        // Commit and rebase failures (hooks, identity, index.lock, rebase errors) reach the toast
        Connections {
            target: (root.sessionVm && root.sessionVm.commitBox) ? root.sessionVm.commitBox : null

            function onCommitFailed(message) {
                operationToast.showError(message);
            }
        }

        Connections {
            target: root.sessionVm

            function onRebaseFailed(message) {
                operationToast.showError(message);
            }
        }

        Connections {
            id: branchManagerConnections
            target: (root.sessionVm && root.sessionVm.branchManager) ? root.sessionVm.branchManager : null

            function onRemoteOperationChanged() {
                const bm = branchManagerConnections.target;
                if (bm && bm.remoteOperation !== "") {
                    root.remoteOperationKinds[bm.lastOperationId] = bm.remoteOperation;
                }
            }

            function onOperationCompleted(success, message) {
                root.flushPendingOutcome();
                root.pendingOutcome = { success: success, message: message };
                Qt.callLater(root.flushPendingOutcome);
            }

            function onOperationFinished(operationId, success, message) {
                const kind = root.remoteOperationKinds[operationId];
                delete root.remoteOperationKinds[operationId];
                const outcome = root.pendingOutcome;
                root.pendingOutcome = null;
                if (!outcome) {
                    return; // e.g. push rejected for a force push: its confirmation dialog takes over
                }
                if (outcome.success && kind) {
                    if (operationToast.kind === "error") {
                        operationToast.dismiss(); // a retry succeeded: the old error is stale
                    }
                    root.remoteDoneKind = kind;
                    root.remoteDoneMessage = outcome.message;
                    remoteDoneTimer.restart();
                } else {
                    root.showOutcome(outcome);
                }
            }

            function onForcePushConfirmationRequested(remoteName, branchName, setUpstream, tags, requiresUnconditionalForce, reasonSummary, details) {
                forcePushConfirmModal.openForRequest(
                    remoteName, branchName, setUpstream, tags, requiresUnconditionalForce, reasonSummary, details
                );
            }
        }

        Timer {
            id: remoteDoneTimer
            interval: 2500
            onTriggered: {
                root.remoteDoneKind = "";
                root.remoteDoneMessage = "";
            }
        }

        // ==========================================
        // 1.1. REBASE INTERACTIVE STATUS BANNER
        // ==========================================
        Rectangle {
            id: rebaseBanner
            Layout.fillWidth: true
            Layout.leftMargin: visible ? 8 : 0
            Layout.rightMargin: visible ? 8 : 0
            Layout.topMargin: visible ? 6 : 0
            Layout.preferredHeight: (root.sessionVm && root.sessionVm.isRebaseInProgress) ? 42 : 0
            visible: root.sessionVm && root.sessionVm.isRebaseInProgress
            radius: 10
            color: root.theme.warningBg
            border.color: root.theme.warning
            border.width: 1
            clip: true

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 12

                Text {
                    text: qsTr("REBASE OPERATION IN PROGRESS")
                    color: root.theme.warningText
                    font.bold: true
                    font.pixelSize: 12
                }

                Text {
                    text: qsTr("Resolve the pending conflicts or continue applying the commits.")
                    color: root.theme.warningText
                    font.pixelSize: 11
                    Layout.fillWidth: true
                }

                FluxActionButton {
                    iconName: "check"
                    text: qsTr("Continue rebase")
                    Layout.preferredHeight: 28
                    leftPadding: 10
                    rightPadding: 10
                    cornerRadius: 7
                    baseColor: root.theme.successBg
                    hoverColor: root.theme.success
                    baseBorderColor: root.theme.successText
                    textColor: root.theme.successText
                    hoverTextColor: root.theme.selectionText
                    fontBold: true
                    animDuration: 110
                    onClicked: {
                        if (root.sessionVm) root.sessionVm.continueRebase();
                    }
                }

                FluxActionButton {
                    iconName: "skip"
                    text: qsTr("Skip commit")
                    Layout.preferredHeight: 28
                    leftPadding: 10
                    rightPadding: 10
                    cornerRadius: 7
                    animDuration: 110
                    onClicked: {
                        if (root.sessionVm) root.sessionVm.skipRebase();
                    }
                }

                FluxActionButton {
                    iconName: "close"
                    text: qsTr("Cancel (Abort)")
                    Layout.preferredHeight: 28
                    leftPadding: 10
                    rightPadding: 10
                    cornerRadius: 7
                    baseColor: root.theme.dangerBg
                    hoverColor: root.theme.danger
                    baseBorderColor: root.theme.dangerText
                    textColor: root.theme.dangerText
                    hoverTextColor: root.theme.selectionText
                    fontBold: true
                    animDuration: 110
                    onClicked: {
                        if (root.sessionVm) root.sessionVm.abortRebase();
                    }
                }
            }
        }

        // ==========================================
        // 2. MAIN REPOSITORY VIEW (Commit Graph / Diff + Scoped Bottom Terminal | Full-Height WIP & Staging)
        // ==========================================
        CommitHistoryPanel {
            id: historyPanel
            Layout.fillWidth: true
            Layout.fillHeight: true
            sessionVm: root.sessionVm
            aiEvidenceVm: root.aiEvidenceVm
            aiExplainVm: root.aiExplainVm
            onNoticeRequested: function (message) {
                operationToast.showInfo(message);
            }
            onCreateBranchRequested: function (startPoint) {
                createBranchModal.openWithStartPoint(startPoint);
            }
            onCreatePullRequestRequested: function (sourceBranch, targetBranch) {
                pullRequestModal.openWithBranches(sourceBranch, targetBranch);
            }
            onCreateTagRequested: function (commitSha) {
                createTagModal.openWithCommit(commitSha);
            }
            onConflictResolveRequested: function (filePath) {
                if (root.sessionVm && root.sessionVm.openConflictResolver(filePath)) {
                    root.openConflictModal();
                }
            }
            onCreateWorktreeRequested: function (target) {
                createWorktreeModal.openWithTarget(target);
            }
            onStashModalRequested: function () {
                root.openStashModal();
            }
        }
    }

    // Floating notice (errors stay until closed): never in the layout, so nothing moves.
    // Anchored below the rebase banner when active so it never covers Continue / Skip / Abort.
    OperationToast {
        id: operationToast
        objectName: "operationToast"
        anchors.horizontalCenter: parent.horizontalCenter
        y: (rebaseBanner.visible ? (rebaseBanner.y + rebaseBanner.height) : (actionsToolbar.y + actionsToolbar.height)) + 8
    }

    PullRequestModal {
        id: pullRequestModal
        branchManager: (root.sessionVm && root.sessionVm.branchManager) ? root.sessionVm.branchManager : null
    }

    CreateTagModal {
        id: createTagModal
        branchManager: (root.sessionVm && root.sessionVm.branchManager) ? root.sessionVm.branchManager : null
    }

    CreateWorktreeModal {
        id: createWorktreeModal
        branchManager: (root.sessionVm && root.sessionVm.branchManager) ? root.sessionVm.branchManager : null
    }

    CreateBranchModal {
        id: createBranchModal
        branchManager: (root.sessionVm && root.sessionVm.branchManager) ? root.sessionVm.branchManager : null
    }

    Timer {
        id: modalMemoryReclaimTimer
        interval: 200
        repeat: false
        onTriggered: {
            gc();
            UiUtils.reclaimMemory();
        }
    }

    Loader {
        id: branchModalLoader
        active: false
        sourceComponent: Component {
            BranchManagerModal {
                branchManager: (root.sessionVm && root.sessionVm.branchManager) ? root.sessionVm.branchManager : null
                onClosed: root.unloadLazyModal(branchModalLoader)
            }
        }
    }

    Loader {
        id: stashModalLoader
        active: false
        sourceComponent: Component {
            StashManagerModal {
                stashManager: (root.sessionVm && root.sessionVm.stashManager) ? root.sessionVm.stashManager : null
                onClosed: root.unloadLazyModal(stashModalLoader)
            }
        }
    }

    Loader {
        id: conflictModalLoader
        active: false
        sourceComponent: Component {
            ConflictResolverModal {
                conflictResolver: (root.sessionVm && root.sessionVm.conflictResolver) ? root.sessionVm.conflictResolver : null
                onClosed: root.unloadLazyModal(conflictModalLoader)
            }
        }
    }

    BatchProgressModal {
        id: batchProgressModal
    }

    ForcePushConfirmModal {
        id: forcePushConfirmModal
        objectName: "forcePushConfirmModal"
        branchManager: (root.sessionVm && root.sessionVm.branchManager) ? root.sessionVm.branchManager : null
    }

    Loader {
        id: codeStatsModalLoader
        active: false
        sourceComponent: Component {
            CodeStatsModal {
                objectName: "codeStatsModal"
                codeStatsVm: root.codeStatsVm
                onOpenPluginSettingsRequested: root.openPluginSettingsRequested()
                onClosed: root.unloadLazyModal(codeStatsModalLoader)
            }
        }
    }

    Loader {
        id: secretScanModalLoader
        active: false
        sourceComponent: Component {
            SecretScanModal {
                objectName: "secretScanModal"
                secretScanVm: root.secretScanVm
                historyCleanupEnabled: Boolean(root.pluginsVm && root.pluginsVm.hasEnabledHistoryRewriterPlugin)
                onOpenPluginSettingsRequested: root.openPluginSettingsRequested()
                onHistoryCleanupRequested: Qt.callLater(root.openHistoryRewrite)
                onClosed: root.unloadLazyModal(secretScanModalLoader)
            }
        }
    }

    Loader {
        id: changelogModalLoader
        active: false
        sourceComponent: Component {
            ChangelogModal {
                objectName: "changelogModal"
                changelogVm: root.changelogVm
                onOpenPluginSettingsRequested: root.openPluginSettingsRequested()
                onClosed: root.unloadLazyModal(changelogModalLoader)
            }
        }
    }

    Loader {
        id: historyRewriteModalLoader
        active: false
        sourceComponent: Component {
            HistoryRewriteModal {
                objectName: "historyRewriteModal"
                historyRewriteVm: root.historyRewriteVm
                onOpenPluginSettingsRequested: root.openPluginSettingsRequested()
                onRepositoryRewritten: if (root.sessionVm) root.sessionVm.refreshActiveTab()
                onClosed: root.unloadLazyModal(historyRewriteModalLoader)
            }
        }
    }

    Loader {
        id: codeSearchModalLoader
        active: false
        sourceComponent: Component {
            CodeSearchModal {
                objectName: "codeSearchModal"
                codeSearchVm: root.codeSearchVm
                sessionVm: root.sessionVm
                onOpenPluginSettingsRequested: root.openPluginSettingsRequested()
                onClosed: root.unloadLazyModal(codeSearchModalLoader)
            }
        }
    }

    Connections {
        target: root.sessionVm

        function onActiveTabChanged() {
            if (forcePushConfirmModal.opened) {
                forcePushConfirmModal.close();
            }
            operationToast.dismiss();
            root.remoteDoneKind = "";
            root.remoteDoneMessage = "";
            remoteDoneTimer.stop();
        }
    }

    Connections {
        target: (root.sessionVm && root.sessionVm.conflictResolver) ? root.sessionVm.conflictResolver : null

        function onResolutionApplied() {
            if (root.sessionVm) {
                root.sessionVm.refreshActiveTab();
            }
        }
    }

    // ==========================================
    // LIVE WORKING TREE REACTIVITY (Auto-polling & Window Focus)
    // ==========================================
    Timer {
        interval: 1500
        repeat: true
        running: root.visible && root.sessionVm && root.sessionVm.hasOpenTabs
        onTriggered: {
            if (root.sessionVm) {
                root.sessionVm.checkWorkingTreeUpdates();
            }
        }
    }

    Connections {
        target: Application

        function onStateChanged() {
            if (Application.state === Qt.ApplicationActive && root.sessionVm && root.sessionVm.hasOpenTabs) {
                root.sessionVm.checkWorkingTreeUpdates();
            }
        }
    }
}
