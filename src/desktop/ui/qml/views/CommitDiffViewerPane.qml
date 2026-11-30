import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

ColumnLayout {
    id: diffPane

    required property FluxTheme theme
    property var sessionVm: null
    property var branchManager: null
    property bool isMultiSelectMode: false
    property var selectedFile: null
    property string activeDiffCommitSha: ""
    property var activeDiffFileCommits: []

    signal openMultiCommitFileDiffRequested(var file, string specificCommitSha)
    signal backRequested()

    spacing: 0

    Rectangle {
        visible: diffPane.isMultiSelectMode && diffPane.selectedFile !== null &&
                 (diffPane.activeDiffFileCommits.length > 0 || (diffPane.branchManager && diffPane.branchManager.isMultiSelectContiguousRange))
        Layout.fillWidth: true
        Layout.preferredHeight: 36
        color: diffPane.theme.surface
        border.color: diffPane.theme.borderSubtle
        border.width: 1

        Flickable {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            contentWidth: diffCommitChipsRow.implicitWidth
            contentHeight: height
            clip: true
            flickableDirection: Flickable.HorizontalFlick

            Row {
                id: diffCommitChipsRow
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Compare:")
                    color: diffPane.theme.textMuted
                    font.pixelSize: 11
                    font.bold: true
                }

                Rectangle {
                    visible: Boolean(diffPane.branchManager && diffPane.branchManager.isMultiSelectContiguousRange)
                    height: 24
                    width: totalDiffChipText.implicitWidth + 16
                    radius: 12
                    color: diffPane.activeDiffCommitSha === "" ? diffPane.theme.infoBg : (totalDiffChipMa.containsMouse ? diffPane.theme.cardHover : diffPane.theme.surfaceElevated)
                    border.color: diffPane.activeDiffCommitSha === "" ? diffPane.theme.accentCyan : diffPane.theme.border
                    border.width: 1

                    Text {
                        id: totalDiffChipText
                        anchors.centerIn: parent
                        text: qsTr("Total diff (%1 commits)").arg((diffPane.branchManager ? diffPane.branchManager.effectiveSelectedCommitsCount : 0))
                        color: diffPane.activeDiffCommitSha === "" ? diffPane.theme.infoText : diffPane.theme.textMuted
                        font.pixelSize: 11
                        font.bold: diffPane.activeDiffCommitSha === ""
                    }

                    MouseArea {
                        id: totalDiffChipMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (diffPane.selectedFile) {
                                diffPane.openMultiCommitFileDiffRequested(diffPane.selectedFile, "");
                            }
                        }
                    }
                }

                Repeater {
                    model: diffPane.activeDiffFileCommits

                    delegate: Rectangle {
                        id: commitAttrChip
                        required property var modelData
                        readonly property bool isActiveChip: diffPane.activeDiffCommitSha === commitAttrChip.modelData.sha
                        height: 24
                        width: Math.min(240, chipInnerRow.implicitWidth + 16)
                        radius: 12
                        color: commitAttrChip.isActiveChip ? diffPane.theme.infoBg : (chipMa.containsMouse ? diffPane.theme.cardHover : diffPane.theme.surfaceElevated)
                        border.color: commitAttrChip.isActiveChip ? diffPane.theme.accentCyan : diffPane.theme.border
                        border.width: 1

                        Row {
                            id: chipInnerRow
                            anchors.centerIn: parent
                            spacing: 5
                            Text {
                                text: commitAttrChip.modelData.shortSha || ""
                                color: commitAttrChip.isActiveChip ? diffPane.theme.accentCyan : diffPane.theme.infoText
                                font.family: "monospace"
                                font.pixelSize: 10
                                font.bold: true
                            }
                            Text {
                                text: commitAttrChip.modelData.subject || ""
                                color: commitAttrChip.isActiveChip ? diffPane.theme.textPrimary : diffPane.theme.textSecondary
                                font.pixelSize: 10
                                elide: Text.ElideRight
                                width: Math.min(implicitWidth, 155)
                            }
                        }

                        MouseArea {
                            id: chipMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 300
                            ToolTip.text: (commitAttrChip.modelData.shortSha || "") + " — " + (commitAttrChip.modelData.subject || "") +
                                          (commitAttrChip.modelData.authorName ? (qsTr("\nAuthor: %1").arg(commitAttrChip.modelData.authorName)) : "") +
                                          "\n+" + (commitAttrChip.modelData.additions || 0) + " / -" + (commitAttrChip.modelData.deletions || 0)
                            onClicked: {
                                if (diffPane.selectedFile) {
                                    diffPane.openMultiCommitFileDiffRequested(diffPane.selectedFile, commitAttrChip.modelData.sha);
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    DiffViewerPanel {
        Layout.fillWidth: true
        Layout.fillHeight: true
        showBackButton: true
        diffViewer: diffPane.sessionVm ? diffPane.sessionVm.commitDiffViewer : null
        onBackRequested: diffPane.backRequested()
    }
}
