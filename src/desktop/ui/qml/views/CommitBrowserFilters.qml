import QtQuick
import "FluxUiUtils.js" as UiUtils

// A pinned working tree and the selected commit have independent filters and folder expansion.
CommitFileFilterToolbar {
    id: filters
    property var commitFiles: []
    property var collapsedFolders: ({})
    hasTreeItems: isWipSelected ? wipUnstagedTreeItems.length > 0 || wipStagedTreeItems.length > 0 : treeItems.length > 0
    onCategoryFilterSelected: function (cat) { filters.fileCategoryFilter = cat; }
    onFileViewModeSelected: function (mode) { filters.fileViewMode = mode; }
    onExpandAllRequested: filters.collapsedFolders = ({})
    onCollapseAllRequested: filters.collapseAllFolders()
    onSortCycleRequested: filters.cycleFileSort()
    onFileSearchQueryEdited: function (q) { filters.fileSearchQuery = q; }

    function countByStatus(statuses) {
        if (!filters.commitFiles) return 0;
        let count = 0;
        for (let i = 0; i < filters.commitFiles.length; ++i) {
            const st = filters.commitFiles[i] ? filters.commitFiles[i].status : "";
            if (statuses.indexOf(st) !== -1) count++;
        }
        return count;
    }

    function resetForCommitSelection() {
        filters.fileCategoryFilter = "all";
        filters.collapsedFolders = ({});
    }

    hasCollapsedFolders: {
        const keys = Object.keys(filters.collapsedFolders);
        for (let i = 0; i < keys.length; ++i) {
            if (filters.collapsedFolders[keys[i]]) return true;
        }
        return false;
    }

    totalFilesCount: filters.commitFiles ? filters.commitFiles.length : 0
    addedFilesCount: countByStatus(["A"])
    modifiedFilesCount: countByStatus(["M"])
    deletedFilesCount: countByStatus(["D"])
    renamedFilesCount: countByStatus(["R", "C"])

    readonly property var filteredCommitFiles: UiUtils.filterFiles(
        filters.commitFiles,
        filters.fileCategoryFilter,
        filters.fileSearchQuery)

    readonly property var sortedPathFiles: {
        const list = (filters.filteredCommitFiles || []).slice(0);
        if (filters.fileSortOrder === "name_asc") {
            list.sort(function (a, b) {
                return UiUtils.getFilename(a.path).toLowerCase().localeCompare(UiUtils.getFilename(b.path).toLowerCase());
            });
        } else if (filters.fileSortOrder === "name_desc") {
            list.sort(function (a, b) {
                return UiUtils.getFilename(b.path).toLowerCase().localeCompare(UiUtils.getFilename(a.path).toLowerCase());
            });
        }
        return list;
    }

    function splitWipFiles(wantStaged) {
        if (!filters.isWipSelected || !filters.sortedPathFiles) return [];
        const list = [];
        for (let i = 0; i < filters.sortedPathFiles.length; ++i) {
            const f = filters.sortedPathFiles[i];
            if (f && Boolean(f.isStaged) === wantStaged) {
                list.push(f);
            }
        }
        return list;
    }

    function countWipFiles(wantStaged) {
        if (!filters.isWipSelected || !filters.commitFiles) return 0;
        let count = 0;
        for (let i = 0; i < filters.commitFiles.length; ++i) {
            if (filters.commitFiles[i] && Boolean(filters.commitFiles[i].isStaged) === wantStaged) count++;
        }
        return count;
    }

    readonly property var wipUnstagedPathFiles: splitWipFiles(false)
    readonly property var wipStagedPathFiles: splitWipFiles(true)
    readonly property int wipUnstagedTotalCount: countWipFiles(false)
    readonly property int wipStagedTotalCount: countWipFiles(true)

    readonly property var treeItems: isWipSelected ? [] : UiUtils.buildTreeItemsForFiles(
        filteredCommitFiles, "commit:", fileSortOrder, collapsedFolders, fileSearchQuery)
    readonly property var wipUnstagedTreeItems: !isWipSelected ? [] : UiUtils.buildTreeItemsForFiles(
        wipUnstagedPathFiles, "wip-unstaged:", fileSortOrder, collapsedFolders, fileSearchQuery)
    readonly property var wipStagedTreeItems: !isWipSelected ? [] : UiUtils.buildTreeItemsForFiles(
        wipStagedPathFiles, "wip-staged:", fileSortOrder, collapsedFolders, fileSearchQuery)

    function toggleFolder(fullPath) {
        const c = Object.assign({}, filters.collapsedFolders);
        c[fullPath] = !c[fullPath];
        filters.collapsedFolders = c;
    }

    function collapseAllFolders() {
        const c = {};
        if (filters.isWipSelected) {
            UiUtils.markFoldersCollapsed(filters.wipUnstagedPathFiles, "wip-unstaged:", c);
            UiUtils.markFoldersCollapsed(filters.wipStagedPathFiles, "wip-staged:", c);
        } else {
            UiUtils.markFoldersCollapsed(filters.filteredCommitFiles, "commit:", c);
        }
        filters.collapsedFolders = c;
    }

    function cycleFileSort() {
        if (filters.fileSortOrder === "name_asc") {
            filters.fileSortOrder = "name_desc";
        } else if (filters.fileSortOrder === "name_desc") {
            filters.fileSortOrder = "git";
        } else {
            filters.fileSortOrder = "name_asc";
        }
    }
}
