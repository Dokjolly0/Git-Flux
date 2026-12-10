import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs
import "../themes"
import GitFlux.Native

Dialog {
    id: root
    readonly property FluxTheme theme: Theme
    readonly property FluxClipboard clipboard: FluxClipboard {}
    title: qsTr("Clone repository")
    modal: true
    // Fits the window (minimum height 640): the right panel scrolls when its content is taller
    height: Math.min(implicitHeight, Overlay.overlay ? Overlay.overlay.height - 32 : implicitHeight)
    // While cloning the dialog stays open (no Escape, no click outside): closing it reset the clone state
    // under the running clone
    closePolicy: (root.effectiveHubVm && root.effectiveHubVm.isCloning)
        ? Popup.NoAutoClose : (Popup.CloseOnEscape | Popup.CloseOnPressOutside)
    width: 820
    header: null
    anchors.centerIn: Overlay.overlay
    padding: 0
    topPadding: 0
    bottomPadding: 0
    leftPadding: 0
    rightPadding: 0

    property var hubVm: null
    readonly property var effectiveHubVm: root.hubVm !== null ? root.hubVm : ((typeof homeHubVm !== "undefined") ? homeHubVm : null)
    property var profilesVm: (typeof gitProfilesVm !== "undefined") ? gitProfilesVm : null

    property bool showTokenConfig: false
    property bool showRepoPicker: false
    property string selectedRepoFullName: ""
    property bool selectedRepoIsPrivate: false
    property bool repoTouched: false
    property bool destFolderMissing: false
    property bool urlMissing: false
    property bool sshGuideExpanded: true

    // Re-points the URL field at the selected repository after a protocol change (SSH <-> HTTPS).
    function refreshSelectedRepoUrl() {
        const nextUrl = (root.profilesVm && root.profilesVm.remoteReposModel)
            ? root.profilesVm.remoteReposModel.cloneUrlFor(root.selectedRepoFullName) : "";
        if (nextUrl.length > 0) {
            urlField.text = nextUrl;
        }
    }

    // Runs an action button of the troubleshooting guide. Returns a short feedback text.
    function runGuideAction(action, host) {
        if (!root.profilesVm) return "";
        if (action === "copyPublicKey") {
            return root.profilesVm.copyPublicKey(host) ? qsTr("Key copied to the clipboard") : qsTr("No public key found");
        }
        if (action === "recheckSsh") {
            root.profilesVm.recheckSsh();
            return qsTr("Checking…");
        }
        if (action === "useHttps") {
            root.profilesVm.chooseProtocol("https");
            root.refreshSelectedRepoUrl();
            if (root.effectiveHubVm && root.effectiveHubVm.cloneIssue.length > 0) {
                root.effectiveHubVm.resetCloneState();
            }
            return qsTr("Protocol set to HTTPS");
        }
        if (action === "openTokenConfig") {
            root.showTokenConfig = true;
            return "";
        }
        return "";
    }

    Connections {
        target: root.profilesVm
        function onSelectedProtocolChanged() {
            root.refreshSelectedRepoUrl();
        }
        function onSshCheckChanged() {
            // Key accepted now: an SSH error from the last clone attempt is no longer relevant.
            if (root.profilesVm.sshCheckState === "ok" && root.effectiveHubVm &&
                    root.effectiveHubVm.cloneIssue.indexOf("ssh") === 0 && !root.effectiveHubVm.isCloning) {
                root.effectiveHubVm.resetCloneState();
            }
        }
    }

    // While an SSH problem is shown, check again in the background: the user is likely fixing it
    // in the browser (adding the key) and shouldn't have to restart the app or press a button.
    readonly property bool sshIssueShown: Boolean(root.profilesVm && root.profilesVm.activeProfileId !== "url" &&
        root.profilesVm.sshCheckRelevant &&
        root.profilesVm.sshCheckState.length > 0 && root.profilesVm.sshCheckState !== "checking" &&
        root.profilesVm.sshCheckState !== "ok")

    Timer {
        interval: 10000
        repeat: true
        running: root.visible && root.sshIssueShown
        onTriggered: root.profilesVm.recheckSshIfFailing()
    }

    Connections {
        target: Application
        function onStateChanged() {
            if (Application.state === Qt.ApplicationActive && root.visible && root.sshIssueShown) {
                root.profilesVm.recheckSshIfFailing();
            }
        }
    }

    function resetFormAndCache() {
        urlField.text = "";
        destFolderField.text = "";
        dirNameField.text = "";
        displayNameField.text = "";
        selectedRepoFullName = "";
        selectedRepoIsPrivate = false;
        showTokenConfig = false;
        showRepoPicker = false;
        repoTouched = false;
        destFolderMissing = false;
        urlMissing = false;
        dirNameField.propertyModified = false;

        if (repoPicker) {
            repoPicker.clearSearch();
        }
        if (tokenConfigCard) {
            tokenConfigCard.clearTokenInput();
        }

        if (root.profilesVm) {
            if (root.profilesVm.remoteReposModel) {
                root.profilesVm.remoteReposModel.searchFilter = "";
            }
            root.profilesVm.clearCache();
        }

        if (root.effectiveHubVm) {
            root.effectiveHubVm.resetCloneState();
        }
    }

    onClosed: {
        root.resetFormAndCache();
    }

    onAboutToShow: {
        if (destFolderField.text.trim().length === 0 && root.effectiveHubVm && root.effectiveHubVm.lastCloneDestinationPath && root.effectiveHubVm.lastCloneDestinationPath.length > 0) {
            destFolderField.text = root.effectiveHubVm.lastCloneDestinationPath;
        }
    }

    function openWithDefaultFolder(defaultParentFolder) {
        root.resetFormAndCache();

        let initialFolder = "";
        if (defaultParentFolder && defaultParentFolder.length > 0) {
            initialFolder = defaultParentFolder;
        } else if (root.effectiveHubVm && root.effectiveHubVm.lastCloneDestinationPath && root.effectiveHubVm.lastCloneDestinationPath.length > 0) {
            initialFolder = root.effectiveHubVm.lastCloneDestinationPath;
        }
        destFolderField.text = initialFolder;

        if (root.profilesVm) {
            if (!root.profilesVm.activeProfileId || root.profilesVm.activeProfileId.length === 0 || root.profilesVm.activeProfileId === "url") {
                root.profilesVm.selectProfile("github");
            } else {
                root.profilesVm.refreshRepositories();
            }
            showRepoPicker = false;
        }

        root.open();
        if (typeof urlField !== "undefined" && urlField && urlField.visible) {
            urlField.forceActiveFocus();
        }
    }

    Connections {
        target: root.effectiveHubVm

        function onCloneCompleted(success) {
            if (success) {
                root.resetFormAndCache();
                root.close();
            }
        }
    }

    FolderDialog {
        id: cloneParentFolderDialog
        title: qsTr("Select the local destination folder")
        currentFolder: destFolderField.text.length > 0
            ? UiUtils.localPathToUrl(destFolderField.text)
            : (root.effectiveHubVm && root.effectiveHubVm.lastCloneDestinationPath && root.effectiveHubVm.lastCloneDestinationPath.length > 0
                ? UiUtils.localPathToUrl(root.effectiveHubVm.lastCloneDestinationPath)
                : "")
        onAccepted: {
            const selected = UiUtils.urlToLocalPath(cloneParentFolderDialog.selectedFolder);
            destFolderField.text = selected;
            root.destFolderMissing = false;
            if (root.effectiveHubVm) {
                root.effectiveHubVm.setLastCloneDestinationPath(selected);
            }
        }
    }

    // True when the selected provider is a self-hosted server added by hand (can be removed).
    readonly property bool activeProfileRemovable: {
        if (!root.profilesVm) return false;
        const list = root.profilesVm.profiles;
        for (let i = 0; i < list.length; ++i) {
            if (list[i].id === root.profilesVm.activeProfileId) return list[i].removable === true;
        }
        return false;
    }

    CustomServerPopup {
        id: customServerPopup
        profilesVm: root.profilesVm
        onServerAdded: {
            root.selectedRepoFullName = "";
            root.selectedRepoIsPrivate = false;
            urlField.text = "";
            root.showTokenConfig = false;
            root.showRepoPicker = true;
        }
    }

    background: FluxModalBackground {}

    contentItem: ColumnLayout {
        spacing: 0

        // ==========================================
        // 1. MODAL HEADER
        // ==========================================
        FluxModalHeader {
            Layout.fillWidth: true
            Layout.preferredHeight: 48
            iconName: "clone"
            titleText: qsTr("Clone repository")
            enabled: !(root.effectiveHubVm && root.effectiveHubVm.isCloning)
            onCloseRequested: {
                root.resetFormAndCache();
                root.close();
            }
        }

        // ==========================================
        // 2. MAIN TWO-COLUMN BODY (Sidebar + Content)
        // ==========================================
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // LEFT SIDEBAR: Stacked list of Git Servers/Providers
            ProviderSidebar {
                Layout.preferredWidth: 210
                Layout.fillHeight: true
                profilesVm: root.profilesVm
                onProfileSelected: function(profileId) {
                    if (root.profilesVm) {
                        root.profilesVm.selectProfile(profileId);
                        root.selectedRepoFullName = "";
                        root.selectedRepoIsPrivate = false;
                        urlField.text = "";
                        root.showRepoPicker = (profileId !== "url");
                    }
                }
                onAddCustomServerRequested: customServerPopup.openForNew()
            }

            // -------------------------------------------------------------
            // RIGHT MAIN CONTENT: Provider Details, Repositories & Path
            // -------------------------------------------------------------
            Flickable {
                id: rightContentFlick
                objectName: "cloneRightPanel"
                Layout.fillWidth: true
                Layout.fillHeight: true
                implicitHeight: rightContentLayout.implicitHeight + 24
                contentWidth: width
                contentHeight: rightContentLayout.implicitHeight + 24
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: FluxScrollBar {}

                ColumnLayout {
                    id: rightContentLayout
                    x: 16
                    y: 12
                    width: rightContentFlick.width - 32
                    spacing: 10

                    CloneProviderHeaderCard {
                        id: providerHeaderCard
                        Layout.fillWidth: true
                        theme: root.theme
                        profilesVm: root.profilesVm
                        effectiveHubVm: root.effectiveHubVm
                        activeProfileRemovable: root.activeProfileRemovable
                        showTokenConfig: root.showTokenConfig
                        sshGuideExpanded: root.sshGuideExpanded
                        onGuideActionRequested: (action, host) => providerHeaderCard.showGuideFeedback(root.runGuideAction(action, host))
                        onRefreshSelectedRepoUrlRequested: root.refreshSelectedRepoUrl()
                        onClearSelectedRepoRequested: {
                            root.selectedRepoFullName = "";
                            root.selectedRepoIsPrivate = false;
                            root.showTokenConfig = false;
                            root.showRepoPicker = false;
                            urlField.text = "";
                        }
                        onToggleTokenConfigRequested: root.showTokenConfig = !root.showTokenConfig
                        onToggleSshGuideRequested: root.sshGuideExpanded = !root.sshGuideExpanded
                    }

                    // B. EXPANDABLE TOKEN CONFIGURATION CARD & STATUS BANNERS
                    TokenConfigCard {
                        id: tokenConfigCard
                        Layout.fillWidth: true
                        profilesVm: root.profilesVm
                        showTokenConfig: root.showTokenConfig
                        onRequestShowTokenConfig: root.showTokenConfig = true
                        onRequestHideTokenConfig: root.showTokenConfig = false
                    }

                    // C. REPOSITORY SELECTOR & EXPANDABLE LIST
                    RemoteRepoPicker {
                        id: repoPicker
                        Layout.fillWidth: true
                        visible: root.profilesVm ? (root.profilesVm.activeProfileId !== "url") : false
                        profilesVm: root.profilesVm
                        selectedRepoFullName: root.selectedRepoFullName
                        selectedRepoIsPrivate: root.selectedRepoIsPrivate
                        selectedUrlText: urlField.text
                        showRepoPicker: root.showRepoPicker
                        repoTouched: root.repoTouched
                        onTogglePickerRequested: {
                            root.repoTouched = true;
                            root.showRepoPicker = !root.showRepoPicker;
                        }
                        onOpenPickerRequested: root.showRepoPicker = true
                        onInsertTokenRequested: root.showTokenConfig = true
                        onRepoChosen: function(fullName, isPrivate, cloneUrl, defaultDirName) {
                            root.selectedRepoFullName = fullName;
                            root.selectedRepoIsPrivate = isPrivate;
                            urlField.text = cloneUrl;
                            dirNameField.text = defaultDirName;
                            dirNameField.propertyModified = true;
                            root.showRepoPicker = false;
                            root.repoTouched = false;
                        }
                    }

                    // ---------------------------------------------------------
                    // D. DIRECT URL INPUT (Only in "URL Diretto" mode)
                    // ---------------------------------------------------------
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        visible: root.profilesVm ? (root.profilesVm.activeProfileId === "url") : false

                        Text {
                            text: qsTr("Remote repository URL (HTTPS or SSH):")
                            color: root.theme.textMuted
                            font.pixelSize: 12
                            font.bold: true
                        }

                        FluxTextField {
                            id: urlField
                            Layout.fillWidth: true
                            Layout.preferredHeight: 34
                            enabled: !(root.effectiveHubVm && root.effectiveHubVm.isCloning)
                            placeholderText: qsTr("e.g. https://github.com/user/project.git or git@github.com:...")
                            font.pixelSize: 13
                            backgroundColor: (root.urlMissing && urlField.text.trim().length === 0) ? root.theme.dangerBg : root.theme.inputBg
                            borderColor: (root.urlMissing && urlField.text.trim().length === 0) ? root.theme.danger : root.theme.border
                            onTextChanged: {
                                if (root.urlMissing && text.trim().length > 0) root.urlMissing = false;
                                if (root.effectiveHubVm && text.length > 0 && root.profilesVm && root.profilesVm.activeProfileId === "url") {
                                    const extracted = root.effectiveHubVm.extractRepoNameFromUrl(text);
                                    if (dirNameField.text.length === 0 || dirNameField.propertyModified !== true) {
                                        dirNameField.text = extracted;
                                    }
                                }
                            }
                            onAccepted: {
                                if (cloneButton.enabled) cloneButton.clicked();
                            }
                        }

                        // Warning when URL is missing in direct URL mode
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 32
                            visible: root.urlMissing && urlField.text.trim().length === 0 && (root.profilesVm && root.profilesVm.activeProfileId === "url")
                            color: root.theme.dangerBg
                            radius: 6
                            border.color: root.theme.danger
                            border.width: 1

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 8

                                Text {
                                    text: qsTr("Enter the URL of the remote repository to clone.")
                                    color: root.theme.dangerText
                                    font.pixelSize: 11
                                    font.bold: true
                                    Layout.fillWidth: true
                                }
                            }
                        }
                    }

                    // ---------------------------------------------------------
                    // E. LOCAL DESTINATION FOLDER
                    // ---------------------------------------------------------
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4

                        Text {
                            text: qsTr("Local destination folder:")
                            color: root.theme.textMuted
                            font.pixelSize: 12
                            font.bold: true
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            FluxTextField {
                                id: destFolderField
                                Layout.fillWidth: true
                                Layout.preferredHeight: 34
                                enabled: !(root.effectiveHubVm && root.effectiveHubVm.isCloning)
                                placeholderText: qsTr("Select the folder to download the project into...")
                                font.pixelSize: 13
                                backgroundColor: (root.destFolderMissing && destFolderField.text.trim().length === 0) ? root.theme.dangerBg : root.theme.inputBg
                                borderColor: (root.destFolderMissing && destFolderField.text.trim().length === 0) ? root.theme.danger : root.theme.border
                                onTextChanged: {
                                    if (root.destFolderMissing && text.trim().length > 0) root.destFolderMissing = false;
                                }
                                onAccepted: {
                                    if (cloneButton.enabled) cloneButton.clicked();
                                }
                            }

                            FluxActionButton {
                                text: qsTr("Browse...")
                                Layout.preferredHeight: 34
                                Layout.preferredWidth: 84
                                enabled: !(root.effectiveHubVm && root.effectiveHubVm.isCloning)
                                textColor: root.theme.accentCyan
                                onClicked: cloneParentFolderDialog.open()
                            }
                        }

                        // Prominent alert when destination folder is missing on clone attempt
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 38
                            visible: root.destFolderMissing && destFolderField.text.trim().length === 0
                            color: root.theme.dangerBg
                            radius: 6
                            border.color: root.theme.danger
                            border.width: 1

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                spacing: 8

                                Text {
                                    text: qsTr("Destination folder missing! Select where to download the repository:")
                                    color: root.theme.dangerText
                                    font.pixelSize: 11
                                    font.bold: true
                                    Layout.fillWidth: true
                                }

                                FluxActionButton {
                                    iconName: "folder-open"
                                    text: qsTr("Browse...")
                                    variant: "danger"
                                    Layout.preferredHeight: 26
                                    onClicked: {
                                        root.destFolderMissing = false;
                                        cloneParentFolderDialog.open();
                                    }
                                }
                            }
                        }
                    }

                    // ---------------------------------------------------------
                    // F. DIRECTORY NAME & CATALOG NAME
                    // ---------------------------------------------------------
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4

                            Text {
                                text: qsTr("Folder name:")
                                color: root.theme.textMuted
                                font.pixelSize: 12
                                font.bold: true
                            }

                            FluxTextField {
                                id: dirNameField
                                Layout.fillWidth: true
                                Layout.preferredHeight: 34
                                property bool propertyModified: false
                                enabled: !(root.effectiveHubVm && root.effectiveHubVm.isCloning)
                                placeholderText: qsTr("folder-name")
                                font.pixelSize: 13
                                onTextEdited: propertyModified = true
                                onAccepted: {
                                    if (cloneButton.enabled) cloneButton.clicked();
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4

                            Text {
                                text: qsTr("Catalog name (optional):")
                                color: root.theme.textMuted
                                font.pixelSize: 12
                            }

                            FluxTextField {
                                id: displayNameField
                                Layout.fillWidth: true
                                Layout.preferredHeight: 34
                                enabled: !(root.effectiveHubVm && root.effectiveHubVm.isCloning)
                                placeholderText: qsTr("How to show it in Git Flux")
                                font.pixelSize: 13
                                onAccepted: {
                                    if (cloneButton.enabled) cloneButton.clicked();
                                }
                            }
                        }
                    }

                    // Destination Path Preview
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 38
                        visible: destFolderField.text.trim().length > 0 && dirNameField.text.trim().length > 0 && !(root.effectiveHubVm && root.effectiveHubVm.isCloning)
                        color: root.theme.surface
                        radius: 6
                        border.color: root.theme.borderSubtle
                        border.width: 1

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 8

                            Text {
                                text: qsTr("Final folder:")
                                color: root.theme.textMuted
                                font.pixelSize: 11
                                font.bold: true
                            }

                            Text {
                                text: destFolderField.text.trim() + "/" + dirNameField.text.trim()
                                color: root.theme.accentCyan
                                font.pixelSize: 11
                                font.bold: true
                                elide: Text.ElideMiddle
                                Layout.fillWidth: true
                            }

                            Text {
                                text: qsTr("(Press 'Start cloning' to begin)")
                                color: root.theme.textMuted
                                font.pixelSize: 10
                                font.italic: true
                            }
                        }
                    }

                    CloneStatusSection {
                        id: cloneStatusSection
                        Layout.fillWidth: true
                        theme: root.theme
                        clipboard: root.clipboard
                        effectiveHubVm: root.effectiveHubVm
                        profilesVm: root.profilesVm
                        modalVisible: root.visible
                        onGuideActionRequested: (action, host) => cloneStatusSection.showGuideFeedback(root.runGuideAction(action, host))
                    }
                }
            }
        }

        // ==========================================
        // 3. MODAL FOOTER
        // ==========================================
        FluxModalFooter {
            Layout.fillWidth: true
            footerHeight: 54
            horizontalMargin: 18
            buttonSpacing: 10

            Item {
                Layout.fillWidth: true
            }

            FluxActionButton {
                text: qsTr("Cancel")
                Layout.preferredHeight: 36
                leftPadding: 16
                rightPadding: 16
                fontPixelSize: 12
                enabled: !(root.effectiveHubVm && root.effectiveHubVm.isCloning)
                onClicked: {
                    root.resetFormAndCache();
                    root.close();
                }
            }

            FluxActionButton {
                id: cloneButton
                Layout.preferredHeight: 36
                leftPadding: 18
                rightPadding: 18
                fontPixelSize: 12
                fontBold: true
                variant: (root.effectiveHubVm && root.effectiveHubVm.isCloning)
                    ? ""
                    : (urlField.text.trim().length > 0 ? "primary" : "")
                textColor: (root.effectiveHubVm && root.effectiveHubVm.isCloning)
                    ? root.theme.accentCyan
                    : (urlField.text.trim().length > 0 ? root.theme.selectionText : root.theme.textMuted)
                baseBorderColor: ((root.effectiveHubVm && root.effectiveHubVm.isCloning) || urlField.text.trim().length > 0)
                    ? root.theme.accentCyan
                    : root.theme.border
                text: (root.effectiveHubVm && root.effectiveHubVm.isCloning)
                    ? (root.effectiveHubVm.cloneProgressPercent > 0
                        ? (qsTr("%1% In progress...").arg(root.effectiveHubVm.cloneProgressPercent))
                        : qsTr("Cloning in progress..."))
                    : (root.selectedRepoFullName.length > 0
                        ? qsTr("Start cloning (%1)").arg((dirNameField.text.length > 0 ? dirNameField.text : root.selectedRepoFullName))
                        : qsTr("Start cloning"))
                enabled: !(root.effectiveHubVm && root.effectiveHubVm.isCloning)
                onClicked: {
                    if (urlField.text.trim().length === 0) {
                        if (root.profilesVm && root.profilesVm.activeProfileId === "url") {
                            root.urlMissing = true;
                            urlField.forceActiveFocus();
                        } else {
                            root.repoTouched = true;
                            root.showRepoPicker = true;
                            repoPicker.focusSearch();
                        }
                        return;
                    }
                    if (destFolderField.text.trim().length === 0) {
                        root.destFolderMissing = true;
                        destFolderField.forceActiveFocus();
                        return;
                    }
                    root.repoTouched = false;
                    root.destFolderMissing = false;
                    root.urlMissing = false;
                    const vm = root.effectiveHubVm;
                    if (vm) {
                        vm.cloneRepositoryAsync(
                            urlField.text.trim(),
                            destFolderField.text.trim(),
                            dirNameField.text.trim(),
                            displayNameField.text.trim()
                        );
                    }
                }
            }
        }
    }
}
