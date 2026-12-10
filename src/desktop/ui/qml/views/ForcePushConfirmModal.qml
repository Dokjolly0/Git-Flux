import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Dialog {
    id: root
    readonly property FluxTheme theme: Theme
    title: qsTr("Confirm force push")
    modal: true
    width: 520
    padding: 18
    topPadding: 14
    bottomPadding: 16
    anchors.centerIn: Overlay.overlay

    property var branchManager: null
    property string remoteName: "origin"
    property string branchName: ""
    property bool setUpstream: false
    property bool tags: false
    property bool requiresUnconditionalForce: false
    property string reasonSummary: ""
    property string details: ""

    function openForRequest(remote, branch, upstream, pushTags, unconditional, summary, rawDetails) {
        root.remoteName = remote && remote.length > 0 ? remote : "origin";
        root.branchName = branch ? branch : "";
        root.setUpstream = Boolean(upstream);
        root.tags = Boolean(pushTags);
        root.requiresUnconditionalForce = Boolean(unconditional);
        root.reasonSummary = summary ? summary : "";
        root.details = rawDetails ? rawDetails : "";
        root.open();
    }

    background: FluxModalBackground {
        border.color: root.requiresUnconditionalForce ? root.theme.danger : root.theme.warning
    }

    header: FluxModalHeader {
        iconName: "warning"
        iconColor: root.requiresUnconditionalForce ? root.theme.dangerText : root.theme.warning
        titleText: root.requiresUnconditionalForce
            ? qsTr("Force push required (--force)")
            : qsTr("Force push required")
        titleColor: root.requiresUnconditionalForce ? root.theme.dangerText : root.theme.warning
        onCloseRequested: root.close()
    }

    contentItem: ColumnLayout {
        spacing: 12

        // Target branch & remote summary pill
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 36
            color: root.theme.inputBg
            radius: 9
            border.color: root.theme.border
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 8

                Text {
                    text: qsTr("Destination:")
                    color: root.theme.textSecondary
                    font.pixelSize: 11
                }

                Text {
                    text: (root.branchName.length > 0 ? (root.branchName + "  →  ") : "") + root.remoteName
                    color: root.theme.borderFocus
                    font.bold: true
                    font.pixelSize: 11
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }

                Rectangle {
                    Layout.preferredHeight: 22
                    implicitWidth: modeBadgeText.implicitWidth + 14
                    radius: root.theme.radiusXs
                    color: root.requiresUnconditionalForce ? root.theme.dangerBg : root.theme.warningBg
                    border.color: root.requiresUnconditionalForce ? root.theme.danger : root.theme.warning
                    border.width: 1

                    Text {
                        id: modeBadgeText
                        anchors.centerIn: parent
                        text: (root.requiresUnconditionalForce ? "--force" : "--force-with-lease")
                              + (root.tags ? " --tags" : "")
                        color: root.requiresUnconditionalForce ? root.theme.dangerText : root.theme.warningText
                        font.family: "monospace"
                        font.bold: true
                        font.pixelSize: 10
                    }
                }
            }
        }

        // Human-readable explanation
        Text {
            text: root.reasonSummary
            color: root.theme.textPrimary
            font.pixelSize: 12
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }

        // Explicit confirmation prompt
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: promptText.implicitHeight + 16
            radius: 9
            color: root.requiresUnconditionalForce ? root.theme.dangerBg : root.theme.warningBg
            border.color: root.requiresUnconditionalForce ? root.theme.danger : root.theme.warning
            border.width: 1

            Text {
                id: promptText
                anchors.fill: parent
                anchors.margins: 8
                text: root.requiresUnconditionalForce
                    ? qsTr("Do you want to force the push with --force anyway? This operation may overwrite commits or tags on the remote that are not present locally.")
                    : qsTr("Do you want to proceed with the safe force push (--force-with-lease)? The remote history will be updated to your local version only if the remote has not changed in the meantime.")
                color: root.requiresUnconditionalForce ? root.theme.dangerText : root.theme.warningText
                font.pixelSize: 11
                wrapMode: Text.WordWrap
            }
        }

        // Git raw output details
        Rectangle {
            visible: root.details.length > 0
            Layout.fillWidth: true
            Layout.preferredHeight: 92
            color: root.theme.inputBg
            radius: root.theme.radiusSm
            border.color: root.theme.borderSubtle
            border.width: 1
            clip: true

            ScrollView {
                anchors.fill: parent
                anchors.margins: 8
                clip: true

                TextArea {
                    text: root.details
                    readOnly: true
                    wrapMode: TextEdit.Wrap
                    selectByMouse: true
                    color: root.theme.textSecondary
                    font.family: "monospace"
                    font.pixelSize: 10
                    padding: 0
                    background: null
                }
            }
        }

        // Action Buttons
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 2
            spacing: 10

            Item {
                Layout.fillWidth: true
            }

            FluxActionButton {
                text: qsTr("Cancel")
                Layout.preferredHeight: 34
                fontBold: true
                onClicked: root.close()
            }

            FluxActionButton {
                iconName: root.requiresUnconditionalForce ? "warning" : "push"
                text: root.requiresUnconditionalForce
                    ? qsTr("Force push (--force)")
                    : qsTr("Push with force-with-lease")
                Layout.preferredHeight: 34
                leftPadding: 16
                rightPadding: 16
                fontBold: true
                baseColor: root.requiresUnconditionalForce ? root.theme.dangerBg : root.theme.warningBg
                hoverColor: root.requiresUnconditionalForce ? root.theme.danger : root.theme.warning
                baseBorderColor: root.requiresUnconditionalForce ? root.theme.danger : root.theme.warning
                textColor: root.requiresUnconditionalForce ? root.theme.dangerText : root.theme.warningText
                hoverTextColor: root.theme.selectionText
                onClicked: {
                    const targetRemote = root.remoteName;
                    const targetBranch = root.branchName;
                    const upstream = root.setUpstream;
                    const pushTags = root.tags;
                    const unconditional = root.requiresUnconditionalForce;
                    root.close();
                    if (root.branchManager) {
                        root.branchManager.pushRemote(targetRemote, upstream, true, pushTags, unconditional, targetBranch);
                    }
                }
            }
        }
    }
}
