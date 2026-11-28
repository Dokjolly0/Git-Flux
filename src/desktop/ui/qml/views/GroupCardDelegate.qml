import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

HubCardShell {
    id: grpCardRect

    required property string id
    required property string name
    required property string groupColor
    required property int repositoryCount
    required property var repositoryIds
    required property var repositoryNames

    property var hubVm: null
    property bool isDraggingRepo: false
    property bool isDraggingGroup: false
    property string hoveredGroupId: ""

    property string grpCardId: grpCardRect.id
    property string grpCardName: grpCardRect.name

    signal editRequested(string groupId, string groupName, string colorHex)
    signal addRepoRequested(string groupId, string groupName)
    signal fetchRequested(string groupId)
    signal dragStarted(string groupId, string groupName, color colorVal)

    accentColor: grpCardRect.groupColor.length > 0 ? grpCardRect.groupColor : fluxTheme.accentPurple
    showAccentBar: true
    isDropTarget: isDraggingRepo && (hoveredGroupId === grpCardRect.id)

    showDragGrip: true
    dragGripTooltip: "Trascina su un workspace per associarlo"
    suppressGripTooltip: grpCardRect.isDraggingGroup
    showColorDot: true
    colorDotTooltip: "Cambia colore o rinomina gruppo"
    onColorDotClicked: grpCardRect.editRequested(grpCardRect.id, grpCardRect.name, grpCardRect.groupColor)

    titleText: grpCardRect.name
    badgeText: grpCardRect.repositoryCount + (grpCardRect.repositoryCount === 1 ? " progetto" : " progetti")

    primaryActionText: "Apri Gruppo"
    primaryActionTooltip: "Apri tutti i progetti del gruppo (un progetto per scheda)"
    onPrimaryActionClicked: if (grpCardRect.hubVm) grpCardRect.hubVm.openGroup(grpCardRect.id)

    dropBannerVisible: grpCardRect.isDropTarget
    dropBannerText: "📥 Rilascia per aggiungere al gruppo '" + grpCardRect.name + "'"

    dragEnabled: !grpCardRect.isDraggingRepo
    isDragging: grpCardRect.isDraggingGroup
    onDoubleClicked: if (grpCardRect.hubVm) grpCardRect.hubVm.openGroup(grpCardRect.id)
    onDragThresholdReached: grpCardRect.dragStarted(grpCardRect.id, grpCardRect.name, grpCardRect.groupColor)

    headerActions: [
        HubCardIconButton {
            iconText: "➕"
            tooltipText: "Associa un repository a questo gruppo"
            onClicked: grpCardRect.addRepoRequested(grpCardRect.id, grpCardRect.name)
        },
        HubCardIconButton {
            iconText: "✏️"
            tooltipText: "Modifica nome e colore gruppo"
            onClicked: grpCardRect.editRequested(grpCardRect.id, grpCardRect.name, grpCardRect.groupColor)
        },
        HubCardIconButton {
            visible: grpCardRect.repositoryCount > 0
            iconText: "⬇"
            iconColor: grpCardRect.fluxTheme.accentCyan
            tooltipText: "Esegui Fetch per tutti i repository del gruppo"
            onClicked: grpCardRect.fetchRequested(grpCardRect.id)
        },
        HubCardIconButton {
            iconText: "✕"
            iconPixelSize: 12
            iconColor: grpCardRect.fluxTheme.textMuted
            hoverIconColor: grpCardRect.fluxTheme.danger
            hoverBgColor: grpCardRect.fluxTheme.dangerBg
            tooltipText: "Elimina gruppo"
            onClicked: if (grpCardRect.hubVm) grpCardRect.hubVm.removeGroup(grpCardRect.id)
        }
    ]

    Flow {
        Layout.fillWidth: true
        spacing: 5
        visible: grpCardRect.repositoryCount > 0

        Repeater {
            model: grpCardRect.repositoryNames || []

            delegate: Rectangle {
                required property string modelData
                required property int index
                height: 22
                implicitWidth: chipRow.implicitWidth + 12
                radius: 6
                color: Qt.alpha(grpCardRect.accentColor, 0.11)
                border.color: Qt.alpha(grpCardRect.accentColor, 0.36)
                border.width: 1

                RowLayout {
                    id: chipRow
                    anchors.centerIn: parent
                    spacing: 5

                    Rectangle { width: 6; height: 6; radius: 3; color: grpCardRect.accentColor }

                    Text {
                        text: modelData
                        color: grpCardRect.fluxTheme.textSecondary
                        font.pixelSize: 10
                        font.bold: true
                    }

                    MouseArea {
                        id: removeRepoFromGrpMa
                        width: 14
                        height: 14
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse
                        ToolTip.text: "Rimuovi dal gruppo"
                        Text {
                            anchors.centerIn: parent
                            text: "×"
                            color: removeRepoFromGrpMa.containsMouse ? grpCardRect.fluxTheme.danger : Qt.alpha(grpCardRect.accentColor, 0.85)
                            font.pixelSize: 11
                            font.bold: true
                        }
                        onClicked: {
                            if (grpCardRect.hubVm && grpCardRect.repositoryIds) {
                                grpCardRect.hubVm.removeRepositoryFromGroup(grpCardRect.id, grpCardRect.repositoryIds[index]);
                            }
                        }
                    }
                }
            }
        }
    }

    Text {
        visible: grpCardRect.repositoryCount === 0
        text: "Nessun progetto associato. Clicca ➕ per associare repository."
        color: grpCardRect.fluxTheme.textPlaceholder
        font.pixelSize: 11
    }
}
