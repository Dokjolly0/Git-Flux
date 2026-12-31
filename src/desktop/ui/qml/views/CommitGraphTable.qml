import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

ColumnLayout {
    id: graphCol
    readonly property FluxTheme theme: Theme

    property Item dockHost: null
    property var branchManager: null
    property var selectedCommit: null
    property bool isMultiSelectMode: false
    property string draggingBranchName: ""
    property string hoveredTargetBranch: ""
    property Item coordinateHost: graphCol
    property bool showInlineCommitDescription: (typeof settingsVm !== "undefined" && settingsVm)
        ? settingsVm.showInlineCommitDescription
        : false

    readonly property int commitCount: commitTableListView.count
    readonly property int currentCommitIndex: commitTableListView.currentIndex
    readonly property int filterTextLength: searchHeader.filterTextLength

    signal openFileHistoryRequested()
    signal clearFileHistoryRequested()
    signal clearLineHistoryRequested()
    signal createBranchRequested(string startPoint)
    signal selectCommitByIndexRequested(int rowIndex)
    signal handleCommitRowClickRequested(int rowIndex, int modifiers)
    signal wipContextMenuRequested()
    signal stashContextMenuRequested(string sha, string subject, string selector)
    signal commitContextMenuRequested(string sha, string subject, var decorations)
    signal badgeContextMenuRequested(string name, string badgeType, bool isCurrentHead, string commitSha)
    signal checkoutBranchRequested(string branchName)
    signal branchDragStarted(string branchName)
    signal branchDragMoved(real hostX, real hostY)
    // targetChoices: every branch of the row the drop can go to when the cursor was not on one badge (more than one
    // means the user picks); just the target otherwise.
    signal branchDragDropped(string sourceBranch, string targetBranch, real hostX, real hostY, var targetChoices)
    signal branchDragCleared()
    signal hoveredTargetRefreshRequested()
    signal multiSelectionClearRequested()

    spacing: 0

    function clearFilterText() { searchHeader.clearFilterText(); }
    function focusCommitSearch() { searchHeader.focusSearch(); }
    function focusCommitList() { commitTableListView.forceActiveFocus(); }

    function setCurrentIndexAndContain(idx) {
        commitTableListView.currentIndex = idx;
        commitTableListView.positionViewAtIndex(idx, ListView.Contain);
    }

    function setCurrentIndexOnly(idx) {
        commitTableListView.currentIndex = idx;
    }

    function resetDragOverlay() {
        branchDragOverlay.resetPendingState();
    }

    function isSameBranchRef(a, b) { return UiUtils.isSameBranchRef(a, b); }

    // Ends a branch drag released at `pt` (coordinateHost): the drop goes to the badge under the cursor, or
    // offers every branch of the row when there are several.
    function finishBranchDrop(pt) {
        const src = graphCol.draggingBranchName;
        const tgt = graphCol.hoveredTargetBranch;
        const choices = src ? graphCol.dropTargetsAtHostPos(graphCol.coordinateHost, pt.x, pt.y, src) : [];
        graphCol.branchDragCleared();
        if (src && tgt && !graphCol.isSameBranchRef(src, tgt)) {
            graphCol.branchDragDropped(src, tgt, pt.x, pt.y, choices.length > 0 ? choices : [tgt]);
        }
    }

    // Row under a point of `hostItem` and the point in list coordinates, or null outside the list.
    function rowAtHostPos(hostItem, hostX, hostY) {
        if (!graphCol.branchManager || !graphCol.branchManager.commitHistory || !hostItem) return null;
        const listPt = hostItem.mapToItem(commitTableListView, hostX, hostY);
        if (listPt.x < 0 || listPt.x > commitTableListView.width ||
            listPt.y < 0 || listPt.y > commitTableListView.height) {
            return null;
        }
        const visualY = listPt.y + commitTableListView.contentY;
        let rowIndex = commitTableListView.indexAt(listPt.x + commitTableListView.contentX, visualY);
        if (rowIndex === -1) {
            rowIndex = Math.floor((visualY - commitTableListView.originY) / 36);
        }
        if (rowIndex < 0 || rowIndex >= commitTableListView.count) {
            return null;
        }
        return { rowIndex: rowIndex, listPt: listPt };
    }

    // Branch badge right under the point (local or remote, not `excludedBranch`), or "".
    function exactBadgeAtRow(row, excludedBranch) {
        if (row.listPt.x > graphCol.effBranchTagWidth) return "";
        const rowItem = commitTableListView.itemAtIndex(row.rowIndex) as CommitGraphRowDelegate;
        if (!rowItem || !rowItem.findBadgeAtViewportPos) return "";
        const hitBadge = rowItem.findBadgeAtViewportPos(commitTableListView, row.listPt.x, row.listPt.y);
        if (hitBadge && (hitBadge.type === "local" || hitBadge.type === "remote") &&
            hitBadge.name && !graphCol.isSameBranchRef(hitBadge.name, excludedBranch)) {
            return hitBadge.name;
        }
        return "";
    }

    // Every branch of the row a drop can go to, local ones first.
    function targetBranchesAtRow(rowIndex, excludedBranch) {
        const model = graphCol.branchManager.commitHistory;
        if (model.targetBranchesAt) {
            return model.targetBranchesAt(rowIndex, excludedBranch);
        }
        const commit = model.getCommit(rowIndex);
        if (!commit || !commit.structuredDecorations) return [];
        const decs = commit.structuredDecorations;
        const locals = [];
        const remotes = [];
        for (let i = 0; i < decs.length; ++i) {
            const d = decs[i];
            if (!d || !d.name || graphCol.isSameBranchRef(d.name, excludedBranch)) continue;
            if (d.type === "local") locals.push(d.name);
            else if (d.type === "remote") remotes.push(d.name);
        }
        return locals.concat(remotes);
    }

    // Target highlighted while dragging: the badge under the cursor, else the first branch of the row.
    function findBranchAtHostPos(hostItem, hostX, hostY, excludedBranch) {
        const row = graphCol.rowAtHostPos(hostItem, hostX, hostY);
        if (!row) return "";
        const exact = graphCol.exactBadgeAtRow(row, excludedBranch);
        if (exact !== "") return exact;
        const targets = graphCol.targetBranchesAtRow(row.rowIndex, excludedBranch);
        return targets.length > 0 ? targets[0] : "";
    }

    // What a drop at the point can target: the badge under the cursor alone, or every branch of the row.
    function dropTargetsAtHostPos(hostItem, hostX, hostY, excludedBranch) {
        const row = graphCol.rowAtHostPos(hostItem, hostX, hostY);
        if (!row) return [];
        const exact = graphCol.exactBadgeAtRow(row, excludedBranch);
        if (exact !== "") return [exact];
        const targets = graphCol.targetBranchesAtRow(row.rowIndex, excludedBranch);
        const list = [];
        for (let i = 0; i < targets.length; ++i) list.push(targets[i]);
        return list;
    }

    readonly property int maxGraphLanes: (graphCol.branchManager && graphCol.branchManager.commitHistory) ? graphCol.branchManager.commitHistory.maxLanes : 1
    readonly property int preferredBranchColWidth: (graphCol.branchManager && graphCol.branchManager.commitHistory)
        ? graphCol.branchManager.commitHistory.preferredBranchColWidth : 220
    readonly property int preferredMessageColWidth: (graphCol.branchManager && graphCol.branchManager.commitHistory)
        ? graphCol.branchManager.commitHistory.preferredMessageColWidth : 280
    readonly property int autoGraphColWidth: Math.max(60, Math.min(260, 24 + graphCol.maxGraphLanes * 22))
    property int customGraphColWidth: -1
    readonly property int defaultBranchTagColWidth: 220
    property int customBranchTagColWidth: -1
    readonly property int graphColWidth: customGraphColWidth > 0 ? customGraphColWidth : autoGraphColWidth
    property int authorColWidth: 130
    property int dateColWidth: 155
    property string activeResizingCol: ""

    readonly property real commitTableTotalWidth: Math.max(480, commitTableListView.width)
    // Line history: a linear list of the commits of one block, the graph column says nothing there
    readonly property bool hideGraphColumn: Boolean(graphCol.branchManager && graphCol.branchManager.lineHistoryActive)
    readonly property var effectiveColWidths: {
        const minBranch = 90;
        const maxAutoBranch = 480;
        const minGraph = graphCol.hideGraphColumn ? 0 : 48;
        const minMsg = 140;
        const minAuthor = 70;
        const minDate = 95;
        const availFixed = Math.max(minBranch + minGraph + minAuthor + minDate, graphCol.commitTableTotalWidth - minMsg);
        const wantGraph = graphCol.hideGraphColumn ? 0 : Math.max(minGraph, graphCol.graphColWidth);
        const wantAuthor = Math.max(minAuthor, graphCol.authorColWidth);
        const wantDate = Math.max(minDate, graphCol.dateColWidth);

        let wantBranch;
        if (graphCol.customBranchTagColWidth > 0) {
            wantBranch = Math.max(minBranch, graphCol.customBranchTagColWidth);
        } else {
            const prefBranch = Math.max(minBranch, Math.min(maxAutoBranch, graphCol.preferredBranchColWidth));
            const prefMsg = Math.max(minMsg, graphCol.preferredMessageColWidth);
            const availForBranchAndMsg = Math.max(minBranch + minMsg, graphCol.commitTableTotalWidth - (wantGraph + wantAuthor + wantDate));
            if (prefBranch + prefMsg <= availForBranchAndMsg) {
                // Both branches and P95 commit subjects fit: size branch column tightly to its content.
                wantBranch = prefBranch;
            } else {
                // Content is tighter than viewport: shrink below default if branches are short, or
                // expand beyond default only by the actual slack left after P95 commit subjects.
                const baseBranch = Math.min(graphCol.defaultBranchTagColWidth, prefBranch);
                const msgAtBase = availForBranchAndMsg - baseBranch;
                const slack = Math.max(0, msgAtBase - prefMsg);
                wantBranch = Math.min(prefBranch, baseBranch + slack);
            }
        }

        const wantSum = wantBranch + wantGraph + wantAuthor + wantDate;
        if (wantSum <= availFixed) {
            return { branch: wantBranch, graph: wantGraph, author: wantAuthor, date: wantDate };
        }
        const excess = wantSum - availFixed;
        const shrinkable = (wantBranch - minBranch) + (wantGraph - minGraph)
            + (wantAuthor - minAuthor) + (wantDate - minDate);
        const ratio = shrinkable > 0 ? Math.min(1.0, excess / shrinkable) : 0;
        return {
            branch: Math.round(wantBranch - (wantBranch - minBranch) * ratio),
            graph: Math.round(wantGraph - (wantGraph - minGraph) * ratio),
            author: Math.round(wantAuthor - (wantAuthor - minAuthor) * ratio),
            date: Math.round(wantDate - (wantDate - minDate) * ratio)
        };
    }
    readonly property int effBranchTagWidth: effectiveColWidths.branch
    readonly property int effGraphWidth: effectiveColWidths.graph
    readonly property int effAuthorWidth: effectiveColWidths.author
    readonly property int effDateWidth: effectiveColWidths.date

    function resetTableColumnWidths() {
        customBranchTagColWidth = -1;
        customGraphColWidth = -1;
        authorColWidth = 130;
        dateColWidth = 155;
    }

    CommitGraphSearchHeader {
        dockHost: graphCol.dockHost
        id: searchHeader
        Layout.fillWidth: true
        theme: graphCol.theme
        branchManager: graphCol.branchManager
        isMultiSelectMode: graphCol.isMultiSelectMode
        onOpenFileHistoryRequested: graphCol.openFileHistoryRequested()
        onClearFileHistoryRequested: graphCol.clearFileHistoryRequested()
        onClearLineHistoryRequested: graphCol.clearLineHistoryRequested()
        onCreateBranchRequested: function (sp) { graphCol.createBranchRequested(sp); }
        onEscapePressedRequested: commitTableListView.forceActiveFocus()
    }

    CommitGraphColumnHeader {
        Layout.fillWidth: true
        Layout.preferredHeight: 32
        theme: graphCol.theme
        coordinateHost: graphCol.coordinateHost
        contentWidth: commitTableListView.width
        effBranchTagWidth: graphCol.effBranchTagWidth
        effGraphWidth: graphCol.effGraphWidth
        effAuthorWidth: graphCol.effAuthorWidth
        effDateWidth: graphCol.effDateWidth
        onResizeStateChanged: function (colKey) { graphCol.activeResizingCol = colKey; }
        onBranchTagWidthUpdated: function (w) { graphCol.customBranchTagColWidth = w; }
        onBranchTagWidthReset: graphCol.customBranchTagColWidth = -1
        onGraphWidthUpdated: function (w) { graphCol.customGraphColWidth = w; }
        onGraphWidthReset: graphCol.customGraphColWidth = -1
        onAuthorWidthUpdated: function (w) { graphCol.authorColWidth = w; }
        onAuthorWidthReset: graphCol.authorColWidth = 130
        onDateWidthUpdated: function (w) { graphCol.dateColWidth = w; }
        onDateWidthReset: graphCol.dateColWidth = 155
        onResetAllWidthsRequested: graphCol.resetTableColumnWidths()
    }

    // Commit Table List + Persistent Branch Drag Controller
    Item {
        Layout.fillWidth: true
        Layout.fillHeight: true

        ListView {
            id: commitTableListView
            SmoothWheelScroller {}
            anchors.fill: parent
            clip: true
            model: graphCol.branchManager ? graphCol.branchManager.commitHistory : null
            boundsBehavior: Flickable.StopAtBounds
            maximumFlickVelocity: 6000
            flickDeceleration: 1000
            ScrollBar.vertical: FluxScrollBar {}
            focus: true
            keyNavigationWraps: false
            onContentYChanged: {
                if (graphCol.draggingBranchName !== "") {
                    graphCol.hoveredTargetRefreshRequested();
                }
            }
            Keys.onUpPressed: function (event) {
                if (commitTableListView.currentIndex > 0) {
                    if ((event.modifiers & Qt.ShiftModifier) !== 0) {
                        graphCol.handleCommitRowClickRequested(commitTableListView.currentIndex - 1, Qt.ShiftModifier);
                    } else {
                        graphCol.selectCommitByIndexRequested(commitTableListView.currentIndex - 1);
                    }
                }
                event.accepted = true;
            }
            Keys.onDownPressed: function (event) {
                if (commitTableListView.currentIndex < commitTableListView.count - 1) {
                    if ((event.modifiers & Qt.ShiftModifier) !== 0) {
                        graphCol.handleCommitRowClickRequested(commitTableListView.currentIndex + 1, Qt.ShiftModifier);
                    } else {
                        graphCol.selectCommitByIndexRequested(commitTableListView.currentIndex + 1);
                    }
                }
                event.accepted = true;
            }
            // Keys handlers accept the event by default: hand Escape on to the panel when unused
            // (it closes the diff, clears the search, leaves the file history).
            Keys.onEscapePressed: function (event) {
                if (graphCol.isMultiSelectMode) {
                    graphCol.multiSelectionClearRequested();
                    event.accepted = true;
                } else {
                    event.accepted = false;
                }
            }

            delegate: CommitGraphRowDelegate {
                width: commitTableListView.width
                theme: graphCol.theme
                branchManager: graphCol.branchManager
                selectedCommit: graphCol.selectedCommit
                isMultiSelectMode: graphCol.isMultiSelectMode
                draggingBranchName: graphCol.draggingBranchName
                hoveredTargetBranch: graphCol.hoveredTargetBranch
                effBranchTagWidth: graphCol.effBranchTagWidth
                effGraphWidth: graphCol.effGraphWidth
                effAuthorWidth: graphCol.effAuthorWidth
                effDateWidth: graphCol.effDateWidth
                showInlineCommitDescription: graphCol.showInlineCommitDescription

                onFocusListRequested: commitTableListView.forceActiveFocus()
                onHandleCommitRowClickRequested: function (rowIdx, mods) { graphCol.handleCommitRowClickRequested(rowIdx, mods); }
                onSelectCommitByIndexRequested: function (rowIdx) { graphCol.selectCommitByIndexRequested(rowIdx); }
                onWipContextMenuRequested: graphCol.wipContextMenuRequested()
                onStashContextMenuRequested: function (s, sub, sel) { graphCol.stashContextMenuRequested(s, sub, sel); }
                onCommitContextMenuRequested: function (s, sub, decs) { graphCol.commitContextMenuRequested(s, sub, decs); }
                onBadgeContextMenuRequested: function (n, bt, ih, cs) { graphCol.badgeContextMenuRequested(n, bt, ih, cs); }
                onCheckoutBranchRequested: function (bn) { graphCol.checkoutBranchRequested(bn); }
                onPopupBranchDragStarted: function (bn) {
                    branchDragOverlay.isPopupDragging = true;
                    graphCol.branchDragStarted(bn);
                }
                onPopupBranchDragMoved: function (srcItem, sx, sy) {
                    if (!srcItem) return;
                    const vp = srcItem.mapToItem(branchDragOverlay, sx, sy);
                    branchDragOverlay.lastViewportX = vp.x;
                    branchDragOverlay.lastViewportY = vp.y;
                    const pt = srcItem.mapToItem(graphCol.coordinateHost, sx, sy);
                    graphCol.branchDragMoved(pt.x, pt.y);
                }
                onPopupBranchDragFinished: function (srcItem, sx, sy) {
                    const pt = srcItem
                        ? srcItem.mapToItem(graphCol.coordinateHost, sx, sy)
                        : Qt.point(0, 0);
                    graphCol.branchDragMoved(pt.x, pt.y);
                    graphCol.finishBranchDrop(pt);
                }
                onPopupBranchDragCanceled: graphCol.branchDragCleared()
            }

            // Active column resize vertical guide overlay
            Rectangle {
                visible: graphCol.activeResizingCol !== ""
                z: 20
                y: 0
                height: commitTableListView.height
                width: 1
                color: graphCol.theme.info
                opacity: 0.55
                x: {
                    if (graphCol.activeResizingCol === "branch") return graphCol.effBranchTagWidth;
                    if (graphCol.activeResizingCol === "graph") return graphCol.effBranchTagWidth + graphCol.effGraphWidth;
                    if (graphCol.activeResizingCol === "author") return Math.max(0, commitTableListView.width - graphCol.effDateWidth - graphCol.effAuthorWidth);
                    if (graphCol.activeResizingCol === "date") return Math.max(0, commitTableListView.width - graphCol.effDateWidth);
                    return 0;
                }
            }

            // Empty / Loading state notice
            Rectangle {
                id: emptyHistoryNotice
                anchors.centerIn: parent
                visible: commitTableListView.count === 0
                readonly property bool isLoadingHistory: Boolean(graphCol.branchManager && graphCol.branchManager.isBusy)
                color: "transparent"
                width: 320
                height: 140

                ColumnLayout {
                    anchors.centerIn: parent
                    spacing: 10
                    FluxIcon {
                        theme: graphCol.theme
                        name: emptyHistoryNotice.isLoadingHistory ? "loading" : "history"
                        size: 34
                        color: graphCol.theme.textMuted
                        Layout.alignment: Qt.AlignHCenter
                    }
                    Text {
                        text: emptyHistoryNotice.isLoadingHistory
                            ? qsTr("Loading commit history...")
                            : qsTr("No commits found for this repository.")
                        color: graphCol.theme.textPrimary
                        font.pixelSize: 13
                        font.bold: true
                        horizontalAlignment: Text.AlignHCenter
                        Layout.alignment: Qt.AlignHCenter
                    }
                    FluxActionButton {
                        visible: !emptyHistoryNotice.isLoadingHistory
                        Layout.alignment: Qt.AlignHCenter
                        iconName: "refresh"
                        text: qsTr("Reload history")
                        baseColor: graphCol.theme.surface
                        hoverColor: graphCol.theme.cardHover
                        baseBorderColor: graphCol.theme.info
                        hoverBorderColor: graphCol.theme.info
                        textColor: graphCol.theme.info
                        hoverTextColor: graphCol.theme.info
                        fontPixelSize: 11
                        fontBold: true
                        onClicked: if (graphCol.branchManager) graphCol.branchManager.refresh();
                    }
                }
            }
        }

        // Persistent drag controller outside ListView delegates
        MouseArea {
            id: branchDragOverlay
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: graphCol.effBranchTagWidth
            z: 50
            acceptedButtons: Qt.LeftButton
            hoverEnabled: false
            preventStealing: true
            cursorShape: isDragging ? Qt.ClosedHandCursor : Qt.PointingHandCursor

            property string pendingBranchName: ""
            property int pendingRowIndex: -1
            property point pressPos: Qt.point(0, 0)
            property bool isDragging: false
            property bool isPopupDragging: false
            property bool handledDoubleClick: false
            property real lastViewportX: 0
            property real lastViewportY: 0

            function resetPendingState() {
                pendingBranchName = "";
                pendingRowIndex = -1;
                isDragging = false;
                isPopupDragging = false;
                handledDoubleClick = false;
            }

            function hitTestBadge(vx, vy) {
                const contentYPos = vy + commitTableListView.contentY;
                let rowIdx = commitTableListView.indexAt(vx, contentYPos);
                if (rowIdx === -1) {
                    rowIdx = Math.floor((contentYPos - commitTableListView.originY) / 36);
                }
                if (rowIdx < 0 || rowIdx >= commitTableListView.count) {
                    return null;
                }
                const rowItem = commitTableListView.itemAtIndex(rowIdx) as CommitGraphRowDelegate;
                const hitBadge = (rowItem && rowItem.findBadgeAtViewportPos)
                    ? rowItem.findBadgeAtViewportPos(branchDragOverlay, vx, vy)
                    : null;
                if (!hitBadge) return null;
                return { badge: hitBadge, rowIdx: rowIdx, rowItem: rowItem };
            }

            onPressed: function (mouse) {
                const hit = hitTestBadge(mouse.x, mouse.y);
                if (!hit || (hit.badge.type !== "local" && hit.badge.type !== "remote")) {
                    mouse.accepted = false;
                    return;
                }

                pendingBranchName = hit.badge.name;
                pendingRowIndex = hit.rowIdx;
                pressPos = Qt.point(mouse.x, mouse.y);
                lastViewportX = mouse.x;
                lastViewportY = mouse.y;
                isDragging = false;
                handledDoubleClick = false;
                mouse.accepted = true;
            }

            onPositionChanged: function (mouse) {
                if (!pressed || (mouse.buttons & Qt.LeftButton) === 0 || pendingBranchName === "") {
                    return;
                }
                lastViewportX = mouse.x;
                lastViewportY = mouse.y;

                if (!isDragging) {
                    const dx = mouse.x - pressPos.x;
                    const dy = mouse.y - pressPos.y;
                    if (Math.abs(dx) > 4 || Math.abs(dy) > 4) {
                        isDragging = true;
                        graphCol.branchDragStarted(pendingBranchName);
                    }
                }

                if (isDragging) {
                    const pt = branchDragOverlay.mapToItem(graphCol.coordinateHost, mouse.x, mouse.y);
                    graphCol.branchDragMoved(pt.x, pt.y);
                }
            }

            onDoubleClicked: function (mouse) {
                if (mouse.button !== Qt.LeftButton || isDragging || !graphCol.branchManager) return;
                const hit = hitTestBadge(mouse.x, mouse.y);
                if (!hit || (hit.badge.type !== "local" && hit.badge.type !== "remote")) return;
                if (hit.badge.isHead) return;
                if (hit.rowItem && hit.rowItem.closeExtraRefsPopup) {
                    hit.rowItem.closeExtraRefsPopup();
                }
                graphCol.branchDragCleared();
                handledDoubleClick = true;
                graphCol.checkoutBranchRequested(hit.badge.name);
            }

            onReleased: function (mouse) {
                if (isDragging) {
                    const pt = branchDragOverlay.mapToItem(graphCol.coordinateHost, mouse.x, mouse.y);
                    graphCol.branchDragMoved(pt.x, pt.y);
                    graphCol.finishBranchDrop(pt);
                } else if (!handledDoubleClick && pendingRowIndex >= 0) {
                    const clickedIdx = pendingRowIndex;
                    graphCol.branchDragCleared();
                    commitTableListView.forceActiveFocus();
                    graphCol.selectCommitByIndexRequested(clickedIdx);
                } else {
                    graphCol.branchDragCleared();
                }
            }

            onCanceled: {
                graphCol.branchDragCleared();
            }
        }

        // VSync-locked smooth edge auto-scroll while dragging a branch card near top/bottom edges
        FrameAnimation {
            running: (branchDragOverlay.isDragging || branchDragOverlay.isPopupDragging) && commitTableListView.contentHeight > commitTableListView.height

            onTriggered: {
                const h = commitTableListView.height;
                const w = commitTableListView.width;
                if (h <= 0 || w <= 0) return;

                const x = branchDragOverlay.lastViewportX;
                const y = branchDragOverlay.lastViewportY;
                if (x < -24 || x > w + 24) return;

                const edgeZone = 48;
                let speed = 0;

                if (y < edgeZone) {
                    const topFactor = Math.min(1.0, Math.max(0.0, (edgeZone - y) / edgeZone));
                    speed = -(90 + 760 * topFactor * topFactor);
                } else if (y > h - edgeZone) {
                    const bottomFactor = Math.min(1.0, Math.max(0.0, (y - (h - edgeZone)) / edgeZone));
                    speed = (90 + 760 * bottomFactor * bottomFactor);
                }

                if (speed === 0) return;

                const minY = commitTableListView.originY;
                const maxY = Math.max(minY, minY + commitTableListView.contentHeight - h);
                const curY = commitTableListView.contentY;
                if ((speed < 0 && curY <= minY) || (speed > 0 && curY >= maxY)) return;

                if (commitTableListView.flicking) {
                    commitTableListView.cancelFlick();
                }
                const dt = Math.min(frameTime, 0.05);
                const nextY = Math.max(minY, Math.min(maxY, curY + speed * dt));
                if (nextY !== curY) {
                    commitTableListView.contentY = nextY;
                }
            }
        }
    }
}
