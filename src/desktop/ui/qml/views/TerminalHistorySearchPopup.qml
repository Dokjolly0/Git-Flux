import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

// Reverse history search (Ctrl+R): type to filter the active repository's saved commands, newest first.
// Enter puts the selected command in the prompt without running it; Escape closes and leaves the prompt as it was.
Rectangle {
    id: popupRoot
    objectName: "terminalHistorySearchPopup"
    readonly property FluxTheme fluxTheme: Theme

    property var terminalVm: null
    property var results: []
    property int selectedIndex: 0
    readonly property bool isOpen: visible

    readonly property int rowHeight: 28
    readonly property int maxVisibleRows: 9
    readonly property int maxResults: 200

    signal commandChosen(string command)
    // restoreFocus is false when the popup closed because focus moved elsewhere (a click outside)
    signal closed(bool restoreFocus)

    visible: false
    width: 580
    height: searchField.height + footer.height + 20
            + Math.min(maxVisibleRows, Math.max(1, results.length)) * rowHeight
    radius: fluxTheme.radiusMd
    color: fluxTheme.surfaceElevated
    border.color: fluxTheme.borderHighlight
    border.width: 1
    z: 310

    function open(initialQuery) {
        searchField.text = initialQuery || "";
        visible = true;
        refresh();
        searchField.forceActiveFocus();
        searchField.cursorPosition = searchField.text.length;
    }

    function close(restoreFocus) {
        if (!visible) return;
        debounce.stop();
        visible = false;
        closed(restoreFocus !== false);
    }

    function refresh() {
        results = terminalVm ? terminalVm.searchHistory(searchField.text, maxResults) : [];
        selectedIndex = 0;
        if (resultList.count > 0) resultList.positionViewAtBeginning();
    }

    function moveSelection(delta) {
        if (results.length === 0) return;
        let next = selectedIndex + delta;
        if (next < 0) next = results.length - 1;
        else if (next >= results.length) next = 0;
        selectedIndex = next;
        resultList.positionViewAtIndex(selectedIndex, ListView.Contain);
    }

    function acceptSelected() {
        if (selectedIndex < 0 || selectedIndex >= results.length) return;
        const command = results[selectedIndex].command;
        debounce.stop();
        visible = false;
        commandChosen(command);
    }

    // One row per command: each line break of a multi-line command shows as a dimmed "\n".
    // Matches are highlighted case-insensitively, like the search itself.
    function highlighted(fullCommand) {
        const escape = function (s) {
            return s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
        };
        // A control character stands for each line break while matching and escaping
        const command = fullCommand.replace(/\r?\n/g, "\u0001");
        const needle = searchField.text.trim();
        const at = needle.length > 0 ? command.toLowerCase().indexOf(needle.toLowerCase()) : -1;
        const html = at < 0
            ? escape(command)
            : escape(command.slice(0, at))
                + "<span style=\"color:" + fluxTheme.accentCyan + ";font-weight:700;\">"
                + escape(command.slice(at, at + needle.length)) + "</span>"
                + escape(command.slice(at + needle.length));
        return html.replace(/\u0001/g, "<span style=\"color:" + fluxTheme.textMuted + ";\"> \\n </span>");
    }

    Timer {
        id: debounce
        interval: 80
        onTriggered: popupRoot.refresh()
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 6

        FluxTextField {
            id: searchField
            objectName: "historySearchField"
            Layout.fillWidth: true
            implicitHeight: 30
            placeholderText: qsTr("Search command history…")
            font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"

            onTextEdited: debounce.restart()
            // Clicking elsewhere (the field loses focus) closes the popup
            onActiveFocusChanged: if (!activeFocus && popupRoot.visible) Qt.callLater(function () {
                if (!searchField.activeFocus) popupRoot.close(false);
            })

            Keys.onUpPressed: function (event) { event.accepted = true; popupRoot.moveSelection(-1); }
            Keys.onDownPressed: function (event) { event.accepted = true; popupRoot.moveSelection(1); }
            Keys.onReturnPressed: function (event) { event.accepted = true; popupRoot.acceptSelected(); }
            Keys.onEnterPressed: function (event) { event.accepted = true; popupRoot.acceptSelected(); }
            Keys.onEscapePressed: function (event) { event.accepted = true; popupRoot.close(); }
            Keys.onShortcutOverride: function (event) {
                if (FluxShortcuts.matches("terminal.historySearch", event.key, event.modifiers)) {
                    event.accepted = true;
                }
            }
            Keys.onPressed: function (event) {
                // Pressing the shortcut again steps to the next (older) match, like bash and zsh
                if (FluxShortcuts.matches("terminal.historySearch", event.key, event.modifiers)) {
                    event.accepted = true;
                    if (debounce.running) {
                        debounce.stop();
                        popupRoot.refresh();
                    }
                    popupRoot.moveSelection(1);
                }
            }
        }

        ListView {
            id: resultList
            objectName: "historySearchList"
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(popupRoot.maxVisibleRows, Math.max(1, popupRoot.results.length)) * popupRoot.rowHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: popupRoot.results
            ScrollBar.vertical: FluxScrollBar {}

            delegate: Rectangle {
                id: rowItem
                required property int index
                required property var modelData
                readonly property bool isSelected: index === popupRoot.selectedIndex

                width: resultList.width
                height: popupRoot.rowHeight
                radius: popupRoot.fluxTheme.radiusSm
                color: isSelected ? popupRoot.fluxTheme.cardHover
                                  : (rowMa.containsMouse ? popupRoot.fluxTheme.card : "transparent")
                border.color: isSelected ? popupRoot.fluxTheme.borderFocus : "transparent"
                border.width: 1

                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    verticalAlignment: Text.AlignVCenter
                    textFormat: Text.StyledText
                    text: popupRoot.highlighted(rowItem.modelData.command)
                    color: rowItem.isSelected ? popupRoot.fluxTheme.textPrimary : popupRoot.fluxTheme.textSecondary
                    font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                    font.pixelSize: 12
                    elide: Text.ElideRight
                }

                MouseArea {
                    id: rowMa
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        popupRoot.selectedIndex = rowItem.index;
                        popupRoot.acceptSelected();
                    }
                }
            }

            Text {
                anchors.centerIn: parent
                visible: popupRoot.results.length === 0
                text: searchField.text.trim().length > 0 ? qsTr("No matching commands") : qsTr("No commands yet")
                color: popupRoot.fluxTheme.textMuted
                font.pixelSize: popupRoot.fluxTheme.fontCaption
            }
        }

        Text {
            id: footer
            Layout.fillWidth: true
            text: qsTr("↑↓ select · Enter insert · Esc close")
            color: popupRoot.fluxTheme.textMuted
            font.pixelSize: popupRoot.fluxTheme.fontCaption
            elide: Text.ElideRight
        }
    }
}
