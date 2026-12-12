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

    readonly property bool isStdinMode: Boolean(promptBar.terminalVm && promptBar.terminalVm.isRunning)
    readonly property bool isPasswordMode: Boolean(promptBar.terminalVm && promptBar.terminalVm.isRunning && promptBar.terminalVm.isPasswordPrompt)
    readonly property alias cmdInput: cmdInput
    readonly property alias inputHost: inputHost
    readonly property alias replaceStartMetrics: replaceStartMetrics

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

        // Repo Name
        Text {
            id: promptRepoText
            objectName: "promptRepoText"
            text: (promptBar.terminalVm && promptBar.terminalVm.activeRepoName.length > 0)
                ? promptBar.terminalVm.activeRepoName
                : "repo"
            color: promptBar.effectiveActiveAccent
            font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
            font.pixelSize: 12
            font.bold: true
        }

        // Branch Chip
        Rectangle {
            id: promptBranchChip
            objectName: "promptBranchChip"
            visible: Boolean(promptBar.terminalVm && promptBar.terminalVm.activeBranch.length > 0)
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
            text: promptBar.terminalVm ? promptBar.terminalVm.activeRelativeDir : ""
            color: promptBar.theme.textSecondary
            font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
            font.pixelSize: 11
        }

        // Prompt Arrow (changes to high-visibility stdin pill while a process is running)
        FluxIcon {
            visible: !promptBar.isStdinMode
            name: "prompt"
            size: 15
            color: promptBar.effectiveActiveAccent
        }

        Rectangle {
            visible: promptBar.isStdinMode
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

        // Input Container with Inline Ghost Text
        Item {
            id: inputHost
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            TextMetrics {
                id: typedMetrics
                font: cmdInput.font
                text: cmdInput.text
            }

            TextMetrics {
                id: replaceStartMetrics
                font: cmdInput.font
                text: promptBar.terminalVm
                    ? cmdInput.text.slice(0, Math.min(cmdInput.text.length, promptBar.terminalVm.completionReplaceStart))
                    : ""
            }

            // Placeholder when empty
            Text {
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: parent.left
                visible: cmdInput.text.length === 0
                text: promptBar.isPasswordMode
                    ? qsTr("Password required: type password and press Enter (%1 to interrupt)...").arg(FluxShortcuts.labels["terminal.interrupt"])
                    : (promptBar.isStdinMode
                        ? qsTr("stdin mode: type input for the active process (%1 to interrupt)...").arg(FluxShortcuts.labels["terminal.interrupt"])
                        : qsTr("Type a Git command (e.g. git c...) or shell — Tab completes, %1 suggests").arg(FluxShortcuts.labels["terminal.suggest"]))
                color: promptBar.isStdinMode ? promptBar.theme.warningText : promptBar.theme.textPlaceholder
                font.family: cmdInput.font.family
                font.pixelSize: 12
                elide: Text.ElideRight
                width: parent.width
            }

            // Inline translucent ghost-text suggestion
            Text {
                anchors.verticalCenter: parent.verticalCenter
                x: cmdInput.cursorRectangle.x
                visible: Boolean(
                    promptBar.terminalVm &&
                    !promptBar.terminalVm.isRunning &&
                    promptBar.terminalVm.ghostText.length > 0 &&
                    cmdInput.cursorPosition === cmdInput.text.length
                )
                text: promptBar.terminalVm ? promptBar.terminalVm.ghostText : ""
                color: promptBar.theme.textPlaceholder
                font: cmdInput.font
            }

            TextInput {
                id: cmdInput
                objectName: "cmdInput"
                anchors.fill: parent
                verticalAlignment: TextInput.AlignVCenter
                echoMode: promptBar.isPasswordMode ? TextInput.Password : TextInput.Normal
                color: promptBar.theme.textPrimary
                selectionColor: promptBar.theme.selectionBg
                selectedTextColor: promptBar.theme.selectionText
                font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                font.pixelSize: 12
                selectByMouse: true
                autoScroll: true

                onTextChanged: {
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

                Keys.onUpPressed: function (event) {
                    event.accepted = true;
                    promptBar.navigateHistoryRequested(-1);
                }

                Keys.onDownPressed: function (event) {
                    event.accepted = true;
                    promptBar.navigateHistoryRequested(1);
                }

                function handleEnterKey(event) {
                    event.accepted = true;
                    if (!promptBar.terminalVm) return;

                    const forceExecute = Boolean(event.modifiers & (Qt.ShiftModifier | Qt.ControlModifier));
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
