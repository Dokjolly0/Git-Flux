import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../themes"

ColumnLayout {
    id: statusPane

    required property FluxTheme theme
    required property FluxClipboard clipboard
    property var effectiveHubVm: null
    property var profilesVm: null
    property bool modalVisible: false
    property var guideActionHandler: null

    spacing: 10

    component SelectableText: TextEdit {
        readOnly: true
        selectByMouse: true
        selectByKeyboard: true
        persistentSelection: false
        wrapMode: TextEdit.Wrap
        textFormat: TextEdit.PlainText
        selectionColor: statusPane.theme.selectionBg
        selectedTextColor: statusPane.theme.selectionText
        color: statusPane.theme.textSecondary
        font.pixelSize: 11
    }

    component GuideButton: Button {
        id: guideBtn
        property color accent: statusPane.theme.accentCyan
        Layout.preferredHeight: 24
        leftPadding: 10
        rightPadding: 10
        hoverEnabled: true
        contentItem: Text {
            text: guideBtn.text
            color: guideBtn.hovered ? statusPane.theme.textPrimary : guideBtn.accent
            font.pixelSize: 11
            font.bold: true
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 4
            color: guideBtn.hovered ? statusPane.theme.infoBg : statusPane.theme.inputBg
            border.color: guideBtn.accent
            border.width: 1
        }
    }

    // Progress Indicator with Real-Time Percentage
    Rectangle {
        Layout.fillWidth: true
        visible: Boolean(statusPane.effectiveHubVm && statusPane.effectiveHubVm.isCloning)
        color: statusPane.theme.infoBg
        radius: 8
        border.color: statusPane.theme.info
        border.width: 1
        implicitHeight: progressCol.implicitHeight + 24

        ColumnLayout {
            id: progressCol
            anchors.fill: parent
            anchors.margins: 12
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    text: "⬇ Clonazione repository in corso..."
                    color: statusPane.theme.textPrimary
                    font.pixelSize: 12
                    font.bold: true
                    Layout.fillWidth: true
                }

                Text {
                    visible: Boolean(statusPane.effectiveHubVm && statusPane.effectiveHubVm.cloneProgressPercent > 0)
                    text: statusPane.effectiveHubVm ? (statusPane.effectiveHubVm.cloneProgressPercent + "%") : ""
                    color: statusPane.theme.accentCyan
                    font.pixelSize: 13
                    font.bold: true
                }
            }

            ProgressBar {
                id: cloneProgressBar
                Layout.fillWidth: true
                Layout.preferredHeight: 8
                from: 0
                to: 100
                value: (statusPane.effectiveHubVm && statusPane.effectiveHubVm.cloneProgressPercent > 0)
                    ? statusPane.effectiveHubVm.cloneProgressPercent
                    : 0
                indeterminate: Boolean(statusPane.effectiveHubVm && statusPane.effectiveHubVm.cloneProgressPercent <= 0)
                background: Rectangle {
                    implicitHeight: 8
                    color: statusPane.theme.borderSubtle
                    radius: 4
                }
                contentItem: Item {
                    implicitHeight: 8
                    clip: true
                    Rectangle {
                        width: cloneProgressBar.indeterminate
                            ? parent.width * 0.35
                            : Math.max(8, parent.width * cloneProgressBar.visualPosition)
                        height: parent.height
                        radius: 4
                        x: cloneProgressBar.indeterminate ? indetAnim.animX : 0
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0.0; color: statusPane.theme.accentBlue }
                            GradientStop { position: 1.0; color: statusPane.theme.accentCyan }
                        }
                    }

                    NumberAnimation {
                        id: indetAnim
                        property real animX: 0
                        target: indetAnim
                        property: "animX"
                        from: -cloneProgressBar.width * 0.35
                        to: cloneProgressBar.width
                        duration: 1200
                        loops: Animation.Infinite
                        running: cloneProgressBar.indeterminate && statusPane.modalVisible
                    }
                }
            }

            SelectableText {
                text: statusPane.effectiveHubVm ? statusPane.effectiveHubVm.cloneStatusMessage : ""
                color: statusPane.theme.textMuted
                font.pixelSize: 11
                font.family: "monospace"
                wrapMode: TextEdit.NoWrap
                clip: true
                Layout.fillWidth: true
            }
        }
    }

    // Error Banner
    Rectangle {
        id: errorBanner
        Layout.fillWidth: true
        visible: Boolean(statusPane.effectiveHubVm && statusPane.effectiveHubVm.lastError.length > 0 && !statusPane.effectiveHubVm.isCloning)
        color: statusPane.theme.dangerBg
        radius: 6
        border.color: statusPane.theme.danger
        border.width: 1
        implicitHeight: errorCol.implicitHeight + 16

        readonly property string issue: statusPane.effectiveHubVm ? statusPane.effectiveHubVm.cloneIssue : ""
        readonly property string rawLog: statusPane.effectiveHubVm ? statusPane.effectiveHubVm.cloneErrorLog : ""

        ColumnLayout {
            id: errorCol
            anchors.fill: parent
            anchors.margins: 8
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                SelectableText {
                    id: errorText
                    Layout.fillWidth: true
                    text: statusPane.effectiveHubVm ? statusPane.effectiveHubVm.lastError : ""
                    color: statusPane.theme.dangerText
                    font.pixelSize: 12
                    font.bold: errorBanner.issue.length > 0
                }

                GuideButton {
                    visible: errorBanner.issue.length === 0
                    Layout.alignment: Qt.AlignTop
                    text: "Copia"
                    accent: statusPane.theme.dangerText
                    onClicked: statusPane.clipboard.copy(
                        errorBanner.rawLog.length > 0 ? errorBanner.rawLog : errorText.text)
                }
            }

            Flickable {
                id: cloneGuideFlick
                visible: errorBanner.issue.length > 0
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(cloneGuide.implicitHeight, 280)
                clip: true
                contentWidth: width
                contentHeight: cloneGuide.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: FluxScrollBar {}

                RemoteAccessGuide {
                    id: cloneGuide
                    width: cloneGuideFlick.width - 10
                    profilesVm: statusPane.profilesVm
                    actionHandler: statusPane.guideActionHandler
                    host: statusPane.effectiveHubVm ? statusPane.effectiveHubVm.cloneIssueHost : ""
                    guide: (statusPane.profilesVm && errorBanner.issue.length > 0)
                        ? statusPane.profilesVm.troubleshootingGuide(errorBanner.issue, host) : ({})
                    logText: errorBanner.rawLog
                    showLog: true
                }
            }
        }
    }
}
