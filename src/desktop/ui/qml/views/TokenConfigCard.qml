import QtQuick
import QtQuick.Layouts
import "../themes"

ColumnLayout {
    id: tokenRoot
    readonly property FluxTheme theme: FluxTheme {}

    property var profilesVm: null
    property bool showTokenConfig: false
    property bool showTokenText: false

    signal requestShowTokenConfig()
    signal requestHideTokenConfig()

    function clearTokenInput() {
        tokenSecretInput.text = "";
    }

    spacing: 8

    // Expandable Token Configuration Card
    Rectangle {
        Layout.fillWidth: true
        visible: Boolean(tokenRoot.showTokenConfig && tokenRoot.profilesVm && tokenRoot.profilesVm.activeProfileId !== "url")
        implicitHeight: tokenConfigCol.implicitHeight + 16
        color: tokenRoot.theme.canvas
        radius: 6
        border.color: tokenRoot.theme.accentCyan
        border.width: 1

        ColumnLayout {
            id: tokenConfigCol
            anchors.fill: parent
            anchors.margins: 10
            spacing: 8

            Text {
                text: qsTr("Configure Personal Access Token (PAT) for %1").arg((tokenRoot.profilesVm ? tokenRoot.profilesVm.activeProfileDisplayName : ""))
                color: tokenRoot.theme.textPrimary
                font.bold: true
                font.pixelSize: 12
            }

            Text {
                text: tokenRoot.profilesVm && tokenRoot.profilesVm.activeProfileId === "bitbucket"
                    ? qsTr("Bitbucket deprecated App Passwords in July 2026. Create an 'API token with scopes' at id.atlassian.com, selecting the Bitbucket app and the 'read:repository:bitbucket' scope.")
                    : qsTr("The token is encrypted in the local database with Argon2id (KDF) and AES-256-GCM. It unlocks all private and organization repositories.")
                color: tokenRoot.theme.textMuted
                font.pixelSize: 11
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                FluxTextField {
                    id: tokenUsernameInput
                    Layout.preferredWidth: 160
                    Layout.preferredHeight: 32
                    placeholderText: tokenRoot.profilesVm && tokenRoot.profilesVm.activeProfileId === "bitbucket"
                        ? qsTr("Atlassian email")
                        : qsTr("Username")
                    text: tokenRoot.profilesVm ? tokenRoot.profilesVm.activeProfileUsername : ""
                    // accepted() covers Return and Enter: a second Keys handler ran the action twice
                    onAccepted: tokenSecretInput.forceActiveFocus()
                }

                FluxTextField {
                    id: tokenSecretInput
                    Layout.fillWidth: true
                    Layout.preferredHeight: 32
                    placeholderText: tokenRoot.profilesVm && tokenRoot.profilesVm.activeProfileId === "bitbucket"
                        ? "Atlassian Scoped API Token (ATATT...)"
                        : qsTr("Personal Access Token (ghp_... or API token)")
                    echoMode: tokenRoot.showTokenText ? TextInput.Normal : TextInput.Password
                    // Once: a Keys.onReturnPressed next to it saved twice, the second time with the token
                    // already cleared (a write with an empty token and a 401 request)
                    onAccepted: if (saveTokenBtn.enabled) saveTokenBtn.clicked()
                }

                FluxActionButton {
                    iconName: tokenRoot.showTokenText ? "eye-off" : "eye"
                    Layout.preferredWidth: 32
                    Layout.preferredHeight: 32
                    onClicked: tokenRoot.showTokenText = !tokenRoot.showTokenText
                }

                FluxActionButton {
                    id: saveTokenBtn
                    iconName: "save"
                    text: qsTr("Save and load")
                    variant: "primary"
                    Layout.preferredHeight: 32
                    enabled: tokenSecretInput.text.trim().length > 0 || tokenUsernameInput.text.trim().length > 0
                    onClicked: {
                        if (tokenRoot.profilesVm) {
                            tokenRoot.profilesVm.saveProfileToken(
                                tokenRoot.profilesVm.activeProfileId,
                                tokenSecretInput.text,
                                tokenUsernameInput.text
                            );
                            tokenSecretInput.text = "";
                            tokenRoot.requestHideTokenConfig();
                        }
                    }
                }

                FluxActionButton {
                    visible: Boolean(tokenRoot.profilesVm && tokenRoot.profilesVm.activeProfileHasToken)
                    iconName: "delete"
                    text: qsTr("Remove")
                    variant: "danger"
                    Layout.preferredHeight: 32
                    onClicked: {
                        if (tokenRoot.profilesVm) {
                            tokenRoot.profilesVm.clearProfileToken(tokenRoot.profilesVm.activeProfileId);
                            tokenRoot.requestHideTokenConfig();
                        }
                    }
                }
            }
        }
    }

    // Informative Banner: Public consultation mode
    Rectangle {
        Layout.fillWidth: true
        visible: Boolean(tokenRoot.profilesVm && tokenRoot.profilesVm.activeProfileId !== "url" && !tokenRoot.profilesVm.activeProfileHasToken && !tokenRoot.showTokenConfig)
        implicitHeight: tokenTipLayout.implicitHeight + 14
        color: tokenRoot.theme.infoBg
        radius: 6
        border.color: tokenRoot.theme.info
        border.width: 1

        RowLayout {
            id: tokenTipLayout
            anchors.fill: parent
            anchors.margins: 8
            spacing: 10
            FluxIcon {
                theme: tokenRoot.theme
                name: "lightbulb"
                size: 16
                color: tokenRoot.theme.warning
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    text: qsTr("Public browsing: view limited to public repositories only")
                    color: tokenRoot.theme.accentCyan
                    font.bold: true
                    font.pixelSize: 11
                }
                Text {
                    text: qsTr("Git Flux is connected to your account, but without a GitHub Personal Access Token (PAT) it only returns public repos. To also show private and company repositories, enter a token.")
                    color: tokenRoot.theme.infoText
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
            }
            FluxActionButton {
                iconName: "key"
                text: qsTr("Enter token")
                variant: "primary"
                Layout.preferredHeight: 28
                onClicked: tokenRoot.requestShowTokenConfig()
            }
        }
    }

    // Success Banner: Token is active
    Rectangle {
        Layout.fillWidth: true
        visible: Boolean(tokenRoot.profilesVm && tokenRoot.profilesVm.activeProfileId !== "url" && tokenRoot.profilesVm.activeProfileHasToken && !tokenRoot.showTokenConfig)
        implicitHeight: authTipLayout.implicitHeight + 14
        color: tokenRoot.theme.successBg
        radius: 6
        border.color: tokenRoot.theme.success
        border.width: 1

        RowLayout {
            id: authTipLayout
            anchors.fill: parent
            anchors.margins: 8
            spacing: 8
            FluxIcon {
                theme: tokenRoot.theme
                name: "lock"
                size: 15
                color: tokenRoot.theme.successText
            }
            Text {
                text: qsTr("PAT token active (Argon2id + AES-256): access to all public and private repositories enabled.")
                color: tokenRoot.theme.successText
                font.bold: true
                font.pixelSize: 11
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            FluxActionButton {
                text: qsTr("Edit")
                variant: "success"
                Layout.preferredHeight: 24
                onClicked: tokenRoot.requestShowTokenConfig()
            }
        }
    }
}
