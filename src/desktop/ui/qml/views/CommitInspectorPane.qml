import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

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
    property alias fileSearchQuery: filters.fileSearchQuery

    function resetForCommitSelection() { filters.resetForCommitSelection(); }

    signal startMessageEditRequested()
    signal createBranchRequested(string startPoint)
    signal openFileDiffRequested(var file)
    signal openMultiCommitFileDiffRequested(var file, string specificCommitSha)
    signal fileContextMenuRequested(string filePath)

    color: inspector.theme.surface
    radius: 12
    border.color: inspector.theme.borderSubtle
    border.width: 1
    clip: true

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

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: inspector.height < 460 ? 6 : 12
        visible: !inspector.isWipSelected && (inspector.selectedCommit !== null || inspector.isMultiSelectMode)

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
            compact: (inspector.isSidebarLayout || inspector.height < 420) && !inspector.isLineHistoryMode
            onStartMessageEditRequested: inspector.startMessageEditRequested()
            onCreateBranchRequested: function (sha) { inspector.createBranchRequested(sha); }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: inspector.theme.border
        }

        CommitBrowserFilters {
            id: filters
            visible: !inspector.isLineHistoryMode
            Layout.fillWidth: true
            theme: inspector.theme
            sessionVm: inspector.sessionVm
            commitFiles: inspector.isWipSelected ? [] : inspector.commitFiles
            isMultiSelectMode: inspector.isMultiSelectMode
            multiSelectViewMode: inspector.multiSelectViewMode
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
            pathFiles: filters.sortedPathFiles
            treeModel: filters.treeItems
            treeScope: "commit:"
            emptyText: filters.totalFilesCount === 0
                ? (inspector.isMultiSelectMode ? qsTr("No net changes in the selected commits") : qsTr("No files changed in this commit"))
                : qsTr("No files match the selected filter")
            fileViewMode: filters.fileViewMode
            selectedFile: inspector.selectedFile
            isWipSelected: inspector.isWipSelected
            isMultiSelectMode: inspector.isMultiSelectMode
            sessionVm: inspector.sessionVm
            onOpenFileDiffRequested: function (file) { inspector.openFileDiffRequested(file); }
            onFileContextMenuRequested: function (path) { inspector.fileContextMenuRequested(path); }
            onToggleFolderRequested: function (fullPath) { filters.toggleFolder(fullPath); }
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
            fileCategoryFilter: filters.fileCategoryFilter
            fileSearchQuery: filters.fileSearchQuery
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
    }
}
