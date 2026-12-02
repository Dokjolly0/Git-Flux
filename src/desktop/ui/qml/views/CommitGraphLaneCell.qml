import QtQuick
import "../themes"
import GitFlux.Native

Item {
    id: laneCell

    required property FluxTheme theme
    property string sha: ""
    property bool isMerge: false
    property bool isStash: false
    property int graphLane: 0
    property string graphColor: ""
    property var graphRoutes: []
    property var structuredDecorations: []
    property string inferredBranchColor: ""
    property string authorAvatarUrl: ""
    property string authorInitials: ""
    property bool isSelected: false
    property bool isHoveredTargetRow: false
    property bool isRowHovered: false
    property bool showHoverConnector: false

    clip: true

    CommitGraphRoutes {
        anchors.fill: parent
        routes: laneCell.graphRoutes || []
        commitLane: laneCell.graphLane !== undefined ? laneCell.graphLane : 0
        hasDecorations: Boolean(laneCell.structuredDecorations && laneCell.structuredDecorations.length > 0)
        isStash: laneCell.isStash
        connectorColor: laneCell.isStash ? laneCell.theme.warning : (laneCell.graphColor || laneCell.theme.accentCyan)
        fallbackColor: laneCell.theme.accentCyan
    }

    // Lightweight horizontal connector into the node when showing the hover-only branch pill
    Rectangle {
        visible: laneCell.showHoverConnector
        x: 0
        width: Math.max(0, 14 + (laneCell.graphLane !== undefined ? laneCell.graphLane : 0) * 22)
        height: 2
        anchors.verticalCenter: parent.verticalCenter
        color: laneCell.inferredBranchColor || laneCell.graphColor || laneCell.theme.accentCyan
        opacity: 0.45
    }

    // 0. WIP Node
    Rectangle {
        visible: laneCell.sha === "WIP"
        x: (14 + (laneCell.graphLane !== undefined ? laneCell.graphLane : 0) * 22) - 10
        anchors.verticalCenter: parent.verticalCenter
        width: 20
        height: 20
        radius: 10
        color: laneCell.theme.warningBg
        border.color: laneCell.theme.warning
        border.width: 2
        FluxIcon {
            anchors.centerIn: parent
            theme: laneCell.theme
            name: "edit"
            size: 11
            color: laneCell.theme.warningText
        }
    }

    // 0b. Stash Node
    Rectangle {
        visible: laneCell.isStash === true && laneCell.sha !== "WIP"
        x: (14 + (laneCell.graphLane !== undefined ? laneCell.graphLane : 0) * 22) - 10
        anchors.verticalCenter: parent.verticalCenter
        width: 20
        height: 20
        radius: 5
        color: laneCell.theme.warningBg
        border.color: laneCell.isSelected ? laneCell.theme.selectionText : laneCell.theme.warning
        border.width: laneCell.isSelected ? 2 : 1.5
        FluxIcon {
            anchors.centerIn: parent
            theme: laneCell.theme
            name: "stash"
            size: 11
            color: laneCell.theme.warningText
        }
    }

    // 1. Standard Commit Node
    FluxAvatarBadge {
        visible: !laneCell.isMerge && !laneCell.isStash && laneCell.sha !== "WIP"
        x: (14 + (laneCell.graphLane !== undefined ? laneCell.graphLane : 0) * 22) - 11
        anchors.verticalCenter: parent.verticalCenter
        width: 22
        height: 22
        avatarUrl: laneCell.authorAvatarUrl || ""
        initials: laneCell.authorInitials || "??"
        avatarColor: laneCell.graphColor || laneCell.theme.accentCyan
        maskColor: laneCell.isHoveredTargetRow
            ? laneCell.theme.infoBg
            : (laneCell.isSelected
                ? laneCell.theme.infoBg
                : (laneCell.isRowHovered ? laneCell.theme.surfaceElevated : laneCell.theme.canvas))
        ringColor: laneCell.isSelected ? laneCell.theme.accentCyan : (laneCell.graphColor || laneCell.theme.borderSubtle)
        ringWidth: laneCell.isSelected ? 2.0 : 1.5
        initialsFontSize: 9
    }

    // 2. Merge Commit Node
    Rectangle {
        visible: laneCell.isMerge === true && !laneCell.isStash && laneCell.sha !== "WIP"
        x: (14 + (laneCell.graphLane !== undefined ? laneCell.graphLane : 0) * 22) - 5
        anchors.verticalCenter: parent.verticalCenter
        width: 10
        height: 10
        radius: 5
        color: laneCell.graphColor || laneCell.theme.accentCyan
        border.color: laneCell.isSelected ? laneCell.theme.selectionText : laneCell.theme.canvas
        border.width: laneCell.isSelected ? 2 : 1
    }
}
