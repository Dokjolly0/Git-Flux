import QtQuick
import "../themes"

Item {
    id: handle
    property rect frame
    property bool horizontal: false
    property bool reversed: false
    property real paneSize: 0
    property int scopeRevision: 0
    property string label: ""
    signal resizeRequested(real size)

    x: frame.x
    y: frame.y
    width: frame.width
    height: frame.height
    visible: width > 0 && height > 0
    activeFocusOnTab: enabled
    Accessible.role: Accessible.Splitter
    Accessible.name: label

    // Arrow keys move the divider in the physical direction of the arrow.
    Keys.onPressed: function(event) {
        const previous = horizontal ? Qt.Key_Up : Qt.Key_Left;
        const next = horizontal ? Qt.Key_Down : Qt.Key_Right;
        if (event.key !== previous && event.key !== next) return;
        event.accepted = true;
        const step = event.modifiers & Qt.ShiftModifier ? 40 : 10;
        resizeRequested(paneSize + step * (event.key === previous ? -1 : 1) * (reversed ? -1 : 1));
    }

    MouseArea {
        id: pointer
        anchors.fill: parent
        hoverEnabled: true
        preventStealing: true
        cursorShape: handle.horizontal ? Qt.SizeVerCursor : Qt.SizeHorCursor
        property real startSize: 0
        property real startPosition: 0
        property int pressedRevision: 0

        function position(mouse) {
            const point = mapToItem(handle.parent, mouse.x, mouse.y);
            return handle.horizontal ? point.y : point.x;
        }

        onPressed: function(mouse) {
            pressedRevision = handle.scopeRevision;
            startSize = handle.paneSize;
            startPosition = position(mouse);
        }
        onPositionChanged: function(mouse) {
            if (pressed && pressedRevision === handle.scopeRevision)
                handle.resizeRequested(startSize + (position(mouse) - startPosition) * (handle.reversed ? -1 : 1));
        }
    }

    Rectangle {
        anchors.centerIn: parent
        width: handle.horizontal ? 40 : 2
        height: handle.horizontal ? 2 : 36
        radius: 1
        color: handle.enabled && (pointer.containsMouse || pointer.pressed || handle.activeFocus)
            ? Theme.accentCyan : Theme.borderSubtle
    }
}
