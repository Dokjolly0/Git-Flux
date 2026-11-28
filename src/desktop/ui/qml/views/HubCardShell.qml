import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../themes"

Rectangle {
    id: cardShell
    readonly property FluxTheme fluxTheme: FluxTheme {}

    // Card framing & theme accent
    property color accentColor: fluxTheme.accentCyan
    property bool showAccentBar: false
    property color baseCardColor: fluxTheme.card
    property color hoverCardColor: fluxTheme.cardHover
    property color baseBorderColor: fluxTheme.borderSubtle
    property color hoverBorderColor: Qt.alpha(accentColor, 0.72)
    property bool isDropTarget: false
    property color dropOverlayColor: Qt.alpha(accentColor, 0.22)
    property color dropBorderColor: accentColor

    // Header configuration
    property bool showDragGrip: true
    property string dragGripTooltip: ""
    property bool suppressGripTooltip: false
    property string leadingIcon: ""
    property int leadingIconSize: 14
    property bool showColorDot: false
    property string colorDotTooltip: ""
    property string titleText: ""
    property string badgeText: ""
    property string badgeIcon: ""
    property color badgeIconColor: fluxTheme.accentCyan
    property color badgeBgColor: Qt.alpha(accentColor, 0.16)
    property color badgeBorderColor: Qt.alpha(accentColor, 0.55)
    property color badgeTextColor: fluxTheme.textPrimary
    property int badgeRadius: 9

    // Primary action button on header right
    property bool primaryActionVisible: true
    property string primaryActionIcon: "▶"
    property color primaryActionIconColor: accentColor
    property string primaryActionText: "Apri"
    property color primaryActionTextColor: fluxTheme.textPrimary
    property color primaryActionBgColor: Qt.alpha(accentColor, 0.20)
    property color primaryActionHoverColor: Qt.alpha(accentColor, 0.34)
    property color primaryActionBorderColor: Qt.alpha(accentColor, 0.68)
    property color primaryActionHoverBorderColor: Qt.alpha(accentColor, 0.95)
    property string primaryActionTooltip: ""

    // Optional drop-target banner
    property bool dropBannerVisible: false
    property string dropBannerText: ""
    property color dropBannerBgColor: Qt.alpha(accentColor, 0.20)
    property color dropBannerBorderColor: accentColor
    property color dropBannerTextColor: fluxTheme.textPrimary

    // Drag & double-click interaction
    property bool interactiveCursor: true
    property bool dragEnabled: false
    property bool isDragging: false
    property var dragContainer: null

    readonly property alias hovered: cardMouse.containsMouse
    default property alias bodyItems: bodyContainer.data
    property alias headerActions: headerActionsRow.data

    signal colorDotClicked()
    signal primaryActionClicked()
    signal doubleClicked()
    signal dragThresholdReached()
    signal dragMoved(real rootX, real rootY)
    signal dragEnded()
    signal dragCanceled()

    implicitHeight: cardColLayout.implicitHeight + 18
    radius: 10
    color: cardShell.isDropTarget
        ? cardShell.dropOverlayColor
        : (cardMouse.containsMouse ? cardShell.hoverCardColor : cardShell.baseCardColor)
    border.color: cardShell.isDropTarget
        ? cardShell.dropBorderColor
        : (cardMouse.containsMouse ? cardShell.hoverBorderColor : cardShell.baseBorderColor)
    border.width: cardShell.isDropTarget ? 2 : 1
    scale: cardShell.isDropTarget ? 1.02 : 1.0

    Behavior on scale { NumberAnimation { duration: cardShell.fluxTheme.animFast } }
    Behavior on color { ColorAnimation { duration: cardShell.fluxTheme.animFast } }
    Behavior on border.color { ColorAnimation { duration: cardShell.fluxTheme.animFast } }

    Rectangle {
        visible: cardShell.showAccentBar
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.topMargin: 7
        anchors.bottomMargin: 7
        anchors.leftMargin: 3
        width: 3
        radius: 1.5
        color: cardShell.accentColor
    }

    ColumnLayout {
        id: cardColLayout
        anchors.fill: parent
        anchors.margins: 10
        anchors.leftMargin: cardShell.showAccentBar ? 13 : 10
        spacing: 6

        RowLayout {
            Layout.fillWidth: true
            spacing: 5

            Text {
                visible: cardShell.showDragGrip
                text: "⋮⋮"
                color: cardMouse.containsMouse ? cardShell.accentColor : cardShell.fluxTheme.textPlaceholder
                font.pixelSize: 13
                ToolTip.visible: cardMouse.containsMouse && !cardShell.suppressGripTooltip && cardShell.dragGripTooltip.length > 0
                ToolTip.text: cardShell.dragGripTooltip
            }

            Text {
                visible: cardShell.leadingIcon.length > 0
                text: cardShell.leadingIcon
                font.pixelSize: cardShell.leadingIconSize
            }

            Rectangle {
                visible: cardShell.showColorDot
                width: 11
                height: 11
                radius: 5.5
                color: cardShell.accentColor
                border.color: colorDotMa.containsMouse ? cardShell.fluxTheme.textPrimary : Qt.alpha(cardShell.accentColor, 0.35)
                border.width: colorDotMa.containsMouse ? 1.5 : 1

                MouseArea {
                    id: colorDotMa
                    anchors.fill: parent
                    anchors.margins: -4
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    ToolTip.visible: containsMouse && cardShell.colorDotTooltip.length > 0
                    ToolTip.text: cardShell.colorDotTooltip
                    onClicked: cardShell.colorDotClicked()
                }
            }

            Text {
                id: cardTitleText
                text: cardShell.titleText
                color: cardShell.fluxTheme.textPrimary
                font.pixelSize: 13
                font.bold: true
                elide: Text.ElideRight
                Layout.fillWidth: true
                Layout.minimumWidth: 40
                Layout.maximumWidth: Math.ceil(Math.max(titleMetrics.advanceWidth, titleMetrics.boundingRect.width)) + 4

                TextMetrics {
                    id: titleMetrics
                    font: cardTitleText.font
                    text: cardTitleText.text
                }
            }

            Rectangle {
                visible: cardShell.badgeText.length > 0
                height: 18
                implicitWidth: Math.max(cardShell.badgeRadius < 9 ? 60 : 0, badgeRow.implicitWidth + 10)
                radius: cardShell.badgeRadius
                color: cardShell.badgeBgColor
                border.color: cardShell.badgeBorderColor
                border.width: 1

                RowLayout {
                    id: badgeRow
                    anchors.centerIn: parent
                    spacing: 3

                    Text {
                        visible: cardShell.badgeIcon.length > 0
                        text: cardShell.badgeIcon
                        color: cardShell.badgeIconColor
                        font.pixelSize: 10
                    }

                    Text {
                        text: cardShell.badgeText
                        color: cardShell.badgeTextColor
                        font.pixelSize: 10
                        font.bold: cardShell.badgeRadius >= 9
                    }
                }
            }

            Item { Layout.fillWidth: true }

            Button {
                visible: cardShell.primaryActionVisible
                Layout.preferredHeight: 26
                leftPadding: 10
                rightPadding: 10
                hoverEnabled: true
                ToolTip.visible: hovered && cardShell.primaryActionTooltip.length > 0
                ToolTip.text: cardShell.primaryActionTooltip
                onClicked: cardShell.primaryActionClicked()

                contentItem: RowLayout {
                    spacing: cardShell.primaryActionIcon.length > 0 ? 5 : 0
                    Text {
                        visible: cardShell.primaryActionIcon.length > 0
                        text: cardShell.primaryActionIcon
                        font.pixelSize: 9
                        color: cardShell.primaryActionIconColor
                    }
                    Text {
                        text: cardShell.primaryActionText
                        color: cardShell.primaryActionTextColor
                        font.pixelSize: 11
                        font.bold: true
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }

                background: Rectangle {
                    color: parent.hovered ? cardShell.primaryActionHoverColor : cardShell.primaryActionBgColor
                    radius: 7
                    border.color: parent.hovered ? cardShell.primaryActionHoverBorderColor : cardShell.primaryActionBorderColor
                    border.width: 1
                    Behavior on color { ColorAnimation { duration: cardShell.fluxTheme.animFast } }
                    Behavior on border.color { ColorAnimation { duration: cardShell.fluxTheme.animFast } }
                }
            }

            RowLayout {
                id: headerActionsRow
                spacing: 5
            }
        }

        Rectangle {
            Layout.fillWidth: true
            height: 24
            visible: cardShell.dropBannerVisible
            radius: 6
            color: cardShell.dropBannerBgColor
            border.color: cardShell.dropBannerBorderColor

            Text {
                anchors.centerIn: parent
                text: cardShell.dropBannerText
                color: cardShell.dropBannerTextColor
                font.pixelSize: 10
                font.bold: true
            }
        }

        ColumnLayout {
            id: bodyContainer
            Layout.fillWidth: true
            spacing: 6
        }
    }

    MouseArea {
        id: cardMouse
        anchors.fill: parent
        hoverEnabled: true
        preventStealing: true
        z: -1
        cursorShape: cardShell.interactiveCursor
            ? (pressed && cardShell.dragEnabled ? Qt.ClosedHandCursor : Qt.PointingHandCursor)
            : Qt.ArrowCursor
        onDoubleClicked: cardShell.doubleClicked()

        property point pressPoint: Qt.point(0, 0)
        onPressed: function (mouse) { pressPoint = Qt.point(mouse.x, mouse.y); }
        onPositionChanged: function (mouse) {
            if (pressed && cardShell.dragEnabled && cardShell.dragContainer) {
                const dx = mouse.x - pressPoint.x;
                const dy = mouse.y - pressPoint.y;
                if (!cardShell.isDragging && (Math.abs(dx) > 5 || Math.abs(dy) > 5)) {
                    cardShell.dragThresholdReached();
                }
                if (cardShell.isDragging) {
                    const pt = mapToItem(cardShell.dragContainer, mouse.x, mouse.y);
                    cardShell.dragMoved(pt.x, pt.y);
                }
            }
        }
        onReleased: if (cardShell.isDragging) cardShell.dragEnded()
        onCanceled: if (cardShell.isDragging) cardShell.dragCanceled()
    }
}
