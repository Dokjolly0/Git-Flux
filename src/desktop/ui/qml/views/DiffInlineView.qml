import QtQuick
import "../themes"

Item {
    id: inlineRoot
    readonly property FluxTheme theme: Theme

    property var panel: null
    readonly property var diffViewer: panel ? panel.diffViewer : null
    readonly property alias listView: inlineListView
    readonly property alias overviewWidth: inlineOverviewBar.width

    clip: true

    ListView {
        id: inlineListView
        SmoothWheelScroller {}
        anchors.left: parent.left
        anchors.right: inlineOverviewBar.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.bottomMargin: inlineHScrollBar.visible ? 12 : 0
        focus: true
        model: inlineRoot.visible && inlineRoot.diffViewer ? inlineRoot.diffViewer.linesModel : null
        reuseItems: true
        cacheBuffer: 400
        boundsBehavior: Flickable.StopAtBounds
        maximumFlickVelocity: 6000
        flickDeceleration: 1000

        Keys.onPressed: (event) => {
            if (inlineRoot.panel) inlineRoot.panel.handleDiffKeys(event);
        }
        Keys.onLeftPressed: (event) => {
            if (inlineRoot.panel && inlineRoot.panel.inlineMaxScroll > 0) {
                inlineRoot.panel.horizontalScrollX = Math.max(0, inlineRoot.panel.horizontalScrollX - 40);
                event.accepted = true;
            }
        }
        Keys.onRightPressed: (event) => {
            if (inlineRoot.panel && inlineRoot.panel.inlineMaxScroll > 0) {
                inlineRoot.panel.horizontalScrollX = Math.min(inlineRoot.panel.inlineMaxScroll, inlineRoot.panel.horizontalScrollX + 40);
                event.accepted = true;
            }
        }

        delegate: DiffSelectableRow {
            id: inlineRowDelegate
            width: inlineListView.width
            isHeaderRow: model.lineKind === "header"
            isBlockLine: Boolean(inlineRoot.diffViewer && inlineRoot.diffViewer.highlightStartLine > 0 && !isHeaderRow
                && (model.newLineNumber || 0) >= inlineRoot.diffViewer.highlightStartLine
                && (model.newLineNumber || 0) <= inlineRoot.diffViewer.highlightEndLine)
            blockMarkerColor: inlineRoot.theme.accentCyan
            readonly property real textAreaWidth: Math.max(60, inlineRowDelegate.width - 108)
            codeEdit: inlineCodeText
            readonly property bool wrapEnabled: Boolean(inlineRoot.panel && inlineRoot.panel.effectiveWrap)
            height: isHeaderRow
                ? 28
                : (wrapEnabled ? Math.max(20, inlineCodeText.implicitHeight + 6) : 20)
            color: model.bgColor

            ListView.onPooled: {
                inlineCodeText.clearSelectionForPool();
            }

            ListView.onReused: {
                inlineCodeText.syncSelection();
            }

            Item {
                anchors.fill: parent

                // Pinned Left Gutter (Line Numbers + Indicator)
                Row {
                    id: inlineGutter
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: 108
                    z: 2

                    Rectangle {
                        width: 44
                        height: parent.height
                        color: inlineRoot.theme.inputBg
                        Text {
                            anchors.fill: parent
                            anchors.rightMargin: 6
                            anchors.topMargin: 2
                            text: model.oldLineNumber || ""
                            color: inlineRoot.theme.textMuted
                            font.family: inlineRoot.panel ? inlineRoot.panel.monoFont : "Consolas"
                            font.pixelSize: 11
                            horizontalAlignment: Text.AlignRight
                            verticalAlignment: inlineRowDelegate.wrapEnabled ? Text.AlignTop : Text.AlignVCenter
                        }
                        Rectangle {
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            width: 1
                            color: inlineRoot.panel ? inlineRoot.panel.gutterBorderColor : inlineRoot.theme.borderSubtle
                        }
                    }

                    Rectangle {
                        width: 44
                        height: parent.height
                        color: inlineRoot.theme.surface
                        Text {
                            anchors.fill: parent
                            anchors.rightMargin: 6
                            anchors.topMargin: 2
                            text: model.newLineNumber || ""
                            color: inlineRoot.theme.textMuted
                            font.family: inlineRoot.panel ? inlineRoot.panel.monoFont : "Consolas"
                            font.pixelSize: 11
                            horizontalAlignment: Text.AlignRight
                            verticalAlignment: inlineRowDelegate.wrapEnabled ? Text.AlignTop : Text.AlignVCenter
                        }
                        Rectangle {
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            width: 1
                            color: inlineRoot.panel ? inlineRoot.panel.gutterBorderColor : inlineRoot.theme.borderSubtle
                        }
                    }

                    Rectangle {
                        width: 20
                        height: parent.height
                        color: "transparent"
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.top: parent.top
                            anchors.topMargin: inlineRowDelegate.wrapEnabled ? 2 : Math.floor((parent.height - implicitHeight) / 2)
                            text: {
                                if (model.lineKind === "addition") return "+";
                                if (model.lineKind === "deletion") return "-";
                                return " ";
                            }
                            color: model.fgColor
                            font.family: inlineRoot.panel ? inlineRoot.panel.monoFont : "Consolas"
                            font.pixelSize: 12
                            font.bold: true
                        }
                    }
                }

                // Content Line
                Item {
                    anchors.left: inlineGutter.right
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    clip: true

                    DiffCodeText {
                        id: inlineCodeText
                        panel: inlineRoot.panel
                        selTargetName: "inline"
                        rowIndex: index
                        rowDisabled: inlineRowDelegate.isHeaderRow
                        wrapEnabled: inlineRowDelegate.wrapEnabled && !inlineRowDelegate.isHeaderRow
                        x: inlineRowDelegate.wrapEnabled ? 6 : (6 - (inlineRoot.panel ? inlineRoot.panel.horizontalScrollX : 0))
                        anchors.verticalCenter: parent.verticalCenter
                        width: wrapEnabled
                            ? Math.max(60, inlineRowDelegate.textAreaWidth - 14)
                            : Math.max(inlineRowDelegate.textAreaWidth - 6, implicitWidth)
                        height: implicitHeight
                        styledText: model.styledContent || model.content || ""
                        richText: wrapEnabled ? (model.richContent || model.content || "") : ""
                        plainText: model.content || ""
                        color: model.fgColor
                        fontPixelSize: 12
                    }

                    Row {
                        id: inlineHeaderActionsRow
                        visible: inlineRowDelegate.isHeaderRow
                        anchors.right: parent.right
                        anchors.rightMargin: 16
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        z: 5

                        DiffHunkStageActions {
                            panel: inlineRoot.panel
                            target: "inline"
                            headerRow: inlineRowDelegate.isHeaderRow ? index : -1
                            anchors.verticalCenter: parent.verticalCenter
                        }

                        DiffHunkExplainButton {
                            panel: inlineRoot.panel
                            headerText: inlineRowDelegate.isHeaderRow ? (model.content || "") : ""
                            anchors.verticalCenter: parent.verticalCenter
                        }

                        DiffHunkExpandActions {
                            id: inlineExpandActions
                            visible: inlineRowDelegate.isHeaderRow && inlineRoot.diffViewer && !inlineRoot.diffViewer.isFullContext && !inlineRoot.diffViewer.isLineRangeDiff
                            diffViewer: inlineRoot.diffViewer
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: inlineRoot.panel ? inlineRoot.panel.gridLineColor : inlineRoot.theme.diffGridLine
                z: 4
            }
        }

        DiffHorizontalWheelHandler {
            maxScroll: inlineRoot.panel ? inlineRoot.panel.inlineMaxScroll : 0
            scrollX: inlineRoot.panel ? inlineRoot.panel.horizontalScrollX : 0
            onScrolledTo: (nextX) => {
                if (inlineRoot.panel) inlineRoot.panel.horizontalScrollX = nextX;
            }
        }
    }

    DiffListSelectionMouseArea {
        anchors.fill: inlineListView
        panel: inlineRoot.panel
        listView: inlineListView
        viewType: "inline"
        z: 5
    }

    DiffHScrollBar {
        id: inlineHScrollBar
        anchors.left: parent.left
        anchors.leftMargin: 108
        anchors.right: inlineOverviewBar.left
        anchors.rightMargin: 8
        anchors.bottom: parent.bottom
        contentWidth: (inlineRoot.panel && inlineRoot.panel.effectiveWrap) ? 0 : (inlineRoot.panel ? inlineRoot.panel.maxCodeWidth : 0)
        viewWidth: inlineRoot.panel ? inlineRoot.panel.inlineAvailWidth : 100
        scrollValue: inlineRoot.panel ? inlineRoot.panel.horizontalScrollX : 0
        onScrollRequested: (val) => {
            if (inlineRoot.panel) inlineRoot.panel.horizontalScrollX = val;
        }
    }

    DiffOverviewScrollBar {
        id: inlineOverviewBar
        anchors.top: parent.top
        anchors.bottom: inlineListView.bottom
        anchors.right: parent.right
        flickable: inlineListView
        markers: inlineRoot.diffViewer ? inlineRoot.diffViewer.inlineOverviewMarkers : []
    }
}
