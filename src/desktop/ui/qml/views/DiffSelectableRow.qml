import QtQuick

Rectangle {
    id: selectableRow
    property bool isHeaderRow: false
    property DiffCodeText codeEdit: null
    property DiffCodeText leftCodeEdit: null
    property DiffCodeText rightCodeEdit: null

    // Line history: the row shows a line of the followed block (marked with a tint and an edge bar)
    property bool isBlockLine: false
    property color blockMarkerColor: "transparent"

    Rectangle {
        anchors.fill: parent
        visible: selectableRow.isBlockLine
        color: Qt.alpha(selectableRow.blockMarkerColor, 0.10)
        z: 50
    }
    Rectangle {
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 3
        visible: selectableRow.isBlockLine
        color: selectableRow.blockMarkerColor
        z: 51
    }
}
