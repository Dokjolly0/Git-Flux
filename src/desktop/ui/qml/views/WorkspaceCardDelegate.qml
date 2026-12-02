import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

HubCardShell {
    id: wsCardRect

    required property string id
    required property string name
    required property string workspaceColor
    required property string summary
    required property string lastOpenedAt
    required property int totalRepoCount
    required property var repositoryIds
    required property var repositoryNames
    required property var repositoryGroupColors
    required property var repositoryGroupNames
    required property var groupIds
    required property var groupNames
    required property var groupColors

    property var hubVm: null
    property bool isDraggingRepo: false
    property bool isDraggingGroup: false
    property string hoveredWorkspaceId: ""
    property color draggedGroupColor: fluxTheme.accentPurple
    property string draggedGroupName: ""
    property string draggedRepoName: ""

    property string wsCardId: wsCardRect.id
    property string wsCardName: wsCardRect.name

    signal editRequested(string workspaceId, string workspaceName, string colorHex)
    signal addRepoRequested(string workspaceId, string workspaceName)
    signal addGroupRequested(string workspaceId, string workspaceName)
    signal fetchRequested(string workspaceId)

    accentColor: wsCardRect.workspaceColor.length > 0 ? wsCardRect.workspaceColor : fluxTheme.accentTeal
    showAccentBar: true
    isDropTarget: (isDraggingRepo && hoveredWorkspaceId === wsCardRect.id)
        || (isDraggingGroup && hoveredWorkspaceId === wsCardRect.id)
    dropOverlayColor: Qt.alpha(isDraggingGroup ? draggedGroupColor : accentColor, 0.22)
    dropBorderColor: isDraggingGroup ? draggedGroupColor : accentColor

    showDragGrip: false
    leadingIconName: "workspace"
    leadingIconSize: 14
    showColorDot: true
    colorDotTooltip: qsTr("Change color or rename workspace")
    onColorDotClicked: wsCardRect.editRequested(wsCardRect.id, wsCardRect.name, wsCardRect.workspaceColor)

    titleText: wsCardRect.name
    badgeText: wsCardRect.summary

    primaryActionText: qsTr("Open")
    primaryActionTooltip: qsTr("Open all projects in this workspace")
    onPrimaryActionClicked: if (wsCardRect.hubVm) wsCardRect.hubVm.openWorkspace(wsCardRect.id)

    dropBannerVisible: wsCardRect.isDropTarget
    dropBannerText: wsCardRect.isDraggingGroup
        ? (qsTr("Release to add the group '%1' to the workspace").arg(wsCardRect.draggedGroupName))
        : (qsTr("Release to add the repository '%1' to the workspace").arg(wsCardRect.draggedRepoName))
    dropBannerBgColor: wsCardRect.isDraggingGroup ? Qt.alpha(wsCardRect.draggedGroupColor, 0.22) : wsCardRect.fluxTheme.successBg
    dropBannerBorderColor: wsCardRect.isDraggingGroup ? wsCardRect.draggedGroupColor : wsCardRect.fluxTheme.success
    dropBannerTextColor: wsCardRect.isDraggingGroup ? wsCardRect.fluxTheme.textPrimary : wsCardRect.fluxTheme.successText

    interactiveCursor: false
    dragEnabled: false
    onDoubleClicked: if (wsCardRect.hubVm) wsCardRect.hubVm.openWorkspace(wsCardRect.id)

    headerActions: [
        HubCardIconButton {
            iconName: "add"
            tooltipText: qsTr("Associate a repository with this workspace")
            onClicked: wsCardRect.addRepoRequested(wsCardRect.id, wsCardRect.name)
        },
        HubCardIconButton {
            iconName: "group"
            tooltipText: qsTr("Associate a group with this workspace")
            onClicked: wsCardRect.addGroupRequested(wsCardRect.id, wsCardRect.name)
        },
        HubCardIconButton {
            iconName: "edit"
            tooltipText: qsTr("Edit workspace name and color")
            onClicked: wsCardRect.editRequested(wsCardRect.id, wsCardRect.name, wsCardRect.workspaceColor)
        },
        HubCardIconButton {
            iconName: "fetch"
            iconColor: wsCardRect.fluxTheme.accentTeal
            tooltipText: qsTr("Run fetch for all repos in the workspace")
            onClicked: wsCardRect.fetchRequested(wsCardRect.id)
        },
        HubCardIconButton {
            iconName: "close"
            iconColor: wsCardRect.fluxTheme.textMuted
            hoverIconColor: wsCardRect.fluxTheme.danger
            hoverColor: wsCardRect.fluxTheme.dangerBg
            tooltipText: qsTr("Delete workspace")
            onClicked: if (wsCardRect.hubVm) wsCardRect.hubVm.removeWorkspace(wsCardRect.id)
        }
    ]

    // Groups inside this workspace
    Flow {
        Layout.fillWidth: true
        spacing: 5
        visible: Boolean(wsCardRect.groupIds && wsCardRect.groupIds.length > 0)

        Repeater {
            model: wsCardRect.groupNames || []

            delegate: Rectangle {
                id: wsGrpChip
                required property string modelData
                required property int index
                readonly property color chipColor: (wsCardRect.groupColors && index < wsCardRect.groupColors.length && wsCardRect.groupColors[index].length > 0)
                    ? wsCardRect.groupColors[index]
                    : wsCardRect.fluxTheme.accentPurple
                height: 22
                implicitWidth: wsGrpChipRow.implicitWidth + 12
                radius: 6
                color: Qt.alpha(chipColor, 0.16)
                border.color: Qt.alpha(chipColor, 0.62)
                border.width: 1

                RowLayout {
                    id: wsGrpChipRow
                    anchors.centerIn: parent
                    spacing: 5

                    Rectangle { width: 7; height: 7; radius: 3.5; color: wsGrpChip.chipColor }

                    Text {
                        text: wsGrpChip.modelData
                        color: wsCardRect.fluxTheme.textPrimary
                        font.pixelSize: 10
                        font.bold: true
                    }

                    MouseArea {
                        id: removeGrpFromWsMa
                        width: 14
                        height: 14
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse
                        ToolTip.text: qsTr("Remove group from workspace")
                        FluxIcon {
                            anchors.centerIn: parent
                            theme: wsCardRect.fluxTheme
                            name: "close"
                            size: 11
                            color: removeGrpFromWsMa.containsMouse ? wsCardRect.fluxTheme.danger : Qt.alpha(wsGrpChip.chipColor, 0.85)
                        }
                        onClicked: {
                            if (wsCardRect.hubVm && wsCardRect.groupIds) {
                                wsCardRect.hubVm.removeGroupFromWorkspace(wsCardRect.id, wsCardRect.groupIds[wsGrpChip.index]);
                            }
                        }
                    }
                }
            }
        }
    }

    // Projects inside this workspace
    Flow {
        Layout.fillWidth: true
        spacing: 5
        visible: wsCardRect.totalRepoCount > 0

        Repeater {
            model: wsCardRect.repositoryNames || []

            delegate: Rectangle {
                id: wsRepoChip
                required property string modelData
                required property int index
                readonly property var repoColors: (wsCardRect.repositoryGroupColors && wsRepoChip.index < wsCardRect.repositoryGroupColors.length && wsCardRect.repositoryGroupColors[wsRepoChip.index])
                    ? wsCardRect.repositoryGroupColors[wsRepoChip.index]
                    : []
                readonly property var repoGroupNames: (wsCardRect.repositoryGroupNames && wsRepoChip.index < wsCardRect.repositoryGroupNames.length && wsCardRect.repositoryGroupNames[wsRepoChip.index])
                    ? wsCardRect.repositoryGroupNames[wsRepoChip.index]
                    : []
                readonly property bool hasGroupColor: repoColors.length > 0
                readonly property color primaryGroupColor: hasGroupColor ? repoColors[0] : wsCardRect.fluxTheme.textMuted

                height: 22
                implicitWidth: wsChipRow.implicitWidth + 12
                radius: 6
                color: hasGroupColor ? Qt.alpha(primaryGroupColor, 0.11) : wsCardRect.fluxTheme.surfaceElevated
                border.color: hasGroupColor ? Qt.alpha(primaryGroupColor, 0.36) : wsCardRect.fluxTheme.borderHighlight
                border.width: 1

                RowLayout {
                    id: wsChipRow
                    anchors.centerIn: parent
                    spacing: 5

                    MultiGroupDots {
                        colors: wsRepoChip.repoColors
                        borderColor: wsCardRect.fluxTheme.card
                        showNeutralWhenEmpty: true
                        neutralColor: wsCardRect.fluxTheme.textMuted
                        overflowColor: wsCardRect.fluxTheme.textMuted
                    }

                    Text {
                        text: wsRepoChip.modelData
                        color: wsRepoChip.hasGroupColor ? wsCardRect.fluxTheme.textSecondary : wsCardRect.fluxTheme.textPrimary
                        font.pixelSize: 10
                        font.bold: wsRepoChip.hasGroupColor
                    }

                    MouseArea {
                        id: removeRepoFromWsMa
                        width: 14
                        height: 14
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse
                        ToolTip.text: wsRepoChip.hasGroupColor
                            ? (qsTr("Group: %1 • Remove from workspace").arg(wsRepoChip.repoGroupNames.join(", ")))
                            : qsTr("Remove from workspace")
                        FluxIcon {
                            anchors.centerIn: parent
                            theme: wsCardRect.fluxTheme
                            name: "close"
                            size: 11
                            color: removeRepoFromWsMa.containsMouse
                                ? wsCardRect.fluxTheme.danger
                                : (wsRepoChip.hasGroupColor ? Qt.alpha(wsRepoChip.primaryGroupColor, 0.85) : wsCardRect.fluxTheme.textMuted)
                        }
                        onClicked: {
                            if (wsCardRect.hubVm && wsCardRect.repositoryIds) {
                                wsCardRect.hubVm.removeRepositoryFromWorkspace(wsCardRect.id, wsCardRect.repositoryIds[wsRepoChip.index]);
                            }
                        }
                    }
                }
            }
        }
    }

    Text {
        text: qsTr("Last access: %1").arg(wsCardRect.lastOpenedAt)
        color: wsCardRect.fluxTheme.textMuted
        font.pixelSize: 11
    }
}
