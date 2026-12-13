import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

// History Cleanup modal backed by HistoryRewriteViewModel (git-filter-repo official plugin).
// Wizard: Analyze (read-only) -> Plan (typed operations) -> Review (preflight checks, typed confirmation)
// -> Done (summary, lease-protected force push). Backups of past rewrites can be restored from any page.
Dialog {
    id: root

    readonly property FluxTheme theme: Theme
    readonly property string monoFont: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"

    property var historyRewriteVm: null
    property bool copiedFeedback: false

    readonly property bool busy: Boolean(root.historyRewriteVm && root.historyRewriteVm.isBusy)
    readonly property bool hasAnalysis: Boolean(root.historyRewriteVm && root.historyRewriteVm.hasAnalysis)
    readonly property string errorText: root.historyRewriteVm ? root.historyRewriteVm.errorMessage : ""
    readonly property string page: root.historyRewriteVm ? root.historyRewriteVm.page : "analysis"
    readonly property bool hasPlan: Boolean(root.historyRewriteVm && root.historyRewriteVm.hasPlan)
    readonly property var rewriteSummary: root.historyRewriteVm ? root.historyRewriteVm.rewriteSummary : ({})
    readonly property var pageIndex: ({ "analysis": 0, "plan": 1, "review": 2, "done": 3, "backups": 4 })

    signal openPluginSettingsRequested()
    // The history of the repository changed (rewrite or restore): the session must reload it.
    signal repositoryRewritten()

    function openForRepository(repoPath, repoName) {
        root.copiedFeedback = false;
        if (root.historyRewriteVm) {
            root.historyRewriteVm.prepareRepository(repoPath, repoName);
        }
        root.open();
    }

    function formatDuration(ms) {
        const totalSeconds = Math.max(0, Math.floor((ms || 0) / 1000));
        const minutes = Math.floor(totalSeconds / 60);
        const seconds = totalSeconds % 60;
        return (minutes < 10 ? "0" + minutes : String(minutes)) + ":" + (seconds < 10 ? "0" + seconds : String(seconds));
    }

    title: qsTr("History Cleanup")
    modal: true
    width: Math.min(980, parent ? parent.width - 40 : 980)
    height: Math.min(680, parent ? parent.height - 40 : 680)
    padding: 0
    anchors.centerIn: Overlay.overlay
    closePolicy: root.busy ? Popup.NoAutoClose : (Popup.CloseOnEscape | Popup.CloseOnPressOutside)

    onClosed: {
        if (root.historyRewriteVm && (root.historyRewriteVm.busyTask === "analyze"
                                      || root.historyRewriteVm.busyTask === "preflight")) {
            root.historyRewriteVm.cancel();
        }
    }

    Connections {
        target: root.historyRewriteVm
        function onRepositoryRewritten() { root.repositoryRewritten(); }
    }

    Timer {
        id: copiedResetTimer
        interval: 1800
        repeat: false
        onTriggered: root.copiedFeedback = false
    }

    background: FluxModalBackground {}

    header: FluxModalHeader {
        iconName: "history"
        titleText: root.historyRewriteVm && root.historyRewriteVm.repositoryName.length > 0
            ? qsTr("History Cleanup — %1").arg(root.historyRewriteVm.repositoryName)
            : qsTr("History Cleanup")
        onCloseRequested: if (!root.busy) root.close()
    }

    contentItem: Item {
        implicitWidth: 980
        implicitHeight: 560

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 18
            spacing: 10

            // Steps
            RowLayout {
                objectName: "historyRewriteSteps"
                Layout.fillWidth: true
                spacing: 6

                Repeater {
                    model: [
                        { page: "analysis", label: qsTr("1. Analyze") },
                        { page: "plan", label: qsTr("2. Plan") },
                        { page: "review", label: qsTr("3. Review") },
                        { page: "done", label: qsTr("4. Done") }
                    ]

                    delegate: Rectangle {
                        id: stepChip
                        required property var modelData
                        readonly property bool current: root.page === modelData.page
                        implicitHeight: 26
                        implicitWidth: stepLabel.implicitWidth + 22
                        radius: 13
                        color: current ? root.theme.infoBg : "transparent"
                        border.color: current ? root.theme.accentCyan : root.theme.borderSubtle
                        border.width: 1
                        opacity: stepMouse.enabled || current ? 1.0 : 0.55

                        Text {
                            id: stepLabel
                            anchors.centerIn: parent
                            text: stepChip.modelData.label
                            color: stepChip.current ? root.theme.accentCyan : root.theme.textSecondary
                            font.pixelSize: 11
                            font.bold: stepChip.current
                        }

                        MouseArea {
                            id: stepMouse
                            anchors.fill: parent
                            enabled: !root.busy && !stepChip.current
                                     && (stepChip.modelData.page !== "review" || root.hasPlan)
                                     && (stepChip.modelData.page !== "done" || root.page === "done")
                            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: if (root.historyRewriteVm) root.historyRewriteVm.setPage(stepChip.modelData.page)
                        }
                    }
                }

                Item { Layout.fillWidth: true }

                FluxActionButton {
                    objectName: "historyRewriteBackupsButton"
                    iconName: "file-archive"
                    text: qsTr("Backups")
                    Layout.preferredHeight: 26
                    fontPixelSize: 11
                    enabled: !root.busy && root.page !== "backups"
                    onClicked: if (root.historyRewriteVm) root.historyRewriteVm.setPage("backups")
                }
            }

            // Error banner
            Rectangle {
                objectName: "historyRewriteErrorBanner"
                Layout.fillWidth: true
                visible: root.errorText.length > 0 && !root.busy
                implicitHeight: errorRow.implicitHeight + 16
                radius: root.theme.radiusMd
                color: root.theme.dangerBg
                border.color: root.theme.danger
                border.width: 1

                RowLayout {
                    id: errorRow
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 8

                    FluxIcon {
                        theme: root.theme
                        name: "warning"
                        size: 14
                        color: root.theme.dangerText
                    }

                    Text {
                        Layout.fillWidth: true
                        text: root.errorText
                        textFormat: Text.PlainText
                        wrapMode: Text.WordWrap
                        color: root.theme.dangerText
                        font.pixelSize: 12
                    }

                    FluxActionButton {
                        visible: Boolean(root.historyRewriteVm && root.historyRewriteVm.missingBinaryError)
                        iconName: "settings"
                        text: qsTr("Open Plugin Settings...")
                        Layout.preferredHeight: 28
                        fontPixelSize: 11
                        onClicked: {
                            root.close();
                            root.openPluginSettingsRequested();
                        }
                    }

                    FluxIconButton {
                        iconName: "close"
                        onClicked: if (root.historyRewriteVm) root.historyRewriteVm.clearError()
                    }
                }
            }

            // Busy state: spinner, live elapsed time and the tool's progress
            ColumnLayout {
                id: busyState
                objectName: "historyRewriteBusyState"
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: root.busy
                spacing: 10

                Item { Layout.fillHeight: true }

                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 10

                    FluxIcon {
                        theme: root.theme
                        name: "loading"
                        size: 20
                        color: root.theme.accentCyan

                        RotationAnimation on rotation {
                            from: 0
                            to: 360
                            duration: 950
                            loops: Animation.Infinite
                            running: busyState.visible
                        }
                    }

                    Text {
                        text: {
                            const task = root.historyRewriteVm ? root.historyRewriteVm.busyTask : "";
                            if (task === "analyze") return qsTr("Analyzing history with git-filter-repo...");
                            if (task === "preflight") return qsTr("Checking the repository...");
                            if (task === "rewrite") return qsTr("Rewriting history with git-filter-repo...");
                            if (task === "push") return qsTr("Force-pushing...");
                            if (task === "restore") return qsTr("Restoring from the backup...");
                            return qsTr("Working...");
                        }
                        color: root.theme.textPrimary
                        font.pixelSize: 13
                        font.bold: true
                    }
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: root.historyRewriteVm ? qsTr("Elapsed: %1").arg(root.formatDuration(root.historyRewriteVm.liveElapsedMs)) : ""
                    color: root.theme.accentCyan
                    font.pixelSize: 12
                    font.family: root.monoFont
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.maximumWidth: 700
                    visible: text.length > 0
                    text: root.historyRewriteVm ? root.historyRewriteVm.progressMessage : ""
                    textFormat: Text.PlainText
                    color: root.theme.textMuted
                    font.pixelSize: 11
                    font.family: root.monoFont
                    elide: Text.ElideMiddle
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.maximumWidth: 640
                    visible: Boolean(root.historyRewriteVm && root.historyRewriteVm.busyTask === "rewrite")
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: qsTr("The repository is locked until the rewrite ends. Cancelling restores it from the backup.")
                    color: root.theme.textMuted
                    font.pixelSize: 11
                }

                FluxActionButton {
                    objectName: "historyRewriteCancelButton"
                    Layout.alignment: Qt.AlignHCenter
                    visible: Boolean(root.historyRewriteVm && root.historyRewriteVm.busyTask !== "restore")
                    text: qsTr("Cancel")
                    Layout.preferredHeight: 32
                    fontPixelSize: 11
                    onClicked: if (root.historyRewriteVm) root.historyRewriteVm.cancel()
                }

                Item { Layout.fillHeight: true }
            }

            StackLayout {
                objectName: "historyRewritePages"
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: !root.busy
                currentIndex: root.pageIndex[root.page] !== undefined ? root.pageIndex[root.page] : 0

            // Page 1: analysis
            Item {
            // Idle: nothing analyzed yet
            ColumnLayout {
                objectName: "historyRewriteIdleState"
                anchors.fill: parent
                visible: !root.hasAnalysis
                spacing: 12

                Item { Layout.fillHeight: true }

                FluxIcon {
                    Layout.alignment: Qt.AlignHCenter
                    theme: root.theme
                    name: "history"
                    size: 32
                    color: root.theme.accentCyan
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Find what weighs on the history")
                    color: root.theme.textPrimary
                    font.pixelSize: 15
                    font.bold: true
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.maximumWidth: 600
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    color: root.theme.textMuted
                    font.pixelSize: 12
                    text: qsTr("The analysis reads the whole history and lists the largest files, directories and extensions, including files deleted long ago that still take space. It changes nothing.")
                }

                FluxActionButton {
                    objectName: "historyRewriteAnalyzeButton"
                    Layout.alignment: Qt.AlignHCenter
                    iconName: "search"
                    text: qsTr("Analyze History")
                    Layout.preferredHeight: 36
                    horizontalPadding: 18
                    fontPixelSize: 12
                    baseColor: root.theme.infoBg
                    hoverColor: root.theme.cardHover
                    baseBorderColor: root.theme.info
                    hoverBorderColor: root.theme.accentCyan
                    textColor: root.theme.accentCyan
                    onClicked: if (root.historyRewriteVm) root.historyRewriteVm.analyze()
                }

                Item { Layout.fillHeight: true }
            }

            // Analysis results
            ColumnLayout {
                objectName: "historyRewriteAnalysisState"
                anchors.fill: parent
                visible: root.hasAnalysis
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    Repeater {
                        model: root.historyRewriteVm && root.hasAnalysis ? [
                            { label: qsTr("Commits"), value: String(root.historyRewriteVm.analysisSummary.commitCount) },
                            { label: qsTr("Files"), value: String(root.historyRewriteVm.analysisSummary.fileCount) },
                            { label: qsTr("Packed size"), value: root.historyRewriteVm.analysisSummary.packedText },
                            { label: qsTr("Deleted, still stored"),
                              value: qsTr("%1 · %2").arg(root.historyRewriteVm.analysisSummary.deletedCount)
                                         .arg(root.historyRewriteVm.analysisSummary.deletedPackedText) }
                        ] : []

                        delegate: Rectangle {
                            required property var modelData
                            Layout.fillWidth: true
                            implicitHeight: 58
                            radius: root.theme.radiusMd
                            color: root.theme.card
                            border.color: root.theme.borderSubtle
                            border.width: 1

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 2

                                Text {
                                    text: modelData.label
                                    color: root.theme.textMuted
                                    font.pixelSize: 11
                                }

                                Text {
                                    text: modelData.value
                                    color: root.theme.textPrimary
                                    font.pixelSize: 16
                                    font.bold: true
                                    font.family: root.monoFont
                                }
                            }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    FluxSegmentedControl {
                        objectName: "historyRewriteAnalysisView"
                        options: [
                            { value: "paths", label: qsTr("Paths") },
                            { value: "deleted", label: qsTr("Deleted") },
                            { value: "directories", label: qsTr("Directories") },
                            { value: "extensions", label: qsTr("Extensions") },
                            { value: "blobs", label: qsTr("Blobs") }
                        ]
                        currentValue: root.historyRewriteVm ? root.historyRewriteVm.analysisView : "paths"
                        onActivated: function (value) {
                            if (root.historyRewriteVm) root.historyRewriteVm.setAnalysisView(value);
                        }
                    }

                    FluxTextField {
                        Layout.fillWidth: true
                        placeholderText: qsTr("Filter by name...")
                        text: root.historyRewriteVm ? root.historyRewriteVm.analysisFilter : ""
                        onTextEdited: if (root.historyRewriteVm) root.historyRewriteVm.setAnalysisFilter(text)
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: root.theme.radiusMd
                    color: root.theme.card
                    border.color: root.theme.borderSubtle
                    border.width: 1
                    clip: true

                    ListView {
                        id: analysisList
                        objectName: "historyRewriteAnalysisList"
                        anchors.fill: parent
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        model: root.historyRewriteVm ? root.historyRewriteVm.analysisRows : []
                        ScrollBar.vertical: FluxScrollBar {}

                        delegate: Rectangle {
                            id: analysisRow
                            required property int index
                            required property var modelData

                            width: analysisList.width
                            implicitHeight: 34
                            color: (index % 2 === 1) ? root.theme.surface : "transparent"

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 10

                                Text {
                                    Layout.fillWidth: true
                                    text: analysisRow.modelData.name
                                    textFormat: Text.PlainText
                                    color: root.theme.textPrimary
                                    font.pixelSize: 12
                                    font.family: root.monoFont
                                    elide: Text.ElideMiddle
                                }

                                Rectangle {
                                    visible: analysisRow.modelData.deletedOn.length > 0
                                    radius: 4
                                    implicitHeight: 18
                                    implicitWidth: deletedLbl.implicitWidth + 10
                                    color: root.theme.warningBg
                                    border.color: root.theme.warning
                                    border.width: 1

                                    Text {
                                        id: deletedLbl
                                        anchors.centerIn: parent
                                        text: qsTr("deleted %1").arg(analysisRow.modelData.deletedOn)
                                        color: root.theme.warningText
                                        font.pixelSize: 10
                                    }
                                }

                                Text {
                                    Layout.preferredWidth: 90
                                    horizontalAlignment: Text.AlignRight
                                    text: analysisRow.modelData.packedText
                                    color: root.theme.accentCyan
                                    font.pixelSize: 12
                                    font.family: root.monoFont
                                }

                                Text {
                                    Layout.preferredWidth: 90
                                    horizontalAlignment: Text.AlignRight
                                    text: analysisRow.modelData.unpackedText
                                    color: root.theme.textMuted
                                    font.pixelSize: 11
                                    font.family: root.monoFont
                                }

                                FluxIconButton {
                                    objectName: "historyRewriteAddRowButton"
                                    iconName: "delete"
                                    tooltipText: qsTr("Remove from history (adds it to the plan)")
                                    onClicked: if (root.historyRewriteVm) root.historyRewriteVm.addAnalysisRowToPlan(analysisRow.index)
                                }
                            }
                        }
                    }

                    Text {
                        anchors.centerIn: parent
                        visible: analysisList.count === 0
                        text: qsTr("Nothing to show.")
                        color: root.theme.textMuted
                        font.pixelSize: 12
                    }
                }

                Text {
                    Layout.fillWidth: true
                    visible: Boolean(root.historyRewriteVm && root.hasAnalysis && root.historyRewriteVm.analysisSummary.truncated)
                    text: qsTr("Only the largest entries of each list are shown.")
                    color: root.theme.textMuted
                    font.pixelSize: 11
                }
            }
            }

            // Page 2: plan
            RowLayout {
                objectName: "historyRewritePlanPage"
                spacing: 14

                ColumnLayout {
                    Layout.preferredWidth: 430
                    Layout.fillHeight: true
                    spacing: 8

                    Text {
                        text: qsTr("Add an operation")
                        color: root.theme.textPrimary
                        font.pixelSize: 13
                        font.bold: true
                    }

                    ComboBox {
                        id: operationKind
                        objectName: "historyRewriteOperationKind"
                        readonly property string value: currentValue || "remove"
                        Layout.fillWidth: true
                        textRole: "label"
                        valueRole: "value"
                        model: [
                            { value: "remove", label: qsTr("Remove files or folders") },
                            { value: "keep", label: qsTr("Keep only some files or folders") },
                            { value: "strip", label: qsTr("Remove big files") },
                            { value: "replace", label: qsTr("Replace text in files") },
                            { value: "messages", label: qsTr("Replace text in commit messages") },
                            { value: "identities", label: qsTr("Fix an author name or email") },
                            { value: "rename", label: qsTr("Move a file or folder") },
                            { value: "extract", label: qsTr("Keep only one folder, as the new root") },
                            { value: "nest", label: qsTr("Move everything into a folder") },
                            { value: "tags", label: qsTr("Rename tags") }
                        ]
                    }

                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        color: root.theme.textMuted
                        font.pixelSize: 11
                        text: {
                            switch (operationKind.value) {
                            case "remove": return qsTr("Removes these files or folders from every commit. One path per line, relative to the repository root.");
                            case "keep": return qsTr("Keeps only these files or folders and removes everything else from every commit.");
                            case "strip": return qsTr("Removes every file version bigger than this size from the whole history.");
                            case "replace": return qsTr("Replaces each text (one per line, e.g. a leaked password) in every version of every file.");
                            case "messages": return qsTr("Replaces each text (one per line) in every commit and tag message.");
                            case "identities": return qsTr("Commits by this email (and name, if given) get the new name and/or email, as with a .mailmap file.");
                            case "extract": return qsTr("Keeps only the history of this folder and moves its content to the root of the repository.");
                            case "nest": return qsTr("Moves every file of every commit into this folder, e.g. before merging the repository into another one.");
                            case "tags": return qsTr("Renames every tag starting with the old prefix so that it starts with the new one (either may be empty).");
                            default: return qsTr("Moves a file or folder in every commit. Folders end with '/'; leave the new path empty to move a folder's content to the root.");
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 150
                        visible: operationKind.value === "remove" || operationKind.value === "keep"
                                 || operationKind.value === "replace" || operationKind.value === "messages"
                        radius: root.theme.radiusMd
                        color: root.theme.surface
                        border.color: root.theme.borderSubtle
                        border.width: 1

                        ScrollView {
                            anchors.fill: parent
                            anchors.margins: 4
                            TextArea {
                                id: operationLines
                                objectName: "historyRewriteOperationLines"
                                textFormat: TextEdit.PlainText
                                wrapMode: TextEdit.NoWrap
                                selectByMouse: true
                                color: root.theme.textPrimary
                                font.family: root.monoFont
                                font.pixelSize: 12
                                placeholderText: (operationKind.value === "replace" || operationKind.value === "messages")
                                    ? qsTr("text to remove") : qsTr("path/to/file\nfolder/")
                                placeholderTextColor: root.theme.textMuted
                            }
                        }
                    }

                    FluxCheckBox {
                        id: globCheck
                        visible: operationKind.value === "remove" || operationKind.value === "keep"
                        text: qsTr("Lines are patterns (* and ? wildcards)")
                    }

                    FluxTextField {
                        id: replacementField
                        objectName: "historyRewriteReplacementField"
                        Layout.fillWidth: true
                        visible: operationKind.value === "replace" || operationKind.value === "messages"
                        placeholderText: qsTr("Replacement (default: ***REMOVED***)")
                    }

                    FluxTextField {
                        id: dirField
                        objectName: "historyRewriteDirectoryField"
                        Layout.fillWidth: true
                        visible: operationKind.value === "extract" || operationKind.value === "nest"
                        placeholderText: qsTr("Folder, e.g. libs/core")
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        visible: operationKind.value === "identities"
                        columns: 2
                        columnSpacing: 8
                        rowSpacing: 6

                        FluxTextField {
                            id: oldEmailField
                            objectName: "historyRewriteOldEmailField"
                            Layout.fillWidth: true
                            placeholderText: qsTr("Current email (required)")
                        }
                        FluxTextField {
                            id: oldNameField
                            Layout.fillWidth: true
                            placeholderText: qsTr("Current name (optional)")
                        }
                        FluxTextField {
                            id: newEmailField
                            Layout.fillWidth: true
                            placeholderText: qsTr("New email")
                        }
                        FluxTextField {
                            id: newNameField
                            Layout.fillWidth: true
                            placeholderText: qsTr("New name")
                        }
                    }

                    FluxTextField {
                        id: sizeField
                        objectName: "historyRewriteSizeField"
                        Layout.fillWidth: true
                        visible: operationKind.value === "strip"
                        placeholderText: qsTr("Size, e.g. 10M")
                    }

                    FluxTextField {
                        id: renameFromField
                        Layout.fillWidth: true
                        visible: operationKind.value === "rename" || operationKind.value === "tags"
                        placeholderText: operationKind.value === "tags" ? qsTr("Old prefix, e.g. v")
                                                                        : qsTr("Current path, e.g. old/folder/")
                    }

                    FluxTextField {
                        id: renameToField
                        Layout.fillWidth: true
                        visible: operationKind.value === "rename" || operationKind.value === "tags"
                        placeholderText: operationKind.value === "tags" ? qsTr("New prefix, e.g. release-")
                                                                        : qsTr("New path, e.g. new/folder/")
                    }

                    FluxActionButton {
                        objectName: "historyRewriteAddOperationButton"
                        iconName: "add"
                        text: qsTr("Add to Plan")
                        Layout.preferredHeight: 32
                        fontPixelSize: 12
                        onClicked: {
                            const vm = root.historyRewriteVm;
                            if (!vm) return;
                            let ok = false;
                            switch (operationKind.value) {
                            case "remove": ok = vm.addPathsOperation(false, operationLines.text, globCheck.checked); break;
                            case "keep": ok = vm.addPathsOperation(true, operationLines.text, globCheck.checked); break;
                            case "strip": ok = vm.setStripBlobsBiggerThan(sizeField.text); break;
                            case "replace": ok = vm.addReplaceText(operationLines.text, replacementField.text); break;
                            case "messages": ok = vm.addMessageReplacement(operationLines.text, replacementField.text); break;
                            case "identities":
                                ok = vm.addIdentityMapping(oldNameField.text, oldEmailField.text, newNameField.text, newEmailField.text);
                                break;
                            case "extract": ok = vm.setExtractSubdirectory(dirField.text); break;
                            case "nest": ok = vm.setMoveToSubdirectory(dirField.text); break;
                            case "tags": ok = vm.setTagRename(renameFromField.text, renameToField.text); break;
                            default: ok = vm.addRenamePath(renameFromField.text, renameToField.text); break;
                            }
                            if (ok) {
                                operationLines.text = "";
                                sizeField.text = "";
                                renameFromField.text = "";
                                renameToField.text = "";
                                dirField.text = "";
                                oldEmailField.text = "";
                                oldNameField.text = "";
                                newEmailField.text = "";
                                newNameField.text = "";
                            }
                        }
                    }

                    Text {
                        objectName: "historyRewritePlanError"
                        Layout.fillWidth: true
                        visible: text.length > 0
                        text: root.historyRewriteVm ? root.historyRewriteVm.planError : ""
                        textFormat: Text.PlainText
                        wrapMode: Text.WordWrap
                        color: root.theme.dangerText
                        font.pixelSize: 11
                    }

                    Item { Layout.fillHeight: true }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("Rewrite plan")
                            color: root.theme.textPrimary
                            font.pixelSize: 13
                            font.bold: true
                        }
                        FluxActionButton {
                            text: qsTr("Clear")
                            Layout.preferredHeight: 26
                            fontPixelSize: 11
                            enabled: root.hasPlan
                            onClicked: if (root.historyRewriteVm) root.historyRewriteVm.clearPlan()
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: root.theme.radiusMd
                        color: root.theme.card
                        border.color: root.theme.borderSubtle
                        border.width: 1
                        clip: true

                        ListView {
                            id: planList
                            objectName: "historyRewritePlanList"
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 8
                            clip: true
                            model: root.historyRewriteVm ? root.historyRewriteVm.planOperations : []
                            ScrollBar.vertical: FluxScrollBar {}

                            delegate: Rectangle {
                                id: planItem
                                required property var modelData
                                width: planList.width
                                implicitHeight: planItemCol.implicitHeight + 16
                                radius: root.theme.radiusMd
                                color: root.theme.surface
                                border.color: root.theme.borderSubtle
                                border.width: 1

                                ColumnLayout {
                                    id: planItemCol
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    anchors.margins: 8
                                    spacing: 4

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            Layout.fillWidth: true
                                            text: planItem.modelData.title
                                            color: root.theme.textPrimary
                                            font.pixelSize: 12
                                            font.bold: true
                                        }
                                        FluxIconButton {
                                            iconName: "close"
                                            tooltipText: qsTr("Remove this operation")
                                            onClicked: if (root.historyRewriteVm) root.historyRewriteVm.removePlanOperation(planItem.modelData.index)
                                        }
                                    }

                                    Repeater {
                                        model: planItem.modelData.details.slice(0, 8)
                                        delegate: Text {
                                            required property var modelData
                                            Layout.fillWidth: true
                                            text: modelData
                                            textFormat: Text.PlainText
                                            color: root.theme.textSecondary
                                            font.pixelSize: 11
                                            font.family: root.monoFont
                                            elide: Text.ElideMiddle
                                        }
                                    }

                                    Text {
                                        visible: planItem.modelData.count > 8
                                        text: qsTr("and %1 more").arg(planItem.modelData.count - 8)
                                        color: root.theme.textMuted
                                        font.pixelSize: 11
                                    }
                                }
                            }
                        }

                        Text {
                            anchors.centerIn: parent
                            width: parent.width - 40
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.WordWrap
                            visible: planList.count === 0
                            text: qsTr("The plan is empty. Add operations on the left, or use the trash button next to an entry of the analysis.")
                            color: root.theme.textMuted
                            font.pixelSize: 12
                        }
                    }
                }
            }

            // Page 3: review
            Flickable {
                objectName: "historyRewriteReviewPage"
                clip: true
                contentHeight: reviewCol.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: FluxScrollBar {}

                ColumnLayout {
                    id: reviewCol
                    width: parent.width - 12
                    spacing: 10

                    Text {
                        text: qsTr("This rewrites every commit of the repository")
                        color: root.theme.textPrimary
                        font.pixelSize: 14
                        font.bold: true
                    }

                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        color: root.theme.textSecondary
                        font.pixelSize: 12
                        text: qsTr("All commit ids change. A verified backup of the whole repository is created first and restored automatically if anything fails. Afterwards the branches must be force-pushed and every collaborator must clone the repository again: merging old clones brings the removed content back.")
                    }

                    Repeater {
                        model: root.historyRewriteVm ? root.historyRewriteVm.planOperations : []
                        delegate: Text {
                            required property var modelData
                            Layout.fillWidth: true
                            text: "• " + modelData.title + (modelData.count > 0 ? " (" + modelData.count + ")" : "")
                            color: root.theme.textPrimary
                            font.pixelSize: 12
                        }
                    }

                    Repeater {
                        model: root.historyRewriteVm ? root.historyRewriteVm.preflightBlockers : []
                        delegate: Rectangle {
                            required property var modelData
                            objectName: "historyRewriteBlocker"
                            Layout.fillWidth: true
                            implicitHeight: blockerText.implicitHeight + 14
                            radius: root.theme.radiusMd
                            color: root.theme.dangerBg
                            border.color: root.theme.danger
                            border.width: 1
                            Text {
                                id: blockerText
                                anchors.fill: parent
                                anchors.margins: 7
                                wrapMode: Text.WordWrap
                                textFormat: Text.PlainText
                                text: modelData.message + (modelData.detail.length > 0 ? " (" + modelData.detail + ")" : "")
                                color: root.theme.dangerText
                                font.pixelSize: 12
                            }
                        }
                    }

                    Repeater {
                        model: root.historyRewriteVm ? root.historyRewriteVm.preflightWarnings : []
                        delegate: Rectangle {
                            required property var modelData
                            Layout.fillWidth: true
                            implicitHeight: warningText.implicitHeight + 14
                            radius: root.theme.radiusMd
                            color: root.theme.warningBg
                            border.color: root.theme.warning
                            border.width: 1
                            Text {
                                id: warningText
                                anchors.fill: parent
                                anchors.margins: 7
                                wrapMode: Text.WordWrap
                                textFormat: Text.PlainText
                                text: modelData.message + (modelData.detail.length > 0 ? " (" + modelData.detail + ")" : "")
                                color: root.theme.warningText
                                font.pixelSize: 12
                            }
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WrapAnywhere
                        color: root.theme.textMuted
                        font.pixelSize: 11
                        text: root.historyRewriteVm ? qsTr("Backup folder: %1").arg(root.historyRewriteVm.backupRootPath) : ""
                    }

                    Text {
                        Layout.topMargin: 6
                        visible: Boolean(root.historyRewriteVm && root.historyRewriteVm.canRewrite)
                        text: root.historyRewriteVm ? qsTr("Type %1 to confirm").arg(root.historyRewriteVm.repositoryName) : ""
                        textFormat: Text.PlainText
                        color: root.theme.textPrimary
                        font.pixelSize: 12
                        font.bold: true
                    }

                    FluxTextField {
                        id: confirmField
                        objectName: "historyRewriteConfirmField"
                        Layout.preferredWidth: 360
                        visible: Boolean(root.historyRewriteVm && root.historyRewriteVm.canRewrite)
                        placeholderText: root.historyRewriteVm ? root.historyRewriteVm.repositoryName : ""
                    }
                }
            }

            // Page 4: done
            Flickable {
                objectName: "historyRewriteDonePage"
                clip: true
                contentHeight: doneCol.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: FluxScrollBar {}

                ColumnLayout {
                    id: doneCol
                    width: parent.width - 12
                    spacing: 10

                    Text {
                        text: root.rewriteSummary.restored ? qsTr("Repository restored from the backup")
                                                             : qsTr("History rewritten")
                        color: root.theme.success
                        font.pixelSize: 15
                        font.bold: true
                    }

                    Text {
                        Layout.fillWidth: true
                        visible: root.rewriteSummary.commitsSeen !== undefined
                        wrapMode: Text.WordWrap
                        color: root.theme.textSecondary
                        font.pixelSize: 12
                        text: qsTr("%1 commits rewritten, %2 emptied commits removed, %3 references changed.")
                                  .arg(root.rewriteSummary.commitsRewritten || 0)
                                  .arg(root.rewriteSummary.commitsRemoved || 0)
                                  .arg(root.rewriteSummary.changedRefs || 0)
                    }

                    Text {
                        Layout.fillWidth: true
                        visible: Boolean(root.rewriteSummary.backupPath)
                        wrapMode: Text.WrapAnywhere
                        color: root.theme.textMuted
                        font.pixelSize: 11
                        text: qsTr("Backup (%1): %2").arg(root.rewriteSummary.backupSizeText || "").arg(root.rewriteSummary.backupPath || "")
                    }

                    Rectangle {
                        objectName: "historyRewriteRotateReminder"
                        Layout.fillWidth: true
                        visible: Boolean(root.rewriteSummary.hasSecrets)
                        implicitHeight: rotateText.implicitHeight + 14
                        radius: root.theme.radiusMd
                        color: root.theme.warningBg
                        border.color: root.theme.warning
                        border.width: 1
                        Text {
                            id: rotateText
                            anchors.fill: parent
                            anchors.margins: 7
                            wrapMode: Text.WordWrap
                            color: root.theme.warningText
                            font.pixelSize: 12
                            text: qsTr("Removing a secret from history does not make it safe again: anyone who cloned or forked the repository still has it. Revoke and rotate the leaked credentials.")
                        }
                    }

                    // Force push
                    ColumnLayout {
                        Layout.fillWidth: true
                        visible: Boolean(root.historyRewriteVm && root.historyRewriteVm.pushRemotes.length > 0)
                        spacing: 6

                        Text {
                            Layout.topMargin: 6
                            text: qsTr("Publish the rewritten branches")
                            color: root.theme.textPrimary
                            font.pixelSize: 13
                            font.bold: true
                        }

                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            color: root.theme.textMuted
                            font.pixelSize: 11
                            text: qsTr("Each branch is pushed only if the remote still has the commit it had before the rewrite (force with lease): new work pushed by others is never overwritten.")
                        }

                        RowLayout {
                            spacing: 8
                            Text {
                                text: qsTr("Remote")
                                color: root.theme.textSecondary
                                font.pixelSize: 12
                            }
                            ComboBox {
                                id: remoteCombo
                                objectName: "historyRewriteRemoteCombo"
                                Layout.preferredWidth: 200
                                model: root.historyRewriteVm ? root.historyRewriteVm.pushRemotes : []
                                currentIndex: root.historyRewriteVm ? Math.max(0, model.indexOf(root.historyRewriteVm.defaultPushRemote)) : 0
                            }
                        }

                        Repeater {
                            id: branchRepeater
                            model: root.historyRewriteVm ? root.historyRewriteVm.pushBranches : []
                            delegate: FluxCheckBox {
                                required property var modelData
                                readonly property string remoteValue: modelData.remoteValues[remoteCombo.currentText] || ""
                                objectName: "historyRewritePushBranch_" + modelData.name
                                checked: modelData.changed && remoteValue.length > 0
                                text: remoteValue.length > 0
                                    ? qsTr("%1 (replaces %2 on the remote)").arg(modelData.name).arg(remoteValue)
                                    : qsTr("%1 (new on the remote)").arg(modelData.name)
                            }
                        }

                        FluxActionButton {
                            objectName: "historyRewriteForcePushButton"
                            iconName: "push"
                            text: qsTr("Force Push with Lease")
                            Layout.preferredHeight: 32
                            fontPixelSize: 12
                            variant: "danger"
                            onClicked: {
                                const branches = [];
                                for (let i = 0; i < branchRepeater.count; ++i) {
                                    const item = branchRepeater.itemAt(i);
                                    if (item && item.checked) branches.push(item.modelData.name);
                                }
                                if (root.historyRewriteVm) root.historyRewriteVm.forcePush(remoteCombo.currentText, branches);
                            }
                        }

                        Repeater {
                            model: root.historyRewriteVm ? root.historyRewriteVm.pushResults : []
                            delegate: RowLayout {
                                id: pushResultRow
                                required property var modelData
                                Layout.fillWidth: true
                                spacing: 6

                                FluxIcon {
                                    theme: root.theme
                                    name: pushResultRow.modelData.pushed ? "success" : "error"
                                    size: 13
                                    color: pushResultRow.modelData.pushed ? root.theme.success : root.theme.dangerText
                                }

                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    wrapMode: Text.WordWrap
                                    text: pushResultRow.modelData.branch + "  " + pushResultRow.modelData.summary
                                    color: pushResultRow.modelData.pushed ? root.theme.success : root.theme.dangerText
                                    font.pixelSize: 12
                                    font.family: root.monoFont
                                }
                            }
                        }
                    }
                }
            }

            // Page 5: backups
            ColumnLayout {
                objectName: "historyRewriteBackupsPage"
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: root.theme.textSecondary
                    font.pixelSize: 12
                    text: qsTr("A backup is taken before every rewrite. Restoring one puts back every branch, tag and remote as they were, and discards any later commit.")
                }

                RowLayout {
                    spacing: 8
                    Text {
                        text: root.historyRewriteVm ? qsTr("Type %1 to restore").arg(root.historyRewriteVm.repositoryName) : ""
                        textFormat: Text.PlainText
                        color: root.theme.textSecondary
                        font.pixelSize: 12
                    }
                    FluxTextField {
                        id: restoreConfirmField
                        objectName: "historyRewriteRestoreConfirmField"
                        Layout.preferredWidth: 280
                        placeholderText: root.historyRewriteVm ? root.historyRewriteVm.repositoryName : ""
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: root.theme.radiusMd
                    color: root.theme.card
                    border.color: root.theme.borderSubtle
                    border.width: 1
                    clip: true

                    ListView {
                        id: backupList
                        objectName: "historyRewriteBackupList"
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 6
                        clip: true
                        model: root.historyRewriteVm ? root.historyRewriteVm.backups : []
                        ScrollBar.vertical: FluxScrollBar {}

                        delegate: Rectangle {
                            id: backupItem
                            required property var modelData
                            width: backupList.width
                            implicitHeight: backupCol.implicitHeight + 14
                            radius: root.theme.radiusMd
                            color: root.theme.surface
                            border.color: root.theme.borderSubtle
                            border.width: 1

                            RowLayout {
                                anchors.fill: parent
                                anchors.margins: 7
                                spacing: 8

                                ColumnLayout {
                                    id: backupCol
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text {
                                        text: qsTr("%1 · %2 · HEAD %3").arg(backupItem.modelData.createdText)
                                                  .arg(backupItem.modelData.sizeText).arg(backupItem.modelData.headCommit)
                                        color: root.theme.textPrimary
                                        font.pixelSize: 12
                                        font.bold: true
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: backupItem.modelData.plan.join(" · ")
                                        textFormat: Text.PlainText
                                        color: root.theme.textMuted
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                    }
                                }

                                FluxIconButton {
                                    iconName: "copy"
                                    tooltipText: qsTr("Copy the backup folder path")
                                    onClicked: if (root.historyRewriteVm) root.historyRewriteVm.copyBackupPath(backupItem.modelData.index)
                                }

                                FluxActionButton {
                                    objectName: "historyRewriteRestoreButton"
                                    text: qsTr("Restore")
                                    Layout.preferredHeight: 28
                                    fontPixelSize: 11
                                    enabled: !root.busy
                                    onClicked: if (root.historyRewriteVm)
                                        root.historyRewriteVm.restoreBackup(backupItem.modelData.index, restoreConfirmField.text)
                                }
                            }
                        }
                    }

                    Text {
                        anchors.centerIn: parent
                        visible: backupList.count === 0
                        text: qsTr("No backups for this repository.")
                        color: root.theme.textMuted
                        font.pixelSize: 12
                    }
                }
            }
            }
        }
    }

    footer: FluxModalFooter {
        footerHeight: 54
        horizontalMargin: 18

        FluxActionButton {
            visible: root.page === "analysis"
            iconName: "refresh"
            text: root.hasAnalysis ? qsTr("Analyze Again") : qsTr("Analyze History")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            enabled: Boolean(root.historyRewriteVm && !root.busy)
            onClicked: if (root.historyRewriteVm) root.historyRewriteVm.analyze()
        }

        FluxActionButton {
            visible: root.page === "analysis"
            iconName: root.copiedFeedback ? "check" : "copy"
            text: root.copiedFeedback ? qsTr("Copied") : qsTr("Copy Markdown")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            enabled: root.hasAnalysis && !root.busy
            onClicked: {
                if (root.historyRewriteVm && root.historyRewriteVm.copyAnalysisAsMarkdown()) {
                    root.copiedFeedback = true;
                    copiedResetTimer.restart();
                }
            }
        }

        FluxActionButton {
            visible: root.page === "plan" || root.page === "review" || root.page === "backups"
            iconName: "back"
            text: qsTr("Back")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            enabled: !root.busy
            onClicked: {
                if (!root.historyRewriteVm) return;
                root.historyRewriteVm.setPage(root.page === "review" ? "plan" : "analysis");
            }
        }

        Item { Layout.fillWidth: true }

        FluxActionButton {
            objectName: "historyRewriteNextButton"
            visible: root.page === "analysis" || root.page === "plan"
            text: root.page === "analysis" ? qsTr("Plan the Cleanup") : qsTr("Review")
            iconName: "forward"
            Layout.preferredHeight: 34
            fontPixelSize: 12
            enabled: !root.busy && (root.page === "analysis" || root.hasPlan)
            onClicked: if (root.historyRewriteVm) root.historyRewriteVm.setPage(root.page === "analysis" ? "plan" : "review")
        }

        FluxActionButton {
            objectName: "historyRewriteRunButton"
            visible: root.page === "review"
            iconName: "warning"
            text: qsTr("Rewrite History")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            variant: "danger"
            enabled: Boolean(!root.busy && root.historyRewriteVm && root.historyRewriteVm.canRewrite
                             && confirmField.text.trim() === root.historyRewriteVm.repositoryName.trim())
            onClicked: {
                root.historyRewriteVm.rewrite(confirmField.text);
                confirmField.text = "";
            }
        }

        FluxActionButton {
            text: qsTr("Close")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            enabled: !root.busy
            onClicked: root.close()
        }
    }
}
