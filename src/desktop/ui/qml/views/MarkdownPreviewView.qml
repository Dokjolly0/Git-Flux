import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Rectangle {
    id: root
    color: theme.canvas

    readonly property FluxTheme theme: FluxTheme {}
    readonly property FluxClipboard clipboard: FluxClipboard {}

    property var diffViewer: null
    property string monoFont: (typeof gfMonoFont !== "undefined" && gfMonoFont) ? gfMonoFont : "Consolas"
    property bool showToc: false
    property bool fullWidth: false
    property real zoomScale: 1.0
    property bool copiedWholeFile: false
    property int highlightedBlockIndex: -1
    property int lastChangeSearchIdx: -1

    function handleLink(url) {
        if (!url || url.length === 0) return;
        if (url.startsWith("#")) {
            const targetAnchor = url.substring(1);
            const toc = root.diffViewer ? root.diffViewer.markdownToc : [];
            for (let i = 0; i < toc.length; ++i) {
                if (toc[i].anchor === targetAnchor) {
                    jumpToBlock(toc[i].blockIndex);
                    return;
                }
            }
            return;
        }
        if (url.startsWith("http://") || url.startsWith("https://")) {
            Qt.openUrlExternally(url);
        }
    }

    function jumpToBlock(blockIdx) {
        if (blockIdx < 0 || blockIdx >= mdListView.count) return;
        root.highlightedBlockIndex = blockIdx;
        mdListView.positionViewAtIndex(blockIdx, ListView.Beginning);
        highlightResetTimer.restart();
    }

    function jumpToNextChange() {
        const blocks = root.diffViewer ? root.diffViewer.markdownBlocks : [];
        if (!blocks || blocks.length === 0) return;

        const startIdx = root.lastChangeSearchIdx + 1;
        for (let pass = 0; pass < 2; ++pass) {
            const from = (pass === 0) ? startIdx : 0;
            const to = (pass === 0) ? blocks.length : Math.min(startIdx, blocks.length);
            for (let i = from; i < to; ++i) {
                if (blocks[i].changeStatus && blocks[i].changeStatus !== "unchanged") {
                    root.lastChangeSearchIdx = i;
                    root.highlightedBlockIndex = i;
                    mdListView.positionViewAtIndex(i, ListView.Center);
                    highlightResetTimer.restart();
                    return;
                }
            }
        }
    }

    readonly property int changedBlocksCount: {
        const blocks = root.diffViewer ? root.diffViewer.markdownBlocks : [];
        if (!blocks) return 0;
        let count = 0;
        for (let i = 0; i < blocks.length; ++i) {
            if (blocks[i].changeStatus && blocks[i].changeStatus !== "unchanged") {
                ++count;
            }
        }
        return count;
    }

    Timer {
        id: highlightResetTimer
        interval: 1400
        onTriggered: root.highlightedBlockIndex = -1
    }

    Timer {
        id: copyWholeTimer
        interval: 1500
        onTriggered: root.copiedWholeFile = false
    }

    Connections {
        target: root.diffViewer

        function onMarkdownDocumentChanged() {
            root.lastChangeSearchIdx = -1;
            root.highlightedBlockIndex = -1;
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ==========================================
        // MARKDOWN PREVIEW SUB-TOOLBAR
        // ==========================================
        MarkdownToolbar {
            Layout.fillWidth: true
            Layout.preferredHeight: 36
            diffViewer: root.diffViewer
            showToc: root.showToc
            fullWidth: root.fullWidth
            zoomScale: root.zoomScale
            copiedWholeFile: root.copiedWholeFile
            changedBlocksCount: root.changedBlocksCount
            onToggleTocRequested: root.showToc = !root.showToc
            onJumpToNextChangeRequested: {
                if (root.diffViewer && !root.diffViewer.showMarkdownRichDiff) {
                    root.diffViewer.setShowMarkdownRichDiff(true);
                }
                root.jumpToNextChange();
            }
            onToggleFullWidthRequested: root.fullWidth = !root.fullWidth
            onZoomDeltaRequested: function(delta) {
                root.zoomScale = Math.max(0.8, Math.min(1.5, Math.round((root.zoomScale + delta) * 10) / 10));
            }
            onCopyWholeRequested: {
                if (root.diffViewer && root.diffViewer.markdownSource) {
                    root.clipboard.copy(root.diffViewer.markdownSource);
                    root.copiedWholeFile = true;
                    copyWholeTimer.restart();
                }
            }
        }

        // ==========================================
        // CONTEXTUAL NOTICE BANNER (Deleted / Partial)
        // ==========================================
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 32
            visible: root.diffViewer && root.diffViewer.markdownNotice && root.diffViewer.markdownNotice.length > 0
            color: theme.warningBg
            border.color: theme.warning
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 14
                spacing: 8

                FluxIcon {
                    name: "info"
                    size: 14
                    color: root.theme.warning
                }
                Text {
                    text: root.diffViewer ? root.diffViewer.markdownNotice : ""
                    color: theme.warningText
                    font.pixelSize: 11
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }
        }

        // ==========================================
        // MAIN BODY: OPTIONAL TOC SIDEBAR + DOCUMENT
        // ==========================================
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // TOC Sidebar
            MarkdownTocSidebar {
                visible: root.showToc
                Layout.preferredWidth: 235
                Layout.fillHeight: true
                diffViewer: root.diffViewer
                onBlockJumpRequested: function(blockIdx) {
                    root.jumpToBlock(blockIdx);
                }
            }

            // Rendered Markdown Document Area
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true

                Text {
                    anchors.centerIn: parent
                    visible: !root.diffViewer || !root.diffViewer.markdownBlocks || root.diffViewer.markdownBlocks.length === 0
                    text: qsTr("No Markdown content to display")
                    color: theme.textMuted
                    font.pixelSize: 13
                }

                ListView {
                    id: mdListView
                    SmoothWheelScroller {}
                    anchors.fill: parent
                    topMargin: 20
                    bottomMargin: 32
                    spacing: 10
                    clip: true
                    model: root.diffViewer ? root.diffViewer.markdownBlocks : null
                    boundsBehavior: Flickable.StopAtBounds
                    maximumFlickVelocity: 6000
                    flickDeceleration: 1000
                    ScrollBar.vertical: FluxScrollBar {
                    }

                    delegate: MarkdownBlockDelegate {
                        width: mdListView.width
                        theme: root.theme
                        clipboard: root.clipboard
                        showRichDiff: root.diffViewer ? root.diffViewer.showMarkdownRichDiff : true
                        fullWidth: root.fullWidth
                        zoomScale: root.zoomScale
                        monoFont: root.monoFont
                        highlightedBlockIndex: root.highlightedBlockIndex
                        onLinkActivatedRequested: function (url) { root.handleLink(url); }
                    }
                }
            }
        }
    }
}
