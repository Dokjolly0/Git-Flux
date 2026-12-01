import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

// Step-by-step "how to fix it" card for a remote access problem (SSH key, host key, token...).
// `guide` is GitProfilesViewModel.troubleshootingGuide(); `logText` is the raw ssh/git output.
ColumnLayout {
    id: guideRoot
    readonly property FluxTheme theme: FluxTheme {}
    readonly property FluxClipboard clipboard: FluxClipboard {}

    property var guide: ({})
    property string host: ""
    property string logText: ""
    property bool showSummary: true
    property string feedback: ""
    property bool showLog: false
    property var profilesVm: null

    signal actionRequested(string action, string host)

    // A guide inside a hidden container gets no width (callers size it as container width - margin, so it goes
    // negative): wrapped texts then never settle and the layout loops ("Layout polish loop detected"). The steps
    // and the log only show once the guide is visible with a real width.
    readonly property bool hasRoom: visible && width > 0
    readonly property var shownGuide: hasRoom ? guide : ({})
    readonly property string shownLog: hasRoom ? logText : ""

    spacing: 8

    component SelectableText: TextEdit {
        readOnly: true
        selectByMouse: true
        selectByKeyboard: true
        persistentSelection: false
        wrapMode: TextEdit.Wrap
        textFormat: TextEdit.PlainText
        selectionColor: guideRoot.theme.selectionBg
        selectedTextColor: guideRoot.theme.selectionText
        color: guideRoot.theme.textSecondary
        font.pixelSize: 11
    }

    Timer {
        id: feedbackTimer
        interval: 2500
        onTriggered: guideRoot.feedback = ""
    }

    function showFeedback(msg) {
        guideRoot.feedback = msg || "";
        if (guideRoot.feedback.length > 0) feedbackTimer.restart();
    }

    function act(action) {
        guideRoot.actionRequested(action, guideRoot.host);
    }

    Text {
        visible: guideRoot.showSummary && (guideRoot.shownGuide.summary || "").length > 0
        text: guideRoot.shownGuide.summary || ""
        color: guideRoot.theme.textSecondary
        font.pixelSize: 11
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }

    Repeater {
        model: guideRoot.shownGuide.steps || []

        delegate: RowLayout {
            required property var modelData
            required property int index
            Layout.fillWidth: true
            spacing: 8

            Rectangle {
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: 20
                Layout.preferredHeight: 20
                radius: 10
                color: guideRoot.theme.infoBg
                Text {
                    anchors.centerIn: parent
                    text: index + 1
                    color: guideRoot.theme.infoText
                    font.pixelSize: 10
                    font.bold: true
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4

                Text {
                    text: modelData.title
                    color: guideRoot.theme.textPrimary
                    font.pixelSize: 12
                    font.bold: true
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }

                SelectableText {
                    visible: (modelData.detail || "").length > 0
                    text: modelData.detail || ""
                    color: guideRoot.theme.textMuted
                    Layout.fillWidth: true
                }

                // Copyable command / snippet
                Rectangle {
                    visible: (modelData.command || "").length > 0
                    Layout.fillWidth: true
                    implicitHeight: cmdRow.implicitHeight + 10
                    radius: 4
                    color: guideRoot.theme.canvas
                    border.color: guideRoot.theme.borderSubtle

                    RowLayout {
                        id: cmdRow
                        anchors.fill: parent
                        anchors.margins: 5
                        spacing: 6

                        SelectableText {
                            text: modelData.command || ""
                            font.family: "monospace"
                            color: guideRoot.theme.infoText
                            Layout.fillWidth: true
                        }

                        FluxActionButton {
                            variant: "guide"
                            Layout.preferredHeight: 24
                            text: qsTr("Copy")
                            Layout.alignment: Qt.AlignTop
                            onClicked: {
                                guideRoot.clipboard.copy(modelData.command);
                                guideRoot.showFeedback(qsTr("Command copied to the clipboard"));
                            }
                        }
                    }
                }

                RowLayout {
                    visible: (modelData.url || "").length > 0 || (modelData.action || "").length > 0
                    spacing: 6

                    FluxActionButton {
                        variant: "guide"
                        Layout.preferredHeight: 24
                        visible: (modelData.action || "").length > 0
                        text: modelData.actionLabel || ""
                        baseBorderColor: guideRoot.theme.accentTeal
                        textColor: guideRoot.theme.accentTeal
                        onClicked: guideRoot.act(modelData.action)
                    }

                    FluxActionButton {
                        variant: "guide"
                        Layout.preferredHeight: 24
                        visible: (modelData.url || "").length > 0
                        iconName: "open-external"
                        text: modelData.urlLabel || qsTr("Open")
                        onClicked: Qt.openUrlExternally(modelData.url)
                    }
                }
            }
        }
    }

    // Raw output, selectable and copyable
    RowLayout {
        visible: guideRoot.shownLog.length > 0
        spacing: 6

        FluxActionButton {
            variant: "guide"
            Layout.preferredHeight: 24
            text: guideRoot.showLog ? qsTr("Hide log") : qsTr("Show log")
            baseBorderColor: guideRoot.theme.textMuted
            textColor: guideRoot.theme.textMuted
            onClicked: guideRoot.showLog = !guideRoot.showLog
        }

        FluxActionButton {
            variant: "guide"
            Layout.preferredHeight: 24
            text: qsTr("Copy log")
            baseBorderColor: guideRoot.theme.textMuted
            textColor: guideRoot.theme.textMuted
            onClicked: {
                guideRoot.clipboard.copy(guideRoot.logText);
                guideRoot.showFeedback(qsTr("Log copied to the clipboard"));
            }
        }

        Text {
            visible: guideRoot.feedback.length > 0
            text: guideRoot.feedback
            color: guideRoot.theme.successText
            font.pixelSize: 11
        }
    }

    Text {
        visible: guideRoot.shownLog.length === 0 && guideRoot.feedback.length > 0
        text: guideRoot.feedback
        color: guideRoot.theme.successText
        font.pixelSize: 11
    }

    Rectangle {
        visible: guideRoot.showLog && guideRoot.shownLog.length > 0
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(logEdit.implicitHeight + 12, 140)
        radius: 4
        color: guideRoot.theme.canvas
        border.color: guideRoot.theme.borderSubtle

        Flickable {
            id: logFlick
            anchors.fill: parent
            anchors.margins: 6
            clip: true
            contentWidth: width
            contentHeight: logEdit.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: FluxScrollBar {}

            SelectableText {
                id: logEdit
                width: logFlick.width
                text: guideRoot.shownLog
                font.family: "monospace"
                color: guideRoot.theme.dangerText
            }
        }
    }
}
