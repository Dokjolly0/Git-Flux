import QtQuick

Item {
    id: codeEdit

    property var panel: null
    property string selTargetName: ""
    property int rowIndex: -1
    property int hunkIdx: -1
    property bool rowDisabled: false
    property bool wrapEnabled: false

    // Lightweight StyledText markup (<font color="...">, <b>, <i>) for NoWrap mode (zero QTextDocument).
    property string styledText: ""
    // Rich HTML fallback evaluated only when wrapEnabled === true.
    property string richText: ""
    // Plain un-highlighted line text (used only when selecting/copying).
    property string plainText: ""
    property color color: "#E6EDF3"
    property int fontPixelSize: 11

    readonly property var theme: panel ? panel.theme : null
    readonly property color selectionColor: theme ? theme.selectionBg : "#264F78"
    readonly property color selectedTextColor: theme ? theme.selectionText : "#FFFFFF"
    readonly property string fontFamily: panel ? panel.monoFont : "Consolas"

    // Selection range cached for this row (only active when panel.hasSelection matches this row).
    property int _selStart: 0
    property int _selEnd: 0
    property bool _hasRowSel: false
    property bool _isEmptyLineInMultiSel: false
    property real _selStartX: 0
    property real _selWidth: 0

    implicitWidth: wrapEnabled
        ? (wrapEditLoader.item ? wrapEditLoader.item.implicitWidth : 0)
        : styledLabel.implicitWidth
    implicitHeight: wrapEnabled
        ? (wrapEditLoader.item ? wrapEditLoader.item.implicitHeight : Math.max(16, fontPixelSize + 5))
        : Math.max(14, styledLabel.implicitHeight)

    function _expandedPlain() {
        const s = codeEdit.plainText || "";
        return s.indexOf("\t") >= 0 ? s.replace(/\t/g, "    ") : s;
    }

    function _xForColumn(expanded, col) {
        if (col <= 0) return 0;
        const clamped = Math.min(col, expanded.length);
        if (panel && panel.measureMonoWidth) {
            return panel.measureMonoWidth(expanded.slice(0, clamped), codeEdit.fontPixelSize);
        }
        return clamped * 7.5;
    }

    function positionAt(cx, cy) {
        if (wrapEnabled && wrapEditLoader.item) {
            return wrapEditLoader.item.positionAt(cx, cy);
        }
        const expanded = _expandedPlain();
        const len = expanded.length;
        if (len === 0 || cx <= 0) return 0;
        const approxCharW = (panel && panel.monoCharWidthFor)
            ? panel.monoCharWidthFor(codeEdit.fontPixelSize)
            : 7.5;
        let col = Math.max(0, Math.min(len, Math.round(cx / Math.max(1.0, approxCharW))));
        // Refine with exact FontMetrics for any proportional/wide/non-ASCII glyph.
        if (panel && panel.measureMonoWidth) {
            while (col < len && panel.measureMonoWidth(expanded.slice(0, col + 1), codeEdit.fontPixelSize) < cx) {
                ++col;
            }
            while (col > 0 && panel.measureMonoWidth(expanded.slice(0, col), codeEdit.fontPixelSize) > cx + approxCharW * 0.5) {
                --col;
            }
        }
        return col;
    }

    function selectWordAt(col) {
        if (wrapEnabled && wrapEditLoader.item) {
            wrapEditLoader.item.cursorPosition = col;
            wrapEditLoader.item.selectWord();
            return { start: wrapEditLoader.item.selectionStart, end: wrapEditLoader.item.selectionEnd };
        }
        const expanded = _expandedPlain();
        const len = expanded.length;
        if (len === 0) return { start: 0, end: 0 };
        const pos = Math.max(0, Math.min(len - 1, col));
        const isWord = function (ch) { return /[A-Za-z0-9_]/.test(ch); };
        const targetWord = isWord(expanded.charAt(pos));
        let start = pos;
        let end = pos + 1;
        while (start > 0 && isWord(expanded.charAt(start - 1)) === targetWord && (targetWord || expanded.charAt(start - 1) === expanded.charAt(pos))) {
            --start;
        }
        while (end < len && isWord(expanded.charAt(end)) === targetWord && (targetWord || expanded.charAt(end) === expanded.charAt(pos))) {
            ++end;
        }
        return { start: start, end: end };
    }

    function syncSelection() {
        if (wrapEnabled) {
            if (wrapEditLoader.item && panel) {
                panel.syncCodeSelection(wrapEditLoader.item, selTargetName, rowIndex, rowDisabled, hunkIdx);
            }
            _hasRowSel = false;
            _isEmptyLineInMultiSel = false;
            return;
        }
        if (!panel || rowDisabled || !panel.hasSelection) {
            if (_hasRowSel || _isEmptyLineInMultiSel) {
                _hasRowSel = false;
                _isEmptyLineInMultiSel = false;
                _selStart = 0;
                _selEnd = 0;
                _selStartX = 0;
                _selWidth = 0;
            }
            return;
        }
        const matchTarget = (panel.selTarget === selTargetName)
            && (hunkIdx < 0 || panel.selHunkIndex === hunkIdx);
        if (!matchTarget || rowIndex < panel.selStartRow || rowIndex > panel.selEndRow) {
            _hasRowSel = false;
            _isEmptyLineInMultiSel = false;
            return;
        }
        const expanded = _expandedPlain();
        const len = expanded.length;
        if (len === 0) {
            _hasRowSel = false;
            _isEmptyLineInMultiSel = (rowIndex >= panel.selStartRow && rowIndex < panel.selEndRow);
            return;
        }
        const s = (rowIndex === panel.selStartRow) ? Math.min(panel.selStartCol, len) : 0;
        const e = (rowIndex === panel.selEndRow) ? Math.min(panel.selEndCol, len) : len;
        if (e > s) {
            _selStart = s;
            _selEnd = e;
            _selStartX = _xForColumn(expanded, s);
            _selWidth = Math.max(4, _xForColumn(expanded, e) - _selStartX);
            _hasRowSel = true;
            _isEmptyLineInMultiSel = false;
        } else {
            _hasRowSel = false;
            _isEmptyLineInMultiSel = false;
        }
    }

    function clearSelectionForPool() {
        _hasRowSel = false;
        _isEmptyLineInMultiSel = false;
        _selStart = 0;
        _selEnd = 0;
        _selStartX = 0;
        _selWidth = 0;
        if (wrapEditLoader.item && wrapEditLoader.item.selectionStart !== wrapEditLoader.item.selectionEnd) {
            wrapEditLoader.item.deselect();
        }
    }

    Component.onCompleted: syncSelection()
    onRowIndexChanged: syncSelection()
    onStyledTextChanged: if (_hasRowSel || (panel && panel.hasSelection)) syncSelection()
    onPlainTextChanged: if (_hasRowSel || (panel && panel.hasSelection)) syncSelection()
    onWrapEnabledChanged: syncSelection()

    // Lightweight selection highlight behind Text (NoWrap mode)
    Rectangle {
        visible: !codeEdit.wrapEnabled && codeEdit._hasRowSel
        x: codeEdit._selStartX
        y: 0
        width: codeEdit._selWidth
        height: codeEdit.height
        color: codeEdit.selectionColor
        opacity: 0.72
        radius: 2
    }

    // Empty-line selection marker during multi-line selection
    Rectangle {
        visible: !codeEdit.wrapEnabled && codeEdit._isEmptyLineInMultiSel
        x: 0
        y: 0
        width: 6
        height: Math.max(14, codeEdit.height)
        color: codeEdit.selectionColor
        opacity: 0.72
    }

    // Ultra-lightweight StyledText renderer (zero QTextDocument, zero CSS parser!)
    Text {
        id: styledLabel
        visible: !codeEdit.wrapEnabled
        anchors.left: parent.left
        anchors.verticalCenter: parent.verticalCenter
        textFormat: Text.StyledText
        text: codeEdit.wrapEnabled ? "" : codeEdit.styledText
        color: codeEdit.color
        font.family: codeEdit.fontFamily
        font.pixelSize: codeEdit.fontPixelSize
        renderType: Text.NativeRendering
    }

    // Lazy RichText TextEdit created ONLY when word wrap is explicitly toggled on
    Loader {
        id: wrapEditLoader
        active: codeEdit.wrapEnabled
        anchors.fill: parent
        sourceComponent: Component {
            TextEdit {
                id: wrapEdit
                readOnly: true
                selectByMouse: false
                activeFocusOnPress: false
                persistentSelection: true
                textFormat: TextEdit.RichText
                selectionColor: codeEdit.selectionColor
                selectedTextColor: codeEdit.selectedTextColor
                leftPadding: 0
                rightPadding: 0
                topPadding: 0
                bottomPadding: 0
                font.family: codeEdit.fontFamily
                font.pixelSize: codeEdit.fontPixelSize
                color: codeEdit.color
                wrapMode: TextEdit.WrapAtWordBoundaryOrAnywhere
                text: codeEdit.richText
                onTextChanged: codeEdit.syncSelection()
                Component.onCompleted: codeEdit.syncSelection()
            }
        }
    }

    Connections {
        target: codeEdit.panel
        function onSelectionStateChanged() { codeEdit.syncSelection(); }
    }
}
