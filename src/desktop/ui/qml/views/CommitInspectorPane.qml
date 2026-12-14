import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"
import "FluxUiUtils.js" as UiUtils

Rectangle {
    id: inspector
    readonly property FluxTheme theme: Theme

    property var sessionVm: null
    property var branchManager: null
    property var selectedCommit: null
    property var commitFiles: []
    property var selectedFile: null
    property bool isDiffOpen: false
    // Part of the diff sidebar (file/line history): the commit header is compacted to leave room
    property bool isSidebarLayout: false
    // Line history: the commit details take the place of the file list (the diff shows the one file)
    property bool isLineHistoryMode: false
    property bool isWipSelected: false
    property bool isStashSelected: false
    property bool isMultiSelectMode: false
    property string multiSelectViewMode: "total"
    property var multiCommitSummary: null
    property var multiCommitGroups: []
    property string activeDiffCommitSha: ""

    property bool multiCommitsListExpanded: false
    property var collapsedMultiCommitShas: ({})
    property string fileViewMode: "path" // "path" | "tree"
    property string fileCategoryFilter: "all" // "all" | "M" | "A" | "D" | "R"
    property string fileSortOrder: "name_asc" // "name_asc" | "name_desc" | "git"
    property var treeItems: []
    property var wipUnstagedTreeItems: []
    property var wipStagedTreeItems: []
    property bool wipUnstagedExpanded: true
    property bool wipStagedExpanded: true
    property var collapsedFolders: ({})
    property string fileSearchQuery: ""

    signal startMessageEditRequested()
    signal createBranchRequested(string startPoint)
    signal openFileDiffRequested(var file)
    signal openMultiCommitFileDiffRequested(var file, string specificCommitSha)
    signal fileContextMenuRequested(string filePath)
    signal commitRequested(string summary, string description)

    color: inspector.theme.surface
    radius: 12
    border.color: inspector.theme.borderSubtle
    border.width: 1
    clip: true

    function countByStatus(statuses) {
        if (!inspector.commitFiles) return 0;
        let count = 0;
        for (let i = 0; i < inspector.commitFiles.length; ++i) {
            const st = inspector.commitFiles[i] ? inspector.commitFiles[i].status : "";
            if (statuses.indexOf(st) !== -1) count++;
        }
        return count;
    }

    function resetForCommitSelection() {
        inspector.fileCategoryFilter = "all";
        inspector.collapsedFolders = ({});
        inspector.updateTreeItems();
    }

    readonly property bool hasCollapsedFolders: {
        const keys = Object.keys(inspector.collapsedFolders);
        for (let i = 0; i < keys.length; ++i) {
            if (inspector.collapsedFolders[keys[i]]) return true;
        }
        return false;
    }

    readonly property int totalFilesCount: inspector.commitFiles ? inspector.commitFiles.length : 0
    readonly property int addedFilesCount: countByStatus(["A"])
    readonly property int modifiedFilesCount: countByStatus(["M"])
    readonly property int deletedFilesCount: countByStatus(["D"])
    readonly property int renamedFilesCount: countByStatus(["R", "C"])

    readonly property var filteredCommitFiles: UiUtils.filterFiles(
        inspector.commitFiles,
        inspector.fileCategoryFilter,
        inspector.fileSearchQuery)

    readonly property var sortedPathFiles: {
        const list = (inspector.filteredCommitFiles || []).slice(0);
        if (inspector.fileSortOrder === "name_asc") {
            list.sort(function (a, b) {
                return UiUtils.getFilename(a.path).toLowerCase().localeCompare(UiUtils.getFilename(b.path).toLowerCase());
            });
        } else if (inspector.fileSortOrder === "name_desc") {
            list.sort(function (a, b) {
                return UiUtils.getFilename(b.path).toLowerCase().localeCompare(UiUtils.getFilename(a.path).toLowerCase());
            });
        }
        return list;
    }

    function splitWipFiles(wantStaged) {
        if (!inspector.isWipSelected || !inspector.sortedPathFiles) return [];
        const list = [];
        for (let i = 0; i < inspector.sortedPathFiles.length; ++i) {
            const f = inspector.sortedPathFiles[i];
            if (f && Boolean(f.isStaged) === wantStaged) {
                list.push(f);
            }
        }
        return list;
    }

    function countWipFiles(wantStaged) {
        if (!inspector.isWipSelected || !inspector.commitFiles) return 0;
        let count = 0;
        for (let i = 0; i < inspector.commitFiles.length; ++i) {
            if (inspector.commitFiles[i] && Boolean(inspector.commitFiles[i].isStaged) === wantStaged) count++;
        }
        return count;
    }

    readonly property var wipUnstagedPathFiles: splitWipFiles(false)
    readonly property var wipStagedPathFiles: splitWipFiles(true)
    readonly property int wipUnstagedTotalCount: countWipFiles(false)
    readonly property int wipStagedTotalCount: countWipFiles(true)

    onFilteredCommitFilesChanged: inspector.updateTreeItems()
    onIsWipSelectedChanged: inspector.updateTreeItems()
    onFileViewModeChanged: inspector.updateTreeItems()

    function updateTreeItems() {
        if (inspector.isWipSelected) {
            inspector.treeItems = [];
            inspector.wipUnstagedTreeItems = UiUtils.buildTreeItemsForFiles(
                inspector.wipUnstagedPathFiles, "wip-unstaged:", inspector.fileSortOrder, inspector.collapsedFolders, inspector.fileSearchQuery);
            inspector.wipStagedTreeItems = UiUtils.buildTreeItemsForFiles(
                inspector.wipStagedPathFiles, "wip-staged:", inspector.fileSortOrder, inspector.collapsedFolders, inspector.fileSearchQuery);
        } else {
            inspector.treeItems = UiUtils.buildTreeItemsForFiles(
                inspector.filteredCommitFiles, "commit:", inspector.fileSortOrder, inspector.collapsedFolders, inspector.fileSearchQuery);
            inspector.wipUnstagedTreeItems = [];
            inspector.wipStagedTreeItems = [];
        }
    }

    function toggleFolder(fullPath) {
        const c = Object.assign({}, inspector.collapsedFolders);
        c[fullPath] = !c[fullPath];
        inspector.collapsedFolders = c;
        inspector.updateTreeItems();
    }

    function expandAllFolders() {
        inspector.collapsedFolders = ({});
        inspector.updateTreeItems();
    }

    function collapseAllFolders() {
        const c = {};
        if (inspector.isWipSelected) {
            UiUtils.markFoldersCollapsed(inspector.wipUnstagedPathFiles, "wip-unstaged:", c);
            UiUtils.markFoldersCollapsed(inspector.wipStagedPathFiles, "wip-staged:", c);
        } else {
            UiUtils.markFoldersCollapsed(inspector.filteredCommitFiles, "commit:", c);
        }
        inspector.collapsedFolders = c;
        inspector.updateTreeItems();
    }

    function cycleFileSort() {
        if (inspector.fileSortOrder === "name_asc") {
            inspector.fileSortOrder = "name_desc";
        } else if (inspector.fileSortOrder === "name_desc") {
            inspector.fileSortOrder = "git";
        } else {
            inspector.fileSortOrder = "name_asc";
        }
        inspector.updateTreeItems();
    }

    // Placeholder when no commit is selected
    Rectangle {
        anchors.centerIn: parent
        visible: inspector.selectedCommit === null && !inspector.isMultiSelectMode
        color: "transparent"
        width: 260
        height: 120
        ColumnLayout {
            anchors.centerIn: parent
            spacing: 8
            FluxIcon {
                name: "pointer"
                size: 30
                color: inspector.theme.textMuted
                Layout.alignment: Qt.AlignHCenter
            }
            Text {
                text: qsTr("Select a commit to see its details and changed files.")
                color: inspector.theme.textMuted
                font.pixelSize: 12
                horizontalAlignment: Text.AlignHCenter
            }
        }
    }

    // At small window heights a full-width terminal can leave less room than the staging
    // lists and commit editor need. Keep both usable without creating another editor.
    Flickable {
        id: viewport
        objectName: "inspectorViewport"
        anchors.fill: parent
        anchors.margins: 16
        contentWidth: width
        contentHeight: Math.max(height, inspector.isWipSelected ? detailsColumn.implicitHeight : 0)
        interactive: contentHeight > height
        clip: interactive
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: FluxScrollBar {
            parent: inspector
            anchors.top: viewport.top
            anchors.bottom: viewport.bottom
            anchors.right: parent.right
            anchors.rightMargin: 4
        }

        function revealEditor() {
            let current = inspector.Window.activeFocusItem;
            while (current && current !== inspector) {
                if (current === commitBox) {
                    contentY = Math.max(0, contentHeight - height);
                    return;
                }
                current = current.parent;
            }
        }
        onHeightChanged: if (interactive) Qt.callLater(revealEditor)
        onContentHeightChanged: if (contentY > contentHeight - height) contentY = Math.max(0, contentHeight - height)
        Connections {
            target: inspector.Window.window
            enabled: viewport.interactive && inspector.visible
            function onActiveFocusItemChanged() { viewport.revealEditor(); }
        }
    }

    ColumnLayout {
        id: detailsColumn
        parent: viewport.contentItem
        anchors.fill: parent
        spacing: inspector.isWipSelected && inspector.height < 550 ? 6 : 12
        visible: inspector.selectedCommit !== null || inspector.isMultiSelectMode

        CommitMultiSelectBanner {
            Layout.fillWidth: true
            visible: inspector.isMultiSelectMode
            theme: inspector.theme
            branchManager: inspector.branchManager
            multiSelectViewMode: inspector.multiSelectViewMode
            multiCommitSummary: inspector.multiCommitSummary
            multiCommitGroups: inspector.multiCommitGroups
            multiCommitsListExpanded: inspector.multiCommitsListExpanded
            onToggleCommitsListRequested: inspector.multiCommitsListExpanded = !inspector.multiCommitsListExpanded
        }

        CommitSingleHeader {
            Layout.fillWidth: true
            visible: !inspector.isWipSelected && !inspector.isMultiSelectMode
            theme: inspector.theme
            sessionVm: inspector.sessionVm
            selectedCommit: inspector.selectedCommit
            isStashSelected: inspector.isStashSelected
            isMultiSelectMode: inspector.isMultiSelectMode
            compact: inspector.isSidebarLayout && !inspector.isLineHistoryMode
            onStartMessageEditRequested: inspector.startMessageEditRequested()
            onCreateBranchRequested: function (sha) { inspector.createBranchRequested(sha); }
        }

        // WIP Header Info when WIP IS SELECTED
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            visible: inspector.isWipSelected

            RowLayout {
                spacing: 8
                Rectangle {
                    width: 10
                    height: 10
                    radius: 5
                    color: inspector.theme.warning
                }
                Text {
                    text: "// WIP (Work In Progress)"
                    color: inspector.theme.warning
                    font.bold: true
                    font.pixelSize: 15
                }
            }

            Text {
                text: qsTr("Uncommitted local changes in the working directory. Stage the files and create the commit below.")
                visible: inspector.height >= 550
                wrapMode: Text.Wrap
                color: inspector.theme.textMuted
                font.pixelSize: 11
                Layout.fillWidth: true
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: inspector.theme.border
        }

        CommitFileFilterToolbar {
            visible: !inspector.isLineHistoryMode
            Layout.fillWidth: true
            theme: inspector.theme
            sessionVm: inspector.sessionVm
            isWipSelected: inspector.isWipSelected
            isMultiSelectMode: inspector.isMultiSelectMode
            multiSelectViewMode: inspector.multiSelectViewMode
            totalFilesCount: inspector.totalFilesCount
            modifiedFilesCount: inspector.modifiedFilesCount
            addedFilesCount: inspector.addedFilesCount
            deletedFilesCount: inspector.deletedFilesCount
            renamedFilesCount: inspector.renamedFilesCount
            fileCategoryFilter: inspector.fileCategoryFilter
            fileViewMode: inspector.fileViewMode
            fileSortOrder: inspector.fileSortOrder
            hasCollapsedFolders: inspector.hasCollapsedFolders
            hasTreeItems: inspector.isWipSelected
                ? (inspector.wipUnstagedTreeItems.length > 0 || inspector.wipStagedTreeItems.length > 0)
                : inspector.treeItems.length > 0
            fileSearchQuery: inspector.fileSearchQuery

            onCategoryFilterSelected: function (cat) { inspector.fileCategoryFilter = cat; }
            onFileViewModeSelected: function (mode) {
                inspector.fileViewMode = mode;
                inspector.updateTreeItems();
            }
            onExpandAllRequested: inspector.expandAllFolders()
            onCollapseAllRequested: inspector.collapseAllFolders()
            onSortCycleRequested: inspector.cycleFileSort()
            onFileSearchQueryEdited: function (q) { inspector.fileSearchQuery = q; }
        }

        Item {
            visible: inspector.isLineHistoryMode
            Layout.fillWidth: true
            Layout.fillHeight: true
        }

        CommitFilesPane {
            visible: !inspector.isLineHistoryMode && !inspector.isWipSelected
                && (!inspector.isMultiSelectMode || inspector.multiSelectViewMode === "total")
            Layout.fillWidth: true
            Layout.fillHeight: true
            pathFiles: inspector.sortedPathFiles
            treeModel: inspector.treeItems
            treeScope: "commit:"
            emptyText: inspector.totalFilesCount === 0
                ? (inspector.isMultiSelectMode ? qsTr("No net changes in the selected commits") : qsTr("No files changed in this commit"))
                : qsTr("No files match the selected filter")
            fileViewMode: inspector.fileViewMode
            selectedFile: inspector.selectedFile
            isWipSelected: inspector.isWipSelected
            isMultiSelectMode: inspector.isMultiSelectMode
            sessionVm: inspector.sessionVm
            onOpenFileDiffRequested: function (file) { inspector.openFileDiffRequested(file); }
            onFileContextMenuRequested: function (path) { inspector.fileContextMenuRequested(path); }
            onToggleFolderRequested: function (fullPath) { inspector.toggleFolder(fullPath); }
        }

        CommitMultiGroupsView {
            visible: inspector.isMultiSelectMode && inspector.multiSelectViewMode === "by_commit"
            Layout.fillWidth: true
            Layout.fillHeight: true
            theme: inspector.theme
            groups: inspector.multiCommitGroups
            collapsedMultiCommitShas: inspector.collapsedMultiCommitShas
            isDiffOpen: inspector.isDiffOpen
            selectedFile: inspector.selectedFile
            activeDiffCommitSha: inspector.activeDiffCommitSha
            fileCategoryFilter: inspector.fileCategoryFilter
            fileSearchQuery: inspector.fileSearchQuery
            onToggleGroupCollapsedRequested: function (commitSha) {
                const next = Object.assign({}, inspector.collapsedMultiCommitShas);
                if (next[commitSha]) {
                    delete next[commitSha];
                } else {
                    next[commitSha] = true;
                }
                inspector.collapsedMultiCommitShas = next;
            }
            onOpenMultiCommitFileDiffRequested: function (file, sha) {
                inspector.openMultiCommitFileDiffRequested(file, sha);
            }
        }

        CommitWipFilesSplitPane {
            visible: inspector.isWipSelected
            Layout.fillWidth: true
            Layout.fillHeight: true
            // Both expanded sections need at least 76 px each plus the 10 px handle.
            Layout.preferredHeight: 162
            Layout.minimumHeight: 162
            theme: inspector.theme
            sessionVm: inspector.sessionVm
            selectedFile: inspector.selectedFile
            isWipSelected: inspector.isWipSelected
            isMultiSelectMode: inspector.isMultiSelectMode
            fileViewMode: inspector.fileViewMode
            wipUnstagedPathFiles: inspector.wipUnstagedPathFiles
            wipStagedPathFiles: inspector.wipStagedPathFiles
            wipUnstagedTreeItems: inspector.wipUnstagedTreeItems
            wipStagedTreeItems: inspector.wipStagedTreeItems
            wipUnstagedTotalCount: inspector.wipUnstagedTotalCount
            wipStagedTotalCount: inspector.wipStagedTotalCount
            wipUnstagedExpanded: inspector.wipUnstagedExpanded
            wipStagedExpanded: inspector.wipStagedExpanded
            onOpenFileDiffRequested: function (file) { inspector.openFileDiffRequested(file); }
            onFileContextMenuRequested: function (path) { inspector.fileContextMenuRequested(path); }
            onToggleFolderRequested: function (fullPath) { inspector.toggleFolder(fullPath); }
            onToggleUnstagedExpandedRequested: inspector.wipUnstagedExpanded = !inspector.wipUnstagedExpanded
            onToggleStagedExpandedRequested: inspector.wipStagedExpanded = !inspector.wipStagedExpanded
        }

        WipCommitBox {
            id: commitBox
            visible: inspector.isWipSelected
            Layout.fillWidth: true
            Layout.preferredHeight: implicitHeight
            sessionVm: inspector.sessionVm
            totalFilesCount: inspector.totalFilesCount
            onCommitRequested: function (summary, description) {
                inspector.commitRequested(summary, description);
            }
        }
    }
}
