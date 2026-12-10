import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

// Repository Changelog Generator modal backed by ChangelogViewModel (git-cliff official plugin).
Dialog {
    id: root

    readonly property FluxTheme theme: Theme

    property var changelogVm: null
    property bool previewRendered: true
    property bool copiedFeedback: false

    signal openPluginSettingsRequested()

    function openForRepository(repoPath, repoName) {
        root.copiedFeedback = false;
        root.open();
        if (root.changelogVm) {
            root.changelogVm.generateForRepository(repoPath, repoName);
        }
    }

    title: qsTr("Changelog Generator")
    modal: true
    width: 840
    height: 620
    padding: 0
    anchors.centerIn: Overlay.overlay

    onClosed: {
        if (root.changelogVm && root.changelogVm.isGenerating) {
            root.changelogVm.cancel();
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
        iconName: "file-text"
        titleText: root.changelogVm && root.changelogVm.repositoryName.length > 0
            ? qsTr("Changelog — %1").arg(root.changelogVm.repositoryName)
            : qsTr("Changelog Generator")
        onCloseRequested: root.close()
    }

    contentItem: Item {
        implicitWidth: 840
        implicitHeight: 500

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 18
            spacing: 12

            // Scope, Tag & Render Mode Controls
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                FluxSegmentedControl {
                    enabled: Boolean(root.changelogVm && !root.changelogVm.isGenerating)
                    options: [
                        { value: "unreleased", label: qsTr("Unreleased") },
                        { value: "latest", label: qsTr("Latest Tag") },
                        { value: "all", label: qsTr("Full History") }
                    ]
                    currentValue: root.changelogVm ? root.changelogVm.scope : "unreleased"
                    onActivated: function (value) {
                        if (root.changelogVm) root.changelogVm.setScope(value);
                    }
                }

                FluxTextField {
                    id: tagField
                    Layout.preferredWidth: 130
                    placeholderText: qsTr("Tag (e.g. v1.0.0)")
                    text: root.changelogVm ? root.changelogVm.tagName : ""
                    onTextEdited: if (root.changelogVm) root.changelogVm.setTagName(text)
                    onAccepted: if (root.changelogVm) root.changelogVm.refresh()
                }

                FluxCheckBox {
                    text: qsTr("Strip header")
                    checked: root.changelogVm ? root.changelogVm.stripHeader : false
                    enabled: Boolean(root.changelogVm && !root.changelogVm.isGenerating)
                    onToggled: if (root.changelogVm) root.changelogVm.setStripHeader(checked)
                }

                Item { Layout.fillWidth: true }

                FluxSegmentedControl {
                    options: [
                        { value: "preview", label: qsTr("Preview") },
                        { value: "raw", label: qsTr("Markdown") }
                    ]
                    currentValue: root.previewRendered ? "preview" : "raw"
                    onActivated: function (value) {
                        root.previewRendered = (value === "preview");
                    }
                }
            }

            // 1. Loading State
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: Boolean(root.changelogVm && root.changelogVm.isGenerating)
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
                        text: qsTr("Generating changelog with git-cliff...")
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
                    onClicked: if (root.changelogVm) root.changelogVm.cancel()
                }

                Item { Layout.fillHeight: true }
            }

            // 2. Error State
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: Boolean(root.changelogVm && !root.changelogVm.isGenerating && root.changelogVm.errorMessage.length > 0)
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
                    text: root.changelogVm ? root.changelogVm.errorMessage : ""
                    color: root.theme.textPrimary
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }

                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 10

                    FluxActionButton {
                        visible: Boolean(root.changelogVm && root.changelogVm.missingBinaryError)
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
                        onClicked: if (root.changelogVm) root.changelogVm.refresh()
                    }
                }

                Item { Layout.fillHeight: true }
            }

            // 3. Generated Markdown Preview / Raw View (virtualized by chunk so large changelogs stay fast
            //    and never exceed Qt Quick's per-TextEdit glyph-node limits)
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: Boolean(root.changelogVm && !root.changelogVm.isGenerating && root.changelogVm.hasReport)
                radius: root.theme.radiusMd
                color: root.theme.card
                border.color: root.theme.borderSubtle
                border.width: 1
                clip: true

                ListView {
                    id: changelogListView
                    objectName: "changelogListView"
                    SmoothWheelScroller {}
                    anchors.fill: parent
                    anchors.margins: 12
                    topMargin: 2
                    bottomMargin: 8
                    spacing: root.previewRendered ? 4 : 0
                    clip: true
                    cacheBuffer: 600
                    boundsBehavior: Flickable.StopAtBounds
                    model: root.changelogVm ? root.changelogVm.markdownChunks : []
                    ScrollBar.vertical: FluxScrollBar {}

                    onModelChanged: positionViewAtBeginning()

                    delegate: TextEdit {
                        required property string modelData
                        width: changelogListView.width
                        leftPadding: 2
                        rightPadding: 14
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.Wrap
                        textFormat: root.previewRendered ? TextEdit.MarkdownText : TextEdit.PlainText
                        text: modelData
                        color: root.theme.textPrimary
                        selectionColor: root.theme.selectionBg
                        selectedTextColor: root.theme.selectionText
                        font.pixelSize: root.previewRendered ? 13 : 12
                        font.family: root.previewRendered
                            ? Qt.application.font.family
                            : ((typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace")
                        onLinkActivated: function (link) {
                            if (link && (link.startsWith("http://") || link.startsWith("https://"))) {
                                Qt.openUrlExternally(link);
                            }
                        }
                    }
                }

                Text {
                    anchors.centerIn: parent
                    visible: Boolean(root.changelogVm && root.changelogVm.markdownChunks.length === 0)
                    text: qsTr("No commits matched the selected changelog scope.")
                    color: root.theme.textMuted
                    font.pixelSize: 12
                }
            }
        }
    }

    footer: FluxModalFooter {
        footerHeight: 54
        horizontalMargin: 18

        FluxActionButton {
            iconName: "refresh"
            text: qsTr("Regenerate")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            enabled: Boolean(root.changelogVm && !root.changelogVm.isGenerating)
            onClicked: if (root.changelogVm) root.changelogVm.refresh()
        }

        FluxActionButton {
            iconName: root.copiedFeedback ? "check" : "copy"
            text: root.copiedFeedback ? qsTr("Copied") : qsTr("Copy Markdown")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            enabled: Boolean(root.changelogVm && root.changelogVm.hasReport && root.changelogVm.markdown.length > 0)
            onClicked: {
                if (root.changelogVm && root.changelogVm.copyMarkdown()) {
                    root.copiedFeedback = true;
                    copiedResetTimer.restart();
                }
            }
        }

        FluxActionButton {
            iconName: "save"
            text: qsTr("Save CHANGELOG.md")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            enabled: Boolean(root.changelogVm && root.changelogVm.hasReport && root.changelogVm.markdown.length > 0)
            onClicked: if (root.changelogVm) root.changelogVm.saveToRepository("CHANGELOG.md")
        }

        Text {
            visible: Boolean(root.changelogVm && root.changelogVm.saveMessage.length > 0)
            text: root.changelogVm ? root.changelogVm.saveMessage : ""
            color: root.theme.successText
            font.pixelSize: 11
            font.bold: true
        }

        Item { Layout.fillWidth: true }

        Text {
            visible: Boolean(root.changelogVm && root.changelogVm.hasReport)
            text: {
                if (!root.changelogVm || !root.changelogVm.hasReport) return "";
                const ver = root.changelogVm.providerVersion.length > 0
                    ? ("git-cliff v" + root.changelogVm.providerVersion)
                    : "git-cliff";
                return qsTr("%1 • %2 ms").arg(ver).arg(root.changelogVm.elapsedMs);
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
