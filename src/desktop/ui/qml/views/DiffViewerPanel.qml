import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

Rectangle {
    id: root
    readonly property FluxTheme theme: Theme
    readonly property FluxClipboard clipboard: FluxClipboard {}
    color: theme.canvas

    property Item dockHost: null
    property var sessionVm: null
    property var diffViewer: (sessionVm && sessionVm.diffViewer) ? sessionVm.diffViewer : null
    readonly property var workingTree: (sessionVm && sessionVm.workingTree) ? sessionVm.workingTree : null
    readonly property string activeRepoPath: (sessionVm && sessionVm.activeRepoPath) ? sessionVm.activeRepoPath : ""
    readonly property bool canPartialStage: Boolean(root.diffViewer && root.diffViewer.canPartialStage
        && root.workingTree && root.activeRepoPath !== "")
    readonly property bool isStagedScope: Boolean(root.diffViewer
        && String(root.diffViewer.currentScope || "").toLowerCase() === "staged")
    property bool showBackButton: false

    signal backRequested()
    // Line history of the selected lines: `range` comes from DiffViewModel::selectionLineRange
    // ({path, startLine, endLine, revision} or {error, message})
    signal selectionHistoryRequested(var range)
    // "Explain this block with AI" (task 7b.2): {oldStart, oldCount, newStart, newCount} of the chosen hunk
    signal explainHunkRequested(var range)
    // The owner sets it while AI is allowed and the diff on screen can be read again (not a range or line history)
    property bool aiExplainAvailable: false

    // "@@ -12,5 +12,7 @@ fn" -> {oldStart: 12, oldCount: 5, newStart: 12, newCount: 7}; null for a combined diff,
    // a line history (git log -L) or anything else
    function parseHunkHeader(text) {
        if (!root.diffViewer || root.diffViewer.isLineRangeDiff) return null;
        const match = /^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@/.exec(String(text || ""));
        if (!match) return null;
        return {
            oldStart: Number(match[1]), oldCount: match[2] === undefined ? 1 : Number(match[2]),
            newStart: Number(match[3]), newCount: match[4] === undefined ? 1 : Number(match[4])
        };
    }

    readonly property string monoFont: (typeof gfMonoFont !== "undefined" && gfMonoFont) ? gfMonoFont : "Consolas"
    // Start from the settings defaults; the toolbar toggle overrides them until the defaults change again.
    property bool wrapMarkdown: root.diffViewer ? root.diffViewer.defaultWrapMarkdown : true
    property bool wrapCode: root.diffViewer ? root.diffViewer.defaultWrapCode : false
    readonly property bool isMarkdown: (root.diffViewer && root.diffViewer.isMarkdown === true)
    readonly property bool isSvgPreviewable: (root.diffViewer && root.diffViewer.isSvgPreviewable === true)
    readonly property bool effectiveWrap: isMarkdown ? wrapMarkdown : wrapCode
    readonly property bool showingMarkdownPreview: (root.diffViewer && root.diffViewer.isMarkdownRendered === true && !root.diffViewer.isBinary && !root.diffViewer.isEmpty)
    readonly property bool showingRichPreview: (root.diffViewer && !root.diffViewer.isEmpty && (root.diffViewer.isBinary || root.diffViewer.isRichPreviewRendered === true))
    readonly property bool showingCodeDiff: Boolean(!root.showingMarkdownPreview && !root.showingRichPreview && root.diffViewer && !root.diffViewer.isEmpty && !root.diffViewer.isBinary)
    readonly property string activeViewMode: root.diffViewer ? (root.diffViewer.viewMode || "split") : "split"

    property real horizontalScrollX: 0

    FontMetrics {
        id: monoFm12
        font.family: root.monoFont
        font.pixelSize: 12
    }

    FontMetrics {
        id: monoFm11
        font.family: root.monoFont
        font.pixelSize: 11
    }

    function monoCharWidthFor(pixelSize) {
        const fm = (pixelSize <= 11) ? monoFm11 : monoFm12;
        return Math.max(6.5, fm.averageCharacterWidth > 0 ? fm.averageCharacterWidth : fm.advanceWidth("M"));
    }

    function measureMonoWidth(str, pixelSize) {
        if (!str || str.length === 0) return 0;
        const fm = (pixelSize <= 11) ? monoFm11 : monoFm12;
        return fm.advanceWidth(str);
    }

    readonly property real charWidth: Math.max(7.5, monoFm12.advanceWidth("M"))
    readonly property int maxLineLength: (root.diffViewer && root.diffViewer.maxLineLength > 0) ? root.diffViewer.maxLineLength : 0
    readonly property real maxCodeWidth: maxLineLength > 0 ? (maxLineLength * charWidth + 80) : 0

    readonly property real inlineAvailWidth: Math.max(100, root.width - 108 - (inlineViewLoader.item ? inlineViewLoader.item.overviewWidth : 28))
    readonly property real inlineMaxScroll: root.effectiveWrap ? 0 : Math.max(0, maxCodeWidth - inlineAvailWidth)

    readonly property real hunkAvailWidth: Math.max(100, root.width - 140 - (hunkViewLoader.item ? hunkViewLoader.item.overviewWidth : 28))
    readonly property real hunkMaxScroll: root.effectiveWrap ? 0 : Math.max(0, maxCodeWidth - hunkAvailWidth)

    // Added / deleted files have content on one side only: the split view then shows that side
    // at full width ("right" = new file, "left" = deleted file, "" = regular two-column split).
    readonly property string splitSingleSide: (!root.diffViewer || root.diffViewer.isEmpty) ? ""
        : (root.diffViewer.isNewFile ? "right" : (root.diffViewer.isDeletedFile ? "left" : ""))
    readonly property real splitAvailWidth: {
        const contentWidth = root.width - (splitViewLoader.item ? splitViewLoader.item.overviewWidth : 28);
        return Math.max(100, (splitSingleSide !== "" ? contentWidth : Math.floor(contentWidth / 2)) - 44);
    }
    readonly property real splitMaxScroll: root.effectiveWrap ? 0 : Math.max(0, maxCodeWidth - splitAvailWidth)

    readonly property real blameAvailWidth: Math.max(100, root.width - 320)
    readonly property real blameMaxScroll: Math.max(0, maxCodeWidth - blameAvailWidth)

    readonly property real currentMaxScroll: {
        if (activeViewMode === "inline") return inlineMaxScroll;
        if (activeViewMode === "hunk") return hunkMaxScroll;
        if (activeViewMode === "blame") return blameMaxScroll;
        return splitMaxScroll;
    }

    onCurrentMaxScrollChanged: {
        if (root.horizontalScrollX > currentMaxScroll) {
            root.horizontalScrollX = currentMaxScroll;
        }
    }

    onEffectiveWrapChanged: {
        if (root.effectiveWrap) {
            root.horizontalScrollX = 0;
        }
    }

    property string lastLoadedFileKey: ""
    property bool pendingScrollRestore: false
    property real savedScrollRatio: 0
    property string savedScrollFileKey: ""

    readonly property color gridLineColor: theme.diffGridLine
    readonly property color gutterBorderColor: theme.borderSubtle

    // Shared text selection state (supports single-line, multi-line & off-screen copy)
    property string selTarget: "" // "inline", "split-left", "split-right", "hunk", "blame"
    property int selHunkIndex: -1
    property int selAnchorRow: -1
    property int selAnchorCol: 0
    property int selFocusRow: -1
    property int selFocusCol: 0
    property int contextMenuRow: -1
    property string contextMenuTarget: ""
    property int contextMenuHunkIndex: -1
    property int selectionVersion: 0

    signal selectionStateChanged()
    onSelectionStateChanged: root.selectionVersion += 1

    readonly property bool hasSelection: selTarget !== "" && selAnchorRow >= 0 && selFocusRow >= 0
        && (selAnchorRow !== selFocusRow || selAnchorCol !== selFocusCol)
    readonly property bool selForward: (selAnchorRow < selFocusRow)
        || (selAnchorRow === selFocusRow && selAnchorCol <= selFocusCol)
    readonly property int selStartRow: selForward ? selAnchorRow : selFocusRow
    readonly property int selStartCol: selForward ? selAnchorCol : selFocusCol
    readonly property int selEndRow: selForward ? selFocusRow : selAnchorRow
    readonly property int selEndCol: selForward ? selFocusCol : selAnchorCol

    readonly property var selectionPatch: {
        const _v = root.selectionVersion;
        if (!root.canPartialStage || !root.hasSelection || !root.diffViewer) return null;
        const res = root.diffViewer.linesPatchSelection(
            root.selTarget, root.selStartRow, root.selEndRow, root.selHunkIndex);
        return (res && res.canApply === true) ? res : null;
    }

    readonly property var contextLinePatch: {
        const _v = root.selectionVersion;
        if (!root.canPartialStage || root.contextMenuRow < 0 || root.contextMenuTarget === "" || !root.diffViewer) return null;
        const res = root.diffViewer.linesPatchSelection(
            root.contextMenuTarget, root.contextMenuRow, root.contextMenuRow, root.contextMenuHunkIndex);
        return (res && res.canApply === true) ? res : null;
    }

    readonly property var activeMenuPatch: root.selectionPatch ? root.selectionPatch : root.contextLinePatch
    readonly property bool activeMenuUsesSelection: Boolean(root.selectionPatch)

    property var pendingDiscardPatch: null
    property string pendingDiscardKind: "hunk" // "hunk" | "lines" | "line"

    function clearSelection() {
        const hadAny = (selTarget !== "" || selHunkIndex !== -1 || selAnchorRow !== -1
            || selAnchorCol !== 0 || selFocusRow !== -1 || selFocusCol !== 0);
        if (!hadAny) return;
        selTarget = "";
        selHunkIndex = -1;
        selAnchorRow = -1;
        selAnchorCol = 0;
        selFocusRow = -1;
        selFocusCol = 0;
        root.selectionStateChanged();
    }

    // A text selection in a code diff (or in a commit's blame) can be followed back through history
    readonly property bool canShowSelectionHistory: Boolean(root.hasSelection && root.diffViewer && root.showingCodeDiff
        && (root.selTarget !== "blame" || root.diffViewer.currentRevision !== ""))

    function requestSelectionHistory() {
        if (!root.canShowSelectionHistory) return false;
        root.selectionHistoryRequested(root.diffViewer.selectionLineRange(
            root.selTarget, root.selStartRow, root.selEndRow, root.selHunkIndex));
        return true;
    }

    function copySelection() {
        if (!root.diffViewer || !root.hasSelection) return;
        const text = root.diffViewer.extractSelectedText(
            root.selTarget, root.selStartRow, root.selStartCol, root.selEndRow, root.selEndCol, root.selHunkIndex);
        if (text && text.length > 0) {
            root.clipboard.copy(text);
        }
    }

    function copyLine(target, row, hunkIdx) {
        if (!root.diffViewer || row < 0) return;
        const text = root.diffViewer.extractSelectedText(
            target, row, 0, row, 1000000, hunkIdx !== undefined ? hunkIdx : -1);
        if (text !== undefined && text !== null) {
            root.clipboard.copy(text);
        }
    }

    function selectAllInActiveView() {
        if (!root.diffViewer || root.diffViewer.isEmpty) return;
        const mode = root.activeViewMode;
        if (mode === "inline" && inlineViewLoader.item && inlineViewLoader.item.listView.count > 0) {
            selTarget = "inline";
            selHunkIndex = -1;
            selAnchorRow = 0;
            selAnchorCol = 0;
            selFocusRow = inlineViewLoader.item.listView.count - 1;
            selFocusCol = 1000000;
        } else if (mode === "hunk" && hunkViewLoader.item && hunkViewLoader.item.listView.count > 0) {
            selTarget = "hunk";
            selHunkIndex = -1;
            selAnchorRow = 0;
            selAnchorCol = 0;
            selFocusRow = hunkViewLoader.item.listView.count - 1;
            selFocusCol = 1000000;
        } else if (mode === "blame" && blameViewLoader.item && blameViewLoader.item.listView.count > 0) {
            selTarget = "blame";
            selHunkIndex = -1;
            selAnchorRow = 0;
            selAnchorCol = 0;
            selFocusRow = blameViewLoader.item.listView.count - 1;
            selFocusCol = 1000000;
        } else if ((mode === "split" || mode === "") && splitViewLoader.item && splitViewLoader.item.listView.count > 0) {
            if (root.splitSingleSide !== "") {
                selTarget = "split-" + root.splitSingleSide;
            } else if (selTarget !== "split-left" && selTarget !== "split-right") {
                selTarget = "split-right";
            }
            selHunkIndex = -1;
            selAnchorRow = 0;
            selAnchorCol = 0;
            selFocusRow = splitViewLoader.item.listView.count - 1;
            selFocusCol = 1000000;
        }
        root.selectionStateChanged();
    }

    function handleDiffKeys(event) {
        if ((event.modifiers & Qt.ControlModifier) !== 0 && event.key === Qt.Key_C) {
            if (root.hasSelection) {
                root.copySelection();
                event.accepted = true;
            }
        } else if ((event.modifiers & Qt.ControlModifier) !== 0 && event.key === Qt.Key_A) {
            root.selectAllInActiveView();
            event.accepted = true;
        } else if (event.key === Qt.Key_Escape && root.hasSelection) {
            root.clearSelection();
            event.accepted = true;
        }
    }

    function syncCodeSelection(codeEdit, targetName, rowIndex, disabled, hunkIdx) {
        if (!codeEdit) return;
        const matchTarget = (root.selTarget === targetName)
            && (hunkIdx === undefined || hunkIdx < 0 || root.selHunkIndex === hunkIdx);
        if (disabled || !root.hasSelection || !matchTarget || rowIndex < root.selStartRow || rowIndex > root.selEndRow) {
            if (codeEdit.selectionStart !== codeEdit.selectionEnd) {
                codeEdit.deselect();
            }
            return;
        }
        const len = codeEdit.length;
        const s = (rowIndex === root.selStartRow) ? Math.min(root.selStartCol, len) : 0;
        const e = (rowIndex === root.selEndRow) ? Math.min(root.selEndCol, len) : len;
        if (e > s) {
            if (codeEdit.selectionStart !== s || codeEdit.selectionEnd !== e) {
                codeEdit.select(s, e);
            }
        } else if (codeEdit.selectionStart !== codeEdit.selectionEnd) {
            codeEdit.deselect();
        }
    }

    function currentFileKey() {
        const rev = (root.diffViewer && root.diffViewer.currentRevision) ? root.diffViewer.currentRevision : "";
        const scope = (root.diffViewer && root.diffViewer.currentScope) ? root.diffViewer.currentScope : "";
        const file = (root.diffViewer && root.diffViewer.filePath) ? root.diffViewer.filePath : "";
        return rev + "::" + scope + "::" + file;
    }

    function saveScrollForReload() {
        const lv = root.activeVerticalListView();
        if (lv && lv.contentHeight > lv.height) {
            root.savedScrollRatio = Math.max(0, Math.min(1.0, lv.contentY / (lv.contentHeight - lv.height)));
            root.savedScrollFileKey = root.currentFileKey();
            root.pendingScrollRestore = true;
        }
    }

    function applyLinesPatch(action, patch) {
        if (!root.canPartialStage || !patch || patch.canApply !== true || !root.diffViewer || !root.workingTree) {
            return false;
        }
        const repoPath = root.activeRepoPath;
        const filePath = root.diffViewer.filePath || "";
        const scope = root.diffViewer.currentScope || "unstaged";
        if (repoPath === "" || filePath === "") return false;

        root.saveScrollForReload();
        root.clearSelection();

        if (action === "stage") {
            return root.workingTree.stageLines(repoPath, filePath, scope, patch.oldLineNumbers, patch.newLineNumbers);
        }
        if (action === "unstage") {
            return root.workingTree.unstageLines(repoPath, filePath, patch.oldLineNumbers, patch.newLineNumbers);
        }
        if (action === "discard") {
            return root.workingTree.discardLines(repoPath, filePath, scope, patch.oldLineNumbers, patch.newLineNumbers);
        }
        return false;
    }

    function requestDiscardPatch(patch, kind) {
        if (!root.canPartialStage || !patch || patch.canApply !== true) return;
        root.pendingDiscardPatch = patch;
        root.pendingDiscardKind = kind || "lines";
        discardPatchConfirmDialog.open();
    }

    function stageHunkAt(target, headerRow) {
        if (!root.canPartialStage || !root.diffViewer) return false;
        const patch = root.diffViewer.hunkPatchSelectionForRow(target, headerRow);
        return root.applyLinesPatch("stage", patch);
    }

    function unstageHunkAt(target, headerRow) {
        if (!root.canPartialStage || !root.diffViewer) return false;
        const patch = root.diffViewer.hunkPatchSelectionForRow(target, headerRow);
        return root.applyLinesPatch("unstage", patch);
    }

    function requestDiscardHunkAt(target, headerRow) {
        if (!root.canPartialStage || !root.diffViewer) return;
        const patch = root.diffViewer.hunkPatchSelectionForRow(target, headerRow);
        if (patch && patch.canApply === true) {
            root.requestDiscardPatch(patch, "hunk");
        }
    }

    function scrollToHighlightedBlock() {
        if (!root.diffViewer || root.diffViewer.highlightStartLine <= 0) return;
        Qt.callLater(function () {
            if (!root.diffViewer || root.activeViewMode === "blame") return;
            const row = root.diffViewer.firstHighlightedRow(root.activeViewMode);
            const lv = root.activeVerticalListView();
            if (lv && row >= 0 && row < lv.count) lv.positionViewAtIndex(row, ListView.Center);
        });
    }

    function activeVerticalListView() {
        if (!root.diffViewer || root.showingMarkdownPreview) return null;
        const mode = root.activeViewMode;
        if (mode === "inline") return inlineViewLoader.item ? inlineViewLoader.item.listView : null;
        if (mode === "hunk") return hunkViewLoader.item ? hunkViewLoader.item.listView : null;
        if (mode === "blame") return blameViewLoader.item ? blameViewLoader.item.listView : null;
        return splitViewLoader.item ? splitViewLoader.item.listView : null;
    }

    Connections {
        target: root.diffViewer

        function onDiffDefaultsChanged() {
            root.wrapMarkdown = root.diffViewer.defaultWrapMarkdown;
            root.wrapCode = root.diffViewer.defaultWrapCode;
        }

        function onContextLinesChanged() {
            root.saveScrollForReload();
        }

        function onDiffLoaded() {
            root.clearSelection();
            root.selectionVersion += 1;
            root.scrollToHighlightedBlock();
            const key = root.currentFileKey();
            if (key !== root.lastLoadedFileKey) {
                root.lastLoadedFileKey = key;
                root.horizontalScrollX = 0;
                root.pendingScrollRestore = false;
            } else {
                if (root.horizontalScrollX > root.currentMaxScroll) {
                    root.horizontalScrollX = root.currentMaxScroll;
                }
                if (root.diffViewer.highlightStartLine > 0) {
                    root.pendingScrollRestore = false;
                } else if (root.pendingScrollRestore && key === root.savedScrollFileKey) {
                    const ratio = root.savedScrollRatio;
                    root.pendingScrollRestore = false;
                    Qt.callLater(function () {
                        const lv = root.activeVerticalListView();
                        if (lv && lv.contentHeight > lv.height) {
                            lv.contentY = Math.max(0, Math.min(lv.contentHeight - lv.height, ratio * (lv.contentHeight - lv.height)));
                        }
                    });
                }
            }
        }

        // Line history: bring the followed block into view in a full diff
        function onHighlightRangeChanged() {
            root.scrollToHighlightedBlock();
        }

        function onBlameLoaded() {
            if (root.selTarget === "blame") {
                root.clearSelection();
            }
        }

        function onViewModeChanged() {
            root.clearSelection();
            root.horizontalScrollX = 0;
            root.scrollToHighlightedBlock();
        }
    }

    readonly property alias copyMenu: diffCopyMenu

    FluxMenu {
        id: diffCopyMenu

        FluxMenuItem {
            objectName: "contextStageLinesItem"
            visible: Boolean(root.activeMenuPatch && !root.isStagedScope)
            text: root.activeMenuUsesSelection
                ? (root.activeMenuPatch && root.activeMenuPatch.count === 1
                    ? qsTr("Stage selected line")
                    : qsTr("Stage selected lines (%1)").arg(root.activeMenuPatch ? root.activeMenuPatch.count : 0))
                : qsTr("Stage line")
            onTriggered: root.applyLinesPatch("stage", root.activeMenuPatch)
        }
        FluxMenuItem {
            objectName: "contextUnstageLinesItem"
            visible: Boolean(root.activeMenuPatch && root.isStagedScope)
            text: root.activeMenuUsesSelection
                ? (root.activeMenuPatch && root.activeMenuPatch.count === 1
                    ? qsTr("Unstage selected line")
                    : qsTr("Unstage selected lines (%1)").arg(root.activeMenuPatch ? root.activeMenuPatch.count : 0))
                : qsTr("Unstage line")
            onTriggered: root.applyLinesPatch("unstage", root.activeMenuPatch)
        }
        FluxMenuItem {
            objectName: "contextDiscardLinesItem"
            visible: Boolean(root.activeMenuPatch && !root.isStagedScope)
            text: root.activeMenuUsesSelection
                ? (root.activeMenuPatch && root.activeMenuPatch.count === 1
                    ? qsTr("Discard selected line")
                    : qsTr("Discard selected lines (%1)").arg(root.activeMenuPatch ? root.activeMenuPatch.count : 0))
                : qsTr("Discard line")
            onTriggered: root.requestDiscardPatch(root.activeMenuPatch, root.activeMenuUsesSelection ? "lines" : "line")
        }
        FluxMenuSeparator {
            visible: Boolean(root.activeMenuPatch)
        }

        FluxMenuItem {
            text: root.hasSelection ? qsTr("Copy selection") : qsTr("Copy line")
            enabled: root.hasSelection || root.contextMenuRow >= 0
            onTriggered: {
                if (root.hasSelection) {
                    root.copySelection();
                } else if (root.contextMenuRow >= 0 && root.contextMenuTarget !== "") {
                    root.copyLine(root.contextMenuTarget, root.contextMenuRow, root.contextMenuHunkIndex);
                }
            }
        }
        FluxMenuItem {
            text: qsTr("History of the selection (%1)").arg(FluxShortcuts.labels["history.selectionHistory"])
            visible: root.canShowSelectionHistory
            onTriggered: root.requestSelectionHistory()
        }
        FluxMenuItem {
            text: qsTr("Select all")
            enabled: root.diffViewer && !root.diffViewer.isEmpty
            onTriggered: { root.selectAllInActiveView(); }
        }
        FluxMenuSeparator {
            visible: root.hasSelection
        }
        FluxMenuItem {
            text: qsTr("Deselect")
            visible: root.hasSelection
            onTriggered: { root.clearSelection(); }
        }
    }

    FluxConfirmDialog {
        id: discardPatchConfirmDialog
        objectName: "discardPatchConfirmDialog"
        destructive: true
        headerText: root.pendingDiscardKind === "hunk"
            ? qsTr("Discard hunk?")
            : (root.pendingDiscardKind === "line" ? qsTr("Discard line?") : qsTr("Discard selected lines?"))
        messageText: {
            const count = root.pendingDiscardPatch ? root.pendingDiscardPatch.count : 0;
            const file = (root.diffViewer && root.diffViewer.filePath) ? root.diffViewer.filePath : "";
            return count === 1
                ? qsTr("Discard 1 changed line in %1? This cannot be undone.").arg(file)
                : qsTr("Discard %1 changed lines in %2? This cannot be undone.").arg(count).arg(file);
        }
        confirmText: qsTr("Discard")
        onConfirmed: {
            const patch = root.pendingDiscardPatch;
            root.pendingDiscardPatch = null;
            if (patch) root.applyLinesPatch("discard", patch);
        }
        onCancelled: root.pendingDiscardPatch = null
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ==========================================
        // DIFF VIEWER HEADER
        // ==========================================
        DiffToolbar {
            dockHost: root.dockHost
            Layout.fillWidth: true
            diffViewer: root.diffViewer
            showBackButton: root.showBackButton
            isMarkdown: root.isMarkdown
            isSvgPreviewable: root.isSvgPreviewable
            showingMarkdownPreview: root.showingMarkdownPreview
            showingRichPreview: root.showingRichPreview
            effectiveWrap: root.effectiveWrap
            onBackRequested: root.backRequested()
            onToggleWrapRequested: {
                if (root.isMarkdown) {
                    root.wrapMarkdown = !root.wrapMarkdown;
                } else {
                    root.wrapCode = !root.wrapCode;
                }
            }
        }

        // Selection staging bar: appears whenever changed (+/-) lines are selected in a working-tree diff.
        Rectangle {
            id: selectionStageBar
            objectName: "diffSelectionStageBar"
            visible: Boolean(root.selectionPatch && root.showingCodeDiff)
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            color: root.theme.surface
            border.color: root.theme.borderSubtle
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 10
                spacing: 8

                Rectangle {
                    Layout.preferredWidth: 3
                    Layout.preferredHeight: 16
                    radius: 1
                    color: root.isStagedScope ? root.theme.warning : root.theme.success
                }

                Text {
                    Layout.fillWidth: true
                    text: {
                        const c = root.selectionPatch ? root.selectionPatch.count : 0;
                        return c === 1 ? qsTr("1 changed line selected") : qsTr("%1 changed lines selected").arg(c);
                    }
                    color: root.theme.textSecondary
                    font.pixelSize: 11
                    font.bold: true
                    elide: Text.ElideRight
                }

                FluxActionButton {
                    objectName: "stageSelectedLinesButton"
                    visible: !root.isStagedScope
                    variant: "success"
                    Layout.preferredHeight: 24
                    fontPixelSize: 11
                    horizontalPadding: 10
                    text: (root.selectionPatch && root.selectionPatch.count === 1)
                        ? qsTr("Stage line")
                        : qsTr("Stage selected lines")
                    onClicked: root.applyLinesPatch("stage", root.selectionPatch)
                }

                FluxActionButton {
                    objectName: "discardSelectedLinesButton"
                    visible: !root.isStagedScope
                    variant: "danger"
                    Layout.preferredHeight: 24
                    fontPixelSize: 11
                    horizontalPadding: 10
                    text: (root.selectionPatch && root.selectionPatch.count === 1)
                        ? qsTr("Discard line")
                        : qsTr("Discard selected lines")
                    onClicked: root.requestDiscardPatch(root.selectionPatch,
                        (root.selectionPatch && root.selectionPatch.count === 1) ? "line" : "lines")
                }

                FluxActionButton {
                    objectName: "unstageSelectedLinesButton"
                    visible: root.isStagedScope
                    baseColor: root.theme.warningBg
                    hoverColor: root.theme.warning
                    baseBorderColor: root.theme.warning
                    textColor: root.theme.warningText
                    hoverTextColor: root.theme.selectionText
                    Layout.preferredHeight: 24
                    fontPixelSize: 11
                    horizontalPadding: 10
                    text: (root.selectionPatch && root.selectionPatch.count === 1)
                        ? qsTr("Unstage line")
                        : qsTr("Unstage selected lines")
                    onClicked: root.applyLinesPatch("unstage", root.selectionPatch)
                }

                FluxIconButton {
                    theme: root.theme
                    Layout.preferredWidth: 24
                    Layout.preferredHeight: 24
                    iconName: "close"
                    iconSize: 12
                    tooltipText: qsTr("Clear selection")
                    onClicked: root.clearSelection()
                }
            }
        }

        // ==========================================
        // DIFF CONTENT AREA (only the active view is loaded in memory)
        // ==========================================
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Text {
                anchors.centerIn: parent
                visible: !root.diffViewer || root.diffViewer.isEmpty
                text: (root.diffViewer && root.diffViewer.isLoading)
                    ? qsTr("Loading diff...")
                    : qsTr("Select a file to see its diff or blame")
                color: root.theme.textMuted
                font.pixelSize: 13
            }

            // Rich Binary / Image / SVG / Archive / Font / Hex Preview
            Loader {
                anchors.fill: parent
                active: root.showingRichPreview
                visible: active
                sourceComponent: Component {
                    RichFilePreviewView {
                        diffViewer: root.diffViewer
                        monoFont: root.monoFont
                    }
                }
            }

            // 0. MARKDOWN RENDERED PREVIEW
            Loader {
                anchors.fill: parent
                active: root.showingMarkdownPreview
                visible: active
                sourceComponent: Component {
                    MarkdownPreviewView {
                        diffViewer: root.diffViewer
                        monoFont: root.monoFont
                    }
                }
            }

            // 1. INLINE VIEW (Unified Diff)
            Loader {
                id: inlineViewLoader
                anchors.fill: parent
                active: root.showingCodeDiff && root.activeViewMode === "inline"
                visible: active
                sourceComponent: Component {
                    DiffInlineView {
                        panel: root
                    }
                }
            }

            // 2. SPLIT VIEW (Side-by-Side Diff)
            Loader {
                id: splitViewLoader
                anchors.fill: parent
                active: root.showingCodeDiff && (root.activeViewMode === "split" || root.activeViewMode === "")
                visible: active
                sourceComponent: Component {
                    DiffSplitView {
                        panel: root
                    }
                }
            }

            // 3. HUNK VIEW (Virtualized Hunk Cards)
            Loader {
                id: hunkViewLoader
                anchors.fill: parent
                active: root.showingCodeDiff && root.activeViewMode === "hunk"
                visible: active
                sourceComponent: Component {
                    DiffHunkView {
                        panel: root
                    }
                }
            }

            // 4. BLAME VIEW (Virtualized Line Annotations & Code)
            Loader {
                id: blameViewLoader
                anchors.fill: parent
                active: root.showingCodeDiff && root.activeViewMode === "blame"
                visible: active
                sourceComponent: Component {
                    DiffBlameView {
                        panel: root
                    }
                }
            }
        }
    }
}
