import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Rectangle {
    id: toolbarRoot
    readonly property FluxTheme theme: Theme

    property Item dockHost: null
    readonly property bool compact: width < 1040
    readonly property bool narrow: width < 730
    property var diffViewer: null
    property bool showBackButton: false
    property bool isMarkdown: false
    property bool isSvgPreviewable: false
    property bool showingMarkdownPreview: false
    property bool showingRichPreview: false
    property bool effectiveWrap: false

    signal backRequested()
    signal toggleWrapRequested()

    implicitHeight: 46
    color: theme.headerBg
    border.color: theme.borderSubtle
    border.width: 1

    component ContextOptionItem: FluxMenuItem {
        font.pixelSize: 11
    }

    component SegmentedPreviewToggle: Rectangle {
        id: segRoot
        property string codeLabel: qsTr("Diff")
        property string codeIconName: "file-code"
        property string previewLabel: qsTr("Preview")
        property string previewIconName: "eye"
        property bool previewActive: false
        signal codeClicked()
        signal previewClicked()

        Layout.preferredHeight: 28
        implicitWidth: segRow.implicitWidth + 6
        color: toolbarRoot.theme.inputBg
        radius: toolbarRoot.theme.radiusSm
        border.color: toolbarRoot.theme.border
        border.width: 1

        RowLayout {
            id: segRow
            anchors.centerIn: parent
            spacing: 3

            FluxActionButton {
                id: segCodeBtn
                readonly property bool active: !segRoot.previewActive
                Layout.preferredHeight: 22
                horizontalPadding: 9
                cornerRadius: toolbarRoot.theme.radiusXs
                baseColor: active ? toolbarRoot.theme.infoBg : "transparent"
                hoverColor: active ? toolbarRoot.theme.infoBg : toolbarRoot.theme.card
                baseBorderColor: active ? toolbarRoot.theme.borderFocus : "transparent"
                textColor: active ? toolbarRoot.theme.borderFocus : toolbarRoot.theme.textSecondary
                fontBold: active
                animDuration: 110
                iconName: segRoot.codeIconName
                iconColor: textColor
                text: toolbarRoot.narrow ? "" : segRoot.codeLabel
                tooltipText: segRoot.codeLabel
                Accessible.name: tooltipText
                onClicked: segRoot.codeClicked()
            }

            FluxActionButton {
                id: segPrevBtn
                readonly property bool active: segRoot.previewActive
                Layout.preferredHeight: 22
                horizontalPadding: 9
                cornerRadius: toolbarRoot.theme.radiusXs
                baseColor: active ? toolbarRoot.theme.successBg : "transparent"
                hoverColor: active ? toolbarRoot.theme.successBg : toolbarRoot.theme.card
                baseBorderColor: active ? toolbarRoot.theme.successText : "transparent"
                textColor: active ? toolbarRoot.theme.successText : toolbarRoot.theme.textSecondary
                fontBold: active
                animDuration: 110
                iconName: segRoot.previewIconName
                iconColor: textColor
                text: toolbarRoot.narrow ? "" : segRoot.previewLabel
                tooltipText: segRoot.previewLabel
                Accessible.name: tooltipText
                onClicked: segRoot.previewClicked()
            }
        }
    }

    component ViewModeTabButton: FluxActionButton {
        id: vmBtn
        property string modeId: ""
        property string modeIconName: ""
        property string modeLabel: ""
        readonly property bool isCurrent: toolbarRoot.diffViewer
            ? (modeId === "split"
                ? (toolbarRoot.diffViewer.viewMode === "split" || toolbarRoot.diffViewer.viewMode === "")
                : toolbarRoot.diffViewer.viewMode === modeId)
            : (modeId === "split")

        Layout.preferredHeight: 22
        horizontalPadding: 9
        contentSpacing: 4
        cornerRadius: toolbarRoot.theme.radiusXs
        baseColor: vmBtn.isCurrent ? toolbarRoot.theme.infoBg : "transparent"
        hoverColor: vmBtn.isCurrent ? toolbarRoot.theme.infoBg : toolbarRoot.theme.card
        baseBorderColor: vmBtn.isCurrent ? toolbarRoot.theme.borderFocus : "transparent"
        textColor: vmBtn.isCurrent ? toolbarRoot.theme.borderFocus : toolbarRoot.theme.textSecondary
        fontBold: vmBtn.isCurrent
        animDuration: 110
        iconName: vmBtn.modeIconName
        iconSize: 13
        iconColor: vmBtn.textColor
        text: toolbarRoot.narrow ? "" : vmBtn.modeLabel
        tooltipText: vmBtn.modeLabel
        Accessible.name: tooltipText
        onClicked: {
            if (toolbarRoot.diffViewer) toolbarRoot.diffViewer.setViewMode(vmBtn.modeId);
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: toolbarRoot.narrow ? 6 : 14
        anchors.rightMargin: anchors.leftMargin
        spacing: toolbarRoot.narrow ? 4 : 8

        FluxDockGrip {
            dockHost: toolbarRoot.dockHost
            panelId: "diff"
            Layout.preferredWidth: 22
            Layout.preferredHeight: 26
        }

        FluxActionButton {
            visible: toolbarRoot.showBackButton
            Layout.preferredHeight: 30
            horizontalPadding: 11
            contentSpacing: 6
            baseColor: toolbarRoot.theme.card
            hoverColor: toolbarRoot.theme.cardHover
            baseBorderColor: toolbarRoot.theme.borderHighlight
            hoverBorderColor: toolbarRoot.theme.borderFocus
            iconName: "back"
            iconColor: toolbarRoot.theme.borderFocus
            iconSize: 15
            text: toolbarRoot.compact ? "" : toolbarRoot.dockHost && toolbarRoot.dockHost.diffHasOwnPane
                ? tooltipText : qsTr("Back to graph")
            tooltipText: qsTr("Close diff")
            Accessible.name: tooltipText
            fontBold: true
            onClicked: toolbarRoot.backRequested()
        }

        Text {
            text: {
                if (!toolbarRoot.diffViewer) return qsTr("No file selected");
                if (toolbarRoot.diffViewer.isLoading && toolbarRoot.diffViewer.loadingFilePath && toolbarRoot.diffViewer.loadingFilePath !== "") {
                    return toolbarRoot.diffViewer.loadingFilePath;
                }
                return toolbarRoot.diffViewer.filePath !== "" ? toolbarRoot.diffViewer.filePath : qsTr("No file selected");
            }
            color: toolbarRoot.theme.textPrimary
            font.bold: true
            font.pixelSize: 13
            elide: Text.ElideMiddle
            Layout.fillWidth: true
            Layout.minimumWidth: toolbarRoot.narrow ? 0 : 80
        }

        // Loading indicator badge during async file switch
        Rectangle {
            visible: !toolbarRoot.compact && Boolean(toolbarRoot.diffViewer && toolbarRoot.diffViewer.isLoading)
            Layout.preferredHeight: 22
            implicitWidth: loadingBadgeRow.implicitWidth + 14
            radius: toolbarRoot.theme.radiusXs
            color: toolbarRoot.theme.infoBg
            border.color: toolbarRoot.theme.borderFocus
            border.width: 1
            Row {
                id: loadingBadgeRow
                anchors.centerIn: parent
                spacing: 5

                FluxIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    theme: toolbarRoot.theme
                    name: "loading"
                    size: 12
                    color: toolbarRoot.theme.infoText
                }

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Loading...")
                    color: toolbarRoot.theme.infoText
                    font.pixelSize: 10
                    font.bold: true
                }
            }
        }

        // Type Badge
        Rectangle {
            visible: !toolbarRoot.compact && Boolean(toolbarRoot.diffViewer && !toolbarRoot.diffViewer.isEmpty)
            Layout.preferredHeight: 22
            implicitWidth: typeText.implicitWidth + 14
            radius: toolbarRoot.theme.radiusXs
            color: {
                if (!toolbarRoot.diffViewer) return "transparent";
                if (toolbarRoot.diffViewer.isNewFile) return toolbarRoot.theme.success;
                if (toolbarRoot.diffViewer.isDeletedFile) return toolbarRoot.theme.danger;
                if (toolbarRoot.diffViewer.isRenamed) return toolbarRoot.theme.accentBlue;
                if (toolbarRoot.diffViewer.isBinary) return toolbarRoot.theme.textMuted;
                return toolbarRoot.theme.warning;
            }
            Text {
                id: typeText
                anchors.centerIn: parent
                text: {
                    if (!toolbarRoot.diffViewer) return "";
                    if (toolbarRoot.diffViewer.isNewFile) return "NEW";
                    if (toolbarRoot.diffViewer.isDeletedFile) return "DELETED";
                    if (toolbarRoot.diffViewer.isRenamed) return "RENAMED";
                    if (toolbarRoot.diffViewer.isBinary) return (toolbarRoot.diffViewer.formatBadge && toolbarRoot.diffViewer.formatBadge.length > 0) ? toolbarRoot.diffViewer.formatBadge : "BINARY";
                    return "MODIFIED";
                }
                color: toolbarRoot.theme.selectionText
                font.pixelSize: 10
                font.bold: true
            }
        }

        // Format Badge for new/deleted/renamed binary files
        Rectangle {
            visible: !toolbarRoot.compact && Boolean(toolbarRoot.diffViewer && !toolbarRoot.diffViewer.isEmpty && toolbarRoot.diffViewer.isBinary &&
                     (toolbarRoot.diffViewer.isNewFile || toolbarRoot.diffViewer.isDeletedFile || toolbarRoot.diffViewer.isRenamed) &&
                     toolbarRoot.diffViewer.formatBadge && toolbarRoot.diffViewer.formatBadge.length > 0)
            Layout.preferredHeight: 22
            implicitWidth: fmtBadgeTxt.implicitWidth + 12
            radius: toolbarRoot.theme.radiusXs
            color: toolbarRoot.theme.cardHover
            border.color: toolbarRoot.theme.borderHighlight
            border.width: 1
            Text {
                id: fmtBadgeTxt
                anchors.centerIn: parent
                text: toolbarRoot.diffViewer ? toolbarRoot.diffViewer.formatBadge : ""
                color: toolbarRoot.theme.borderFocus
                font.pixelSize: 10
                font.bold: true
            }
        }

        // Language Badge
        Rectangle {
            visible: !toolbarRoot.compact && Boolean(toolbarRoot.diffViewer && !toolbarRoot.diffViewer.isEmpty && toolbarRoot.diffViewer.languageName && toolbarRoot.diffViewer.languageName.length > 0)
            Layout.preferredHeight: 22
            implicitWidth: langRow.implicitWidth + 14
            radius: toolbarRoot.theme.radiusXs
            color: toolbarRoot.theme.surfaceElevated
            border.color: toolbarRoot.theme.borderHighlight
            border.width: 1

            RowLayout {
                id: langRow
                anchors.centerIn: parent
                spacing: 4
                FluxIcon {
                    theme: toolbarRoot.theme
                    name: (toolbarRoot.diffViewer && toolbarRoot.diffViewer.languageIcon) ? toolbarRoot.diffViewer.languageIcon : "file"
                    size: 12
                    color: toolbarRoot.theme.borderFocus
                }
                Text { text: toolbarRoot.diffViewer ? toolbarRoot.diffViewer.languageName : ""; color: toolbarRoot.theme.borderFocus; font.pixelSize: 10; font.bold: true }
            }
        }

        // Markdown Segmented Switch
        SegmentedPreviewToggle {
            visible: Boolean(toolbarRoot.isMarkdown && toolbarRoot.diffViewer && !toolbarRoot.diffViewer.isEmpty && !toolbarRoot.diffViewer.isBinary)
            codeLabel: qsTr("Diff")
            previewLabel: qsTr("Preview")
            previewActive: toolbarRoot.showingMarkdownPreview
            onCodeClicked: if (toolbarRoot.diffViewer) toolbarRoot.diffViewer.setMarkdownRendered(false)
            onPreviewClicked: if (toolbarRoot.diffViewer) toolbarRoot.diffViewer.setMarkdownRendered(true)
        }

        // SVG Segmented Switch
        SegmentedPreviewToggle {
            visible: Boolean(toolbarRoot.isSvgPreviewable && toolbarRoot.diffViewer && !toolbarRoot.diffViewer.isEmpty && !toolbarRoot.diffViewer.isBinary)
            codeLabel: qsTr("Code")
            previewLabel: qsTr("Preview")
            previewIconName: "file-image"
            previewActive: toolbarRoot.showingRichPreview
            onCodeClicked: if (toolbarRoot.diffViewer) toolbarRoot.diffViewer.setRichPreviewRendered(false)
            onPreviewClicked: if (toolbarRoot.diffViewer) toolbarRoot.diffViewer.setRichPreviewRendered(true)
        }

        // Context Lines Selector
        FluxActionButton {
            id: contextBtn
            readonly property bool isFull: Boolean(toolbarRoot.diffViewer && toolbarRoot.diffViewer.isFullContext)
            visible: Boolean(toolbarRoot.diffViewer && !toolbarRoot.diffViewer.isEmpty && !toolbarRoot.diffViewer.isBinary &&
                !toolbarRoot.showingMarkdownPreview && !toolbarRoot.showingRichPreview && toolbarRoot.diffViewer.viewMode !== "blame" &&
                !toolbarRoot.diffViewer.isLineRangeDiff) // a block of a line history has no context lines
            Layout.preferredHeight: 28
            horizontalPadding: 10
            contentSpacing: 4
            cornerRadius: 7
            animDuration: 110
            baseColor: isFull ? toolbarRoot.theme.infoBg : toolbarRoot.theme.surface
            hoverColor: isFull ? toolbarRoot.theme.infoBg : toolbarRoot.theme.cardHover
            baseBorderColor: isFull ? toolbarRoot.theme.borderFocus : toolbarRoot.theme.borderHighlight
            iconName: "expand-vertical"
            iconColor: toolbarRoot.theme.borderFocus
            textColor: isFull ? toolbarRoot.theme.infoText : toolbarRoot.theme.textPrimary
            fontBold: isFull
            text: toolbarRoot.narrow ? "" : tooltipText
            Accessible.name: tooltipText
            tooltipText: (!toolbarRoot.diffViewer ? qsTr("Context") : (isFull ? qsTr("Full file") : qsTr("Context: %1").arg(toolbarRoot.diffViewer.contextLines)))
            onClicked: contextMenu.toggle()

            FluxMenu {
                id: contextMenu
                y: contextBtn.height + 4
                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent

                ContextOptionItem {
                    readonly property int defaultLines: toolbarRoot.diffViewer ? toolbarRoot.diffViewer.defaultContextLines : 10
                    text: defaultLines < 0 ? qsTr("Default (full file)") : qsTr("Default (%1 lines)").arg(defaultLines)
                    selected: Boolean(toolbarRoot.diffViewer && toolbarRoot.diffViewer.contextLines === defaultLines)
                    onTriggered: if (toolbarRoot.diffViewer) toolbarRoot.diffViewer.setContextLines(defaultLines)
                }
                FluxMenuSeparator {}
                ContextOptionItem {
                    text: qsTr("3 lines (compact)")
                    selected: Boolean(toolbarRoot.diffViewer && toolbarRoot.diffViewer.contextLines === 3)
                    onTriggered: if (toolbarRoot.diffViewer) toolbarRoot.diffViewer.setContextLines(3)
                }
                ContextOptionItem {
                    text: qsTr("10 lines")
                    selected: Boolean(toolbarRoot.diffViewer && toolbarRoot.diffViewer.contextLines === 10)
                    onTriggered: if (toolbarRoot.diffViewer) toolbarRoot.diffViewer.setContextLines(10)
                }
                ContextOptionItem {
                    text: qsTr("25 lines")
                    selected: Boolean(toolbarRoot.diffViewer && toolbarRoot.diffViewer.contextLines === 25)
                    onTriggered: if (toolbarRoot.diffViewer) toolbarRoot.diffViewer.setContextLines(25)
                }
                ContextOptionItem {
                    text: qsTr("50 lines")
                    selected: Boolean(toolbarRoot.diffViewer && toolbarRoot.diffViewer.contextLines === 50)
                    onTriggered: if (toolbarRoot.diffViewer) toolbarRoot.diffViewer.setContextLines(50)
                }
                FluxMenuSeparator {}
                ContextOptionItem {
                    text: qsTr("+15 extra lines")
                    enabled: Boolean(toolbarRoot.diffViewer && !toolbarRoot.diffViewer.isFullContext)
                    onTriggered: if (toolbarRoot.diffViewer) toolbarRoot.diffViewer.expandContext(15)
                }
                ContextOptionItem {
                    text: (toolbarRoot.diffViewer && toolbarRoot.diffViewer.isFullContext) ? qsTr("Back to reduced context") : qsTr("Show full file")
                    selected: Boolean(toolbarRoot.diffViewer && toolbarRoot.diffViewer.isFullContext)
                    onTriggered: if (toolbarRoot.diffViewer) toolbarRoot.diffViewer.toggleFullContext()
                }
            }
        }

        // Word Wrap Toggle
        FluxActionButton {
            id: wrapBtn
            visible: Boolean(toolbarRoot.diffViewer && !toolbarRoot.diffViewer.isEmpty && !toolbarRoot.diffViewer.isBinary &&
                !toolbarRoot.showingMarkdownPreview && !toolbarRoot.showingRichPreview && toolbarRoot.diffViewer.viewMode !== "blame")
            Layout.preferredHeight: 28
            horizontalPadding: 10
            cornerRadius: 7
            animDuration: 110
            baseColor: toolbarRoot.effectiveWrap ? toolbarRoot.theme.infoBg : toolbarRoot.theme.surface
            hoverColor: toolbarRoot.effectiveWrap ? toolbarRoot.theme.infoBg : toolbarRoot.theme.cardHover
            baseBorderColor: toolbarRoot.effectiveWrap ? toolbarRoot.theme.borderFocus : toolbarRoot.theme.borderHighlight
            textColor: toolbarRoot.effectiveWrap ? toolbarRoot.theme.borderFocus : toolbarRoot.theme.textSecondary
            fontBold: toolbarRoot.effectiveWrap
            iconName: "wrap"
            iconColor: textColor
            text: toolbarRoot.narrow ? "" : qsTr("Wrap")
            tooltipText: qsTr("Wrap")
            Accessible.name: tooltipText
            onClicked: toolbarRoot.toggleWrapRequested()
        }

        // View Mode Switcher
        Rectangle {
            visible: Boolean(toolbarRoot.diffViewer && !toolbarRoot.diffViewer.isEmpty && !toolbarRoot.diffViewer.isBinary && !toolbarRoot.showingMarkdownPreview && !toolbarRoot.showingRichPreview)
            Layout.preferredHeight: 28
            implicitWidth: viewModeRow.implicitWidth + 6
            radius: toolbarRoot.theme.radiusSm
            color: toolbarRoot.theme.inputBg
            border.color: toolbarRoot.theme.border
            border.width: 1

            RowLayout {
                id: viewModeRow
                anchors.centerIn: parent
                spacing: 2

                ViewModeTabButton { modeId: "inline"; modeIconName: "view-inline"; modeLabel: "Inline" }
                ViewModeTabButton { modeId: "split"; modeIconName: "view-split"; modeLabel: "Split" }
                ViewModeTabButton { modeId: "hunk"; modeIconName: "view-hunk"; modeLabel: "Hunk" }
                ViewModeTabButton { modeId: "blame"; modeIconName: "blame"; modeLabel: "Blame" }
            }
        }

        // Additions / Deletions stats
        RowLayout {
            visible: !toolbarRoot.narrow && Boolean(toolbarRoot.diffViewer && !toolbarRoot.diffViewer.isEmpty && !toolbarRoot.diffViewer.isBinary)
            spacing: 6

            Text {
                text: toolbarRoot.diffViewer ? ("+" + toolbarRoot.diffViewer.additionsCount) : "+0"
                color: toolbarRoot.theme.successText
                font.bold: true
                font.pixelSize: 12
            }

            Text {
                text: toolbarRoot.diffViewer ? ("-" + toolbarRoot.diffViewer.deletionsCount) : "-0"
                color: toolbarRoot.theme.dangerText
                font.bold: true
                font.pixelSize: 12
            }
        }
    }
}
