import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

Rectangle {
    id: panelRoot
    readonly property FluxTheme fluxTheme: Theme
    FluxClipboard { id: clipboardBridge }

    color: fluxTheme.inputBg
    radius: 12
    border.color: fluxTheme.border
    border.width: 1
    clip: false // Allows the floating autocomplete popup to extend above a compact terminal dock

    property var terminalVm: null
    property Item dockHost: null
    property bool autoScroll: true
    property bool suppressCompletionOnTextChange: false
    readonly property bool isPagerOpen: Boolean(terminalVm && terminalVm.pagerActive)
    readonly property var currentOutputModel: terminalVm ? terminalVm.activeOutputModel : null
    readonly property var currentPagerModel: terminalVm ? terminalVm.activePagerModel : null
    property bool _wasPagerOpen: false
    property int _lastSyncedTabId: -1
    property string copiedFeedbackTarget: ""
    property string copiedFeedbackMessage: ""
    readonly property color defaultTabAccent: fluxTheme.defaultTabAccent
    readonly property string activeTabColor: (terminalVm && terminalVm.activeTabColor) ? terminalVm.activeTabColor : ""
    readonly property color effectiveActiveAccent: activeTabColor.length > 0 ? activeTabColor : defaultTabAccent
    readonly property var defaultColorPalette: fluxTheme.accentPalette
    readonly property alias cmdInput: promptBar.cmdInput

    function syncAttachedDocuments() {
        if (currentOutputModel && outputPane && outputPane.textDocument) {
            currentOutputModel.attachTextDocument(outputPane.textDocument);
        }
        if (currentPagerModel && pagerPane && pagerPane.textDocument) {
            currentPagerModel.attachTextDocument(pagerPane.textDocument);
        }
    }

    function syncActiveTabDraft() {
        if (!cmdInput) return;
        const nextId = terminalVm ? terminalVm.activeTabId : -1;
        if (nextId === _lastSyncedTabId) return;
        _lastSyncedTabId = nextId;
        const draft = terminalVm ? terminalVm.activeInputDraft : "";
        const cursor = terminalVm ? terminalVm.activeInputCursorPos : 0;
        suppressCompletionOnTextChange = true;
        cmdInput.text = draft;
        cmdInput.cursorPosition = Math.max(0, Math.min(draft.length, cursor));
        suppressCompletionOnTextChange = false;
    }

    Component.onCompleted: {
        syncAttachedDocuments();
        syncActiveTabDraft();
    }
    onTerminalVmChanged: {
        _lastSyncedTabId = -1;
        syncAttachedDocuments();
        syncActiveTabDraft();
    }
    onCurrentOutputModelChanged: syncAttachedDocuments()
    onCurrentPagerModelChanged: syncAttachedDocuments()

    function focusInput() {
        if (isPagerOpen) {
            pagerPane.textEdit.forceActiveFocus();
        } else {
            cmdInput.forceActiveFocus();
        }
    }

    function navigateCommandHistory(direction) {
        if (!terminalVm || terminalVm.isRunning) return;
        if (terminalVm.hasCompletions) {
            completionPopup.moveSelection(direction);
        } else {
            suppressCompletionOnTextChange = true;
            cmdInput.text = (direction < 0)
                ? terminalVm.historyPrevious(cmdInput.text)
                : terminalVm.historyNext();
            cmdInput.cursorPosition = cmdInput.text.length;
            suppressCompletionOnTextChange = false;
        }
    }

    function requestCloseTab(index) {
        if (!terminalVm) return;
        const tabs = terminalVm.tabs;
        if (!tabs || index < 0 || index >= tabs.length) return;
        const tab = tabs[index];
        if (tab && tab.isRunning) {
            tabDialogs.openCloseRunning(index, tab.title || "Terminal");
            return;
        }
        terminalVm.closeTab(index);
        if (terminalVm.isVisible) {
            focusInput();
        }
    }

    function openRenameTabDialog(index) {
        if (!terminalVm) return;
        const tabs = terminalVm.tabs;
        if (!tabs || index < 0 || index >= tabs.length) return;
        const tab = tabs[index];
        tabDialogs.openRename(index, (tab && tab.title) ? tab.title : qsTr("Terminal"), (tab && tab.accentColor) ? tab.accentColor : "");
    }

    function openTabColorDialog(index) {
        if (!terminalVm) return;
        const tabs = terminalVm.tabs;
        if (!tabs || index < 0 || index >= tabs.length) return;
        const tab = tabs[index];
        tabDialogs.openColorPicker(index, (tab && tab.title) ? tab.title : qsTr("Terminal"), (tab && tab.accentColor) ? tab.accentColor : "");
    }

    function applyShellToTab(index, shellId) {
        if (!terminalVm || !shellId) return;
        if (index >= 0 && index !== terminalVm.activeTabIndex) {
            terminalVm.activeTabIndex = index;
        }
        terminalVm.setActiveTabShell(shellId);
        focusInput();
    }

    function handleTerminalTabShortcut(event) {
        if (!terminalVm) return false;

        if (FluxShortcuts.matches("terminal.newTab", event.key, event.modifiers)) {
            event.accepted = true;
            terminalVm.createTab("");
            focusInput();
            return true;
        }

        // Close the active terminal tab (asks confirmation if a command is running)
        if (FluxShortcuts.matches("terminal.closeTab", event.key, event.modifiers)) {
            event.accepted = true;
            requestCloseTab(terminalVm.activeTabIndex);
            return true;
        }

        return false;
    }

    function scrollOutputToBottom() {
        outputPane.scrollToBottom();
    }

    function scrollPagerToTop() {
        pagerPane.contentY = 0;
    }

    function scrollPagerToBottom() {
        pagerPane.scrollToBottom();
    }

    onIsPagerOpenChanged: {
        if (isPagerOpen && !_wasPagerOpen) {
            syncAttachedDocuments();
            scrollPagerToTop();
            pagerFocusTimer.restart();
        }
        _wasPagerOpen = isPagerOpen;
    }

    function applyAcceptedCompletion(index) {
        if (!terminalVm) return;
        const res = terminalVm.acceptCompletion(index, cmdInput.text, cmdInput.cursorPosition);
        if (res && res.executeNow) {
            const line = res.text;
            suppressCompletionOnTextChange = true;
            cmdInput.text = "";
            suppressCompletionOnTextChange = false;
            autoScroll = true;
            completionPopup.resetSelection();
            terminalVm.executeCommand(line);
            cmdInput.forceActiveFocus();
            return;
        }
        if (res && res.accepted) {
            suppressCompletionOnTextChange = true;
            cmdInput.text = res.text;
            cmdInput.cursorPosition = res.cursorPos;
            suppressCompletionOnTextChange = false;
            terminalVm.setActiveInputDraft(res.text, res.cursorPos);
            completionPopup.resetSelection();
            cmdInput.forceActiveFocus();
        }
    }

    function openHistorySearch(query) {
        if (!terminalVm || terminalVm.isRunning) return;
        terminalVm.dismissCompletions();
        historySearchPopup.open(query);
    }

    function insertHistoryCommand(command) {
        if (!terminalVm) return;
        suppressCompletionOnTextChange = true;
        cmdInput.text = command;
        cmdInput.cursorPosition = command.length;
        suppressCompletionOnTextChange = false;
        terminalVm.setActiveInputDraft(command, command.length);
        cmdInput.forceActiveFocus();
    }

    function applyAcceptedGhost() {
        if (!terminalVm) return;
        const res = terminalVm.acceptGhostText(cmdInput.text, cmdInput.cursorPosition);
        if (res && res.accepted) {
            suppressCompletionOnTextChange = true;
            cmdInput.text = res.text;
            cmdInput.cursorPosition = res.cursorPos;
            suppressCompletionOnTextChange = false;
            terminalVm.setActiveInputDraft(res.text, res.cursorPos);
            completionPopup.resetSelection();
            cmdInput.forceActiveFocus();
        }
    }

    function copyTextToClipboard(text) {
        return clipboardBridge.copy(text);
    }

    function triggerCopiedFeedback(targetId, message) {
        copiedFeedbackTarget = targetId || "toast";
        copiedFeedbackMessage = message || qsTr("Copied to the clipboard");
        copiedFeedbackTimer.restart();
    }

    function copyWithFeedback(text, targetId, message) {
        if (!copyTextToClipboard(text)) return;
        let msg = message;
        if (!msg) {
            if (targetId === "cwd") msg = qsTr("Path copied to the clipboard");
            else if (targetId === "output") msg = qsTr("Output copied to the clipboard");
            else if (targetId === "pager") msg = qsTr("Pager output copied to the clipboard");
            else msg = qsTr("Copied to the clipboard");
        }
        triggerCopiedFeedback(targetId, msg);
    }

    function copySelectionWithFeedback(textEdit, targetId) {
        if (!textEdit || textEdit.selectedText.length === 0) return;
        textEdit.copy();
        triggerCopiedFeedback(targetId || "selection", qsTr("Selection copied to the clipboard"));
    }

    Timer {
        id: copiedFeedbackTimer
        interval: 1500
        onTriggered: {
            panelRoot.copiedFeedbackTarget = "";
            panelRoot.copiedFeedbackMessage = "";
        }
    }

    Connections {
        target: panelRoot.terminalVm

        function onFocusInputRequested() {
            focusTimer.restart();
        }

        function onOutputAppended() {
            if (panelRoot.autoScroll && !panelRoot.isPagerOpen) {
                scrollBottomTimer.restart();
            }
        }

        function onActiveTabChanged() {
            panelRoot.syncAttachedDocuments();
            panelRoot.syncActiveTabDraft();
            panelRoot.autoScroll = true;
            completionPopup.resetSelection();
            if (!panelRoot.isPagerOpen) {
                scrollBottomTimer.restart();
            }
        }
    }

    Timer {
        id: focusTimer
        interval: 20
        onTriggered: panelRoot.focusInput()
    }

    Timer {
        id: pagerFocusTimer
        interval: 20
        onTriggered: {
            if (panelRoot.isPagerOpen) {
                panelRoot.scrollPagerToTop();
                pagerPane.textEdit.forceActiveFocus();
            }
        }
    }

    Timer {
        id: scrollBottomTimer
        interval: 16
        onTriggered: {
            if (panelRoot.autoScroll && !panelRoot.isPagerOpen) {
                panelRoot.scrollOutputToBottom();
            }
        }
    }

    // Rounded inner surface matching the Floating Island aesthetic
    Rectangle {
        objectName: "terminalIslandBody"
        anchors.fill: parent
        anchors.margins: 1
        radius: 11
        color: fluxTheme.canvas
        clip: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            TerminalHeaderBar {
                dockHost: panelRoot.dockHost
                Layout.fillWidth: true
                Layout.preferredHeight: 36
                theme: fluxTheme
                terminalVm: panelRoot.terminalVm
                isPagerOpen: panelRoot.isPagerOpen
                copiedFeedbackTarget: panelRoot.copiedFeedbackTarget
                defaultTabAccent: panelRoot.defaultTabAccent
                onFocusInputRequested: cmdInput.forceActiveFocus()
                onCopyWithFeedbackRequested: function (text, targetId) { panelRoot.copyWithFeedback(text, targetId); }
                onRenameTabRequested: function (idx) { panelRoot.openRenameTabDialog(idx); }
                onCloseTabRequested: function (idx) { panelRoot.requestCloseTab(idx); }
                onOpenTabMenuRequested: function (idx, anchor, mx, my) { tabMenus.openForTab(idx, anchor, mx, my); }
                onOpenShellBadgeMenuRequested: function (badge) { tabMenus.openForShellBadge(badge); }
            }

            // MULTI-LINE SELECTABLE ANSI TERMINAL OUTPUT AREA (with Integrated Pager)
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true

                TerminalTextPane {
                    id: outputPane
                    visible: !panelRoot.isPagerOpen
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 4
                    anchors.topMargin: 4
                    anchors.bottomMargin: 4
                    terminalVm: panelRoot.terminalVm
                    pagerMode: false
                    autoScroll: panelRoot.autoScroll
                    onTabShortcutRequested: (event) => panelRoot.handleTerminalTabShortcut(event)
                    onCopySelectionRequested: function(edit) { panelRoot.copySelectionWithFeedback(edit, "selection"); }
                    onCopyAllRequested: {
                        if (panelRoot.terminalVm) {
                            panelRoot.copyWithFeedback(panelRoot.terminalVm.copyActiveOutput(), "output");
                        }
                    }
                    onClearOrCloseRequested: {
                        if (panelRoot.terminalVm) {
                            panelRoot.terminalVm.clearActiveOutput();
                            cmdInput.forceActiveFocus();
                        }
                    }
                    onEmptyClickFocusPromptRequested: cmdInput.forceActiveFocus()
                    onAutoScrollChangedRequested: function(enabled) { panelRoot.autoScroll = enabled; }
                    onStopAutoScrollTimerRequested: scrollBottomTimer.stop()
                    onHistoryKeyRequested: function(dir) {
                        cmdInput.forceActiveFocus();
                        panelRoot.navigateCommandHistory(dir);
                    }
                    onPasteToPromptRequested: {
                        cmdInput.forceActiveFocus();
                        cmdInput.paste();
                    }
                    onPrintableCharRequested: function(ch) {
                        cmdInput.forceActiveFocus();
                        cmdInput.insert(cmdInput.cursorPosition, ch);
                    }
                }

                // Floating "Jump to bottom" button when user scrolled up
                FluxActionButton {
                    visible: !panelRoot.isPagerOpen && !panelRoot.autoScroll && outputPane.contentHeight > outputPane.height + 10
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.rightMargin: 16
                    anchors.bottomMargin: 10
                    height: 26
                    horizontalPadding: 10
                    cornerRadius: 13
                    baseColor: fluxTheme.infoBg
                    hoverColor: fluxTheme.surfaceGlass
                    baseBorderColor: fluxTheme.borderFocus
                    hoverBorderColor: fluxTheme.borderFocus
                    textColor: fluxTheme.textPrimary
                    fontPixelSize: 10
                    fontBold: true
                    iconName: "to-bottom"
                    text: qsTr("Back to bottom")
                    onClicked: {
                        panelRoot.autoScroll = true;
                        panelRoot.scrollOutputToBottom();
                        cmdInput.forceActiveFocus();
                    }
                }

                // Integrated `less`-style Pager View
                TerminalTextPane {
                    id: pagerPane
                    visible: panelRoot.isPagerOpen
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 4
                    anchors.topMargin: 4
                    anchors.bottomMargin: 4
                    terminalVm: panelRoot.terminalVm
                    pagerMode: true
                    onTabShortcutRequested: (event) => panelRoot.handleTerminalTabShortcut(event)
                    onCopySelectionRequested: function(edit) { panelRoot.copySelectionWithFeedback(edit, "selection"); }
                    onCopyAllRequested: {
                        if (panelRoot.terminalVm) {
                            panelRoot.copyWithFeedback(panelRoot.terminalVm.copyPagerOutput(), "pager");
                        }
                    }
                    onClearOrCloseRequested: {
                        if (panelRoot.terminalVm) {
                            panelRoot.terminalVm.closePager();
                        }
                    }
                }

                // Floating copy confirmation pill
                Rectangle {
                    id: copyToastBadge
                    objectName: "copyToastBadge"
                    visible: panelRoot.copiedFeedbackTarget.length > 0
                    z: 50
                    anchors.top: parent.top
                    anchors.right: parent.right
                    anchors.topMargin: 8
                    anchors.rightMargin: 16
                    height: 24
                    width: copyToastText.implicitWidth + 36
                    radius: 12
                    color: fluxTheme.successBg
                    border.color: fluxTheme.success
                    border.width: 1

                    FluxIcon {
                        anchors.left: parent.left
                        anchors.leftMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        name: "check"
                        size: 12
                        color: fluxTheme.successText
                    }

                    Text {
                        id: copyToastText
                        objectName: "copyToastText"
                        anchors.centerIn: parent
                        anchors.horizontalCenterOffset: 8
                        text: panelRoot.copiedFeedbackMessage.length > 0
                            ? panelRoot.copiedFeedbackMessage
                            : qsTr("Copied to the clipboard")
                        color: fluxTheme.successText
                        font.pixelSize: 10
                        font.bold: true
                    }
                }
            }

            TerminalPagerFooter {
                visible: panelRoot.isPagerOpen
                Layout.fillWidth: true
                Layout.preferredHeight: 38
                theme: fluxTheme
                terminalVm: panelRoot.terminalVm
                topVisibleLine: pagerPane.topVisibleLine
                copiedFeedbackTarget: panelRoot.copiedFeedbackTarget
                onScrollToTopRequested: {
                    panelRoot.scrollPagerToTop();
                    pagerPane.textEdit.forceActiveFocus();
                }
                onScrollToBottomRequested: {
                    panelRoot.scrollPagerToBottom();
                    pagerPane.textEdit.forceActiveFocus();
                }
                onCopyPagerOutputRequested: {
                    if (panelRoot.terminalVm) {
                        panelRoot.copyWithFeedback(panelRoot.terminalVm.copyPagerOutput(), "pager");
                    }
                }
            }

            TerminalPromptBar {
                id: promptBar
                visible: !panelRoot.isPagerOpen
                Layout.fillWidth: true
                Layout.preferredHeight: implicitHeight
                theme: fluxTheme
                terminalVm: panelRoot.terminalVm
                effectiveActiveAccent: panelRoot.effectiveActiveAccent
                activeTabColor: panelRoot.activeTabColor
                suppressCompletionOnTextChange: panelRoot.suppressCompletionOnTextChange
                completionSelectedIndex: completionPopup.selectedIndex
                completionUserNavigated: completionPopup.userNavigated
                completionSelectedIsExecuteAction: completionPopup.selectedIsExecuteAction
                onTabShortcutRequested: (event) => panelRoot.handleTerminalTabShortcut(event)
                onResetCompletionSelectionRequested: completionPopup.resetSelection()
                onMoveCompletionSelectionRequested: function (delta) { completionPopup.moveSelection(delta); }
                onApplyCompletionRequested: function (idx) { panelRoot.applyAcceptedCompletion(idx); }
                onAcceptGhostRequested: panelRoot.applyAcceptedGhost()
                onNavigateHistoryRequested: function (dir) { panelRoot.navigateCommandHistory(dir); }
                onHistorySearchRequested: function (query) { panelRoot.openHistorySearch(query); }
                onSetAutoScrollRequested: function (enabled) { panelRoot.autoScroll = enabled; }
                onSetSuppressCompletionRequested: function (sup) { panelRoot.suppressCompletionOnTextChange = sup; }
            }
        }
    }

    // At the top edge a tall popup can run off the screen. Prefer opening below the
    // prompt in that case, keeping the terminal's local coordinates for both popups.
    function popupY(popupHeight) {
        // Read y explicitly so the binding follows the prompt when the terminal is resized.
        const above = promptBar.parent.mapToItem(panelRoot, 0, promptBar.y).y - popupHeight - 6;
        if (!dockHost || y + above >= 0) return above;
        return Math.min(height + 6, Math.max(0, dockHost.height - y - popupHeight));
    }

    // FLOATING GIT AUTOCOMPLETE POPUP
    TerminalCompletionPopup {
        id: completionPopup
        completionModel: panelRoot.terminalVm ? panelRoot.terminalVm.completionModel : null
        // Never over the pager, which owns the keyboard while open
        visible: totalCount > 0 && !(panelRoot.terminalVm && panelRoot.terminalVm.pagerActive)
        enterWillComplete: Boolean(
            panelRoot.terminalVm &&
            panelRoot.terminalVm.hasCompletions &&
            panelRoot.terminalVm.shouldEnterAcceptCompletion(
                selectedIndex,
                userNavigated,
                cmdInput.text,
                cmdInput.cursorPosition)
        )
        width: Math.min(580, Math.max(320, panelRoot.width - 24))
        x: {
            const desiredX = cmdInput.mapToItem(panelRoot, promptBar.replaceStartX, 0).x - 8;
            const maxX = Math.max(12, panelRoot.width - width - 12);
            return Math.max(12, Math.min(desiredX, maxX));
        }
        y: panelRoot.popupY(height)

        onItemAccepted: function (idx) {
            panelRoot.applyAcceptedCompletion(idx);
        }
    }

    // CTRL+R HISTORY SEARCH
    TerminalHistorySearchPopup {
        id: historySearchPopup
        terminalVm: panelRoot.terminalVm
        width: Math.min(620, Math.max(320, panelRoot.width - 24))
        x: 12
        y: panelRoot.popupY(height)

        onCommandChosen: function (command) { panelRoot.insertHistoryCommand(command); }
        onClosed: function (restoreFocus) {
            if (restoreFocus && panelRoot.terminalVm && panelRoot.terminalVm.isVisible && !panelRoot.isPagerOpen) {
                cmdInput.forceActiveFocus();
            }
        }
    }

    TerminalTabDialogs {
        id: tabDialogs
        terminalVm: panelRoot.terminalVm
        defaultTabAccent: panelRoot.defaultTabAccent
        defaultColorPalette: panelRoot.defaultColorPalette
        onFocusInputRequested: panelRoot.focusInput()
    }

    TerminalTabMenus {
        id: tabMenus
        terminalVm: panelRoot.terminalVm
        onRenameTabRequested: function(idx) { panelRoot.openRenameTabDialog(idx); }
        onColorTabRequested: function(idx) { panelRoot.openTabColorDialog(idx); }
        onNewTabRequested: {
            if (panelRoot.terminalVm) {
                panelRoot.terminalVm.createTab("");
                panelRoot.focusInput();
            }
        }
        onApplyShellRequested: function(idx, shellId) { panelRoot.applyShellToTab(idx, shellId); }
        onCloseTabRequested: function(idx) { panelRoot.requestCloseTab(idx); }
    }
}
