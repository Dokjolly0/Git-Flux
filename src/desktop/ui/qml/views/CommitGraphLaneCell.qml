import QtQuick
import "../themes"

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

    Canvas {
        anchors.fill: parent
        onWidthChanged: requestPaint()
        property var routes: laneCell.graphRoutes || []
        property int commitLane: laneCell.graphLane !== undefined ? laneCell.graphLane : 0

        onPaint: {
            const ctx = getContext("2d");
            ctx.reset();
            ctx.lineWidth = 2.5;
            ctx.lineCap = "round";

            const laneWidth = 22;
            const leftOffset = 14;
            function laneX(lane) {
                return leftOffset + lane * laneWidth;
            }

            const centerY = height / 2;

            if (laneCell.structuredDecorations && laneCell.structuredDecorations.length > 0) {
                ctx.setLineDash(laneCell.isStash ? [3, 3] : []);
                ctx.strokeStyle = laneCell.isStash ? laneCell.theme.warning.toString() : (laneCell.graphColor || laneCell.theme.accentCyan.toString());
                ctx.beginPath();
                ctx.moveTo(0, centerY);
                ctx.lineTo(laneX(commitLane), centerY);
                ctx.stroke();
            }

            for (let i = 0; i < routes.length; ++i) {
                const r = routes[i];
                ctx.setLineDash(r.dashed === true ? [4, 3] : []);
                ctx.strokeStyle = r.color || laneCell.theme.accentCyan.toString();
                ctx.beginPath();

                const x1 = laneX(r.fromLane);
                const x2 = laneX(r.toLane);

                if (r.type === 0) {
                    ctx.moveTo(x1, 0);
                    ctx.lineTo(x2, height);
                } else if (r.type === 2) {
                    if (r.fromLane === r.toLane) {
                        ctx.moveTo(x1, 0);
                        ctx.lineTo(x1, centerY);
                    } else {
                        ctx.moveTo(x1, 0);
                        ctx.bezierCurveTo(x1, centerY * 0.5, x2, centerY * 0.5, x2, centerY);
                    }
                } else if (r.type === 1) {
                    if (r.fromLane === r.toLane) {
                        ctx.moveTo(x1, centerY);
                        ctx.lineTo(x1, height);
                    } else {
                        ctx.moveTo(x1, centerY);
                        ctx.bezierCurveTo(x1, centerY + (height - centerY) * 0.5, x2, centerY + (height - centerY) * 0.5, x2, height);
                    }
                }
                ctx.stroke();
            }
            ctx.setLineDash([]);
        }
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
