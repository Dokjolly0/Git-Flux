import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

// Repository Secret Scanner modal backed by SecretScanViewModel (Gitleaks official plugin).
Dialog {
    id: root

    readonly property FluxTheme theme: Theme

    property var secretScanVm: null
    property bool copiedFeedback: false
    // History Cleanup (git-filter-repo) is enabled: findings can be purged from history.
    property bool historyCleanupEnabled: false

    signal openPluginSettingsRequested()
    // A finding was sent to History Cleanup: open its plan.
    signal historyCleanupRequested()

    function sendToHistoryCleanup(finding, replaceSecret) {
        if (!root.secretScanVm || !finding) return;
        if (root.secretScanVm.sendFindingToHistoryCleanup(finding.findingIndex, replaceSecret)) {
            findingDialog.close();
            root.close();
            root.historyCleanupRequested();
        }
    }

    function openForRepository(repoPath, repoName) {
        root.copiedFeedback = false;
        if (root.secretScanVm) {
            root.secretScanVm.prepareRepository(repoPath, repoName);
        }
        root.open();
    }

    function formatDuration(ms) {
        const totalSeconds = Math.max(0, Math.floor((ms || 0) / 1000));
        const minutes = Math.floor(totalSeconds / 60);
        const seconds = totalSeconds % 60;
        const mm = minutes < 10 ? ("0" + minutes) : String(minutes);
        const ss = seconds < 10 ? ("0" + seconds) : String(seconds);
        return mm + ":" + ss;
    }

    function formatElapsedBadge(ms) {
        if (!ms || ms < 1000) return qsTr("%1 ms").arg(ms || 0);
        return qsTr("%1 s").arg((ms / 1000.0).toFixed(1));
    }

    title: qsTr("Secret Scanner")
    modal: true
    width: 880
    height: 620
    padding: 0
    anchors.centerIn: Overlay.overlay

    onClosed: {
        findingDialog.close();
        if (root.secretScanVm && root.secretScanVm.isScanning) {
            root.secretScanVm.cancel();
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
        iconName: "lock"
        titleText: root.secretScanVm && root.secretScanVm.repositoryName.length > 0
            ? qsTr("Secret Scanner — %1").arg(root.secretScanVm.repositoryName)
            : qsTr("Secret Scanner")
        onCloseRequested: root.close()
    }

    contentItem: Item {
        implicitWidth: 880
        implicitHeight: 500

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 18
            spacing: 10

            // Primary Scope & Filter Toolbar
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                FluxSegmentedControl {
                    enabled: Boolean(root.secretScanVm && !root.secretScanVm.isScanning)
                    options: [
                        { value: "staged", label: qsTr("Staged") },
                        { value: "working_tree", label: qsTr("Working Tree") },
                        { value: "git_history", label: qsTr("Git History") }
                    ]
                    currentValue: root.secretScanVm ? root.secretScanVm.scope : "working_tree"
                    onActivated: function (value) {
                        if (root.secretScanVm) root.secretScanVm.setScope(value);
                    }
                }

                FluxCheckBox {
                    text: qsTr("Redact secrets")
                    checked: root.secretScanVm ? root.secretScanVm.redactSecrets : true
                    enabled: Boolean(root.secretScanVm && !root.secretScanVm.isScanning)
                    onToggled: if (root.secretScanVm) root.secretScanVm.setRedactSecrets(checked)
                }

                FluxTextField {
                    Layout.fillWidth: true
                    placeholderText: qsTr("Filter by rule or file...")
                    enabled: Boolean(root.secretScanVm && root.secretScanVm.hasReport)
                    text: root.secretScanVm ? root.secretScanVm.filterText : ""
                    onTextEdited: if (root.secretScanVm) root.secretScanVm.setFilterText(text)
                }
            }

            // Secondary Performance & Scope Controls
            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                FluxCheckBox {
                    visible: Boolean(!root.secretScanVm || root.secretScanVm.scope === "working_tree")
                    text: qsTr("Respect .gitignore")
                    checked: root.secretScanVm ? root.secretScanVm.respectGitIgnore : true
                    enabled: Boolean(root.secretScanVm && !root.secretScanVm.isScanning)
                    onToggled: if (root.secretScanVm) root.secretScanVm.setRespectGitIgnore(checked)
                }

                RowLayout {
                    visible: Boolean(root.secretScanVm && root.secretScanVm.scope === "git_history")
                    spacing: 6

                    Text {
                        text: qsTr("Commits:")
                        color: root.theme.textSecondary
                        font.pixelSize: 11
                    }

                    FluxSegmentedControl {
                        enabled: Boolean(root.secretScanVm && !root.secretScanVm.isScanning)
                        options: [
                            { value: "200", label: "200" },
                            { value: "500", label: "500" },
                            { value: "2000", label: "2000" },
                            { value: "0", label: qsTr("All") }
                        ]
                        currentValue: root.secretScanVm ? String(root.secretScanVm.historyCommitLimit) : "500"
                        onActivated: function (value) {
                            if (root.secretScanVm) root.secretScanVm.setHistoryCommitLimit(parseInt(value, 10));
                        }
                    }
                }

                RowLayout {
                    spacing: 6

                    Text {
                        text: qsTr("Max file:")
                        color: root.theme.textSecondary
                        font.pixelSize: 11
                    }

                    FluxSegmentedControl {
                        enabled: Boolean(root.secretScanVm && !root.secretScanVm.isScanning)
                        options: [
                            { value: "5", label: "5 MB" },
                            { value: "20", label: "20 MB" },
                            { value: "0", label: qsTr("Any") }
                        ]
                        currentValue: root.secretScanVm ? String(root.secretScanVm.maxTargetMegabytes) : "5"
                        onActivated: function (value) {
                            if (root.secretScanVm) root.secretScanVm.setMaxTargetMegabytes(parseInt(value, 10));
                        }
                    }
                }

                Item { Layout.fillWidth: true }

                RowLayout {
                    spacing: 6

                    Text {
                        text: qsTr("Timeout:")
                        color: root.theme.textSecondary
                        font.pixelSize: 11
                    }

                    FluxSegmentedControl {
                        enabled: Boolean(root.secretScanVm && !root.secretScanVm.isScanning)
                        options: [
                            { value: "180", label: "3m" },
                            { value: "300", label: "5m" },
                            { value: "600", label: "10m" }
                        ]
                        currentValue: root.secretScanVm ? String(root.secretScanVm.timeoutSeconds) : "300"
                        onActivated: function (value) {
                            if (root.secretScanVm) root.secretScanVm.setTimeoutSeconds(parseInt(value, 10));
                        }
                    }
                }
            }

            // 0. Ready / Idle State (configure options before starting scan)
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: Boolean(root.secretScanVm && !root.secretScanVm.isScanning
                                 && !root.secretScanVm.hasReport && root.secretScanVm.errorMessage.length === 0)
                spacing: 12

                Item { Layout.fillHeight: true }

                FluxIcon {
                    Layout.alignment: Qt.AlignHCenter
                    theme: root.theme
                    name: "lock"
                    size: 32
                    color: root.theme.accentCyan
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Ready to scan repository")
                    color: root.theme.textPrimary
                    font.pixelSize: 15
                    font.bold: true
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.maximumWidth: 560
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    color: root.theme.textMuted
                    font.pixelSize: 12
                    text: {
                        if (!root.secretScanVm) return "";
                        if (root.secretScanVm.scope === "staged") {
                            return qsTr("Scans only currently staged changes before committing.");
                        }
                        if (root.secretScanVm.scope === "git_history") {
                            return root.secretScanVm.historyCommitLimit > 0
                                ? qsTr("Scans the last %1 commits in Git history for leaked credentials.")
                                    .arg(root.secretScanVm.historyCommitLimit)
                                : qsTr("Scans the entire Git commit history. Large repositories may take several minutes.");
                        }
                        return root.secretScanVm.respectGitIgnore
                            ? qsTr("Scans working tree files while skipping .git/ and paths matched by .gitignore.")
                            : qsTr("Scans every file in the working directory, including build artifacts and ignored folders.");
                    }
                }

                FluxActionButton {
                    Layout.alignment: Qt.AlignHCenter
                    iconName: "lock"
                    text: qsTr("Start Scan")
                    Layout.preferredHeight: 36
                    horizontalPadding: 18
                    fontPixelSize: 12
                    baseColor: root.theme.infoBg
                    hoverColor: root.theme.cardHover
                    baseBorderColor: root.theme.info
                    hoverBorderColor: root.theme.accentCyan
                    textColor: root.theme.accentCyan
                    onClicked: if (root.secretScanVm) root.secretScanVm.refresh()
                }

                Item { Layout.fillHeight: true }
            }

            // 1. Loading State with animated spinner, live elapsed timer, and progress feedback
            ColumnLayout {
                id: scanLoadingState
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: Boolean(root.secretScanVm && root.secretScanVm.isScanning)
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
                            running: scanLoadingState.visible
                        }
                    }

                    Text {
                        text: qsTr("Scanning repository with Gitleaks...")
                        color: root.theme.textPrimary
                        font.pixelSize: 13
                        font.bold: true
                    }
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: root.secretScanVm
                        ? qsTr("Elapsed: %1 / %2")
                            .arg(root.formatDuration(root.secretScanVm.liveElapsedMs))
                            .arg(root.formatDuration(root.secretScanVm.timeoutSeconds * 1000))
                        : ""
                    color: root.theme.accentCyan
                    font.pixelSize: 12
                    font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.maximumWidth: 640
                    visible: Boolean(root.secretScanVm && root.secretScanVm.progressMessage.length > 0)
                    text: root.secretScanVm ? root.secretScanVm.progressMessage : ""
                    color: root.theme.textMuted
                    font.pixelSize: 11
                    font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                    elide: Text.ElideMiddle
                }

                FluxActionButton {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: 4
                    text: qsTr("Cancel")
                    Layout.preferredHeight: 32
                    fontPixelSize: 11
                    onClicked: if (root.secretScanVm) root.secretScanVm.cancel()
                }

                Item { Layout.fillHeight: true }
            }

            // 2. Error State
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: Boolean(root.secretScanVm && !root.secretScanVm.isScanning && root.secretScanVm.errorMessage.length > 0)
                spacing: 12

                Item { Layout.fillHeight: true }

                FluxIcon {
                    Layout.alignment: Qt.AlignHCenter
                    theme: root.theme
                    name: "warning"
                    size: 28
                    color: root.theme.warning
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.maximumWidth: 540
                    horizontalAlignment: Text.AlignHCenter
                    text: root.secretScanVm ? root.secretScanVm.errorMessage : ""
                    color: root.theme.textPrimary
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }

                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 10

                    FluxActionButton {
                        visible: Boolean(root.secretScanVm && root.secretScanVm.missingBinaryError)
                        iconName: "settings"
                        text: qsTr("Open Plugin Settings...")
                        Layout.preferredHeight: 34
                        fontPixelSize: 12
                        onClicked: {
                            root.close();
                            root.openPluginSettingsRequested();
                        }
                    }

                    FluxActionButton {
                        iconName: "refresh"
                        text: qsTr("Retry")
                        Layout.preferredHeight: 34
                        fontPixelSize: 12
                        onClicked: if (root.secretScanVm) root.secretScanVm.refresh()
                    }
                }

                Item { Layout.fillHeight: true }
            }

            // 3. Clean State (0 findings)
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: Boolean(root.secretScanVm && !root.secretScanVm.isScanning
                                 && root.secretScanVm.hasReport && root.secretScanVm.totalFindings === 0)
                spacing: 10

                Item { Layout.fillHeight: true }

                FluxIcon {
                    Layout.alignment: Qt.AlignHCenter
                    theme: root.theme
                    name: "success"
                    size: 32
                    color: root.theme.success
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("No secrets detected")
                    color: root.theme.textPrimary
                    font.pixelSize: 15
                    font.bold: true
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Gitleaks found no leaked tokens, keys, or credentials in the selected scope.")
                    color: root.theme.textMuted
                    font.pixelSize: 12
                }

                Item { Layout.fillHeight: true }
            }

            // 4. Findings State
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: Boolean(root.secretScanVm && !root.secretScanVm.isScanning
                                 && root.secretScanVm.hasReport && root.secretScanVm.totalFindings > 0)
                spacing: 10

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 38
                    radius: root.theme.radiusMd
                    color: root.theme.dangerBg
                    border.color: root.theme.danger
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        spacing: 8

                        FluxIcon {
                            theme: root.theme
                            name: "warning"
                            size: 14
                            color: root.theme.dangerText
                        }

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("%1 potential secret(s) detected across %2 file(s)")
                                .arg(root.secretScanVm ? root.secretScanVm.totalFindings : 0)
                                .arg(root.secretScanVm ? root.secretScanVm.affectedFiles : 0)
                            color: root.theme.dangerText
                            font.pixelSize: 12
                            font.bold: true
                        }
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
                        id: findingsList
                        anchors.fill: parent
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        model: root.secretScanVm ? root.secretScanVm.findings : []
                        ScrollBar.vertical: FluxScrollBar {}

                        delegate: Rectangle {
                            id: findingRow
                            required property int index
                            required property var modelData

                            width: findingsList.width
                            implicitHeight: findingCol.implicitHeight + 18
                            color: (index % 2 === 1) ? root.theme.surface : "transparent"

                            ColumnLayout {
                                id: findingCol
                                anchors.fill: parent
                                anchors.margins: 9
                                spacing: 4

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    Rectangle {
                                        radius: 4
                                        color: root.theme.dangerBg
                                        border.color: root.theme.danger
                                        border.width: 1
                                        implicitHeight: 20
                                        implicitWidth: ruleLbl.implicitWidth + 10

                                        Text {
                                            id: ruleLbl
                                            anchors.centerIn: parent
                                            text: modelData.ruleId
                                            textFormat: Text.PlainText
                                            color: root.theme.dangerText
                                            font.pixelSize: 10
                                            font.bold: true
                                            font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData.file + ":" + modelData.startLine
                                        textFormat: Text.PlainText
                                        color: root.theme.accentCyan
                                        font.pixelSize: 12
                                        font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                                        elide: Text.ElideMiddle
                                    }

                                    Text {
                                        visible: modelData.commit.length > 0
                                        text: modelData.commit.slice(0, 8)
                                        textFormat: Text.PlainText
                                        color: root.theme.textMuted
                                        font.pixelSize: 11
                                        font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                                    }

                                    FluxActionButton {
                                        objectName: "inspectSecretFindingButton"
                                        text: qsTr("Inspect")
                                        Layout.preferredHeight: 26
                                        fontPixelSize: 11
                                        onClicked: {
                                            findingDialog.finding = findingRow.modelData;
                                            findingDialog.open();
                                        }
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 10

                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData.description
                                        textFormat: Text.PlainText
                                        color: root.theme.textSecondary
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                    }

                                    Text {
                                        visible: modelData.secretPreview.length > 0
                                        text: modelData.secretPreview
                                        textFormat: Text.PlainText
                                        Layout.maximumWidth: findingsList.width / 2
                                        elide: Text.ElideRight
                                        color: root.theme.warningText
                                        font.pixelSize: 11
                                        font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                                    }
                                }
                            }
                        }
                    }

                    Text {
                        anchors.centerIn: parent
                        visible: findingsList.count === 0
                        text: qsTr("No matching findings.")
                        color: root.theme.textMuted
                        font.pixelSize: 12
                    }
                }
            }
        }
    }

    Dialog {
        id: findingDialog
        objectName: "secretFindingDialog"

        property var finding: null

        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        focus: true
        width: Math.min(680, parent ? parent.width - 32 : 680)
        height: Math.min(400, parent ? parent.height - 32 : 400)
        padding: 18
        title: qsTr("Secret finding")
        onClosed: finding = null

        background: FluxModalBackground {}

        header: FluxModalHeader {
            iconName: "lock"
            titleText: findingDialog.title
            onCloseRequested: findingDialog.close()
        }

        contentItem: ColumnLayout {
            spacing: 8

            Text {
                objectName: "secretFindingLocation"
                Layout.fillWidth: true
                text: {
                    const finding = findingDialog.finding;
                    if (!finding) return "";
                    if (!finding.startLine) return finding.file;
                    const lines = finding.endLine > finding.startLine
                        ? finding.startLine + "–" + finding.endLine : String(finding.startLine);
                    return finding.file + ":" + lines;
                }
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                color: root.theme.accentCyan
            }

            Text {
                objectName: "secretFindingCommit"
                Layout.fillWidth: true
                visible: text.length > 0
                text: findingDialog.finding && findingDialog.finding.commit
                    ? qsTr("Commit %1").arg(findingDialog.finding.commit) : ""
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                color: root.theme.textSecondary
            }

            Text {
                Layout.fillWidth: true
                text: findingDialog.finding ? findingDialog.finding.ruleId : ""
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                color: root.theme.textSecondary
            }

            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true

                TextArea {
                    objectName: "secretFindingExcerpt"
                    text: {
                        const finding = findingDialog.finding;
                        if (!finding) return "";
                        return finding.matchedText || finding.secretPreview || qsTr("No excerpt available.");
                    }
                    textFormat: TextEdit.PlainText
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.WrapAnywhere
                    color: root.theme.textPrimary
                    font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                }
            }
        }

        footer: FluxModalFooter {
            FluxActionButton {
                objectName: "secretFindingRemoveFileButton"
                visible: root.historyCleanupEnabled && Boolean(root.secretScanVm && root.secretScanVm.canCleanHistory)
                iconName: "delete"
                text: qsTr("Remove File from History...")
                tooltipText: qsTr("Plan a History Cleanup that removes this file from every commit")
                Layout.preferredHeight: 34
                onClicked: root.sendToHistoryCleanup(findingDialog.finding, false)
            }
            FluxActionButton {
                objectName: "secretFindingReplaceSecretButton"
                visible: root.historyCleanupEnabled && Boolean(root.secretScanVm && root.secretScanVm.canCleanHistory)
                enabled: Boolean(findingDialog.finding && findingDialog.finding.secretReplaceable)
                iconName: "eraser"
                text: qsTr("Replace Secret in History...")
                tooltipText: enabled ? qsTr("Plan a History Cleanup that replaces this secret in every file of every commit")
                                     : qsTr("Scan again with secret redaction off to replace only the secret")
                Layout.preferredHeight: 34
                onClicked: root.sendToHistoryCleanup(findingDialog.finding, true)
            }
            Item { Layout.fillWidth: true }
            FluxActionButton {
                text: qsTr("Close")
                Layout.preferredHeight: 34
                onClicked: findingDialog.close()
            }
        }
    }

    footer: FluxModalFooter {
        footerHeight: 54
        horizontalMargin: 18

        FluxActionButton {
            iconName: root.secretScanVm && root.secretScanVm.hasReport ? "refresh" : "lock"
            text: root.secretScanVm && root.secretScanVm.hasReport ? qsTr("Rescan") : qsTr("Start Scan")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            enabled: Boolean(root.secretScanVm && !root.secretScanVm.isScanning)
            onClicked: if (root.secretScanVm) root.secretScanVm.refresh()
        }

        FluxActionButton {
            iconName: root.copiedFeedback ? "check" : "copy"
            text: root.copiedFeedback ? qsTr("Copied") : qsTr("Copy Markdown")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            enabled: Boolean(root.secretScanVm && root.secretScanVm.hasReport)
            onClicked: {
                if (root.secretScanVm && root.secretScanVm.copyReportAsMarkdown()) {
                    root.copiedFeedback = true;
                    copiedResetTimer.restart();
                }
            }
        }

        Item { Layout.fillWidth: true }

        Text {
            visible: Boolean(root.secretScanVm && root.secretScanVm.hasReport)
            text: {
                if (!root.secretScanVm || !root.secretScanVm.hasReport) return "";
                const ver = root.secretScanVm.providerVersion.length > 0
                    ? ("Gitleaks v" + root.secretScanVm.providerVersion)
                    : "Gitleaks";
                return qsTr("%1 • %2").arg(ver).arg(root.formatElapsedBadge(root.secretScanVm.elapsedMs));
            }
            color: root.theme.textMuted
            font.pixelSize: 11
            font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
        }

        FluxActionButton {
            text: qsTr("Close")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            onClicked: root.close()
        }
    }
}
