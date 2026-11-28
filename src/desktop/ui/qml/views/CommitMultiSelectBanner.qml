import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../themes"

ColumnLayout {
    id: banner

    required property FluxTheme theme
    property var branchManager: null
    property string multiSelectViewMode: "total"
    property var multiCommitSummary: null
    property var multiCommitGroups: []
    property bool multiCommitsListExpanded: false

    signal toggleCommitsListRequested()

    spacing: 8

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        Rectangle {
            Layout.preferredHeight: 22
            implicitWidth: multiBadgeText.implicitWidth + 14
            radius: 11
            color: banner.theme.infoBg
            border.color: banner.theme.accentCyan
            border.width: 1

            Text {
                id: multiBadgeText
                anchors.centerIn: parent
                text: {
                    if (!banner.branchManager) return "";
                    const eff = banner.branchManager.effectiveSelectedCommitsCount;
                    const raw = banner.branchManager.selectedCommitsCount;
                    if (eff < raw) {
                        return eff + " di " + raw + " commit";
                    }
                    return eff + " commit selezionati";
                }
                color: banner.theme.accentCyan
                font.pixelSize: 11
                font.bold: true
            }
        }

        RowLayout {
            spacing: 5
            visible: banner.multiCommitSummary !== null
            Text {
                text: "+" + (banner.multiCommitSummary ? (banner.multiCommitSummary.totalAdditions || 0) : 0)
                color: banner.theme.accentTeal
                font.pixelSize: 11
                font.bold: true
            }
            Text {
                text: "-" + (banner.multiCommitSummary ? (banner.multiCommitSummary.totalDeletions || 0) : 0)
                color: banner.theme.danger
                font.pixelSize: 11
                font.bold: true
            }
        }

        Text {
            visible: Boolean(banner.branchManager && banner.branchManager.isLoadingMultiCommitFiles)
            text: "⏳"
            font.pixelSize: 11
        }

        Item { Layout.fillWidth: true }

        Rectangle {
            Layout.preferredWidth: 24
            Layout.preferredHeight: 24
            radius: 4
            color: clearMultiMa.containsMouse ? banner.theme.cardHover : "transparent"
            border.color: clearMultiMa.containsMouse ? banner.theme.borderHighlight : "transparent"
            border.width: 1

            Text {
                anchors.centerIn: parent
                text: "✕"
                color: banner.theme.textMuted
                font.pixelSize: 11
                font.bold: true
            }

            MouseArea {
                id: clearMultiMa
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                ToolTip.visible: containsMouse
                ToolTip.text: "Torna alla selezione singola (Esc)"
                onClicked: {
                    if (banner.branchManager) {
                        banner.branchManager.clearMultiSelection();
                    }
                }
            }
        }
    }

    Flow {
        Layout.fillWidth: true
        spacing: 6

        Rectangle {
            height: 24
            width: 162
            radius: 5
            color: banner.theme.canvas
            border.color: banner.theme.borderHighlight
            border.width: 1

            RowLayout {
                anchors.fill: parent
                spacing: 0

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 4
                    color: banner.multiSelectViewMode === "total" ? banner.theme.accentBlue : (msTotalMa.containsMouse ? banner.theme.cardHover : "transparent")
                    Text {
                        anchors.centerIn: parent
                        text: "∑ Totale"
                        color: banner.multiSelectViewMode === "total" ? banner.theme.selectionText : banner.theme.textMuted
                        font.pixelSize: 11
                        font.bold: banner.multiSelectViewMode === "total"
                    }
                    MouseArea {
                        id: msTotalMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (banner.branchManager) banner.branchManager.multiSelectViewMode = "total";
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 4
                    color: banner.multiSelectViewMode === "by_commit" ? banner.theme.accentBlue : (msByCommitMa.containsMouse ? banner.theme.cardHover : "transparent")
                    Text {
                        anchors.centerIn: parent
                        text: "Per commit"
                        color: banner.multiSelectViewMode === "by_commit" ? banner.theme.selectionText : banner.theme.textMuted
                        font.pixelSize: 11
                        font.bold: banner.multiSelectViewMode === "by_commit"
                    }
                    MouseArea {
                        id: msByCommitMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (banner.branchManager) banner.branchManager.multiSelectViewMode = "by_commit";
                        }
                    }
                }
            }
        }

        Rectangle {
            id: branchFilterPill
            readonly property bool isFilterOn: Boolean(banner.branchManager && banner.branchManager.multiSelectBranchFilterActive)
            readonly property bool canToggleFilter: Boolean(banner.branchManager && banner.branchManager.allowCrossBranchMultiSelect)
            readonly property string branchLabel: (banner.branchManager && banner.branchManager.multiSelectReferenceBranch !== "")
                ? banner.branchManager.multiSelectReferenceBranch
                : "questo branch"
            height: 24
            width: branchFilterRow.implicitWidth + 16
            radius: 5
            color: branchFilterPill.isFilterOn ? banner.theme.successBg : (branchFilterMa.containsMouse ? banner.theme.cardHover : banner.theme.surfaceElevated)
            border.color: branchFilterPill.isFilterOn ? banner.theme.accentTeal : banner.theme.border
            border.width: 1
            opacity: branchFilterPill.canToggleFilter ? 1.0 : 0.92

            Row {
                id: branchFilterRow
                anchors.centerIn: parent
                spacing: 5
                Text {
                    text: branchFilterPill.isFilterOn ? "✓" : "○"
                    color: branchFilterPill.isFilterOn ? banner.theme.accentTeal : banner.theme.textMuted
                    font.pixelSize: 10
                    font.bold: true
                }
                Text {
                    text: "Solo " + branchFilterPill.branchLabel
                    color: branchFilterPill.isFilterOn ? banner.theme.successText : banner.theme.textSecondary
                    font.pixelSize: 11
                    font.bold: branchFilterPill.isFilterOn
                }
            }

            MouseArea {
                id: branchFilterMa
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: branchFilterPill.canToggleFilter ? Qt.PointingHandCursor : Qt.ArrowCursor
                ToolTip.visible: containsMouse
                ToolTip.delay: 250
                ToolTip.text: branchFilterPill.canToggleFilter
                    ? "Confronta al volo solo i commit sulla linea (--first-parent) di " + branchFilterPill.branchLabel
                    : "Filtro branch attivo di default (--first-parent). Attiva 'Cross-branch' per includere altri branch."
                onClicked: {
                    if (banner.branchManager && banner.branchManager.allowCrossBranchMultiSelect) {
                        banner.branchManager.multiSelectBranchFilterActive = !banner.branchManager.multiSelectBranchFilterActive;
                    }
                }
            }
        }

        Rectangle {
            id: crossBranchPill
            readonly property bool isCrossOn: Boolean(banner.branchManager && banner.branchManager.allowCrossBranchMultiSelect)
            height: 24
            width: crossBranchRow.implicitWidth + 16
            radius: 5
            color: crossBranchPill.isCrossOn ? Qt.alpha(banner.theme.accentPurple, 0.22) : (crossBranchMa.containsMouse ? banner.theme.cardHover : banner.theme.surfaceElevated)
            border.color: crossBranchPill.isCrossOn ? banner.theme.accentPurple : banner.theme.border
            border.width: 1

            Row {
                id: crossBranchRow
                anchors.centerIn: parent
                spacing: 5
                Text {
                    text: "⎇"
                    color: crossBranchPill.isCrossOn ? banner.theme.accentPurple : banner.theme.textMuted
                    font.pixelSize: 11
                }
                Text {
                    text: "Cross-branch"
                    color: crossBranchPill.isCrossOn ? banner.theme.textPrimary : banner.theme.textSecondary
                    font.pixelSize: 11
                    font.bold: crossBranchPill.isCrossOn
                }
            }

            MouseArea {
                id: crossBranchMa
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                ToolTip.visible: containsMouse
                ToolTip.delay: 250
                ToolTip.text: crossBranchPill.isCrossOn
                    ? "Modalità cross-branch attiva: Shift/Ctrl+Click include anche altri branch"
                    : "Attiva per consentire selezione e confronto tra commit di branch diversi"
                onClicked: {
                    if (banner.branchManager) {
                        banner.branchManager.allowCrossBranchMultiSelect = !banner.branchManager.allowCrossBranchMultiSelect;
                    }
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 6

        Text {
            text: (banner.branchManager && banner.branchManager.isMultiSelectContiguousRange)
                ? "Diff netto cumulativo (range --first-parent)"
                : "Aggregazione multi-commit (non contigui)"
            color: banner.theme.textMuted
            font.pixelSize: 10
            elide: Text.ElideRight
            Layout.fillWidth: true
        }

        Text {
            text: banner.multiCommitsListExpanded ? "Nascondi commit ▴" : "Mostra commit ▾"
            color: expandCommitsMa.containsMouse ? banner.theme.infoText : banner.theme.accentCyan
            font.pixelSize: 10
            font.bold: true
            MouseArea {
                id: expandCommitsMa
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: banner.toggleCommitsListRequested()
            }
        }
    }

    Rectangle {
        visible: banner.multiCommitsListExpanded && banner.multiCommitGroups.length > 0
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(140, multiCommitPreviewList.contentHeight + 8)
        radius: 6
        color: banner.theme.inputBg
        border.color: banner.theme.borderSubtle
        border.width: 1
        clip: true

        ListView {
            id: multiCommitPreviewList
            anchors.fill: parent
            anchors.margins: 4
            model: banner.multiCommitGroups
            spacing: 2
            clip: true
            delegate: RowLayout {
                id: previewRow
                required property var modelData
                width: multiCommitPreviewList.width
                height: 22
                spacing: 6

                Text {
                    text: previewRow.modelData.shortSha || ""
                    color: banner.theme.accentCyan
                    font.family: "monospace"
                    font.pixelSize: 10
                    font.bold: true
                }
                Text {
                    text: previewRow.modelData.subject || ""
                    color: banner.theme.textSecondary
                    font.pixelSize: 11
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                Text {
                    text: "+" + (previewRow.modelData.totalAdditions || 0)
                    color: banner.theme.accentTeal
                    font.pixelSize: 10
                    visible: (previewRow.modelData.totalAdditions || 0) > 0
                }
                Text {
                    text: "-" + (previewRow.modelData.totalDeletions || 0)
                    color: banner.theme.danger
                    font.pixelSize: 10
                    visible: (previewRow.modelData.totalDeletions || 0) > 0
                }
            }
        }
    }
}
