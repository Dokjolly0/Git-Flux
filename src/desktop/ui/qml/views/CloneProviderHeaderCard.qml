import QtQuick
import QtQuick.Controls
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
    property var guideActionHandler: null

    signal refreshSelectedRepoUrlRequested()
    signal clearSelectedRepoRequested()
    signal toggleTokenConfigRequested()
    signal toggleSshGuideRequested()

    spacing: 10

    component GuideButton: Button {
        id: guideBtn
        property color accent: providerHeader.theme.accentCyan
        Layout.preferredHeight: 24
        leftPadding: 10
        rightPadding: 10
        hoverEnabled: true
        contentItem: Text {
            text: guideBtn.text
            color: guideBtn.hovered ? providerHeader.theme.textPrimary : guideBtn.accent
            font.pixelSize: 11
            font.bold: true
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 4
            color: guideBtn.hovered ? providerHeader.theme.infoBg : providerHeader.theme.inputBg
            border.color: guideBtn.accent
            border.width: 1
        }
    }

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

            Text {
                text: (providerHeader.profilesVm ? providerHeader.profilesVm.activeProfileDisplayName : "") +
                    (providerHeader.profilesVm && providerHeader.profilesVm.activeProfileUsername.length > 0
                        ? " • @" + providerHeader.profilesVm.activeProfileUsername : "")
                color: providerHeader.theme.textPrimary
                font.bold: true
                font.pixelSize: 12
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
                    text: "🔑 SSH"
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
                Text {
                    id: tokenText
                    anchors.centerIn: parent
                    text: "🔒 Token (Argon2id)"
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
                    text: "Protocollo:"
                    color: providerHeader.theme.textMuted
                    font.pixelSize: 11
                }

                Rectangle {
                    width: 44
                    height: 26
                    radius: 4
                    readonly property bool isSelected: providerHeader.profilesVm ? (providerHeader.profilesVm.selectedProtocol === "ssh") : false
                    color: isSelected ? providerHeader.theme.accentBlue : providerHeader.theme.inputBg
                    border.color: isSelected ? providerHeader.theme.accentCyan : providerHeader.theme.border
                    Text {
                        anchors.centerIn: parent
                        text: "SSH"
                        color: parent.isSelected ? providerHeader.theme.textPrimary : providerHeader.theme.textMuted
                        font.pixelSize: 11
                        font.bold: true
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (providerHeader.profilesVm) {
                                providerHeader.profilesVm.setSelectedProtocol("ssh");
                                providerHeader.refreshSelectedRepoUrlRequested();
                            }
                        }
                    }
                }

                Rectangle {
                    width: 52
                    height: 26
                    radius: 4
                    readonly property bool isSelected: providerHeader.profilesVm ? (providerHeader.profilesVm.selectedProtocol === "https") : false
                    color: isSelected ? providerHeader.theme.accentBlue : providerHeader.theme.inputBg
                    border.color: isSelected ? providerHeader.theme.accentCyan : providerHeader.theme.border
                    Text {
                        anchors.centerIn: parent
                        text: "HTTPS"
                        color: parent.isSelected ? providerHeader.theme.textPrimary : providerHeader.theme.textMuted
                        font.pixelSize: 11
                        font.bold: true
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (providerHeader.profilesVm) {
                                providerHeader.profilesVm.setSelectedProtocol("https");
                                providerHeader.refreshSelectedRepoUrlRequested();
                            }
                        }
                    }
                }
            }

            FluxActionButton {
                text: "🔄"
                Layout.preferredHeight: 26
                Layout.preferredWidth: 28
                onClicked: if (providerHeader.profilesVm) providerHeader.profilesVm.refreshRepositories()
            }

            FluxActionButton {
                visible: providerHeader.activeProfileRemovable
                text: "🗑"
                variant: "danger"
                Layout.preferredHeight: 26
                Layout.preferredWidth: 28
                ToolTip.visible: hovered
                ToolTip.text: "Rimuovi questo server"
                onClicked: {
                    if (providerHeader.profilesVm) {
                        providerHeader.profilesVm.removeCustomProfile(providerHeader.profilesVm.activeProfileId);
                        providerHeader.clearSelectedRepoRequested();
                    }
                }
            }

            FluxActionButton {
                text: providerHeader.showTokenConfig
                    ? "Nascondi"
                    : (providerHeader.profilesVm && providerHeader.profilesVm.activeProfileHasToken ? "Modifica Token" : "+ Inserisci Token")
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
                        if (sshCheckCard.checkState === "checking") return "⏳ Verifica della chiave SSH su " + host + "…";
                        if (sshCheckCard.checkState === "ok") {
                            const acc = providerHeader.profilesVm.sshCheckAccount;
                            return "✔ Chiave SSH accettata da " + host + (acc.length > 0 ? " (account @" + acc + ")" : "");
                        }
                        const g = providerHeader.profilesVm.troubleshootingGuide(sshCheckCard.checkState, "");
                        return "⚠️ " + g.title + (providerHeader.profilesVm.sshAutoSwitchedToHttps ? " — per ora uso HTTPS" : "");
                    }
                }

                GuideButton {
                    visible: sshCheckCard.isIssue
                    text: providerHeader.sshGuideExpanded ? "Nascondi ▴" : "Come risolvere ▾"
                    accent: providerHeader.theme.warning
                    onClicked: providerHeader.toggleSshGuideRequested()
                }

                GuideButton {
                    visible: sshCheckCard.checkState === "ok"
                    text: "Verifica di nuovo"
                    accent: providerHeader.theme.accentTeal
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
                    width: sshGuideFlick.width - 10
                    profilesVm: providerHeader.profilesVm
                    actionHandler: providerHeader.guideActionHandler
                    guide: (providerHeader.profilesVm && sshCheckCard.isIssue)
                        ? providerHeader.profilesVm.troubleshootingGuide(sshCheckCard.checkState, "") : ({})
                    logText: providerHeader.profilesVm ? providerHeader.profilesVm.sshCheckOutput : ""
                }
            }
        }
    }
}
