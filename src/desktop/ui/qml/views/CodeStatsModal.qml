import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

// Repository Code Statistics modal backed by CodeStatsViewModel (Tokei official plugin).
Dialog {
    id: root

    readonly property FluxTheme theme: Theme

    property var codeStatsVm: null
    property bool copiedFeedback: false

    signal openPluginSettingsRequested()

    function openForRepository(repoPath, repoName) {
        root.copiedFeedback = false;
        root.open();
        if (root.codeStatsVm) {
            root.codeStatsVm.analyzeRepository(repoPath, repoName);
        }
    }

    title: qsTr("Code Statistics")
    modal: true
    width: 820
    height: 600
    padding: 0
    anchors.centerIn: Overlay.overlay

    onClosed: {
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

    contentItem: Item {
        id: contentRoot
        implicitWidth: 820
        implicitHeight: 480

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 18
            spacing: 14

            // 1. Loading State
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: Boolean(root.codeStatsVm && root.codeStatsVm.isAnalyzing)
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
                    color: pageErrorColor
                    readonly property color pageErrorColor: root.theme.textPrimary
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
                        iconName: "refresh"
                        text: qsTr("Retry")
                        Layout.preferredHeight: 34
                        fontPixelSize: 12
                        onClicked: if (root.codeStatsVm) root.codeStatsVm.refresh()
                    }
                }

                Item { Layout.fillHeight: true }
            }

            // 3. Report Content
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: Boolean(root.codeStatsVm && !root.codeStatsVm.isAnalyzing && root.codeStatsVm.hasReport)
                spacing: 14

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
                            Layout.preferredHeight: 62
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
                                    text: Number(modelData.value).toLocaleString(Qt.locale(), "f", 0)
                                    color: modelData.accent
                                    font.pixelSize: 17
                                    font.bold: true
                                    font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                                }
                            }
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
                                    id: segRect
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
                                        .arg(Number(modelData.code).toLocaleString(Qt.locale(), "f", 0))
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

                // Filter & Sort Controls
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    FluxTextField {
                        Layout.fillWidth: true
                        placeholderText: qsTr("Filter languages...")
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

                                Text {
                                    Layout.fillWidth: true
                                    text: qsTr("Language")
                                    color: root.theme.textSecondary
                                    font.pixelSize: 11
                                    font.bold: true
                                }
                                Text {
                                    Layout.preferredWidth: 64
                                    horizontalAlignment: Text.AlignRight
                                    text: qsTr("Files")
                                    color: root.theme.textSecondary
                                    font.pixelSize: 11
                                    font.bold: true
                                }
                                Text {
                                    Layout.preferredWidth: 84
                                    horizontalAlignment: Text.AlignRight
                                    text: qsTr("Code")
                                    color: root.theme.textSecondary
                                    font.pixelSize: 11
                                    font.bold: true
                                }
                                Text {
                                    Layout.preferredWidth: 84
                                    horizontalAlignment: Text.AlignRight
                                    text: qsTr("Comments")
                                    color: root.theme.textSecondary
                                    font.pixelSize: 11
                                    font.bold: true
                                }
                                Text {
                                    Layout.preferredWidth: 74
                                    horizontalAlignment: Text.AlignRight
                                    text: qsTr("Blanks")
                                    color: root.theme.textSecondary
                                    font.pixelSize: 11
                                    font.bold: true
                                }
                                Text {
                                    Layout.preferredWidth: 84
                                    horizontalAlignment: Text.AlignRight
                                    text: qsTr("Total")
                                    color: root.theme.textSecondary
                                    font.pixelSize: 11
                                    font.bold: true
                                }
                                Text {
                                    Layout.preferredWidth: 60
                                    horizontalAlignment: Text.AlignRight
                                    text: "%"
                                    color: root.theme.textSecondary
                                    font.pixelSize: 11
                                    font.bold: true
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 1
                            color: root.theme.borderSubtle
                        }

                        ListView {
                            id: languageList
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            model: root.codeStatsVm ? root.codeStatsVm.languages : []
                            ScrollBar.vertical: FluxScrollBar {}

                            delegate: Rectangle {
                                required property int index
                                required property var modelData

                                width: languageList.width
                                height: 32
                                color: (index % 2 === 1) ? root.theme.surface : "transparent"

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
                                            text: modelData.language
                                            color: root.theme.textPrimary
                                            font.pixelSize: 12
                                            elide: Text.ElideRight
                                        }
                                    }

                                    Text {
                                        Layout.preferredWidth: 64
                                        horizontalAlignment: Text.AlignRight
                                        text: modelData.files
                                        color: root.theme.textSecondary
                                        font.pixelSize: 11
                                        font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                                    }
                                    Text {
                                        Layout.preferredWidth: 84
                                        horizontalAlignment: Text.AlignRight
                                        text: modelData.code
                                        color: root.theme.textPrimary
                                        font.pixelSize: 11
                                        font.bold: true
                                        font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                                    }
                                    Text {
                                        Layout.preferredWidth: 84
                                        horizontalAlignment: Text.AlignRight
                                        text: modelData.comments
                                        color: root.theme.textSecondary
                                        font.pixelSize: 11
                                        font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                                    }
                                    Text {
                                        Layout.preferredWidth: 74
                                        horizontalAlignment: Text.AlignRight
                                        text: modelData.blanks
                                        color: root.theme.textMuted
                                        font.pixelSize: 11
                                        font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                                    }
                                    Text {
                                        Layout.preferredWidth: 84
                                        horizontalAlignment: Text.AlignRight
                                        text: modelData.lines
                                        color: root.theme.textSecondary
                                        font.pixelSize: 11
                                        font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                                    }
                                    Text {
                                        Layout.preferredWidth: 60
                                        horizontalAlignment: Text.AlignRight
                                        text: Number(modelData.sharePercent).toFixed(1) + "%"
                                        color: root.theme.accentCyan
                                        font.pixelSize: 11
                                        font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                                    }
                                }
                            }
                        }
                    }

                    Text {
                        anchors.centerIn: parent
                        visible: languageList.count === 0
                        text: qsTr("No matching languages found.")
                        color: root.theme.textMuted
                        font.pixelSize: 12
                    }
                }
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
            iconName: root.copiedFeedback ? "check" : "copy"
            text: root.copiedFeedback ? qsTr("Copied") : qsTr("Copy Markdown")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            enabled: Boolean(root.codeStatsVm && root.codeStatsVm.hasReport)
            onClicked: {
                if (root.codeStatsVm && root.codeStatsVm.copySummaryAsMarkdown()) {
                    root.copiedFeedback = true;
                    copiedResetTimer.restart();
                }
            }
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
            font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
        }

        FluxActionButton {
            text: qsTr("Close")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            onClicked: root.close()
        }
    }
}
