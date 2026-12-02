import QtQuick
import QtQuick.Layouts
import "../themes"

Rectangle {
    id: dragGhostBadge

    required property FluxTheme theme
    property string draggingBranchName: ""
    property string hoveredTargetBranch: ""

    function showAt(rootX, rootY) {
        x = rootX + 14;
        y = rootY - height - 10;
        visible = true;
    }

    visible: false
    z: 99999
    width: Math.max(160, dragGhostLabel.implicitWidth + 32)
    height: 28
    radius: 6
    color: (hoveredTargetBranch !== "") ? theme.accentBlue : theme.infoBg
    border.color: (hoveredTargetBranch !== "") ? theme.infoText : theme.accentCyan
    border.width: (hoveredTargetBranch !== "") ? 2 : 1.5
    opacity: 0.95

    Behavior on color {
        ColorAnimation { duration: 100 }
    }
    Behavior on border.color {
        ColorAnimation { duration: 100 }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        spacing: 8

        FluxIcon {
            theme: dragGhostBadge.theme
            name: (dragGhostBadge.hoveredTargetBranch !== "") ? "merge" : "branch"
            size: 14
            color: dragGhostBadge.theme.selectionText
        }

        Text {
            id: dragGhostLabel
            text: (dragGhostBadge.hoveredTargetBranch !== "")
                ? (qsTr("%1 → %2 (Release to merge)").arg(dragGhostBadge.draggingBranchName).arg(dragGhostBadge.hoveredTargetBranch))
                : (qsTr("%1 (Drag onto another branch)").arg(dragGhostBadge.draggingBranchName))
            color: dragGhostBadge.theme.selectionText
            font.pixelSize: 11
            font.bold: true
            elide: Text.ElideRight
            Layout.fillWidth: true
        }
    }
}
