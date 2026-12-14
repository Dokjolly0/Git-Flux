import QtQuick
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

Rectangle {
    id: promptBar
    objectName: "promptBar"

    required property FluxTheme theme
    property var terminalVm: null
    property color effectiveActiveAccent: theme.defaultTabAccent
    property string activeTabColor: ""
    property bool suppressCompletionOnTextChange: false
    property int completionSelectedIndex: 0
    property bool completionUserNavigated: false
    property bool completionSelectedIsExecuteAction: false

    signal tabShortcutRequested(var keyEvent)

    // Text size of the command and of what sits on its first line (terminal settings)
    readonly property int fontSize: promptBar.terminalVm ? promptBar.terminalVm.fontSize : 12

    readonly property bool isStdinMode: Boolean(promptBar.terminalVm && promptBar.terminalVm.isRunning)
    readonly property bool isPasswordMode: Boolean(promptBar.terminalVm && promptBar.terminalVm.isRunning && promptBar.terminalVm.isPasswordPrompt)
    readonly property alias cmdInput: cmdInput
    readonly property alias inputHost: inputHost

    // Height of the bar with one line of input; the bar grows with the command up to maxVisibleLines,
    // then the input scrolls.
    readonly property int singleLineHeight: 40
    readonly property int maxVisibleLines: 8
    readonly property real inputLineHeight: Math.ceil(inputFontMetrics.lineSpacing)
    readonly property real inputVerticalPadding: Math.max(4, (singleLineHeight - inputLineHeight) / 2)
    readonly property real visibleInputHeight: Math.min(Math.max(cmdInput.contentHeight, inputLineHeight),
                                                        maxVisibleLines * inputLineHeight)
    implicitHeight: Math.max(singleLineHeight, Math.ceil(visibleInputHeight + 2 * inputVerticalPadding))

    // x of the text the active completion replaces, in cmdInput coordinates (anchors the completion popup)
    readonly property real replaceStartX: {
        if (!promptBar.terminalVm) return 0;
        const start = Math.min(cmdInput.length, promptBar.terminalVm.completionReplaceStart);
        return cmdInput.text.length >= 0 ? cmdInput.positionToRectangle(start).x : 0;
    }

    // The first or last visual row: Up/Down leave the command there to browse the history instead
    function cursorOnFirstRow() {
        return cmdInput.cursorRectangle.y <= cmdInput.positionToRectangle(0).y + 1;
    }
    function cursorOnLastRow() {
        return cmdInput.cursorRectangle.y >= cmdInput.positionToRectangle(cmdInput.length).y - 1;
    }

    function insertNewline() {
        if (cmdInput.selectedText.length > 0) {
            cmdInput.remove(cmdInput.selectionStart, cmdInput.selectionEnd);
        }
        const at = cmdInput.cursorPosition;
        cmdInput.insert(at, "\n");
        cmdInput.cursorPosition = at + 1;
    }

    FontMetrics {
        id: inputFontMetrics
        font: cmdInput.font
    }

    onIsPasswordModeChanged: {
        if (!isPasswordMode && cmdInput.text.length > 0) {
            promptBar.setSuppressCompletionRequested(true);
            cmdInput.text = "";
            promptBar.setSuppressCompletionRequested(false);
        }
    }

    signal resetCompletionSelectionRequested()
    signal moveCompletionSelectionRequested(int delta)
    signal applyCompletionRequested(int index)
    signal acceptGhostRequested()
    signal navigateHistoryRequested(int direction)
    signal historySearchRequested(string query)
    signal setAutoScrollRequested(bool enabled)
    signal setSuppressCompletionRequested(bool suppressed)

    color: isStdinMode ? promptBar.theme.warningBg : promptBar.theme.footerBg
    Behavior on color { ColorAnimation { duration: 120 } }

    Rectangle {
        id: promptTopBorder
        objectName: "promptTopBorder"
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: promptBar.isStdinMode ? 2 : 1
        color: promptBar.isStdinMode
            ? promptBar.theme.warning
            : (cmdInput.activeFocus
                ? (promptBar.activeTabColor.length > 0 ? Qt.alpha(promptBar.effectiveActiveAccent, 0.55) : promptBar.theme.borderHighlight)
                : (promptBar.activeTabColor.length > 0 ? Qt.alpha(promptBar.effectiveActiveAccent, 0.25) : promptBar.theme.borderSubtle))
        Behavior on color { ColorAnimation { duration: 120 } }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        spacing: 7

        // Everything left of the input stays on the first line of a multi-line command

        // Repo Name
        Text {
            id: promptRepoText
            objectName: "promptRepoText"
            Layout.alignment: Qt.AlignTop
            Layout.preferredHeight: promptBar.singleLineHeight
            verticalAlignment: Text.AlignVCenter
            text: (promptBar.terminalVm && promptBar.terminalVm.activeRepoName.length > 0)
                ? promptBar.terminalVm.activeRepoName
                : "repo"
            color: promptBar.effectiveActiveAccent
            font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
            font.pixelSize: promptBar.fontSize
            font.bold: true
        }

        // Branch Chip
        Rectangle {
            id: promptBranchChip
            objectName: "promptBranchChip"
            visible: Boolean(promptBar.terminalVm && promptBar.terminalVm.activeBranch.length > 0)
            Layout.alignment: Qt.AlignTop
            Layout.topMargin: (promptBar.singleLineHeight - 20) / 2
            Layout.preferredHeight: 20
            implicitWidth: branchChipText.implicitWidth + 12
            radius: 5
            color: Qt.alpha(promptBar.effectiveActiveAccent, 0.14)
            border.color: Qt.alpha(promptBar.effectiveActiveAccent, 0.72)
            border.width: 1

            Text {
                id: branchChipText
                objectName: "promptBranchChipText"
                anchors.centerIn: parent
                text: promptBar.terminalVm ? promptBar.terminalVm.activeBranch : ""
                color: promptBar.effectiveActiveAccent
                font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                font.pixelSize: 10
                font.bold: true
            }
        }

        // Relative subdirectory (if user cd'd into a subfolder)
        Text {
            visible: Boolean(promptBar.terminalVm && promptBar.terminalVm.activeRelativeDir !== "/")
            Layout.alignment: Qt.AlignTop
            Layout.preferredHeight: promptBar.singleLineHeight
            verticalAlignment: Text.AlignVCenter
            text: promptBar.terminalVm ? promptBar.terminalVm.activeRelativeDir : ""
            color: promptBar.theme.textSecondary
            font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
            font.pixelSize: 11
        }

        // Prompt Arrow (changes to high-visibility stdin pill while a process is running)
        FluxIcon {
            visible: !promptBar.isStdinMode
            Layout.alignment: Qt.AlignTop
            Layout.topMargin: (promptBar.singleLineHeight - 15) / 2
            name: "prompt"
            size: 15
            color: promptBar.effectiveActiveAccent
        }

        Rectangle {
            visible: promptBar.isStdinMode
            Layout.alignment: Qt.AlignTop
            Layout.topMargin: (promptBar.singleLineHeight - 20) / 2
            Layout.preferredHeight: 20
            implicitWidth: stdinPillText.implicitWidth + 12
            radius: 5
            color: promptBar.theme.warningBg
            border.color: promptBar.theme.warning
            border.width: 1

            Text {
                id: stdinPillText
                objectName: "stdinPillText"
                anchors.centerIn: parent
                text: promptBar.isPasswordMode ? qsTr("password ›") : "stdin ›"
                color: promptBar.theme.warningText
                font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                font.pixelSize: 10
                font.bold: true
            }
        }

        // Input: a multi-line plain-text editor (pasted or Shift+Enter line breaks stay visible), with inline ghost text
        Item {
            id: inputHost
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            // Placeholder when empty
            Text {
                y: promptBar.inputVerticalPadding
                height: promptBar.inputLineHeight
                verticalAlignment: Text.AlignVCenter
                visible: cmdInput.text.length === 0
                text: promptBar.isPasswordMode
                    ? qsTr("Password required: type password and press Enter (%1 to interrupt)...").arg(FluxShortcuts.labels["terminal.interrupt"])
                    : (promptBar.isStdinMode
                        ? qsTr("stdin mode: type input for the active process (%1 to interrupt)...").arg(FluxShortcuts.labels["terminal.interrupt"])
                        : qsTr("Type a Git command (e.g. git c...) or shell — Tab completes, %1 suggests").arg(FluxShortcuts.labels["terminal.suggest"]))
                color: promptBar.isStdinMode ? promptBar.theme.warningText : promptBar.theme.textPlaceholder
                font.family: cmdInput.font.family
                font.pixelSize: promptBar.fontSize
                elide: Text.ElideRight
                width: parent.width
            }

            Flickable {
                id: inputFlick
                objectName: "cmdInputFlick"
                anchors.fill: parent
                anchors.topMargin: promptBar.inputVerticalPadding
                anchors.bottomMargin: promptBar.inputVerticalPadding
                contentWidth: width
                contentHeight: cmdInput.contentHeight
                boundsBehavior: Flickable.StopAtBounds
                interactive: contentHeight > height
                clip: true

                // Keeps the caret in view while typing or moving through a long command
                function ensureVisible(r) {
                    if (r.y < contentY) {
                        contentY = r.y;
                    } else if (r.y + r.height > contentY + height) {
                        contentY = r.y + r.height - height;
                    }
                }

                // Inline translucent ghost-text suggestion (only its first line: a multi-line
                // suggestion is accepted whole)
                Text {
                    objectName: "cmdGhostText"
                    x: cmdInput.cursorRectangle.x
                    y: cmdInput.cursorRectangle.y
                    width: Math.max(0, inputFlick.width - x)
                    visible: Boolean(
                        promptBar.terminalVm &&
                        !promptBar.terminalVm.isRunning &&
                        promptBar.terminalVm.ghostText.length > 0 &&
                        cmdInput.cursorPosition === cmdInput.text.length
                    )
                    text: {
                        const ghost = promptBar.terminalVm ? promptBar.terminalVm.ghostText : "";
                        const lineEnd = ghost.indexOf("\n");
                        return lineEnd < 0 ? ghost : ghost.slice(0, lineEnd) + " …";
                    }
                    color: promptBar.theme.textPlaceholder
                    font: cmdInput.font
                    elide: Text.ElideRight
                }

                // Password mode: the real text is drawn transparent and this shows one bullet per character
                Text {
                    id: passwordMask
                    visible: promptBar.isPasswordMode
                    text: "\u2022".repeat(cmdInput.length)
                    color: promptBar.theme.textPrimary
                    font: cmdInput.font
                }

                TextMetrics {
                    id: passwordCaretMetrics
                    font: cmdInput.font
                    text: "\u2022".repeat(cmdInput.cursorPosition)
                }

                Rectangle {
                    objectName: "passwordCaret"
                    visible: promptBar.isPasswordMode && cmdInput.activeFocus && caretBlink.on
                    x: passwordCaretMetrics.advanceWidth
                    width: 1
                    height: promptBar.inputLineHeight
                    color: promptBar.theme.textPrimary

                    Timer {
                        id: caretBlink
                        property bool on: true
                        interval: 530
                        repeat: true
                        running: promptBar.isPasswordMode && cmdInput.activeFocus
                        onRunningChanged: on = true
                        onTriggered: on = !on
                    }
                }

                TextEdit {
                    id: cmdInput
                    objectName: "cmdInput"
                    width: inputFlick.width
                    textFormat: TextEdit.PlainText
                    wrapMode: TextEdit.Wrap
                    // Kept for callers of the former single-line field: TextInput.Password while a password is typed
                    readonly property int echoMode: promptBar.isPasswordMode ? TextInput.Password : TextInput.Normal
                    color: promptBar.isPasswordMode ? "transparent" : promptBar.theme.textPrimary
                    selectionColor: promptBar.isPasswordMode ? "transparent" : promptBar.theme.selectionBg
                    selectedTextColor: promptBar.isPasswordMode ? "transparent" : promptBar.theme.selectionText
                    inputMethodHints: promptBar.isPasswordMode
                        ? (Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase)
                        : (Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase)
                    font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                    font.pixelSize: promptBar.fontSize
                    selectByMouse: !promptBar.isPasswordMode

                    onCursorRectangleChanged: inputFlick.ensureVisible(cursorRectangle)

                    // A TextEdit layout update can re-emit textChanged for the same command.
                    // Preserve keyboard selection in the popup and never cache password input.
                    property string lastCommandText: ""
                    onTextChanged: {
                        const command = promptBar.isPasswordMode ? "" : text;
                        if (command === lastCommandText) return;
                        lastCommandText = command;
                        if (promptBar.suppressCompletionOnTextChange || !promptBar.terminalVm) return;
                        if (!promptBar.isPasswordMode) {
                            promptBar.terminalVm.setActiveInputDraft(text, cursorPosition);
                        }
                        if (promptBar.terminalVm.isRunning) {
                            promptBar.terminalVm.dismissCompletions();
                            return;
                        }
                        promptBar.terminalVm.updateCompletions(text, cursorPosition, false);
                        promptBar.resetCompletionSelectionRequested();
                    }

                    onCursorPositionChanged: {
                        if (promptBar.suppressCompletionOnTextChange || !promptBar.terminalVm) return;
                        if (!promptBar.isPasswordMode) {
                            promptBar.terminalVm.setActiveInputDraft(text, cursorPosition);
                        }
                        if (promptBar.terminalVm.hasCompletions && !promptBar.terminalVm.isRunning) {
                            promptBar.terminalVm.updateCompletions(text, cursorPosition, false);
                        }
                    }

                    Keys.onTabPressed: function (event) {
                        event.accepted = true;
                        if (!promptBar.terminalVm || promptBar.terminalVm.isRunning) return;
                        if (promptBar.terminalVm.hasCompletions) {
                            if (promptBar.completionSelectedIsExecuteAction && promptBar.terminalVm.completionCount > 1) {
                                promptBar.moveCompletionSelectionRequested(1);
                            } else {
                                promptBar.applyCompletionRequested(promptBar.completionSelectedIndex);
                            }
                        } else {
                            promptBar.terminalVm.updateCompletions(text, cursorPosition, true);
                            promptBar.resetCompletionSelectionRequested();
                            if (promptBar.terminalVm.completionCount === 1 && !promptBar.completionSelectedIsExecuteAction) {
                                promptBar.applyCompletionRequested(0);
                            }
                        }
                    }

                    Keys.onRightPressed: function (event) {
                        if (promptBar.terminalVm &&
                            !promptBar.terminalVm.isRunning &&
                            promptBar.terminalVm.ghostText.length > 0 &&
                            cursorPosition === text.length &&
                            selectedText.length === 0) {
                            event.accepted = true;
                            promptBar.acceptGhostRequested();
                        } else {
                            event.accepted = false;
                        }
                    }

                    // Inside a multi-line command Up/Down move between its lines; from the first (last) row they
                    // browse the history, and with the completion popup open they move its selection.
                    Keys.onUpPressed: function (event) {
                        const vm = promptBar.terminalVm;
                        const browsesPopup = Boolean(vm && vm.hasCompletions && !vm.isRunning);
                        if (!browsesPopup && !promptBar.cursorOnFirstRow()) {
                            event.accepted = false;
                            return;
                        }
                        event.accepted = true;
                        promptBar.navigateHistoryRequested(-1);
                    }

                    Keys.onDownPressed: function (event) {
                        const vm = promptBar.terminalVm;
                        const browsesPopup = Boolean(vm && vm.hasCompletions && !vm.isRunning);
                        if (!browsesPopup && !promptBar.cursorOnLastRow()) {
                            event.accepted = false;
                            return;
                        }
                        event.accepted = true;
                        promptBar.navigateHistoryRequested(1);
                    }

                    // Enter runs the command. Shift+Enter starts a new line, and so does Enter when the command is
                    // unfinished (trailing line continuation, open quote, trailing && / || / |), as in a shell.
                    // Ctrl+Enter always runs, without accepting a completion.
                    function handleEnterKey(event) {
                        event.accepted = true;
                        if (!promptBar.terminalVm) return;

                        const forceExecute = Boolean(event.modifiers & Qt.ControlModifier);
                        const newlineRequested = Boolean(event.modifiers & Qt.ShiftModifier) && !forceExecute;
                        const running = promptBar.terminalVm.isRunning;
                        if (newlineRequested && !promptBar.isPasswordMode) {
                            promptBar.insertNewline();
                            return;
                        }
                        if (!forceExecute &&
                            !promptBar.terminalVm.isRunning &&
                            promptBar.terminalVm.hasCompletions &&
                            promptBar.terminalVm.shouldEnterAcceptCompletion(
                                promptBar.completionSelectedIndex,
                                promptBar.completionUserNavigated,
                                cmdInput.text,
                                cmdInput.cursorPosition)) {
                            promptBar.applyCompletionRequested(promptBar.completionSelectedIndex);
                            return;
                        }
                        if (!forceExecute && !running && promptBar.terminalVm.needsContinuation(cmdInput.text)) {
                            promptBar.terminalVm.dismissCompletions();
                            promptBar.insertNewline();
                            return;
                        }

                        const line = cmdInput.text;
                        promptBar.setSuppressCompletionRequested(true);
                        cmdInput.text = "";
                        promptBar.setSuppressCompletionRequested(false);
                        promptBar.setAutoScrollRequested(true);
                        promptBar.terminalVm.executeCommand(line);
                    }

                    Keys.onReturnPressed: function (event) { handleEnterKey(event); }
                    Keys.onEnterPressed: function (event) { handleEnterKey(event); }

                    Keys.onEscapePressed: function (event) {
                        if (promptBar.terminalVm && promptBar.terminalVm.hasCompletions) {
                            promptBar.terminalVm.dismissCompletions();
                            event.accepted = true;
                        } else {
                            event.accepted = false;
                        }
                    }

                    // The terminal's own shortcuts win over the window ones while it has focus (e.g. terminal.closeTab
                    // and tabs.closeActive share a key)
                    Keys.onShortcutOverride: function (event) {
                        if (FluxShortcuts.actionFor("terminal", event.key, event.modifiers) !== "") {
                            event.accepted = true;
                        }
                    }

                    Keys.onPressed: function (event) {
                        // A password never leaves the field through the clipboard (without a selection, Ctrl+C still interrupts)
                        if (promptBar.isPasswordMode && selectedText.length > 0 &&
                            (event.matches(StandardKey.Copy) || event.matches(StandardKey.Cut))) {
                            event.accepted = true;
                            return;
                        }
                        promptBar.tabShortcutRequested(event);
                        if (event.accepted) return;
                        if (!promptBar.terminalVm) return;

                        // Force open the autocomplete popup
                        if (FluxShortcuts.matches("terminal.suggest", event.key, event.modifiers)) {
                            event.accepted = true;
                            promptBar.terminalVm.updateCompletions(text, cursorPosition, true);
                            promptBar.resetCompletionSelectionRequested();
                            return;
                        }

                        // Reverse search in the repository's command history
                        if (FluxShortcuts.matches("terminal.historySearch", event.key, event.modifiers)) {
                            event.accepted = true;
                            if (!promptBar.terminalVm.isRunning) {
                                promptBar.historySearchRequested(text);
                            }
                            return;
                        }

                        // Clear terminal output
                        if (FluxShortcuts.matches("terminal.clear", event.key, event.modifiers)) {
                            event.accepted = true;
                            promptBar.terminalVm.clearActiveOutput();
                            return;
                        }

                        // Interrupt the running process or clear the input (when no text is selected: else it copies)
                        if (FluxShortcuts.matches("terminal.interrupt", event.key, event.modifiers) && selectedText.length === 0) {
                            event.accepted = true;
                            if (promptBar.terminalVm.isRunning) {
                                promptBar.terminalVm.interruptRunningCommand();
                            } else {
                                promptBar.setSuppressCompletionRequested(true);
                                cmdInput.text = "";
                                promptBar.setSuppressCompletionRequested(false);
                                promptBar.terminalVm.setActiveInputDraft("", 0);
                                promptBar.terminalVm.dismissCompletions();
                            }
                            return;
                        }
                    }
                }
            }
        }
    }
}
