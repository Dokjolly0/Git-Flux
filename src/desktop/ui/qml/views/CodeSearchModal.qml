import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

// Fast Repository / Workspace Code Search modal backed by CodeSearchViewModel (ripgrep official plugin).
Dialog {
    id: root

    readonly property FluxTheme theme: Theme

    property var codeSearchVm: null
    property var sessionVm: null

    signal openPluginSettingsRequested()

    function collectTargets() {
        const list = [];
        if (!root.sessionVm) return list;
        if (root.codeSearchVm && root.codeSearchVm.searchAllTabs && root.sessionVm.tabs) {
            const tabs = root.sessionVm.tabs;
            for (let i = 0; i < tabs.length; ++i) {
                const t = tabs[i];
                if (t && t.path && t.path.length > 0) {
                    list.push({ path: t.path, name: t.name || "" });
                }
            }
        } else if (root.sessionVm.activeRepoPath && root.sessionVm.activeRepoPath.length > 0) {
            list.push({ path: root.sessionVm.activeRepoPath, name: root.sessionVm.activeRepoName || "" });
        }
        return list;
    }

    function runSearch() {
        if (!root.codeSearchVm) return;
        root.codeSearchVm.search(queryField.text, root.collectTargets());
    }

    function openSearch() {
        root.open();
        queryField.forceActiveFocus();
        queryField.selectAll();
    }

    title: qsTr("Code Search")
    modal: true
    width: 900
    height: 640
    padding: 0
    anchors.centerIn: Overlay.overlay

    onClosed: {
        if (root.codeSearchVm && root.codeSearchVm.isSearching) {
            root.codeSearchVm.cancel();
        }
    }

    background: FluxModalBackground {}

    header: FluxModalHeader {
        iconName: "search"
        titleText: qsTr("Code Search (ripgrep)")
        onCloseRequested: root.close()
    }

    contentItem: Item {
        implicitWidth: 900
        implicitHeight: 520

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 18
            spacing: 12

            // Query Bar
            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                FluxTextField {
                    id: queryField
                    Layout.fillWidth: true
                    placeholderText: qsTr("Search text or regular expression across files...")
                    onAccepted: root.runSearch()
                }

                FluxActionButton {
                    iconName: (root.codeSearchVm && root.codeSearchVm.isSearching) ? "stop" : "search"
                    text: (root.codeSearchVm && root.codeSearchVm.isSearching) ? qsTr("Cancel") : qsTr("Search")
                    Layout.preferredHeight: 36
                    fontPixelSize: 12
                    onClicked: {
                        if (root.codeSearchVm && root.codeSearchVm.isSearching) {
                            root.codeSearchVm.cancel();
                        } else {
                            root.runSearch();
                        }
                    }
                }
            }

            // Scope, Match Flags & Glob Filter Bar
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                FluxSegmentedControl {
                    options: [
                        { value: "active", label: qsTr("Active Repo") },
                        { value: "all", label: qsTr("All Open Tabs") }
                    ]
                    currentValue: (root.codeSearchVm && root.codeSearchVm.searchAllTabs) ? "all" : "active"
                    onActivated: function (value) {
                        if (root.codeSearchVm) {
                            root.codeSearchVm.setSearchAllTabs(value === "all");
                            if (queryField.text.trim().length > 0) root.runSearch();
                        }
                    }
                }

                FluxCheckBox {
                    text: qsTr("Case")
                    checked: Boolean(root.codeSearchVm && root.codeSearchVm.caseSensitive)
                    onToggled: if (root.codeSearchVm) root.codeSearchVm.setCaseSensitive(checked)
                }

                FluxCheckBox {
                    text: qsTr("Regex")
                    checked: Boolean(root.codeSearchVm && root.codeSearchVm.regex)
                    onToggled: if (root.codeSearchVm) root.codeSearchVm.setRegex(checked)
                }

                FluxCheckBox {
                    text: qsTr("Word")
                    checked: Boolean(root.codeSearchVm && root.codeSearchVm.wholeWord)
                    onToggled: if (root.codeSearchVm) root.codeSearchVm.setWholeWord(checked)
                }

                FluxTextField {
                    Layout.fillWidth: true
                    placeholderText: qsTr("File globs (e.g. *.cpp, !build/**)")
                    text: root.codeSearchVm ? root.codeSearchVm.globFilter : ""
                    onTextEdited: if (root.codeSearchVm) root.codeSearchVm.setGlobFilter(text)
                    onAccepted: root.runSearch()
                }
            }

            // Summary Strip
            RowLayout {
                Layout.fillWidth: true
                visible: Boolean(root.codeSearchVm && root.codeSearchVm.hasReport && !root.codeSearchVm.isSearching)
                spacing: 12

                Text {
                    text: qsTr("%1 match(es) in %2 file(s) across %3 repository(ies)")
                        .arg(root.codeSearchVm ? root.codeSearchVm.totalMatches : 0)
                        .arg(root.codeSearchVm ? root.codeSearchVm.matchedFiles : 0)
                        .arg(root.codeSearchVm ? root.codeSearchVm.searchedRepositories : 0)
                    color: root.theme.textSecondary
                    font.pixelSize: 11
                    font.bold: true
                }

                Rectangle {
                    visible: Boolean(root.codeSearchVm && root.codeSearchVm.truncated)
                    radius: 4
                    color: root.theme.warningBg
                    border.color: root.theme.warning
                    border.width: 1
                    implicitHeight: 20
                    implicitWidth: truncLbl.implicitWidth + 10

                    Text {
                        id: truncLbl
                        anchors.centerIn: parent
                        text: qsTr("Results truncated to limit")
                        color: root.theme.warningText
                        font.pixelSize: 10
                        font.bold: true
                    }
                }

                Item { Layout.fillWidth: true }

                Text {
                    text: qsTr("%1 ms").arg(root.codeSearchVm ? root.codeSearchVm.elapsedMs : 0)
                    color: root.theme.textMuted
                    font.pixelSize: 11
                    font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                }
            }

            // Error State
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: Boolean(root.codeSearchVm && !root.codeSearchVm.isSearching && root.codeSearchVm.errorMessage.length > 0)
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
                    Layout.maximumWidth: 560
                    horizontalAlignment: Text.AlignHCenter
                    text: root.codeSearchVm ? root.codeSearchVm.errorMessage : ""
                    color: root.theme.textPrimary
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }

                FluxActionButton {
                    Layout.alignment: Qt.AlignHCenter
                    visible: Boolean(root.codeSearchVm && root.codeSearchVm.missingBinaryError)
                    iconName: "settings"
                    text: qsTr("Open Plugin Settings...")
                    Layout.preferredHeight: 34
                    fontPixelSize: 12
                    onClicked: {
                        root.close();
                        root.openPluginSettingsRequested();
                    }
                }

                Item { Layout.fillHeight: true }
            }

            // Results List
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: Boolean(!root.codeSearchVm || root.codeSearchVm.errorMessage.length === 0)
                radius: root.theme.radiusMd
                color: root.theme.card
                border.color: root.theme.borderSubtle
                border.width: 1
                clip: true

                ListView {
                    id: resultsList
                    anchors.fill: parent
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    model: root.codeSearchVm ? root.codeSearchVm.matches : []
                    ScrollBar.vertical: FluxScrollBar {}

                    delegate: Rectangle {
                        required property int index
                        required property var modelData

                        width: resultsList.width
                        implicitHeight: matchCol.implicitHeight + 14
                        color: (index % 2 === 1) ? root.theme.surface : "transparent"

                        ColumnLayout {
                            id: matchCol
                            anchors.fill: parent
                            anchors.margins: 7
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: 3

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Rectangle {
                                    visible: Boolean(root.codeSearchVm && root.codeSearchVm.searchedRepositories > 1
                                                     && modelData.repositoryName.length > 0)
                                    radius: 4
                                    color: root.theme.infoBg
                                    border.color: root.theme.borderSubtle
                                    border.width: 1
                                    implicitHeight: 18
                                    implicitWidth: repoTag.implicitWidth + 10

                                    Text {
                                        id: repoTag
                                        anchors.centerIn: parent
                                        text: modelData.repositoryName
                                        color: root.theme.infoText
                                        font.pixelSize: 10
                                        font.bold: true
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: modelData.filePath + ":" + modelData.lineNumber + ":" + modelData.column
                                    color: root.theme.accentCyan
                                    font.pixelSize: 11
                                    font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                                    elide: Text.ElideMiddle
                                }

                                FluxIconButton {
                                    iconName: "copy"
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 22
                                    iconSize: 12
                                    tooltipText: qsTr("Copy file:line:column")
                                    onClicked: if (root.codeSearchVm) root.codeSearchVm.copyMatchLocation(index)
                                }
                            }

                            Row {
                                Layout.fillWidth: true
                                clip: true

                                Text {
                                    text: modelData.prefix
                                    color: root.theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                                }

                                Rectangle {
                                    visible: modelData.matchText.length > 0
                                    color: root.theme.warningBg
                                    radius: 3
                                    implicitWidth: matchHitText.implicitWidth + 4
                                    implicitHeight: matchHitText.implicitHeight

                                    Text {
                                        id: matchHitText
                                        anchors.centerIn: parent
                                        text: modelData.matchText
                                        color: root.theme.warningText
                                        font.pixelSize: 11
                                        font.bold: true
                                        font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                                    }
                                }

                                Text {
                                    text: modelData.suffix
                                    color: root.theme.textSecondary
                                    font.pixelSize: 11
                                    font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                                }
                            }
                        }
                    }
                }

                Text {
                    anchors.centerIn: parent
                    visible: resultsList.count === 0 && Boolean(!root.codeSearchVm || !root.codeSearchVm.isSearching)
                    text: (root.codeSearchVm && root.codeSearchVm.hasReport)
                        ? qsTr("No matches found.")
                        : qsTr("Enter a search term and press Enter.")
                    color: root.theme.textMuted
                    font.pixelSize: 12
                }
            }
        }
    }

    footer: FluxModalFooter {
        footerHeight: 54
        horizontalMargin: 18

        Text {
            visible: Boolean(root.codeSearchVm && root.codeSearchVm.providerVersion.length > 0)
            text: root.codeSearchVm ? ("ripgrep v" + root.codeSearchVm.providerVersion) : ""
            color: root.theme.textMuted
            font.pixelSize: 11
            font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
        }

        Item { Layout.fillWidth: true }

        FluxActionButton {
            text: qsTr("Close")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            onClicked: root.close()
        }
    }
}
