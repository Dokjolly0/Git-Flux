import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../themes"

Rectangle {
    id: headerBar
    objectName: "terminalHeaderBar"

    required property FluxTheme theme
    property var terminalVm: null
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
                Text {
                    text: ">_"
                    color: headerBar.theme.accentCyan
                    font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                    font.pixelSize: 11
                    font.bold: true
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
            Layout.maximumWidth: 280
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
                    ? "✓ Copiato"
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
                    ? "✓ Percorso copiato negli appunti"
                    : ("Clicca per copiare il percorso: " + (headerBar.terminalVm ? headerBar.terminalVm.activeWorkingDir : ""))
                onClicked: {
                    if (headerBar.terminalVm) {
                        headerBar.copyWithFeedbackRequested(headerBar.terminalVm.activeWorkingDir, "cwd");
                    }
                }
            }
        }

        // Stop running command button
        Button {
            visible: Boolean(headerBar.terminalVm && headerBar.terminalVm.isRunning)
            Layout.preferredHeight: 24
            leftPadding: 8
            rightPadding: 8
            hoverEnabled: true
            background: Rectangle {
                radius: headerBar.theme.radiusXs
                color: parent.hovered ? headerBar.theme.danger : headerBar.theme.dangerBg
                border.color: headerBar.theme.danger
                border.width: 1
            }
            contentItem: Text {
                text: "⏹ Stop"
                color: parent.hovered ? headerBar.theme.selectionText : headerBar.theme.dangerText
                font.pixelSize: 10
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
            ToolTip.visible: hovered
            ToolTip.text: "Interrompi il comando in esecuzione (Ctrl+C)"
            onClicked: {
                if (headerBar.terminalVm) {
                    headerBar.terminalVm.interruptRunningCommand();
                }
            }
        }

        // Reopen last pager output button (when closed)
        Button {
            visible: Boolean(!headerBar.isPagerOpen && headerBar.terminalVm && headerBar.terminalVm.hasLastPagerOutput)
            Layout.preferredHeight: 24
            leftPadding: 8
            rightPadding: 8
            hoverEnabled: true
            background: Rectangle {
                radius: headerBar.theme.radiusXs
                color: parent.hovered ? headerBar.theme.surfaceGlass : headerBar.theme.infoBg
                border.color: headerBar.theme.borderHighlight
                border.width: 1
            }
            contentItem: Text {
                text: "📄 Riapri pager"
                color: headerBar.theme.infoText
                font.pixelSize: 10
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
            ToolTip.visible: hovered
            ToolTip.text: "Riapri l'ultimo output paginato (" + (headerBar.terminalVm ? headerBar.terminalVm.pagerCommand : "") + ")"
            onClicked: {
                if (headerBar.terminalVm) {
                    headerBar.terminalVm.reopenLastPager();
                }
            }
        }

        // Copy Output button
        Button {
            id: copyOutputBtn
            objectName: "copyOutputBtn"
            readonly property bool isCopied: headerBar.copiedFeedbackTarget === "output"
            Layout.preferredWidth: isCopied ? (copyOutputBtnText.implicitWidth + 14) : 24
            Layout.preferredHeight: 24
            leftPadding: isCopied ? 7 : 0
            rightPadding: isCopied ? 7 : 0
            topPadding: 0
            bottomPadding: 0
            hoverEnabled: true
            background: Rectangle {
                radius: headerBar.theme.radiusXs
                color: copyOutputBtn.isCopied
                    ? headerBar.theme.successBg
                    : (copyOutputBtn.hovered ? headerBar.theme.cardHover : "transparent")
                border.color: copyOutputBtn.isCopied ? headerBar.theme.success : "transparent"
                border.width: copyOutputBtn.isCopied ? 1 : 0
            }
            contentItem: Text {
                id: copyOutputBtnText
                text: copyOutputBtn.isCopied ? "✓ Copiato" : "⧉"
                color: copyOutputBtn.isCopied
                    ? headerBar.theme.successText
                    : (copyOutputBtn.hovered ? headerBar.theme.textPrimary : headerBar.theme.textSecondary)
                font.pixelSize: copyOutputBtn.isCopied ? 10 : 12
                font.bold: copyOutputBtn.isCopied
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
            ToolTip.visible: hovered
            ToolTip.text: copyOutputBtn.isCopied ? "✓ Output copiato negli appunti" : "Copia tutto l'output del terminale"
            onClicked: {
                if (headerBar.terminalVm) {
                    headerBar.copyWithFeedbackRequested(headerBar.terminalVm.copyActiveOutput(), "output");
                }
            }
        }

        // Clear Output button
        Button {
            Layout.preferredWidth: 24
            Layout.preferredHeight: 24
            hoverEnabled: true
            background: Rectangle {
                radius: headerBar.theme.radiusXs
                color: parent.hovered ? headerBar.theme.cardHover : "transparent"
            }
            contentItem: Text {
                text: "⌫"
                color: parent.hovered ? headerBar.theme.textPrimary : headerBar.theme.textSecondary
                font.pixelSize: 12
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
            ToolTip.visible: hovered
            ToolTip.text: "Pulisci terminale (Ctrl+L)"
            onClicked: {
                if (headerBar.terminalVm) {
                    headerBar.terminalVm.clearActiveOutput();
                    headerBar.focusInputRequested();
                }
            }
        }

        // Maximize / Restore button
        Button {
            Layout.preferredWidth: 24
            Layout.preferredHeight: 24
            hoverEnabled: true
            background: Rectangle {
                radius: headerBar.theme.radiusXs
                color: parent.hovered ? headerBar.theme.cardHover : "transparent"
            }
            contentItem: Text {
                text: (headerBar.terminalVm && headerBar.terminalVm.isMaximized) ? "⤡" : "⤢"
                color: parent.hovered ? headerBar.theme.borderFocus : headerBar.theme.textSecondary
                font.pixelSize: 12
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
            ToolTip.visible: hovered
            ToolTip.text: (headerBar.terminalVm && headerBar.terminalVm.isMaximized) ? "Ripristina altezza terminale" : "Espandi pannello terminale"
            onClicked: {
                if (headerBar.terminalVm) {
                    headerBar.terminalVm.isMaximized = !headerBar.terminalVm.isMaximized;
                }
            }
        }

        // Close / Hide terminal dock button
        Button {
            Layout.preferredWidth: 24
            Layout.preferredHeight: 24
            hoverEnabled: true
            background: Rectangle {
                radius: headerBar.theme.radiusXs
                color: parent.hovered ? headerBar.theme.dangerBg : "transparent"
            }
            contentItem: Text {
                text: "✕"
                color: parent.hovered ? headerBar.theme.dangerText : headerBar.theme.textSecondary
                font.pixelSize: 11
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
            ToolTip.visible: hovered
            ToolTip.text: "Nascondi terminale (Ctrl+T)"
            onClicked: {
                if (headerBar.terminalVm) {
                    headerBar.terminalVm.isVisible = false;
                }
            }
        }
    }
}
