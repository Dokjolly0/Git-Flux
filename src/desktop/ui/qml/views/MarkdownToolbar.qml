import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../themes"

Rectangle {
    id: toolbarRoot
    readonly property FluxTheme theme: FluxTheme {}

    property var diffViewer: null
    property bool showToc: false
    property bool fullWidth: false
    property real zoomScale: 1.0
    property bool copiedWholeFile: false
    property int changedBlocksCount: 0

    signal toggleTocRequested()
    signal jumpToNextChangeRequested()
    signal toggleFullWidthRequested()
    signal zoomDeltaRequested(real delta)
    signal copyWholeRequested()

    implicitHeight: 36
    color: theme.surface
    border.color: theme.border
    border.width: 1

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        spacing: 8

        // TOC Drawer Toggle
        FluxActionButton {
            id: tocBtn
            Layout.preferredHeight: 26
            horizontalPadding: 9
            contentSpacing: 5
            cornerRadius: 7
            enabled: Boolean(toolbarRoot.diffViewer && toolbarRoot.diffViewer.markdownToc && toolbarRoot.diffViewer.markdownToc.length > 0)
            opacity: enabled ? 1.0 : 0.45
            iconName: "list"
            iconSize: 13
            iconColor: textColor
            text: {
                const tocCount = (toolbarRoot.diffViewer && toolbarRoot.diffViewer.markdownToc) ? toolbarRoot.diffViewer.markdownToc.length : 0;
                return qsTr("Contents%1").arg((tocCount > 0 ? (" (" + tocCount + ")") : ""));
            }
            baseColor: toolbarRoot.showToc ? toolbarRoot.theme.infoBg : toolbarRoot.theme.surface
            hoverColor: toolbarRoot.showToc ? toolbarRoot.theme.infoBg : toolbarRoot.theme.cardHover
            baseBorderColor: toolbarRoot.showToc ? toolbarRoot.theme.accentCyan : toolbarRoot.theme.border
            textColor: toolbarRoot.showToc ? toolbarRoot.theme.accentCyan : toolbarRoot.theme.textSecondary
            fontBold: toolbarRoot.showToc
            onClicked: toolbarRoot.toggleTocRequested()
        }

        // Rich Diff Toggle & Jump to Next Change
        FluxActionButton {
            id: richDiffBtn
            readonly property bool isActive: toolbarRoot.diffViewer ? toolbarRoot.diffViewer.showMarkdownRichDiff : true
            Layout.preferredHeight: 26
            horizontalPadding: 9
            contentSpacing: 5
            cornerRadius: 7
            iconName: "dot"
            iconSize: 12
            iconColor: isActive ? toolbarRoot.theme.accentTeal : toolbarRoot.theme.textMuted
            text: "Rich Diff" + (toolbarRoot.changedBlocksCount > 0 ? (" (" + toolbarRoot.changedBlocksCount + ")") : "")
            baseColor: isActive ? toolbarRoot.theme.successBg : toolbarRoot.theme.surface
            hoverColor: isActive ? toolbarRoot.theme.successBg : toolbarRoot.theme.cardHover
            baseBorderColor: isActive ? toolbarRoot.theme.accentTeal : toolbarRoot.theme.border
            textColor: isActive ? toolbarRoot.theme.successText : toolbarRoot.theme.textMuted
            fontBold: isActive
            onClicked: {
                if (toolbarRoot.diffViewer) {
                    toolbarRoot.diffViewer.setShowMarkdownRichDiff(!toolbarRoot.diffViewer.showMarkdownRichDiff);
                }
            }
        }

        FluxActionButton {
            id: nextChangeBtn
            visible: toolbarRoot.changedBlocksCount > 0
            Layout.preferredHeight: 26
            horizontalPadding: 9
            cornerRadius: 7
            baseColor: toolbarRoot.theme.surface
            hoverColor: toolbarRoot.theme.cardHover
            baseBorderColor: toolbarRoot.theme.border
            textColor: toolbarRoot.theme.accentCyan
            fontBold: true
            iconName: "arrow-down"
            text: qsTr("Next change")
            onClicked: toolbarRoot.jumpToNextChangeRequested()
        }

        Item {
            Layout.fillWidth: true
        }

        // Width Toggle (GitHub Centered vs Full Width)
        FluxActionButton {
            id: widthToggleBtn
            Layout.preferredHeight: 26
            horizontalPadding: 9
            cornerRadius: 7
            baseColor: toolbarRoot.theme.surface
            hoverColor: toolbarRoot.theme.cardHover
            baseBorderColor: toolbarRoot.theme.border
            textColor: toolbarRoot.theme.textSecondary
            iconName: "expand-horizontal"
            iconColor: textColor
            text: toolbarRoot.fullWidth ? qsTr("Reader width") : qsTr("Expand page")
            onClicked: toolbarRoot.toggleFullWidthRequested()
        }

        // Zoom Controls
        Rectangle {
            Layout.preferredHeight: 26
            implicitWidth: zoomRow.implicitWidth + 8
            color: toolbarRoot.theme.inputBg
            radius: 7
            border.color: toolbarRoot.theme.border
            border.width: 1

            RowLayout {
                id: zoomRow
                anchors.centerIn: parent
                spacing: 2

                FluxIconButton {
                    Layout.preferredWidth: 22
                    Layout.preferredHeight: 20
                    cornerRadius: 3
                    iconText: "A-"
                    iconPixelSize: 10
                    iconBold: true
                    hoverIconColor: toolbarRoot.theme.textSecondary
                    onClicked: toolbarRoot.zoomDeltaRequested(-0.1)
                }

                Text {
                    text: Math.round(toolbarRoot.zoomScale * 100) + "%"
                    color: toolbarRoot.theme.textMuted
                    font.pixelSize: 10
                    Layout.preferredWidth: 34
                    horizontalAlignment: Text.AlignHCenter
                }

                FluxIconButton {
                    Layout.preferredWidth: 22
                    Layout.preferredHeight: 20
                    cornerRadius: 3
                    iconText: "A+"
                    iconPixelSize: 10
                    iconBold: true
                    hoverIconColor: toolbarRoot.theme.textSecondary
                    onClicked: toolbarRoot.zoomDeltaRequested(0.1)
                }
            }
        }

        // Copy Full Markdown Source
        FluxActionButton {
            id: copyMdBtn
            Layout.preferredHeight: 24
            horizontalPadding: 10
            cornerRadius: 4
            enabled: Boolean(toolbarRoot.diffViewer && toolbarRoot.diffViewer.markdownSource && toolbarRoot.diffViewer.markdownSource.length > 0)
            baseColor: toolbarRoot.copiedWholeFile ? toolbarRoot.theme.successBg : toolbarRoot.theme.surfaceElevated
            hoverColor: toolbarRoot.copiedWholeFile ? toolbarRoot.theme.successBg : toolbarRoot.theme.cardHover
            baseBorderColor: toolbarRoot.copiedWholeFile ? toolbarRoot.theme.accentTeal : toolbarRoot.theme.borderHighlight
            textColor: toolbarRoot.copiedWholeFile ? toolbarRoot.theme.successText : toolbarRoot.theme.textSecondary
            fontBold: toolbarRoot.copiedWholeFile
            iconName: toolbarRoot.copiedWholeFile ? "check" : "copy"
            iconColor: textColor
            text: toolbarRoot.copiedWholeFile ? qsTr("Copied!") : qsTr("Copy .md")
            onClicked: toolbarRoot.copyWholeRequested()
        }
    }
}
