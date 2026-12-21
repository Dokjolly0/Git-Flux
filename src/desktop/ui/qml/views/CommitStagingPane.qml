import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Rectangle {
    id: staging
    readonly property FluxTheme theme: Theme
    property Item dockHost: null
    property var sessionVm: null
    property var aiEvidenceVm: null
    property var files: []
    property var selectedFile: null
    property bool wipUnstagedExpanded: true
    property bool wipStagedExpanded: true
    signal openFileDiffRequested(var file)
    signal fileContextMenuRequested(string filePath)
    signal commitRequested(string summary, string description)

    color: theme.surface
    radius: 12
    border.color: theme.borderSubtle
    clip: true

    // At small window heights a full-width terminal can leave less room than the staging
    // lists and commit editor need. Keep both usable without creating another editor.
    FluxDockGrip {
        dockHost: staging.dockHost
        panelId: "staging"
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.top: parent.top
        anchors.topMargin: 11
        width: 26
        height: 24
        z: 1
    }

    Flickable {
        id: viewport
        objectName: "stagingViewport"
        anchors.fill: parent
        anchors.margins: 16
        contentWidth: width
        contentHeight: Math.max(height, detailsColumn.implicitHeight)
        interactive: contentHeight > height
        clip: interactive
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: FluxScrollBar {
            parent: staging
            anchors.top: viewport.top
            anchors.bottom: viewport.bottom
            anchors.right: parent.right
            anchors.rightMargin: 4
        }

        function revealEditor() {
            let current = staging.Window.activeFocusItem;
            while (current && current !== staging) {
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
            target: staging.Window.window
            enabled: viewport.interactive && staging.visible
            function onActiveFocusItemChanged() { viewport.revealEditor(); }
        }
    }

    ColumnLayout {
        id: detailsColumn
        parent: viewport.contentItem
        anchors.fill: parent
        spacing: staging.height < 550 ? 6 : 12

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6

            RowLayout {
                Layout.minimumHeight: 24
                spacing: 8
                Rectangle {
                    width: 10
                    height: 10
                    radius: 5
                    color: staging.theme.warning
                }
                Text {
                    text: qsTr("Working tree")
                    color: staging.theme.warning
                    font.bold: true
                    font.pixelSize: 15
                }
            }

            Text {
                text: qsTr("Uncommitted local changes in the working directory. Stage the files and create the commit below.")
                visible: staging.height >= 550
                wrapMode: Text.Wrap
                color: staging.theme.textMuted
                font.pixelSize: 11
                Layout.fillWidth: true
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: staging.theme.border
        }

        CommitBrowserFilters {
            id: filters
            objectName: "stagingFilters"
            Layout.fillWidth: true
            theme: staging.theme
            sessionVm: staging.sessionVm
            commitFiles: staging.files
            isWipSelected: true
        }

        CommitWipFilesSplitPane {
            Layout.fillWidth: true
            Layout.fillHeight: true
            // Both expanded sections need at least 76 px each plus the 10 px handle.
            Layout.preferredHeight: 162
            Layout.minimumHeight: 162
            theme: staging.theme
            sessionVm: staging.sessionVm
            selectedFile: staging.selectedFile
            // "Assess two commits" (task 7b.4): the files of the group the user clicked, for this repository only
            highlightedPaths: staging.aiEvidenceVm && staging.sessionVm
                && staging.aiEvidenceVm.repositoryPath === staging.sessionVm.activeRepoPath
                ? staging.aiEvidenceVm.highlightedFiles : []
            isWipSelected: true
            fileViewMode: filters.fileViewMode
            wipUnstagedPathFiles: filters.wipUnstagedPathFiles
            wipStagedPathFiles: filters.wipStagedPathFiles
            wipUnstagedTreeItems: filters.wipUnstagedTreeItems
            wipStagedTreeItems: filters.wipStagedTreeItems
            wipUnstagedTotalCount: filters.wipUnstagedTotalCount
            wipStagedTotalCount: filters.wipStagedTotalCount
            wipUnstagedExpanded: staging.wipUnstagedExpanded
            wipStagedExpanded: staging.wipStagedExpanded
            onOpenFileDiffRequested: function (file) { staging.openFileDiffRequested(file); }
            onFileContextMenuRequested: function (path) { staging.fileContextMenuRequested(path); }
            onToggleFolderRequested: function (fullPath) { filters.toggleFolder(fullPath); }
            onToggleUnstagedExpandedRequested: staging.wipUnstagedExpanded = !staging.wipUnstagedExpanded
            onToggleStagedExpandedRequested: staging.wipStagedExpanded = !staging.wipStagedExpanded
        }

        WipCommitBox {
            id: commitBox
            Layout.fillWidth: true
            Layout.preferredHeight: implicitHeight
            sessionVm: staging.sessionVm
            aiEvidenceVm: staging.aiEvidenceVm
            totalFilesCount: filters.totalFilesCount
            onCommitRequested: function (summary, description) {
                staging.commitRequested(summary, description);
            }
        }
    }
}
