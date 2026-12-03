import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Item {
    id: blockDelegate

    required property FluxTheme theme
    required property FluxClipboard clipboard
    required property var modelData
    required property int index

    property bool showRichDiff: true
    property bool fullWidth: false
    property real zoomScale: 1.0
    property string monoFont: "Consolas"
    property int highlightedBlockIndex: -1

    signal linkActivatedRequested(string url)

    height: blockContainer.implicitHeight

    readonly property string changeStatus: modelData.changeStatus || "unchanged"
    readonly property bool hasChange: showRichDiff && changeStatus !== "unchanged"
    readonly property color changeColor: {
        if (changeStatus === "added") return blockDelegate.theme.success;
        if (changeStatus === "modified") return blockDelegate.theme.warning;
        if (changeStatus === "deleted") return blockDelegate.theme.danger;
        return "transparent";
    }

    Item {
        id: blockContainer
        anchors.horizontalCenter: parent.horizontalCenter
        width: blockDelegate.fullWidth
            ? Math.max(240, blockDelegate.width - 48)
            : Math.max(240, Math.min(880, blockDelegate.width - 48))
        implicitHeight: Math.max(innerBlockItem.implicitHeight, diffMetaRow.visible ? 22 : 0)

        // Flash highlight rectangle for TOC / Next-Change jumps
        Rectangle {
            anchors.fill: parent
            anchors.margins: -4
            radius: 6
            color: blockDelegate.theme.infoBg
            border.color: blockDelegate.theme.accentCyan
            border.width: 1
            visible: blockDelegate.highlightedBlockIndex === blockDelegate.index
            opacity: 0.45
        }

        // Rich Diff left gutter bar
        Rectangle {
            visible: blockDelegate.hasChange
            anchors.left: parent.left
            anchors.leftMargin: -12
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: 4
            radius: 2
            color: blockDelegate.changeColor
        }

        // Rich Diff pill (+N / -M) at top-right of changed block
        Row {
            id: diffMetaRow
            visible: blockDelegate.hasChange && modelData.kind !== "thematicBreak" && modelData.kind !== "deletedSnippet"
            anchors.top: parent.top
            anchors.right: parent.right
            spacing: 4
            z: 5

            Rectangle {
                visible: (modelData.addedLineCount || 0) > 0
                height: 16
                width: addCountText.implicitWidth + 8
                radius: 8
                color: blockDelegate.theme.successBg
                border.color: blockDelegate.theme.success
                border.width: 1
                Text {
                    id: addCountText
                    anchors.centerIn: parent
                    text: "+" + modelData.addedLineCount
                    color: blockDelegate.theme.successText
                    font.pixelSize: 9
                    font.bold: true
                }
            }

            Rectangle {
                visible: (modelData.deletedLineCount || 0) > 0
                height: 16
                width: delCountText.implicitWidth + 8
                radius: 8
                color: blockDelegate.theme.dangerBg
                border.color: blockDelegate.theme.danger
                border.width: 1
                Text {
                    id: delCountText
                    anchors.centerIn: parent
                    text: "-" + modelData.deletedLineCount
                    color: blockDelegate.theme.dangerText
                    font.pixelSize: 9
                    font.bold: true
                }
            }
        }

        ColumnLayout {
            id: innerBlockItem
            width: parent.width
            spacing: 6

            // 1. HEADING
            Loader {
                Layout.fillWidth: true
                Layout.topMargin: modelData.level === 1 ? 8 : (modelData.level === 2 ? 6 : 2)
                active: modelData.kind === "heading"
                visible: active
                sourceComponent: Component {
                    ColumnLayout {
                        spacing: 6

                        Text {
                            Layout.fillWidth: true
                            text: modelData.html || ""
                            textFormat: Text.RichText
                            wrapMode: Text.Wrap
                            color: blockDelegate.theme.textPrimary
                            font.bold: true
                            font.pixelSize: {
                                const lvl = modelData.level || 1;
                                let base = 13;
                                if (lvl === 1) base = 26;
                                else if (lvl === 2) base = 20;
                                else if (lvl === 3) base = 16;
                                else if (lvl === 4) base = 14;
                                return Math.round(base * blockDelegate.zoomScale);
                            }
                            horizontalAlignment: modelData.centered ? Text.AlignHCenter : Text.AlignLeft
                            onLinkActivated: (link) => blockDelegate.linkActivatedRequested(link)
                        }

                        Rectangle {
                            visible: (modelData.level || 1) <= 2
                            Layout.fillWidth: true
                            Layout.preferredHeight: 1
                            color: blockDelegate.theme.border
                        }
                    }
                }
            }

            // 2. PARAGRAPH
            Loader {
                Layout.fillWidth: true
                active: modelData.kind === "paragraph"
                visible: active
                sourceComponent: Component {
                    Text {
                        text: modelData.html || ""
                        textFormat: Text.RichText
                        wrapMode: Text.Wrap
                        color: blockDelegate.theme.textPrimary
                        font.pixelSize: Math.round(14 * blockDelegate.zoomScale)
                        lineHeight: 1.45
                        horizontalAlignment: modelData.centered ? Text.AlignHCenter : Text.AlignLeft
                        onLinkActivated: (link) => blockDelegate.linkActivatedRequested(link)
                    }
                }
            }

            // 3. BADGE ROW
            Loader {
                Layout.fillWidth: true
                active: modelData.kind === "badgeRow"
                visible: active
                sourceComponent: Component {
                    Flow {
                        spacing: 6
                        layoutDirection: Qt.LeftToRight

                        Repeater {
                            model: modelData.badges || []

                            delegate: Rectangle {
                                height: 22
                                width: badgeLabelRow.implicitWidth + 14
                                radius: 4
                                color: modelData.color || blockDelegate.theme.accentBlue
                                border.color: blockDelegate.theme.textPrimary
                                border.width: badgeMouse.containsMouse ? 1 : 0

                                Row {
                                    id: badgeLabelRow
                                    anchors.centerIn: parent
                                    spacing: 4
                                    Text {
                                        text: modelData.label || ""
                                        color: blockDelegate.theme.textPrimary
                                        font.pixelSize: Math.round(11 * blockDelegate.zoomScale)
                                        font.bold: true
                                    }
                                }

                                MouseArea {
                                    id: badgeMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: (modelData.href && modelData.href.length > 0) ? Qt.PointingHandCursor : Qt.ArrowCursor
                                    onClicked: {
                                        if (modelData.href && modelData.href.length > 0) {
                                            blockDelegate.linkActivatedRequested(modelData.href);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // 4. CODE BLOCK & TREE / MERMAID CARD
            Loader {
                Layout.fillWidth: true
                active: modelData.kind === "code"
                visible: active
                sourceComponent: Component {
                    Rectangle {
                        id: codeCard
                        implicitHeight: codeCardCol.implicitHeight
                        color: blockDelegate.theme.surfaceElevated
                        radius: 6
                        border.color: modelData.isDiagram ? blockDelegate.theme.info : blockDelegate.theme.borderHighlight
                        border.width: 1

                        property bool copiedBlock: false

                        Timer {
                            id: copyBlockTimer
                            interval: 1500
                            onTriggered: codeCard.copiedBlock = false
                        }

                        ColumnLayout {
                            id: codeCardCol
                            width: parent.width
                            spacing: 0

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 30
                                color: blockDelegate.theme.headerBg
                                radius: 6

                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    height: 6
                                    color: blockDelegate.theme.headerBg
                                }

                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    height: 1
                                    color: blockDelegate.theme.borderHighlight
                                }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 8
                                    spacing: 6

                                    FluxIcon {
                                        theme: blockDelegate.theme
                                        name: modelData.isDiagram ? "diagram" : "file-code"
                                        size: 12
                                        color: blockDelegate.theme.textMuted
                                    }

                                    Text {
                                        text: (modelData.languageTag && modelData.languageTag.length > 0)
                                            ? modelData.languageTag.toUpperCase()
                                            : "TEXT"
                                        color: modelData.isDiagram ? blockDelegate.theme.infoText : blockDelegate.theme.textMuted
                                        font.family: blockDelegate.monoFont
                                        font.pixelSize: 10
                                        font.bold: true
                                    }

                                    Text {
                                        visible: modelData.isDiagram === true
                                        text: qsTr("Source diagram")
                                        color: blockDelegate.theme.textPlaceholder
                                        font.pixelSize: 10
                                    }

                                    Item {
                                        Layout.fillWidth: true
                                    }

                                    FluxActionButton {
                                        id: copyCodeBtn
                                        Layout.preferredHeight: 20
                                        theme: blockDelegate.theme
                                        horizontalPadding: 8
                                        cornerRadius: 4
                                        fontPixelSize: 10
                                        text: codeCard.copiedBlock ? qsTr("Copied") : qsTr("Copy")
                                        baseColor: codeCard.copiedBlock ? blockDelegate.theme.successBg : blockDelegate.theme.border
                                        hoverColor: codeCard.copiedBlock ? blockDelegate.theme.successBg : blockDelegate.theme.borderHighlight
                                        baseBorderColor: codeCard.copiedBlock ? blockDelegate.theme.accentTeal : blockDelegate.theme.borderHighlight
                                        hoverBorderColor: codeCard.copiedBlock ? blockDelegate.theme.accentTeal : blockDelegate.theme.borderHighlight
                                        textColor: codeCard.copiedBlock ? blockDelegate.theme.successText : blockDelegate.theme.textSecondary
                                        onClicked: {
                                            blockDelegate.clipboard.copy(modelData.rawText || "");
                                            codeCard.copiedBlock = true;
                                            copyBlockTimer.restart();
                                        }
                                    }
                                }
                            }

                            Flickable {
                                SmoothWheelScroller {}
                                Layout.fillWidth: true
                                Layout.preferredHeight: codePreText.implicitHeight + 22
                                contentWidth: Math.max(width, codePreText.implicitWidth + 24)
                                contentHeight: codePreText.implicitHeight + 22
                                clip: true
                                flickableDirection: Flickable.HorizontalFlick
                                interactive: contentWidth > width
                                boundsBehavior: Flickable.StopAtBounds
                                ScrollBar.horizontal: FluxScrollBar {}

                                Text {
                                    id: codePreText
                                    x: 12
                                    y: 10
                                    text: modelData.html || ""
                                    textFormat: Text.RichText
                                    color: blockDelegate.theme.textPrimary
                                    font.family: blockDelegate.monoFont
                                    font.pixelSize: Math.round(12.5 * blockDelegate.zoomScale)
                                    wrapMode: Text.NoWrap
                                }
                            }
                        }
                    }
                }
            }

            // 5. BLOCKQUOTE & GITHUB ALERTS
            Loader {
                Layout.fillWidth: true
                active: modelData.kind === "blockquote"
                visible: active
                sourceComponent: Component {
                    Rectangle {
                        id: quoteRect
                        implicitHeight: quoteCol.implicitHeight + 14
                        radius: 4
                        readonly property string alertKind: modelData.alertType || "none"
                        readonly property color accentColor: {
                            if (alertKind === "note") return blockDelegate.theme.info;
                            if (alertKind === "tip") return blockDelegate.theme.success;
                            if (alertKind === "important") return blockDelegate.theme.accentPurple;
                            if (alertKind === "warning") return blockDelegate.theme.warning;
                            if (alertKind === "caution") return blockDelegate.theme.danger;
                            return blockDelegate.theme.borderHighlight;
                        }
                        color: alertKind === "none" ? blockDelegate.theme.surface : blockDelegate.theme.surfaceElevated
                        border.color: alertKind === "none" ? blockDelegate.theme.border : accentColor
                        border.width: alertKind === "none" ? 0 : 1

                        Rectangle {
                            anchors.left: parent.left
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            width: 4
                            color: parent.accentColor
                            radius: 2
                        }

                        ColumnLayout {
                            id: quoteCol
                            anchors.left: parent.left
                            anchors.leftMargin: 14
                            anchors.right: parent.right
                            anchors.rightMargin: 12
                            anchors.top: parent.top
                            anchors.topMargin: 7
                            spacing: 4

                            RowLayout {
                                visible: (modelData.alertType || "none") !== "none"
                                spacing: 6

                                FluxIcon {
                                    function alertIconName(a) {
                                        if (a === "note") return "info";
                                        if (a === "tip") return "lightbulb";
                                        if (a === "important") return "important";
                                        if (a === "warning") return "warning";
                                        if (a === "caution") return "caution";
                                        return "";
                                    }

                                    theme: blockDelegate.theme
                                    name: alertIconName(modelData.alertType)
                                    size: Math.round(14 * blockDelegate.zoomScale)
                                    color: quoteRect.accentColor
                                }

                                Text {
                                    text: {
                                        const a = modelData.alertType;
                                        if (a === "note") return qsTr("Note");
                                        if (a === "tip") return qsTr("Tip");
                                        if (a === "important") return qsTr("Important");
                                        if (a === "warning") return qsTr("Warning");
                                        if (a === "caution") return qsTr("Caution");
                                        return "";
                                    }
                                    color: quoteRect.accentColor
                                    font.bold: true
                                    font.pixelSize: Math.round(12 * blockDelegate.zoomScale)
                                }
                            }

                            Text {
                                Layout.fillWidth: true
                                text: modelData.html || ""
                                textFormat: Text.RichText
                                wrapMode: Text.Wrap
                                color: (modelData.alertType || "none") === "none" ? blockDelegate.theme.textMuted : blockDelegate.theme.textPrimary
                                font.pixelSize: Math.round(13.5 * blockDelegate.zoomScale)
                                lineHeight: 1.4
                                onLinkActivated: (link) => blockDelegate.linkActivatedRequested(link)
                            }
                        }
                    }
                }
            }

            // 6. LIST ITEM & TASK CHECKBOX
            Loader {
                Layout.fillWidth: true
                Layout.leftMargin: Math.min(modelData.indentLevel || 0, 6) * 20
                active: modelData.kind === "listItem"
                visible: active
                sourceComponent: Component {
                    RowLayout {
                        spacing: 8

                        Item {
                            Layout.preferredWidth: modelData.isTask ? 18 : 22
                            Layout.preferredHeight: Math.round(20 * blockDelegate.zoomScale)
                            Layout.alignment: Qt.AlignTop

                            Rectangle {
                                visible: modelData.isTask === true
                                anchors.centerIn: parent
                                width: 14
                                height: 14
                                radius: 3
                                color: modelData.taskChecked ? blockDelegate.theme.success : blockDelegate.theme.surfaceElevated
                                border.color: modelData.taskChecked ? blockDelegate.theme.success : blockDelegate.theme.textPlaceholder
                                border.width: 1

                                FluxIcon {
                                    visible: modelData.taskChecked === true
                                    anchors.centerIn: parent
                                    theme: blockDelegate.theme
                                    name: "check"
                                    size: 11
                                    color: blockDelegate.theme.textPrimary
                                }
                            }

                            Text {
                                visible: modelData.isTask !== true
                                anchors.right: parent.right
                                anchors.rightMargin: 2
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.listMarker || "•"
                                color: modelData.ordered ? blockDelegate.theme.textMuted : blockDelegate.theme.info
                                font.pixelSize: Math.round((modelData.ordered ? 12.5 : 15) * blockDelegate.zoomScale)
                                font.bold: true
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: modelData.html || ""
                            textFormat: Text.RichText
                            wrapMode: Text.Wrap
                            color: blockDelegate.theme.textPrimary
                            font.pixelSize: Math.round(13.5 * blockDelegate.zoomScale)
                            lineHeight: 1.4
                            onLinkActivated: (link) => blockDelegate.linkActivatedRequested(link)
                        }
                    }
                }
            }

            // 7. GFM TABLE
            Loader {
                Layout.fillWidth: true
                active: modelData.kind === "table"
                visible: active
                sourceComponent: Component {
                    Rectangle {
                        id: tableCard
                        implicitHeight: tableFlick.height
                        color: blockDelegate.theme.canvas
                        radius: 6
                        border.color: blockDelegate.theme.borderHighlight
                        border.width: 1
                        clip: true

                        readonly property var headers: modelData.tableHeaders || []
                        readonly property var aligns: modelData.tableAlignments || []
                        readonly property var rows: modelData.tableRows || []
                        readonly property int colCount: Math.max(1, headers.length)

                        readonly property var flatCells: {
                            const out = [];
                            for (let h = 0; h < headers.length; ++h) {
                                out.push({
                                    text: headers[h],
                                    align: (h < aligns.length) ? aligns[h] : "left",
                                    isHeader: true,
                                    rowIdx: -1
                                });
                            }
                            for (let r = 0; r < rows.length; ++r) {
                                const row = rows[r];
                                for (let c = 0; c < headers.length; ++c) {
                                    out.push({
                                        text: (c < row.length) ? row[c] : "",
                                        align: (c < aligns.length) ? aligns[c] : "left",
                                        isHeader: false,
                                        rowIdx: r
                                    });
                                }
                            }
                            return out;
                        }

                        Flickable {
                            id: tableFlick
                            SmoothWheelScroller {}
                            width: parent.width
                            height: tableGrid.implicitHeight
                            readonly property real baseColWidth: Math.max(130, Math.floor((width - 2) / tableCard.colCount))
                            contentWidth: Math.max(width, tableGrid.implicitWidth)
                            contentHeight: tableGrid.implicitHeight
                            clip: true
                            flickableDirection: Flickable.HorizontalFlick
                            interactive: contentWidth > width
                            boundsBehavior: Flickable.StopAtBounds
                            ScrollBar.horizontal: FluxScrollBar {}

                            GridLayout {
                                id: tableGrid
                                columns: tableCard.colCount
                                columnSpacing: 0
                                rowSpacing: 0

                                Repeater {
                                    model: tableCard.flatCells

                                    delegate: Rectangle {
                                        Layout.preferredWidth: tableFlick.baseColWidth
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        Layout.preferredHeight: Math.max(32, cellText.implicitHeight + 14)
                                        color: modelData.isHeader
                                            ? blockDelegate.theme.surfaceElevated
                                            : (modelData.rowIdx % 2 === 0 ? blockDelegate.theme.canvas : blockDelegate.theme.surface)
                                        border.color: blockDelegate.theme.borderHighlight
                                        border.width: 0.5

                                        Text {
                                            id: cellText
                                            anchors.centerIn: parent
                                            width: Math.max(40, parent.width - 20)
                                            text: modelData.text || ""
                                            textFormat: Text.RichText
                                            wrapMode: Text.Wrap
                                            color: blockDelegate.theme.textPrimary
                                            font.bold: modelData.isHeader === true
                                            font.pixelSize: Math.round(12.5 * blockDelegate.zoomScale)
                                            horizontalAlignment: {
                                                if (modelData.align === "center") return Text.AlignHCenter;
                                                if (modelData.align === "right") return Text.AlignRight;
                                                return Text.AlignLeft;
                                            }
                                            onLinkActivated: (link) => blockDelegate.linkActivatedRequested(link)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // 8. THEMATIC BREAK (<hr/>)
            Loader {
                Layout.fillWidth: true
                Layout.topMargin: 6
                Layout.bottomMargin: 6
                Layout.preferredHeight: 2
                active: modelData.kind === "thematicBreak"
                visible: active
                sourceComponent: Component {
                    Rectangle {
                        color: blockDelegate.theme.border
                    }
                }
            }

            // 9. DELETED SNIPPET OR INLINE REMOVED LINES (Rich Diff)
            Loader {
                Layout.fillWidth: true
                active: blockDelegate.showRichDiff && ( modelData.kind === "deletedSnippet" || (modelData.changeStatus === "modified" && modelData.deletedLinesText && modelData.deletedLinesText.length > 0) )
                visible: active
                sourceComponent: Component {
                    Rectangle {
                        implicitHeight: deletedBoxCol.implicitHeight + 16
                        color: blockDelegate.theme.dangerBg
                        radius: 5
                        border.color: blockDelegate.theme.danger
                        border.width: 1

                        ColumnLayout {
                            id: deletedBoxCol
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 8
                            spacing: 4

                            Text {
                                text: qsTr("− Removed (%1%2").arg((modelData.deletedLineCount || 1)).arg((modelData.deletedLineCount === 1 ? qsTr(" line)") : qsTr(" lines)")))
                                color: blockDelegate.theme.danger
                                font.pixelSize: 10
                                font.bold: true
                            }

                            Text {
                                Layout.fillWidth: true
                                text: modelData.deletedLinesText || ""
                                color: blockDelegate.theme.dangerText
                                font.family: blockDelegate.monoFont
                                font.pixelSize: Math.round(11.5 * blockDelegate.zoomScale)
                                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            }
                        }
                    }
                }
            }
        }
    }
}
