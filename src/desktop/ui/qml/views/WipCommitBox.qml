import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Rectangle {
    id: commitBox
    readonly property FluxTheme theme: FluxTheme {}

    property var sessionVm: null
    property int totalFilesCount: 0

    signal commitRequested(string summary, string description)

    implicitHeight: commitBoxCol.implicitHeight + 20
    radius: 10
    color: commitBox.theme.inputBg
    border.color: commitBox.theme.border
    border.width: 1

    Connections {
        target: (commitBox.sessionVm && commitBox.sessionVm.commitBox) ? commitBox.sessionVm.commitBox : null

        function onCommitSucceeded() {
            wipSummaryField.text = "";
            wipDescriptionField.text = "";
        }
    }

    ColumnLayout {
        id: commitBoxCol
        anchors.fill: parent
        anchors.margins: 10
        spacing: 8

        // Commit Title / Summary
        FluxTextField {
            id: wipSummaryField
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            placeholderText: qsTr("Commit summary (e.g. feat: new feature)")
            font.pixelSize: 11
        }

        // Commit Description (multiline optional)
        TextArea {
            id: wipDescriptionField
            Layout.fillWidth: true
            Layout.preferredHeight: 52
            placeholderText: qsTr("Detailed description (optional)...")
            placeholderTextColor: commitBox.theme.textMuted
            color: commitBox.theme.textSecondary
            font.pixelSize: 10
            wrapMode: Text.Wrap
            selectByMouse: true
            background: Rectangle {
                color: commitBox.theme.card
                radius: 8
                border.color: wipDescriptionField.activeFocus ? commitBox.theme.accentCyan : commitBox.theme.border
                border.width: 1
                Behavior on border.color {
                    ColorAnimation {
                        duration: commitBox.theme.animFast
                    }
                }
            }
        }

        // Commit Action Button
        FluxActionButton {
            id: wipCommitButton
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            theme: commitBox.theme
            variant: "success"
            cornerRadius: 8
            fontPixelSize: 11
            iconName: "commit"
            iconSize: 14
            iconColor: enabled ? commitBox.theme.selectionText : commitBox.theme.textMuted
            baseColor: commitBox.theme.success
            hoverColor: commitBox.theme.accentTeal
            baseBorderColor: commitBox.theme.accentTeal
            hoverBorderColor: commitBox.theme.accentTeal
            textColor: commitBox.theme.selectionText
            animDuration: commitBox.theme.animFast
            enabled: wipSummaryField.text.trim().length > 0 && commitBox.totalFilesCount > 0
            text: {
                const staged = (commitBox.sessionVm && commitBox.sessionVm.workingTree) ? commitBox.sessionVm.workingTree.stagedCount : 0;
                if (staged > 0) {
                    return qsTr("Create commit (%1 staged files)").arg(staged);
                }
                return qsTr("Stage and create commit (%1 files)").arg(commitBox.totalFilesCount);
            }
            onClicked: {
                commitBox.commitRequested(wipSummaryField.text.trim(), wipDescriptionField.text.trim());
            }
        }
    }
}
