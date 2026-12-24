import QtQuick
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

Rectangle {
    id: commitRow

    required property FluxTheme theme
    property var branchManager: null
    property var selectedCommit: null
    property bool isMultiSelectMode: false
    property string draggingBranchName: ""
    property string hoveredTargetBranch: ""
    property int effBranchTagWidth: 220
    property int effGraphWidth: 80
    property int effAuthorWidth: 130
    property int effDateWidth: 155
    property bool showInlineCommitDescription: false

    required property string sha
    required property string subject
    required property string body
    required property string authorName
    required property string authorDate
    required property string authorDateFormatted
    required property string authorAvatarUrl
    required property string authorInitials
    required property var structuredDecorations
    required property int graphLane
    required property string graphColor
    required property var graphRoutes
    required property bool isMerge
    required property bool isStash
    required property string stashSelector
    required property int branchCommitCount
    required property string inferredBranch
    required property string inferredBranchColor
    required property string inferredBranchBgColor
    // Line history: what this commit did to the followed block
    required property bool touchesSelection
    required property int lineAdditions
    required property int lineDeletions
    required property int index

    signal focusListRequested()
    signal handleCommitRowClickRequested(int rowIndex, int modifiers)
    signal selectCommitByIndexRequested(int rowIndex)
    signal wipContextMenuRequested()
    signal stashContextMenuRequested(string sha, string subject, string selector)
    signal commitContextMenuRequested(string sha, string subject, var decorations)
    signal badgeContextMenuRequested(string name, string badgeType, bool isCurrentHead, string commitSha)
    signal checkoutBranchRequested(string branchName)
    signal popupBranchDragStarted(string branchName)
    signal popupBranchDragMoved(Item sourceItem, real sx, real sy)
    signal popupBranchDragFinished(Item sourceItem, real sx, real sy)
    signal popupBranchDragCanceled()

    ListView.delayRemove: refCell.isPopupDragging

    function hasBranchDecoration(decs, branchName) {
        if (!decs || !branchName) return false;
        for (let i = 0; i < decs.length; ++i) {
            const d = decs[i];
            if (d && (d.name === branchName || UiUtils.isSameBranchRef(d.name, branchName))) {
                return true;
            }
        }
        return false;
    }

    function findBadgeAtViewportPos(viewportItem, vx, vy) {
        return refCell.findBadgeAtViewportPos(viewportItem, vx, vy);
    }

    function closeExtraRefsPopup() {
        refCell.closeExtraRefsPopup();
    }

    height: 36

    readonly property int _msRev: commitRow.branchManager ? commitRow.branchManager.multiSelectRevision : 0
    readonly property bool isMultiRawSelected: (_msRev >= 0 && commitRow.isMultiSelectMode && commitRow.branchManager && commitRow.branchManager.isShaSelected(commitRow.sha))
    readonly property bool isMultiEffSelected: (_msRev >= 0 && commitRow.isMultiSelectMode && commitRow.branchManager && commitRow.branchManager.isShaEffectivelySelected(commitRow.sha))
    property bool isSelected: commitRow.isMultiSelectMode
        ? commitRow.isMultiEffSelected
        : (commitRow.selectedCommit && commitRow.selectedCommit.sha === commitRow.sha)
    property bool isHoveredTargetRow: (commitRow.draggingBranchName !== "" && commitRow.hoveredTargetBranch !== "" && commitRow.structuredDecorations && commitRow.structuredDecorations.length > 0 && commitRow.hasBranchDecoration(commitRow.structuredDecorations, commitRow.hoveredTargetBranch))
    // File history: the list is filtered, lanes and branch tips say little, so every commit shows its branch
    readonly property bool isFileHistory: Boolean(commitRow.branchManager && commitRow.branchManager.fileHistoryPath !== "")
    readonly property bool isLineHistory: Boolean(commitRow.branchManager && commitRow.branchManager.lineHistoryActive)
    readonly property bool showHoverBranchBadge: (rowHover.hovered || commitRow.isFileHistory || commitRow.isLineHistory)
        && commitRow.draggingBranchName === ""
        && commitRow.sha !== "WIP"
        && !commitRow.isStash
        && commitRow.inferredBranch !== ""
        && !refCell.hasBranchBadge
    readonly property int hoverCommitCount: (commitRow.showHoverBranchBadge && !commitRow.isFileHistory && !commitRow.isLineHistory
        && commitRow.branchManager && commitRow.branchManager.commitHistory
        && commitRow.branchManager.commitHistory.reachableCommitCount)
        ? commitRow.branchManager.commitHistory.reachableCommitCount(commitRow.sha)
        : 0
    readonly property string inlineDescription: (commitRow.showInlineCommitDescription
        && commitRow.sha !== "WIP"
        && !commitRow.isStash
        && commitRow.body.length > 0)
        ? commitRow.body.replace(/\s+/g, " ").trim()
        : ""

    HoverHandler {
        id: rowHover
    }

    color: commitRow.isHoveredTargetRow
        ? Qt.alpha(commitRow.theme.accentBlue, 0.33)
        : (isSelected
            ? commitRow.theme.infoBg
            : (commitRow.isMultiRawSelected
                ? Qt.alpha(commitRow.theme.surfaceElevated, 0.7)
                : (rowHover.hovered ? Qt.alpha(commitRow.theme.surfaceElevated, 0.55) : "transparent")))
    border.color: commitRow.isHoveredTargetRow ? commitRow.theme.accentCyan : "transparent"
    border.width: commitRow.isHoveredTargetRow ? 1.5 : 0

    // Active left border accent on selection
    Rectangle {
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 3
        color: commitRow.isSelected ? commitRow.theme.accentCyan : commitRow.theme.textMuted
        visible: commitRow.isSelected || commitRow.isMultiRawSelected
    }

    MouseArea {
        id: rowMouse
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: function (mouse) {
            commitRow.focusListRequested();
            if (mouse.button === Qt.LeftButton) {
                commitRow.handleCommitRowClickRequested(commitRow.index, mouse.modifiers);
                return;
            }
            commitRow.selectCommitByIndexRequested(commitRow.index);
            if (mouse.button === Qt.RightButton) {
                if (commitRow.sha === "WIP") {
                    commitRow.wipContextMenuRequested();
                } else if (commitRow.isStash === true) {
                    commitRow.stashContextMenuRequested(commitRow.sha, commitRow.subject, commitRow.stashSelector || "stash@{0}");
                } else {
                    commitRow.commitContextMenuRequested(commitRow.sha, commitRow.subject, commitRow.structuredDecorations);
                }
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0
        // Line history, "all file commits": the ones that left the block alone fade out
        opacity: commitRow.isLineHistory && !commitRow.touchesSelection ? 0.45 : 1.0

        // COL 1: BRANCH / TAG
        CommitGraphRefCell {
            id: refCell
            Layout.preferredWidth: commitRow.effBranchTagWidth
            Layout.minimumWidth: commitRow.effBranchTagWidth
            Layout.maximumWidth: commitRow.effBranchTagWidth
            Layout.fillHeight: true
            theme: commitRow.theme
            sha: commitRow.sha
            subject: commitRow.subject
            stashSelector: commitRow.stashSelector
            isStash: commitRow.isStash
            graphColor: commitRow.graphColor
            branchCommitCount: commitRow.branchCommitCount
            hoverCommitCount: commitRow.hoverCommitCount
            showHoverBranchBadge: commitRow.showHoverBranchBadge
            inferredBranch: commitRow.inferredBranch
            inferredBranchColor: commitRow.inferredBranchColor
            inferredBranchBgColor: commitRow.inferredBranchBgColor
            structuredDecorations: commitRow.structuredDecorations
            rowIndex: commitRow.index
            draggingBranchName: commitRow.draggingBranchName
            hoveredTargetBranch: commitRow.hoveredTargetBranch

            onFocusListRequested: commitRow.focusListRequested()
            onSelectCommitByIndexRequested: function (idx) { commitRow.selectCommitByIndexRequested(idx); }
            onStashContextMenuRequested: function (s, sub, sel) { commitRow.stashContextMenuRequested(s, sub, sel); }
            onBadgeContextMenuRequested: function (n, bt, ih, cs) { commitRow.badgeContextMenuRequested(n, bt, ih, cs); }
            onCheckoutBranchRequested: function (bn) { commitRow.checkoutBranchRequested(bn); }
            onPopupBranchDragStarted: function (bn) { commitRow.popupBranchDragStarted(bn); }
            onPopupBranchDragMoved: function (srcItem, sx, sy) { commitRow.popupBranchDragMoved(srcItem, sx, sy); }
            onPopupBranchDragFinished: function (srcItem, sx, sy) { commitRow.popupBranchDragFinished(srcItem, sx, sy); }
            onPopupBranchDragCanceled: commitRow.popupBranchDragCanceled()
        }

        // COL 2: GRAPH (Multi-Lane Git DAG Graph)
        CommitGraphLaneCell {
            visible: commitRow.effGraphWidth > 0
            Layout.preferredWidth: commitRow.effGraphWidth
            Layout.minimumWidth: commitRow.effGraphWidth
            Layout.maximumWidth: commitRow.effGraphWidth
            Layout.fillHeight: true
            theme: commitRow.theme
            sha: commitRow.sha
            isMerge: commitRow.isMerge
            isStash: commitRow.isStash
            graphLane: commitRow.graphLane
            graphColor: commitRow.graphColor
            graphRoutes: commitRow.graphRoutes
            structuredDecorations: commitRow.structuredDecorations
            inferredBranchColor: commitRow.inferredBranchColor
            authorAvatarUrl: commitRow.authorAvatarUrl
            authorInitials: commitRow.authorInitials
            isSelected: commitRow.isSelected
            isHoveredTargetRow: commitRow.isHoveredTargetRow
            isRowHovered: rowMouse.containsMouse
            showHoverConnector: commitRow.showHoverBranchBadge && !refCell.hasBranchBadge
        }

        // COL 3: COMMIT MESSAGE
        Item {
            id: messageCell
            Layout.fillWidth: true
            Layout.minimumWidth: 140
            Layout.fillHeight: true
            clip: true

            // Line history: lines of the block added / removed by this commit
            Row {
                id: blockStats
                visible: commitRow.isLineHistory && commitRow.touchesSelection
                    && (commitRow.lineAdditions > 0 || commitRow.lineDeletions > 0)
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Text {
                    text: "+" + commitRow.lineAdditions
                    color: commitRow.theme.success
                    font.pixelSize: 10
                    font.bold: true
                }
                Text {
                    text: "−" + commitRow.lineDeletions
                    color: commitRow.theme.danger
                    font.pixelSize: 10
                    font.bold: true
                }
            }

            readonly property real rightEdge: blockStats.visible
                ? (messageCell.width - blockStats.width - 16)
                : (messageCell.width - 8)
            readonly property real availableMessageWidth: Math.max(0, rightEdge - 8)
            readonly property real subjectWidth: Math.min(subjectText.implicitWidth, availableMessageWidth)
            readonly property real descriptionGap: 10
            readonly property real remainingDescriptionWidth: availableMessageWidth - subjectWidth - descriptionGap
            readonly property bool showDescriptionText: commitRow.inlineDescription.length > 0
                && remainingDescriptionWidth >= 24

            Text {
                id: subjectText
                objectName: "commitSubjectText"
                x: 8
                width: messageCell.subjectWidth
                anchors.verticalCenter: parent.verticalCenter
                text: commitRow.subject || qsTr("(No message)")
                color: (commitRow.sha === "WIP")
                    ? commitRow.theme.warning
                    : (commitRow.isStash
                        ? (commitRow.isSelected ? commitRow.theme.selectionText : commitRow.theme.warningText)
                        : (commitRow.isSelected ? commitRow.theme.selectionText : commitRow.theme.textPrimary))
                font.bold: (commitRow.sha === "WIP") || commitRow.isStash || commitRow.isSelected
                font.italic: (commitRow.sha === "WIP") || commitRow.isStash
                font.pixelSize: 12
                elide: Text.ElideRight
            }

            Text {
                id: descriptionText
                objectName: "commitInlineDescriptionText"
                visible: messageCell.showDescriptionText
                x: 8 + messageCell.subjectWidth + messageCell.descriptionGap
                width: Math.max(0, messageCell.remainingDescriptionWidth)
                anchors.baseline: subjectText.baseline
                text: commitRow.inlineDescription
                color: commitRow.isSelected ? commitRow.theme.textSecondary : commitRow.theme.textMuted
                font.pixelSize: 11
                elide: Text.ElideRight
            }
        }

        // COL 4: AUTHOR
        Item {
            Layout.preferredWidth: commitRow.effAuthorWidth
            Layout.minimumWidth: commitRow.effAuthorWidth
            Layout.maximumWidth: commitRow.effAuthorWidth
            Layout.fillHeight: true

            Text {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                text: (commitRow.sha === "WIP") ? qsTr("Local changes") : (commitRow.authorName || "")
                color: (commitRow.sha === "WIP") ? commitRow.theme.warning : commitRow.theme.textSecondary
                font.pixelSize: 11
                elide: Text.ElideRight
            }
        }

        // COL 5: COMMIT DATE / TIME
        Item {
            Layout.preferredWidth: commitRow.effDateWidth
            Layout.minimumWidth: commitRow.effDateWidth
            Layout.maximumWidth: commitRow.effDateWidth
            Layout.fillHeight: true

            Text {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: 8
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                text: (commitRow.sha === "WIP") ? qsTr("Now") : (commitRow.authorDateFormatted || commitRow.authorDate || "")
                color: commitRow.theme.textSecondary
                font.pixelSize: 11
                elide: Text.ElideRight
            }
        }
    }
}
