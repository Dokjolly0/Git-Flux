import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

SplitView {
    id: wipSplit

    required property FluxTheme theme
    property var sessionVm: null
    property var selectedFile: null
    // Staged paths to highlight (a group of "Assess two commits")
    property var highlightedPaths: []
    property bool isWipSelected: false
    property bool isMultiSelectMode: false
    property string fileViewMode: "path"
    property var wipUnstagedPathFiles: []
    property var wipStagedPathFiles: []
    property var wipUnstagedTreeItems: []
    property var wipStagedTreeItems: []
    property int wipUnstagedTotalCount: 0
    property int wipStagedTotalCount: 0
    property bool wipUnstagedExpanded: true
    property bool wipStagedExpanded: true

    signal openFileDiffRequested(var file)
    signal fileContextMenuRequested(string filePath)
    signal toggleFolderRequested(string fullPath)
    signal toggleUnstagedExpandedRequested()
    signal toggleStagedExpandedRequested()

    orientation: Qt.Vertical
    property real savedUnstagedHeight: -1

    function restorePreferredSplitHeight() {
        if (wipSplit.height <= 0) return;
        if (savedUnstagedHeight >= 76) {
            const maxAvail = Math.max(76, wipSplit.height - 86);
            wipUnstagedSection.SplitView.preferredHeight = Math.min(savedUnstagedHeight, maxAvail);
        } else {
            wipUnstagedSection.SplitView.preferredHeight = Math.max(76, Math.round((wipSplit.height - 10) * 0.5));
        }
    }

    onHeightChanged: {
        if (wipSplit.wipUnstagedExpanded && wipSplit.wipStagedExpanded && savedUnstagedHeight < 0 && height > 160) {
            restorePreferredSplitHeight();
        }
    }

    onResizingChanged: {
        if (!resizing && wipSplit.wipUnstagedExpanded && wipSplit.wipStagedExpanded) {
            savedUnstagedHeight = wipUnstagedSection.height;
        }
    }

    handle: Rectangle {
        implicitHeight: 10
        color: "transparent"

        Rectangle {
            anchors.centerIn: parent
            width: Math.min(96, Math.max(40, parent.width * 0.30))
            height: (SplitHandle.hovered || SplitHandle.pressed) ? 4 : 3
            radius: 2
            color: (SplitHandle.hovered || SplitHandle.pressed) ? wipSplit.theme.accentCyan : wipSplit.theme.border

            Behavior on color { ColorAnimation { duration: 100 } }
        }
    }

    WipSectionCard {
        id: wipUnstagedSection
        readonly property int untrackedInTree: (wipSplit.sessionVm && wipSplit.sessionVm.workingTree)
            ? wipSplit.sessionVm.workingTree.untrackedCount
            : 0

        SplitView.fillHeight: wipSplit.wipUnstagedExpanded && !wipSplit.wipStagedExpanded
        SplitView.minimumHeight: wipSplit.wipUnstagedExpanded ? 76 : 34
        SplitView.maximumHeight: wipSplit.wipUnstagedExpanded
            ? (wipSplit.wipStagedExpanded && wipSplit.height > 160
                ? Math.max(76, wipSplit.height - 86)
                : Infinity)
            : 34
        SplitView.preferredHeight: wipSplit.wipUnstagedExpanded ? 180 : 34

        titleText: qsTr("Unstaged / untracked changes")
        accentColor: wipSplit.theme.warning
        fileCount: wipSplit.wipUnstagedPathFiles.length
        extraBadgeText: untrackedInTree > 0 ? (untrackedInTree + " untracked") : ""
        isExpanded: wipSplit.wipUnstagedExpanded
        showActionButton: wipSplit.wipUnstagedTotalCount > 0
        actionText: "+ Stage All"
        actionBgColor: wipSplit.theme.successBg
        actionHoverColor: wipSplit.theme.success
        actionBorderColor: wipSplit.theme.accentTeal
        actionTextColor: wipSplit.theme.selectionText
        pathFiles: wipSplit.wipUnstagedPathFiles
        treeModel: wipSplit.wipUnstagedTreeItems
        treeScope: "wip-unstaged:"
        emptyText: wipSplit.wipUnstagedTotalCount === 0
            ? qsTr("No unstaged or untracked changes")
            : qsTr("No files match the selected filter")
        fileViewMode: wipSplit.fileViewMode
        selectedFile: wipSplit.selectedFile
        isWipSelected: wipSplit.isWipSelected
        isMultiSelectMode: wipSplit.isMultiSelectMode
        sessionVm: wipSplit.sessionVm

        onOpenFileDiffRequested: function (file) { wipSplit.openFileDiffRequested(file); }
        onFileContextMenuRequested: function (path) { wipSplit.fileContextMenuRequested(path); }
        onToggleFolderRequested: function (fullPath) { wipSplit.toggleFolderRequested(fullPath); }

        onToggleExpanded: {
            const wasExpanded = wipSplit.wipUnstagedExpanded;
            if (wasExpanded && wipSplit.wipStagedExpanded && wipUnstagedSection.height >= 76) {
                wipSplit.savedUnstagedHeight = wipUnstagedSection.height;
            }
            wipSplit.toggleUnstagedExpandedRequested();
            if (!wasExpanded && wipSplit.wipStagedExpanded) {
                wipSplit.restorePreferredSplitHeight();
            }
        }
        onActionClicked: {
            if (wipSplit.sessionVm && wipSplit.sessionVm.workingTree) {
                wipSplit.sessionVm.workingTree.stageAll(wipSplit.sessionVm.activeRepoPath);
            }
        }
    }

    WipSectionCard {
        SplitView.fillHeight: wipSplit.wipStagedExpanded
        SplitView.minimumHeight: wipSplit.wipStagedExpanded ? 76 : 34
        SplitView.maximumHeight: wipSplit.wipStagedExpanded ? Infinity : 34
        SplitView.preferredHeight: wipSplit.wipStagedExpanded ? 180 : 34

        titleText: qsTr("Staged changes")
        accentColor: wipSplit.theme.accentTeal
        fileCount: wipSplit.wipStagedPathFiles.length
        isExpanded: wipSplit.wipStagedExpanded
        showActionButton: wipSplit.wipStagedTotalCount > 0
        actionText: "- Unstage All"
        actionBgColor: wipSplit.theme.surfaceElevated
        actionHoverColor: wipSplit.theme.borderHighlight
        actionBorderColor: wipSplit.theme.borderHighlight
        actionTextColor: wipSplit.theme.textSecondary
        pathFiles: wipSplit.wipStagedPathFiles
        treeModel: wipSplit.wipStagedTreeItems
        treeScope: "wip-staged:"
        highlightedPaths: wipSplit.highlightedPaths
        emptyText: wipSplit.wipStagedTotalCount === 0
            ? qsTr("No staged files (use + on the files above to prepare them for the commit)")
            : qsTr("No files match the selected filter")
        fileViewMode: wipSplit.fileViewMode
        selectedFile: wipSplit.selectedFile
        isWipSelected: wipSplit.isWipSelected
        isMultiSelectMode: wipSplit.isMultiSelectMode
        sessionVm: wipSplit.sessionVm

        onOpenFileDiffRequested: function (file) { wipSplit.openFileDiffRequested(file); }
        onFileContextMenuRequested: function (path) { wipSplit.fileContextMenuRequested(path); }
        onToggleFolderRequested: function (fullPath) { wipSplit.toggleFolderRequested(fullPath); }

        onToggleExpanded: {
            const wasExpanded = wipSplit.wipStagedExpanded;
            if (wasExpanded && wipSplit.wipUnstagedExpanded && wipUnstagedSection.height >= 76) {
                wipSplit.savedUnstagedHeight = wipUnstagedSection.height;
            }
            wipSplit.toggleStagedExpandedRequested();
            if (!wasExpanded && wipSplit.wipUnstagedExpanded) {
                wipSplit.restorePreferredSplitHeight();
            }
        }
        onActionClicked: {
            if (wipSplit.sessionVm && wipSplit.sessionVm.workingTree) {
                wipSplit.sessionVm.workingTree.unstageAll(wipSplit.sessionVm.activeRepoPath);
            }
        }
    }
}
