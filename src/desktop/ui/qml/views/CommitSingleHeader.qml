import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

ColumnLayout {
    id: header

    required property FluxTheme theme
    property var sessionVm: null
    property var selectedCommit: null
    property bool isStashSelected: false
    property bool isMultiSelectMode: false
    // Next to an open diff the files matter most: only hash, actions and subject are shown
    property bool compact: false

    signal startMessageEditRequested()
    signal createBranchRequested(string startPoint)

    spacing: 12

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        Text {
            text: header.isStashSelected
                ? ((header.selectedCommit.stashSelector || "stash@{0}") + ":")
                : "commit: "
            color: header.isStashSelected ? header.theme.warning : header.theme.textMuted
            font.pixelSize: 12
            font.bold: header.isStashSelected
        }
        Text {
            text: header.selectedCommit ? header.selectedCommit.shortSha : ""
            color: header.theme.textSecondary
            font.family: "monospace"
            font.pixelSize: 12
            font.bold: true
        }

        Item {
            Layout.fillWidth: true
        }

        // Stash Quick Action: Pop
        Rectangle {
            visible: header.isStashSelected
            Layout.preferredHeight: 24
            implicitWidth: popStashQuickText.implicitWidth + 16
            radius: 4
            color: popStashQuickMouse.containsMouse ? header.theme.success : header.theme.successBg
            border.color: header.theme.accentTeal
            border.width: 1

            Text {
                id: popStashQuickText
                anchors.centerIn: parent
                text: "Pop"
                color: header.theme.successText
                font.pixelSize: 11
                font.bold: true
            }
            MouseArea {
                id: popStashQuickMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                ToolTip.visible: containsMouse
                ToolTip.text: qsTr("Apply this stash and remove it from the list")
                onClicked: {
                    if (header.sessionVm && header.sessionVm.stashManager && header.selectedCommit) {
                        header.sessionVm.stashManager.pop(UiUtils.resolveStashIndex(header.selectedCommit.stashSelector));
                    }
                }
            }
        }

        // Stash Quick Action: Apply
        Rectangle {
            visible: header.isStashSelected
            Layout.preferredHeight: 24
            implicitWidth: applyStashQuickText.implicitWidth + 16
            radius: 4
            color: applyStashQuickMouse.containsMouse ? header.theme.cardHover : header.theme.infoBg
            border.color: header.theme.accentCyan
            border.width: 1

            Text {
                id: applyStashQuickText
                anchors.centerIn: parent
                text: qsTr("Apply")
                color: header.theme.infoText
                font.pixelSize: 11
                font.bold: true
            }
            MouseArea {
                id: applyStashQuickMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                ToolTip.visible: containsMouse
                ToolTip.text: qsTr("Apply this stash and keep it saved")
                onClicked: {
                    if (header.sessionVm && header.sessionVm.stashManager && header.selectedCommit) {
                        header.sessionVm.stashManager.apply(UiUtils.resolveStashIndex(header.selectedCommit.stashSelector), false);
                    }
                }
            }
        }

        // Stash Quick Action: Drop
        Rectangle {
            visible: header.isStashSelected
            Layout.preferredHeight: 24
            implicitWidth: dropStashQuickText.implicitWidth + 16
            radius: 4
            color: dropStashQuickMouse.containsMouse ? header.theme.danger : header.theme.dangerBg
            border.color: header.theme.danger
            border.width: 1

            Text {
                id: dropStashQuickText
                anchors.centerIn: parent
                text: qsTr("Drop")
                color: header.theme.dangerText
                font.pixelSize: 11
                font.bold: true
            }
            MouseArea {
                id: dropStashQuickMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                ToolTip.visible: containsMouse
                ToolTip.text: qsTr("Permanently delete this stash")
                onClicked: {
                    if (header.sessionVm && header.sessionVm.stashManager && header.selectedCommit) {
                        header.sessionVm.stashManager.drop(UiUtils.resolveStashIndex(header.selectedCommit.stashSelector));
                    }
                }
            }
        }

        // Quick action: Edit commit message (reword)
        Rectangle {
            visible: !header.isStashSelected
            Layout.preferredHeight: 24
            implicitWidth: editMsgText.implicitWidth + 18
            radius: 4
            color: editMsgMouse.containsMouse ? header.theme.cardHover : header.theme.surfaceElevated
            border.color: header.theme.accentPurple
            border.width: 1

            Text {
                id: editMsgText
                anchors.centerIn: parent
                text: qsTr("Edit")
                color: header.theme.accentPurple
                font.pixelSize: 11
                font.bold: true
            }

            MouseArea {
                id: editMsgMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                ToolTip.visible: containsMouse
                ToolTip.text: qsTr("Edit the commit title and description")
                onClicked: header.startMessageEditRequested()
            }
        }

        // Quick action: Create branch at this commit
        Rectangle {
            visible: !header.isStashSelected && !header.isMultiSelectMode
            Layout.preferredHeight: 24
            implicitWidth: createBranchHereText.implicitWidth + 18
            radius: 4
            color: createBranchHereMouse.containsMouse ? header.theme.cardHover : header.theme.surfaceElevated
            border.color: header.theme.accentBlue
            border.width: 1

            RowLayout {
                anchors.centerIn: parent
                spacing: 4
                FluxIcon {
                    Layout.alignment: Qt.AlignVCenter
                    theme: header.theme
                    name: "branch"
                    size: 12
                    color: header.theme.textSecondary
                }
                Text {
                    id: createBranchHereText
                    text: qsTr("Create branch here")
                    color: header.theme.infoText
                    font.pixelSize: 11
                    font.bold: true
                }
            }

            MouseArea {
                id: createBranchHereMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                ToolTip.visible: containsMouse
                ToolTip.text: qsTr("Create a new branch from this commit")
                onClicked: {
                    if (header.selectedCommit) {
                        header.createBranchRequested(header.selectedCommit.sha);
                    }
                }
            }
        }
    }

    // Commit Message (large bold title) — double-click to edit
    Text {
        text: header.selectedCommit ? header.selectedCommit.subject : ""
        color: header.theme.textPrimary
        font.pixelSize: 14
        font.bold: true
        wrapMode: Text.Wrap
        Layout.fillWidth: true

        MouseArea {
            anchors.fill: parent
            onDoubleClicked: header.startMessageEditRequested()
        }
    }

    // Extended body (if present)
    ScrollView {
        id: bodyScroll
        SmoothWheelScroller {}
        visible: !header.compact && header.selectedCommit && header.selectedCommit.body && header.selectedCommit.body.length > 0
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(bodyText.implicitHeight, 200)
        clip: true
        contentWidth: width
        ScrollBar.vertical: FluxScrollBar {}

        TextEdit {
            id: bodyText
            width: Math.max(0, bodyScroll.width - 12)
            readOnly: true
            selectByMouse: true
            text: (header.selectedCommit && header.selectedCommit.body) ? header.selectedCommit.body.replace(/\s+$/, "") : ""
            color: header.theme.textMuted
            selectionColor: header.theme.selectionBg
            selectedTextColor: header.theme.selectionText
            font.pixelSize: 11
            wrapMode: TextEdit.Wrap
        }
    }

    // Author Card
    Rectangle {
        visible: !header.compact
        Layout.fillWidth: true
        Layout.preferredHeight: 52
        radius: 8
        color: header.theme.canvas
        border.color: header.theme.border
        border.width: 1

        RowLayout {
            anchors.fill: parent
            anchors.margins: 8
            spacing: 12

            FluxAvatarBadge {
                width: 36
                height: 36
                avatarUrl: header.selectedCommit ? (header.selectedCommit.authorAvatarUrl || "") : ""
                initials: header.selectedCommit ? (header.selectedCommit.authorInitials || "??") : "??"
                avatarColor: header.selectedCommit ? (header.selectedCommit.authorColor || header.theme.accentPurple) : header.theme.accentPurple
                maskColor: header.theme.canvas
                ringColor: header.theme.borderHighlight
                ringWidth: 1
                initialsFontSize: 12
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    text: header.selectedCommit ? header.selectedCommit.authorName : ""
                    color: header.theme.textPrimary
                    font.bold: true
                    font.pixelSize: 13
                    elide: Text.ElideRight
                }
                Text {
                    text: {
                        if (!header.selectedCommit) return "";
                        const authored = "authored " + (header.selectedCommit.authorDateFormatted || header.selectedCommit.authorDate || "");
                        if (header.selectedCommit.committerName && header.selectedCommit.committerName !== header.selectedCommit.authorName) {
                            return authored + " • committed by " + header.selectedCommit.committerName;
                        }
                        return authored;
                    }
                    color: header.theme.textMuted
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
            }

            RowLayout {
                spacing: 4
                Text {
                    text: qsTr("parent:")
                    color: header.theme.textMuted
                    font.pixelSize: 11
                }
                Text {
                    text: {
                        if (!header.selectedCommit || !header.selectedCommit.parents || header.selectedCommit.parents.length === 0) return "--";
                        const p = header.selectedCommit.parents[0];
                        return p.length > 7 ? p.substring(0, 7) : p;
                    }
                    color: header.theme.accentCyan
                    font.family: "monospace"
                    font.pixelSize: 11
                }
            }
        }
    }

    // Co-authors
    ColumnLayout {
        id: coAuthorsSection
        readonly property var coAuthors: (header.selectedCommit && header.selectedCommit.coAuthors) ? header.selectedCommit.coAuthors : []
        visible: !header.compact && coAuthors.length > 0
        Layout.fillWidth: true
        spacing: 4

        Text {
            text: coAuthorsSection.coAuthors.length === 1 ? "CO-AUTORE" : (qsTr("CO-AUTHORS (%1)").arg(coAuthorsSection.coAuthors.length))
            color: header.theme.textMuted
            font.pixelSize: 10
            font.bold: true
        }

        Repeater {
            model: coAuthorsSection.coAuthors

            delegate: RowLayout {
                required property var modelData
                Layout.fillWidth: true
                spacing: 8

                FluxAvatarBadge {
                    Layout.preferredWidth: 24
                    Layout.preferredHeight: 24
                    avatarUrl: modelData.avatarUrl || ""
                    initials: modelData.initials || "??"
                    avatarColor: modelData.color || header.theme.accentPurple
                    maskColor: header.theme.surfaceElevated
                    ringColor: header.theme.borderHighlight
                    ringWidth: 1
                    initialsFontSize: 9
                }

                Text {
                    text: modelData.name || ""
                    color: header.theme.textSecondary
                    font.pixelSize: 12
                    font.bold: true
                    elide: Text.ElideRight
                    Layout.maximumWidth: 180
                }

                Text {
                    text: modelData.email || ""
                    color: header.theme.textMuted
                    font.pixelSize: 11
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }
        }
    }
}
