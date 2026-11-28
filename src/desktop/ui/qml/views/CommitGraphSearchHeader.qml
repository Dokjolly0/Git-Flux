import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../themes"

ColumnLayout {
    id: searchHeader

    required property FluxTheme theme
    property var branchManager: null
    property bool isMultiSelectMode: false

    readonly property int filterTextLength: commitFilterInput.text.length

    signal openFileHistoryRequested()
    signal clearFileHistoryRequested()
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

            Text {
                text: "🔍"
                font.pixelSize: 12
                color: commitFilterInput.activeFocus ? searchHeader.theme.accentCyan : searchHeader.theme.textMuted
            }

            TextField {
                id: commitFilterInput
                Layout.fillWidth: true
                Layout.preferredHeight: 28
                placeholderText: "Filtra per messaggio, autore o hash commit... (Ctrl+F)"
                placeholderTextColor: searchHeader.theme.textPlaceholder
                color: searchHeader.theme.textPrimary
                font.pixelSize: 12
                selectByMouse: true
                background: Rectangle {
                    color: "transparent"
                }
                onTextChanged: {
                    if (searchHeader.branchManager && searchHeader.branchManager.commitHistory) {
                        searchHeader.branchManager.commitHistory.searchFilter = text;
                    }
                }
                Keys.onEscapePressed: {
                    text = "";
                    if (searchHeader.branchManager && searchHeader.branchManager.commitHistory) {
                        searchHeader.branchManager.commitHistory.searchFilter = "";
                    }
                    searchHeader.escapePressedRequested();
                }
            }

            // Ctrl+F hint badge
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
                    text: "Ctrl+F"
                    color: searchHeader.theme.textMuted
                    font.pixelSize: 9
                    font.bold: true
                }
            }

            Button {
                visible: commitFilterInput.text.length > 0
                text: "✕"
                flat: true
                onClicked: commitFilterInput.text = ""
                contentItem: Text {
                    text: "✕"
                    color: searchHeader.theme.textMuted
                    font.pixelSize: 11
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                background: Item {}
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

            // File History (Ctrl+H) Button
            Button {
                Layout.preferredHeight: 24
                background: Rectangle {
                    color: parent.hovered ? searchHeader.theme.borderHighlight : ((searchHeader.branchManager && searchHeader.branchManager.fileHistoryPath !== "") ? searchHeader.theme.infoBg : searchHeader.theme.cardHover)
                    radius: 4
                    border.color: (searchHeader.branchManager && searchHeader.branchManager.fileHistoryPath !== "") ? searchHeader.theme.accentCyan : searchHeader.theme.borderHighlight
                    border.width: 1
                }
                contentItem: RowLayout {
                    spacing: 4
                    Text {
                        text: "📄"; font.pixelSize: 10
                    }
                    Text {
                        text: (searchHeader.branchManager && searchHeader.branchManager.fileHistoryPath !== "") ? "Cronologia attiva" : "Cronologia file (Ctrl+H)"
                        color: (searchHeader.branchManager && searchHeader.branchManager.fileHistoryPath !== "") ? searchHeader.theme.accentCyan : searchHeader.theme.textMuted
                        font.pixelSize: 10
                        font.bold: (searchHeader.branchManager && searchHeader.branchManager.fileHistoryPath !== "")
                    }
                }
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

            Text {
                text: "📄"; font.pixelSize: 12
            }
            Text {
                text: "Cronologia file:"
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
                text: "(" + (searchHeader.branchManager && searchHeader.branchManager.commitHistory ? searchHeader.branchManager.commitHistory.totalCommitsCount : 0) + " commit trovati)"
                color: searchHeader.theme.textMuted
                font.pixelSize: 10
            }
            Item {
                Layout.fillWidth: true
            }
            Button {
                Layout.preferredHeight: 22
                background: Rectangle {
                    color: parent.hovered ? searchHeader.theme.borderHighlight : searchHeader.theme.cardHover
                    radius: 3
                    border.color: searchHeader.theme.borderHighlight
                    border.width: 1
                }
                contentItem: RowLayout {
                    spacing: 4
                    Text {
                        text: "✕"; color: searchHeader.theme.danger; font.bold: true; font.pixelSize: 10
                    }
                    Text {
                        text: "Chiudi cronologia file"; color: searchHeader.theme.textPrimary; font.pixelSize: 10
                    }
                }
                onClicked: searchHeader.clearFileHistoryRequested()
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

            Text {
                text: "⚠"
                color: searchHeader.theme.warning
                font.pixelSize: 16
                font.bold: true
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0

                Text {
                    text: "HEAD detached: non sei su nessun branch"
                    color: searchHeader.theme.warningText
                    font.pixelSize: 12
                    font.bold: true
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                Text {
                    text: "I commit fatti qui non appartengono a nessun branch e andranno persi al prossimo checkout. Crea un branch o passa a uno esistente."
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
                    text: "🌿 Crea branch qui"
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
                    ToolTip.text: "Crea un branch sul commit attuale e passa a quel branch"
                    onClicked: searchHeader.createBranchRequested("HEAD")
                }
            }
        }
    }
}
