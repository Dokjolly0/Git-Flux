import QtQuick
import "../themes"

Item {
    id: hunkRoot
    readonly property FluxTheme theme: Theme

    property var panel: null
    readonly property var diffViewer: panel ? panel.diffViewer : null
    readonly property alias listView: hunkListView
    readonly property alias overviewWidth: hunkOverviewBar.width

    clip: true

    ListView {
        id: hunkListView
        SmoothWheelScroller {}
        anchors.left: parent.left
        anchors.right: hunkOverviewBar.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.bottomMargin: hunkHScrollBar.visible ? 12 : 0
        focus: true
        model: hunkRoot.visible && hunkRoot.diffViewer ? hunkRoot.diffViewer.hunksModel : null
        reuseItems: true
        cacheBuffer: 400
        boundsBehavior: Flickable.StopAtBounds
        maximumFlickVelocity: 6000
        flickDeceleration: 1000

        Keys.onPressed: (event) => {
            if (hunkRoot.panel) hunkRoot.panel.handleDiffKeys(event);
        }
        Keys.onLeftPressed: (event) => {
            if (hunkRoot.panel && hunkRoot.panel.hunkMaxScroll > 0) {
                hunkRoot.panel.horizontalScrollX = Math.max(0, hunkRoot.panel.horizontalScrollX - 40);
                event.accepted = true;
            }
        }
        Keys.onRightPressed: (event) => {
            if (hunkRoot.panel && hunkRoot.panel.hunkMaxScroll > 0) {
                hunkRoot.panel.horizontalScrollX = Math.min(hunkRoot.panel.hunkMaxScroll, hunkRoot.panel.horizontalScrollX + 40);
                event.accepted = true;
            }
        }

        delegate: DiffSelectableRow {
            id: hunkRow
            width: hunkListView.width
            readonly property string rowType: model.rowType || "codeLine"
            readonly property bool isCardHeader: rowType === "cardHeader"
            readonly property bool isCardFooter: rowType === "cardFooter"
            readonly property bool isCodeLine: rowType === "codeLine"
            isHeaderRow: !isCodeLine
            isBlockLine: Boolean(hunkRoot.diffViewer && hunkRoot.diffViewer.highlightStartLine > 0 && !isHeaderRow
                && (model.newLineNumber || 0) >= hunkRoot.diffViewer.highlightStartLine
                && (model.newLineNumber || 0) <= hunkRoot.diffViewer.highlightEndLine)
            blockMarkerColor: hunkRoot.theme.accentCyan
            codeEdit: hunkCodeText
            readonly property bool wrapEnabled: Boolean(hunkRoot.panel && hunkRoot.panel.effectiveWrap)
            readonly property real cardWidth: Math.max(120, hunkRow.width - 24)
            readonly property real textAreaWidth: Math.max(60, cardWidth - 116)

            height: isCardHeader
                ? 42
                : (isCardFooter
                    ? 20
                    : (wrapEnabled ? Math.max(20, hunkCodeText.implicitHeight + 6) : 20))
            color: "transparent"

            ListView.onPooled: {
                hunkCodeText.clearSelectionForPool();
            }

            ListView.onReused: {
                hunkCodeText.syncSelection();
            }

            // 1. CARD HEADER ROW
            Rectangle {
                visible: hunkRow.isCardHeader
                x: 12
                y: 4
                width: hunkRow.cardWidth
                height: parent.height - 4
                color: hunkRoot.theme.surface
                border.color: hunkRoot.theme.border
                border.width: 1

                // Mask bottom border so it joins seamlessly with code rows below
                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: 1
                    anchors.rightMargin: 1
                    anchors.bottom: parent.bottom
                    height: 2
                    color: hunkRoot.theme.surface
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    anchors.topMargin: 6
                    height: 30
                    color: hunkRoot.theme.canvas
                    radius: 4
                    border.color: hunkRoot.theme.borderSubtle
                    border.width: 1

                    FluxIcon {
                        id: hunkHdrIcon
                        anchors.left: parent.left
                        anchors.leftMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        name: "view-hunk"
                        size: 12
                        color: hunkRoot.theme.borderFocus
                    }

                    Text {
                        anchors.left: hunkHdrIcon.right
                        anchors.leftMargin: 8
                        anchors.right: hunkHeaderActionsRow.left
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        text: hunkRow.isCardHeader ? (model.headerText || "") : ""
                        color: hunkRoot.theme.borderFocus
                        font.family: hunkRoot.panel ? hunkRoot.panel.monoFont : "Consolas"
                        font.pixelSize: 11
                        font.bold: true
                        elide: Text.ElideRight
                    }

                    Row {
                        id: hunkHeaderActionsRow
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6

                        DiffHunkStageActions {
                            panel: hunkRoot.panel
                            target: "hunk"
                            headerRow: hunkRow.isCardHeader ? index : -1
                            anchors.verticalCenter: parent.verticalCenter
                        }

                        DiffHunkExplainButton {
                            id: hunkExplainButton
                            objectName: "diffHunkExplain"
                            panel: hunkRoot.panel
                            headerText: hunkRow.isCardHeader ? (model.headerText || "") : ""
                            anchors.verticalCenter: parent.verticalCenter
                        }

                        DiffHunkExpandActions {
                            id: hunkExpandActions
                            visible: hunkRow.isCardHeader && hunkRoot.diffViewer && !hunkRoot.diffViewer.isFullContext && !hunkRoot.diffViewer.isLineRangeDiff
                            diffViewer: hunkRoot.diffViewer
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }
            }

            // 2. CODE LINE ROW (virtualized inside card walls)
            Rectangle {
                visible: hunkRow.isCodeLine
                x: 12
                y: 0
                width: hunkRow.cardWidth
                height: parent.height
                color: hunkRoot.theme.surface

                // Left & right card borders
                Rectangle {
                    x: 0
                    y: 0
                    width: 1
                    height: parent.height
                    color: hunkRoot.theme.border
                }
                Rectangle {
                    anchors.right: parent.right
                    y: 0
                    width: 1
                    height: parent.height
                    color: hunkRoot.theme.border
                }

                // Line background inside card padding
                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    color: hunkRow.isCodeLine ? (model.bgColor || "transparent") : "transparent"

                    Text {
                        x: 0
                        width: 36
                        height: parent.height
                        topPadding: hunkRow.wrapEnabled ? 2 : 0
                        text: hunkRow.isCodeLine ? (model.oldLineNumber || "") : ""
                        color: hunkRoot.theme.textMuted
                        font.family: hunkRoot.panel ? hunkRoot.panel.monoFont : "Consolas"
                        font.pixelSize: 10
                        horizontalAlignment: Text.AlignRight
                        verticalAlignment: hunkRow.wrapEnabled ? Text.AlignTop : Text.AlignVCenter
                    }

                    Text {
                        x: 42
                        width: 36
                        height: parent.height
                        topPadding: hunkRow.wrapEnabled ? 2 : 0
                        text: hunkRow.isCodeLine ? (model.newLineNumber || "") : ""
                        color: hunkRoot.theme.textMuted
                        font.family: hunkRoot.panel ? hunkRoot.panel.monoFont : "Consolas"
                        font.pixelSize: 10
                        horizontalAlignment: Text.AlignRight
                        verticalAlignment: hunkRow.wrapEnabled ? Text.AlignTop : Text.AlignVCenter
                    }

                    Rectangle {
                        x: 84
                        y: 0
                        width: 1
                        height: parent.height
                        color: hunkRoot.panel ? hunkRoot.panel.gutterBorderColor : hunkRoot.theme.borderSubtle
                    }

                    Text {
                        x: 88
                        width: 14
                        height: parent.height
                        topPadding: hunkRow.wrapEnabled ? 2 : 0
                        text: {
                            if (!hunkRow.isCodeLine) return "";
                            if (model.lineKind === "addition") return "+";
                            if (model.lineKind === "deletion") return "-";
                            return " ";
                        }
                        color: model.fgColor || hunkRoot.theme.textPrimary
                        font.family: hunkRoot.panel ? hunkRoot.panel.monoFont : "Consolas"
                        font.pixelSize: 11
                        font.bold: true
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: hunkRow.wrapEnabled ? Text.AlignTop : Text.AlignVCenter
                    }

                    Item {
                        anchors.left: parent.left
                        anchors.leftMargin: 104
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        clip: true

                        DiffCodeText {
                            id: hunkCodeText
                            panel: hunkRoot.panel
                            selTargetName: "hunk"
                            rowIndex: index
                            rowDisabled: !hunkRow.isCodeLine
                            wrapEnabled: hunkRow.wrapEnabled && hunkRow.isCodeLine
                            x: hunkRow.wrapEnabled ? 4 : (4 - (hunkRoot.panel ? hunkRoot.panel.horizontalScrollX : 0))
                            anchors.verticalCenter: parent.verticalCenter
                            width: wrapEnabled
                                ? Math.max(60, hunkRow.textAreaWidth - 12)
                                : Math.max(hunkRow.textAreaWidth - 4, implicitWidth)
                            height: implicitHeight
                            styledText: hunkRow.isCodeLine ? (model.styledContent || model.content || "") : ""
                            richText: (hunkRow.isCodeLine && wrapEnabled) ? (model.richContent || model.content || "") : ""
                            plainText: hunkRow.isCodeLine ? (model.content || "") : ""
                            color: model.fgColor || hunkRoot.theme.textPrimary
                            fontPixelSize: 11
                        }
                    }

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 1
                        color: hunkRoot.panel ? hunkRoot.panel.gridLineColor : hunkRoot.theme.diffGridLine
                    }
                }
            }

            // 3. CARD FOOTER ROW (bottom padding + card close + inter-card gap)
            Rectangle {
                visible: hunkRow.isCardFooter
                x: 12
                y: 0
                width: hunkRow.cardWidth
                height: 8
                color: hunkRoot.theme.surface
                border.color: hunkRoot.theme.border
                border.width: 1

                // Mask top border so it joins seamlessly with code rows above
                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: 1
                    anchors.rightMargin: 1
                    anchors.top: parent.top
                    height: 2
                    color: hunkRoot.theme.surface
                }
            }
        }

        DiffHorizontalWheelHandler {
            maxScroll: hunkRoot.panel ? hunkRoot.panel.hunkMaxScroll : 0
            scrollX: hunkRoot.panel ? hunkRoot.panel.horizontalScrollX : 0
            onScrolledTo: (nextX) => {
                if (hunkRoot.panel) hunkRoot.panel.horizontalScrollX = nextX;
            }
        }
    }

    DiffListSelectionMouseArea {
        anchors.fill: hunkListView
        panel: hunkRoot.panel
        listView: hunkListView
        viewType: "hunk"
        z: 5
    }

    DiffHScrollBar {
        id: hunkHScrollBar
        anchors.left: parent.left
        anchors.leftMargin: 116
        anchors.right: hunkOverviewBar.left
        anchors.rightMargin: 8
        anchors.bottom: parent.bottom
        contentWidth: (hunkRoot.panel && hunkRoot.panel.effectiveWrap) ? 0 : (hunkRoot.panel ? hunkRoot.panel.maxCodeWidth : 0)
        viewWidth: hunkRoot.panel ? hunkRoot.panel.hunkAvailWidth : 100
        scrollValue: hunkRoot.panel ? hunkRoot.panel.horizontalScrollX : 0
        onScrollRequested: (val) => {
            if (hunkRoot.panel) hunkRoot.panel.horizontalScrollX = val;
        }
    }

    DiffOverviewScrollBar {
        id: hunkOverviewBar
        anchors.top: parent.top
        anchors.bottom: hunkListView.bottom
        anchors.right: parent.right
        flickable: hunkListView
        markers: hunkRoot.diffViewer ? hunkRoot.diffViewer.hunkOverviewMarkers : []
    }
}
