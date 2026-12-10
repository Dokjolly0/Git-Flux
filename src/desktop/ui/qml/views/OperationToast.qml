import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

// Floating operation notice: drawn over the content, never part of a layout, so showing or
// hiding it moves nothing. Errors stay until closed (their text is read and often copied);
// successes and notices close by themselves.
Rectangle {
    id: root

    readonly property FluxTheme theme: Theme
    readonly property FluxClipboard clipboard: FluxClipboard {}

    property string kind: "error" // "error", "success" or "info"
    property string message: ""

    function showError(text) { show("error", text); }
    function showSuccess(text) { show("success", text); }
    function showInfo(text) { show("info", text); }

    function show(newKind, text) {
        if (!text) return;
        kind = newKind;
        message = text;
        if (kind === "error") {
            dismissTimer.stop();
        } else {
            dismissTimer.interval = kind === "success" ? 3000 : 4500;
            dismissTimer.restart();
        }
    }

    function dismiss() {
        dismissTimer.stop();
        message = "";
    }

    readonly property color accent: kind === "error" ? theme.danger
        : (kind === "success" ? theme.success : theme.borderFocus)
    readonly property color semanticForeground: kind === "error" ? theme.dangerText
        : (kind === "success" ? theme.successText : theme.infoText)
    readonly property color foreground: theme.readableOn(semanticForeground, color)

    visible: message !== ""
    width: Math.max(0, Math.min(560, parent ? parent.width - 32 : 560))
    height: toastRow.implicitHeight + 20
    radius: 10
    color: kind === "error" ? theme.dangerBg : (kind === "success" ? theme.successBg : theme.infoBg)
    border.color: accent
    border.width: 1
    z: 100

    // Hovering keeps a self-closing notice open
    HoverHandler {
        id: hover
        onHoveredChanged: {
            if (root.kind === "error" || !root.visible) return;
            if (hovered) dismissTimer.stop(); else dismissTimer.restart();
        }
    }

    // Clicks on the notice must not reach the graph below it
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
    }

    RowLayout {
        id: toastRow
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: 14
        anchors.rightMargin: 8
        spacing: 8

        FluxIcon {
            Layout.alignment: Qt.AlignTop
            Layout.topMargin: 1
            theme: root.theme
            name: root.kind === "error" ? "warning" : (root.kind === "success" ? "success" : "info")
            size: 15
            color: root.accent
        }

        Text {
            text: root.message
            color: root.foreground
            font.bold: true
            font.pixelSize: 11
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            maximumLineCount: 8
            elide: Text.ElideRight
        }

        // Only errors are worth copying (git output to search or report)
        FluxIconButton {
            visible: root.kind === "error"
            Layout.alignment: Qt.AlignTop
            Layout.preferredWidth: 24
            Layout.preferredHeight: 24
            iconName: "copy"
            iconSize: 13
            cornerRadius: root.theme.radiusXs
            hoverColor: Qt.alpha(root.foreground, 0.15)
            iconColor: root.foreground
            hoverIconColor: root.foreground
            tooltipText: qsTr("Copy message")
            onClicked: root.clipboard.copy(root.message)
        }

        FluxIconButton {
            Layout.alignment: Qt.AlignTop
            Layout.preferredWidth: 24
            Layout.preferredHeight: 24
            iconName: "close"
            iconSize: 13
            cornerRadius: root.theme.radiusXs
            hoverColor: Qt.alpha(root.foreground, 0.15)
            iconColor: root.foreground
            hoverIconColor: root.foreground
            onClicked: root.dismiss()
        }
    }

    Timer {
        id: dismissTimer
        onTriggered: root.message = ""
    }
}
