import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import "../themes"

// Repository Code Statistics modal backed by CodeStatsViewModel (Tokei official plugin): languages, folders and
// files, the repository's exclusions in a side panel, and Markdown / CSV / JSON export.
Dialog {
    id: root

    readonly property FluxTheme theme: Theme
    readonly property FluxClipboard clipboard: FluxClipboard {}
    readonly property string monoFont: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"

    property var codeStatsVm: null
    property bool copiedFeedback: false
    property bool exclusionsOpen: false
    readonly property string viewMode: root.codeStatsVm ? root.codeStatsVm.viewMode : "languages"
    readonly property var pathModel: root.codeStatsVm ? root.codeStatsVm.pathModel : null

    signal openPluginSettingsRequested()

    function openForRepository(repoPath, repoName) {
        root.copiedFeedback = false;
        root.exclusionsOpen = false;
        root.open();
        if (root.codeStatsVm) {
            root.codeStatsVm.analyzeRepository(repoPath, repoName);
        }
    }

    function formatCount(value) {
        return Number(value).toLocaleString(Qt.locale(), "f", 0);
    }

    function showCopied() {
        root.copiedFeedback = true;
        copiedResetTimer.restart();
    }

    function openPathMenu(path, isDirectory) {
        pathMenu.targetPath = path;
        pathMenu.targetIsDirectory = isDirectory;
        pathMenu.popup();
    }

    title: qsTr("Code Statistics")
    modal: true
    width: 940
    height: 640
    padding: 0
    anchors.centerIn: Overlay.overlay

    onClosed: {
        root.exclusionsOpen = false;
        if (root.codeStatsVm && root.codeStatsVm.isAnalyzing) {
            root.codeStatsVm.cancel();
        }
    }

    Timer {
        id: copiedResetTimer
        interval: 1800
        repeat: false
        onTriggered: root.copiedFeedback = false
    }

    background: FluxModalBackground {}

    header: FluxModalHeader {
        iconName: "lang-code"
        titleText: root.codeStatsVm && root.codeStatsVm.repositoryName.length > 0
            ? qsTr("Code Statistics — %1").arg(root.codeStatsVm.repositoryName)
            : qsTr("Code Statistics")
        onCloseRequested: root.close()
    }

    component HeaderCell: Text {
        horizontalAlignment: Text.AlignRight
        color: root.theme.textSecondary
        font.pixelSize: 11
        font.bold: true
    }

    component NumberCell: Text {
        horizontalAlignment: Text.AlignRight
        color: root.theme.textSecondary
        font.pixelSize: 11
        font.family: root.monoFont
        elide: Text.ElideLeft
    }

    contentItem: Item {
        id: contentRoot
        implicitWidth: 940
        implicitHeight: 520

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 18
            spacing: 12

            // 1. Loading State (first analysis of the repository)
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: Boolean(root.codeStatsVm && root.codeStatsVm.isAnalyzing && !root.codeStatsVm.hasReport)
                spacing: 12

                Item { Layout.fillHeight: true }

                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 10

                    FluxIcon {
                        theme: root.theme
                        name: "loading"
                        size: 20
                        color: root.theme.accentCyan
                    }

                    Text {
                        text: qsTr("Analyzing repository with Tokei...")
                        color: root.theme.textPrimary
                        font.pixelSize: 13
                        font.bold: true
                    }
                }

                FluxActionButton {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Cancel")
                    Layout.preferredHeight: 32
                    fontPixelSize: 11
                    onClicked: if (root.codeStatsVm) root.codeStatsVm.cancel()
                }

                Item { Layout.fillHeight: true }
            }

            // 2. Error State
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: Boolean(root.codeStatsVm && !root.codeStatsVm.isAnalyzing && root.codeStatsVm.errorMessage.length > 0)
                spacing: 12

                Item { Layout.fillHeight: true }

                FluxIcon {
                    Layout.alignment: Qt.AlignHCenter
                    theme: root.theme
                    name: "warning"
                    size: 28
                    color: root.theme.warning
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.maximumWidth: 540
                    horizontalAlignment: Text.AlignHCenter
                    text: root.codeStatsVm ? root.codeStatsVm.errorMessage : ""
                    color: root.theme.textPrimary
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }

                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 10

                    FluxActionButton {
                        visible: Boolean(root.codeStatsVm && root.codeStatsVm.missingBinaryError)
                        iconName: "settings"
                        text: qsTr("Open Plugin Settings...")
                        Layout.preferredHeight: 34
                        fontPixelSize: 12
                        onClicked: {
                            root.close();
                            root.openPluginSettingsRequested();
                        }
                    }

                    FluxActionButton {
                        visible: Boolean(root.codeStatsVm && !root.codeStatsVm.missingBinaryError)
                        iconName: "eye-off"
                        text: qsTr("Exclusions...")
                        Layout.preferredHeight: 34
                        fontPixelSize: 12
                        onClicked: root.exclusionsOpen = true
                    }

                    FluxActionButton {
                        iconName: "refresh"
                        text: qsTr("Retry")
                        Layout.preferredHeight: 34
                        fontPixelSize: 12
                        onClicked: if (root.codeStatsVm) root.codeStatsVm.refresh()
                    }
                }

                Item { Layout.fillHeight: true }
            }

            // 3. Report Content (stays visible, dimmed, while a new analysis runs)
            ColumnLayout {
                objectName: "codeStatsReport"
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: Boolean(root.codeStatsVm && root.codeStatsVm.hasReport && root.codeStatsVm.errorMessage.length === 0)
                opacity: root.codeStatsVm && root.codeStatsVm.isAnalyzing ? 0.6 : 1.0
                spacing: 12

                Behavior on opacity { NumberAnimation { duration: root.theme.animFast } }

                // KPI Summary Cards
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    Repeater {
                        model: root.codeStatsVm ? [
                            { label: qsTr("Files"), value: root.codeStatsVm.totalFiles, accent: root.theme.accentCyan },
                            { label: qsTr("Code"), value: root.codeStatsVm.totalCode, accent: root.theme.success },
                            { label: qsTr("Comments"), value: root.codeStatsVm.totalComments, accent: root.theme.warning },
                            { label: qsTr("Blanks"), value: root.codeStatsVm.totalBlanks, accent: root.theme.textSecondary },
                            { label: qsTr("Total Lines"), value: root.codeStatsVm.totalLines, accent: root.theme.textPrimary }
                        ] : []

                        delegate: Rectangle {
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.preferredHeight: 58
                            radius: root.theme.radiusMd
                            color: root.theme.card
                            border.color: root.theme.borderSubtle
                            border.width: 1

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 2

                                Text {
                                    text: modelData.label
                                    color: root.theme.textMuted
                                    font.pixelSize: 10
                                    font.bold: true
                                    font.capitalization: Font.AllUppercase
                                }

                                Text {
                                    text: root.formatCount(modelData.value)
                                    color: modelData.accent
                                    font.pixelSize: 17
                                    font.bold: true
                                    font.family: root.monoFont
                                }
                            }
                        }
                    }
                }

                // Exclusions banner and report notes
                Rectangle {
                    objectName: "codeStatsExclusionBanner"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 34
                    radius: root.theme.radiusSm
                    color: root.theme.surfaceElevated
                    border.color: root.theme.borderSubtle
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 6
                        spacing: 8

                        FluxIcon {
                            theme: root.theme
                            name: root.codeStatsVm && root.codeStatsVm.outdated ? "warning" : "eye-off"
                            size: 14
                            color: root.codeStatsVm && root.codeStatsVm.outdated ? root.theme.warning
                                : (root.codeStatsVm && root.codeStatsVm.activeExclusionCount > 0
                                   ? root.theme.accentCyan : root.theme.textMuted)
                        }

                        Text {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            color: root.theme.textSecondary
                            font.pixelSize: 11
                            text: {
                                if (!root.codeStatsVm) return "";
                                const parts = [];
                                const count = root.codeStatsVm.activeExclusionCount;
                                parts.push(count === 0 ? qsTr("No exclusions")
                                           : (count === 1 ? qsTr("1 exclusion active") : qsTr("%1 exclusions active").arg(count)));
                                if (!root.codeStatsVm.respectIgnoreFiles) parts.push(qsTr("ignore files not honoured"));
                                else if (!root.codeStatsVm.respectVcsIgnore) parts.push(qsTr(".gitignore not honoured"));
                                if (root.codeStatsVm.hasEmbeddedCode)
                                    parts.push(root.codeStatsVm.includeEmbedded ? qsTr("embedded code included")
                                                                                : qsTr("embedded code left out"));
                                if (root.codeStatsVm.filesTruncated) parts.push(qsTr("file list partial"));
                                if (root.codeStatsVm.inaccurateLanguages.length > 0)
                                    parts.push(qsTr("approximate: %1").arg(root.codeStatsVm.inaccurateLanguages.join(", ")));
                                if (root.codeStatsVm.isAnalyzing) parts.push(qsTr("updating..."));
                                else if (root.codeStatsVm.outdated) parts.push(qsTr("files changed since this analysis: refresh"));
                                else if (root.codeStatsVm.fromCache) parts.push(qsTr("cached result"));
                                return parts.join("  •  ");
                            }
                        }

                        FluxActionButton {
                            objectName: "codeStatsManageExclusions"
                            text: qsTr("Manage...")
                            Layout.preferredHeight: 24
                            fontPixelSize: 11
                            onClicked: root.exclusionsOpen = true
                        }
                    }
                }

                // Language Distribution Bar + Legend
                ColumnLayout {
                    Layout.fillWidth: true
                    visible: Boolean(root.codeStatsVm && root.codeStatsVm.chartSegments.length > 0)
                    spacing: 8

                    Rectangle {
                        id: barFrame
                        Layout.fillWidth: true
                        height: 12
                        radius: 6
                        color: root.theme.surfaceElevated
                        clip: true

                        Row {
                            anchors.fill: parent
                            spacing: 1

                            Repeater {
                                model: root.codeStatsVm ? root.codeStatsVm.chartSegments : []

                                delegate: Rectangle {
                                    required property var modelData
                                    height: barFrame.height
                                    width: Math.max(4, (barFrame.width * modelData.sharePercent) / 100.0)
                                    color: modelData.color

                                    MouseArea {
                                        id: segHover
                                        anchors.fill: parent
                                        hoverEnabled: true
                                    }

                                    ToolTip.visible: segHover.containsMouse
                                    ToolTip.text: qsTr("%1: %2% (%3 lines of code)")
                                        .arg(modelData.language)
                                        .arg(Number(modelData.sharePercent).toFixed(1))
                                        .arg(root.formatCount(modelData.code))
                                }
                            }
                        }
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: 14

                        Repeater {
                            model: root.codeStatsVm ? root.codeStatsVm.chartSegments : []

                            delegate: Row {
                                required property var modelData
                                spacing: 5

                                Rectangle {
                                    width: 8
                                    height: 8
                                    radius: 4
                                    anchors.verticalCenter: parent.verticalCenter
                                    color: modelData.color
                                }

                                Text {
                                    text: modelData.language + " " + Number(modelData.sharePercent).toFixed(1) + "%"
                                    color: root.theme.textSecondary
                                    font.pixelSize: 11
                                }
                            }
                        }
                    }
                }

                // View, Filter & Sort Controls
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    FluxSegmentedControl {
                        objectName: "codeStatsViewMode"
                        options: [
                            { value: "languages", label: qsTr("Languages") },
                            { value: "folders", label: qsTr("Folders") },
                            { value: "files", label: qsTr("Files") }
                        ]
                        currentValue: root.viewMode
                        onActivated: function (value) {
                            if (root.codeStatsVm) root.codeStatsVm.setViewMode(value);
                        }
                    }

                    FluxTextField {
                        Layout.fillWidth: true
                        placeholderText: root.viewMode === "languages" ? qsTr("Filter languages...") : qsTr("Filter paths...")
                        text: root.codeStatsVm ? root.codeStatsVm.filterText : ""
                        onTextEdited: if (root.codeStatsVm) root.codeStatsVm.setFilterText(text)
                    }

                    FluxSegmentedControl {
                        options: [
                            { value: "code", label: qsTr("Code") },
                            { value: "lines", label: qsTr("Lines") },
                            { value: "files", label: qsTr("Files") },
                            { value: "name", label: qsTr("Name") }
                        ]
                        currentValue: root.codeStatsVm ? root.codeStatsVm.sortBy : "code"
                        onActivated: function (value) {
                            if (root.codeStatsVm) root.codeStatsVm.setSortBy(value);
                        }
                    }
                }

                // Language filter of the folder and file views
                RowLayout {
                    Layout.fillWidth: true
                    visible: Boolean(root.codeStatsVm && root.viewMode !== "languages"
                                     && root.codeStatsVm.languageFilter.length > 0)
                    spacing: 8

                    Text {
                        text: qsTr("Only %1 files").arg(root.codeStatsVm ? root.codeStatsVm.languageFilter : "")
                        color: root.theme.textSecondary
                        font.pixelSize: 11
                    }

                    FluxActionButton {
                        iconName: "close"
                        text: qsTr("Show all")
                        Layout.preferredHeight: 22
                        fontPixelSize: 10
                        onClicked: if (root.codeStatsVm) root.codeStatsVm.setLanguageFilter("")
                    }

                    Item { Layout.fillWidth: true }

                    FluxActionButton {
                        visible: root.viewMode === "folders"
                        text: qsTr("Collapse all")
                        Layout.preferredHeight: 22
                        fontPixelSize: 10
                        onClicked: if (root.pathModel) root.pathModel.collapseAll()
                    }
                }

                // Table Container
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: root.theme.radiusMd
                    color: root.theme.card
                    border.color: root.theme.borderSubtle
                    border.width: 1
                    clip: true

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0

                        // Header Row
                        Rectangle {
                            Layout.fillWidth: true
                            height: 32
                            color: root.theme.surfaceElevated

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 16
                                spacing: 8

                                HeaderCell {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignLeft
                                    text: root.viewMode === "languages" ? qsTr("Language")
                                        : (root.viewMode === "folders" ? qsTr("Folder / File") : qsTr("File"))
                                }
                                HeaderCell { Layout.preferredWidth: 64; text: qsTr("Files") }
                                HeaderCell { Layout.preferredWidth: 84; text: qsTr("Code") }
                                HeaderCell { Layout.preferredWidth: 84; text: qsTr("Comments") }
                                HeaderCell { Layout.preferredWidth: 74; text: qsTr("Blanks") }
                                HeaderCell { Layout.preferredWidth: 84; text: qsTr("Total") }
                                HeaderCell { Layout.preferredWidth: 60; text: "%" }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: root.theme.borderSubtle
                        }

                        // Languages
                        ListView {
                            id: languageList
                            objectName: "codeStatsLanguageList"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            visible: root.viewMode === "languages"
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            model: root.codeStatsVm ? root.codeStatsVm.languages : []
                            ScrollBar.vertical: FluxScrollBar {}

                            delegate: Rectangle {
                                id: languageRow
                                required property int index
                                required property var modelData

                                width: languageList.width
                                height: 32
                                color: languageHover.containsMouse ? root.theme.cardHover
                                    : ((index % 2 === 1) ? root.theme.surface : "transparent")

                                MouseArea {
                                    id: languageHover
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: if (root.codeStatsVm) root.codeStatsVm.showLanguageFiles(languageRow.modelData.language)
                                }

                                ToolTip.visible: languageHover.containsMouse
                                ToolTip.delay: 600
                                ToolTip.text: {
                                    let tip = qsTr("Show the %1 files").arg(modelData.language);
                                    if (modelData.embeddedCode > 0)
                                        tip += "\n" + qsTr("%1 lines of code embedded in other files")
                                            .arg(root.formatCount(modelData.embeddedCode));
                                    if (modelData.inaccurate) tip += "\n" + qsTr("Tokei could only approximate this language.");
                                    return tip;
                                }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 16
                                    spacing: 8

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 8

                                        Rectangle {
                                            width: 8
                                            height: 8
                                            radius: 4
                                            color: modelData.color
                                        }

                                        Text {
                                            Layout.fillWidth: true
                                            text: modelData.language + (modelData.inaccurate ? " ~" : "")
                                            color: root.theme.textPrimary
                                            font.pixelSize: 12
                                            elide: Text.ElideRight
                                        }
                                    }

                                    NumberCell { Layout.preferredWidth: 64; text: root.formatCount(modelData.files) }
                                    NumberCell {
                                        Layout.preferredWidth: 84
                                        text: root.formatCount(modelData.code)
                                        color: root.theme.textPrimary
                                        font.bold: true
                                    }
                                    NumberCell { Layout.preferredWidth: 84; text: root.formatCount(modelData.comments) }
                                    NumberCell {
                                        Layout.preferredWidth: 74
                                        text: root.formatCount(modelData.blanks)
                                        color: root.theme.textMuted
                                    }
                                    NumberCell { Layout.preferredWidth: 84; text: root.formatCount(modelData.lines) }
                                    NumberCell {
                                        Layout.preferredWidth: 60
                                        text: Number(modelData.sharePercent).toFixed(1) + "%"
                                        color: root.theme.accentCyan
                                    }
                                }
                            }
                        }

                        // Folders and files
                        ListView {
                            id: pathList
                            objectName: "codeStatsPathList"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            visible: root.viewMode !== "languages"
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            model: root.pathModel
                            reuseItems: true
                            ScrollBar.vertical: FluxScrollBar {}

                            delegate: Rectangle {
                                id: pathRow
                                required property int index
                                required property string name
                                required property string path
                                required property int depth
                                required property bool isDirectory
                                required property bool expanded
                                required property var files
                                required property var code
                                required property var comments
                                required property var blanks
                                required property var lines
                                required property real sharePercent
                                required property string language
                                required property string languageColor

                                width: pathList.width
                                height: 30
                                color: pathHover.containsMouse ? root.theme.cardHover
                                    : ((index % 2 === 1) ? root.theme.surface : "transparent")

                                MouseArea {
                                    id: pathHover
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                                    onClicked: function (mouse) {
                                        if (mouse.button === Qt.RightButton) {
                                            root.openPathMenu(pathRow.path, pathRow.isDirectory);
                                        } else if (pathRow.isDirectory && root.pathModel) {
                                            root.pathModel.toggleExpanded(pathRow.index);
                                        }
                                    }
                                }

                                ToolTip.visible: pathHover.containsMouse && !pathRow.isDirectory
                                ToolTip.delay: 600
                                ToolTip.text: pathRow.path + (pathRow.language.length > 0 ? "  (" + pathRow.language + ")" : "")

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 8 + pathRow.depth * 16
                                    anchors.rightMargin: 16
                                    spacing: 6

                                    FluxIcon {
                                        theme: root.theme
                                        name: pathRow.expanded ? "chevron-down" : "chevron-right"
                                        size: 12
                                        color: root.theme.textMuted
                                        opacity: pathRow.isDirectory ? 1 : 0
                                    }

                                    FluxIcon {
                                        theme: root.theme
                                        name: pathRow.isDirectory ? (pathRow.expanded ? "folder-open" : "folder") : "file-code"
                                        size: 14
                                        color: pathRow.isDirectory ? root.theme.accentCyan : pathRow.languageColor
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: root.viewMode === "files" ? pathRow.path : pathRow.name
                                        color: root.theme.textPrimary
                                        font.pixelSize: 12
                                        elide: root.viewMode === "files" ? Text.ElideLeft : Text.ElideRight
                                    }

                                    FluxActionButton {
                                        iconName: "eye-off"
                                        Layout.preferredWidth: 22
                                        Layout.preferredHeight: 22
                                        visible: pathHover.containsMouse || hovered
                                        tooltipText: pathRow.isDirectory ? qsTr("Exclude this folder") : qsTr("Exclude this file")
                                        onClicked: if (root.codeStatsVm) root.codeStatsVm.excludePath(pathRow.path, pathRow.isDirectory)
                                    }

                                    NumberCell { Layout.preferredWidth: 64; text: root.formatCount(pathRow.files) }
                                    NumberCell {
                                        Layout.preferredWidth: 84
                                        text: root.formatCount(pathRow.code)
                                        color: root.theme.textPrimary
                                        font.bold: true
                                    }
                                    NumberCell { Layout.preferredWidth: 84; text: root.formatCount(pathRow.comments) }
                                    NumberCell {
                                        Layout.preferredWidth: 74
                                        text: root.formatCount(pathRow.blanks)
                                        color: root.theme.textMuted
                                    }
                                    NumberCell { Layout.preferredWidth: 84; text: root.formatCount(pathRow.lines) }
                                    NumberCell {
                                        Layout.preferredWidth: 60
                                        text: Number(pathRow.sharePercent).toFixed(1) + "%"
                                        color: root.theme.accentCyan
                                    }
                                }
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            Layout.margins: 8
                            visible: Boolean(root.viewMode === "files" && root.pathModel && root.pathModel.hiddenFileCount > 0)
                            text: qsTr("%1 smaller files not shown: filter to find them.")
                                .arg(root.pathModel ? root.formatCount(root.pathModel.hiddenFileCount) : "0")
                            color: root.theme.textMuted
                            font.pixelSize: 11
                        }
                    }

                    Text {
                        anchors.centerIn: parent
                        visible: root.viewMode === "languages" ? languageList.count === 0 : pathList.count === 0
                        text: root.viewMode === "languages" ? qsTr("No matching languages found.")
                            : qsTr("No matching files found.")
                        color: root.theme.textMuted
                        font.pixelSize: 12
                    }
                }
            }
        }

        // Exclusions side panel
        MouseArea {
            anchors.fill: parent
            visible: root.exclusionsOpen
            onClicked: root.exclusionsOpen = false

            Rectangle {
                anchors.fill: parent
                color: "#000000"
                opacity: 0.25
            }
        }

        Rectangle {
            id: exclusionsPanel
            objectName: "codeStatsExclusionsPanel"
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: 360
            x: root.exclusionsOpen ? parent.width - width : parent.width
            visible: x < parent.width
            color: root.theme.surfaceElevated
            border.color: root.theme.borderSubtle
            border.width: 1

            Behavior on x { NumberAnimation { duration: root.theme.animFast; easing.type: Easing.OutCubic } }

            // Swallow clicks so they do not close the panel.
            MouseArea { anchors.fill: parent }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 14
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true

                    Text {
                        Layout.fillWidth: true
                        text: qsTr("Exclusions")
                        color: root.theme.textPrimary
                        font.pixelSize: 14
                        font.bold: true
                    }

                    FluxActionButton {
                        iconName: "close"
                        Layout.preferredWidth: 26
                        Layout.preferredHeight: 26
                        tooltipText: qsTr("Close")
                        onClicked: root.exclusionsOpen = false
                    }
                }

                ScrollView {
                    id: exclusionsScroll
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    contentWidth: availableWidth
                    ScrollBar.vertical: FluxScrollBar {}

                    ColumnLayout {
                        width: exclusionsScroll.availableWidth
                        spacing: 10

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("This repository")
                            color: root.theme.textMuted
                            font.pixelSize: 10
                            font.bold: true
                            font.capitalization: Font.AllUppercase
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            FluxTextField {
                                id: patternField
                                objectName: "codeStatsPatternField"
                                Layout.fillWidth: true
                                placeholderText: qsTr("e.g. vendor/, /docs/, *.min.js")
                                onAccepted: addPatternButton.clicked()
                            }

                            FluxActionButton {
                                id: addPatternButton
                                objectName: "codeStatsAddPattern"
                                iconName: "add"
                                text: qsTr("Add")
                                Layout.preferredHeight: 30
                                fontPixelSize: 11
                                enabled: patternField.text.trim().length > 0
                                onClicked: {
                                    if (root.codeStatsVm && root.codeStatsVm.addExcludePattern(patternField.text))
                                        patternField.text = "";
                                }
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: qsTr("Patterns follow the .gitignore rules from the repository root: build/ leaves out every folder named build, /build/ only the top one.")
                            color: root.theme.textMuted
                            font.pixelSize: 10
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 6

                            Repeater {
                                objectName: "codeStatsPatternChipRepeater"
                                model: root.codeStatsVm ? root.codeStatsVm.repositoryExcludePatterns : []

                                delegate: Rectangle {
                                    id: chip
                                    required property string modelData
                                    height: 24
                                    width: chipRow.implicitWidth + 14
                                    radius: 12
                                    color: root.theme.card
                                    border.color: root.theme.borderSubtle
                                    border.width: 1

                                    Row {
                                        id: chipRow
                                        anchors.verticalCenter: parent.verticalCenter
                                        x: 9
                                        spacing: 4

                                        Text {
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: chip.modelData
                                            color: root.theme.textPrimary
                                            font.pixelSize: 11
                                            font.family: root.monoFont
                                        }

                                        FluxIcon {
                                            anchors.verticalCenter: parent.verticalCenter
                                            theme: root.theme
                                            name: "close"
                                            size: 11
                                            color: chipClose.containsMouse ? root.theme.textPrimary : root.theme.textMuted

                                            MouseArea {
                                                id: chipClose
                                                anchors.fill: parent
                                                anchors.margins: -4
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: if (root.codeStatsVm) root.codeStatsVm.removeExcludePattern(chip.modelData)
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            visible: Boolean(root.codeStatsVm && root.codeStatsVm.repositoryExcludePatterns.length === 0)
                            text: qsTr("No patterns for this repository. Right-click a folder or a file to exclude it.")
                            wrapMode: Text.WordWrap
                            color: root.theme.textMuted
                            font.pixelSize: 11
                        }

                        Text {
                            Layout.fillWidth: true
                            visible: Boolean(root.codeStatsVm && root.codeStatsVm.settingsError.length > 0)
                            text: root.codeStatsVm ? root.codeStatsVm.settingsError : ""
                            wrapMode: Text.WordWrap
                            color: root.theme.dangerText
                            font.pixelSize: 11
                        }

                        Text {
                            Layout.fillWidth: true
                            Layout.topMargin: 4
                            text: qsTr("Presets")
                            color: root.theme.textMuted
                            font.pixelSize: 10
                            font.bold: true
                            font.capitalization: Font.AllUppercase
                        }

                        Repeater {
                            model: root.codeStatsVm ? root.codeStatsVm.exclusionPresets : []

                            delegate: FluxCheckBox {
                                required property var modelData
                                Layout.fillWidth: true
                                text: modelData.name
                                checked: modelData.active
                                ToolTip.visible: hovered
                                ToolTip.delay: 500
                                ToolTip.text: modelData.patterns.join("  ")
                                onToggled: if (root.codeStatsVm) root.codeStatsVm.togglePreset(modelData.id)
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            Layout.topMargin: 4
                            text: qsTr("All repositories")
                            color: root.theme.textMuted
                            font.pixelSize: 10
                            font.bold: true
                            font.capitalization: Font.AllUppercase
                        }

                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: root.codeStatsVm && root.codeStatsVm.globalExcludePatterns.length > 0
                                ? root.codeStatsVm.globalExcludePatterns.join(", ")
                                : qsTr("None")
                            color: root.theme.textSecondary
                            font.pixelSize: 11
                            font.family: root.monoFont
                        }

                        FluxActionButton {
                            iconName: "settings"
                            text: qsTr("Edit in Settings...")
                            Layout.preferredHeight: 26
                            fontPixelSize: 11
                            onClicked: {
                                root.close();
                                root.openPluginSettingsRequested();
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            Layout.topMargin: 4
                            text: qsTr("Ignore files")
                            color: root.theme.textMuted
                            font.pixelSize: 10
                            font.bold: true
                            font.capitalization: Font.AllUppercase
                        }

                        FluxCheckBox {
                            Layout.fillWidth: true
                            text: qsTr("Honour .gitignore, .ignore and .tokeignore")
                            checked: Boolean(root.codeStatsVm && root.codeStatsVm.respectIgnoreFiles)
                            onToggled: if (root.codeStatsVm) root.codeStatsVm.setRespectIgnoreFiles(checked)
                        }

                        FluxCheckBox {
                            Layout.fillWidth: true
                            Layout.leftMargin: 20
                            text: qsTr("Honour .gitignore")
                            enabled: Boolean(root.codeStatsVm && root.codeStatsVm.respectIgnoreFiles)
                            checked: Boolean(root.codeStatsVm && root.codeStatsVm.respectIgnoreFiles
                                             && root.codeStatsVm.respectVcsIgnore)
                            onToggled: if (root.codeStatsVm) root.codeStatsVm.setRespectVcsIgnore(checked)
                        }

                        Text {
                            Layout.fillWidth: true
                            Layout.topMargin: 4
                            text: qsTr("Embedded code")
                            color: root.theme.textMuted
                            font.pixelSize: 10
                            font.bold: true
                            font.capitalization: Font.AllUppercase
                        }

                        FluxCheckBox {
                            objectName: "codeStatsIncludeEmbedded"
                            Layout.fillWidth: true
                            text: qsTr("Count code embedded in other files (e.g. code blocks in Markdown)")
                            checked: Boolean(root.codeStatsVm && root.codeStatsVm.includeEmbedded)
                            onToggled: if (root.codeStatsVm) root.codeStatsVm.setIncludeEmbedded(checked)
                        }
                    }
                }
            }
        }
    }

    FluxMenu {
        id: pathMenu
        property string targetPath: ""
        property bool targetIsDirectory: false

        FluxMenuItem {
            iconName: "eye-off"
            text: pathMenu.targetIsDirectory ? qsTr("Exclude this folder") : qsTr("Exclude this file")
            font.pixelSize: 11
            onClicked: if (root.codeStatsVm) root.codeStatsVm.excludePath(pathMenu.targetPath, pathMenu.targetIsDirectory)
        }

        FluxMenuItem {
            iconName: "copy"
            text: qsTr("Copy path")
            font.pixelSize: 11
            onClicked: root.clipboard.copy(pathMenu.targetPath)
        }
    }

    FluxMenu {
        id: exportMenu

        FluxMenuItem {
            text: qsTr("Copy as Markdown")
            iconName: "copy"
            font.pixelSize: 11
            onClicked: if (root.codeStatsVm && root.codeStatsVm.copySummaryAsMarkdown()) root.showCopied()
        }
        FluxMenuItem {
            text: qsTr("Copy as CSV")
            iconName: "copy"
            font.pixelSize: 11
            onClicked: if (root.codeStatsVm && root.codeStatsVm.copySummaryAsCsv()) root.showCopied()
        }
        FluxMenuItem {
            text: qsTr("Copy as JSON")
            iconName: "copy"
            font.pixelSize: 11
            onClicked: if (root.codeStatsVm && root.codeStatsVm.copySummaryAsJson()) root.showCopied()
        }
        FluxMenuSeparator {}
        FluxMenuItem {
            text: qsTr("Save as Markdown...")
            iconName: "save"
            font.pixelSize: 11
            onClicked: exportDialog.openFor("markdown")
        }
        FluxMenuItem {
            text: qsTr("Save as CSV...")
            iconName: "save"
            font.pixelSize: 11
            onClicked: exportDialog.openFor("csv")
        }
        FluxMenuItem {
            text: qsTr("Save as JSON (with every file)...")
            iconName: "save"
            font.pixelSize: 11
            onClicked: exportDialog.openFor("json")
        }
    }

    FileDialog {
        id: exportDialog
        property string format: "markdown"

        function openFor(fmt) {
            exportDialog.format = fmt;
            exportDialog.defaultSuffix = fmt === "csv" ? "csv" : (fmt === "json" ? "json" : "md");
            exportDialog.nameFilters = fmt === "csv" ? [qsTr("CSV files (*.csv)")]
                : (fmt === "json" ? [qsTr("JSON files (*.json)")] : [qsTr("Markdown files (*.md)")]);
            if (root.codeStatsVm) {
                exportDialog.selectedFile = root.codeStatsVm.suggestedExportFileName(fmt);
            }
            exportDialog.open();
        }

        title: qsTr("Save Code Statistics")
        fileMode: FileDialog.SaveFile
        onAccepted: {
            if (root.codeStatsVm && root.codeStatsVm.saveExport(selectedFile, exportDialog.format)) {
                root.showCopied();
            }
        }
    }

    footer: FluxModalFooter {
        footerHeight: 54
        horizontalMargin: 18

        FluxActionButton {
            iconName: "refresh"
            text: qsTr("Refresh")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            enabled: Boolean(root.codeStatsVm && !root.codeStatsVm.isAnalyzing)
            onClicked: if (root.codeStatsVm) root.codeStatsVm.refresh()
        }

        FluxActionButton {
            id: exportButton
            objectName: "codeStatsExportButton"
            iconName: root.copiedFeedback ? "check" : "download"
            text: root.copiedFeedback ? qsTr("Done") : qsTr("Export")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            enabled: Boolean(root.codeStatsVm && root.codeStatsVm.hasReport)
            onClicked: exportMenu.popup(exportButton, 0, -exportMenu.implicitHeight - 4)
        }

        FluxActionButton {
            objectName: "codeStatsExclusionsButton"
            iconName: "eye-off"
            text: root.codeStatsVm && root.codeStatsVm.activeExclusionCount > 0
                ? qsTr("Exclusions (%1)").arg(root.codeStatsVm.activeExclusionCount)
                : qsTr("Exclusions")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            enabled: Boolean(root.codeStatsVm && root.codeStatsVm.repositoryPath.length > 0)
            onClicked: root.exclusionsOpen = !root.exclusionsOpen
        }

        Item { Layout.fillWidth: true }

        Text {
            visible: Boolean(root.codeStatsVm && root.codeStatsVm.hasReport)
            text: {
                if (!root.codeStatsVm || !root.codeStatsVm.hasReport) return "";
                const ver = root.codeStatsVm.providerVersion.length > 0
                    ? ("Tokei v" + root.codeStatsVm.providerVersion)
                    : "Tokei";
                return qsTr("%1 • %2 ms").arg(ver).arg(root.codeStatsVm.elapsedMs);
            }
            color: root.theme.textMuted
            font.pixelSize: 11
            font.family: root.monoFont
        }

        FluxActionButton {
            text: qsTr("Close")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            onClicked: root.close()
        }
    }
}
