import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

Item {
    id: menusRoot
    readonly property FluxTheme theme: Theme
    readonly property FluxClipboard clipboard: FluxClipboard {}

    property var sessionVm: null
    property var branchManager: null
    // "Explain this commit" and "Summarize before push" show only while AI is on and allowed for the repository
    // (tasks 7b.2 and 7b.3)
    property bool aiExplainAvailable: false
    property int repositoryRevision: 0
    readonly property string repositoryTarget: sessionVm && sessionVm.activeRepoPath
        ? repositoryRevision + "|" + sessionVm.activeRepoPath : ""

    Connections {
        target: menusRoot.sessionVm
        function onActiveTabChanged() {
            ++menusRoot.repositoryRevision;
            editCommitMessageModal.close();
            renameBranchModal.close();
            deleteBranchConfirmDialog.close();
            discardAllConfirmDialog.close();
            deleteTagConfirmDialog.close();
            branchTargetMenu.close();
            branchDropMenu.close();
        }
    }

    function editTargetCommit(sha) {
        const history = branchManager.commitHistory;
        const row = history.indexOfSha(sha);
        if (row < 0) return;
        const commit = history.getCommit(row);
        const head = (commit.structuredDecorations || []).some(function(badge) { return badge.isHead; });
        openEditCommitMessage(commit, head);
    }
    property int pendingRenameOperationId: 0

    signal createBranchRequested(string startPoint)
    signal createTagRequested(string commitSha)
    signal createWorktreeRequested(string target)
    signal createPullRequestRequested(string sourceBranch, string targetBranch)
    signal stashModalRequested()
    signal fileHistoryRequested(string filePath)
    signal explainCommitRequested(string commitSha)
    signal summarizeBranchRequested(string branchName)

    // "origin/x" for a known remote of the repository ("feature/x" is a local branch).
    function isRemoteBranchName(name) {
        const history = menusRoot.branchManager ? menusRoot.branchManager.commitHistory : null;
        if (history && history.isRemoteBranchName) return history.isRemoteBranchName(name);
        return String(name || "").startsWith("origin/");
    }

    function resolvePrimaryLocalBranch(decorations) {
        if (!decorations || !decorations.length) {
            return { name: "", isHead: false };
        }
        let firstLocal = "";
        for (let i = 0; i < decorations.length; ++i) {
            const d = decorations[i];
            if (d && d.type === "local" && d.name) {
                if (d.isHead) {
                    return { name: d.name, isHead: true };
                }
                if (!firstLocal) {
                    firstLocal = d.name;
                }
            }
        }
        return { name: firstLocal, isHead: false };
    }

    function openCommitMenu(sha, subject, decorations) {
        if (!commitContextMenu.acceptsTarget) return;
        commitContextMenu.targetSha = sha || "";
        commitContextMenu.targetSubject = subject || "";
        const localBranch = resolvePrimaryLocalBranch(decorations);
        commitContextMenu.targetLocalBranch = localBranch.name;
        commitContextMenu.openForTarget();
    }

    function openWipMenu() {
        if (!wipContextMenu.acceptsTarget) return;
        wipContextMenu.openForTarget();
    }

    function openStashMenu(sha, subject, selector) {
        if (!stashContextMenu.acceptsTarget) return;
        stashContextMenu.targetSha = sha || "";
        stashContextMenu.targetSubject = subject || "";
        stashContextMenu.targetSelector = selector || "stash@{0}";
        stashContextMenu.openForTarget();
    }

    function openBadgeMenu(name, badgeType, isCurrentHead, commitSha) {
        if (!badgeContextMenu.acceptsTarget) return;
        badgeContextMenu.targetName = name || "";
        badgeContextMenu.badgeType = badgeType || "local";
        badgeContextMenu.isCurrentHead = isCurrentHead || false;
        badgeContextMenu.targetCommitSha = commitSha || "";
        badgeContextMenu.openForTarget();
    }

    // `targetChoices`: the branches of the commit the drop can go to. With more than one, the user picks the
    // target first, then gets the usual actions for it.
    function openBranchDropMenu(sourceBranch, targetBranch, x, y, targetChoices) {
        const choices = targetChoices || [];
        if (choices.length > 1) {
            branchTargetMenu.sourceBranch = sourceBranch || "";
            branchTargetMenu.choices = choices;
            branchTargetMenu.dropX = x;
            branchTargetMenu.dropY = y;
            branchTargetMenu.popup(x, y);
            return;
        }
        branchDropMenu.sourceBranch = sourceBranch || "";
        branchDropMenu.targetBranch = (choices.length === 1 ? choices[0] : targetBranch) || "";
        branchDropMenu.popup(x, y);
    }

    function openChangedFileMenu(filePath) {
        if (!changedFileContextMenu.acceptsTarget) return;
        changedFileContextMenu.targetPath = filePath || "";
        changedFileContextMenu.openForTarget();
    }

    function openEditCommitMessage(commit, isHead) {
        editCommitMessageModal.openForCommit(commit, isHead);
    }

    Connections {
        target: menusRoot.branchManager
        enabled: menusRoot.pendingRenameOperationId !== 0

        function onOperationFinished(operationId, success, message) {
            if (operationId === menusRoot.pendingRenameOperationId) {
                menusRoot.pendingRenameOperationId = 0;
                if (success) renameBranchModal.close();
                else renameErrorText.text = message;
            }
        }
    }

    // ==========================================
    // COMMIT CONTEXT MENU
    // ==========================================
    FluxContextMenu {
        id: commitContextMenu
        contextId: "commit"
        objectName: "commitActionMenu"
        currentTarget: menusRoot.repositoryTarget
        property string targetSha: ""
        property string targetSubject: ""
        property string targetLocalBranch: ""
        definitions: ({
            "commit.pull": {
                label: function() { return qsTr("Pull '%1'").arg(commitContextMenu.targetLocalBranch); },
                available: function() { return commitContextMenu.targetLocalBranch !== ""; },
                run: function() {
                    if (menusRoot.branchManager) {
                        menusRoot.branchManager.pullRemote("", "default", commitContextMenu.targetLocalBranch);
                    }
                }
            },
            "commit.push": {
                label: function() { return qsTr("Push '%1'").arg(commitContextMenu.targetLocalBranch); },
                available: function() { return commitContextMenu.targetLocalBranch !== ""; },
                run: function() {
                    if (menusRoot.branchManager) {
                        menusRoot.branchManager.pushRemote("", false, false, false, false, commitContextMenu.targetLocalBranch);
                    }
                }
            },
            "commit.checkout": {
                label: function() { return qsTr("Checkout commit (%1)").arg((commitContextMenu.targetSha ? commitContextMenu.targetSha.substring(0, 7) : "")); },
                run: function() {
                    if (menusRoot.branchManager) menusRoot.branchManager.checkoutCommit(commitContextMenu.targetSha);
                }
            },
            "commit.editMessage": {
                run: function() { menusRoot.editTargetCommit(commitContextMenu.targetSha); }
            },
            "commit.createBranch": {
                run: function() {
                    menusRoot.createBranchRequested(commitContextMenu.targetSha);
                }
            },
            "commit.createTag": {
                run: function() {
                    menusRoot.createTagRequested(commitContextMenu.targetSha);
                }
            },
            "commit.resetSoft": {
                run: function() {
                    if (menusRoot.branchManager) menusRoot.branchManager.resetCommit(commitContextMenu.targetSha, "soft");
                }
            },
            "commit.resetMixed": {
                run: function() {
                    if (menusRoot.branchManager) menusRoot.branchManager.resetCommit(commitContextMenu.targetSha, "mixed");
                }
            },
            "commit.resetHard": {
                destructive: true,
                run: function() {
                    if (menusRoot.branchManager) menusRoot.branchManager.resetCommit(commitContextMenu.targetSha, "hard");
                }
            },
            "commit.cherryPick": {
                run: function() {
                    if (menusRoot.branchManager) menusRoot.branchManager.cherryPickCommit(commitContextMenu.targetSha);
                }
            },
            "commit.revert": {
                run: function() {
                    if (menusRoot.branchManager) menusRoot.branchManager.revertCommit(commitContextMenu.targetSha);
                }
            },
            "commit.worktree": {
                run: function() {
                    menusRoot.createWorktreeRequested(commitContextMenu.targetSha);
                }
            },
            "commit.explain": {
                available: function() { return menusRoot.aiExplainAvailable && commitContextMenu.targetSha !== ""; },
                run: function() { menusRoot.explainCommitRequested(commitContextMenu.targetSha); }
            },
            "commit.copySha": {
                label: function() { return qsTr("Copy SHA (%1)").arg((commitContextMenu.targetSha ? commitContextMenu.targetSha.substring(0, 7) : "")); },
                run: function() { menusRoot.clipboard.copy(commitContextMenu.targetSha); }
            },
            "commit.copyMessage": {
                run: function() { menusRoot.clipboard.copy(commitContextMenu.targetSubject); }
            }
        })
    }

    // ==========================================
    // WIP ROW CONTEXT MENU
    // ==========================================
    FluxContextMenu {
        id: wipContextMenu
        contextId: "wip"
        objectName: "wipActionMenu"
        currentTarget: menusRoot.repositoryTarget
        definitions: ({
            "wip.discard": {
                destructive: true,
                run: function() { discardAllConfirmDialog.open(); }
            },
            "wip.stash": {
                run: function() {
                    menusRoot.stashModalRequested();
                }
            }
        })
    }

    // ==========================================
    // STASH ROW CONTEXT MENU (GitKraken style)
    // ==========================================
    FluxContextMenu {
        id: stashContextMenu
        contextId: "stash"
        objectName: "stashActionMenu"
        currentTarget: menusRoot.repositoryTarget
        property string targetSha: ""
        property string targetSubject: ""
        property string targetSelector: "stash@{0}"
        definitions: ({
            "stash.pop": {
                label: function() { return qsTr("Pop Stash (%1)").arg(stashContextMenu.targetSelector); },
                available: function() { return Boolean(menusRoot.sessionVm && menusRoot.sessionVm.stashManager && stashContextMenu.targetSha); },
                run: function() { menusRoot.sessionVm.stashManager.runForCommit("pop", stashContextMenu.targetSha); }
            },
            "stash.apply": {
                label: function() { return qsTr("Apply stash (%1)").arg(stashContextMenu.targetSelector); },
                available: function() { return Boolean(menusRoot.sessionVm && menusRoot.sessionVm.stashManager && stashContextMenu.targetSha); },
                run: function() { menusRoot.sessionVm.stashManager.runForCommit("apply", stashContextMenu.targetSha); }
            },
            "stash.drop": {
                label: function() { return qsTr("Delete stash (Drop %1)").arg(stashContextMenu.targetSelector); },
                available: function() { return Boolean(menusRoot.sessionVm && menusRoot.sessionVm.stashManager && stashContextMenu.targetSha); },
                destructive: true,
                run: function() { menusRoot.sessionVm.stashManager.runForCommit("drop", stashContextMenu.targetSha); }
            },
            "stash.copySha": {
                label: function() { return qsTr("Copy SHA (%1)").arg((stashContextMenu.targetSha ? stashContextMenu.targetSha.substring(0, 7) : "")); },
                run: function() { menusRoot.clipboard.copy(stashContextMenu.targetSha); }
            },
            "stash.copyMessage": {
                run: function() { menusRoot.clipboard.copy(stashContextMenu.targetSubject); }
            }
        })
    }

    // ==========================================
    // BRANCH BADGE CONTEXT MENU
    // ==========================================
    FluxContextMenu {
        id: badgeContextMenu
        contextId: "branch"
        objectName: "branchActionMenu"
        currentTarget: menusRoot.repositoryTarget
        property string targetName: ""
        property string badgeType: "local"
        property bool isCurrentHead: false
        readonly property bool targetIsHead: menusRoot.branchManager
            ? menusRoot.branchManager.currentBranch === targetName : isCurrentHead
        property string targetCommitSha: ""

        // Moves the checked-out branch to the commit the badge points at (a branch, remote branch or tag).
        function canResetHere() {
            return !targetIsHead && (targetCommitSha !== "" || targetName !== "");
        }
        function resetHere(mode) {
            if (menusRoot.branchManager)
                menusRoot.branchManager.resetCommit(targetCommitSha || targetName, mode);
        }

        definitions: ({
            "branch.pull": {
                label: function() { return qsTr("Pull '%1'").arg(badgeContextMenu.targetName); },
                available: function() { return badgeContextMenu.badgeType === "local"; },
                run: function() {
                    if (menusRoot.branchManager) {
                        menusRoot.branchManager.pullRemote("", "default", badgeContextMenu.targetName);
                    }
                }
            },
            "branch.push": {
                label: function() { return qsTr("Push '%1'").arg(badgeContextMenu.targetName); },
                available: function() { return badgeContextMenu.badgeType === "local"; },
                run: function() {
                    if (menusRoot.branchManager) {
                        menusRoot.branchManager.pushRemote("", false, false, false, false, badgeContextMenu.targetName);
                    }
                }
            },
            "branch.summarize": {
                label: function() { return qsTr("Summarize '%1' before push with AI...").arg(badgeContextMenu.targetName); },
                available: function() { return menusRoot.aiExplainAvailable && badgeContextMenu.badgeType === "local"; },
                run: function() { menusRoot.summarizeBranchRequested(badgeContextMenu.targetName); }
            },
            "branch.checkout": {
                label: function() { return qsTr("Checkout branch (%1)").arg(badgeContextMenu.badgeType === "remote"
                    ? badgeContextMenu.targetName.replace(/^[^\/]+\//, "")
                    : badgeContextMenu.targetName); },
                available: function() { return badgeContextMenu.badgeType !== "tag" && !badgeContextMenu.targetIsHead; },
                run: function() {
                    if (menusRoot.branchManager) menusRoot.branchManager.checkoutBranch(badgeContextMenu.targetName);
                }
            },
            "branch.checkoutTag": {
                label: function() { return qsTr("Checkout tag (%1)").arg(badgeContextMenu.targetName); },
                available: function() { return badgeContextMenu.badgeType === "tag"; },
                run: function() {
                    if (menusRoot.branchManager) menusRoot.branchManager.checkoutBranch(badgeContextMenu.targetName);
                }
            },
            "branch.merge": {
                label: function() { return qsTr("Merge '%1' into the current branch").arg(badgeContextMenu.targetName); },
                available: function() { return badgeContextMenu.badgeType !== "tag" && !badgeContextMenu.targetIsHead; },
                run: function() {
                    if (menusRoot.branchManager) menusRoot.branchManager.mergeBranch(badgeContextMenu.targetName, true);
                }
            },
            "branch.rebase": {
                label: function() { return qsTr("Rebase the current branch onto '%1'").arg(badgeContextMenu.targetName); },
                available: function() { return badgeContextMenu.badgeType !== "tag" && !badgeContextMenu.targetIsHead; },
                run: function() {
                    if (menusRoot.branchManager) menusRoot.branchManager.rebaseOnto(badgeContextMenu.targetName);
                }
            },
            "branch.resetSoft": {
                available: function() { return badgeContextMenu.canResetHere(); },
                run: function() { badgeContextMenu.resetHere("soft"); }
            },
            "branch.resetMixed": {
                available: function() { return badgeContextMenu.canResetHere(); },
                run: function() { badgeContextMenu.resetHere("mixed"); }
            },
            "branch.resetHard": {
                available: function() { return badgeContextMenu.canResetHere(); },
                destructive: true,
                run: function() { badgeContextMenu.resetHere("hard"); }
            },
            "branch.pullRequest": {
                available: function() { return badgeContextMenu.badgeType !== "tag"; },
                run: function() {
                    const current = (menusRoot.branchManager && menusRoot.branchManager.currentBranch && menusRoot.branchManager.currentBranch !== badgeContextMenu.targetName)
                        ? menusRoot.branchManager.currentBranch : "main";
                    menusRoot.createPullRequestRequested(badgeContextMenu.targetName, current);
                }
            },
            "branch.create": {
                run: function() {
                    menusRoot.createBranchRequested(badgeContextMenu.targetName);
                }
            },
            "branch.createTag": {
                run: function() {
                    menusRoot.createTagRequested(badgeContextMenu.targetCommitSha || badgeContextMenu.targetName);
                }
            },
            "branch.worktree": {
                run: function() {
                    menusRoot.createWorktreeRequested(badgeContextMenu.targetName);
                }
            },
            "branch.rename": {
                available: function() { return badgeContextMenu.badgeType === "local"; },
                run: function() {
                    renameBranchModal.openRenameBranch(badgeContextMenu.targetName);
                }
            },
            "branch.delete": {
                available: function() { return badgeContextMenu.badgeType === "local" && !badgeContextMenu.targetIsHead; },
                destructive: true,
                run: function() {
                    deleteBranchConfirmDialog.openDeleteBranch(badgeContextMenu.targetName);
                }
            },
            "branch.deleteTag": {
                available: function() { return badgeContextMenu.badgeType === "tag"; },
                destructive: true,
                run: function() {
                    deleteTagConfirmDialog.openWithTag(badgeContextMenu.targetName);
                }
            },
            "branch.copyName": {
                run: function() { menusRoot.clipboard.copy(badgeContextMenu.targetName); }
            }
        })
    }

    // ==========================================
    // BRANCH DROP TARGET CHOOSER (several branches on the commit dropped on)
    // ==========================================
    FluxMenu {
        id: branchTargetMenu
        objectName: "branchTargetMenu"
        property string sourceBranch: ""
        property var choices: []
        property real dropX: 0
        property real dropY: 0

        FluxMenuItem {
            enabled: false
            text: qsTr("Drop '%1' on:").arg(branchTargetMenu.sourceBranch)
            font.pixelSize: 11
        }
        FluxMenuSeparator {}
        Instantiator {
            model: branchTargetMenu.choices
            delegate: FluxMenuItem {
                required property var modelData
                objectName: "branchTarget_" + modelData
                text: modelData
                iconName: menusRoot.isRemoteBranchName(modelData) ? "cloud" : "branch"
                font.pixelSize: 11
                onTriggered: {
                    const source = branchTargetMenu.sourceBranch;
                    const target = modelData;
                    const x = branchTargetMenu.dropX;
                    const y = branchTargetMenu.dropY;
                    Qt.callLater(() => menusRoot.openBranchDropMenu(source, target, x, y, [target]));
                }
            }
            onObjectAdded: (index, object) => branchTargetMenu.insertItem(index + 2, object)
            onObjectRemoved: (index, object) => branchTargetMenu.removeItem(object)
        }
    }

    // ==========================================
    // BRANCH DROP ACTION MENU (Drag & Drop Targhetta)
    // ==========================================
    FluxMenu {
        id: branchDropMenu
        property string sourceBranch: ""
        property string targetBranch: ""
        // Checked in the background each time the menu opens: target is behind source on the same
        // line of history. The item keeps its slot while checking, so the entries below never
        // shift under the cursor.
        property bool canFastForward: false
        property bool fastForwardChecking: false

        onAboutToShow: {
            branchDropMenu.canFastForward = false;
            branchDropMenu.fastForwardChecking = !!menusRoot.branchManager;
            if (menusRoot.branchManager) {
                menusRoot.branchManager.requestFastForwardCheck(branchDropMenu.targetBranch, branchDropMenu.sourceBranch);
            }
        }

        Connections {
            target: menusRoot.branchManager
            function onFastForwardCheckReady(targetBranch, sourceBranch, possible) {
                if (targetBranch !== branchDropMenu.targetBranch || sourceBranch !== branchDropMenu.sourceBranch) {
                    return;
                }
                branchDropMenu.canFastForward = possible;
                branchDropMenu.fastForwardChecking = false;
            }
        }

        FluxMenuItem {
            enabled: branchDropMenu.canFastForward
            iconName: branchDropMenu.fastForwardChecking ? "loading" : "fast-forward"
            text: branchDropMenu.fastForwardChecking
                ? qsTr("Checking fast-forward...")
                : (branchDropMenu.canFastForward
                    ? qsTr("Fast-forward '%1' to '%2'").arg(branchDropMenu.targetBranch.replace(/^origin\//, "")).arg(branchDropMenu.sourceBranch)
                    : qsTr("Fast-forward not available"))
            font.pixelSize: 11
            font.bold: true
            onClicked: {
                if (menusRoot.branchManager) {
                    menusRoot.branchManager.fastForwardBranch(branchDropMenu.targetBranch, branchDropMenu.sourceBranch);
                }
            }
        }

        FluxMenuSeparator {}

        FluxMenuItem {
            iconName: "merge"
            text: qsTr("Merge '%1' into '%2'").arg(branchDropMenu.sourceBranch).arg(branchDropMenu.targetBranch)
            font.pixelSize: 11
            font.bold: true
            onClicked: {
                if (menusRoot.branchManager) {
                    menusRoot.branchManager.mergeBranchInto(branchDropMenu.sourceBranch, branchDropMenu.targetBranch, true);
                }
            }
        }

        FluxMenuItem {
            iconName: "rebase"
            text: qsTr("Rebase '%1' onto '%2'").arg(branchDropMenu.sourceBranch).arg(branchDropMenu.targetBranch)
            font.pixelSize: 11
            font.bold: true
            onClicked: {
                if (menusRoot.branchManager) {
                    menusRoot.branchManager.rebaseBranch(branchDropMenu.sourceBranch, branchDropMenu.targetBranch);
                }
            }
        }

        FluxMenuItem {
            iconName: "pull-request"
            text: qsTr("Create pull request ('%1' → '%2')...").arg(branchDropMenu.sourceBranch).arg(branchDropMenu.targetBranch)
            font.pixelSize: 11
            font.bold: true
            onClicked: {
                menusRoot.createPullRequestRequested(branchDropMenu.sourceBranch, branchDropMenu.targetBranch);
            }
        }
    }

    // ==========================================
    // RENAME BRANCH MODAL
    // ==========================================
    Dialog {
        id: renameBranchModal
        title: qsTr("Rename branch")
        modal: true
        width: 400
        height: 205
        padding: 16
        topPadding: 14
        bottomPadding: 14
        anchors.centerIn: Overlay.overlay

        property string targetBranch: ""

        // A rename whose result never arrives (the tab switched, the branch manager moved to another
        // repository) must not block every later rename: closing the dialog forgets it
        onClosed: menusRoot.pendingRenameOperationId = 0

        function openRenameBranch(name) {
            targetBranch = name;
            newBranchNameField.text = name;
            renameErrorText.text = "";
            open();
            newBranchNameField.forceActiveFocus();
        }

        background: FluxModalBackground {}

        header: FluxModalHeader {
            iconName: "edit"
            titleText: qsTr("Rename branch: %1").arg(renameBranchModal.targetBranch)
            onCloseRequested: renameBranchModal.close()
        }

        contentItem: ColumnLayout {
            spacing: 8
            FluxTextField {
                id: newBranchNameField
                Layout.fillWidth: true
                Layout.preferredHeight: 36
                onAccepted: confirmRenameBtn.clicked()
            }
            Text {
                id: renameErrorText
                color: menusRoot.theme.danger
                font.pixelSize: 11
                visible: text.length > 0
            }
        }

        footer: FluxModalFooter {
            horizontalMargin: 14
            Item {
                Layout.fillWidth: true
            }
            FluxActionButton {
                text: qsTr("Cancel")
                Layout.preferredHeight: 32
                onClicked: renameBranchModal.close()
            }
            FluxActionButton {
                id: confirmRenameBtn
                text: qsTr("Rename")
                variant: "primary"
                fontBold: true
                Layout.preferredHeight: 32
                leftPadding: 16
                rightPadding: 16
                onClicked: {
                    const newName = newBranchNameField.text.trim();
                    if (!newName || newName === renameBranchModal.targetBranch) {
                        renameBranchModal.close();
                        return;
                    }
                    if (menusRoot.branchManager) {
                        if (menusRoot.pendingRenameOperationId !== 0) return;
                        if (menusRoot.branchManager.renameBranch(renameBranchModal.targetBranch, newName)) {
                            menusRoot.pendingRenameOperationId = menusRoot.branchManager.lastOperationId;
                        } else {
                            renameErrorText.text = menusRoot.branchManager.statusMessage;
                        }
                    }
                }
            }
        }
    }

    // ==========================================
    // DELETE BRANCH CONFIRM DIALOG
    // ==========================================
    FluxConfirmDialog {
        id: deleteBranchConfirmDialog
        title: qsTr("Confirm branch deletion")
        headerText: qsTr("Delete branch")
        messageText: qsTr("Are you sure you want to permanently delete the branch '%1'?").arg(targetBranch)
        confirmText: qsTr("Delete")
        destructive: true

        property string targetBranch: ""

        function openDeleteBranch(name) {
            targetBranch = name;
            open();
        }

        property string targetRepository: ""
        onAboutToShow: targetRepository = menusRoot.repositoryTarget
        onConfirmed: {
            if (targetRepository !== menusRoot.repositoryTarget || !targetRepository) return;
            if (menusRoot.branchManager) menusRoot.branchManager.deleteBranch(targetBranch, false);
        }
    }

    // ==========================================
    // DISCARD ALL LOCAL CHANGES CONFIRM DIALOG
    // ==========================================
    FluxConfirmDialog {
        id: discardAllConfirmDialog
        objectName: "discardAllConfirmDialog"
        title: qsTr("Confirm discard")
        headerText: qsTr("Discard all local changes")
        messageText: qsTr("Every uncommitted change in the working tree is lost, including untracked files.")
        confirmText: qsTr("Discard all")
        destructive: true

        property string targetRepository: ""
        onAboutToShow: targetRepository = menusRoot.repositoryTarget
        onConfirmed: {
            if (targetRepository !== menusRoot.repositoryTarget || !targetRepository) return;
            const vm = menusRoot.sessionVm;
            if (vm && vm.workingTree && vm.activeRepoPath !== "") vm.workingTree.discardAll(vm.activeRepoPath);
        }
    }

    // ==========================================
    // DELETE TAG CONFIRM DIALOG
    // ==========================================
    FluxConfirmDialog {
        id: deleteTagConfirmDialog
        title: qsTr("Confirm tag deletion")
        headerText: qsTr("Delete tag")
        messageText: qsTr("Are you sure you want to delete the tag '%1'?").arg(targetTag)
        confirmText: qsTr("Delete")
        destructive: true

        property string targetTag: ""

        function openWithTag(name) {
            targetTag = name;
            open();
        }

        property string targetRepository: ""
        onAboutToShow: targetRepository = menusRoot.repositoryTarget
        onConfirmed: {
            if (targetRepository !== menusRoot.repositoryTarget || !targetRepository) return;
            if (menusRoot.branchManager) menusRoot.branchManager.deleteTag(targetTag);
        }
    }

    // ==========================================
    // CHANGED FILE CONTEXT MENU
    // ==========================================
    FluxContextMenu {
        id: changedFileContextMenu
        contextId: "file"
        objectName: "fileActionMenu"
        currentTarget: menusRoot.repositoryTarget
        property string targetPath: ""
        definitions: ({
            "file.history": {
                label: function() { return qsTr("File history (%1)").arg(FluxShortcuts.labels["history.fileHistory"]); },
                run: function() {
                    if (changedFileContextMenu.targetPath !== "") {
                        menusRoot.fileHistoryRequested(changedFileContextMenu.targetPath);
                    }
                }
            },
            "file.copyPath": {
                run: function() { menusRoot.clipboard.copy(changedFileContextMenu.targetPath); }
            }
        })
    }

    // ==========================================
    // EDIT COMMIT MESSAGE MODAL (Reword)
    // ==========================================
    EditCommitMessageModal {
        id: editCommitMessageModal
        branchManager: menusRoot.branchManager
    }
}
