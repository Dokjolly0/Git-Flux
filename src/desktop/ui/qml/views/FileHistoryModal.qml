import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

Dialog {
    id: fileHistoryModal
    readonly property FluxTheme theme: Theme

    property var branchManager: null
    property var allRepoFiles: []
    property var filteredRepoFiles: []

    signal fileSelected(string filePath)

    title: qsTr("File history")
    modal: true
    width: 580
    height: 480
    anchors.centerIn: Overlay.overlay

    function openModal() {
        // Asynchronous: the list fills in when `git ls-files` completes (onRepositoryFilesLoaded).
        allRepoFiles = [];
        fileHistorySearchField.text = "";
        applyFilter("");
        if (fileHistoryModal.branchManager) fileHistoryModal.branchManager.requestRepositoryFiles();
        open();
        fileHistorySearchField.forceActiveFocus();
    }

    Connections {
        target: fileHistoryModal.branchManager
        enabled: fileHistoryModal.visible

        function onRepositoryFilesLoaded(files) {
            fileHistoryModal.allRepoFiles = files || [];
            fileHistoryModal.applyFilter(fileHistorySearchField.text);
        }
    }

    function applyFilter(query) {
        const q = query.trim().toLowerCase();
        if (q === "") {
            filteredRepoFiles = allRepoFiles.slice(0, 200);
        } else {
            const res = [];
            for (let i = 0; i < allRepoFiles.length && res.length < 200; ++i) {
                const f = allRepoFiles[i];
                if (f.toLowerCase().indexOf(q) !== -1) {
                    res.push(f);
                }
            }
            filteredRepoFiles = res;
        }
        if (fileHistoryResultsList.count > 0) {
            fileHistoryResultsList.currentIndex = 0;
        } else {
            fileHistoryResultsList.currentIndex = -1;
        }
    }

    function confirmSelection() {
        let path = "";
        if (fileHistoryResultsList.currentIndex >= 0 && fileHistoryResultsList.currentIndex < filteredRepoFiles.length) {
            path = filteredRepoFiles[fileHistoryResultsList.currentIndex];
        } else if (fileHistorySearchField.text.trim().length > 0) {
            path = fileHistorySearchField.text.trim();
        }
        if (path !== "") {
            fileHistoryModal.fileSelected(path);
        }
    }

    background: FluxModalBackground {}

    header: FluxModalHeader {
        iconName: "history"
        titleText: qsTr("File history • %1").arg(FluxShortcuts.labels["history.fileHistory"])
        onCloseRequested: fileHistoryModal.close()
    }

    contentItem: ColumnLayout {
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            Text {
                text: qsTr("Select or search for a file to review its full commit history and view its diffs:")
                color: fileHistoryModal.theme.textMuted
                font.pixelSize: 11
                Layout.fillWidth: true
                elide: Text.ElideRight
            }
            Text {
                text: qsTr("%1 tracked files").arg((fileHistoryModal.allRepoFiles.length))
                color: fileHistoryModal.theme.textMuted
                font.pixelSize: 11
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 36
            radius: 6
            color: fileHistoryModal.theme.inputBg
            border.color: fileHistorySearchField.activeFocus ? fileHistoryModal.theme.accentCyan : fileHistoryModal.theme.border
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 8

                FluxIcon {
                    theme: fileHistoryModal.theme
                    name: "search"
                    size: 14
                    color: fileHistoryModal.theme.textMuted
                }

                FluxTextField {
                    id: fileHistorySearchField
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    implicitHeight: 34
                    leftPadding: 0
                    rightPadding: 0
                    backgroundColor: "transparent"
                    borderColor: "transparent"
                    focusBorderColor: "transparent"
                    borderWidth: 0
                    placeholderTextColor: fileHistoryModal.theme.textPlaceholder
                    placeholderText: qsTr("Search path or file name (e.g. main.cpp, src/core/...)...")

                    onTextChanged: fileHistoryModal.applyFilter(text)

                    Keys.onDownPressed: function (event) {
                        if (fileHistoryResultsList.currentIndex < fileHistoryModal.filteredRepoFiles.length - 1) {
                            fileHistoryResultsList.currentIndex++;
                            fileHistoryResultsList.positionViewAtIndex(fileHistoryResultsList.currentIndex, ListView.Contain);
                        }
                        event.accepted = true;
                    }

                    Keys.onUpPressed: function (event) {
                        if (fileHistoryResultsList.currentIndex > 0) {
                            fileHistoryResultsList.currentIndex--;
                            fileHistoryResultsList.positionViewAtIndex(fileHistoryResultsList.currentIndex, ListView.Contain);
                        }
                        event.accepted = true;
                    }

                    Keys.onReturnPressed: function (event) {
                        fileHistoryModal.confirmSelection();
                        event.accepted = true;
                    }
                    Keys.onEnterPressed: function (event) {
                        fileHistoryModal.confirmSelection();
                        event.accepted = true;
                    }
                    Keys.onEscapePressed: function (event) {
                        fileHistoryModal.close();
                        event.accepted = true;
                    }
                }

                FluxIconButton {
                    visible: fileHistorySearchField.text.length > 0
                    Layout.preferredWidth: 20
                    Layout.preferredHeight: 20
                    iconName: "close"
                    iconColor: fileHistoryModal.theme.textMuted
                    iconSize: 13
                    onClicked: fileHistorySearchField.text = ""
                }
            }
        }

        // Results List
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: 6
            color: fileHistoryModal.theme.canvas
            border.color: fileHistoryModal.theme.borderSubtle
            border.width: 1
            clip: true

            ListView {
                id: fileHistoryResultsList
                SmoothWheelScroller {}
                anchors.fill: parent
                anchors.margins: 4
                model: fileHistoryModal.filteredRepoFiles
                spacing: 2
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: FluxScrollBar {
                }

                delegate: Rectangle {
                    id: fileItemRect
                    required property var modelData
                    required property int index
                    width: fileHistoryResultsList.width - 8
                    height: 32
                    radius: 4
                    property bool isCurrent: fileHistoryResultsList.currentIndex === index
                    color: isCurrent ? fileHistoryModal.theme.infoBg : (fileItemMouse.containsMouse ? fileHistoryModal.theme.cardHover : "transparent")
                    border.color: isCurrent ? fileHistoryModal.theme.accentCyan : "transparent"
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        spacing: 8

                        FluxIcon {
                            theme: fileHistoryModal.theme
                            name: "file"
                            size: 14
                            color: fileHistoryModal.theme.textSecondary
                        }

                        // Directory prefix (dimmed)
                        Text {
                            text: UiUtils.getDirectory(fileItemRect.modelData)
                            color: fileHistoryModal.theme.textMuted
                            font.pixelSize: 11
                            elide: Text.ElideMiddle
                            Layout.maximumWidth: Math.floor(fileItemRect.width * 0.45)
                            visible: text !== ""
                        }

                        // Filename (highlighted)
                        Text {
                            text: UiUtils.getFilename(fileItemRect.modelData)
                            color: fileItemRect.isCurrent ? fileHistoryModal.theme.accentCyan : fileHistoryModal.theme.textPrimary
                            font.bold: true
                            font.pixelSize: 11
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }

                    MouseArea {
                        id: fileItemMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            fileHistoryResultsList.currentIndex = fileItemRect.index;
                            fileHistoryModal.confirmSelection();
                        }
                    }
                }

                Text {
                    anchors.centerIn: parent
                    text: qsTr("No files found")
                    color: fileHistoryModal.theme.textMuted
                    font.pixelSize: 12
                    visible: fileHistoryModal.filteredRepoFiles.length === 0
                }
            }
        }
    }

    footer: FluxModalFooter {
        footerHeight: 52
        buttonSpacing: 10

        Text {
            text: qsTr("Tip: use the ↑ ↓ keys to navigate and Enter to select")
            color: fileHistoryModal.theme.textMuted
            font.pixelSize: 10
        }

        Item {
            Layout.fillWidth: true
        }

        FluxActionButton {
            text: qsTr("Cancel")
            Layout.preferredHeight: 32
            onClicked: fileHistoryModal.close()
        }

        FluxActionButton {
            iconName: "history"
            text: qsTr("Show history")
            variant: "primary"
            fontBold: true
            Layout.preferredHeight: 32
            leftPadding: 16
            rightPadding: 16
            enabled: (fileHistoryResultsList.currentIndex >= 0 && fileHistoryResultsList.currentIndex < fileHistoryModal.filteredRepoFiles.length) || fileHistorySearchField.text.trim().length > 0
            onClicked: fileHistoryModal.confirmSelection()
        }
    }
}
