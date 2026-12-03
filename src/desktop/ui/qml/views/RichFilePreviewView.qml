import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Rectangle {
    id: root
    color: theme.canvas

    readonly property FluxTheme theme: Theme

    property var diffViewer: null
    property string monoFont: (typeof gfMonoFont !== "undefined" && gfMonoFont) ? gfMonoFont : "monospace"

    // Sub-tab: "preview" (visual / archive / font / info) vs "hex"
    property string activeTab: "preview"
    // Image comparison mode: "side", "swipe", "onion", "diff"
    property string imageMode: "side"
    // Image canvas backdrop: "checker-dark", "checker-light", "solid-dark", "solid-light"
    property string backdropMode: "checker-dark"
    // Image zoom: 0 means "Fit to view", > 0 means explicit scale factor (0.25 to 8.0)
    property real zoomFactor: 0
    // Font preview text
    property string fontSampleText: "The quick brown fox jumps over the lazy dog — 0123456789"

    readonly property bool hasViewer: root.diffViewer !== null
    readonly property string fileKind: hasViewer ? (root.diffViewer.fileKind || "binary") : "binary"
    readonly property bool hasOldImg: hasViewer && root.diffViewer.oldImageUrl && root.diffViewer.oldImageUrl.length > 0
    readonly property bool hasNewImg: hasViewer && root.diffViewer.newImageUrl && root.diffViewer.newImageUrl.length > 0
    readonly property bool hasDiffImg: hasViewer && root.diffViewer.diffImageUrl && root.diffViewer.diffImageUrl.length > 0
    readonly property bool hasBothImgs: hasOldImg && hasNewImg
    readonly property bool hasVisual: hasOldImg || hasNewImg
    readonly property bool hasArchive: hasViewer && root.diffViewer.archiveEntries && root.diffViewer.archiveEntries.length > 0
    readonly property bool hasFont: hasViewer && ((root.diffViewer.oldFontFamily && root.diffViewer.oldFontFamily.length > 0) ||
                                                  (root.diffViewer.newFontFamily && root.diffViewer.newFontFamily.length > 0))
    readonly property bool hasHex: hasViewer && root.diffViewer.hexRows && root.diffViewer.hexRows.length > 0

    // Reset transient interactive state when switching to a different file
    Connections {
        target: root.diffViewer
        function onDiffLoaded() {
            root.activeTab = "preview";
            root.zoomFactor = 0;
            if (imagePreview.item) {
                imagePreview.item.swipeRatio = 0.5;
                imagePreview.item.onionOpacity = 0.5;
            }
            if (archivePreview.item) {
                archivePreview.item.archiveFilterText = "";
                archivePreview.item.archiveOnlyChanged = false;
            }
            if (hexPreview.item) hexPreview.item.hexOnlyChanged = false;
            if (!root.hasBothImgs) {
                root.imageMode = "side";
            }
        }
    }

    function kindIconName(kind) {
        switch (kind) {
        case "image": return "file-image";
        case "pdf": return "file-text";
        case "archive": return "file-archive";
        case "font": return "file-font";
        case "audio": return "file-audio";
        case "video": return "file-video";
        case "database": return "file-database";
        case "executable": return "file-binary";
        case "document": return "file-text";
        default: return "file-binary";
        }
    }

    function stepZoom(multiplier) {
        const cur = root.zoomFactor <= 0 ? 1.0 : root.zoomFactor;
        const next = Math.max(0.25, Math.min(8.0, cur * multiplier));
        root.zoomFactor = Math.round(next * 100) / 100;
    }

    // Reusable font specimen preview card
    component FontSpecimenPane: Rectangle {
        id: specimenPane
        property string headerText: ""
        property color headerColor: theme.dangerText
        property string fontFamily: ""

        Layout.fillWidth: true
        Layout.fillHeight: true
        radius: 10
        color: theme.inputBg
        border.width: 1
        clip: true

        Flickable {
            anchors.fill: parent
            anchors.margins: 16
            contentHeight: specimenCol.implicitHeight
            ScrollBar.vertical: FluxScrollBar {}

            ColumnLayout {
                id: specimenCol
                width: parent.width
                spacing: 14
                Text {
                    text: specimenPane.headerText
                    color: specimenPane.headerColor
                    font.pixelSize: 11
                    font.bold: true
                }
                Text {
                    Layout.fillWidth: true; wrapMode: Text.Wrap; color: theme.textPrimary
                    font.family: specimenPane.fontFamily
                    font.pixelSize: 32; text: root.fontSampleText
                }
                Text {
                    Layout.fillWidth: true; wrapMode: Text.Wrap; color: theme.textSecondary
                    font.family: specimenPane.fontFamily
                    font.pixelSize: 20; text: root.fontSampleText
                }
                Text {
                    Layout.fillWidth: true; wrapMode: Text.Wrap; color: theme.textMuted
                    font.family: specimenPane.fontFamily
                    font.pixelSize: 14; text: "ABCDEFGHIJKLMNOPQRSTUVWXYZ\nabcdefghijklmnopqrstuvwxyz\n0123456789 !@#$%^&*()[]{}"
                }
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ==========================================================
        // 1. RICH PREVIEW TOOLBAR
        // ==========================================================
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 40
            color: theme.surface

            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: theme.borderSubtle
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 8

                // Format pill
                Rectangle {
                    implicitHeight: 22
                    implicitWidth: fmtRow.implicitWidth + 14
                    radius: 5
                    color: theme.surfaceElevated
                    border.color: theme.border
                    border.width: 1
                    Row {
                        id: fmtRow
                        anchors.centerIn: parent
                        spacing: 6
                        FluxIcon {
                            anchors.verticalCenter: parent.verticalCenter
                            theme: root.theme
                            name: root.kindIconName(root.fileKind)
                            size: 12
                            color: root.theme.textSecondary
                        }
                        Text {
                            id: fmtLabel
                            anchors.verticalCenter: parent.verticalCenter
                            text: root.hasViewer ? (root.diffViewer.formatDescription || qsTr("Binary file")) : ""
                            color: theme.textSecondary
                            font.pixelSize: 11
                            font.bold: true
                        }
                    }
                }

                // Size comparison summary
                Text {
                    visible: root.hasViewer && (root.diffViewer.hasOldBlob || root.diffViewer.hasNewBlob)
                    text: {
                        if (!root.diffViewer) return "";
                        const o = root.diffViewer.oldFileSizeText || "";
                        const n = root.diffViewer.newFileSizeText || "";
                        const d = root.diffViewer.fileSizeDeltaText || "";
                        if (o.length > 0 && n.length > 0) return o + " → " + n + (d.length > 0 ? ("  (" + d + ")") : "");
                        if (n.length > 0) return n;
                        return o;
                    }
                    color: theme.textMuted
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }

                // Pixel diff stat chip (for modified images)
                Rectangle {
                    visible: root.hasBothImgs && root.hasViewer
                    implicitHeight: 20
                    implicitWidth: pxDiffText.implicitWidth + 12
                    radius: 10
                    color: theme.dangerBg
                    border.color: theme.danger
                    border.width: 1
                    Text {
                        id: pxDiffText
                        anchors.centerIn: parent
                        text: root.hasViewer
                            ? (qsTr("%1% modified pixels").arg(root.diffViewer.imageDiffPercent.toFixed(root.diffViewer.imageDiffPercent < 1.0 ? 2 : 1)))
                            : ""
                        color: theme.dangerText
                        font.pixelSize: 10
                        font.bold: true
                    }
                }

                Item { Layout.fillWidth: true }

                // Image Comparison Mode Switcher (only when both Before & After images exist & on Preview tab)
                Rectangle {
                    visible: root.activeTab === "preview" && root.hasBothImgs
                    implicitHeight: 28
                    implicitWidth: imgModeRow.implicitWidth + 6
                    radius: 6
                    color: theme.inputBg
                    border.color: theme.borderSubtle
                    border.width: 1

                    RowLayout {
                        id: imgModeRow
                        anchors.centerIn: parent
                        spacing: 2

                        RichPreviewPillButton {
                            text: qsTr("Side by side")
                            active: root.imageMode === "side"
                            onClicked: root.imageMode = "side"
                        }
                        RichPreviewPillButton {
                            text: qsTr("Swipe")
                            active: root.imageMode === "swipe"
                            onClicked: root.imageMode = "swipe"
                        }
                        RichPreviewPillButton {
                            text: qsTr("Onion skin")
                            active: root.imageMode === "onion"
                            onClicked: root.imageMode = "onion"
                        }
                        RichPreviewPillButton {
                            visible: root.hasDiffImg
                            text: qsTr("Difference")
                            active: root.imageMode === "diff"
                            activeBg: theme.dangerBg
                            activeBorder: theme.danger
                            activeText: theme.dangerText
                            onClicked: root.imageMode = "diff"
                        }
                    }
                }

                // Backdrop + Zoom Controls (whenever visual preview is shown)
                RowLayout {
                    visible: root.activeTab === "preview" && root.hasVisual
                    spacing: 3

                    RichPreviewPillButton {
                        iconName: "grid"
                        text: root.backdropMode === "checker-dark" ? qsTr("Dark")
                            : (root.backdropMode === "checker-light" ? qsTr("Light")
                               : (root.backdropMode === "solid-dark" ? qsTr("Black") : qsTr("White")))
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Change transparency background")
                        onClicked: {
                            if (root.backdropMode === "checker-dark") root.backdropMode = "checker-light";
                            else if (root.backdropMode === "checker-light") root.backdropMode = "solid-dark";
                            else if (root.backdropMode === "solid-dark") root.backdropMode = "solid-light";
                            else root.backdropMode = "checker-dark";
                        }
                    }

                    RichPreviewPillButton {
                        iconName: "zoom-out"
                        onClicked: root.stepZoom(0.8)
                    }
                    RichPreviewPillButton {
                        text: root.zoomFactor <= 0 ? qsTr("Fit") : (Math.round(root.zoomFactor * 100) + "%")
                        active: root.zoomFactor > 0
                        onClicked: root.zoomFactor = (root.zoomFactor <= 0 ? 1.0 : 0)
                    }
                    RichPreviewPillButton {
                        iconName: "zoom-in"
                        onClicked: root.stepZoom(1.25)
                    }
                }

                // Preview vs Hex switch (for all non-SVG binary files that have hex rows)
                Rectangle {
                    visible: root.hasHex
                    implicitHeight: 28
                    implicitWidth: tabSwitchRow.implicitWidth + 6
                    radius: 6
                    color: theme.inputBg
                    border.color: theme.borderSubtle
                    border.width: 1

                    RowLayout {
                        id: tabSwitchRow
                        anchors.centerIn: parent
                        spacing: 2

                        RichPreviewPillButton {
                            text: root.hasVisual ? qsTr("Preview") : (root.hasArchive ? qsTr("Content") : (root.hasFont ? "Font" : qsTr("Details")))
                            active: root.activeTab === "preview"
                            onClicked: root.activeTab = "preview"
                        }
                        RichPreviewPillButton {
                            text: "Hex"
                            active: root.activeTab === "hex"
                            onClicked: root.activeTab = "hex"
                        }
                    }
                }

                // Open externally & reveal in folder
                RichPreviewPillButton {
                    // Executables and scripts are never handed to the shell (canOpenExternally)
                    visible: root.hasViewer && root.diffViewer.canOpenExternally
                        && (root.diffViewer.hasNewBlob || root.diffViewer.hasOldBlob)
                    iconName: "open-external"
                    text: qsTr("Open")
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Open with the system default application")
                    onClicked: {
                        if (!root.diffViewer) return;
                        root.diffViewer.openPreviewExternally(root.diffViewer.hasNewBlob ? "new" : "old");
                    }
                }

                RichPreviewPillButton {
                    visible: root.hasViewer && root.diffViewer.canRevealInFileManager
                    iconName: "folder-open"
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Open containing folder")
                    onClicked: if (root.diffViewer) root.diffViewer.revealInFileManager()
                }
            }
        }

        // Optional truncation / info notice banner
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: noticeText.implicitHeight + 12
            visible: root.hasViewer && root.diffViewer.previewNotice && root.diffViewer.previewNotice.length > 0
            color: theme.warningBg
            border.color: theme.warning
            border.width: 1

            FluxIcon {
                id: noticeIcon
                anchors.left: parent.left
                anchors.leftMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                name: "info"
                size: 14
                color: root.theme.warningText
            }

            Text {
                id: noticeText
                anchors.fill: parent
                anchors.leftMargin: 34
                anchors.rightMargin: 12
                verticalAlignment: Text.AlignVCenter
                text: root.hasViewer ? root.diffViewer.previewNotice : ""
                color: theme.warningText
                font.pixelSize: 11
                wrapMode: Text.Wrap
            }
        }

        // ==========================================================
        // 2. MAIN CONTENT STACK
        // ==========================================================
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            // Each view is created only while it is the one shown (Loader.active): the image view alone held
            // several decoded copies of the images and its canvases, also while the hex dump was on screen

            // A. VISUAL IMAGE / SVG / PDF-PAGE PREVIEW & DIFF
            Loader {
                id: imagePreview
                anchors.fill: parent
                active: root.activeTab === "preview" && root.hasVisual
                sourceComponent: Component {
                    ImageDiffPreview {
                        diffViewer: root.diffViewer
                        imageMode: root.imageMode
                        backdropMode: root.backdropMode
                        zoomFactor: root.zoomFactor
                        onZoomStepRequested: function(mult) { root.stepZoom(mult); }
                    }
                }
            }

            // B. ARCHIVE CONTENTS DIFF VIEW (ZIP, JAR, APK, DOCX...)
            Loader {
                id: archivePreview
                anchors.fill: parent
                anchors.margins: 16
                active: root.activeTab === "preview" && !root.hasVisual && root.hasArchive
                sourceComponent: Component {
                    ArchiveDiffView {
                        diffViewer: root.diffViewer
                        monoFont: root.monoFont
                    }
                }
            }

            // C. FONT SPECIMEN PREVIEW (TTF / OTF / TTC)
            Loader {
                anchors.fill: parent
                anchors.margins: 16
                active: root.activeTab === "preview" && !root.hasVisual && !root.hasArchive && root.hasFont
                sourceComponent: Component {
                    ColumnLayout {
                        spacing: 12

                        FluxTextField {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 34
                            text: root.fontSampleText
                            onTextChanged: root.fontSampleText = text
                            font.pixelSize: 12
                            placeholderText: qsTr("Font preview text...")
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 12

                            FontSpecimenPane {
                                visible: root.hasViewer && root.diffViewer.oldFontFamily && root.diffViewer.oldFontFamily.length > 0
                                border.color: theme.danger
                                headerText: qsTr("BEFORE — %1").arg((root.hasViewer ? root.diffViewer.oldFontFamily : ""))
                                headerColor: theme.dangerText
                                fontFamily: root.hasViewer ? root.diffViewer.oldFontFamily : ""
                            }

                            FontSpecimenPane {
                                visible: root.hasViewer && root.diffViewer.newFontFamily && root.diffViewer.newFontFamily.length > 0
                                border.color: theme.success
                                headerText: ((root.hasViewer && root.diffViewer.oldFontFamily.length > 0) ? qsTr("AFTER — ") : "FONT — ") +
                                            (root.hasViewer ? root.diffViewer.newFontFamily : "")
                                headerColor: theme.successText
                                fontFamily: root.hasViewer ? root.diffViewer.newFontFamily : ""
                            }
                        }
                    }
                }
            }

            // D. RICH METADATA INSPECTOR CARD (PDF, Audio, Video, DB, ELF, Binary)
            Loader {
                anchors.fill: parent
                active: root.activeTab === "preview" && !root.hasVisual && !root.hasArchive && !root.hasFont
                sourceComponent: Component {
                    BinaryMetadataView {
                        diffViewer: root.diffViewer
                        monoFont: root.monoFont
                        fileKindIconName: root.kindIconName(root.fileKind)
                        hasHex: root.hasHex
                        onSwitchToHexRequested: root.activeTab = "hex"
                    }
                }
            }

            // E. HEX & ASCII DUMP / DIFF VIEW
            Loader {
                id: hexPreview
                anchors.fill: parent
                anchors.margins: 12
                active: root.activeTab === "hex" && root.hasHex
                sourceComponent: Component {
                    HexDiffView {
                        diffViewer: root.diffViewer
                        monoFont: root.monoFont
                    }
                }
            }
        }
    }
}
