import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Rectangle {
    id: headerBar

    required property FluxTheme theme
    property Item coordinateHost: headerBar
    property real contentWidth: width
    property int effBranchTagWidth: 220
    property int effGraphWidth: 80
    property int effAuthorWidth: 130
    property int effDateWidth: 155

    signal resizeStateChanged(string colKey)
    signal branchTagWidthUpdated(int newWidth)
    signal branchTagWidthReset()
    signal graphWidthUpdated(int newWidth)
    signal graphWidthReset()
    signal authorWidthUpdated(int newWidth)
    signal authorWidthReset()
    signal dateWidthUpdated(int newWidth)
    signal dateWidthReset()
    signal resetAllWidthsRequested()

    color: headerBar.theme.surfaceElevated

    component ColumnResizeHandle: MouseArea {
        id: resizerHandle
        property string colKey: ""
        property int currentWidth: 100
        property int minWidth: 60
        property int maxWidth: 400
        property bool invertDelta: false
        property string tooltipText: qsTr("Drag to resize • Double-click to reset")
        signal widthUpdated(int newWidth)
        signal resetRequested()

        width: 9
        hoverEnabled: true
        cursorShape: Qt.SplitHCursor
        z: 5

        property real pressX: 0
        property int startWidth: 0

        onPressed: function (mouse) {
            pressX = mapToItem(headerBar.coordinateHost, mouse.x, 0).x;
            startWidth = currentWidth;
            headerBar.resizeStateChanged(colKey);
        }
        onPositionChanged: function (mouse) {
            if (!pressed) return;
            const rawDx = mapToItem(headerBar.coordinateHost, mouse.x, 0).x - pressX;
            const dx = invertDelta ? -rawDx : rawDx;
            const nextW = Math.max(minWidth, Math.min(maxWidth, Math.round(startWidth + dx)));
            widthUpdated(nextW);
        }
        onReleased: headerBar.resizeStateChanged("")
        onCanceled: headerBar.resizeStateChanged("")
        onDoubleClicked: resetRequested()

        ToolTip.visible: containsMouse && !pressed
        ToolTip.delay: 500
        ToolTip.text: tooltipText

        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.topMargin: (resizerHandle.containsMouse || resizerHandle.pressed) ? 0 : 6
            anchors.bottomMargin: (resizerHandle.containsMouse || resizerHandle.pressed) ? 0 : 6
            width: (resizerHandle.containsMouse || resizerHandle.pressed) ? 2 : 1
            color: (resizerHandle.containsMouse || resizerHandle.pressed) ? headerBar.theme.accentCyan : headerBar.theme.border
        }
    }

    Rectangle {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 1
        color: headerBar.theme.border
    }
    Rectangle {
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: 1
        color: headerBar.theme.border
    }

    RowLayout {
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        width: headerBar.contentWidth > 0 ? headerBar.contentWidth : parent.width
        spacing: 0

        // Col 1: BRANCH / TAG
        Item {
            Layout.preferredWidth: headerBar.effBranchTagWidth
            Layout.minimumWidth: headerBar.effBranchTagWidth
            Layout.maximumWidth: headerBar.effBranchTagWidth
            Layout.fillHeight: true

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 10
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideRight
                text: qsTr("BRANCH / TAG")
                color: headerBar.theme.textMuted
                font.pixelSize: 10
                font.bold: true
            }

            ColumnResizeHandle {
                anchors.right: parent.right
                anchors.rightMargin: -4
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                colKey: "branch"
                currentWidth: headerBar.effBranchTagWidth
                minWidth: 90
                maxWidth: 520
                onWidthUpdated: function (w) { headerBar.branchTagWidthUpdated(w); }
                onResetRequested: headerBar.branchTagWidthReset()
            }
        }

        // Col 2: GRAPH (hidden in a line history)
        Item {
            visible: headerBar.effGraphWidth > 0
            Layout.preferredWidth: headerBar.effGraphWidth
            Layout.minimumWidth: headerBar.effGraphWidth
            Layout.maximumWidth: headerBar.effGraphWidth
            Layout.fillHeight: true

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 10
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                text: qsTr("GRAPH")
                color: headerBar.theme.textMuted
                font.pixelSize: 10
                font.bold: true
            }

            ColumnResizeHandle {
                anchors.right: parent.right
                anchors.rightMargin: -4
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                colKey: "graph"
                currentWidth: headerBar.effGraphWidth
                minWidth: 48
                maxWidth: 360
                tooltipText: qsTr("Drag to resize the graph • Double-click to auto-fit")
                onWidthUpdated: function (w) { headerBar.graphWidthUpdated(w); }
                onResetRequested: headerBar.graphWidthReset()
            }
        }

        // Col 3: COMMIT MESSAGE
        Item {
            Layout.fillWidth: true
            Layout.minimumWidth: 140
            Layout.fillHeight: true

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 8
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                text: qsTr("COMMIT MESSAGE")
                color: headerBar.theme.textMuted
                font.pixelSize: 10
                font.bold: true
            }
        }

        // Col 4: AUTHOR
        Item {
            Layout.preferredWidth: headerBar.effAuthorWidth
            Layout.minimumWidth: headerBar.effAuthorWidth
            Layout.maximumWidth: headerBar.effAuthorWidth
            Layout.fillHeight: true

            ColumnResizeHandle {
                anchors.left: parent.left
                anchors.leftMargin: -4
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                colKey: "author"
                currentWidth: headerBar.effAuthorWidth
                minWidth: 70
                maxWidth: 320
                invertDelta: true
                onWidthUpdated: function (w) { headerBar.authorWidthUpdated(w); }
                onResetRequested: headerBar.authorWidthReset()
            }

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 8
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                text: qsTr("AUTHOR")
                color: headerBar.theme.textMuted
                font.pixelSize: 10
                font.bold: true
            }
        }

        // Col 5: COMMIT DATE / TIME
        Item {
            Layout.preferredWidth: headerBar.effDateWidth
            Layout.minimumWidth: headerBar.effDateWidth
            Layout.maximumWidth: headerBar.effDateWidth
            Layout.fillHeight: true

            ColumnResizeHandle {
                anchors.left: parent.left
                anchors.leftMargin: -4
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                colKey: "date"
                currentWidth: headerBar.effDateWidth
                minWidth: 95
                maxWidth: 300
                invertDelta: true
                onWidthUpdated: function (w) { headerBar.dateWidthUpdated(w); }
                onResetRequested: headerBar.dateWidthReset()
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 10
                spacing: 4
                Text {
                    text: qsTr("COMMIT DATE / TIME")
                    color: headerBar.theme.textMuted
                    font.pixelSize: 10
                    font.bold: true
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                MouseArea {
                    id: resetColsBtn
                    Layout.preferredWidth: 18
                    Layout.preferredHeight: 18
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: headerBar.resetAllWidthsRequested()
                    ToolTip.visible: containsMouse
                    ToolTip.text: qsTr("Reset default column widths")
                    Rectangle {
                        anchors.fill: parent
                        radius: 4
                        color: resetColsBtn.containsMouse ? headerBar.theme.cardHover : "transparent"
                    }
                    FluxIcon {
                        anchors.centerIn: parent
                        theme: headerBar.theme
                        name: "reset"
                        size: 13
                        color: resetColsBtn.containsMouse ? headerBar.theme.accentCyan : headerBar.theme.textMuted
                    }
                }
            }
        }
    }
}
