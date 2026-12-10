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

    signal openPluginSettingsRequested()

    function openForRepository(repoPath, repoName) {
        root.copiedFeedback = false;
        root.open();
        if (root.secretScanVm) {
            root.secretScanVm.scanRepository(repoPath, repoName);
        }
    }

    title: qsTr("Secret Scanner")
    modal: true
    width: 860
    height: 600
    padding: 0
    anchors.centerIn: Overlay.overlay

    onClosed: {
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
        implicitWidth: 860
        implicitHeight: 480

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 18
            spacing: 12

            // Scope & Options Toolbar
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
                    text: root.secretScanVm ? root.secretScanVm.filterText : ""
                    onTextEdited: if (root.secretScanVm) root.secretScanVm.setFilterText(text)
                }
            }

            // 1. Loading State
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: Boolean(root.secretScanVm && root.secretScanVm.isScanning)
                spacing: 12

                Item { Layout.fillHeight: true }

                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 10

                    FluxIcon {
                        theme: root.theme
                        name: "loading"
                        size: 20
                        color: root.theme.accentCyan
                    }

                    Text {
                        text: qsTr("Scanning repository with Gitleaks...")
                        color: root.theme.textPrimary
                        font.pixelSize: 13
                        font.bold: true
                    }
                }

                FluxActionButton {
                    Layout.alignment: Qt.AlignHCenter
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
                                            color: root.theme.dangerText
                                            font.pixelSize: 10
                                            font.bold: true
                                            font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData.file + ":" + modelData.startLine
                                        color: root.theme.accentCyan
                                        font.pixelSize: 12
                                        font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                                        elide: Text.ElideMiddle
                                    }

                                    Text {
                                        visible: modelData.commit.length > 0
                                        text: modelData.commit
                                        color: root.theme.textMuted
                                        font.pixelSize: 11
                                        font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 10

                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData.description
                                        color: root.theme.textSecondary
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                    }

                                    Text {
                                        visible: modelData.secretPreview.length > 0
                                        text: modelData.secretPreview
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

    footer: FluxModalFooter {
        footerHeight: 54
        horizontalMargin: 18

        FluxActionButton {
            iconName: "refresh"
            text: qsTr("Rescan")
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
                return qsTr("%1 • %2 ms").arg(ver).arg(root.secretScanVm.elapsedMs);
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
