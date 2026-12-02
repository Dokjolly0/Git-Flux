import QtQuick
import QtQuick.Controls.Basic
import "../themes"

Item {
    id: blameRoot
    readonly property FluxTheme theme: FluxTheme {}

    property var panel: null
    readonly property var diffViewer: panel ? panel.diffViewer : null
    readonly property alias listView: blameListView

    clip: true

    ListView {
        id: blameListView
        SmoothWheelScroller {}
        anchors.fill: parent
        anchors.bottomMargin: blameHScrollBar.visible ? 12 : 0
        focus: true
        model: blameRoot.visible && blameRoot.diffViewer ? blameRoot.diffViewer.blameModel : null
        reuseItems: true
        cacheBuffer: 400
        boundsBehavior: Flickable.StopAtBounds
        maximumFlickVelocity: 6000
        flickDeceleration: 1000
        ScrollBar.vertical: FluxScrollBar {}

        Keys.onPressed: (event) => {
            if (blameRoot.panel) blameRoot.panel.handleDiffKeys(event);
        }
        Keys.onLeftPressed: (event) => {
            if (blameRoot.panel && blameRoot.panel.blameMaxScroll > 0) {
                blameRoot.panel.horizontalScrollX = Math.max(0, blameRoot.panel.horizontalScrollX - 40);
                event.accepted = true;
            }
        }
        Keys.onRightPressed: (event) => {
            if (blameRoot.panel && blameRoot.panel.blameMaxScroll > 0) {
                blameRoot.panel.horizontalScrollX = Math.min(blameRoot.panel.blameMaxScroll, blameRoot.panel.horizontalScrollX + 40);
                event.accepted = true;
            }
        }

        delegate: DiffSelectableRow {
            id: blameRow
            isHeaderRow: false
            codeEdit: blameCodeText
            width: blameListView.width
            height: 22
            color: index % 2 === 0 ? blameRoot.theme.canvas : blameRoot.theme.surface

            ListView.onPooled: {
                blameCodeText.clearSelectionForPool();
            }

            ListView.onReused: {
                blameCodeText.syncSelection();
            }

            // Flat metadata gutter (zero nested RowLayouts)
            Rectangle {
                id: blameGutter
                x: 0
                y: 0
                width: 310
                height: parent.height
                color: blameRoot.theme.inputBg
                border.color: blameRoot.theme.borderSubtle
                border.width: 1

                FluxAvatarBadge {
                    x: 6
                    anchors.verticalCenter: parent.verticalCenter
                    width: 16
                    height: 16
                    avatarUrl: model.avatarUrl || ""
                    initials: model.initials || "??"
                    avatarColor: model.color || blameRoot.theme.accentPurple
                    maskColor: blameRoot.theme.inputBg
                    initialsFontSize: 8
                }

                Text {
                    x: 28
                    width: 54
                    anchors.verticalCenter: parent.verticalCenter
                    text: model.shortSha || ""
                    color: blameRoot.theme.borderFocus
                    font.family: blameRoot.panel ? blameRoot.panel.monoFont : "Consolas"
                    font.pixelSize: 10
                }

                Text {
                    x: 86
                    width: 112
                    anchors.verticalCenter: parent.verticalCenter
                    text: model.author || ""
                    color: blameRoot.theme.textPrimary
                    font.pixelSize: 10
                    elide: Text.ElideRight
                }

                Text {
                    x: 202
                    width: 72
                    anchors.verticalCenter: parent.verticalCenter
                    text: model.date || ""
                    color: blameRoot.theme.textMuted
                    font.pixelSize: 10
                    elide: Text.ElideRight
                }

                Text {
                    x: 276
                    width: 28
                    anchors.verticalCenter: parent.verticalCenter
                    text: model.lineNumber || ""
                    color: blameRoot.theme.textSecondary
                    font.family: blameRoot.panel ? blameRoot.panel.monoFont : "Consolas"
                    font.pixelSize: 10
                    horizontalAlignment: Text.AlignRight
                }
            }

            Item {
                anchors.left: blameGutter.right
                anchors.leftMargin: 8
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                clip: true

                DiffCodeText {
                    id: blameCodeText
                    panel: blameRoot.panel
                    selTargetName: "blame"
                    rowIndex: index
                    wrapEnabled: false
                    x: 6 - (blameRoot.panel ? blameRoot.panel.horizontalScrollX : 0)
                    width: Math.max(parent.width - 6, implicitWidth)
                    height: implicitHeight
                    anchors.verticalCenter: parent.verticalCenter
                    styledText: model.styledContent || model.content || ""
                    plainText: model.content || ""
                    color: blameRoot.theme.textPrimary
                    fontPixelSize: 11
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: blameRoot.panel ? blameRoot.panel.gridLineColor : blameRoot.theme.diffGridLine
                z: 4
            }
        }

        DiffHorizontalWheelHandler {
            maxScroll: blameRoot.panel ? blameRoot.panel.blameMaxScroll : 0
            scrollX: blameRoot.panel ? blameRoot.panel.horizontalScrollX : 0
            onScrolledTo: (nextX) => {
                if (blameRoot.panel) blameRoot.panel.horizontalScrollX = nextX;
            }
        }
    }

    DiffListSelectionMouseArea {
        anchors.fill: blameListView
        panel: blameRoot.panel
        listView: blameListView
        viewType: "blame"
        z: 5
    }

    DiffHScrollBar {
        id: blameHScrollBar
        anchors.left: parent.left
        anchors.leftMargin: 318
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.bottom: parent.bottom
        contentWidth: blameRoot.panel ? blameRoot.panel.maxCodeWidth : 0
        viewWidth: blameRoot.panel ? blameRoot.panel.blameAvailWidth : 100
        scrollValue: blameRoot.panel ? blameRoot.panel.horizontalScrollX : 0
        onScrollRequested: (val) => {
            if (blameRoot.panel) blameRoot.panel.horizontalScrollX = val;
        }
    }
}
