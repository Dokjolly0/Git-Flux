import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

// History Cleanup modal backed by HistoryRewriteViewModel (git-filter-repo official plugin).
// Step 1 analyzes the history (read-only) to show where its weight is.
Dialog {
    id: root

    readonly property FluxTheme theme: Theme
    readonly property string monoFont: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"

    property var historyRewriteVm: null
    property bool copiedFeedback: false

    readonly property bool busy: Boolean(root.historyRewriteVm && root.historyRewriteVm.isBusy)
    readonly property bool hasAnalysis: Boolean(root.historyRewriteVm && root.historyRewriteVm.hasAnalysis)
    readonly property string errorText: root.historyRewriteVm ? root.historyRewriteVm.errorMessage : ""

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
        if (root.historyRewriteVm && root.historyRewriteVm.busyTask === "analyze") {
            root.historyRewriteVm.cancel();
        }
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
                        text: root.historyRewriteVm && root.historyRewriteVm.busyTask === "analyze"
                            ? qsTr("Analyzing history with git-filter-repo...")
                            : qsTr("Working...")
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

                FluxActionButton {
                    Layout.alignment: Qt.AlignHCenter
                    visible: Boolean(root.historyRewriteVm && root.historyRewriteVm.busyTask === "analyze")
                    text: qsTr("Cancel")
                    Layout.preferredHeight: 32
                    fontPixelSize: 11
                    onClicked: if (root.historyRewriteVm) root.historyRewriteVm.cancel()
                }

                Item { Layout.fillHeight: true }
            }

            // Idle: nothing analyzed yet
            ColumnLayout {
                objectName: "historyRewriteIdleState"
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: !root.busy && !root.hasAnalysis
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
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: !root.busy && root.hasAnalysis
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
    }

    footer: FluxModalFooter {
        footerHeight: 54
        horizontalMargin: 18

        FluxActionButton {
            iconName: "refresh"
            text: root.hasAnalysis ? qsTr("Analyze Again") : qsTr("Analyze History")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            enabled: Boolean(root.historyRewriteVm && !root.busy)
            onClicked: if (root.historyRewriteVm) root.historyRewriteVm.analyze()
        }

        FluxActionButton {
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

        Item { Layout.fillWidth: true }

        FluxActionButton {
            text: qsTr("Close")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            enabled: !root.busy
            onClicked: root.close()
        }
    }
}
