import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../themes"

ScrollView {
    id: tabScroll

    required property FluxTheme theme
    property var terminalVm: null
    property color defaultTabAccent: theme.defaultTabAccent

    signal focusInputRequested()
    signal renameTabRequested(int tabIdx)
    signal closeTabRequested(int tabIdx)
    signal openTabMenuRequested(int tabIdx, var anchorItem, real mx, real my)
    signal openShellBadgeMenuRequested(var badgeItem)

    SmoothWheelScroller {}
    clip: true
    ScrollBar.vertical.policy: ScrollBar.AlwaysOff

    RowLayout {
        height: tabScroll.availableHeight
        spacing: 4

        Repeater {
            model: tabScroll.terminalVm ? tabScroll.terminalVm.tabs : []

            delegate: Rectangle {
                id: termTabRect
                required property var modelData
                readonly property int tabIdx: (modelData && modelData.index !== undefined) ? modelData.index : 0
                readonly property bool isActive: Boolean(tabScroll.terminalVm && tabScroll.terminalVm.activeTabIndex === tabIdx)
                readonly property bool isBusy: Boolean(modelData && modelData.isRunning)
                readonly property string customColor: (modelData && modelData.accentColor) ? modelData.accentColor : ""
                readonly property color tabAccent: customColor.length > 0 ? customColor : tabScroll.defaultTabAccent

                Layout.preferredHeight: 26
                Layout.alignment: Qt.AlignVCenter
                implicitWidth: termTabRow.implicitWidth + 16
                radius: 7
                color: customColor.length > 0
                    ? (isActive ? Qt.alpha(tabAccent, 0.16) : (termTabMa.containsMouse ? Qt.alpha(tabAccent, 0.10) : Qt.alpha(tabAccent, 0.05)))
                    : (isActive ? tabScroll.theme.surfaceGlass : (termTabMa.containsMouse ? tabScroll.theme.surfaceElevated : "transparent"))
                border.color: customColor.length > 0
                    ? (isActive ? Qt.alpha(tabAccent, 0.68) : (termTabMa.containsMouse ? Qt.alpha(tabAccent, 0.42) : Qt.alpha(tabAccent, 0.22)))
                    : (isActive ? tabScroll.theme.borderHighlight : (termTabMa.containsMouse ? tabScroll.theme.border : "transparent"))
                border.width: 1

                Rectangle {
                    visible: termTabRect.isActive
                    anchors.bottom: parent.bottom
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.max(16, parent.width - 16)
                    height: 2
                    radius: 1
                    color: termTabRect.tabAccent
                }

                MouseArea {
                    id: termTabMa
                    objectName: "termTabMouseArea_" + termTabRect.tabIdx
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: function (mouse) {
                        if (!tabScroll.terminalVm) return;
                        if (mouse.button === Qt.RightButton) {
                            tabScroll.openTabMenuRequested(termTabRect.tabIdx, termTabMa, mouse.x, mouse.y);
                            return;
                        }
                        tabScroll.terminalVm.activeTabIndex = termTabRect.tabIdx;
                        tabScroll.focusInputRequested();
                    }
                    onDoubleClicked: function (mouse) {
                        if (mouse.button === Qt.LeftButton) {
                            tabScroll.renameTabRequested(termTabRect.tabIdx);
                        }
                    }
                }

                RowLayout {
                    id: termTabRow
                    anchors.centerIn: parent
                    spacing: 6

                    Rectangle {
                        objectName: "termTabDot_" + termTabRect.tabIdx
                        width: 6
                        height: 6
                        radius: 3
                        color: termTabRect.isBusy
                            ? tabScroll.theme.warning
                            : ((termTabRect.customColor.length > 0 || termTabRect.isActive)
                                ? termTabRect.tabAccent
                                : tabScroll.theme.textPlaceholder)

                        SequentialAnimation on opacity {
                            running: termTabRect.isBusy
                            loops: Animation.Infinite
                            NumberAnimation { from: 1.0; to: 0.25; duration: 450 }
                            NumberAnimation { from: 0.25; to: 1.0; duration: 450 }
                        }
                    }

                    Text {
                        objectName: "termTabTitle_" + termTabRect.tabIdx
                        text: termTabRect.modelData ? (termTabRect.modelData.title || "Terminal") : "Terminal"
                        color: termTabRect.isActive ? tabScroll.theme.textPrimary : tabScroll.theme.textSecondary
                        font.pixelSize: 11
                        font.bold: termTabRect.isActive
                    }

                    Rectangle {
                        id: shellBadge
                        objectName: termTabRect.isActive ? "activeTabShellBadge" : ""
                        readonly property string shellId: (termTabRect.modelData && termTabRect.modelData.shellId)
                            ? termTabRect.modelData.shellId
                            : "auto"
                        readonly property bool canSwitchShell: Boolean(
                            tabScroll.terminalVm && tabScroll.terminalVm.availableShells.length > 1
                        )
                        visible: termTabRect.isActive && (canSwitchShell || (shellId.length > 0 && shellId !== "auto"))
                        Layout.preferredHeight: 16
                        implicitWidth: shellBadgeText.implicitWidth + (canSwitchShell ? 10 : 4)
                        radius: 4
                        color: canSwitchShell && shellBadgeMa.containsMouse ? tabScroll.theme.cardHover : (canSwitchShell ? tabScroll.theme.infoBg : "transparent")
                        border.color: canSwitchShell && shellBadgeMa.containsMouse ? tabScroll.theme.borderFocus : (canSwitchShell ? tabScroll.theme.borderHighlight : "transparent")
                        border.width: canSwitchShell ? 1 : 0

                        Text {
                            id: shellBadgeText
                            anchors.centerIn: parent
                            text: shellBadge.canSwitchShell ? (shellBadge.shellId + " ▾") : shellBadge.shellId
                            color: shellBadge.canSwitchShell && shellBadgeMa.containsMouse ? tabScroll.theme.infoText : tabScroll.theme.textSecondary
                            font.pixelSize: 9
                            font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                        }

                        MouseArea {
                            id: shellBadgeMa
                            z: 2
                            anchors.fill: parent
                            enabled: shellBadge.canSwitchShell
                            hoverEnabled: true
                            cursorShape: shellBadge.canSwitchShell ? Qt.PointingHandCursor : Qt.ArrowCursor
                            ToolTip.visible: shellBadge.canSwitchShell && containsMouse
                            ToolTip.text: "Cambia shell per questa scheda (attuale: " + shellBadge.shellId + ")"
                            onClicked: {
                                if (tabScroll.terminalVm && shellBadge.canSwitchShell) {
                                    tabScroll.openShellBadgeMenuRequested(shellBadge);
                                }
                            }
                        }
                    }

                    MouseArea {
                        id: closeTermTabBtn
                        z: 2
                        width: 16
                        height: 16
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor

                        Rectangle {
                            anchors.fill: parent
                            radius: 4
                            color: closeTermTabBtn.containsMouse ? tabScroll.theme.dangerBg : "transparent"
                        }
                        Text {
                            anchors.centerIn: parent
                            text: "×"
                            color: closeTermTabBtn.containsMouse ? tabScroll.theme.dangerText : tabScroll.theme.textMuted
                            font.pixelSize: 12
                            font.bold: true
                        }
                        onClicked: tabScroll.closeTabRequested(termTabRect.tabIdx)
                    }
                }
            }
        }

        // New Terminal Tab split button (+ and shell selector)
        Rectangle {
            Layout.preferredHeight: 24
            Layout.alignment: Qt.AlignVCenter
            implicitWidth: newTabRow.implicitWidth + 2
            radius: 7
            color: tabScroll.theme.surface
            border.color: (addTabBtn.hovered || shellMenuBtn.hovered || shellPickerMenu.opened) ? tabScroll.theme.borderHighlight : tabScroll.theme.borderSubtle
            border.width: 1

            RowLayout {
                id: newTabRow
                anchors.centerIn: parent
                spacing: 0

                Button {
                    id: addTabBtn
                    Layout.preferredWidth: 24
                    Layout.preferredHeight: 22
                    hoverEnabled: true
                    background: Rectangle {
                        radius: tabScroll.theme.radiusXs
                        color: addTabBtn.hovered ? tabScroll.theme.cardHover : "transparent"
                    }
                    contentItem: Text {
                        text: "+"
                        color: addTabBtn.hovered ? tabScroll.theme.textPrimary : tabScroll.theme.textSecondary
                        font.pixelSize: 13
                        font.bold: true
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    ToolTip.visible: hovered
                    ToolTip.text: "Nuova scheda terminale nella root del repository (Ctrl+Shift+T)"
                    onClicked: {
                        if (tabScroll.terminalVm) {
                            tabScroll.terminalVm.createTab("");
                            tabScroll.focusInputRequested();
                        }
                    }
                }

                Rectangle {
                    visible: tabScroll.terminalVm && tabScroll.terminalVm.availableShells.length > 1
                    Layout.preferredWidth: 1
                    Layout.preferredHeight: 12
                    color: tabScroll.theme.borderHighlight
                }

                Button {
                    id: shellMenuBtn
                    visible: tabScroll.terminalVm && tabScroll.terminalVm.availableShells.length > 1
                    Layout.preferredWidth: 18
                    Layout.preferredHeight: 22
                    hoverEnabled: true
                    background: Rectangle {
                        radius: tabScroll.theme.radiusXs
                        color: (shellMenuBtn.hovered || shellPickerMenu.opened) ? tabScroll.theme.cardHover : "transparent"
                    }
                    contentItem: Text {
                        text: "▾"
                        color: shellPickerMenu.opened ? tabScroll.theme.borderFocus : tabScroll.theme.textSecondary
                        font.pixelSize: 9
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    ToolTip.visible: hovered
                    ToolTip.text: "Apri nuova scheda con shell specifica"
                    onClicked: shellPickerMenu.open()

                    FluxMenu {
                        id: shellPickerMenu
                        y: shellMenuBtn.height + 4

                        Repeater {
                            model: tabScroll.terminalVm ? tabScroll.terminalVm.availableShells : []
                            FluxMenuItem {
                                required property var modelData
                                text: ">_ Nuova tab " + (modelData ? modelData.displayName : "")
                                font.pixelSize: 11
                                onClicked: {
                                    if (tabScroll.terminalVm && modelData) {
                                        tabScroll.terminalVm.createTab(modelData.id);
                                        tabScroll.focusInputRequested();
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
