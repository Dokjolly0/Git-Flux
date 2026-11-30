import QtQuick
import QtQuick.Controls
import "../themes"
import "FluxUiUtils.js" as UiUtils

Item {
    id: refCell

    component RefBadgeBox: Rectangle {
        property string badgeBranchName: ""
        property string badgeType: "local"
        property bool badgeIsHead: false
    }

    // Badge content: optional leading/trailing icons (the FluxIcons catalog names) around an elided label
    component BadgeLabel: Row {
        id: badgeLabel
        property string leadingIconName: ""
        property string trailingIconName: ""
        property string text: ""
        property color textColor: refCell.theme.selectionText
        property int fontWeight: Font.Bold
        property real maxWidth: 1000

        readonly property real iconsWidth: (leadingIconName.length > 0 ? 12 + spacing : 0)
            + (trailingIconName.length > 0 ? 12 + spacing : 0)
        // Width needed to show everything without eliding
        readonly property real naturalWidth: badgeLabelText.implicitWidth + iconsWidth
        readonly property bool truncated: badgeLabelText.truncated

        spacing: 4

        FluxIcon {
            anchors.verticalCenter: parent.verticalCenter
            visible: badgeLabel.leadingIconName.length > 0
            theme: refCell.theme
            name: badgeLabel.leadingIconName
            size: 12
            color: badgeLabel.textColor
        }

        Text {
            id: badgeLabelText
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, Math.min(implicitWidth, badgeLabel.maxWidth - badgeLabel.iconsWidth))
            text: badgeLabel.text
            color: badgeLabel.textColor
            font.pixelSize: 11
            font.weight: badgeLabel.fontWeight
            elide: Text.ElideMiddle
        }

        FluxIcon {
            anchors.verticalCenter: parent.verticalCenter
            visible: badgeLabel.trailingIconName.length > 0
            theme: refCell.theme
            name: badgeLabel.trailingIconName
            size: 12
            color: badgeLabel.textColor
        }
    }

    required property FluxTheme theme
    property string sha: ""
    property string subject: ""
    property string stashSelector: ""
    property bool isStash: false
    property string graphColor: ""
    property int branchCommitCount: 0
    property int hoverCommitCount: 0
    property bool showHoverBranchBadge: false
    property string inferredBranch: ""
    property string inferredBranchColor: ""
    property string inferredBranchBgColor: ""
    property var structuredDecorations: []
    property int rowIndex: -1
    property string draggingBranchName: ""
    property string hoveredTargetBranch: ""

    signal focusListRequested()
    signal selectCommitByIndexRequested(int rowIndex)
    signal stashContextMenuRequested(string sha, string subject, string selector)
    signal badgeContextMenuRequested(string name, string badgeType, bool isCurrentHead, string commitSha)
    signal checkoutBranchRequested(string branchName)

    clip: true

    function findBadgeAtViewportPos(viewportItem, vx, vy) {
        for (let i = 0; i < badgeRepeater.count; ++i) {
            const badge = badgeRepeater.itemAt(i) as RefBadgeBox;
            if (!badge || !badge.visible) continue;
            const pt = viewportItem.mapToItem(badge, vx, vy);
            if (pt.x >= 0 && pt.x <= badge.width && pt.y >= 0 && pt.y <= badge.height) {
                return {
                    name: badge.badgeBranchName,
                    type: badge.badgeType,
                    isHead: badge.badgeIsHead
                };
            }
        }
        return null;
    }

    function closeExtraRefsPopup() {
        if (extraRefsPopup && extraRefsPopup.opened) {
            extraRefsPopup.close();
        }
    }

    readonly property var allDecs: refCell.structuredDecorations || []
    readonly property bool hasBranchBadge: {
        for (let i = 0; i < allDecs.length; ++i) {
            const d = allDecs[i];
            if (d && (d.type === "local" || d.type === "remote")) return true;
        }
        return false;
    }
    readonly property int primaryIndex: {
        for (let i = 0; i < allDecs.length; ++i) {
            if (allDecs[i] && allDecs[i].isHead) return i;
        }
        return 0;
    }
    readonly property var primaryDecs: allDecs.length > 0 ? [allDecs[primaryIndex]] : []
    readonly property var extraDecs: {
        const out = [];
        for (let i = 0; i < allDecs.length; ++i) {
            if (i !== primaryIndex) out.push(allDecs[i]);
        }
        return out;
    }
    readonly property int minConnectorWidth: 8

    Row {
        id: badgeRow
        anchors.left: parent.left
        anchors.leftMargin: 6
        anchors.verticalCenter: parent.verticalCenter
        spacing: 4

        Repeater {
            id: badgeRepeater
            model: refCell.primaryDecs

            delegate: RefBadgeBox {
                id: branchBadge
                required property var modelData
                height: 22
                width: Math.max(24, Math.min(
                    refCell.width - 6 - refCell.minConnectorWidth
                        - (moreChip.visible ? moreChip.width + badgeRow.spacing : 0)
                        - (commitCountBadge.visible ? commitCountBadge.width + countRightConnector.width + 6 : 0),
                    decText.naturalWidth + 14))

                ToolTip.visible: badgeMouse.containsMouse && decText.truncated && refCell.draggingBranchName === ""
                ToolTip.delay: 400
                ToolTip.text: modelData.name || ""
                radius: 4
                property bool isHoveredTarget: (refCell.hoveredTargetBranch !== "" && refCell.draggingBranchName !== "" && UiUtils.isSameBranchRef(refCell.hoveredTargetBranch, modelData.name))
                property bool isBeingDragged: (refCell.draggingBranchName !== "" && refCell.draggingBranchName === modelData.name)
                color: branchBadge.isHoveredTarget
                    ? refCell.theme.accentBlue
                    : (modelData.bgColor || refCell.theme.accentCyan)
                border.color: branchBadge.isHoveredTarget
                    ? refCell.theme.infoText
                    : (modelData.borderColor || refCell.theme.accentCyan)
                border.width: branchBadge.isHoveredTarget ? 2 : 1
                opacity: branchBadge.isBeingDragged ? 0.45 : 1.0
                scale: branchBadge.isHoveredTarget ? 1.08 : 1.0
                Behavior on scale {
                    NumberAnimation { duration: 100 }
                }
                z: 10

                badgeBranchName: modelData.name || ""
                badgeType: modelData.type || "local"
                badgeIsHead: modelData.isHead || false

                BadgeLabel {
                    id: decText
                    anchors.centerIn: parent
                    maxWidth: parent.width - 8
                    leadingIconName: branchBadge.isHoveredTarget ? "merge" : (branchBadge.modelData.iconName || "")
                    trailingIconName: branchBadge.isHoveredTarget ? "" : (branchBadge.modelData.trailingIconName || "")
                    text: branchBadge.isHoveredTarget ? (branchBadge.modelData.name || "") : (branchBadge.modelData.label || branchBadge.modelData.name || "")
                    textColor: branchBadge.isHoveredTarget ? refCell.theme.selectionText : (branchBadge.modelData.fgColor || refCell.theme.selectionText)
                }

                MouseArea {
                    id: badgeMouse
                    anchors.fill: parent
                    acceptedButtons: Qt.RightButton
                    hoverEnabled: true
                    cursorShape: (branchBadge.modelData.type === "local" || branchBadge.modelData.type === "remote") ? Qt.OpenHandCursor : Qt.ArrowCursor

                    onClicked: function (mouse) {
                        if (mouse.button === Qt.RightButton) {
                            if (branchBadge.modelData.type === "stash") {
                                refCell.stashContextMenuRequested(refCell.sha, refCell.subject, branchBadge.modelData.name || refCell.stashSelector || "stash@{0}");
                            } else {
                                refCell.badgeContextMenuRequested(
                                    branchBadge.modelData.name || "",
                                    branchBadge.modelData.type || "local",
                                    branchBadge.modelData.isHead || false,
                                    refCell.sha);
                            }
                        }
                    }
                }
            }
        }

        // "+N" chip: collapses the remaining refs of this commit
        Rectangle {
            id: moreChip
            visible: refCell.extraDecs.length > 0
            height: 22
            width: moreText.implicitWidth + 12
            radius: 4
            color: moreMouse.containsMouse || extraRefsPopup.opened ? refCell.theme.borderHighlight : refCell.theme.cardHover
            border.color: refCell.theme.borderHighlight
            border.width: 1

            Text {
                id: moreText
                anchors.centerIn: parent
                text: "+" + refCell.extraDecs.length
                color: refCell.theme.textSecondary
                font.pixelSize: 11
                font.bold: true
            }

            MouseArea {
                id: moreMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onContainsMouseChanged: {
                    if (containsMouse) {
                        refsPopupCloseTimer.stop();
                        if (refCell.draggingBranchName === "") extraRefsPopup.open();
                    } else {
                        refsPopupCloseTimer.restart();
                    }
                }
                onClicked: {
                    refCell.focusListRequested();
                    refCell.selectCommitByIndexRequested(refCell.rowIndex);
                    refsPopupCloseTimer.stop();
                    extraRefsPopup.open();
                }
            }

            Timer {
                id: refsPopupCloseTimer
                interval: 250
                onTriggered: {
                    if (!moreMouse.containsMouse && !popupHover.hovered) extraRefsPopup.close();
                }
            }

            Popup {
                id: extraRefsPopup
                y: parent.height + 2
                x: 0
                padding: 6
                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

                HoverHandler {
                    id: popupHover
                    onHoveredChanged: {
                        if (hovered) refsPopupCloseTimer.stop();
                        else refsPopupCloseTimer.restart();
                    }
                }
                background: Rectangle {
                    color: refCell.theme.canvas
                    border.color: refCell.theme.borderHighlight
                    border.width: 1
                    radius: 6
                }

                contentItem: Column {
                    spacing: 4

                    Text {
                        text: qsTr("References (%1)").arg(refCell.allDecs.length)
                        color: refCell.theme.textMuted
                        font.pixelSize: 10
                        font.bold: true
                        bottomPadding: 2
                    }

                    Repeater {
                        model: refCell.allDecs

                        delegate: Rectangle {
                            id: extraRefBadge
                            required property var modelData
                            required property int index
                            readonly property bool isPrimary: index === refCell.primaryIndex
                            height: 22
                            width: Math.min(360, extraText.naturalWidth + 14)
                            radius: 4
                            color: modelData.bgColor || refCell.theme.accentBlue
                            border.color: (extraMouse.containsMouse || isPrimary) ? refCell.theme.selectionText : (modelData.borderColor || refCell.theme.accentCyan)
                            border.width: isPrimary ? 2 : 1

                            BadgeLabel {
                                id: extraText
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.left: parent.left
                                anchors.leftMargin: 7
                                maxWidth: parent.width - 14
                                leadingIconName: extraRefBadge.modelData.iconName || ""
                                trailingIconName: extraRefBadge.modelData.trailingIconName || ""
                                text: extraRefBadge.modelData.label || extraRefBadge.modelData.name || ""
                                textColor: extraRefBadge.modelData.fgColor || refCell.theme.selectionText
                            }

                            MouseArea {
                                id: extraMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                cursorShape: Qt.PointingHandCursor
                                onClicked: function (mouse) {
                                    if (mouse.button === Qt.RightButton && extraRefBadge.modelData.type) {
                                        extraRefsPopup.close();
                                        refCell.badgeContextMenuRequested(
                                            extraRefBadge.modelData.name || "",
                                            extraRefBadge.modelData.type || "local",
                                            extraRefBadge.modelData.isHead || false,
                                            refCell.sha);
                                    }
                                }
                                onDoubleClicked: function (mouse) {
                                    if (mouse.button === Qt.LeftButton
                                            && (extraRefBadge.modelData.type === "local" || extraRefBadge.modelData.type === "remote")) {
                                        extraRefsPopup.close();
                                        refCell.checkoutBranchRequested(extraRefBadge.modelData.name);
                                    }
                                }
                            }
                        }
                    }

                    Text {
                        text: qsTr("Double-click: checkout · Right-click: actions")
                        color: refCell.theme.textPlaceholder
                        font.pixelSize: 9
                        topPadding: 2
                    }
                }
            }
        }

        // Hover-only branch indicator for commits without a branch tip stopped here
        Rectangle {
            id: hoverBranchBadge
            readonly property int usedWidth:
                (badgeRepeater.count > 0 && badgeRepeater.itemAt(0) ? badgeRepeater.itemAt(0).width + badgeRow.spacing : 0)
                + (moreChip.visible ? moreChip.width + badgeRow.spacing : 0)
                + (commitCountBadge.visible ? commitCountBadge.width + countRightConnector.width + 6 : 0)
            readonly property int desiredWidth: Math.min(
                Math.max(0, refCell.width - 6 - refCell.minConnectorWidth - usedWidth),
                hoverBranchText.naturalWidth + 14)

            visible: refCell.showHoverBranchBadge && desiredWidth >= 28
            height: 22
            width: visible ? desiredWidth : 0
            radius: 4
            color: refCell.inferredBranchBgColor || Qt.alpha(refCell.theme.surfaceElevated, 0.8)
            border.color: refCell.inferredBranchColor || refCell.graphColor || refCell.theme.accentCyan
            border.width: 1
            opacity: 0.88
            clip: true

            BadgeLabel {
                id: hoverBranchText
                anchors.centerIn: parent
                maxWidth: Math.max(0, parent.width - 8)
                leadingIconName: "branch"
                text: refCell.inferredBranch
                textColor: refCell.theme.textSecondary
                fontWeight: Font.DemiBold
            }
        }
    }

    // Horizontal connecting line from the badges to the commit count pill (or graph column)
    Rectangle {
        anchors.left: badgeRow.right
        anchors.leftMargin: 2
        anchors.right: commitCountBadge.visible ? commitCountBadge.left : parent.right
        anchors.rightMargin: commitCountBadge.visible ? 2 : 0
        anchors.verticalCenter: parent.verticalCenter
        height: 2
        color: refCell.isStash
            ? refCell.theme.warning
            : (refCell.allDecs.length > 0
                ? (refCell.graphColor || refCell.theme.accentCyan)
                : (refCell.inferredBranchColor || refCell.graphColor || refCell.theme.accentCyan))
        opacity: (refCell.allDecs.length > 0) ? 1.0 : 0.45
        visible: refCell.allDecs.length > 0 || hoverBranchBadge.visible
    }

    // Commit count pill ("x commit") inline along the connector before the graph
    Rectangle {
        id: commitCountBadge
        readonly property bool isHoverCount: refCell.branchCommitCount === 0 && refCell.hoverCommitCount > 0
        readonly property int displayCount: refCell.branchCommitCount > 0
            ? refCell.branchCommitCount
            : refCell.hoverCommitCount
        visible: displayCount > 0
            && (refCell.allDecs.length > 0 || refCell.showHoverBranchBadge)
            && refCell.width >= 165
        anchors.right: countRightConnector.left
        anchors.rightMargin: 2
        anchors.verticalCenter: parent.verticalCenter
        height: 18
        width: visible ? (commitCountText.implicitWidth + 12) : 0
        radius: 9
        color: refCell.theme.surfaceElevated
        border.color: isHoverCount
            ? (refCell.inferredBranchColor || refCell.graphColor || refCell.theme.accentCyan)
            : (refCell.graphColor || refCell.theme.accentCyan)
        border.width: 1
        opacity: isHoverCount ? 0.85 : 1.0
        z: 5

        Text {
            id: commitCountText
            anchors.centerIn: parent
            text: qsTr("%1 commits").arg(commitCountBadge.displayCount)
            color: refCell.theme.textSecondary
            font.pixelSize: 10
            font.weight: Font.Medium
        }

        HoverHandler {
            id: commitCountHover
        }

        ToolTip.visible: commitCountHover.hovered
        ToolTip.delay: 400
        ToolTip.text: commitCountBadge.isHoverCount
            ? (commitCountBadge.displayCount === 1
                ? qsTr("1 commit up to this point (rev-list --count)")
                : (qsTr("%1 commits up to this point (rev-list --count)").arg(commitCountBadge.displayCount)))
            : (commitCountBadge.displayCount === 1
                ? qsTr("1 commit in total on this branch (rev-list --count)")
                : (qsTr("%1 commits in total on this branch (rev-list --count)").arg(commitCountBadge.displayCount)))
    }

    // Short connecting segment between the commit count pill and the graph column
    Rectangle {
        id: countRightConnector
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        width: 10
        height: 2
        color: refCell.isStash
            ? refCell.theme.warning
            : (commitCountBadge.isHoverCount
                ? (refCell.inferredBranchColor || refCell.graphColor || refCell.theme.accentCyan)
                : (refCell.graphColor || refCell.theme.accentCyan))
        opacity: commitCountBadge.isHoverCount ? 0.45 : 1.0
        visible: commitCountBadge.visible
    }
}
