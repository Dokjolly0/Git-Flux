import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

Rectangle {
    id: tabBarRoot
    readonly property FluxTheme theme: Theme

    property var sessionVm: null
    property string hoveredGroupId: ""
    property color hoveredGroupColor: theme.borderFocus
    property var collapsedGroupIds: ({})

    signal returnToHomeRequested()
    signal quickOpenRequested()
    signal settingsRequested()
    signal layoutSettingsRequested()

    // Click on the "+" of a group chip: one missing member opens at once; several show the menu
    function openMissingMembers(groupId, members, anchorItem) {
        if (!sessionVm || !members || members.length === 0) return;
        if (members.length === 1) {
            sessionVm.openGroupMember(members[0].repoId);
            return;
        }
        showMissingMembersMenu(groupId, members, anchorItem);
    }

    // The menu stays a child of the tab bar: the "+" it opens from hides and is rebuilt with the chips, and a
    // popup parented to it would be orphaned (stuck open, even on the Home)
    function showMissingMembersMenu(groupId, members, anchorItem) {
        if (!members || members.length < 2) return;
        menuCloseTimer.stop();
        if (missingMembersMenu.opened && missingMembersMenu.groupId === groupId) return;
        const pos = anchorItem.mapToItem(tabBarRoot, 0, anchorItem.height + 4);
        missingMembersMenu.groupId = groupId;
        missingMembersMenu.members = members;
        missingMembersMenu.x = pos.x;
        missingMembersMenu.y = pos.y;
        missingMembersMenu.open();
    }

    // Hover over the "+" (set by the chips) or over the menu keeps the menu open; leaving both closes it after a
    // short grace period, enough to move from the "+" into the menu
    property bool missingMembersAnchorHovered: false
    onMissingMembersAnchorHoveredChanged: {
        if (!missingMembersAnchorHovered) menuCloseTimer.restart();
    }

    Timer {
        id: menuCloseTimer
        interval: 350
        onTriggered: {
            if (!tabBarRoot.missingMembersAnchorHovered && !missingMembersMenu.pointerInside) {
                missingMembersMenu.close();
            }
        }
    }

    onVisibleChanged: if (!visible) missingMembersMenu.close()

    // Tabs changed (a member opened, a tab closed...): the chips are rebuilt, the "+" under the mouse with them,
    // and the menu's list would be stale
    Connections {
        target: tabBarRoot.sessionVm
        function onTabsChanged() {
            tabBarRoot.missingMembersAnchorHovered = false;
            missingMembersMenu.close();
        }
    }

    function isGroupCollapsed(groupId) {
        return Boolean(groupId && collapsedGroupIds && collapsedGroupIds[groupId] === true);
    }

    function toggleGroupCollapsed(groupId) {
        if (!groupId) return;
        const next = Object.assign({}, collapsedGroupIds || {});
        if (next[groupId]) {
            delete next[groupId];
        } else {
            next[groupId] = true;
        }
        collapsedGroupIds = next;
    }

    function buildTabTooltipText(tabData) {
        if (!tabData) return "";
        const lines = [];
        let header = tabData.name || "Repository";
        if (tabData.branch && tabData.branch.length > 0) {
            header += "  (" + tabData.branch + ")";
        }
        if (tabData.isDirty) {
            header += qsTr("  • Local changes");
        }
        lines.push(header);
        if (tabData.groups && tabData.groups.length > 0) {
            const names = [];
            for (let i = 0; i < tabData.groups.length; ++i) {
                names.push("• " + tabData.groups[i].name);
            }
            lines.push((tabData.groups.length > 1 ? qsTr("Shared groups: ") : qsTr("Group: ")) + names.join("   "));
        }
        if (tabData.path && tabData.path.length > 0) {
            lines.push(tabData.path);
        }
        const shortcut = tabShortcutLabel(tabData.tabIndex);
        if (shortcut.length > 0) {
            lines.push(qsTr("Shortcut: %1").arg(shortcut));
        }
        return lines.join("\n");
    }

    // Position of a tab in the order the bar shows it (clusters), -1 if not found
    function tabPosition(tabIndex) {
        const clusters = sessionVm ? sessionVm.tabClusters : [];
        let position = 0;
        for (let c = 0; c < clusters.length; ++c) {
            const tabs = clusters[c].tabs || [];
            for (let t = 0; t < tabs.length; ++t) {
                if (tabs[t].tabIndex === tabIndex) return position;
                ++position;
            }
        }
        return -1;
    }

    function tabCount() {
        return sessionVm && sessionVm.tabs ? sessionVm.tabs.length : 0;
    }

    // Key of one digit of a tab number (Ctrl+0 ... Ctrl+9)
    function digitKeyLabel(digit) {
        if (digit === 0) return FluxShortcuts.labels["tabs.digit0"];
        if (digit === 9) return FluxShortcuts.labels["tabs.goToLast"];
        return FluxShortcuts.labels["tabs.goTo" + digit];
    }

    // Keys that jump to this tab: Ctrl+1 ... Ctrl+8 by position, Ctrl+9 for the last one; with multi-digit tab
    // numbers, the digits of the position (tab 12: "Ctrl+1, Ctrl+2")
    function tabShortcutLabel(tabIndex) {
        const position = tabPosition(tabIndex);
        if (position < 0) return "";
        if (sessionVm && sessionVm.multiDigitTabNumbers) {
            const digits = String(position + 1).split("");
            if (digits.length > 2) return "";
            return digits.map(function (d) { return tabBarRoot.digitKeyLabel(Number(d)); }).join(", ");
        }
        if (position < 8) return FluxShortcuts.labels["tabs.goTo" + (position + 1)];
        if (position === tabCount() - 1) return FluxShortcuts.labels["tabs.goToLast"];
        return "";
    }

    implicitHeight: 44
    color: theme.headerBg

    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: tabBarRoot.theme.borderSubtle
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        spacing: 8

        // Back to Home Hub button
        Button {
            id: homeBtn
            Layout.preferredHeight: 30
            Layout.alignment: Qt.AlignVCenter
            leftPadding: 10
            rightPadding: 10
            hoverEnabled: true
            background: Rectangle {
                color: homeBtn.down
                    ? tabBarRoot.theme.cardHover
                    : (homeBtn.hovered ? tabBarRoot.theme.surfaceGlass : tabBarRoot.theme.surfaceElevated)
                radius: tabBarRoot.theme.radiusSm
                border.color: homeBtn.hovered ? tabBarRoot.theme.borderHighlight : tabBarRoot.theme.borderSubtle
                border.width: 1

                Behavior on color {
                    ColorAnimation { duration: tabBarRoot.theme.animFast }
                }
                Behavior on border.color {
                    ColorAnimation { duration: tabBarRoot.theme.animFast }
                }
            }
            contentItem: RowLayout {
                spacing: 6
                Image {
                    Layout.preferredWidth: 16
                    Layout.preferredHeight: 16
                    Layout.alignment: Qt.AlignVCenter
                    sourceSize.width: 16
                    sourceSize.height: 16
                    source: "qrc:/qt/qml/GitFlux/Desktop/assets/logo.png"
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                    mipmap: true
                }
                Text {
                    text: "Home"
                    color: tabBarRoot.theme.textPrimary
                    font.bold: true
                    font.pixelSize: 11
                }
            }
            onClicked: tabBarRoot.returnToHomeRequested()
        }

        // Active Workspace Indicator Badge
        Rectangle {
            id: workspaceBadge
            readonly property color wsAccent: (tabBarRoot.sessionVm && tabBarRoot.sessionVm.currentGroupColor && tabBarRoot.sessionVm.currentGroupColor.length > 0)
                ? tabBarRoot.sessionVm.currentGroupColor
                : tabBarRoot.theme.borderFocus
            visible: Boolean(tabBarRoot.sessionVm && tabBarRoot.sessionVm.sessionKind === "workspace"
                && tabBarRoot.sessionVm.currentGroupName && tabBarRoot.sessionVm.currentGroupName.length > 0)
            Layout.preferredHeight: 28
            Layout.alignment: Qt.AlignVCenter
            implicitWidth: workspaceBadgeRow.implicitWidth + 16
            radius: 14
            color: Qt.alpha(wsAccent, 0.16)
            border.color: Qt.alpha(wsAccent, 0.55)
            border.width: 1

            RowLayout {
                id: workspaceBadgeRow
                anchors.centerIn: parent
                spacing: 6

                Rectangle {
                    width: 7
                    height: 7
                    radius: 2
                    color: workspaceBadge.wsAccent
                }

                Text {
                    text: tabBarRoot.sessionVm ? tabBarRoot.sessionVm.currentGroupName : ""
                    color: tabBarRoot.theme.textPrimary
                    font.bold: true
                    font.pixelSize: 11
                }

                MouseArea {
                    id: closeWsBtn
                    width: 18
                    height: 18
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    Rectangle {
                        anchors.fill: parent
                        radius: 9
                        color: closeWsBtn.containsMouse ? tabBarRoot.theme.dangerBg : "transparent"
                    }
                    FluxIcon {
                        anchors.centerIn: parent
                        theme: tabBarRoot.theme
                        name: "close"
                        size: 12
                        color: closeWsBtn.containsMouse ? tabBarRoot.theme.danger : Qt.alpha(workspaceBadge.wsAccent, 0.90)
                    }
                    ToolTip.visible: closeWsBtn.containsMouse
                    ToolTip.text: qsTr("Close workspace and return to Home (%1)").arg(FluxShortcuts.labels["tabs.closeAll"])
                    onClicked: {
                        if (tabBarRoot.sessionVm) {
                            tabBarRoot.sessionVm.closeAllTabs();
                        }
                    }
                }
            }
        }

        // Separator
        Rectangle {
            Layout.preferredWidth: 1
            Layout.preferredHeight: 20
            Layout.alignment: Qt.AlignVCenter
            color: tabBarRoot.theme.borderSubtle
        }

        // Scrollable Tab Bar with Chrome/Arc-style Colored Group Clusters & Multi-Group Dots
        ScrollView {
            id: tabsScrollView
            SmoothWheelScroller {}
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            ScrollBar.vertical.policy: ScrollBar.AlwaysOff

            RowLayout {
                height: tabsScrollView.availableHeight
                spacing: 10

                Repeater {
                    model: tabBarRoot.sessionVm ? tabBarRoot.sessionVm.tabClusters : null

                    delegate: Item {
                        id: clusterBox
                        required property var modelData
                        readonly property var clusterData: modelData
                        readonly property bool isUngrouped: Boolean(clusterData && clusterData.isUngrouped)
                        readonly property string clusterGroupId: (clusterData && clusterData.groupId) ? clusterData.groupId : ""
                        readonly property string clusterGroupName: (clusterData && clusterData.groupName) ? clusterData.groupName : ""
                        readonly property color clusterColor: (clusterData && clusterData.groupColor && clusterData.groupColor.length > 0)
                            ? clusterData.groupColor
                            : tabBarRoot.theme.borderFocus
                        readonly property var clusterTabs: (clusterData && clusterData.tabs) ? clusterData.tabs : []
                        readonly property bool isCollapsed: !isUngrouped && tabBarRoot.isGroupCollapsed(clusterGroupId)
                        readonly property bool isClusterHovered: !isUngrouped && tabBarRoot.hoveredGroupId === clusterGroupId
                        // Members of the group not open in any tab ({repoId, name}, in the group's order)
                        readonly property var missingMembers: (clusterData && clusterData.missingMembers) ? clusterData.missingMembers : []
                        readonly property int memberCount: (clusterData && clusterData.memberCount) ? clusterData.memberCount : 0
                        readonly property int openMemberCount: (clusterData && clusterData.openMemberCount) ? clusterData.openMemberCount : 0

                        Layout.preferredHeight: 36
                        Layout.alignment: Qt.AlignVCenter
                        implicitWidth: clusterRow.implicitWidth

                        Rectangle {
                            visible: !clusterBox.isUngrouped
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: 2
                            radius: 1
                            color: clusterBox.clusterColor
                            opacity: clusterBox.isClusterHovered ? 0.95 : 0.45

                            Behavior on opacity {
                                NumberAnimation { duration: 120 }
                            }
                        }

                        RowLayout {
                            id: clusterRow
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 5

                            Rectangle {
                                objectName: "groupChip_" + clusterBox.clusterGroupId
                                visible: !clusterBox.isUngrouped
                                Layout.preferredHeight: 26
                                Layout.alignment: Qt.AlignVCenter
                                implicitWidth: groupChipRow.implicitWidth + 14
                                radius: 7
                                color: Qt.alpha(clusterBox.clusterColor, chipHover.hovered ? 0.28 : 0.14)
                                border.color: Qt.alpha(clusterBox.clusterColor, chipHover.hovered ? 0.90 : 0.48)
                                border.width: 1

                                // Hover of the whole chip, buttons included: a MouseArea loses it over the buttons (they are
                                // MouseAreas on top), which hid them and shrank the chip under the cursor. The chip grows to
                                // the right when hovered and keeps its size while the cursor is anywhere on it.
                                HoverHandler {
                                    id: chipHover
                                    onHoveredChanged: {
                                        if (hovered) {
                                            tabBarRoot.hoveredGroupId = clusterBox.clusterGroupId;
                                            tabBarRoot.hoveredGroupColor = clusterBox.clusterColor;
                                        } else if (tabBarRoot.hoveredGroupId === clusterBox.clusterGroupId) {
                                            tabBarRoot.hoveredGroupId = "";
                                        }
                                    }
                                }

                                Behavior on color { ColorAnimation { duration: 110 } }
                                Behavior on border.color { ColorAnimation { duration: 110 } }

                                RowLayout {
                                    id: groupChipRow
                                    z: 1
                                    anchors.centerIn: parent
                                    spacing: 5

                                    Rectangle {
                                        width: 7
                                        height: 7
                                        radius: 3.5
                                        color: clusterBox.clusterColor
                                    }

                                    Text {
                                        text: clusterBox.clusterGroupName
                                        color: tabBarRoot.theme.textPrimary
                                        font.pixelSize: 11
                                        font.bold: true
                                    }

                                    // Collapsed: number of tabs. Members missing: "open/total" (e.g. 2/4)
                                    Rectangle {
                                        visible: (clusterBox.isCollapsed && clusterBox.clusterTabs.length > 0)
                                            || clusterBox.missingMembers.length > 0
                                        height: 15
                                        implicitWidth: collapsedCountText.implicitWidth + 8
                                        radius: 7.5
                                        color: Qt.alpha(clusterBox.clusterColor, 0.28)
                                        Text {
                                            id: collapsedCountText
                                            anchors.centerIn: parent
                                            text: clusterBox.missingMembers.length > 0
                                                ? clusterBox.openMemberCount + "/" + clusterBox.memberCount
                                                : String(clusterBox.clusterTabs.length)
                                            color: tabBarRoot.theme.textPrimary
                                            font.pixelSize: 9
                                            font.bold: true
                                        }
                                    }

                                    FluxIcon {
                                        visible: clusterBox.isCollapsed || chipHover.hovered
                                        theme: tabBarRoot.theme
                                        name: clusterBox.isCollapsed ? "chevron-right" : "chevron-down"
                                        size: 12
                                        color: Qt.alpha(clusterBox.clusterColor, 0.95)
                                    }

                                    // Open the members of the group that are not open: one directly, several from a menu
                                    MouseArea {
                                        id: addMembersMa
                                        objectName: "groupAddButton_" + clusterBox.clusterGroupId
                                        visible: clusterBox.missingMembers.length > 0 && chipHover.hovered
                                        Layout.preferredWidth: 16
                                        Layout.preferredHeight: 16
                                        Layout.alignment: Qt.AlignVCenter
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor

                                        Rectangle {
                                            anchors.fill: parent
                                            radius: 4
                                            color: addMembersMa.containsMouse ? Qt.alpha(clusterBox.clusterColor, 0.30) : "transparent"
                                        }
                                        FluxIcon {
                                            anchors.centerIn: parent
                                            theme: tabBarRoot.theme
                                            name: "add"
                                            size: 12
                                            color: addMembersMa.containsMouse ? tabBarRoot.theme.textPrimary : Qt.alpha(clusterBox.clusterColor, 0.95)
                                        }

                                        ToolTip.visible: containsMouse
                                        ToolTip.text: clusterBox.missingMembers.length === 1
                                            ? qsTr("Open %1, the only repository of group \"%2\" not open yet").arg(clusterBox.missingMembers[0].name).arg(clusterBox.clusterGroupName)
                                            : qsTr("Open the repositories of group \"%1\" that are not open (%2)").arg(clusterBox.clusterGroupName).arg(clusterBox.missingMembers.length)
                                        onClicked: tabBarRoot.openMissingMembers(clusterBox.clusterGroupId, clusterBox.missingMembers, addMembersMa)
                                        onContainsMouseChanged: {
                                            tabBarRoot.missingMembersAnchorHovered = containsMouse;
                                            if (containsMouse) {
                                                menuOpenTimer.restart();
                                            } else {
                                                menuOpenTimer.stop();
                                            }
                                        }
                                        // Hidden because the chip lost the hover: not hovered anymore. Shown again with the
                                        // mouse already on it (no new enter event, e.g. after the bar was hidden): open
                                        // the menu as if the mouse had just arrived
                                        onVisibleChanged: {
                                            if (!visible) {
                                                tabBarRoot.missingMembersAnchorHovered = false;
                                            } else if (containsMouse) {
                                                tabBarRoot.missingMembersAnchorHovered = true;
                                                menuOpenTimer.restart();
                                            }
                                        }

                                        // Several missing members: resting on the "+" opens the menu
                                        Timer {
                                            id: menuOpenTimer
                                            interval: 150
                                            onTriggered: tabBarRoot.showMissingMembersMenu(clusterBox.clusterGroupId,
                                                                                           clusterBox.missingMembers, addMembersMa)
                                        }
                                    }

                                    // Close every tab of the group
                                    MouseArea {
                                        id: closeGroupMa
                                        objectName: "groupCloseButton_" + clusterBox.clusterGroupId
                                        visible: chipHover.hovered
                                        Layout.preferredWidth: 16
                                        Layout.preferredHeight: 16
                                        Layout.alignment: Qt.AlignVCenter
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor

                                        Rectangle {
                                            anchors.fill: parent
                                            radius: 4
                                            color: closeGroupMa.containsMouse ? tabBarRoot.theme.dangerBg : "transparent"
                                        }
                                        FluxIcon {
                                            anchors.centerIn: parent
                                            theme: tabBarRoot.theme
                                            name: "close"
                                            size: 11
                                            color: closeGroupMa.containsMouse ? tabBarRoot.theme.dangerText : Qt.alpha(clusterBox.clusterColor, 0.95)
                                        }

                                        ToolTip.visible: containsMouse
                                        ToolTip.text: qsTr("Close all tabs of group \"%1\" (%2 on the active group)").arg(clusterBox.clusterGroupName).arg(FluxShortcuts.labels["tabs.closeGroup"])
                                        // Closing destroys this delegate: nothing may run after the call
                                        onClicked: {
                                            if (tabBarRoot.sessionVm) {
                                                tabBarRoot.sessionVm.closeTabsInGroup(clusterBox.clusterGroupId);
                                            }
                                        }
                                    }
                                }

                                MouseArea {
                                    id: groupChipMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: tabBarRoot.toggleGroupCollapsed(clusterBox.clusterGroupId)
                                    ToolTip.visible: containsMouse
                                    ToolTip.text: clusterBox.isCollapsed
                                        ? (qsTr("Expand group \"%1\" (%2 tabs)").arg(clusterBox.clusterGroupName).arg(clusterBox.clusterTabs.length))
                                        : (qsTr("Collapse group \"%1\" • Hover to highlight all tabs in the group").arg(clusterBox.clusterGroupName))
                                }
                            }

                            Repeater {
                                model: clusterBox.clusterTabs

                                delegate: Rectangle {
                                    id: tabRect
                                    required property var modelData
                                    readonly property var tabData: modelData
                                    readonly property int realTabIndex: (tabData && tabData.tabIndex !== undefined) ? tabData.tabIndex : 0
                                    readonly property bool isActiveTab: Boolean(tabBarRoot.sessionVm && tabBarRoot.sessionVm.activeTabIndex === realTabIndex)
                                    readonly property var tabGroups: (tabData && tabData.groups) ? tabData.groups : []
                                    readonly property var tabGroupIds: (tabData && tabData.groupIds) ? tabData.groupIds : []
                                    readonly property color tabAccentColor: (tabData && tabData.primaryGroupColor && tabData.primaryGroupColor.length > 0)
                                        ? tabData.primaryGroupColor
                                        : tabBarRoot.theme.borderFocus
                                    readonly property bool isMemberOfHoveredGroup: tabBarRoot.hoveredGroupId.length > 0
                                        && tabGroupIds.indexOf(tabBarRoot.hoveredGroupId) !== -1
                                    readonly property bool isDimmedByGroupHover: tabBarRoot.hoveredGroupId.length > 0
                                        && !isMemberOfHoveredGroup

                                    visible: !clusterBox.isCollapsed || isActiveTab
                                    Layout.preferredHeight: 30
                                    Layout.alignment: Qt.AlignVCenter
                                    implicitWidth: tabRow.implicitWidth + 20
                                    radius: tabBarRoot.theme.radiusSm
                                    opacity: isDimmedByGroupHover ? 0.38 : 1.0
                                    color: isMemberOfHoveredGroup
                                        ? Qt.alpha(tabBarRoot.hoveredGroupColor, isActiveTab ? 0.24 : 0.16)
                                        : (isActiveTab
                                            ? tabBarRoot.theme.surfaceGlass
                                            : (tabMouseArea.containsMouse ? tabBarRoot.theme.surfaceElevated : "transparent"))
                                    border.color: isMemberOfHoveredGroup
                                        ? tabBarRoot.hoveredGroupColor
                                        : (isActiveTab
                                            ? Qt.alpha(tabAccentColor, 0.72)
                                            : (tabMouseArea.containsMouse ? tabBarRoot.theme.borderHighlight : "transparent"))
                                    border.width: 1

                                    Behavior on opacity { NumberAnimation { duration: 120 } }
                                    Behavior on color { ColorAnimation { duration: 120 } }
                                    Behavior on border.color { ColorAnimation { duration: 120 } }

                                    Rectangle {
                                        visible: tabRect.isActiveTab
                                        anchors.bottom: parent.bottom
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        width: Math.max(16, parent.width - 18)
                                        height: 2
                                        radius: 1
                                        color: tabRect.tabAccentColor
                                    }

                                    MouseArea {
                                        id: tabMouseArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        ToolTip.visible: containsMouse && !closeTabBtn.containsMouse
                                        ToolTip.delay: 350
                                        ToolTip.text: tabBarRoot.buildTabTooltipText(tabRect.tabData)
                                        onClicked: {
                                            if (tabBarRoot.sessionVm) {
                                                tabBarRoot.sessionVm.activeTabIndex = tabRect.realTabIndex;
                                            }
                                        }
                                    }

                                    RowLayout {
                                        id: tabRow
                                        anchors.centerIn: parent
                                        spacing: 6

                                        Rectangle {
                                            visible: tabRect.tabGroups.length === 0
                                            width: 7
                                            height: 7
                                            radius: 3.5
                                            color: tabRect.isActiveTab ? tabBarRoot.theme.borderFocus : tabBarRoot.theme.textPlaceholder
                                        }

                                        Row {
                                            visible: tabRect.tabGroups.length > 0
                                            spacing: -3
                                            Layout.alignment: Qt.AlignVCenter

                                            Repeater {
                                                model: tabRect.tabGroups.slice(0, 3)
                                                delegate: Rectangle {
                                                    required property var modelData
                                                    required property int index
                                                    width: 9
                                                    height: 9
                                                    radius: 4.5
                                                    z: 10 - index
                                                    color: (modelData && modelData.color) ? modelData.color : tabBarRoot.theme.borderFocus
                                                    border.color: tabRect.isActiveTab ? tabBarRoot.theme.surfaceGlass : tabBarRoot.theme.inputBg
                                                    border.width: 1.5
                                                }
                                            }
                                        }

                                        Text {
                                            visible: tabRect.tabGroups.length > 3
                                            text: "+" + (tabRect.tabGroups.length - 3)
                                            color: tabBarRoot.theme.textSecondary
                                            font.pixelSize: 9
                                            font.bold: true
                                        }

                                        Text {
                                            text: tabRect.tabData ? (tabRect.tabData.name || "") : ""
                                            color: (tabRect.isActiveTab || tabRect.isMemberOfHoveredGroup) ? tabBarRoot.theme.textPrimary : tabBarRoot.theme.textSecondary
                                            font.bold: tabRect.isActiveTab
                                            font.pixelSize: 11
                                        }

                                        Rectangle {
                                            visible: Boolean(tabRect.tabData && tabRect.tabData.isDirty)
                                            width: 6
                                            height: 6
                                            radius: 3
                                            color: tabBarRoot.theme.warning
                                        }

                                        MouseArea {
                                            id: closeTabBtn
                                            z: 2
                                            width: 18
                                            height: 18
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor

                                            Rectangle {
                                                anchors.fill: parent
                                                radius: 5
                                                color: closeTabBtn.containsMouse ? tabBarRoot.theme.dangerBg : "transparent"
                                                Behavior on color { ColorAnimation { duration: 100 } }
                                            }

                                            FluxIcon {
                                                anchors.centerIn: parent
                                                theme: tabBarRoot.theme
                                                name: "close"
                                                size: 12
                                                color: closeTabBtn.containsMouse ? tabBarRoot.theme.dangerText : tabBarRoot.theme.textMuted
                                            }

                                            ToolTip.visible: containsMouse
                                            ToolTip.delay: 350
                                            ToolTip.text: qsTr("Close tab (%1)").arg(FluxShortcuts.labels["tabs.closeActive"])
                                            // Closing destroys this delegate: nothing may run after closeTab. Returning to the
                                            // Home when the last tab closes is handled by main.qml.
                                            onClicked: {
                                                if (tabBarRoot.sessionVm) {
                                                    tabBarRoot.sessionVm.closeTab(tabRect.realTabIndex);
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Add Tab Button
                FluxActionButton {
                    Layout.preferredHeight: 28
                    Layout.preferredWidth: 28
                    Layout.alignment: Qt.AlignVCenter
                    leftPadding: 0
                    rightPadding: 0
                    iconName: "add"
                    iconSize: 16
                    baseColor: tabBarRoot.theme.surface
                    hoverColor: tabBarRoot.theme.cardHover
                    baseBorderColor: tabBarRoot.theme.border
                    hoverBorderColor: tabBarRoot.theme.borderHighlight
                    textColor: tabBarRoot.theme.textSecondary
                    hoverTextColor: tabBarRoot.theme.textPrimary
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Open another repository in a new tab")
                    onClicked: tabBarRoot.quickOpenRequested()
                }
            }
        }

        FluxActionButton {
            id: layoutButton
            objectName: "sessionLayoutButton"
            Layout.preferredHeight: 30
            iconName: "grid"
            iconSize: 15
            text: qsTr("Layout")
            fontPixelSize: 11
            horizontalPadding: 9
            baseColor: tabBarRoot.theme.surface
            baseBorderColor: tabBarRoot.theme.border
            hoverBorderColor: tabBarRoot.theme.borderHighlight
            textColor: tabBarRoot.theme.textSecondary
            tooltipText: qsTr("Panel layout")
            Accessible.name: tooltipText
            onClicked: tabBarRoot.layoutSettingsRequested()
        }

        // A layout that could not be saved stays visible here once the layout dialog is closed.
        FluxIconButton {
            objectName: "sessionLayoutSaveError"
            readonly property var coordinator: tabBarRoot.sessionVm ? tabBarRoot.sessionVm.layoutCoordinator : null
            visible: Boolean(coordinator && coordinator.saveError)
            Layout.preferredWidth: 30
            Layout.preferredHeight: 30
            Layout.alignment: Qt.AlignVCenter
            theme: tabBarRoot.theme
            iconName: "warning"
            iconSize: 15
            iconColor: tabBarRoot.theme.warning
            cornerRadius: tabBarRoot.theme.radiusSm
            tooltipText: coordinator && coordinator.saveError
                ? qsTr("%1 Click to try again.").arg(coordinator.saveError) : ""
            Accessible.name: tooltipText
            onClicked: coordinator.retrySave()
        }

        // Settings
        FluxIconButton {
            objectName: "sessionSettingsButton"
            Layout.preferredWidth: 30
            Layout.preferredHeight: 30
            Layout.alignment: Qt.AlignVCenter
            theme: tabBarRoot.theme
            iconName: "settings"
            iconSize: 16
            cornerRadius: tabBarRoot.theme.radiusSm
            baseColor: tabBarRoot.theme.surface
            hoverColor: tabBarRoot.theme.cardHover
            borderColor: tabBarRoot.theme.border
            hoverBorderColor: tabBarRoot.theme.borderHighlight
            tooltipText: qsTr("Settings")
            onClicked: tabBarRoot.settingsRequested()
        }
    }

    // Missing members of a group (the "+" of the group chip). Lives here, not in the chip: opening repositories
    // rebuilds the chips.
    FluxMenu {
        id: missingMembersMenu
        objectName: "missingMembersMenu"
        property string groupId: ""
        property var members: []

        onPointerInsideChanged: if (!pointerInside) menuCloseTimer.restart()

        FluxMenuItem {
            objectName: "openAllMissingMembersItem"
            text: qsTr("Open all missing (%1)").arg(missingMembersMenu.members.length)
            iconName: "add"
            onTriggered: if (tabBarRoot.sessionVm) tabBarRoot.sessionVm.openMissingGroupMembers(missingMembersMenu.groupId)
        }
        FluxMenuSeparator {}
        Instantiator {
            model: missingMembersMenu.members
            delegate: FluxMenuItem {
                required property var modelData
                objectName: "missingMember_" + modelData.name
                text: modelData.name
                iconName: "repository"
                onTriggered: if (tabBarRoot.sessionVm) tabBarRoot.sessionVm.openGroupMember(modelData.repoId)
            }
            onObjectAdded: (index, object) => missingMembersMenu.insertItem(index + 2, object)
            onObjectRemoved: (index, object) => missingMembersMenu.removeItem(object)
        }
    }
}
