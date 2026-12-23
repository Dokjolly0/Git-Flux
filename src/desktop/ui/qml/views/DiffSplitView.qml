import QtQuick
import QtQuick.Layouts
import "../themes"

ColumnLayout {
    id: splitRoot
    readonly property FluxTheme theme: Theme

    property var panel: null
    readonly property var diffViewer: panel ? panel.diffViewer : null
    readonly property alias listView: splitListView
    readonly property alias overviewWidth: splitOverviewBar.width
    // "right" (new file) / "left" (deleted file): only that column is shown, at full width
    readonly property string singleSide: panel ? panel.splitSingleSide : ""
    readonly property bool showLeft: singleSide !== "right"
    readonly property bool showRight: singleSide !== "left"

    spacing: 0

    // Split Header (Original vs Modified)
    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 24
        color: splitRoot.theme.surface
        border.color: splitRoot.theme.borderSubtle
        border.width: 1

        RowLayout {
            anchors.fill: parent
            spacing: 0

            Rectangle {
                visible: splitRoot.showLeft
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: "transparent"
                Text {
                    anchors.centerIn: parent
                    text: splitRoot.singleSide === "left" ? qsTr("Deleted file") : qsTr("Original (Base)")
                    color: splitRoot.theme.danger
                    font.pixelSize: 11
                    font.bold: true
                }
            }

            Rectangle {
                visible: splitRoot.singleSide === ""
                width: 1
                Layout.fillHeight: true
                color: splitRoot.theme.borderHighlight
            }

            Rectangle {
                visible: splitRoot.showRight
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: "transparent"
                Text {
                    anchors.centerIn: parent
                    text: splitRoot.singleSide === "right" ? qsTr("New file") : qsTr("Modified (Head)")
                    color: splitRoot.theme.success
                    font.pixelSize: 11
                    font.bold: true
                }
            }

            Rectangle {
                Layout.preferredWidth: splitOverviewBar.width
                Layout.fillHeight: true
                color: splitRoot.theme.inputBg

                Rectangle {
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: 1
                    color: splitRoot.theme.borderSubtle
                }

                Rectangle {
                    x: Math.floor(parent.width / 2)
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: 1
                    color: splitRoot.theme.borderSubtle
                }

                Text {
                    x: 1
                    width: Math.floor(parent.width / 2) - 1
                    anchors.verticalCenter: parent.verticalCenter
                    text: "-"
                    color: splitRoot.theme.danger
                    font.pixelSize: 10
                    font.bold: true
                    horizontalAlignment: Text.AlignHCenter
                }

                Text {
                    x: Math.floor(parent.width / 2) + 1
                    width: parent.width - x
                    anchors.verticalCenter: parent.verticalCenter
                    text: "+"
                    color: splitRoot.theme.success
                    font.pixelSize: 10
                    font.bold: true
                    horizontalAlignment: Text.AlignHCenter
                }
            }
        }
    }

    Item {
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true

        ListView {
            id: splitListView
            SmoothWheelScroller {}
            anchors.left: parent.left
            anchors.right: splitOverviewBar.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.bottomMargin: splitHScrollBar.visible ? 12 : 0
            focus: true
            model: splitRoot.visible && splitRoot.diffViewer ? splitRoot.diffViewer.splitModel : null
            reuseItems: true
            cacheBuffer: 400
            boundsBehavior: Flickable.StopAtBounds
            maximumFlickVelocity: 6000
            flickDeceleration: 1000

            Keys.onPressed: (event) => {
                if (splitRoot.panel) splitRoot.panel.handleDiffKeys(event);
            }
            Keys.onLeftPressed: (event) => {
                if (splitRoot.panel && splitRoot.panel.splitMaxScroll > 0) {
                    splitRoot.panel.horizontalScrollX = Math.max(0, splitRoot.panel.horizontalScrollX - 40);
                    event.accepted = true;
                }
            }
            Keys.onRightPressed: (event) => {
                if (splitRoot.panel && splitRoot.panel.splitMaxScroll > 0) {
                    splitRoot.panel.horizontalScrollX = Math.min(splitRoot.panel.splitMaxScroll, splitRoot.panel.horizontalScrollX + 40);
                    event.accepted = true;
                }
            }

            delegate: DiffSelectableRow {
                id: splitRow
                width: splitListView.width
                isHeaderRow: model.isHunkHeader === true
                isBlockLine: Boolean(splitRoot.diffViewer && splitRoot.diffViewer.highlightStartLine > 0 && !isHeaderRow
                    && (model.rightLine || 0) >= splitRoot.diffViewer.highlightStartLine
                    && (model.rightLine || 0) <= splitRoot.diffViewer.highlightEndLine)
                blockMarkerColor: splitRoot.theme.accentCyan
                readonly property int halfWidth: Math.floor(splitRow.width / 2)
                readonly property real leftColWidth: splitRoot.singleSide === "left" ? splitRow.width : halfWidth
                readonly property real rightColX: splitRoot.singleSide === "right" ? 0 : (halfWidth + 1)
                readonly property real rightColWidth: splitRoot.singleSide === "right" ? splitRow.width : Math.max(0, splitRow.width - halfWidth - 1)
                readonly property real leftTextAreaWidth: Math.max(40, leftColWidth - 40)
                readonly property real rightTextAreaWidth: Math.max(40, rightColWidth - 40)
                leftCodeEdit: leftCodeText
                rightCodeEdit: rightCodeText
                readonly property bool wrapEnabled: Boolean(splitRoot.panel && splitRoot.panel.effectiveWrap)
                height: isHeaderRow
                    ? 28
                    : (wrapEnabled
                        ? Math.max(20,
                                   splitRoot.showLeft ? leftCodeText.implicitHeight + 6 : 0,
                                   splitRoot.showRight ? rightCodeText.implicitHeight + 6 : 0)
                        : 20)
                color: splitRoot.theme.canvas

                ListView.onPooled: {
                    leftCodeText.clearSelectionForPool();
                    rightCodeText.clearSelectionForPool();
                }

                ListView.onReused: {
                    leftCodeText.syncSelection();
                    rightCodeText.syncSelection();
                }

                Rectangle {
                    anchors.fill: parent
                    visible: splitRow.isHeaderRow
                    color: splitRoot.theme.cardHover
                    border.color: splitRoot.theme.borderHighlight
                    border.width: 1

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 12
                        anchors.right: splitHeaderActionsRow.left
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        text: splitRow.isHeaderRow ? (model.hunkHeader || "") : ""
                        color: splitRoot.theme.borderFocus
                        font.family: splitRoot.panel ? splitRoot.panel.monoFont : "Consolas"
                        font.pixelSize: 10
                        font.bold: true
                        elide: Text.ElideRight
                    }

                    Row {
                        id: splitHeaderActionsRow
                        anchors.right: parent.right
                        anchors.rightMargin: 16
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6

                        DiffHunkStageActions {
                            panel: splitRoot.panel
                            target: "split"
                            headerRow: splitRow.isHeaderRow ? index : -1
                            anchors.verticalCenter: parent.verticalCenter
                        }

                        DiffHunkExplainButton {
                            id: splitExplainButton
                            panel: splitRoot.panel
                            headerText: splitRow.isHeaderRow ? (model.hunkHeader || "") : ""
                            anchors.verticalCenter: parent.verticalCenter
                        }

                        DiffHunkExpandActions {
                            id: splitExpandActions
                            visible: splitRow.isHeaderRow && splitRoot.diffViewer && !splitRoot.diffViewer.isFullContext && !splitRoot.diffViewer.isLineRangeDiff
                            diffViewer: splitRoot.diffViewer
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }

                // LEFT COLUMN (flat positioning, zero nested RowLayouts)
                Rectangle {
                    id: leftColumn
                    objectName: "splitLeftColumn"
                    visible: !splitRow.isHeaderRow && splitRoot.showLeft
                    x: 0
                    y: 0
                    width: splitRow.leftColWidth
                    height: parent.height
                    color: model.leftBgColor || "transparent"
                    readonly property bool isEmptySide: model.leftKind === "empty"

                    Rectangle {
                        id: leftGutter
                        x: 0
                        y: 0
                        width: 40
                        height: parent.height
                        color: leftColumn.isEmptySide ? "transparent" : splitRoot.theme.inputBg
                        Text {
                            anchors.fill: parent
                            anchors.rightMargin: 6
                            anchors.topMargin: 2
                            text: leftColumn.visible ? (model.leftLine || "") : ""
                            color: splitRoot.theme.textMuted
                            font.family: splitRoot.panel ? splitRoot.panel.monoFont : "Consolas"
                            font.pixelSize: 10
                            horizontalAlignment: Text.AlignRight
                            verticalAlignment: splitRow.wrapEnabled ? Text.AlignTop : Text.AlignVCenter
                        }
                        Rectangle {
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            width: 1
                            visible: !leftColumn.isEmptySide
                            color: splitRoot.panel ? splitRoot.panel.gutterBorderColor : splitRoot.theme.borderSubtle
                        }
                    }

                    Item {
                        anchors.left: leftGutter.right
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        clip: true

                        DiffCodeText {
                            id: leftCodeText
                            panel: splitRoot.panel
                            selTargetName: "split-left"
                            rowIndex: index
                            rowDisabled: splitRow.isHeaderRow || leftColumn.isEmptySide
                            wrapEnabled: splitRow.wrapEnabled
                            x: splitRow.wrapEnabled ? 6 : (6 - (splitRoot.panel ? splitRoot.panel.horizontalScrollX : 0))
                            anchors.verticalCenter: parent.verticalCenter
                            width: splitRow.wrapEnabled
                                ? Math.max(40, splitRow.leftTextAreaWidth - 12)
                                : Math.max(splitRow.leftTextAreaWidth - 6, implicitWidth)
                            height: implicitHeight
                            styledText: (leftColumn.visible && !leftColumn.isEmptySide)
                                ? (model.leftStyledContent || model.leftContent || "")
                                : ""
                            richText: (leftColumn.visible && !leftColumn.isEmptySide && splitRow.wrapEnabled)
                                ? (model.leftRichContent || model.leftContent || "")
                                : ""
                            plainText: (leftColumn.visible && !leftColumn.isEmptySide)
                                ? (model.leftContent || "")
                                : ""
                            color: model.leftFgColor || splitRoot.theme.textPrimary
                            fontPixelSize: 11
                        }
                    }

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 1
                        visible: !leftColumn.isEmptySide
                        color: splitRoot.panel ? splitRoot.panel.gridLineColor : splitRoot.theme.diffGridLine
                        z: 4
                    }
                }

                // CENTER DIVIDER
                Rectangle {
                    visible: !splitRow.isHeaderRow && splitRoot.singleSide === ""
                    x: splitRow.halfWidth
                    y: 0
                    width: 1
                    height: parent.height
                    color: splitRoot.theme.borderSubtle
                }

                // RIGHT COLUMN
                Rectangle {
                    id: rightColumn
                    objectName: "splitRightColumn"
                    visible: !splitRow.isHeaderRow && splitRoot.showRight
                    x: splitRow.rightColX
                    y: 0
                    width: splitRow.rightColWidth
                    height: parent.height
                    color: model.rightBgColor || "transparent"
                    readonly property bool isEmptySide: model.rightKind === "empty"

                    Rectangle {
                        id: rightGutter
                        x: 0
                        y: 0
                        width: 40
                        height: parent.height
                        color: rightColumn.isEmptySide ? "transparent" : splitRoot.theme.surface
                        Text {
                            anchors.fill: parent
                            anchors.rightMargin: 6
                            anchors.topMargin: 2
                            text: rightColumn.visible ? (model.rightLine || "") : ""
                            color: splitRoot.theme.textMuted
                            font.family: splitRoot.panel ? splitRoot.panel.monoFont : "Consolas"
                            font.pixelSize: 10
                            horizontalAlignment: Text.AlignRight
                            verticalAlignment: splitRow.wrapEnabled ? Text.AlignTop : Text.AlignVCenter
                        }
                        Rectangle {
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            width: 1
                            visible: !rightColumn.isEmptySide
                            color: splitRoot.panel ? splitRoot.panel.gutterBorderColor : splitRoot.theme.borderSubtle
                        }
                    }

                    Item {
                        anchors.left: rightGutter.right
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        clip: true

                        DiffCodeText {
                            id: rightCodeText
                            panel: splitRoot.panel
                            selTargetName: "split-right"
                            rowIndex: index
                            rowDisabled: splitRow.isHeaderRow || rightColumn.isEmptySide
                            wrapEnabled: splitRow.wrapEnabled
                            x: splitRow.wrapEnabled ? 6 : (6 - (splitRoot.panel ? splitRoot.panel.horizontalScrollX : 0))
                            anchors.verticalCenter: parent.verticalCenter
                            width: splitRow.wrapEnabled
                                ? Math.max(40, splitRow.rightTextAreaWidth - 12)
                                : Math.max(splitRow.rightTextAreaWidth - 6, implicitWidth)
                            height: implicitHeight
                            styledText: (rightColumn.visible && !rightColumn.isEmptySide)
                                ? (model.rightStyledContent || model.rightContent || "")
                                : ""
                            richText: (rightColumn.visible && !rightColumn.isEmptySide && splitRow.wrapEnabled)
                                ? (model.rightRichContent || model.rightContent || "")
                                : ""
                            plainText: (rightColumn.visible && !rightColumn.isEmptySide)
                                ? (model.rightContent || "")
                                : ""
                            color: model.rightFgColor || splitRoot.theme.textPrimary
                            fontPixelSize: 11
                        }
                    }

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 1
                        visible: !rightColumn.isEmptySide
                        color: splitRoot.panel ? splitRoot.panel.gridLineColor : splitRoot.theme.diffGridLine
                        z: 4
                    }
                }
            }

            DiffHorizontalWheelHandler {
                maxScroll: splitRoot.panel ? splitRoot.panel.splitMaxScroll : 0
                scrollX: splitRoot.panel ? splitRoot.panel.horizontalScrollX : 0
                onScrolledTo: (nextX) => {
                    if (splitRoot.panel) splitRoot.panel.horizontalScrollX = nextX;
                }
            }
        }

        DiffListSelectionMouseArea {
            anchors.fill: splitListView
            panel: splitRoot.panel
            listView: splitListView
            viewType: "split"
            splitSingleSide: splitRoot.singleSide
            z: 5
        }

        DiffHScrollBar {
            id: splitHScrollBar
            anchors.left: parent.left
            anchors.leftMargin: 40
            anchors.right: splitOverviewBar.left
            anchors.rightMargin: 8
            anchors.bottom: parent.bottom
            contentWidth: (splitRoot.panel && splitRoot.panel.effectiveWrap) ? 0 : (splitRoot.panel ? splitRoot.panel.maxCodeWidth : 0)
            viewWidth: splitRoot.panel ? splitRoot.panel.splitAvailWidth : 100
            scrollValue: splitRoot.panel ? splitRoot.panel.horizontalScrollX : 0
            onScrollRequested: (val) => {
                if (splitRoot.panel) splitRoot.panel.horizontalScrollX = val;
            }
        }

        DiffOverviewScrollBar {
            id: splitOverviewBar
            anchors.top: parent.top
            anchors.bottom: splitListView.bottom
            anchors.right: parent.right
            flickable: splitListView
            markers: splitRoot.diffViewer ? splitRoot.diffViewer.splitOverviewMarkers : []
        }
    }
}
