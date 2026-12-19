import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import "../themes"
import GitFlux.Native

Rectangle {
    id: root
    readonly property FluxTheme theme: Theme
    color: theme.canvas
    implicitWidth: 1000
    implicitHeight: 700

    property var sessionVm: null
    property var aiEvidenceVm: null
    // "Explain selection" (task 7b.2): a commit, or one block of the diff on screen. Its own view model, so the
    // commit box's preview is never touched.
    property var aiExplainVm: null
    property int aiExplainRevision: 0
    readonly property string activeRepoId: (root.sessionVm && root.sessionVm.activeRepoId) ? root.sessionVm.activeRepoId : ""
    readonly property bool aiExplainAllowed: {
        if (!root.aiExplainVm || !root.aiExplainVm.aiEnabled || !root.sessionVm || !root.sessionVm.activeRepoPath) return false;
        root.aiExplainRevision; // re-evaluated when the per-repository modes change
        return root.aiExplainVm.isAvailableFor(root.activeRepoId);
    }
    // A block can be explained when the diff on screen is one GitFlux can read again: a commit's file, or a staged
    // or unstaged file (not an untracked one, a range of commits or a line history)
    readonly property bool aiExplainHunkAvailable: {
        if (!root.aiExplainAllowed || !root.isDiffOpen || !root.selectedFile || root.isLineHistoryMode) return false;
        if (root.workingDiff) return root.selectedFile.kind !== "untracked" && root.selectedFile.kind !== "Untracked";
        if (root.isMultiSelectMode) return root.activeDiffCommitSha !== "";
        return Boolean(root.selectedCommit && root.selectedCommit.sha && root.selectedCommit.sha !== "WIP"
            && !root.isStashSelected);
    }
    property var branchManager: (sessionVm && sessionVm.branchManager) ? sessionVm.branchManager : null
    readonly property var terminalVm: (sessionVm && sessionVm.terminal) ? sessionVm.terminal : null
    // Panel sizes of the last run (absent in QML-only tests, which keep the defaults)
    readonly property var layoutVm: (typeof sessionLayoutVm !== "undefined") ? sessionLayoutVm : null
    property var selectedCommit: null
    property var commitFiles: []
    property var selectedFile: null
    property bool isDiffOpen: false
    // A pinned working tree can show a local diff while a commit (or range) stays selected.
    property bool workingDiff: false
    readonly property var workingTree: sessionVm ? sessionVm.workingTree : null
    readonly property bool statusReady: Boolean(workingTree && sessionVm.activeRepoPath
        && workingTree.statusRepoPath === sessionVm.activeRepoPath)
    // Path to show again once the files of a newly selected commit arrive (diff kept open across commits)
    property string pendingDiffPath: ""
    // Selection made by the panel itself (list reloaded or filtered), not by the user
    property bool autoSelecting: false
    // In a file history or a line history, an open diff sits next to a sidebar (commit list over the commit
    // details/files). Outside this temporary mode the user controls the review layout.
    readonly property bool useDiffSidebar: root.isDiffOpen && !root.workingDiff && Boolean(root.branchManager
        && (root.branchManager.fileHistoryPath !== "" || root.branchManager.lineHistoryActive))
    readonly property var appSettingsVm: (typeof settingsVm !== "undefined") ? settingsVm : null
    // The session's effective diff profile: settings, or the workspace's own value
    readonly property var layoutCoordinator: root.sessionVm ? root.sessionVm.layoutCoordinator : null
    readonly property bool sidebarOnRight: root.layoutCoordinator
        ? root.layoutCoordinator.diffProfile.sidebarSide === "right"
        : Boolean(root.appSettingsVm && root.appSettingsVm.diffSidebarSide === "right")
    readonly property bool isMultiSelectMode: Boolean(root.branchManager && root.branchManager.hasRawMultiSelection)
    // Line history (history of a selection): the list holds the commits that changed a block of lines; each
    // opens straight on that block (no commit files needed), or on the whole file when lineHistoryFullFile
    readonly property bool isLineHistoryMode: Boolean(root.branchManager && root.branchManager.lineHistoryActive)
    property bool lineHistoryFullFile: false
    readonly property int selectedCommitRow: (root.selectedCommit && root.branchManager && root.branchManager.commitHistory)
        ? root.branchManager.commitHistory.indexOfSha(root.selectedCommit.sha) : -1
    readonly property string lineHistoryLabel: {
        if (!root.isLineHistoryMode || !root.branchManager) return "";
        const c = root.selectedCommit;
        const known = c && c.touchesSelection === true && c.lineRangeStart > 0;
        const path = (c && c.historyPath) ? c.historyPath : root.branchManager.lineHistoryPath;
        const first = known ? c.lineRangeStart : root.branchManager.lineHistoryStartLine;
        const last = known ? c.lineRangeEnd : root.branchManager.lineHistoryEndLine;
        if (c && c.touchesSelection !== true) return qsTr("%1 · this commit did not change the selected lines").arg(path);
        if (c && c.lineBlockDeleted === true) return qsTr("%1 · the selected lines were removed here").arg(path);
        return qsTr("%1 · lines %2–%3").arg(path).arg(first).arg(last);
    }
    readonly property string multiSelectViewMode: (root.branchManager && root.branchManager.multiSelectViewMode) ? root.branchManager.multiSelectViewMode : "total"
    property var multiCommitSummary: null
    property var multiCommitGroups: []
    property string activeDiffCommitSha: ""
    property var activeDiffFileCommits: []
    readonly property bool isWipSelected: (!root.isMultiSelectMode && root.selectedCommit !== null && root.selectedCommit.sha === "WIP")
    readonly property bool isStashSelected: (!root.isMultiSelectMode && root.selectedCommit !== null && root.selectedCommit.isStash === true)

    signal createBranchRequested(string startPoint)
    signal createPullRequestRequested(string sourceBranch, string targetBranch)
    signal createTagRequested(string commitSha)
    signal createWorktreeRequested(string target)
    signal stashModalRequested()
    // A conflicted WIP file was opened: the session view shows the 3-way resolver.
    signal conflictResolveRequested(string filePath)
    // Short message for the session banner (e.g. "These lines have no history yet")
    signal noticeRequested(string message)

    Connections {
        target: root.aiExplainVm
        function onAvailabilityChanged() { root.aiExplainRevision++; }
        function onLineRequested(repositoryPath, source, commit, path, newLine) {
            if (root.sessionVm && repositoryPath === root.sessionVm.activeRepoPath) root.showExplainedLine(source, commit, path, newLine);
        }
    }

    function openAiExplain() {
        aiExplainLoader.active = true;
        return aiExplainLoader.item;
    }

    // "Explain this commit with AI": the commit against its first parent (the dialog offers the others of a merge)
    function explainCommit(sha) {
        if (!root.aiExplainAllowed || !sha) return false;
        const dialog = root.openAiExplain();
        if (!dialog.openForCommit(root.sessionVm.activeRepoPath, root.activeRepoId, sha)) {
            aiExplainLoader.active = false;
            return false;
        }
        return true;
    }

    // "Summarize before push with AI": the branch's commits after a local base; nothing is fetched or pushed
    function summarizeBranch(branchName) {
        if (!root.aiExplainAllowed || !branchName) return false;
        const dialog = root.openAiExplain();
        if (!dialog.openForRange(root.sessionVm.activeRepoPath, root.activeRepoId, branchName)) {
            aiExplainLoader.active = false;
            return false;
        }
        return true;
    }

    // "Explain this block with AI": `range` from DiffViewerPanel.parseHunkHeader, for the diff on screen
    function explainHunk(range) {
        if (!root.aiExplainHunkAvailable || !range || !root.sessionVm.commitDiffViewer) return false;
        const viewer = root.sessionVm.commitDiffViewer;
        const hunk = {
            path: viewer.filePath || root.selectedFile.path,
            oldPath: viewer.oldPath || "",
            oldStart: range.oldStart, oldCount: range.oldCount, newStart: range.newStart, newCount: range.newCount
        };
        if (root.workingDiff) {
            hunk.source = root.selectedFile.isStaged === true ? "staged" : "unstaged";
        } else {
            hunk.source = "commit";
            hunk.commit = root.activeDiffCommitSha !== "" ? root.activeDiffCommitSha : root.selectedCommit.sha;
        }
        const dialog = root.openAiExplain();
        if (!dialog.openForHunk(root.sessionVm.activeRepoPath, root.activeRepoId, hunk)) {
            aiExplainLoader.active = false;
            return false;
        }
        return true;
    }

    // A link of the explanation: the file of the selection, scrolled to the line (marked on the new side)
    function showExplainedLine(source, commit, path, newLine) {
        if (!root.sessionVm || !root.sessionVm.commitDiffViewer || !path) return;
        const viewer = root.sessionVm.commitDiffViewer;
        viewer.setHighlightRange(newLine, newLine);
        root.pendingDiffPath = "";
        root.activeDiffCommitSha = "";
        root.activeDiffFileCommits = [];
        if (source === "range") {
            // The combined diff of the range: from where the branch left the base to its tip
            const base = root.aiExplainVm ? root.aiExplainVm.parent : "";
            if (!base) return;
            root.workingDiff = false;
            root.selectedFile = {path: path, isStaged: false};
            root.isDiffOpen = true;
            repositoryDock.showDiff();
            viewer.loadCommitRangeFileDiff(root.sessionVm.activeRepoPath, base, commit, path);
            return;
        }
        if (source === "commit") {
            root.workingDiff = false;
            root.selectedFile = {path: path, isStaged: false};
            root.isDiffOpen = true;
            repositoryDock.showDiff();
            viewer.loadCommitFileDiff(root.sessionVm.activeRepoPath, commit, path);
            return;
        }
        if (!root.statusReady) return;
        const staged = source === "staged";
        const files = root.workingTree.workingFiles || [];
        let file = null;
        for (let i = 0; i < files.length && !file; ++i) {
            if (files[i].path === path && (files[i].isStaged === true) === staged) file = files[i];
        }
        if (!file) {
            root.noticeRequested(qsTr("%1 is no longer among the changes.").arg(path));
            return;
        }
        root.workingDiff = true;
        root.selectedFile = file;
        root.isDiffOpen = true;
        repositoryDock.showDiff();
        viewer.loadDiff(root.sessionVm.activeRepoPath, file.path, staged ? "staged" : "unstaged");
    }

    property string draggingBranchName: ""
    property string hoveredTargetBranch: ""
    property real dragCursorRootX: 0
    property real dragCursorRootY: 0

    // Commit message editing (reword): new SHA to select once history reloads / after reword
    property string pendingSelectSha: ""
    property string rewordedSelectSha: ""

    readonly property bool selectedIsHead: {
        if (!root.selectedCommit || root.isWipSelected) return false;
        const decs = root.selectedCommit.structuredDecorations;
        if (!decs) return false;
        for (let i = 0; i < decs.length; ++i) {
            if (decs[i] && decs[i].isHead) return true;
        }
        return false;
    }

    function clearBranchDrag() {
        commitGraphTable.resetDragOverlay();
        root.draggingBranchName = "";
        root.hoveredTargetBranch = "";
        dragGhostBadge.visible = false;
    }

    function updateDragGhostAndTarget(rootX, rootY) {
        root.dragCursorRootX = rootX;
        root.dragCursorRootY = rootY;

        const maxX = Math.max(0, root.width - dragGhostBadge.width - 8);
        const maxY = Math.max(0, root.height - dragGhostBadge.height - 8);
        dragGhostBadge.x = Math.max(4, Math.min(maxX, rootX + 14));
        dragGhostBadge.y = Math.max(4, Math.min(maxY, rootY + 14));
        dragGhostBadge.visible = true;

        root.refreshHoveredTarget();
    }

    function refreshHoveredTarget() {
        if (root.draggingBranchName === "") {
            if (root.hoveredTargetBranch !== "") {
                root.hoveredTargetBranch = "";
            }
            return;
        }
        const nextTarget = commitGraphTable.findBranchAtHostPos(
            root, root.dragCursorRootX, root.dragCursorRootY, root.draggingBranchName);
        if (root.hoveredTargetBranch !== nextTarget) {
            root.hoveredTargetBranch = nextTarget;
        }
    }

    function startMessageEdit() {
        if (!root.selectedCommit || root.isWipSelected || root.isStashSelected || !root.branchManager) return;
        graphMenus.openEditCommitMessage(root.selectedCommit, root.selectedIsHead);
    }

    function selectCommitBySha(sha) {
        if (!sha || !root.branchManager || !root.branchManager.commitHistory) return false;
        const idx = root.branchManager.commitHistory.indexOfSha(sha);
        if (idx < 0) return false;
        root.selectCommitByIndex(idx);
        return true;
    }

    // The search box stays visible in the diff sidebar: no need to close the diff
    function focusCommitSearch() {
        repositoryDock.showGraph();
        commitGraphTable.focusCommitSearch();
    }

    function openFileHistoryPicker() {
        fileHistoryModal.openModal();
    }

    function selectFileForHistory(filePath) {
        fileHistoryModal.close();
        if (root.isDiffOpen) {
            root.closeFileDiff();
        }
        if (root.branchManager) {
            root.branchManager.loadFileHistory(filePath);
        }
    }

    function selectCommitByIndex(idx) {
        if (!root.branchManager || !root.branchManager.commitHistory) return;
        const model = root.branchManager.commitHistory;
        const count = model.rowCount();
        if (idx < 0 || idx >= count) return;
        commitGraphTable.setCurrentIndexAndContain(idx);
        const commit = model.getCommit(idx);
        root.selectCommit(commit);
    }

    function autoSelectFirstCommit() {
        if (!root.branchManager || !root.branchManager.commitHistory) {
            root.selectedCommit = null;
            root.commitFiles = [];
            root.selectedFile = null;
            root.isDiffOpen = false;
            return;
        }
        const model = root.branchManager.commitHistory;
        if (model.rowCount() > 0) {
            root.selectCommitByIndex(0);
        } else {
            root.selectedCommit = null;
            root.commitFiles = [];
            root.selectedFile = null;
            root.isDiffOpen = false;
        }
    }

    function preserveOrAutoSelect() {
        if (!root.branchManager || !root.branchManager.commitHistory) {
            root.selectedCommit = null;
            root.commitFiles = [];
            root.selectedFile = null;
            root.isDiffOpen = false;
            return;
        }
        const model = root.branchManager.commitHistory;
        const rowCount = model.rowCount();
        if (rowCount === 0) {
            root.selectedCommit = null;
            root.commitFiles = [];
            root.selectedFile = null;
            root.isDiffOpen = false;
            return;
        }

        if (root.pendingSelectSha !== "") {
            const pending = root.pendingSelectSha;
            root.pendingSelectSha = "";
            if (root.selectCommitBySha(pending)) return;
        }

        if (root.selectedCommit) {
            const prevSha = root.selectedCommit.sha;
            if (prevSha === "WIP") {
                const firstCommit = model.getCommit(0);
                if (firstCommit && firstCommit.sha === "WIP") {
                    commitGraphTable.setCurrentIndexOnly(0);
                    root.selectedCommit = firstCommit;
                    return;
                }
            } else {
                const idx = model.indexOfSha(prevSha);
                if (idx >= 0) {
                    commitGraphTable.setCurrentIndexOnly(idx);
                    root.selectedCommit = model.getCommit(idx);
                    return;
                }
            }
        }

        // A reload or a search filter must not open the file history diff by itself
        root.autoSelecting = true;
        root.autoSelectFirstCommit();
        root.autoSelecting = false;
    }

    function handleCommitRowClick(rowIndex, modifiers) {
        if (!root.branchManager || !root.branchManager.commitHistory) return;
        // No multi-selection in a line history: there is no commit file list to compare
        const isShift = !root.inLineHistory() && (modifiers & Qt.ShiftModifier) !== 0;
        const isCtrl = !root.inLineHistory() && (modifiers & Qt.ControlModifier) !== 0;

        if (isShift && root.branchManager.commitHistory.isSelectableCommitRow(rowIndex)) {
            if (root.branchManager.selectCommitRangeTo(rowIndex)) {
                commitGraphTable.setCurrentIndexAndContain(rowIndex);
                if (!root.selectedCommit) {
                    root.selectedCommit = root.branchManager.commitHistory.getCommit(rowIndex);
                }
                if (!root.workingDiff || !repositoryDock.stagingPinned) {
                    root.selectedFile = null;
                    root.isDiffOpen = false;
                }
                root.activeDiffCommitSha = "";
                root.activeDiffFileCommits = [];
            }
            return;
        }
        if (isCtrl && root.branchManager.commitHistory.isSelectableCommitRow(rowIndex)) {
            if (root.branchManager.toggleCommitSelectionAt(rowIndex)) {
                commitGraphTable.setCurrentIndexOnly(rowIndex);
                if (!root.selectedCommit) {
                    root.selectedCommit = root.branchManager.commitHistory.getCommit(rowIndex);
                }
                if (!root.workingDiff || !repositoryDock.stagingPinned) {
                    root.selectedFile = null;
                    root.isDiffOpen = false;
                }
                root.activeDiffCommitSha = "";
                root.activeDiffFileCommits = [];
            }
            return;
        }
        root.selectCommitByIndex(rowIndex);
    }

    // Read from the viewmodel, not the isLineHistoryMode binding: the list is reset before the mode signal
    function inLineHistory() {
        return Boolean(root.branchManager && root.branchManager.lineHistoryActive);
    }

    function selectCommit(commit) {
        if (root.inLineHistory() && commit && commit.sha !== "WIP") {
            root.selectLineHistoryCommit(commit);
            return;
        }
        const wasDiffOpen = root.isDiffOpen;
        const historyPath = (root.branchManager && root.branchManager.fileHistoryPath) ? root.branchManager.fileHistoryPath : "";
        const keepWorkingDiff = wasDiffOpen && root.workingDiff && commit && historyPath === ""
            && repositoryDock.stagingPinned;
        // File history follows the chosen file. A pinned working tree owns its local diff.
        const followPath = (!commit || commit.sha === "WIP" || root.isMultiSelectMode) ? ""
            : ((historyPath !== "" && (wasDiffOpen || !root.autoSelecting)) ? historyPath : "");
        root.selectedCommit = commit;
        if (!keepWorkingDiff) {
            root.workingDiff = false;
            root.selectedFile = followPath !== "" ? {path: followPath, isStaged: false} : null;
            root.isDiffOpen = followPath !== "";
        }
        root.pendingDiffPath = followPath;
        root.commitFiles = [];
        root.multiCommitSummary = null;
        root.multiCommitGroups = [];
        root.activeDiffCommitSha = "";
        root.activeDiffFileCommits = [];
        commitInspectorPane.resetForCommitSelection();
        if (root.branchManager) {
            root.branchManager.setSelectionAnchorSha(commit ? commit.sha : "");
        }
        if (wasDiffOpen && !root.isDiffOpen) {
            if (root.sessionVm && root.sessionVm.commitDiffViewer) {
                root.sessionVm.commitDiffViewer.clear();
            }
            memoryReclaimTimer.restart();
        }
        if (!commit || !root.branchManager) {
            if (root.sessionVm && root.sessionVm.commitDiffViewer) {
                root.sessionVm.commitDiffViewer.clear();
            }
            return;
        }

        if (commit.sha === "WIP") {
            root.reloadWipFiles(!keepWorkingDiff);
            return;
        }

        // The file to show (followPath) is resolved when the commit files arrive.
        root.branchManager.requestCommitFiles(commit.sha);
    }

    // Line history: a commit opens straight on the followed block (its metadata comes with the list row), so
    // no `git show` is spent on the commit files, which the sidebar does not show in this mode.
    function selectLineHistoryCommit(commit) {
        root.selectedCommit = commit;
        root.commitFiles = [];
        root.pendingDiffPath = "";
        root.multiCommitSummary = null;
        root.multiCommitGroups = [];
        root.activeDiffCommitSha = "";
        root.activeDiffFileCommits = [];
        commitInspectorPane.resetForCommitSelection();
        if (root.branchManager) root.branchManager.setSelectionAnchorSha(commit.sha);
        root.showLineHistoryDiff(commit);
    }

    function showLineHistoryDiff(commit) {
        if (!commit || !root.branchManager || !root.sessionVm || !root.sessionVm.commitDiffViewer) return;
        const viewer = root.sessionVm.commitDiffViewer;
        const path = commit.historyPath || root.branchManager.lineHistoryPath;
        const hasBlock = commit.touchesSelection === true && commit.lineRangeStart > 0;
        root.workingDiff = false;
        root.selectedFile = {path: path, isStaged: false};
        root.isDiffOpen = true;
        // A merge (combined diff) or a commit that removed the whole block has no restricted diff to show
        const restricted = hasBlock && !root.lineHistoryFullFile && commit.isMerge !== true && commit.lineBlockDeleted !== true;
        if (restricted) {
            viewer.setHighlightRange(0, 0);
            viewer.loadCommitLineRangeDiff(root.sessionVm.activeRepoPath, commit.sha, path,
                                           commit.lineRangeStart, commit.lineRangeEnd);
        } else {
            viewer.setHighlightRange(hasBlock ? commit.lineRangeStart : 0, hasBlock ? commit.lineRangeEnd : 0);
            viewer.loadCommitFileDiff(root.sessionVm.activeRepoPath, commit.sha, path);
        }
    }

    function setLineHistoryFullFile(fullFile) {
        if (root.lineHistoryFullFile === fullFile) return;
        root.lineHistoryFullFile = fullFile;
        if (root.isLineHistoryMode && root.selectedCommit) root.showLineHistoryDiff(root.selectedCommit);
    }

    // step -1: newer commit that changed the block, 1: older one (rows between them may not touch it)
    function selectAdjacentBlockCommit(step) {
        if (!root.branchManager || !root.branchManager.commitHistory) return;
        const row = root.branchManager.commitHistory.nextRowTouchingSelection(root.selectedCommitRow, step);
        if (row >= 0) root.selectCommitByIndex(row);
    }

    // `range` from DiffViewModel::selectionLineRange: start the history of those lines, or explain why not
    function openSelectionHistory(range) {
        if (!range || !root.branchManager) return;
        if (range.error) {
            root.noticeRequested(range.message || "");
            return;
        }
        root.branchManager.loadLineHistory(range.path, range.startLine, range.endLine, range.revision);
    }

    function leaveLineHistory() {
        if (root.isDiffOpen) root.closeFileDiff();
        if (root.branchManager) root.branchManager.clearLineHistory();
        root.lineHistoryFullFile = false;
    }

    // Opens `file` of the selected (non-WIP) commit; unlike openFileDiff it never toggles the diff closed.
    function showCommitFileDiff(file) {
        if (!file || !root.selectedCommit || !root.sessionVm || !root.sessionVm.commitDiffViewer) return;
        root.workingDiff = false;
        repositoryDock.showDiff();
        root.selectedFile = file;
        root.activeDiffCommitSha = "";
        root.activeDiffFileCommits = [];
        root.isDiffOpen = true;
        root.sessionVm.commitDiffViewer.loadCommitFileDiff(root.sessionVm.activeRepoPath, root.selectedCommit.sha, file.path);
    }

    function reloadWipFiles(reloadDiff) {
        const files = root.statusReady ? root.workingTree.workingFiles : [];
        if (root.isWipSelected) root.commitFiles = files;

        if (reloadDiff && root.workingDiff && root.isDiffOpen && root.selectedFile) {
            let found = false;
            const targetIsStaged = (root.selectedFile.isStaged === true);
            for (let i = 0; i < files.length; ++i) {
                if (files[i].path === root.selectedFile.path
                        && (files[i].isStaged === true) === targetIsStaged) {
                    root.selectedFile = files[i];
                    found = true;
                    break;
                }
            }
            if (!found) {
                for (let i = 0; i < files.length; ++i) {
                    if (files[i].path === root.selectedFile.path) {
                        root.selectedFile = files[i];
                        found = true;
                        break;
                    }
                }
            }
            if (found && root.sessionVm.commitDiffViewer) {
                const repoPath = root.sessionVm.activeRepoPath;
                const wipScope = (root.selectedFile.kind === "untracked" || root.selectedFile.kind === "Untracked") ? "untracked" : (root.selectedFile.isStaged ? "staged" : "unstaged");
                root.sessionVm.commitDiffViewer.loadDiff(repoPath, root.selectedFile.path, wipScope);
            } else if (!found) {
                root.closeFileDiff();
            }
        }
    }

    function openMultiCommitFileDiff(file, specificCommitSha) {
        if (!file || !root.sessionVm || !root.sessionVm.commitDiffViewer) return;
        const repoPath = root.sessionVm.activeRepoPath;

        let commitsForFile = file.commits || [];
        if (commitsForFile.length === 0 && root.commitFiles) {
            for (let i = 0; i < root.commitFiles.length; ++i) {
                if (root.commitFiles[i].path === file.path && root.commitFiles[i].commits) {
                    commitsForFile = root.commitFiles[i].commits;
                    break;
                }
            }
        }
        root.selectedFile = file;
        root.workingDiff = false;
        repositoryDock.showDiff();
        root.activeDiffFileCommits = commitsForFile;
        root.isDiffOpen = true;

        if (specificCommitSha && specificCommitSha !== "") {
            root.activeDiffCommitSha = specificCommitSha;
            root.sessionVm.commitDiffViewer.loadCommitFileDiff(repoPath, specificCommitSha, file.path);
            return;
        }

        if (root.branchManager && root.branchManager.isMultiSelectContiguousRange &&
            root.branchManager.multiSelectRangeBase !== "" && root.branchManager.multiSelectRangeHead !== "") {
            root.activeDiffCommitSha = "";
            root.sessionVm.commitDiffViewer.loadCommitRangeFileDiff(
                repoPath,
                root.branchManager.multiSelectRangeBase,
                root.branchManager.multiSelectRangeHead,
                file.path);
            return;
        }

        if (commitsForFile.length > 0) {
            root.activeDiffCommitSha = commitsForFile[0].sha;
            root.sessionVm.commitDiffViewer.loadCommitFileDiff(repoPath, commitsForFile[0].sha, file.path);
        }
    }

    function openFileDiff(file) {
        if (!file) return;
        if (root.isWipSelected) {
            root.openWorkingDiff(file);
            return;
        }
        if (root.isDiffOpen && !root.workingDiff && root.selectedFile && root.selectedFile.path === file.path
                && (!root.isMultiSelectMode || root.activeDiffCommitSha === "")) {
            if (repositoryDock.diffVisible) root.closeFileDiff();
            else repositoryDock.showDiff();
            return;
        }
        root.pendingDiffPath = "";
        if (root.isMultiSelectMode) root.openMultiCommitFileDiff(file, "");
        else root.showCommitFileDiff(file);
    }

    function openWorkingDiff(file) {
        if (!file || !root.statusReady || !root.sessionVm.commitDiffViewer) return;
        if (file.isConflicted === true) {
            root.conflictResolveRequested(file.path);
            return;
        }
        if (root.isDiffOpen && root.workingDiff && root.selectedFile && root.selectedFile.path === file.path
                && Boolean(root.selectedFile.isStaged) === Boolean(file.isStaged)) {
            if (repositoryDock.diffVisible) root.closeFileDiff();
            else repositoryDock.showDiff();
            return;
        }
        root.pendingDiffPath = "";
        root.workingDiff = true;
        root.selectedFile = file;
        root.activeDiffCommitSha = "";
        root.activeDiffFileCommits = [];
        root.isDiffOpen = true;
        repositoryDock.showDiff();
        const scope = (file.kind === "untracked" || file.kind === "Untracked") ? "untracked" : (file.isStaged ? "staged" : "unstaged");
        root.sessionVm.commitDiffViewer.loadDiff(root.sessionVm.activeRepoPath, file.path, scope);
    }

    function createWipCommit(summary, description) {
        if (!root.statusReady || !root.sessionVm.commitBox || !summary) return;
        let fullMsg = summary;
        if (description && description.length > 0) {
            fullMsg += "\n\n" + description;
        }

        // Auto-stage all if nothing is in staging.
        if (root.sessionVm.workingTree && root.sessionVm.workingTree.stagedCount === 0) {
            root.sessionVm.workingTree.stageAll(root.sessionVm.activeRepoPath);
        }

        root.sessionVm.commitBox.setCommitMessage(fullMsg);
        root.sessionVm.commitBox.executeCommit(root.sessionVm.activeRepoPath);
    }

    Timer {
        id: memoryReclaimTimer
        interval: 150
        repeat: false
        onTriggered: {
            gc();
            UiUtils.reclaimMemory();
        }
    }

    function closeFileDiff() {
        const wasOpen = root.isDiffOpen;
        root.pendingDiffPath = "";
        root.isDiffOpen = false;
        root.selectedFile = null;
        root.activeDiffCommitSha = "";
        root.activeDiffFileCommits = [];
        if (root.sessionVm && root.sessionVm.commitDiffViewer) {
            root.sessionVm.commitDiffViewer.clear();
        }
        if (wasOpen) {
            memoryReclaimTimer.restart();
        }
    }

    Connections {
        target: root.branchManager

        function onCommitFilesLoaded(commitSha, files) {
            if (root.isMultiSelectMode) return;
            if (!root.selectedCommit || root.selectedCommit.sha !== commitSha) return;
            let list = files || [];
            const historyPath = root.branchManager.fileHistoryPath || "";
            if (historyPath !== "") {
                // File history: the history file comes first, the rest of the commit follows for context
                const pinned = list.filter(function (f) { return f.path === historyPath; });
                if (pinned.length > 0) {
                    list = pinned.concat(list.filter(function (f) { return f.path !== historyPath; }));
                }
            }
            root.commitFiles = list;

            if (root.pendingDiffPath !== "") {
                const wanted = root.pendingDiffPath;
                root.pendingDiffPath = "";
                if (!root.isDiffOpen) return;
                let match = null;
                for (let i = 0; i < list.length; ++i) {
                    if (list[i].path === wanted) {
                        match = list[i];
                        break;
                    }
                }
                // Not touched by this commit (or renamed, with --follow): show its first file instead
                if (!match && list.length > 0) match = list[0];
                if (match) {
                    root.showCommitFileDiff(match);
                } else {
                    root.closeFileDiff();
                }
            }
        }

        function onMultiCommitFilesLoaded(summary) {
            if (!root.isMultiSelectMode) return;
            root.multiCommitSummary = summary || null;
            root.multiCommitGroups = (summary && summary.perCommitGroups) ? summary.perCommitGroups : [];
            root.commitFiles = (summary && summary.aggregatedFiles) ? summary.aggregatedFiles : [];

            if (root.isDiffOpen && !root.workingDiff && root.selectedFile) {
                let matched = null;
                for (let i = 0; i < root.commitFiles.length; ++i) {
                    if (root.commitFiles[i].path === root.selectedFile.path) {
                        matched = root.commitFiles[i];
                        break;
                    }
                }
                if (matched) {
                    root.selectedFile = matched;
                    root.activeDiffFileCommits = matched.commits || [];
                    if (root.activeDiffCommitSha === "" && root.branchManager && root.branchManager.isMultiSelectContiguousRange && root.sessionVm && root.sessionVm.commitDiffViewer) {
                        root.sessionVm.commitDiffViewer.loadCommitRangeFileDiff(
                            root.sessionVm.activeRepoPath,
                            root.branchManager.multiSelectRangeBase,
                            root.branchManager.multiSelectRangeHead,
                            matched.path);
                    }
                } else {
                    root.closeFileDiff();
                }
            }
        }

        function onMultiSelectChanged() {
            if (!root.branchManager) return;
            if (!root.branchManager.hasRawMultiSelection) {
                root.multiCommitSummary = null;
                root.multiCommitGroups = [];
                root.activeDiffCommitSha = "";
                root.activeDiffFileCommits = [];
                const anchor = root.branchManager.multiSelectAnchorSha;
                if (anchor && anchor !== "" && root.branchManager.commitHistory) {
                    const idx = root.branchManager.commitHistory.indexOfSha(anchor);
                    if (idx >= 0 && (!root.selectedCommit || root.selectedCommit.sha !== anchor)) {
                        commitGraphTable.setCurrentIndexOnly(idx);
                        root.selectedCommit = root.branchManager.commitHistory.getCommit(idx);
                    }
                }
            }
        }

        function onFileHistoryPathChanged() {
            if (root.branchManager && root.branchManager.fileHistoryPath !== "") root.autoSelectFirstCommit();
        }

        function onLineHistoryChanged() {
            if (!root.branchManager || !root.branchManager.lineHistoryActive) {
                root.lineHistoryFullFile = false;
                return;
            }
            // A new history (or the "all file commits" switch) reloaded the list: keep the selected commit
            // when it is still listed, else start from the newest one
            if (!root.selectedCommit || !root.selectCommitBySha(root.selectedCommit.sha)) {
                root.autoSelectFirstCommit();
            }
        }

        function onLineHistoryUnavailable(message) {
            root.noticeRequested(message);
        }

        function onCommitReworded(oldSha, newSha) {
            root.rewordedSelectSha = newSha;
            if (!root.selectCommitBySha(newSha)) {
                root.pendingSelectSha = newSha;
            }
        }

        function onFollowHeadRequested(newSha) {
            if (root.rewordedSelectSha !== "") {
                root.rewordedSelectSha = "";
                return;
            }
            root.selectCommitBySha(newSha);
        }

        function onCurrentBranchChanged() {
            root.isDiffOpen = false;
            root.selectedFile = null;
        }
    }

    Connections {
        target: (root.branchManager && root.branchManager.commitHistory) ? root.branchManager.commitHistory : null

        function onModelReset() {
            root.clearBranchDrag();
            // A line history list is followed by lineHistoryChanged, which selects the commit
            if (root.inLineHistory()) return;
            root.preserveOrAutoSelect();
        }

        function onDataChanged() {
            if (root.selectedCommit && root.selectedCommit.sha !== "WIP" && commitGraphTable.currentCommitIndex >= 0) {
                const model = (root.branchManager && root.branchManager.commitHistory) ? root.branchManager.commitHistory : null;
                if (model) {
                    const updated = model.getCommit(commitGraphTable.currentCommitIndex);
                    if (updated && updated.sha === root.selectedCommit.sha) {
                        root.selectedCommit = updated;
                    }
                }
            }
        }

        function onRowsInserted() {
            root.preserveOrAutoSelect();
        }
    }

    Connections {
        target: root.sessionVm

        function onActiveTabChanged() {
            root.closeFileDiff();
            commitGraphTable.clearFilterText();
            root.autoSelectFirstCommit();
            memoryReclaimTimer.restart();
        }
    }

    Connections {
        target: (root.sessionVm && root.sessionVm.workingTree) ? root.sessionVm.workingTree : null

        function onStatusChanged() {
            if (root.isWipSelected || root.workingDiff) {
                root.reloadWipFiles(true);
            }
        }
    }

    onVisibleChanged: {
        if (!visible) {
            root.clearBranchDrag();
        } else if (!root.selectedCommit) {
            root.autoSelectFirstCommit();
        }
    }

    onIsDiffOpenChanged: {
        if (isDiffOpen) {
            root.clearBranchDrag();
            repositoryDock.showDiff();
        } else {
            root.workingDiff = false;
        }
        // The layout switch can hide or move the item holding the focus: then nothing would receive
        // Escape. Give it back to the panel (or the commit list) unless the user is typing somewhere.
        Qt.callLater(function () {
            if (root.hasVisibleFocusInside()) return;
            if (root.isDiffOpen) root.forceActiveFocus();
            else commitGraphTable.focusCommitList();
        });
    }

    // True when the keyboard focus is on a visible item of this panel (its Keys handlers get Escape).
    function hasVisibleFocusInside() {
        let item = root.Window.activeFocusItem;
        if (!item || !item.visible) return false;
        while (item) {
            if (item === root) return true;
            item = item.parent;
        }
        return false;
    }

    function openLayoutSettings() { repositoryDock.openLayoutSettings("diff"); }

    focus: true
    Keys.onEscapePressed: function (event) {
        if (root.draggingBranchName !== "") {
            root.clearBranchDrag();
            event.accepted = true;
        } else if (fileHistoryModal.visible) {
            fileHistoryModal.close();
            event.accepted = true;
        } else if (root.inLineHistory()) {
            // Like the file history: a search is cleared first, then the mode is left in one go
            if (commitGraphTable.filterTextLength > 0) {
                commitGraphTable.clearFilterText();
            } else {
                root.leaveLineHistory();
            }
            event.accepted = true;
        } else if (root.branchManager && root.branchManager.fileHistoryPath !== "") {
            // In a file history the file's diff is the content itself: Escape clears a search first,
            // then leaves the history in one go (diff included).
            if (commitGraphTable.filterTextLength > 0) {
                commitGraphTable.clearFilterText();
            } else {
                if (root.isDiffOpen) root.closeFileDiff();
                root.branchManager.clearFileHistory();
                root.autoSelectFirstCommit();
            }
            event.accepted = true;
        } else if (root.isDiffOpen) {
            root.closeFileDiff();
            event.accepted = true;
        } else if (commitGraphTable.filterTextLength > 0) {
            commitGraphTable.clearFilterText();
            event.accepted = true;
        }
    }

    // Window-wide shortcuts: only while this panel is on screen (the session view stays loaded behind the
    // Home hub, where Ctrl+H used to open the file history picker over the Home)
    Shortcut {
        sequences: FluxShortcuts.keys["history.search"]
        enabled: root.visible
        onActivated: root.focusCommitSearch()
    }
    Shortcut {
        sequences: FluxShortcuts.keys["history.fileHistory"]
        enabled: root.visible
        onActivated: root.openFileHistoryPicker()
    }
    Shortcut {
        sequences: FluxShortcuts.keys["history.selectionHistory"]
        enabled: root.visible && repositoryDock.diffVisible && diffPaneLoader.item !== null
        onActivated: diffPaneLoader.item.requestSelectionHistory()
    }

    // Arrow keys move through the commits only when no text field has the focus: in the commit message
    // (WipCommitBox) or a filter, Up / Down on the first or last line reached this handler and switched
    // commit, closing the WIP box with the draft in it
    function textInputHasFocus() {
        const focused = root.Window.activeFocusItem;
        return focused !== null && (focused instanceof TextInput || focused instanceof TextEdit);
    }

    Keys.onUpPressed: function (event) {
        if (root.textInputHasFocus()) return;
        if (commitGraphTable.visible && commitGraphTable.currentCommitIndex > 0) {
            root.selectCommitByIndex(commitGraphTable.currentCommitIndex - 1);
            event.accepted = true;
        }
    }
    Keys.onDownPressed: function (event) {
        if (root.textInputHasFocus()) return;
        if (commitGraphTable.visible && commitGraphTable.currentCommitIndex < commitGraphTable.commitCount - 1) {
            root.selectCommitByIndex(commitGraphTable.currentCommitIndex + 1);
            event.accepted = true;
        }
    }

    Component.onCompleted: root.autoSelectFirstCommit()

    FluxDockHost {
        id: repositoryDock
        anchors.fill: parent
        anchors.margins: 6
        terminalVm: root.terminalVm
        layoutVm: root.layoutVm
        sessionVm: root.sessionVm
        diffOpen: root.isDiffOpen
        wipSelected: root.isWipSelected
        diffSidebar: root.useDiffSidebar
        diffSidebarRight: root.sidebarOnRight

        CommitGraphTable {
            id: commitGraphTable
            // Moves into the sidebar while a diff is open (one instance: selection, scroll and
            // search survive the switch)
            parent: root.useDiffSidebar ? repositoryDock.sidebarPane : repositoryDock.mainPane
            dockHost: repositoryDock
            anchors.fill: parent
            branchManager: root.branchManager
            selectedCommit: root.selectedCommit
            isMultiSelectMode: root.isMultiSelectMode
            draggingBranchName: root.draggingBranchName
            hoveredTargetBranch: root.hoveredTargetBranch
            coordinateHost: root

            onOpenFileHistoryRequested: root.openFileHistoryPicker()
            onClearFileHistoryRequested: {
                if (root.branchManager) {
                    root.branchManager.clearFileHistory();
                    root.autoSelectFirstCommit();
                }
            }
            onClearLineHistoryRequested: root.leaveLineHistory()
            onCreateBranchRequested: function (startPoint) { root.createBranchRequested(startPoint); }
            onSelectCommitByIndexRequested: function (rowIndex) { root.selectCommitByIndex(rowIndex); }
            onHandleCommitRowClickRequested: function (rowIndex, modifiers) { root.handleCommitRowClick(rowIndex, modifiers); }
            onWipContextMenuRequested: graphMenus.openWipMenu()
            onStashContextMenuRequested: function (sha, subject, selector) { graphMenus.openStashMenu(sha, subject, selector); }
            onCommitContextMenuRequested: function (sha, subject, decorations) {
                graphMenus.openCommitMenu(sha, subject, decorations);
            }
            onBadgeContextMenuRequested: function (name, badgeType, isCurrentHead, commitSha) {
                graphMenus.openBadgeMenu(name, badgeType, isCurrentHead, commitSha);
            }
            onCheckoutBranchRequested: function (branchName) {
                if (root.branchManager) root.branchManager.checkoutBranch(branchName);
            }
            onBranchDragStarted: function (branchName) { root.draggingBranchName = branchName; }
            onBranchDragMoved: function (hostX, hostY) { root.updateDragGhostAndTarget(hostX, hostY); }
            onBranchDragDropped: function (sourceBranch, targetBranch, hostX, hostY, targetChoices) {
                graphMenus.openBranchDropMenu(sourceBranch, targetBranch, hostX, hostY, targetChoices);
            }
            onBranchDragCleared: root.clearBranchDrag()
            onHoveredTargetRefreshRequested: root.refreshHoveredTarget()
            onMultiSelectionClearRequested: {
                if (root.branchManager) root.branchManager.clearMultiSelection();
            }
        }

        // 1B. FULL-SIZE DIFF & BLAME VIEWER (loaded lazily so closing releases delegates and GPU/heap RAM)
        Loader {
            id: diffPaneLoader
            parent: repositoryDock.diffPane
            anchors.fill: parent
            active: root.isDiffOpen
            visible: active
            sourceComponent: Component {
                CommitDiffViewerPane {
                    dockHost: repositoryDock
                    theme: root.theme
                    sessionVm: root.sessionVm
                    branchManager: root.branchManager
                    isMultiSelectMode: root.isMultiSelectMode && !root.workingDiff
                    selectedFile: root.selectedFile
                    activeDiffCommitSha: root.activeDiffCommitSha
                    activeDiffFileCommits: root.activeDiffFileCommits
                    isLineHistoryMode: root.isLineHistoryMode
                    lineHistoryFullFile: root.lineHistoryFullFile
                    lineHistoryLabel: root.lineHistoryLabel
                    hasPreviousBlockCommit: root.isLineHistoryMode && root.branchManager.commitHistory
                        .nextRowTouchingSelection(root.selectedCommitRow, -1) >= 0
                    hasNextBlockCommit: root.isLineHistoryMode && root.branchManager.commitHistory
                        .nextRowTouchingSelection(root.selectedCommitRow, 1) >= 0
                    onOpenMultiCommitFileDiffRequested: function (file, sha) {
                        root.openMultiCommitFileDiff(file, sha);
                    }
                    onBackRequested: {
                        if (root.isLineHistoryMode) root.leaveLineHistory();
                        else root.closeFileDiff();
                    }
                    onSelectionHistoryRequested: function (range) { root.openSelectionHistory(range); }
                    onLineHistoryFullFileRequested: function (fullFile) { root.setLineHistoryFullFile(fullFile); }
                    onAdjacentBlockCommitRequested: function (step) { root.selectAdjacentBlockCommit(step); }
                    aiExplainAvailable: root.aiExplainHunkAvailable
                    onExplainHunkRequested: function (range) { root.explainHunk(range); }
                }
            }
        }

        CommitInspectorPane {
            id: commitInspectorPane
            parent: repositoryDock.inspectorPane
            anchors.fill: parent

            sessionVm: root.sessionVm
            branchManager: root.branchManager
            selectedCommit: root.selectedCommit
            commitFiles: root.commitFiles
            selectedFile: root.workingDiff ? null : root.selectedFile
            isDiffOpen: root.isDiffOpen && !root.workingDiff
            isSidebarLayout: root.useDiffSidebar
            isLineHistoryMode: root.isLineHistoryMode
            isWipSelected: root.isWipSelected
            isStashSelected: root.isStashSelected
            isMultiSelectMode: root.isMultiSelectMode
            multiSelectViewMode: root.multiSelectViewMode
            multiCommitSummary: root.multiCommitSummary
            multiCommitGroups: root.multiCommitGroups
            activeDiffCommitSha: root.activeDiffCommitSha

            onStartMessageEditRequested: root.startMessageEdit()
            onCreateBranchRequested: function (startPoint) { root.createBranchRequested(startPoint); }
            onOpenFileDiffRequested: function (file) { root.openFileDiff(file); }
            onOpenMultiCommitFileDiffRequested: function (file, sha) { root.openMultiCommitFileDiff(file, sha); }
            onFileContextMenuRequested: function (filePath) { graphMenus.openChangedFileMenu(filePath); }

            FluxActionButton {
                anchors.centerIn: parent
                visible: root.isWipSelected && repositoryDock.stagingPinned
                iconName: "list"
                text: qsTr("Show staging")
                onClicked: repositoryDock.showTool("staging")
            }
        }

        CommitStagingPane {
            objectName: "dockStaging"
            parent: repositoryDock.stagingPinned ? repositoryDock.stagingPane : commitInspectorPane
            anchors.fill: parent
            visible: repositoryDock.stagingPinned || root.isWipSelected
            enabled: root.statusReady
            dockHost: repositoryDock
            sessionVm: root.sessionVm
            aiEvidenceVm: root.aiEvidenceVm
            files: !root.statusReady ? [] : root.isWipSelected ? root.commitFiles
                : repositoryDock.stagingPinned ? root.workingTree.workingFiles : []
            selectedFile: root.workingDiff ? root.selectedFile : null
            onOpenFileDiffRequested: function (file) { root.openWorkingDiff(file); }
            onFileContextMenuRequested: function (path) { graphMenus.openChangedFileMenu(path); }
            onCommitRequested: function (summary, description) { root.createWipCommit(summary, description); }
        }
    }

    // FLOATING DRAG GHOST (Badge Drag & Drop)
    CommitDragGhostOverlay {
        id: dragGhostBadge
        theme: root.theme
        draggingBranchName: root.draggingBranchName
        hoveredTargetBranch: root.hoveredTargetBranch
    }

    CommitGraphMenus {
        id: graphMenus
        sessionVm: root.sessionVm
        branchManager: root.branchManager
        aiExplainAvailable: root.aiExplainAllowed
        onExplainCommitRequested: function (sha) { root.explainCommit(sha); }
        onSummarizeBranchRequested: function (branchName) { root.summarizeBranch(branchName); }

        onCreateBranchRequested: function (startPoint) { root.createBranchRequested(startPoint); }
        onCreateTagRequested: function (commitSha) { root.createTagRequested(commitSha); }
        onCreateWorktreeRequested: function (target) { root.createWorktreeRequested(target); }
        onCreatePullRequestRequested: function (src, tgt) { root.createPullRequestRequested(src, tgt); }
        onStashModalRequested: root.stashModalRequested()
        onFileHistoryRequested: function (filePath) { root.selectFileForHistory(filePath); }
    }

    // Created on first use: nothing of the explanation exists until the user asks for one
    Loader {
        id: aiExplainLoader
        active: false
        sourceComponent: Component {
            AiEvidencePreviewModal {
                objectName: "aiExplainModal"
                previewVm: root.aiExplainVm
                // A block of the working tree goes stale when the files change; a commit never does
                workingTree: root.aiExplainVm && (root.aiExplainVm.selectionSource === "staged"
                    || root.aiExplainVm.selectionSource === "unstaged") ? root.workingTree : null
            }
        }
    }

    Connections {
        target: root.sessionVm
        ignoreUnknownSignals: true
        // Another repository: the explanation belongs to the one it was asked for
        function onActiveTabChanged() { if (aiExplainLoader.item) aiExplainLoader.item.close(); }
    }

    FileHistoryModal {
        id: fileHistoryModal
        branchManager: root.branchManager
        onFileSelected: function (filePath) { root.selectFileForHistory(filePath); }
    }
}
