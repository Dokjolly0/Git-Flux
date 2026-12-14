import QtQuick
import "../themes"

MouseArea {
    id: handle
    property rect frame
    property bool horizontal: false
    property bool reversed: false
    property real paneSize: 0
    property real startSize: 0
    property real startPosition: 0
    signal resizeRequested(real size)

    x: frame.x
    y: frame.y
    width: frame.width
    height: frame.height
    visible: width > 0 && height > 0
    hoverEnabled: true
    preventStealing: true
    cursorShape: horizontal ? Qt.SizeVerCursor : Qt.SizeHorCursor

    function position(mouse) {
        const point = mapToItem(parent, mouse.x, mouse.y);
        return horizontal ? point.y : point.x;
    }

    onPressed: function(mouse) {
        startSize = paneSize;
        startPosition = position(mouse);
    }
    onPositionChanged: function(mouse) {
        if (pressed) resizeRequested(startSize + (position(mouse) - startPosition) * (reversed ? -1 : 1));
    }

    Rectangle {
        anchors.centerIn: parent
        width: handle.horizontal ? 40 : 2
        height: handle.horizontal ? 2 : 36
        radius: 1
        color: handle.containsMouse || handle.pressed ? Theme.accentCyan : Theme.borderSubtle
    }
}
