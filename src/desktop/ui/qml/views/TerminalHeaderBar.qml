import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

Rectangle {
    id: headerBar
    objectName: "terminalHeaderBar"

    required property FluxTheme theme
    property var terminalVm: null
    property Item dockHost: null
    property bool isPagerOpen: false
    property string copiedFeedbackTarget: ""
    property color defaultTabAccent: theme.defaultTabAccent

    signal focusInputRequested()
    signal copyWithFeedbackRequested(string text, string targetId)
    signal renameTabRequested(int tabIdx)
    signal closeTabRequested(int tabIdx)
    signal openTabMenuRequested(int tabIdx, var anchorItem, real mx, real my)
    signal openShellBadgeMenuRequested(var badgeItem)

    color: headerBar.theme.headerBg

    Rectangle {
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: 1
        color: headerBar.theme.borderSubtle
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 8
        spacing: 6

        FluxDockGrip {
            dockHost: headerBar.dockHost
            panelId: "terminal"
            Layout.preferredWidth: 22
            Layout.preferredHeight: 26
        }

        // CLI Badge
        Rectangle {
            Layout.preferredHeight: 22
            implicitWidth: cliBadgeRow.implicitWidth + 12
            radius: 6
            color: headerBar.theme.infoBg
            border.color: Qt.alpha(headerBar.theme.info, 0.35)
            border.width: 1

            RowLayout {
                id: cliBadgeRow
                anchors.centerIn: parent
                spacing: 5
                FluxIcon {
                    theme: headerBar.theme
                    name: "terminal"
                    size: 14
                    color: headerBar.theme.accentCyan
                }
                Text {
                    text: "CLI"
                    color: headerBar.theme.textPrimary
                    font.pixelSize: 10
                    font.bold: true
                }
            }
        }

        // Scrollable Terminal Tabs
        TerminalTabBar {
            Layout.fillWidth: true
            Layout.fillHeight: true
            theme: headerBar.theme
            terminalVm: headerBar.terminalVm
            defaultTabAccent: headerBar.defaultTabAccent
            onFocusInputRequested: headerBar.focusInputRequested()
            onRenameTabRequested: function (idx) { headerBar.renameTabRequested(idx); }
            onCloseTabRequested: function (idx) { headerBar.closeTabRequested(idx); }
            onOpenTabMenuRequested: function (idx, anchor, mx, my) { headerBar.openTabMenuRequested(idx, anchor, mx, my); }
            onOpenShellBadgeMenuRequested: function (badge) { headerBar.openShellBadgeMenuRequested(badge); }
        }

        // Current Working Directory Pill
        Rectangle {
            id: cwdPill
            objectName: "cwdPill"
            readonly property bool isCopied: headerBar.copiedFeedbackTarget === "cwd"
            visible: Boolean(headerBar.terminalVm && headerBar.terminalVm.activeWorkingDir.length > 0)
            Layout.preferredHeight: 22
            Layout.minimumWidth: isCopied ? (cwdLabel.implicitWidth + 14) : 0
            // Leave room for the active terminal tab and its controls in a side dock.
            Layout.maximumWidth: Math.max(0, Math.min(280, headerBar.width - 440))
            implicitWidth: Math.min(280, cwdLabel.implicitWidth + 14)
            radius: headerBar.theme.radiusXs
            color: isCopied ? headerBar.theme.successBg : headerBar.theme.surface
            border.color: isCopied ? headerBar.theme.success : headerBar.theme.borderSubtle
            border.width: 1
            Behavior on color { ColorAnimation { duration: headerBar.theme.animFast } }
            Behavior on border.color { ColorAnimation { duration: headerBar.theme.animFast } }

            Text {
                id: cwdLabel
                objectName: "cwdLabel"
                anchors.fill: parent
                anchors.leftMargin: 7
                anchors.rightMargin: 7
                text: cwdPill.isCopied
                    ? qsTr("Copied")
                    : (headerBar.terminalVm ? headerBar.terminalVm.activeWorkingDir : "")
                color: cwdPill.isCopied ? headerBar.theme.successText : headerBar.theme.textMuted
                font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                font.pixelSize: 10
                font.bold: cwdPill.isCopied
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideMiddle
            }

            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                ToolTip.visible: containsMouse
                ToolTip.text: cwdPill.isCopied
                    ? qsTr("Path copied to the clipboard")
                    : (qsTr("Click to copy the path: %1").arg((headerBar.terminalVm ? headerBar.terminalVm.activeWorkingDir : "")))
                onClicked: {
                    if (headerBar.terminalVm) {
                        headerBar.copyWithFeedbackRequested(headerBar.terminalVm.activeWorkingDir, "cwd");
                    }
                }
            }
        }

        // Stop running command button
        FluxActionButton {
            visible: Boolean(headerBar.terminalVm && headerBar.terminalVm.isRunning)
            variant: "danger"
            Layout.preferredHeight: 24
            horizontalPadding: 8
            cornerRadius: headerBar.theme.radiusXs
            hoverTextColor: headerBar.theme.selectionText
            fontPixelSize: 10
            fontBold: true
            iconName: "stop"
            iconColor: textColor
            text: qsTr("Stop")
            tooltipText: qsTr("Stop the running command (%1)").arg(FluxShortcuts.labels["terminal.interrupt"])
            onClicked: {
                if (headerBar.terminalVm) {
                    headerBar.terminalVm.interruptRunningCommand();
                }
            }
        }

        // Reopen last pager output button (when closed)
        FluxActionButton {
            visible: Boolean(!headerBar.isPagerOpen && headerBar.terminalVm && headerBar.terminalVm.hasLastPagerOutput)
            Layout.preferredHeight: 24
            horizontalPadding: 8
            cornerRadius: headerBar.theme.radiusXs
            baseColor: headerBar.theme.infoBg
            hoverColor: headerBar.theme.surfaceGlass
            baseBorderColor: headerBar.theme.borderHighlight
            textColor: headerBar.theme.infoText
            fontPixelSize: 10
            fontBold: true
            iconName: "file-text"
            text: qsTr("Reopen pager")
            tooltipText: qsTr("Reopen the last paged output (%1)").arg((headerBar.terminalVm ? headerBar.terminalVm.pagerCommand : ""))
            onClicked: {
                if (headerBar.terminalVm) {
                    headerBar.terminalVm.reopenLastPager();
                }
            }
        }

        // Copy Output button
        FluxActionButton {
            id: copyOutputBtn
            objectName: "copyOutputBtn"
            readonly property bool isCopied: headerBar.copiedFeedbackTarget === "output"
            Layout.preferredWidth: isCopied ? implicitWidth : 24
            Layout.preferredHeight: 24
            horizontalPadding: isCopied ? 7 : 0
            cornerRadius: headerBar.theme.radiusXs
            borderWidth: isCopied ? 1 : 0
            baseColor: isCopied ? headerBar.theme.successBg : "transparent"
            hoverColor: isCopied ? headerBar.theme.successBg : headerBar.theme.cardHover
            baseBorderColor: isCopied ? headerBar.theme.success : "transparent"
            textColor: isCopied ? headerBar.theme.successText : headerBar.theme.textSecondary
            hoverTextColor: isCopied ? headerBar.theme.successText : headerBar.theme.textPrimary
            fontPixelSize: isCopied ? 10 : 12
            fontBold: isCopied
            iconName: isCopied ? "check" : "copy"
            iconSize: 14
            iconColor: textColor
            text: isCopied ? qsTr("Copied") : ""
            tooltipText: isCopied ? qsTr("Output copied to the clipboard") : qsTr("Copy all terminal output")
            onClicked: {
                if (headerBar.terminalVm) {
                    headerBar.copyWithFeedbackRequested(headerBar.terminalVm.copyActiveOutput(), "output");
                }
            }
        }

        // Clear Output button
        FluxIconButton {
            Layout.preferredWidth: 24
            Layout.preferredHeight: 24
            iconName: "clear"
            iconSize: 14
            tooltipText: qsTr("Clear terminal (%1)").arg(FluxShortcuts.labels["terminal.clear"])
            onClicked: {
                if (headerBar.terminalVm) {
                    headerBar.terminalVm.clearActiveOutput();
                    headerBar.focusInputRequested();
                }
            }
        }

        // Maximize / Restore button
        FluxIconButton {
            visible: !headerBar.dockHost || !headerBar.dockHost.tabbed
            Layout.preferredWidth: 24
            Layout.preferredHeight: 24
            iconName: (headerBar.terminalVm && headerBar.terminalVm.isMaximized) ? "restore" : "maximize"
            iconSize: 14
            hoverIconColor: headerBar.theme.borderFocus
            tooltipText: (headerBar.terminalVm && headerBar.terminalVm.isMaximized) ? qsTr("Restore terminal height") : qsTr("Expand terminal panel")
            onClicked: {
                if (headerBar.terminalVm) {
                    headerBar.terminalVm.isMaximized = !headerBar.terminalVm.isMaximized;
                }
            }
        }

        // Close / Hide terminal dock button
        FluxIconButton {
            Layout.preferredWidth: 24
            Layout.preferredHeight: 24
            iconName: "close"
            iconSize: 14
            hoverColor: headerBar.theme.dangerBg
            hoverIconColor: headerBar.theme.dangerText
            tooltipText: qsTr("Hide terminal (%1)").arg(FluxShortcuts.labels["terminal.toggle"])
            onClicked: {
                if (headerBar.terminalVm) {
                    headerBar.terminalVm.isVisible = false;
                }
            }
        }
    }
}
