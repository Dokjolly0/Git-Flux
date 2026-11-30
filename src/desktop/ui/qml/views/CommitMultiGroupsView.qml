import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"
import "FluxUiUtils.js" as UiUtils

ListView {
    id: groupsList

    required property FluxTheme theme
    property var groups: []
    property var collapsedMultiCommitShas: ({})
    property bool isDiffOpen: false
    property var selectedFile: null
    property string activeDiffCommitSha: ""
    property string fileCategoryFilter: "all"
    property string fileSearchQuery: ""

    signal toggleGroupCollapsedRequested(string commitSha)
    signal openMultiCommitFileDiffRequested(var file, string commitSha)

    clip: true
    spacing: 8
    model: groupsList.groups
    boundsBehavior: Flickable.StopAtBounds
    SmoothWheelScroller {}
    ScrollBar.vertical: FluxScrollBar {}

    delegate: Rectangle {
        id: groupCard
        required property var modelData
        readonly property var visibleGroupFiles: UiUtils.filterFiles(
            groupCard.modelData.files,
            groupsList.fileCategoryFilter,
            groupsList.fileSearchQuery)
        readonly property bool isCollapsed: Boolean(groupsList.collapsedMultiCommitShas[groupCard.modelData.sha])
        width: groupsList.width
        height: groupCardCol.implicitHeight + 12
        radius: 6
        color: groupsList.theme.surface
        border.color: groupsList.theme.borderSubtle
        border.width: 1

        ColumnLayout {
            id: groupCardCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 6
            spacing: 4

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 30
                radius: 4
                color: groupHeaderMa.containsMouse ? groupsList.theme.cardHover : groupsList.theme.surfaceElevated

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 6

                    FluxIcon {
                        theme: groupsList.theme
                        name: groupCard.isCollapsed ? "chevron-right" : "chevron-down"
                        size: 13
                        color: groupsList.theme.textMuted
                    }
                    Rectangle {
                        Layout.preferredHeight: 18
                        implicitWidth: grpShaTxt.implicitWidth + 10
                        radius: 4
                        color: groupsList.theme.infoBg
                        Text {
                            id: grpShaTxt
                            anchors.centerIn: parent
                            text: groupCard.modelData.shortSha || ""
                            color: groupsList.theme.accentCyan
                            font.family: "monospace"
                            font.pixelSize: 10
                            font.bold: true
                        }
                    }
                    Text {
                        text: groupCard.modelData.subject || ""
                        color: groupsList.theme.textPrimary
                        font.pixelSize: 11
                        font.bold: true
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Text {
                        text: qsTr("%1 files").arg(groupCard.visibleGroupFiles.length)
                        color: groupsList.theme.textMuted
                        font.pixelSize: 10
                    }
                    Text {
                        text: "+" + (groupCard.modelData.totalAdditions || 0)
                        color: groupsList.theme.accentTeal
                        font.pixelSize: 10
                        font.bold: true
                        visible: (groupCard.modelData.totalAdditions || 0) > 0
                    }
                    Text {
                        text: "-" + (groupCard.modelData.totalDeletions || 0)
                        color: groupsList.theme.danger
                        font.pixelSize: 10
                        font.bold: true
                        visible: (groupCard.modelData.totalDeletions || 0) > 0
                    }
                }

                MouseArea {
                    id: groupHeaderMa
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    ToolTip.visible: containsMouse
                    ToolTip.delay: 300
                    ToolTip.text: (groupCard.modelData.shortSha || "") + " — " + (groupCard.modelData.subject || "") +
                                  (groupCard.modelData.authorName ? (qsTr("\nAuthor: %1").arg(groupCard.modelData.authorName)) : "")
                    onClicked: groupsList.toggleGroupCollapsedRequested(groupCard.modelData.sha)
                }
            }

            Repeater {
                model: groupCard.isCollapsed ? [] : groupCard.visibleGroupFiles

                delegate: Rectangle {
                    id: grpFileRow
                    required property var modelData
                    readonly property bool isSelectedHere: Boolean(
                        groupsList.isDiffOpen && groupsList.selectedFile &&
                        groupsList.selectedFile.path === grpFileRow.modelData.path &&
                        groupsList.activeDiffCommitSha === groupCard.modelData.sha)
                    Layout.fillWidth: true
                    Layout.preferredHeight: 26
                    radius: 4
                    color: grpFileRow.isSelectedHere ? groupsList.theme.infoBg : (grpFileMa.containsMouse ? groupsList.theme.cardHover : "transparent")

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 16
                        anchors.rightMargin: 8
                        spacing: 6

                        Rectangle {
                            Layout.preferredWidth: 16
                            Layout.preferredHeight: 16
                            radius: 3
                            color: {
                                const st = (grpFileRow.modelData.status || "M");
                                if (st === "A" || st === "C") return groupsList.theme.successBg;
                                if (st === "D") return groupsList.theme.dangerBg;
                                if (st === "R") return groupsList.theme.infoBg;
                                return groupsList.theme.warningBg;
                            }
                            Text {
                                anchors.centerIn: parent
                                text: grpFileRow.modelData.status || "M"
                                color: {
                                    const st = (grpFileRow.modelData.status || "M");
                                    if (st === "A" || st === "C") return groupsList.theme.accentTeal;
                                    if (st === "D") return groupsList.theme.danger;
                                    if (st === "R") return groupsList.theme.accentCyan;
                                    return groupsList.theme.warning;
                                }
                                font.pixelSize: 9
                                font.bold: true
                            }
                        }

                        Text {
                            text: UiUtils.getDirectory(grpFileRow.modelData.path)
                            color: groupsList.theme.textMuted
                            font.pixelSize: 10
                            elide: Text.ElideMiddle
                            Layout.maximumWidth: Math.max(40, Math.floor(grpFileRow.width * 0.38))
                            visible: text !== ""
                        }

                        Text {
                            text: UiUtils.getFilename(grpFileRow.modelData.path)
                            color: grpFileRow.isSelectedHere ? groupsList.theme.accentCyan : groupsList.theme.textSecondary
                            font.pixelSize: 11
                            font.bold: true
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }

                        Text {
                            text: "+" + (grpFileRow.modelData.additions || 0)
                            color: groupsList.theme.accentTeal
                            font.pixelSize: 10
                            font.bold: true
                            visible: (grpFileRow.modelData.additions || 0) > 0
                        }

                        Text {
                            text: "-" + (grpFileRow.modelData.deletions || 0)
                            color: groupsList.theme.danger
                            font.pixelSize: 10
                            font.bold: true
                            visible: (grpFileRow.modelData.deletions || 0) > 0
                        }
                    }

                    MouseArea {
                        id: grpFileMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: groupsList.openMultiCommitFileDiffRequested(grpFileRow.modelData, groupCard.modelData.sha)
                    }
                }
            }

            Text {
                visible: !groupCard.isCollapsed && groupCard.visibleGroupFiles.length === 0
                text: qsTr("No files matching the filter")
                color: groupsList.theme.textMuted
                font.pixelSize: 10
                Layout.leftMargin: 16
            }
        }
    }
}
