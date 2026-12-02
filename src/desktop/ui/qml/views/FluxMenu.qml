import QtQuick
import QtQuick.Templates as T
import "../themes"

T.Menu {
    id: control

    readonly property FluxTheme theme: FluxTheme {}

    function computeMaxItemWidth() {
        let maxW = 220;
        for (let i = 0; i < control.count; ++i) {
            const it = control.itemAt(i);
            if (it && it.visible && it.implicitWidth > maxW) {
                maxW = it.implicitWidth;
            }
        }
        return Math.min(480, maxW);
    }

    property real calculatedContentWidth: 220

    // True while the mouse is over the menu's items (for menus that open on hover and close when the mouse leaves)
    readonly property bool pointerInside: menuHover.hovered

    function updateContentWidth() {
        calculatedContentWidth = computeMaxItemWidth();
    }

    function toggle() {
        if (visible) {
            close();
        } else {
            open();
        }
    }

    onAboutToShow: {
        updateContentWidth();
    }

    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            calculatedContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding)

    margins: 6
    overlap: 4
    topPadding: 6
    bottomPadding: 6
    leftPadding: 6
    rightPadding: 6

    transformOrigin: Item.Top

    enter: Transition {
        ParallelAnimation {
            NumberAnimation {
                property: "opacity"
                from: 0.0
                to: 1.0
                duration: 130
                easing.type: Easing.OutCubic
            }
            NumberAnimation {
                property: "scale"
                from: 0.96
                to: 1.0
                duration: 140
                easing.type: Easing.OutCubic
            }
        }
    }

    exit: Transition {
        ParallelAnimation {
            NumberAnimation {
                property: "opacity"
                from: 1.0
                to: 0.0
                duration: 90
                easing.type: Easing.InCubic
            }
            NumberAnimation {
                property: "scale"
                from: 1.0
                to: 0.97
                duration: 90
                easing.type: Easing.InCubic
            }
        }
    }

    delegate: FluxMenuItem {}

    contentItem: ListView {
        implicitHeight: contentHeight
        implicitWidth: control.calculatedContentWidth
        model: control.contentModel
        interactive: Window.window
            ? contentHeight + control.topPadding + control.bottomPadding > control.height
            : false
        clip: true
        currentIndex: control.currentIndex
        spacing: 1
        boundsBehavior: Flickable.StopAtBounds

        HoverHandler { id: menuHover }
    }

    background: Rectangle {
        implicitWidth: 220
        implicitHeight: 36
        color: control.theme.surface
        radius: 12
        border.color: control.theme.borderHighlight
        border.width: 1

        // Soft multi-layer ambient shadow (zero external shader module required)
        Rectangle {
            z: -3
            anchors.fill: parent
            anchors.margins: -12
            anchors.topMargin: -8
            anchors.bottomMargin: -16
            radius: 22
            color: control.theme.shadowBase
            opacity: 0.16
        }
        Rectangle {
            z: -2
            anchors.fill: parent
            anchors.margins: -6
            anchors.topMargin: -4
            anchors.bottomMargin: -9
            radius: 17
            color: control.theme.shadowBase
            opacity: 0.24
        }
        Rectangle {
            z: -1
            anchors.fill: parent
            anchors.margins: -2
            anchors.topMargin: -1
            anchors.bottomMargin: -3
            radius: 14
            color: control.theme.shadowBase
            opacity: 0.34
        }

        // Top subtle specular highlight
        Rectangle {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.topMargin: 1
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            height: 1
            color: control.theme.selectionText
            opacity: 0.07
        }
    }
}
