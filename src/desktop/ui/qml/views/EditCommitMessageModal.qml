import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Dialog {
    id: root
    readonly property FluxTheme theme: Theme
    title: qsTr("Edit commit message")
    modal: true
    width: Math.min(580, Overlay.overlay ? Overlay.overlay.width - 48 : 580)
    padding: 18
    topPadding: 16
    bottomPadding: 16
    anchors.centerIn: Overlay.overlay
    // Not while saving: a result arriving after closing (and maybe reopening on another commit) would close
    // or report on the wrong dialog
    closePolicy: root.isSaving ? Popup.NoAutoClose : Popup.CloseOnEscape

    property var branchManager: null
    property string targetSha: ""
    property string originalSubject: ""
    property string originalBody: ""
    property string authorName: ""
    property string commitDate: ""
    property bool isHead: false

    readonly property bool isSaving: opWatcher.pendingOperationId !== 0
    readonly property string trimmedSubject: subjectField.text.trim()
    readonly property string normalizedBody: bodyArea.text.replace(/\s+$/, "")
    readonly property bool isOverRecommendedLength: subjectField.text.length > 72
    readonly property string composedMessage: normalizedBody.length > 0
        ? (trimmedSubject + "\n\n" + normalizedBody)
        : trimmedSubject
    readonly property string originalMessage: originalBody.length > 0
        ? (originalSubject + "\n\n" + originalBody)
        : originalSubject
    // Rewriting history to store the same message is pointless (and a rebase still changes the SHAs)
    readonly property bool hasChanges: composedMessage !== originalMessage
    readonly property bool canSubmit: trimmedSubject.length > 0
                                      && hasChanges
                                      && !isSaving
                                      && !(branchManager && branchManager.isBusy)

    function openForCommit(commit, headFlag) {
        if (!commit) {
            return;
        }
        root.targetSha = commit.sha || "";
        root.originalSubject = commit.subject || "";
        root.originalBody = (commit.body || "").replace(/\s+$/, "");
        root.authorName = commit.author || "";
        root.commitDate = commit.date || "";
        root.isHead = Boolean(headFlag);

        subjectField.text = root.originalSubject;
        bodyArea.text = root.originalBody;
        errorText.text = "";

        root.open();
        // Caret at the end of the title, nothing selected: editing usually tweaks the message, and a
        // selected title would be replaced by the first key typed
        subjectField.forceActiveFocus();
        subjectField.cursorPosition = subjectField.text.length;
    }

    function submit() {
        if (!root.canSubmit || !root.branchManager || root.targetSha.length === 0) {
            return;
        }

        errorText.text = "";
        if (root.branchManager.rewordCommit(root.targetSha, root.composedMessage)) {
            opWatcher.pendingOperationId = root.branchManager.lastOperationId;
        } else {
            errorText.text = root.branchManager.statusMessage || qsTr("Unable to start editing the commit.");
        }
    }

    FluxBranchOpWatcher {
        id: opWatcher
        branchManager: root.branchManager
        onSucceeded: root.close()
        onFailed: (message) => {
            errorText.text = message && message.length > 0
                ? message
                : qsTr("Error while rewriting the commit.");
        }
    }

    background: FluxModalBackground {}

    header: FluxModalHeader {
        implicitHeight: 46
        iconName: "edit"
        titleText: qsTr("Edit commit message")
        enabled: !root.isSaving
        onCloseRequested: root.close()
    }

    contentItem: ColumnLayout {
        spacing: 14

        // Commit identity banner
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            implicitHeight: 44
            radius: 10
            color: root.theme.inputBg
            border.color: root.theme.border
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 10

                Rectangle {
                    Layout.preferredHeight: 22
                    implicitWidth: shaText.implicitWidth + 14
                    implicitHeight: 22
                    radius: root.theme.radiusXs
                    color: Qt.alpha(root.theme.accentPurple, 0.16)
                    border.color: Qt.alpha(root.theme.accentPurple, 0.55)
                    border.width: 1

                    Text {
                        id: shaText
                        anchors.centerIn: parent
                        text: root.targetSha.length > 0 ? root.targetSha.substring(0, 7) : "HEAD"
                        color: root.theme.accentPurple
                        font.pixelSize: 11
                        font.bold: true
                        font.family: "monospace"
                    }
                }

                Rectangle {
                    Layout.preferredHeight: 22
                    implicitWidth: scopePillText.implicitWidth + 12
                    implicitHeight: 22
                    radius: root.theme.radiusXs
                    color: root.isHead ? Qt.alpha(root.theme.info, 0.14) : Qt.alpha(root.theme.warning, 0.14)
                    border.color: root.isHead ? Qt.alpha(root.theme.info, 0.45) : Qt.alpha(root.theme.warning, 0.45)
                    border.width: 1

                    Text {
                        id: scopePillText
                        anchors.centerIn: parent
                        text: root.isHead ? "HEAD (Amend)" : "Rebase Branch"
                        color: root.isHead ? root.theme.infoText : root.theme.warningText
                        font.pixelSize: 10
                        font.bold: true
                    }
                }

                Text {
                    text: root.authorName.length > 0
                        ? (root.authorName + (root.commitDate.length > 0 ? (" · " + root.commitDate) : ""))
                        : root.commitDate
                    color: root.theme.textSecondary
                    font.pixelSize: 11
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignRight
                }
            }
        }

        // Title field + live character counter
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    text: qsTr("Commit title")
                    color: root.theme.textPrimary
                    font.pixelSize: 12
                    font.bold: true
                }

                Item {
                    Layout.fillWidth: true
                }

                Rectangle {
                    Layout.preferredHeight: 20
                    implicitWidth: charCountText.implicitWidth + 12
                    implicitHeight: 20
                    radius: 10
                    color: root.isOverRecommendedLength
                        ? Qt.alpha(root.theme.warning, 0.16)
                        : Qt.alpha(root.theme.textMuted, 0.16)
                    border.color: root.isOverRecommendedLength
                        ? Qt.alpha(root.theme.warning, 0.55)
                        : Qt.alpha(root.theme.textMuted, 0.35)
                    border.width: 1

                    Text {
                        id: charCountText
                        anchors.centerIn: parent
                        text: root.isOverRecommendedLength
                            ? (qsTr("%1 / 72 (recommended ≤ 72)").arg(subjectField.text.length))
                            : (qsTr("%1 / 72 characters").arg(subjectField.text.length))
                        color: root.isOverRecommendedLength ? root.theme.warningText : root.theme.textSecondary
                        font.pixelSize: 10
                        font.bold: root.isOverRecommendedLength
                    }
                }
            }

            FluxTextField {
                id: subjectField
                objectName: "editCommitSubjectField"
                Layout.fillWidth: true
                Layout.preferredHeight: 38
                implicitHeight: 38
                font.pixelSize: 13
                font.bold: true
                placeholderText: qsTr("E.g. feat(ui): improve commit dialog layout")
                focusBorderColor: root.theme.accentPurple
                borderColor: root.isOverRecommendedLength ? Qt.alpha(root.theme.warning, 0.55) : root.theme.border
                enabled: !root.isSaving

                Keys.onReturnPressed: bodyArea.forceActiveFocus()
                Keys.onEnterPressed: bodyArea.forceActiveFocus()
            }
        }

        // Description field
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    text: qsTr("Description")
                    color: root.theme.textPrimary
                    font.pixelSize: 12
                    font.bold: true
                }

                Text {
                    text: qsTr("(optional · details and rationale)")
                    color: root.theme.textMuted
                    font.pixelSize: 11
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 144
                implicitHeight: 144
                color: root.theme.inputBg
                radius: root.theme.radiusSm
                border.color: bodyArea.activeFocus ? root.theme.accentPurple : root.theme.border
                border.width: 1

                Behavior on border.color {
                    ColorAnimation { duration: root.theme.animFast }
                }

                ScrollView {
                    SmoothWheelScroller {}
                    anchors.fill: parent
                    anchors.margins: 6
                    clip: true
                    ScrollBar.vertical: FluxScrollBar {}

                    TextArea {
                        id: bodyArea
                        objectName: "editCommitBodyArea"
                        placeholderText: qsTr("Add a detailed description of the changes...")
                        placeholderTextColor: root.theme.textMuted
                        color: root.theme.textPrimary
                        selectionColor: root.theme.selectionBg
                        selectedTextColor: root.theme.selectionText
                        font.pixelSize: 12
                        wrapMode: TextEdit.Wrap
                        selectByMouse: true
                        background: null
                        enabled: !root.isSaving

                        Keys.onPressed: function (event) {
                            if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                                    && (event.modifiers & Qt.ControlModifier) !== 0) {
                                root.submit();
                                event.accepted = true;
                            }
                        }
                    }
                }
            }
        }

        // History rewrite notice
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: warnRow.implicitHeight + 16
            implicitHeight: warnRow.implicitHeight + 16
            radius: 9
            color: root.isHead ? root.theme.infoBg : root.theme.warningBg
            border.color: root.isHead ? root.theme.borderHighlight : root.theme.warning
            border.width: 1

            RowLayout {
                id: warnRow
                anchors.fill: parent
                anchors.margins: 10
                spacing: 8

                FluxIcon {
                    theme: root.theme
                    name: root.isHead ? "info" : "warning"
                    size: 15
                    color: root.isHead ? root.theme.accentCyan : root.theme.warning
                    Layout.alignment: Qt.AlignTop
                }

                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    font.pixelSize: 11
                    color: root.isHead ? root.theme.infoText : root.theme.warningText
                    text: root.isHead
                        ? qsTr("This is the last commit of the branch (HEAD): an amend will be performed, generating a new SHA. If it has already been pushed, a force push will be required.")
                        : qsTr("This commit precedes other commits on the branch: a rebase will be performed that updates the SHAs of this commit and all the following ones (files do not change). If they have already been pushed, a force push will be required.")
                }
            }
        }

        // Error feedback
        Text {
            id: errorText
            Layout.fillWidth: true
            color: root.theme.dangerText
            font.pixelSize: 11
            wrapMode: Text.WordWrap
            visible: text.length > 0
        }
    }

    footer: FluxModalFooter {
        footerHeight: 54
        horizontalMargin: 18
        buttonSpacing: 10

        Text {
            text: root.hasChanges || root.isSaving
                ? qsTr("Ctrl+Enter to save · Esc to cancel")
                : qsTr("No changes to save · Esc to cancel")
            color: root.theme.textMuted
            font.pixelSize: 11
            Layout.fillWidth: true
            elide: Text.ElideRight
        }

        FluxActionButton {
            text: qsTr("Cancel")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            enabled: !root.isSaving
            onClicked: root.close()
        }

        FluxActionButton {
            text: root.isSaving
                ? qsTr("Saving...")
                : (root.isHead ? qsTr("Save changes") : qsTr("Save and rewrite"))
            Layout.preferredHeight: 34
            enabled: root.canSubmit
            baseColor: root.theme.accentPurple
            hoverColor: Qt.lighter(root.theme.accentPurple, 1.15)
            baseBorderColor: root.theme.accentPurple
            textColor: root.theme.selectionText
            fontPixelSize: 12
            fontBold: true
            onClicked: root.submit()
        }
    }
}
