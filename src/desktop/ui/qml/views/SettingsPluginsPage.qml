import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

// Plugins area: manage officially supported GitFlux plugins, prebuilt binaries, system PATH / custom paths,
// and plugin-specific options (currently Tokei code statistics).
ColumnLayout {
    id: page

    readonly property FluxTheme theme: Theme

    property var pluginsVm: null
    property string customPathTargetPluginId: ""
    property string customPathCurrentValue: ""

    spacing: 18

    function statusLabel(status) {
        switch (status) {
        case "installed_managed": return qsTr("Installed");
        case "detected_in_system": return qsTr("System PATH");
        case "custom_configured": return qsTr("Custom path");
        case "missing_binary": return qsTr("Binary missing");
        case "error": return qsTr("Error");
        default: return qsTr("Not installed");
        }
    }

    function statusColor(status) {
        switch (status) {
        case "installed_managed":
        case "detected_in_system":
        case "custom_configured":
            return page.theme.successText;
        case "missing_binary":
            return page.theme.warningText;
        case "error":
            return page.theme.dangerText;
        default:
            return page.theme.textSecondary;
        }
    }

    function statusBgColor(status) {
        switch (status) {
        case "installed_managed":
        case "detected_in_system":
        case "custom_configured":
            return page.theme.successBg;
        case "missing_binary":
            return page.theme.warningBg;
        case "error":
            return page.theme.dangerBg;
        default:
            return page.theme.surfaceElevated;
        }
    }

    // Overview / Trust Policy Banner
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: policyRow.implicitHeight + 20
        radius: page.theme.radiusMd
        color: page.theme.infoBg
        border.color: page.theme.borderSubtle
        border.width: 1

        RowLayout {
            id: policyRow
            anchors.fill: parent
            anchors.margins: 10
            spacing: 10

            FluxIcon {
                theme: page.theme
                name: "info"
                size: 16
                color: page.theme.accentCyan
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: 2
            }

            Text {
                Layout.fillWidth: true
                text: qsTr("Official plugins use SHA-256 verified precompiled binaries or tools already available on your system PATH. Third-party plugins are disabled in this version.")
                color: page.theme.textSecondary
                font.pixelSize: page.theme.fontCaption
                wrapMode: Text.WordWrap
            }

            FluxActionButton {
                text: qsTr("Refresh")
                iconName: "refresh"
                Layout.preferredHeight: 30
                fontPixelSize: 11
                enabled: Boolean(page.pluginsVm && !page.pluginsVm.isInstalling)
                onClicked: if (page.pluginsVm) page.pluginsVm.refresh()
            }
        }
    }

    // Live Feedback Banner (Error or Success)
    Rectangle {
        Layout.fillWidth: true
        visible: Boolean(page.pluginsVm && (page.pluginsVm.lastError.length > 0 || page.pluginsVm.lastSuccessMessage.length > 0))
        implicitHeight: feedbackRow.implicitHeight + 18
        radius: page.theme.radiusMd
        readonly property bool isError: Boolean(page.pluginsVm && page.pluginsVm.lastError.length > 0)
        color: isError ? page.theme.dangerBg : page.theme.successBg
        border.color: isError ? page.theme.danger : page.theme.success
        border.width: 1

        RowLayout {
            id: feedbackRow
            anchors.fill: parent
            anchors.margins: 9
            spacing: 8

            FluxIcon {
                theme: page.theme
                name: parent.parent.isError ? "error" : "success"
                size: 14
                color: parent.parent.isError ? page.theme.danger : page.theme.success
            }

            Text {
                Layout.fillWidth: true
                text: page.pluginsVm
                    ? (page.pluginsVm.lastError.length > 0 ? page.pluginsVm.lastError : page.pluginsVm.lastSuccessMessage)
                    : ""
                color: page.theme.textPrimary
                font.pixelSize: page.theme.fontCaption
                wrapMode: Text.WordWrap
            }

            FluxIconButton {
                iconName: "close"
                Layout.preferredWidth: 22
                Layout.preferredHeight: 22
                iconSize: 12
                tooltipText: qsTr("Dismiss")
                onClicked: if (page.pluginsVm) page.pluginsVm.clearFeedback()
            }
        }
    }

    // Official Plugins List
    Repeater {
        model: page.pluginsVm ? page.pluginsVm.plugins : []

        delegate: SettingsSection {
            id: pluginSection

            required property var modelData

            readonly property bool isThisBusy: Boolean(page.pluginsVm && page.pluginsVm.busyPluginId === modelData.id)
            readonly property bool isAnyBusy: Boolean(page.pluginsVm && page.pluginsVm.isInstalling)

            Layout.fillWidth: true
            title: qsTr("Official plugin")

            // Header row: Name, Badges, Enable toggle
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4

                    RowLayout {
                        spacing: 8

                        Text {
                            text: pluginSection.modelData.displayName
                            color: page.theme.textPrimary
                            font.pixelSize: 14
                            font.bold: true
                        }

                        Rectangle {
                            radius: 4
                            color: page.theme.surfaceElevated
                            border.color: page.theme.border
                            border.width: 1
                            implicitHeight: 20
                            implicitWidth: verText.implicitWidth + 12

                            Text {
                                id: verText
                                anchors.centerIn: parent
                                text: "v" + (pluginSection.modelData.managedVersion.length > 0
                                    ? pluginSection.modelData.managedVersion
                                    : pluginSection.modelData.latestVersion)
                                color: page.theme.textSecondary
                                font.pixelSize: 10
                                font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                            }
                        }

                        Rectangle {
                            radius: 4
                            color: page.statusBgColor(pluginSection.modelData.status)
                            border.color: page.statusColor(pluginSection.modelData.status)
                            border.width: 1
                            implicitHeight: 20
                            implicitWidth: statusText.implicitWidth + 12

                            Text {
                                id: statusText
                                anchors.centerIn: parent
                                text: page.statusLabel(pluginSection.modelData.status)
                                color: page.statusColor(pluginSection.modelData.status)
                                font.pixelSize: 10
                                font.bold: true
                            }
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        text: pluginSection.modelData.summary
                        color: page.theme.textMuted
                        font.pixelSize: page.theme.fontCaption
                        wrapMode: Text.WordWrap
                    }

                    Text {
                        Layout.fillWidth: true
                        visible: pluginSection.modelData.license.length > 0
                        text: qsTr("License: %1").arg(pluginSection.modelData.license)
                        color: page.theme.textMuted
                        font.pixelSize: 10
                    }
                }

                FluxCheckBox {
                    objectName: "pluginEnableCheck_" + pluginSection.modelData.id
                    text: qsTr("Enabled")
                    checked: Boolean(pluginSection.modelData.enabled)
                    enabled: !pluginSection.isAnyBusy && (Boolean(pluginSection.modelData.isReady) || Boolean(pluginSection.modelData.enabled))
                    onToggled: {
                        if (page.pluginsVm) {
                            page.pluginsVm.setPluginEnabled(pluginSection.modelData.id, checked);
                        }
                    }
                }
            }

            // Progress bar while installing
            ColumnLayout {
                Layout.fillWidth: true
                visible: pluginSection.isThisBusy
                spacing: 6

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Text {
                        Layout.fillWidth: true
                        text: page.pluginsVm ? page.pluginsVm.installStageText : ""
                        color: page.theme.textSecondary
                        font.pixelSize: page.theme.fontCaption
                    }

                    FluxActionButton {
                        text: qsTr("Cancel")
                        Layout.preferredHeight: 26
                        fontPixelSize: 11
                        onClicked: if (page.pluginsVm) page.pluginsVm.cancelInstall()
                    }
                }

                ProgressBar {
                    Layout.fillWidth: true
                    implicitHeight: 6
                    indeterminate: !page.pluginsVm || page.pluginsVm.installProgress < 0
                    value: (page.pluginsVm && page.pluginsVm.installProgress >= 0) ? page.pluginsVm.installProgress : 0
                }
            }

            // Binary Source Selector
            SettingsRow {
                Layout.fillWidth: true
                title: qsTr("Executable source")
                description: pluginSection.modelData.hasPrebuilt
                    ? qsTr("Use GitFlux's SHA-256 verified binary, an existing binary in PATH, or a custom path.")
                    : qsTr("No upstream precompiled binary is available for this platform. Select System PATH or Custom path.")

                FluxSegmentedControl {
                    enabled: !pluginSection.isAnyBusy
                    options: [
                        { value: "managed", label: qsTr("Managed") },
                        { value: "system", label: qsTr("System PATH") },
                        { value: "custom", label: qsTr("Custom") }
                    ]
                    currentValue: pluginSection.modelData.binaryMode
                    onActivated: function (value) {
                        if (page.pluginsVm) {
                            page.pluginsVm.setBinaryMode(pluginSection.modelData.id, value);
                        }
                    }
                }
            }

            // Managed Install / Uninstall Controls
            SettingsRow {
                Layout.fillWidth: true
                visible: pluginSection.modelData.binaryMode === "managed"
                title: qsTr("Managed binary")
                description: pluginSection.modelData.resolvedBinaryPath.length > 0
                    ? pluginSection.modelData.resolvedBinaryPath
                    : (pluginSection.modelData.hasPrebuilt
                        ? qsTr("Download verified v%1 binary into GitFlux's managed plugin directory.").arg(pluginSection.modelData.latestVersion)
                        : qsTr("Not available as a managed download on this platform."))

                FluxActionButton {
                    objectName: "pluginInstallBtn_" + pluginSection.modelData.id
                    visible: Boolean(pluginSection.modelData.hasPrebuilt)
                    iconName: "download"
                    text: pluginSection.modelData.hasManagedInstall ? qsTr("Reinstall") : qsTr("Install")
                    Layout.preferredHeight: 32
                    fontPixelSize: 11
                    enabled: !pluginSection.isAnyBusy
                    onClicked: if (page.pluginsVm) page.pluginsVm.installPlugin(pluginSection.modelData.id)
                }

                FluxActionButton {
                    objectName: "pluginUninstallBtn_" + pluginSection.modelData.id
                    visible: Boolean(pluginSection.modelData.hasManagedInstall)
                    iconName: "delete"
                    text: qsTr("Uninstall")
                    Layout.preferredHeight: 32
                    fontPixelSize: 11
                    enabled: !pluginSection.isAnyBusy
                    onClicked: if (page.pluginsVm) page.pluginsVm.uninstallPlugin(pluginSection.modelData.id)
                }
            }

            // System PATH Readout
            SettingsRow {
                Layout.fillWidth: true
                visible: pluginSection.modelData.binaryMode === "system"
                title: qsTr("Detected executable")
                description: pluginSection.modelData.detectedSystemPath.length > 0
                    ? pluginSection.modelData.detectedSystemPath
                    : qsTr("'%1' was not found in system PATH. Install it with your package manager or choose Custom.").arg(pluginSection.modelData.executableBaseName)
            }

            // Custom Path Input
            SettingsRow {
                Layout.fillWidth: true
                visible: pluginSection.modelData.binaryMode === "custom"
                title: qsTr("Custom executable path")
                description: qsTr("Absolute path to the '%1' executable.").arg(pluginSection.modelData.executableBaseName)
                controlWidth: 320

                FluxTextField {
                    id: customPathField
                    Layout.fillWidth: true
                    placeholderText: qsTr("Choose executable...")
                    onEditingFinished: {
                        if (page.pluginsVm) {
                            page.pluginsVm.setCustomBinaryPath(pluginSection.modelData.id, text);
                        }
                    }

                    Binding {
                        target: customPathField
                        property: "text"
                        value: pluginSection.modelData.customBinaryPath
                        when: !customPathField.activeFocus
                    }
                }

                FluxActionButton {
                    text: qsTr("Browse...")
                    Layout.preferredHeight: 34
                    fontPixelSize: 11
                    onClicked: {
                        page.customPathTargetPluginId = pluginSection.modelData.id;
                        page.customPathCurrentValue = pluginSection.modelData.customBinaryPath;
                        customBinaryDialog.open();
                    }
                }
            }

            // Tokei-specific Options
            ColumnLayout {
                Layout.fillWidth: true
                visible: pluginSection.modelData.id === "tokei"
                spacing: 12

                Rectangle {
                    Layout.fillWidth: true
                    height: 1
                    color: page.theme.borderSubtle
                }

                SettingsRow {
                    Layout.fillWidth: true
                    title: qsTr("Excluded patterns")
                    description: qsTr("Comma-separated folders or glob patterns ignored by Tokei (e.g. build, dist, vendor).")
                    controlWidth: 260

                    FluxTextField {
                        id: excludeField
                        Layout.fillWidth: true
                        placeholderText: qsTr("build, dist, vendor")
                        onEditingFinished: {
                            if (page.pluginsVm) {
                                page.pluginsVm.setTokeiOptions(
                                    text,
                                    Boolean(pluginSection.modelData.includeHidden),
                                    pluginSection.modelData.sortBy);
                            }
                        }

                        Binding {
                            target: excludeField
                            property: "text"
                            value: pluginSection.modelData.excludePatterns || ""
                            when: !excludeField.activeFocus
                        }
                    }
                }

                SettingsRow {
                    Layout.fillWidth: true
                    title: qsTr("Include hidden files")
                    description: qsTr("Count dotfiles and hidden directories (--hidden).")

                    FluxCheckBox {
                        text: qsTr("Include hidden")
                        checked: Boolean(pluginSection.modelData.includeHidden)
                        onToggled: {
                            if (page.pluginsVm) {
                                page.pluginsVm.setTokeiOptions(
                                    pluginSection.modelData.excludePatterns || "",
                                    checked,
                                    pluginSection.modelData.sortBy || "code");
                            }
                        }
                    }
                }

                SettingsRow {
                    Layout.fillWidth: true
                    title: qsTr("Default sort order")
                    description: qsTr("Initial language ordering in the Code Statistics dialog.")

                    FluxSegmentedControl {
                        options: [
                            { value: "code", label: qsTr("Code") },
                            { value: "lines", label: qsTr("Lines") },
                            { value: "files", label: qsTr("Files") },
                            { value: "name", label: qsTr("Name") }
                        ]
                        currentValue: pluginSection.modelData.sortBy || "code"
                        onActivated: function (value) {
                            if (page.pluginsVm) {
                                page.pluginsVm.setTokeiOptions(
                                    pluginSection.modelData.excludePatterns || "",
                                    Boolean(pluginSection.modelData.includeHidden),
                                    value);
                            }
                        }
                    }
                }
            }

            // Gitleaks-specific Options
            ColumnLayout {
                Layout.fillWidth: true
                visible: pluginSection.modelData.id === "gitleaks"
                spacing: 12

                Rectangle {
                    Layout.fillWidth: true
                    height: 1
                    color: page.theme.borderSubtle
                }

                SettingsRow {
                    Layout.fillWidth: true
                    title: qsTr("Default scan scope")
                    description: qsTr("Initial scope selected when opening the Secret Scanner dialog.")

                    FluxSegmentedControl {
                        options: [
                            { value: "staged", label: qsTr("Staged") },
                            { value: "working_tree", label: qsTr("Working Tree") },
                            { value: "git_history", label: qsTr("Git History") }
                        ]
                        currentValue: pluginSection.modelData.defaultScope || "working_tree"
                        onActivated: function (value) {
                            if (page.pluginsVm) {
                                page.pluginsVm.setGitleaksOptions(value, Boolean(pluginSection.modelData.redactSecrets));
                            }
                        }
                    }
                }

                SettingsRow {
                    Layout.fillWidth: true
                    title: qsTr("Redact secrets")
                    description: qsTr("Pass --redact to Gitleaks and mask secret previews in reports (recommended).")

                    FluxCheckBox {
                        text: qsTr("Redact")
                        checked: pluginSection.modelData.redactSecrets !== undefined
                            ? Boolean(pluginSection.modelData.redactSecrets) : true
                        onToggled: {
                            if (page.pluginsVm) {
                                page.pluginsVm.setGitleaksOptions(
                                    pluginSection.modelData.defaultScope || "working_tree", checked);
                            }
                        }
                    }
                }
            }

            // git-cliff-specific Options
            ColumnLayout {
                Layout.fillWidth: true
                visible: pluginSection.modelData.id === "git-cliff"
                spacing: 12

                Rectangle {
                    Layout.fillWidth: true
                    height: 1
                    color: page.theme.borderSubtle
                }

                SettingsRow {
                    Layout.fillWidth: true
                    title: qsTr("Default changelog scope")
                    description: qsTr("Initial commit range used when generating a changelog.")

                    FluxSegmentedControl {
                        options: [
                            { value: "unreleased", label: qsTr("Unreleased") },
                            { value: "latest", label: qsTr("Latest Tag") },
                            { value: "all", label: qsTr("Full History") }
                        ]
                        currentValue: pluginSection.modelData.defaultScope || "unreleased"
                        onActivated: function (value) {
                            if (page.pluginsVm) {
                                page.pluginsVm.setGitCliffOptions(value, Boolean(pluginSection.modelData.stripHeader));
                            }
                        }
                    }
                }

                SettingsRow {
                    Layout.fillWidth: true
                    title: qsTr("Strip header")
                    description: qsTr("Omit the top-level changelog header (--strip header).")

                    FluxCheckBox {
                        text: qsTr("Strip header")
                        checked: Boolean(pluginSection.modelData.stripHeader)
                        onToggled: {
                            if (page.pluginsVm) {
                                page.pluginsVm.setGitCliffOptions(
                                    pluginSection.modelData.defaultScope || "unreleased", checked);
                            }
                        }
                    }
                }
            }

            // ripgrep-specific Options
            ColumnLayout {
                Layout.fillWidth: true
                visible: pluginSection.modelData.id === "ripgrep"
                spacing: 12

                Rectangle {
                    Layout.fillWidth: true
                    height: 1
                    color: page.theme.borderSubtle
                }

                SettingsRow {
                    Layout.fillWidth: true
                    title: qsTr("Default file globs")
                    description: qsTr("Optional comma-separated globs applied when the search glob filter is empty.")
                    controlWidth: 260

                    FluxTextField {
                        id: rgGlobsField
                        Layout.fillWidth: true
                        placeholderText: qsTr("*.cpp, *.hpp, !build/**")
                        onEditingFinished: {
                            if (page.pluginsVm) {
                                page.pluginsVm.setRipgrepOptions(
                                    text,
                                    Boolean(pluginSection.modelData.includeHidden),
                                    pluginSection.modelData.maxResults || 500);
                            }
                        }

                        Binding {
                            target: rgGlobsField
                            property: "text"
                            value: pluginSection.modelData.defaultGlobs || ""
                            when: !rgGlobsField.activeFocus
                        }
                    }
                }

                SettingsRow {
                    Layout.fillWidth: true
                    title: qsTr("Include hidden files")
                    description: qsTr("Search dotfiles and hidden folders (--hidden; .git is always excluded).")

                    FluxCheckBox {
                        text: qsTr("Include hidden")
                        checked: Boolean(pluginSection.modelData.includeHidden)
                        onToggled: {
                            if (page.pluginsVm) {
                                page.pluginsVm.setRipgrepOptions(
                                    pluginSection.modelData.defaultGlobs || "",
                                    checked,
                                    pluginSection.modelData.maxResults || 500);
                            }
                        }
                    }
                }
            }
        }
    }

    Item { Layout.fillHeight: true }

    FileDialog {
        id: customBinaryDialog
        title: qsTr("Select plugin executable")
        onAccepted: {
            if (page.pluginsVm && page.customPathTargetPluginId.length > 0) {
                page.pluginsVm.setCustomBinaryPath(
                    page.customPathTargetPluginId,
                    UiUtils.urlToLocalPath(selectedFile));
            }
        }
    }
}
