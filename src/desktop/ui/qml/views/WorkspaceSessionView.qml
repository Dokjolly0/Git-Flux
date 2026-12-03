import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

Rectangle {
    id: root
    readonly property FluxTheme theme: FluxTheme {}
    color: theme.canvas

    property var sessionVm: null
    // Network operation in progress ("fetch", "pull", "push" or ""): runs in the background, the
    // window stays usable; the buttons only wait for it (not for local operations or reloads).
    readonly property string remoteOperation: (sessionVm && sessionVm.branchManager) ? sessionVm.branchManager.remoteOperation : ""
    readonly property bool hasWipChanges: Boolean(sessionVm && sessionVm.workingTree && !sessionVm.workingTree.isClean)
    readonly property int stashCount: (sessionVm && sessionVm.stashManager) ? sessionVm.stashManager.stashCount : 0
    readonly property bool hasStashes: stashCount > 0
    readonly property var terminalVm: (sessionVm && sessionVm.terminal) ? sessionVm.terminal : null
    readonly property bool isTerminalVisible: Boolean(terminalVm && terminalVm.isVisible)

    signal returnToHomeRequested()

    signal quickOpenRequested()
    signal settingsRequested()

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
        }

        // ==========================================
        // 1.1 MAIN GIT ACTIONS TOOLBAR (Modern Floating Capsule Controls)
        // ==========================================
        Rectangle {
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

            // CENTER: Git Operations Block (Pull, Push, Branch, Stash, Pop)
            RowLayout {
                anchors.centerIn: parent
                spacing: 8

                // 1. PULL CAPSULE SPLIT BUTTON
                FluxSplitButton {
                    iconName: (root.remoteOperation === "pull" || root.remoteOperation === "fetch") ? "loading" : "pull"
                    text: root.remoteOperation === "pull" ? "Pull..." : (root.remoteOperation === "fetch" ? "Fetch..." : "Pull")
                    mainEnabled: root.remoteOperation === ""
                    onMainClicked: {
                        if (root.sessionVm && root.sessionVm.branchManager) {
                            root.sessionVm.branchManager.pullRemote("origin", "default");
                        }
                    }

                    FluxMenuItem {
                        iconName: "pull"
                        text: "Pull (Default: Fast-Forward)"
                        font.pixelSize: 11
                        onClicked: {
                            if (root.sessionVm && root.sessionVm.branchManager) {
                                root.sessionVm.branchManager.pullRemote("origin", "default");
                            }
                        }
                    }
                    FluxMenuItem {
                        iconName: "rebase"
                        text: qsTr("Pull with rebase (--rebase)")
                        font.pixelSize: 11
                        onClicked: {
                            if (root.sessionVm && root.sessionVm.branchManager) {
                                root.sessionVm.branchManager.pullRemote("origin", "rebase");
                            }
                        }
                    }
                    FluxMenuItem {
                        iconName: "fast-forward"
                        text: qsTr("Pull fast-forward only (--ff-only)")
                        font.pixelSize: 11
                        onClicked: {
                            if (root.sessionVm && root.sessionVm.branchManager) {
                                root.sessionVm.branchManager.pullRemote("origin", "ff-only");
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
                                root.sessionVm.branchManager.fetchRemote("origin", true);
                            }
                        }
                    }
                }

                // 2. PUSH CAPSULE SPLIT BUTTON
                FluxSplitButton {
                    iconName: root.remoteOperation === "push" ? "loading" : "push"
                    text: root.remoteOperation === "push" ? "Push..." : "Push"
                    mainEnabled: root.remoteOperation === ""
                    onMainClicked: {
                        if (root.sessionVm && root.sessionVm.branchManager) {
                            root.sessionVm.branchManager.pushRemote("origin", false, false, false);
                        }
                    }

                    FluxMenuItem {
                        iconName: "push"
                        text: "Push (Default)"
                        font.pixelSize: 11
                        onClicked: {
                            if (root.sessionVm && root.sessionVm.branchManager) {
                                root.sessionVm.branchManager.pushRemote("origin", false, false, false);
                            }
                        }
                    }
                    FluxMenuItem {
                        iconName: "upload"
                        text: qsTr("Push & set upstream (-u)")
                        font.pixelSize: 11
                        onClicked: {
                            if (root.sessionVm && root.sessionVm.branchManager) {
                                root.sessionVm.branchManager.pushRemote("origin", true, false, false);
                            }
                        }
                    }
                    FluxMenuItem {
                        iconName: "warning"
                        text: qsTr("Safe push with force-with-lease")
                        font.pixelSize: 11
                        onClicked: {
                            if (root.sessionVm && root.sessionVm.branchManager) {
                                root.sessionVm.branchManager.pushRemote("origin", false, true, false);
                            }
                        }
                    }
                    FluxMenuItem {
                        iconName: "tag"
                        text: qsTr("Push with all tags (--tags)")
                        font.pixelSize: 11
                        onClicked: {
                            if (root.sessionVm && root.sessionVm.branchManager) {
                                root.sessionVm.branchManager.pushRemote("origin", false, false, true);
                            }
                        }
                    }
                }

                // 3. BRANCH BUTTON (Creates branch at HEAD)
                TopBarCapsuleButton {
                    iconName: "branch-create"
                    text: "Branch"
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Create a new branch from the current branch (HEAD)")
                    onClicked: {
                        createBranchModal.openWithStartPoint("");
                    }
                }

                // 4. STASH CAPSULE SPLIT BUTTON (Shown only when WIP has local changes)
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
                        stashModal.open();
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
                            stashModal.open();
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
                            stashModal.open();
                        }
                    }
                }

                // 5. QUICK POP CAPSULE SPLIT BUTTON (Shown only when at least one stash exists)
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
                            stashModal.open();
                        }
                    }
                }
            }

            // RIGHT SIDE: Terminal toggle + Branch & Remote modal + Background progress indicator
            RowLayout {
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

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
                            text: "Terminal"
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

                TopBarCapsuleButton {
                    iconName: "settings"
                    text: "Branch & Sync..."
                    textColor: root.theme.textSecondary
                    onClicked: {
                        branchModal.open();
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

        // ==========================================
        // 1.05. OPERATION NOTIFICATION TOAST BANNER (Push, Pull, etc.)
        // ==========================================
        Rectangle {
            id: notificationBanner
            Layout.fillWidth: true
            Layout.leftMargin: visible ? 8 : 0
            Layout.rightMargin: visible ? 8 : 0
            Layout.topMargin: visible ? 6 : 0
            Layout.preferredHeight: visible ? 36 : 0
            visible: bannerText.text !== ""
            radius: 10
            color: bannerIsError ? root.theme.dangerBg : root.theme.successBg
            border.color: bannerIsError ? root.theme.danger : root.theme.success
            border.width: 1
            clip: true

            property bool bannerIsError: false

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 10
                spacing: 8

                FluxIcon {
                    theme: root.theme
                    name: notificationBanner.bannerIsError ? "warning" : "success"
                    size: 15
                    color: notificationBanner.bannerIsError ? root.theme.danger : root.theme.success
                }

                Text {
                    id: bannerText
                    text: ""
                    color: root.theme.selectionText
                    font.bold: true
                    font.pixelSize: 11
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }

                FluxIconButton {
                    Layout.preferredWidth: 24
                    Layout.preferredHeight: 24
                    iconName: "close"
                    iconSize: 13
                    cornerRadius: root.theme.radiusXs
                    hoverColor: Qt.alpha(root.theme.selectionText, 0.15)
                    iconColor: root.theme.selectionText
                    hoverIconColor: root.theme.selectionText
                    onClicked: bannerText.text = ""
                }
            }

            Timer {
                id: bannerTimer
                interval: 6000
                onTriggered: bannerText.text = ""
            }
        }

        // Commit and rebase failures (hooks, identity, index.lock, rebase errors) reach the banner
        Connections {
            target: (root.sessionVm && root.sessionVm.commitBox) ? root.sessionVm.commitBox : null

            function onCommitFailed(message) {
                notificationBanner.bannerIsError = true;
                bannerText.text = message;
                bannerTimer.restart();
            }
        }

        Connections {
            target: root.sessionVm

            function onRebaseFailed(message) {
                notificationBanner.bannerIsError = true;
                bannerText.text = message;
                bannerTimer.restart();
            }
        }

        Connections {
            target: (root.sessionVm && root.sessionVm.branchManager) ? root.sessionVm.branchManager : null

            function onOperationCompleted(success, message) {
                notificationBanner.bannerIsError = !success;
                bannerText.text = message;
                bannerTimer.restart();
            }

            function onForcePushConfirmationRequested(remoteName, branchName, setUpstream, tags, requiresUnconditionalForce, reasonSummary, details) {
                forcePushConfirmModal.openForRequest(
                    remoteName, branchName, setUpstream, tags, requiresUnconditionalForce, reasonSummary, details
                );
            }
        }

        // ==========================================
        // 1.1. REBASE INTERACTIVE STATUS BANNER
        // ==========================================
        Rectangle {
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
            Layout.fillWidth: true
            Layout.fillHeight: true
            sessionVm: root.sessionVm
            onNoticeRequested: function (message) {
                if (!message) return;
                notificationBanner.bannerIsError = true;
                bannerText.text = message;
                bannerTimer.restart();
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
                    conflictModal.open();
                }
            }
            onCreateWorktreeRequested: function (target) {
                createWorktreeModal.openWithTarget(target);
            }
            onStashModalRequested: function () {
                stashModal.open();
            }
        }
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

    BranchManagerModal {
        id: branchModal
        branchManager: (root.sessionVm && root.sessionVm.branchManager) ? root.sessionVm.branchManager : null
    }

    StashManagerModal {
        id: stashModal
        stashManager: (root.sessionVm && root.sessionVm.stashManager) ? root.sessionVm.stashManager : null
    }

    ConflictResolverModal {
        id: conflictModal
        conflictResolver: (root.sessionVm && root.sessionVm.conflictResolver) ? root.sessionVm.conflictResolver : null
    }

    BatchProgressModal {
        id: batchProgressModal
    }

    ForcePushConfirmModal {
        id: forcePushConfirmModal
        branchManager: (root.sessionVm && root.sessionVm.branchManager) ? root.sessionVm.branchManager : null
    }

    Connections {
        target: root.sessionVm

        function onActiveTabIndexChanged() {
            if (forcePushConfirmModal.opened) {
                forcePushConfirmModal.close();
            }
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
