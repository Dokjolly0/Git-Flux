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
    property int pendingRenameOperationId: 0

    signal startMessageEditRequested()
    signal createBranchRequested(string startPoint)
    signal createTagRequested(string commitSha)
    signal createWorktreeRequested(string target)
    signal createPullRequestRequested(string sourceBranch, string targetBranch)
    signal stashModalRequested()
    signal fileHistoryRequested(string filePath)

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
        commitContextMenu.targetSha = sha || "";
        commitContextMenu.targetSubject = subject || "";
        const localBranch = resolvePrimaryLocalBranch(decorations);
        commitContextMenu.targetLocalBranch = localBranch.name;
        commitContextMenu.targetLocalBranchIsHead = localBranch.isHead;
        commitContextMenu.popup();
    }

    function openWipMenu() {
        wipContextMenu.popup();
    }

    function openStashMenu(sha, subject, selector) {
        stashContextMenu.targetSha = sha || "";
        stashContextMenu.targetSubject = subject || "";
        stashContextMenu.targetSelector = selector || "stash@{0}";
        stashContextMenu.stashIndex = UiUtils.resolveStashIndex(stashContextMenu.targetSelector);
        stashContextMenu.popup();
    }

    function openBadgeMenu(name, badgeType, isCurrentHead, commitSha) {
        badgeContextMenu.targetName = name || "";
        badgeContextMenu.badgeType = badgeType || "local";
        badgeContextMenu.isCurrentHead = isCurrentHead || false;
        badgeContextMenu.targetCommitSha = commitSha || "";
        badgeContextMenu.popup();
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
        changedFileContextMenu.targetPath = filePath || "";
        changedFileContextMenu.popup();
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
    FluxMenu {
        id: commitContextMenu
        property string targetSha: ""
        property string targetSubject: ""
        property string targetLocalBranch: ""
        property bool targetLocalBranchIsHead: false

        FluxMenuItem {
            iconName: "pull"
            text: qsTr("Pull '%1'").arg(commitContextMenu.targetLocalBranch)
            visible: commitContextMenu.targetLocalBranch !== ""
            font.pixelSize: 11
            onClicked: {
                if (menusRoot.branchManager) {
                    menusRoot.branchManager.pullRemote("", "default", commitContextMenu.targetLocalBranch);
                }
            }
        }

        FluxMenuItem {
            iconName: "push"
            text: qsTr("Push '%1'").arg(commitContextMenu.targetLocalBranch)
            visible: commitContextMenu.targetLocalBranch !== ""
            font.pixelSize: 11
            onClicked: {
                if (menusRoot.branchManager) {
                    menusRoot.branchManager.pushRemote("", false, false, false, false, commitContextMenu.targetLocalBranch);
                }
            }
        }

        FluxMenuSeparator {
            visible: commitContextMenu.targetLocalBranch !== ""
        }

        FluxMenuItem {
            iconName: "checkout"
            text: qsTr("Checkout commit (%1)").arg((commitContextMenu.targetSha ? commitContextMenu.targetSha.substring(0, 7) : ""))
            font.pixelSize: 11
            onClicked: {
                if (menusRoot.branchManager) menusRoot.branchManager.checkoutCommit(commitContextMenu.targetSha);
            }
        }

        FluxMenuItem {
            iconName: "edit"
            text: qsTr("Edit commit message...")
            font.pixelSize: 11
            onClicked: {
                menusRoot.startMessageEditRequested();
            }
        }

        FluxMenuItem {
            iconName: "branch-create"
            text: qsTr("Create branch at this commit...")
            font.pixelSize: 11
            onClicked: {
                menusRoot.createBranchRequested(commitContextMenu.targetSha);
            }
        }

        FluxMenuItem {
            iconName: "tag"
            text: qsTr("Create tag at this commit...")
            font.pixelSize: 11
            onClicked: {
                menusRoot.createTagRequested(commitContextMenu.targetSha);
            }
        }

        FluxMenuSeparator {}

        FluxMenu {
            title: qsTr("Reset current branch to this commit")

            FluxMenuItem {
                text: qsTr("Soft (--soft): keep changed files staged")
                font.pixelSize: 11
                onClicked: {
                    if (menusRoot.branchManager) menusRoot.branchManager.resetCommit(commitContextMenu.targetSha, "soft");
                }
            }
            FluxMenuItem {
                text: qsTr("Mixed (--mixed): keep files in the working tree")
                font.pixelSize: 11
                onClicked: {
                    if (menusRoot.branchManager) menusRoot.branchManager.resetCommit(commitContextMenu.targetSha, "mixed");
                }
            }
            FluxMenuItem {
                destructive: true
                text: qsTr("Hard (--hard): discard all changes")
                font.pixelSize: 11
                onClicked: {
                    if (menusRoot.branchManager) menusRoot.branchManager.resetCommit(commitContextMenu.targetSha, "hard");
                }
            }
        }

        FluxMenuSeparator {}

        FluxMenuItem {
            iconName: "cherry-pick"
            text: qsTr("Cherry-pick this commit")
            font.pixelSize: 11
            onClicked: {
                if (menusRoot.branchManager) menusRoot.branchManager.cherryPickCommit(commitContextMenu.targetSha);
            }
        }

        FluxMenuItem {
            iconName: "revert"
            text: qsTr("Revert this commit")
            font.pixelSize: 11
            onClicked: {
                if (menusRoot.branchManager) menusRoot.branchManager.revertCommit(commitContextMenu.targetSha);
            }
        }

        FluxMenuItem {
            iconName: "worktree"
            text: qsTr("Create Git worktree at this commit...")
            font.pixelSize: 11
            onClicked: {
                menusRoot.createWorktreeRequested(commitContextMenu.targetSha);
            }
        }

        FluxMenuSeparator {}

        FluxMenuItem {
            iconName: "copy"
            text: qsTr("Copy SHA (%1)").arg((commitContextMenu.targetSha ? commitContextMenu.targetSha.substring(0, 7) : ""))
            font.pixelSize: 11
            onClicked: menusRoot.clipboard.copy(commitContextMenu.targetSha)
        }

        FluxMenuItem {
            iconName: "copy"
            text: qsTr("Copy commit message")
            font.pixelSize: 11
            onClicked: menusRoot.clipboard.copy(commitContextMenu.targetSubject)
        }
    }

    // ==========================================
    // WIP ROW CONTEXT MENU
    // ==========================================
    FluxMenu {
        id: wipContextMenu

        FluxMenuItem {
            iconName: "eraser"
            destructive: true
            text: qsTr("Discard all local changes")
            font.pixelSize: 11
            onClicked: discardAllConfirmDialog.open()
        }

        FluxMenuItem {
            iconName: "stash"
            text: qsTr("Save changes to stash...")
            font.pixelSize: 11
            onClicked: {
                menusRoot.stashModalRequested();
            }
        }
    }

    // ==========================================
    // STASH ROW CONTEXT MENU (GitKraken style)
    // ==========================================
    FluxMenu {
        id: stashContextMenu
        property string targetSha: ""
        property string targetSubject: ""
        property string targetSelector: "stash@{0}"
        property int stashIndex: 0

        FluxMenuItem {
            iconName: "stash-pop"
            text: qsTr("Pop Stash (%1)").arg(stashContextMenu.targetSelector)
            font.pixelSize: 11
            font.bold: true
            onClicked: {
                if (menusRoot.sessionVm && menusRoot.sessionVm.stashManager) {
                    menusRoot.sessionVm.stashManager.pop(stashContextMenu.stashIndex);
                }
            }
        }

        FluxMenuItem {
            iconName: "stash-apply"
            text: qsTr("Apply stash (%1)").arg(stashContextMenu.targetSelector)
            font.pixelSize: 11
            onClicked: {
                if (menusRoot.sessionVm && menusRoot.sessionVm.stashManager) {
                    menusRoot.sessionVm.stashManager.apply(stashContextMenu.stashIndex, false);
                }
            }
        }

        FluxMenuItem {
            iconName: "delete"
            destructive: true
            text: qsTr("Delete stash (Drop %1)").arg(stashContextMenu.targetSelector)
            font.pixelSize: 11
            onClicked: {
                if (menusRoot.sessionVm && menusRoot.sessionVm.stashManager) {
                    menusRoot.sessionVm.stashManager.drop(stashContextMenu.stashIndex);
                }
            }
        }

        FluxMenuSeparator {}

        FluxMenuItem {
            iconName: "copy"
            text: qsTr("Copy SHA (%1)").arg((stashContextMenu.targetSha ? stashContextMenu.targetSha.substring(0, 7) : ""))
            font.pixelSize: 11
            onClicked: menusRoot.clipboard.copy(stashContextMenu.targetSha)
        }

        FluxMenuItem {
            iconName: "copy"
            text: qsTr("Copy stash message")
            font.pixelSize: 11
            onClicked: menusRoot.clipboard.copy(stashContextMenu.targetSubject)
        }
    }

    // ==========================================
    // BRANCH BADGE CONTEXT MENU
    // ==========================================
    FluxMenu {
        id: badgeContextMenu
        property string targetName: ""
        property string badgeType: "local"
        property bool isCurrentHead: false
        property string targetCommitSha: ""

        FluxMenuItem {
            iconName: "pull"
            text: qsTr("Pull '%1'").arg(badgeContextMenu.targetName)
            visible: badgeContextMenu.badgeType === "local"
            font.pixelSize: 11
            onClicked: {
                if (menusRoot.branchManager) {
                    menusRoot.branchManager.pullRemote("", "default", badgeContextMenu.targetName);
                }
            }
        }

        FluxMenuItem {
            iconName: "push"
            text: qsTr("Push '%1'").arg(badgeContextMenu.targetName)
            visible: badgeContextMenu.badgeType === "local"
            font.pixelSize: 11
            onClicked: {
                if (menusRoot.branchManager) {
                    menusRoot.branchManager.pushRemote("", false, false, false, false, badgeContextMenu.targetName);
                }
            }
        }

        FluxMenuSeparator {
            visible: badgeContextMenu.badgeType === "local"
        }

        FluxMenuItem {
            // Remote badges are checked out as their local branch (created with tracking if missing)
            iconName: "checkout"
            text: qsTr("Checkout branch (%1)").arg(badgeContextMenu.badgeType === "remote"
                ? badgeContextMenu.targetName.replace(/^[^\/]+\//, "")
                : badgeContextMenu.targetName)
            visible: badgeContextMenu.badgeType !== "tag" && !badgeContextMenu.isCurrentHead
            font.pixelSize: 11
            onClicked: {
                if (menusRoot.branchManager) menusRoot.branchManager.checkoutBranch(badgeContextMenu.targetName);
            }
        }

        FluxMenuItem {
            iconName: "checkout"
            text: qsTr("Checkout tag (%1)").arg(badgeContextMenu.targetName)
            visible: badgeContextMenu.badgeType === "tag"
            font.pixelSize: 11
            onClicked: {
                if (menusRoot.branchManager) menusRoot.branchManager.checkoutBranch(badgeContextMenu.targetName);
            }
        }

        FluxMenuItem {
            iconName: "merge"
            text: qsTr("Merge '%1' into the current branch").arg(badgeContextMenu.targetName)
            visible: badgeContextMenu.badgeType !== "tag" && !badgeContextMenu.isCurrentHead
            font.pixelSize: 11
            onClicked: {
                if (menusRoot.branchManager) menusRoot.branchManager.mergeBranch(badgeContextMenu.targetName, true);
            }
        }

        FluxMenuItem {
            iconName: "rebase"
            text: qsTr("Rebase the current branch onto '%1'").arg(badgeContextMenu.targetName)
            visible: badgeContextMenu.badgeType !== "tag" && !badgeContextMenu.isCurrentHead
            font.pixelSize: 11
            onClicked: {
                if (menusRoot.branchManager) menusRoot.branchManager.rebaseOnto(badgeContextMenu.targetName);
            }
        }

        FluxMenuItem {
            iconName: "pull-request"
            text: qsTr("Create pull request...")
            visible: badgeContextMenu.badgeType !== "tag"
            font.pixelSize: 11
            onClicked: {
                const current = (menusRoot.branchManager && menusRoot.branchManager.currentBranch && menusRoot.branchManager.currentBranch !== badgeContextMenu.targetName)
                    ? menusRoot.branchManager.currentBranch : "main";
                menusRoot.createPullRequestRequested(badgeContextMenu.targetName, current);
            }
        }

        FluxMenuSeparator {
            visible: badgeContextMenu.badgeType !== "tag"
        }

        FluxMenuItem {
            iconName: "branch-create"
            text: qsTr("Create branch from here...")
            font.pixelSize: 11
            onClicked: {
                menusRoot.createBranchRequested(badgeContextMenu.targetName);
            }
        }

        FluxMenuItem {
            iconName: "tag"
            text: qsTr("Create tag from here...")
            font.pixelSize: 11
            onClicked: {
                menusRoot.createTagRequested(badgeContextMenu.targetCommitSha || badgeContextMenu.targetName);
            }
        }

        FluxMenuItem {
            iconName: "worktree"
            text: qsTr("Create Git worktree...")
            font.pixelSize: 11
            onClicked: {
                menusRoot.createWorktreeRequested(badgeContextMenu.targetName);
            }
        }

        FluxMenuSeparator {}

        FluxMenuItem {
            iconName: "edit"
            text: qsTr("Rename branch...")
            visible: badgeContextMenu.badgeType === "local"
            font.pixelSize: 11
            onClicked: {
                renameBranchModal.openRenameBranch(badgeContextMenu.targetName);
            }
        }

        FluxMenuItem {
            iconName: "delete"
            destructive: true
            text: qsTr("Delete branch...")
            visible: badgeContextMenu.badgeType === "local" && !badgeContextMenu.isCurrentHead
            font.pixelSize: 11
            onClicked: {
                deleteBranchConfirmDialog.openDeleteBranch(badgeContextMenu.targetName);
            }
        }

        FluxMenuItem {
            iconName: "delete"
            destructive: true
            text: qsTr("Delete tag...")
            visible: badgeContextMenu.badgeType === "tag"
            font.pixelSize: 11
            onClicked: {
                deleteTagConfirmDialog.openWithTag(badgeContextMenu.targetName);
            }
        }

        FluxMenuItem {
            iconName: "copy"
            text: qsTr("Copy name")
            font.pixelSize: 11
            onClicked: menusRoot.clipboard.copy(badgeContextMenu.targetName)
        }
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

        onConfirmed: {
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

        onConfirmed: {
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

        onConfirmed: {
            if (menusRoot.branchManager) menusRoot.branchManager.deleteTag(targetTag);
        }
    }

    // ==========================================
    // CHANGED FILE CONTEXT MENU
    // ==========================================
    FluxMenu {
        id: changedFileContextMenu
        property string targetPath: ""

        FluxMenuItem {
            iconName: "history"
            text: qsTr("File history (%1)").arg(FluxShortcuts.labels["history.fileHistory"])
            font.pixelSize: 11
            font.bold: true
            onClicked: {
                if (changedFileContextMenu.targetPath !== "") {
                    menusRoot.fileHistoryRequested(changedFileContextMenu.targetPath);
                }
            }
        }

        FluxMenuItem {
            iconName: "copy"
            text: qsTr("Copy file path")
            font.pixelSize: 11
            onClicked: menusRoot.clipboard.copy(changedFileContextMenu.targetPath)
        }
    }

    // ==========================================
    // EDIT COMMIT MESSAGE MODAL (Reword)
    // ==========================================
    EditCommitMessageModal {
        id: editCommitMessageModal
        branchManager: menusRoot.branchManager
    }
}
