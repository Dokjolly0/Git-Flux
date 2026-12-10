import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

ColumnLayout {
    id: toolbar

    required property FluxTheme theme
    property var sessionVm: null
    property bool isWipSelected: false
    property bool isMultiSelectMode: false
    property string multiSelectViewMode: "total"
    property int totalFilesCount: 0
    property int modifiedFilesCount: 0
    property int addedFilesCount: 0
    property int deletedFilesCount: 0
    property int renamedFilesCount: 0
    property string fileCategoryFilter: "all"
    property string fileViewMode: "path"
    property string fileSortOrder: "name_asc"
    property bool hasCollapsedFolders: false
    property bool hasTreeItems: false
    property string fileSearchQuery: ""

    signal categoryFilterSelected(string categoryCode)
    signal fileViewModeSelected(string mode)
    signal expandAllRequested()
    signal collapseAllRequested()
    signal sortCycleRequested()
    signal fileSearchQueryEdited(string query)

    spacing: 12

    component FileCategoryChip: Rectangle {
        property string categoryCode: "M"
        property string iconName: "file-modified" // the FluxIcons catalog
        property string suffixText: ""
        property int count: 0
        property color activeBgColor: toolbar.theme.warningBg
        property color activeBorderColor: toolbar.theme.warning
        property color idleBorderColor: Qt.alpha(toolbar.theme.warning, 0.4)
        property color labelColor: toolbar.theme.warningText

        visible: count > 0
        height: 24
        implicitWidth: chipRow.implicitWidth + 14
        radius: 4
        color: toolbar.fileCategoryFilter === categoryCode ? activeBgColor : toolbar.theme.canvas
        border.color: toolbar.fileCategoryFilter === categoryCode ? activeBorderColor : idleBorderColor
        border.width: 1

        RowLayout {
            id: chipRow
            anchors.centerIn: parent
            spacing: 4
            FluxIcon {
                Layout.alignment: Qt.AlignVCenter
                name: iconName
                size: 13
                color: labelColor
            }
            Text {
                text: count + " " + suffixText
                color: labelColor
                font.bold: true
                font.pixelSize: 11
            }
        }

        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: toolbar.categoryFilterSelected(toolbar.fileCategoryFilter === categoryCode ? "all" : categoryCode)
        }
    }

    // RIGA 1: STATISTICHE E TIPOLOGIE FILE MODIFICATI
    Flow {
        Layout.fillWidth: true
        spacing: 6

        Rectangle {
            height: 24
            implicitWidth: totalChipRow.implicitWidth + 14
            radius: 4
            color: toolbar.fileCategoryFilter === "all" ? toolbar.theme.cardHover : toolbar.theme.canvas
            border.color: toolbar.fileCategoryFilter === "all" ? toolbar.theme.accentCyan : toolbar.theme.borderHighlight
            border.width: 1

            RowLayout {
                id: totalChipRow
                anchors.centerIn: parent
                spacing: 5
                FluxIcon {
                    Layout.alignment: Qt.AlignVCenter
                    theme: toolbar.theme
                    name: "folder"
                    size: 13
                    color: toolbar.theme.textSecondary
                }
                Text {
                    text: qsTr("%1 files").arg(toolbar.totalFilesCount)
                    color: toolbar.fileCategoryFilter === "all" ? toolbar.theme.textPrimary : toolbar.theme.textMuted
                    font.bold: true
                    font.pixelSize: 11
                }
            }

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: toolbar.categoryFilterSelected("all")
            }
        }

        FileCategoryChip {
            categoryCode: "M"
            iconName: "file-modified"
            suffixText: "mod"
            count: toolbar.modifiedFilesCount
            activeBgColor: toolbar.theme.warningBg
            activeBorderColor: toolbar.theme.warning
            idleBorderColor: Qt.alpha(toolbar.theme.warning, 0.4)
            labelColor: toolbar.theme.warningText
        }

        FileCategoryChip {
            categoryCode: "A"
            iconName: "file-added"
            suffixText: qsTr("new")
            count: toolbar.addedFilesCount
            activeBgColor: toolbar.theme.successBg
            activeBorderColor: toolbar.theme.accentTeal
            idleBorderColor: Qt.alpha(toolbar.theme.success, 0.4)
            labelColor: toolbar.theme.accentTeal
        }

        FileCategoryChip {
            categoryCode: "D"
            iconName: "file-deleted"
            suffixText: "del"
            count: toolbar.deletedFilesCount
            activeBgColor: toolbar.theme.dangerBg
            activeBorderColor: toolbar.theme.danger
            idleBorderColor: Qt.alpha(toolbar.theme.danger, 0.4)
            labelColor: toolbar.theme.danger
        }

        FileCategoryChip {
            categoryCode: "R"
            iconName: "renamed"
            suffixText: qsTr("renamed")
            count: toolbar.renamedFilesCount
            activeBgColor: toolbar.theme.infoBg
            activeBorderColor: toolbar.theme.accentCyan
            idleBorderColor: Qt.alpha(toolbar.theme.info, 0.4)
            labelColor: toolbar.theme.accentCyan
        }
    }

    // RIGA 2: MODALITÀ DI VISUALIZZAZIONE E CONTROLLI
    RowLayout {
        visible: !(toolbar.isMultiSelectMode && toolbar.multiSelectViewMode === "by_commit")
        Layout.fillWidth: true
        spacing: 8

        Rectangle {
            Layout.preferredHeight: 24
            Layout.preferredWidth: 140
            radius: 4
            color: toolbar.theme.canvas
            border.color: toolbar.theme.borderHighlight

            RowLayout {
                anchors.fill: parent
                spacing: 0

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 4
                    color: toolbar.fileViewMode === "path" ? toolbar.theme.accentBlue : (pathTabMouse.containsMouse ? toolbar.theme.cardHover : "transparent")
                    Text {
                        anchors.centerIn: parent
                        text: "Path"
                        color: toolbar.fileViewMode === "path" ? toolbar.theme.selectionText : toolbar.theme.textMuted
                        font.pixelSize: 11
                        font.bold: toolbar.fileViewMode === "path"
                    }
                    MouseArea {
                        id: pathTabMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: toolbar.fileViewModeSelected("path")
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 4
                    color: toolbar.fileViewMode === "tree" ? toolbar.theme.accentBlue : (treeTabMouse.containsMouse ? toolbar.theme.cardHover : "transparent")
                    Text {
                        anchors.centerIn: parent
                        text: qsTr("Tree")
                        color: toolbar.fileViewMode === "tree" ? toolbar.theme.selectionText : toolbar.theme.textMuted
                        font.pixelSize: 11
                        font.bold: toolbar.fileViewMode === "tree"
                    }
                    MouseArea {
                        id: treeTabMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: toolbar.fileViewModeSelected("tree")
                    }
                }
            }
        }

        Item {
            Layout.fillWidth: true
        }

        // WIP Action: Discard All Changes
        Rectangle {
            objectName: "discardAllPill"
            visible: toolbar.isWipSelected && (toolbar.sessionVm && toolbar.sessionVm.workingTree && !toolbar.sessionVm.workingTree.isClean)
            Layout.preferredHeight: 24
            implicitWidth: discardAllText.implicitWidth + 14
            radius: 4
            color: discardAllMouse.containsMouse ? toolbar.theme.danger : toolbar.theme.dangerBg
            border.color: toolbar.theme.danger
            border.width: 1

            Text {
                id: discardAllText
                objectName: "discardAllText"
                anchors.centerIn: parent
                text: qsTr("Discard All")
                color: discardAllMouse.containsMouse
                    ? toolbar.theme.readableOn(toolbar.theme.selectionText, toolbar.theme.danger)
                    : toolbar.theme.dangerText
                font.pixelSize: 10
                font.bold: true
            }

            MouseArea {
                id: discardAllMouse
                objectName: "discardAllMouse"
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                ToolTip.visible: containsMouse
                ToolTip.text: qsTr("Discard all local changes (restore all files)")
                onClicked: {
                    if (toolbar.sessionVm && toolbar.sessionVm.workingTree) {
                        toolbar.sessionVm.workingTree.discardAll(toolbar.sessionVm.activeRepoPath);
                    }
                }
            }
        }

        // Tree mode only: Expand/Collapse All toggle
        Rectangle {
            visible: toolbar.fileViewMode === "tree" && toolbar.hasTreeItems
            Layout.preferredHeight: 24
            implicitWidth: expText.implicitWidth + 14
            radius: 4
            color: expMouse.containsMouse ? toolbar.theme.cardHover : toolbar.theme.canvas
            border.color: toolbar.theme.borderHighlight
            border.width: 1

            Text {
                id: expText
                anchors.centerIn: parent
                text: toolbar.hasCollapsedFolders ? qsTr("Expand") : qsTr("Collapse")
                color: toolbar.theme.textMuted
                font.pixelSize: 10
                font.bold: true
            }

            MouseArea {
                id: expMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (toolbar.hasCollapsedFolders) {
                        toolbar.expandAllRequested();
                    } else {
                        toolbar.collapseAllRequested();
                    }
                }
            }
        }

        // Sort button
        Rectangle {
            Layout.preferredHeight: 24
            implicitWidth: sortText.implicitWidth + 14
            radius: 4
            color: sortMouse.containsMouse ? toolbar.theme.cardHover : toolbar.theme.canvas
            border.color: toolbar.fileSortOrder !== "git" ? toolbar.theme.accentCyan : toolbar.theme.borderHighlight
            border.width: 1

            Text {
                id: sortText
                anchors.centerIn: parent
                text: {
                    if (toolbar.fileSortOrder === "name_asc") return "A-Z";
                    if (toolbar.fileSortOrder === "name_desc") return "Z-A";
                    return "Git";
                }
                color: toolbar.fileSortOrder !== "git" ? toolbar.theme.accentCyan : toolbar.theme.textMuted
                font.pixelSize: 10
                font.bold: true
            }

            MouseArea {
                id: sortMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: toolbar.sortCycleRequested()
            }
        }
    }

    // Quick Search Bar for Modified Files
    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 30
        radius: 5
        color: toolbar.theme.inputBg
        border.color: fileSearchInput.activeFocus ? toolbar.theme.accentCyan : toolbar.theme.borderHighlight
        border.width: 1

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            spacing: 6

            FluxIcon {
                theme: toolbar.theme
                name: "search"
                size: 13
                color: toolbar.theme.textMuted
            }

            TextInput {
                id: fileSearchInput
                Layout.fillWidth: true
                Layout.fillHeight: true
                verticalAlignment: TextInput.AlignVCenter
                color: toolbar.theme.textPrimary
                font.pixelSize: 11
                clip: true
                selectByMouse: true
                text: toolbar.fileSearchQuery
                onTextChanged: toolbar.fileSearchQueryEdited(text)

                // Escape clears the filter; on an empty field it goes on to the panel (closes the diff).
                // Emit fileSearchQueryEdited("") without assigning .text directly so the binding
                // `text: toolbar.fileSearchQuery` stays intact.
                Keys.onEscapePressed: function (event) {
                    const hadText = fileSearchInput.text.length > 0;
                    if (hadText) {
                        toolbar.fileSearchQueryEdited("");
                    }
                    event.accepted = hadText;
                }

                Text {
                    text: qsTr("Filter changed files...")
                    color: toolbar.theme.textMuted
                    font.pixelSize: 11
                    visible: fileSearchInput.text === "" && !fileSearchInput.activeFocus
                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            Rectangle {
                Layout.preferredWidth: 16
                Layout.preferredHeight: 16
                radius: 8
                color: clearSearchMouse.containsMouse ? toolbar.theme.borderHighlight : "transparent"
                visible: fileSearchInput.text !== ""

                FluxIcon {
                    anchors.centerIn: parent
                    theme: toolbar.theme
                    name: "close"
                    size: 12
                    color: toolbar.theme.textMuted
                }

                MouseArea {
                    id: clearSearchMouse
                    objectName: "clearFileSearchMouse"
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: toolbar.fileSearchQueryEdited("")
                }
            }
        }
    }
}
