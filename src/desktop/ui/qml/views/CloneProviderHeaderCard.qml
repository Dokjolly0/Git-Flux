import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

ColumnLayout {
    id: providerHeader

    required property FluxTheme theme
    property var profilesVm: null
    property var effectiveHubVm: null
    property bool activeProfileRemovable: false
    property bool showTokenConfig: false
    property bool sshGuideExpanded: true

    signal refreshSelectedRepoUrlRequested()
    signal clearSelectedRepoRequested()
    signal toggleTokenConfigRequested()
    signal toggleSshGuideRequested()
    signal guideActionRequested(string action, string host)

    function showGuideFeedback(msg) {
        sshGuide.showFeedback(msg);
    }

    spacing: 10

    // PROVIDER SUB-HEADER (Account, Badges, Protocol Switch)
    Rectangle {
        Layout.fillWidth: true
        height: 40
        visible: providerHeader.profilesVm ? (providerHeader.profilesVm.activeProfileId !== "url") : false
        color: providerHeader.theme.surfaceElevated
        radius: 6
        border.color: providerHeader.theme.borderSubtle
        border.width: 1

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            spacing: 8

            Image {
                visible: Boolean(providerHeader.profilesVm && providerHeader.profilesVm.activeProfileIconSource && providerHeader.profilesVm.activeProfileIconSource.length > 0)
                source: providerHeader.profilesVm ? providerHeader.profilesVm.activeProfileIconSource : ""
                Layout.preferredWidth: 16
                Layout.preferredHeight: 16
                Layout.alignment: Qt.AlignVCenter
                fillMode: Image.PreserveAspectFit
                smooth: true
                mipmap: true
            }

            // The only element of the row that can shrink: when the row is too narrow (long account name, token
            // badge, translated labels) it elides instead of pushing the buttons out of the card
            Text {
                id: accountText
                text: (providerHeader.profilesVm ? providerHeader.profilesVm.activeProfileDisplayName : "") +
                    (providerHeader.profilesVm && providerHeader.profilesVm.activeProfileUsername.length > 0
                        ? " • @" + providerHeader.profilesVm.activeProfileUsername : "")
                color: providerHeader.theme.textPrimary
                font.bold: true
                font.pixelSize: 12
                elide: Text.ElideRight
                Layout.fillWidth: true
                Layout.minimumWidth: 40
                Layout.maximumWidth: implicitWidth

                HoverHandler { id: accountHover }
                ToolTip.visible: accountHover.hovered && truncated
                ToolTip.text: text
            }

            Rectangle {
                visible: Boolean(providerHeader.profilesVm && providerHeader.profilesVm.activeProfileHasSsh)
                implicitHeight: 22
                implicitWidth: sshText.implicitWidth + 12
                color: providerHeader.theme.successBg
                radius: 4
                border.color: providerHeader.theme.success
                border.width: 1
                Text {
                    id: sshText
                    anchors.centerIn: parent
                    text: "SSH"
                    color: providerHeader.theme.successText
                    font.pixelSize: 10
                    font.bold: true
                }
            }

            Rectangle {
                visible: Boolean(providerHeader.profilesVm && providerHeader.profilesVm.activeProfileHasToken)
                implicitHeight: 22
                implicitWidth: tokenText.implicitWidth + 12
                color: providerHeader.theme.infoBg
                radius: 4
                border.color: providerHeader.theme.accentBlue
                border.width: 1
                HoverHandler { id: tokenBadgeHover }
                ToolTip.visible: tokenBadgeHover.hovered
                ToolTip.text: qsTr("Token saved encrypted (Argon2id + AES-256-GCM)")
                Text {
                    id: tokenText
                    anchors.centerIn: parent
                    text: "Token"
                    color: providerHeader.theme.infoText
                    font.pixelSize: 10
                    font.bold: true
                }
            }

            Item { Layout.fillWidth: true }

            // Protocol Switcher (SSH vs HTTPS)
            RowLayout {
                spacing: 2
                Text {
                    text: qsTr("Protocol:")
                    color: providerHeader.theme.textMuted
                    font.pixelSize: 11
                }

                Rectangle {
                    objectName: "sshProtocolPill"
                    width: 44
                    height: 26
                    radius: 4
                    readonly property bool isSelected: providerHeader.profilesVm ? (providerHeader.profilesVm.selectedProtocol === "ssh") : false
                    color: isSelected ? providerHeader.theme.accentBlue : providerHeader.theme.inputBg
                    border.color: isSelected ? providerHeader.theme.accentCyan : providerHeader.theme.border
                    Text {
                        objectName: "sshProtocolPillText"
                        anchors.centerIn: parent
                        text: "SSH"
                        color: parent.isSelected
                            ? providerHeader.theme.readableOn(providerHeader.theme.selectionText, parent.color)
                            : providerHeader.theme.textSecondary
                        font.pixelSize: 11
                        font.bold: true
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (providerHeader.profilesVm) {
                                providerHeader.profilesVm.chooseProtocol("ssh");
                                providerHeader.refreshSelectedRepoUrlRequested();
                            }
                        }
                    }
                }

                Rectangle {
                    objectName: "httpsProtocolPill"
                    width: 52
                    height: 26
                    radius: 4
                    readonly property bool isSelected: providerHeader.profilesVm ? (providerHeader.profilesVm.selectedProtocol === "https") : false
                    color: isSelected ? providerHeader.theme.accentBlue : providerHeader.theme.inputBg
                    border.color: isSelected ? providerHeader.theme.accentCyan : providerHeader.theme.border
                    Text {
                        objectName: "httpsProtocolPillText"
                        anchors.centerIn: parent
                        text: "HTTPS"
                        color: parent.isSelected
                            ? providerHeader.theme.readableOn(providerHeader.theme.selectionText, parent.color)
                            : providerHeader.theme.textSecondary
                        font.pixelSize: 11
                        font.bold: true
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (providerHeader.profilesVm) {
                                providerHeader.profilesVm.chooseProtocol("https");
                                providerHeader.refreshSelectedRepoUrlRequested();
                            }
                        }
                    }
                }
            }

            FluxActionButton {
                iconName: "refresh"
                Layout.preferredHeight: 26
                Layout.preferredWidth: 28
                onClicked: if (providerHeader.profilesVm) providerHeader.profilesVm.refreshRepositories()
            }

            FluxActionButton {
                visible: providerHeader.activeProfileRemovable
                iconName: "delete"
                variant: "danger"
                Layout.preferredHeight: 26
                Layout.preferredWidth: 28
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Remove this server")
                onClicked: {
                    if (providerHeader.profilesVm) {
                        providerHeader.profilesVm.removeCustomProfile(providerHeader.profilesVm.activeProfileId);
                        providerHeader.clearSelectedRepoRequested();
                    }
                }
            }

            FluxActionButton {
                text: providerHeader.showTokenConfig
                    ? qsTr("Hide")
                    : (providerHeader.profilesVm && providerHeader.profilesVm.activeProfileHasToken ? qsTr("Edit token") : qsTr("+ Enter token"))
                Layout.preferredHeight: 26
                textColor: providerHeader.showTokenConfig ? providerHeader.theme.accentCyan : providerHeader.theme.textMuted
                baseBorderColor: providerHeader.showTokenConfig ? providerHeader.theme.accentCyan : providerHeader.theme.borderHighlight
                onClicked: providerHeader.toggleTokenConfigRequested()
            }
        }
    }

    // SSH KEY CHECK ("ssh -T") + HOW TO FIX IT
    Rectangle {
        id: sshCheckCard
        readonly property string checkState: providerHeader.profilesVm ? providerHeader.profilesVm.sshCheckState : ""
        readonly property bool isIssue: checkState.length > 0 && checkState !== "checking" && checkState !== "ok"
        readonly property bool cloneGuideShown: Boolean(providerHeader.effectiveHubVm && providerHeader.effectiveHubVm.cloneIssue.length > 0)

        Layout.fillWidth: true
        visible: providerHeader.profilesVm !== null && providerHeader.profilesVm.activeProfileId !== "url" &&
                 providerHeader.profilesVm.sshCheckRelevant &&
                 checkState.length > 0 && !(isIssue && cloneGuideShown)
        implicitHeight: sshCheckCol.implicitHeight + 14
        radius: 6
        color: isIssue ? providerHeader.theme.warningBg : (checkState === "ok" ? providerHeader.theme.successBg : providerHeader.theme.infoBg)
        border.color: isIssue ? providerHeader.theme.warning : (checkState === "ok" ? providerHeader.theme.success : providerHeader.theme.info)
        border.width: 1

        ColumnLayout {
            id: sshCheckCol
            anchors.fill: parent
            anchors.margins: 7
            spacing: 6

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    font.pixelSize: 11
                    font.bold: true
                    color: sshCheckCard.isIssue ? providerHeader.theme.warningText : (sshCheckCard.checkState === "ok" ? providerHeader.theme.successText : providerHeader.theme.infoText)
                    text: {
                        if (!providerHeader.profilesVm) return "";
                        const host = providerHeader.profilesVm.activeProfileHost;
                        if (sshCheckCard.checkState === "checking") return qsTr("Checking the SSH key on %1…").arg(host);
                        if (sshCheckCard.checkState === "ok") {
                            const acc = providerHeader.profilesVm.sshCheckAccount;
                            return qsTr("SSH key accepted by %1%2").arg(host).arg((acc.length > 0 ? " (account @" + acc + ")" : ""));
                        }
                        const g = providerHeader.profilesVm.troubleshootingGuide(sshCheckCard.checkState, "");
                        return g.title + (providerHeader.profilesVm.sshAutoSwitchedToHttps ? qsTr(" — using HTTPS for now") : "");
                    }
                }

                FluxActionButton {
                    variant: "guide"
                    Layout.preferredHeight: 24
                    visible: sshCheckCard.isIssue
                    text: providerHeader.sshGuideExpanded ? qsTr("Hide") : qsTr("How to fix")
                    baseBorderColor: providerHeader.theme.warning
                    textColor: providerHeader.theme.warning
                    onClicked: providerHeader.toggleSshGuideRequested()
                }

                FluxActionButton {
                    variant: "guide"
                    Layout.preferredHeight: 24
                    visible: sshCheckCard.checkState === "ok"
                    text: qsTr("Check again")
                    baseBorderColor: providerHeader.theme.accentTeal
                    textColor: providerHeader.theme.accentTeal
                    onClicked: providerHeader.profilesVm.recheckSsh()
                }
            }

            Flickable {
                id: sshGuideFlick
                visible: sshCheckCard.isIssue && providerHeader.sshGuideExpanded
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(sshGuide.implicitHeight, 260)
                clip: true
                contentWidth: width
                contentHeight: sshGuide.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: FluxScrollBar {}

                RemoteAccessGuide {
                    id: sshGuide
                    width: Math.max(0, sshGuideFlick.width - 10)
                    profilesVm: providerHeader.profilesVm
                    onActionRequested: (action, host) => providerHeader.guideActionRequested(action, host)
                    guide: (providerHeader.profilesVm && sshCheckCard.isIssue)
                        ? providerHeader.profilesVm.troubleshootingGuide(sshCheckCard.checkState, "") : ({})
                    logText: providerHeader.profilesVm ? providerHeader.profilesVm.sshCheckOutput : ""
                }
            }
        }
    }
}
