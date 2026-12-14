import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

ColumnLayout {
    id: searchHeader

    required property FluxTheme theme
    property Item dockHost: null
    property var branchManager: null
    property bool isMultiSelectMode: false

    readonly property int filterTextLength: commitFilterInput.text.length

    signal openFileHistoryRequested()
    signal clearFileHistoryRequested()
    signal clearLineHistoryRequested()
    signal createBranchRequested(string startPoint)
    signal escapePressedRequested()

    spacing: 0

    function clearFilterText() {
        commitFilterInput.text = "";
        if (searchHeader.branchManager && searchHeader.branchManager.commitHistory) {
            searchHeader.branchManager.commitHistory.searchFilter = "";
        }
    }

    function focusSearch() {
        commitFilterInput.forceActiveFocus();
        commitFilterInput.selectAll();
        Qt.callLater(function () {
            commitFilterInput.forceActiveFocus();
            commitFilterInput.selectAll();
        });
    }

    // Commit Search & Filter Bar
    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 36
        color: commitFilterInput.activeFocus ? searchHeader.theme.surfaceElevated : searchHeader.theme.surface
        border.color: commitFilterInput.activeFocus ? searchHeader.theme.accentCyan : searchHeader.theme.border
        border.width: commitFilterInput.activeFocus ? 1.5 : 1

        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.IBeamCursor
            onClicked: searchHeader.focusSearch()
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            spacing: 8
            z: 1

            FluxDockGrip {
                dockHost: searchHeader.dockHost
                panelId: "graph"
                Layout.preferredWidth: 22
                Layout.preferredHeight: 26
            }

            FluxIcon {
                theme: searchHeader.theme
                name: "search"
                size: 14
                color: commitFilterInput.activeFocus ? searchHeader.theme.accentCyan : searchHeader.theme.textMuted
            }

            FluxTextField {
                id: commitFilterInput
                Layout.fillWidth: true
                Layout.preferredHeight: 28
                implicitHeight: 28
                leftPadding: 0
                rightPadding: 0
                backgroundColor: "transparent"
                borderColor: "transparent"
                focusBorderColor: "transparent"
                borderWidth: 0
                placeholderText: qsTr("Filter by message, author or commit hash... (%1)").arg(FluxShortcuts.labels["history.search"])
                placeholderTextColor: searchHeader.theme.textPlaceholder
                onTextChanged: {
                    if (searchHeader.branchManager && searchHeader.branchManager.commitHistory) {
                        searchHeader.branchManager.commitHistory.searchFilter = text;
                    }
                }
                // Escape clears the search; on an empty field it goes on to the panel
                // (closes the diff, or leaves the file history).
                Keys.onEscapePressed: function (event) {
                    const hadText = text.length > 0;
                    text = "";
                    if (searchHeader.branchManager && searchHeader.branchManager.commitHistory) {
                        searchHeader.branchManager.commitHistory.searchFilter = "";
                    }
                    searchHeader.escapePressedRequested();
                    event.accepted = hadText;
                }
            }

            // Filter shortcut hint badge
            Rectangle {
                visible: commitFilterInput.text.length === 0 && !commitFilterInput.activeFocus
                Layout.preferredHeight: 18
                Layout.preferredWidth: ctrlFBadgeText.implicitWidth + 8
                color: searchHeader.theme.cardHover
                radius: 3
                border.color: searchHeader.theme.borderHighlight
                border.width: 1

                Text {
                    id: ctrlFBadgeText
                    anchors.centerIn: parent
                    text: FluxShortcuts.labels["history.search"]
                    color: searchHeader.theme.textMuted
                    font.pixelSize: 9
                    font.bold: true
                }
            }

            FluxIconButton {
                visible: commitFilterInput.text.length > 0
                Layout.preferredWidth: 20
                Layout.preferredHeight: 20
                iconName: "close"
                iconColor: searchHeader.theme.textMuted
                iconSize: 13
                onClicked: commitFilterInput.text = ""
            }

            // Filter Counter Badge
            Rectangle {
                visible: searchHeader.branchManager && searchHeader.branchManager.commitHistory && searchHeader.branchManager.commitHistory.searchFilter.length > 0
                Layout.preferredHeight: 20
                Layout.preferredWidth: filterCountText.implicitWidth + 12
                color: searchHeader.theme.cardHover
                radius: 10
                border.color: searchHeader.theme.accentCyan
                border.width: 1

                Text {
                    id: filterCountText
                    anchors.centerIn: parent
                    text: (searchHeader.branchManager && searchHeader.branchManager.commitHistory)
                        ? (searchHeader.branchManager.commitHistory.filteredCommitsCount + " / " + searchHeader.branchManager.commitHistory.totalCommitsCount)
                        : ""
                    color: searchHeader.theme.accentCyan
                    font.pixelSize: 11
                    font.bold: true
                }
            }

            // File History Button
            FluxActionButton {
                readonly property bool isHistoryActive: Boolean(searchHeader.branchManager && searchHeader.branchManager.fileHistoryPath !== "")
                Layout.preferredHeight: 24
                horizontalPadding: 8
                contentSpacing: 4
                cornerRadius: 4
                fontPixelSize: 10
                fontBold: isHistoryActive
                iconName: "history"
                iconSize: 13
                text: isHistoryActive ? qsTr("History active") : qsTr("File history (%1)").arg(FluxShortcuts.labels["history.fileHistory"])
                baseColor: isHistoryActive ? searchHeader.theme.infoBg : searchHeader.theme.cardHover
                hoverColor: searchHeader.theme.borderHighlight
                baseBorderColor: isHistoryActive ? searchHeader.theme.accentCyan : searchHeader.theme.borderHighlight
                textColor: isHistoryActive ? searchHeader.theme.accentCyan : searchHeader.theme.textMuted
                onClicked: searchHeader.openFileHistoryRequested()
            }
        }
    }

    // File History Active Banner
    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 36
        visible: searchHeader.branchManager && searchHeader.branchManager.fileHistoryPath !== ""
        color: searchHeader.theme.infoBg
        border.color: searchHeader.theme.accentCyan
        border.width: 1

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            spacing: 8

            FluxIcon {
                theme: searchHeader.theme
                name: "file-text"
                size: 14
                color: searchHeader.theme.accentCyan
            }
            Text {
                text: qsTr("File history:")
                color: searchHeader.theme.textMuted
                font.pixelSize: 11
            }
            Text {
                text: searchHeader.branchManager ? searchHeader.branchManager.fileHistoryPath : ""
                color: searchHeader.theme.accentCyan
                font.bold: true
                font.pixelSize: 11
                elide: Text.ElideMiddle
                Layout.maximumWidth: searchHeader.width * 0.35
            }
            Text {
                text: qsTr("(%1 commits found)").arg((searchHeader.branchManager && searchHeader.branchManager.commitHistory ? searchHeader.branchManager.commitHistory.totalCommitsCount : 0))
                color: searchHeader.theme.textMuted
                font.pixelSize: 10
            }
            Item {
                Layout.fillWidth: true
            }
            FluxActionButton {
                Layout.preferredHeight: 22
                horizontalPadding: 8
                contentSpacing: 4
                cornerRadius: 3
                fontPixelSize: 10
                iconName: "close"
                iconColor: searchHeader.theme.danger
                iconSize: 12
                text: qsTr("Close file history")
                baseColor: searchHeader.theme.cardHover
                hoverColor: searchHeader.theme.borderHighlight
                baseBorderColor: searchHeader.theme.borderHighlight
                textColor: searchHeader.theme.textPrimary
                onClicked: searchHeader.clearFileHistoryRequested()
            }
        }
    }

    // Line history banner (two slim rows: it also fits the narrow diff sidebar)
    Rectangle {
        objectName: "lineHistoryBanner"
        readonly property bool active: Boolean(searchHeader.branchManager && searchHeader.branchManager.lineHistoryActive)
        Layout.fillWidth: true
        Layout.preferredHeight: visible ? lineHistoryColumn.implicitHeight + 12 : 0
        visible: active
        color: searchHeader.theme.infoBg
        border.color: searchHeader.theme.accentCyan
        border.width: 1

        ColumnLayout {
            id: lineHistoryColumn
            anchors.fill: parent
            anchors.margins: 6
            anchors.leftMargin: 12
            spacing: 6

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                FluxIcon {
                    theme: searchHeader.theme
                    name: "history"
                    size: 14
                    color: searchHeader.theme.accentCyan
                }
                Text {
                    Layout.fillWidth: true
                    text: searchHeader.branchManager
                        ? qsTr("%1 · lines %2–%3").arg(searchHeader.branchManager.lineHistoryPath)
                            .arg(searchHeader.branchManager.lineHistoryStartLine)
                            .arg(searchHeader.branchManager.lineHistoryEndLine)
                        : ""
                    color: searchHeader.theme.accentCyan
                    font.bold: true
                    font.pixelSize: 11
                    elide: Text.ElideMiddle
                }
                FluxIconButton {
                    theme: searchHeader.theme
                    Layout.preferredWidth: 22
                    Layout.preferredHeight: 22
                    iconName: "close"
                    iconSize: 12
                    tooltipText: qsTr("Close the history of the selection (Esc)")
                    onClicked: searchHeader.clearLineHistoryRequested()
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                FluxSegmentedControl {
                    objectName: "lineHistoryScopeControl"
                    options: [
                        { value: "block", label: qsTr("Only these lines") },
                        { value: "file", label: qsTr("All file commits") }
                    ]
                    currentValue: (searchHeader.branchManager && searchHeader.branchManager.lineHistoryShowAll) ? "file" : "block"
                    onActivated: function (value) {
                        if (searchHeader.branchManager) searchHeader.branchManager.setLineHistoryShowAll(value === "file");
                    }
                }
                Text {
                    Layout.fillWidth: true
                    text: qsTr("(%1 commits found)").arg((searchHeader.branchManager && searchHeader.branchManager.commitHistory)
                        ? searchHeader.branchManager.commitHistory.totalCommitsCount : 0)
                    color: searchHeader.theme.textMuted
                    font.pixelSize: 10
                    elide: Text.ElideRight
                }
            }
        }
    }

    // Detached HEAD warning banner
    Rectangle {
        visible: searchHeader.branchManager !== null && searchHeader.branchManager.isDetached
        Layout.fillWidth: true
        Layout.preferredHeight: visible ? 40 : 0
        color: searchHeader.theme.warningBg
        border.color: searchHeader.theme.warning
        border.width: 1

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            spacing: 10

            FluxIcon {
                theme: searchHeader.theme
                name: "warning"
                size: 18
                color: searchHeader.theme.warning
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0

                Text {
                    text: qsTr("HEAD detached: you are not on any branch")
                    color: searchHeader.theme.warningText
                    font.pixelSize: 12
                    font.bold: true
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                Text {
                    text: qsTr("Commits made here do not belong to any branch and will be lost on the next checkout. Create a branch or switch to an existing one.")
                    color: searchHeader.theme.textSecondary
                    font.pixelSize: 10
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }

            Rectangle {
                visible: !searchHeader.isMultiSelectMode
                Layout.preferredHeight: 24
                implicitWidth: detachedCreateText.implicitWidth + 18
                radius: 4
                color: detachedCreateMouse.containsMouse ? Qt.alpha(searchHeader.theme.warning, 0.35) : searchHeader.theme.warningBg
                border.color: searchHeader.theme.warning
                border.width: 1

                Text {
                    id: detachedCreateText
                    anchors.centerIn: parent
                    text: qsTr("Create branch here")
                    color: searchHeader.theme.warningText
                    font.pixelSize: 11
                    font.bold: true
                }

                MouseArea {
                    id: detachedCreateMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    ToolTip.visible: containsMouse
                    ToolTip.text: qsTr("Create a branch on the current commit and switch to it")
                    onClicked: searchHeader.createBranchRequested("HEAD")
                }
            }
        }
    }
}
