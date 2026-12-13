import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

// Plugins area: pinned search & status filter bar above clearly separated official plugin cards
// (Tokei, Gitleaks, git-cliff, ripgrep, git-filter-repo) with collapsible configuration drawers.
ColumnLayout {
    id: page

    readonly property FluxTheme theme: Theme

    property var pluginsVm: null
    property string customPathTargetPluginId: ""
    property string customPathCurrentValue: ""
    property string interpreterTargetPluginId: ""
    property string backupFolderTargetPluginId: ""
    property string statusFilter: "all" // "all" | "enabled" | "installed"
    property var expandedIds: ({})

    readonly property string searchQuery: searchField.text.trim().toLowerCase()

    readonly property var filteredPlugins: {
        const all = page.pluginsVm ? page.pluginsVm.plugins : [];
        const q = page.searchQuery;
        const sf = page.statusFilter;
        const out = [];
        for (let i = 0; i < all.length; ++i) {
            const p = all[i];
            if (sf === "enabled" && !p.enabled) continue;
            if (sf === "installed" && !p.isReady) continue;
            if (q.length > 0) {
                const hay = (
                    (p.displayName || "") + " " +
                    (p.id || "") + " " +
                    (p.summary || "") + " " +
                    (p.executableBaseName || "") + " " +
                    page.capabilityLabel(p.capability)
                ).toLowerCase();
                if (hay.indexOf(q) < 0) continue;
            }
            out.push(p);
        }
        return out;
    }

    spacing: 12

    function toggleExpanded(pluginId) {
        const next = {};
        for (const k in page.expandedIds) {
            next[k] = page.expandedIds[k];
        }
        next[pluginId] = !Boolean(next[pluginId]);
        page.expandedIds = next;
    }

    function pluginIcon(pluginId) {
        switch (pluginId) {
        case "tokei": return "lang-code";
        case "gitleaks": return "lock";
        case "git-cliff": return "file-text";
        case "ripgrep": return "search";
        case "git-filter-repo": return "history";
        default: return "grid";
        }
    }

    function pluginAccent(pluginId) {
        switch (pluginId) {
        case "tokei": return page.theme.accentCyan;
        case "gitleaks": return page.theme.warning;
        case "git-cliff": return page.theme.accentPurple;
        case "ripgrep": return page.theme.success;
        case "git-filter-repo": return page.theme.danger;
        default: return page.theme.accentBlue;
        }
    }

    function capabilityLabel(capability) {
        switch (capability) {
        case "code_stats": return qsTr("Code Stats");
        case "secret_scanner": return qsTr("Security");
        case "changelog_generator": return qsTr("Changelog");
        case "code_search": return qsTr("Search");
        case "history_rewriter": return qsTr("History");
        default: return qsTr("Plugin");
        }
    }

    function statusLabel(status) {
        switch (status) {
        case "installed_managed": return qsTr("Installed");
        case "detected_in_system": return qsTr("System PATH");
        case "custom_configured": return qsTr("Custom path");
        case "missing_binary": return qsTr("Binary missing");
        case "missing_runtime": return qsTr("Python missing");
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
        case "missing_runtime":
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
        case "missing_runtime":
            return page.theme.warningBg;
        case "error":
            return page.theme.dangerBg;
        default:
            return page.theme.surfaceElevated;
        }
    }

    // 1. Pinned Search + Filter Toolbar
    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        FluxTextField {
            id: searchField
            objectName: "pluginsSearchField"
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            placeholderText: qsTr("Search plugins by name, category, or tool...")
            showClearButton: true
        }

        FluxActionButton {
            objectName: "pluginsSearchButton"
            iconName: "search"
            text: qsTr("Search")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            onClicked: {
                searchField.forceActiveFocus();
                searchField.selectAll();
            }
        }

        FluxSegmentedControl {
            objectName: "pluginsStatusFilter"
            options: [
                { value: "all", label: qsTr("All") },
                { value: "enabled", label: qsTr("Enabled") },
                { value: "installed", label: qsTr("Installed") }
            ]
            currentValue: page.statusFilter
            onActivated: function (value) { page.statusFilter = value; }
        }

        FluxIconButton {
            objectName: "pluginsRefreshButton"
            iconName: "refresh"
            Layout.preferredWidth: 34
            Layout.preferredHeight: 34
            iconSize: 14
            cornerRadius: page.theme.radiusSm
            baseColor: page.theme.surfaceElevated
            borderColor: page.theme.border
            hoverBorderColor: page.theme.borderHighlight
            tooltipText: qsTr("Refresh plugin status")
            enabled: Boolean(page.pluginsVm && !page.pluginsVm.isInstalling)
            onClicked: if (page.pluginsVm) page.pluginsVm.refresh()
        }
    }

    // 2. Compact Official Trust Policy Strip
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: policyRow.implicitHeight + 14
        radius: page.theme.radiusSm
        color: page.theme.infoBg
        border.color: page.theme.border
        border.width: 1

        RowLayout {
            id: policyRow
            anchors.fill: parent
            anchors.margins: 7
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            spacing: 8

            FluxIcon {
                theme: page.theme
                name: "info"
                size: 14
                color: page.theme.infoText
            }

            Text {
                Layout.fillWidth: true
                text: qsTr("Official plugins use SHA-256 verified precompiled binaries or tools already available on your system PATH. Third-party plugins are disabled in this version.")
                color: page.theme.infoText
                font.pixelSize: page.theme.fontCaption
                wrapMode: Text.WordWrap
            }
        }
    }

    // 3. Live Feedback Banner (Error or Success)
    Rectangle {
        Layout.fillWidth: true
        visible: Boolean(page.pluginsVm && (page.pluginsVm.lastError.length > 0 || page.pluginsVm.lastSuccessMessage.length > 0))
        implicitHeight: feedbackRow.implicitHeight + 16
        radius: page.theme.radiusSm
        readonly property bool isError: Boolean(page.pluginsVm && page.pluginsVm.lastError.length > 0)
        color: isError ? page.theme.dangerBg : page.theme.successBg
        border.color: isError ? page.theme.danger : page.theme.success
        border.width: 1

        RowLayout {
            id: feedbackRow
            anchors.fill: parent
            anchors.margins: 8
            spacing: 8

            FluxIcon {
                theme: page.theme
                name: parent.parent.isError ? "error" : "success"
                size: 14
                color: parent.parent.isError ? page.theme.dangerText : page.theme.successText
            }

            Text {
                Layout.fillWidth: true
                text: page.pluginsVm
                    ? (page.pluginsVm.lastError.length > 0 ? page.pluginsVm.lastError : page.pluginsVm.lastSuccessMessage)
                    : ""
                color: parent.parent.isError ? page.theme.dangerText : page.theme.successText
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

    // 4. Scrollable Plugin Cards List
    Flickable {
        id: cardsFlick
        objectName: "pluginsCardsFlick"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        contentWidth: width
        contentHeight: cardsColumn.implicitHeight + 8
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height
        ScrollBar.vertical: FluxScrollBar {}

        ColumnLayout {
            id: cardsColumn
            width: cardsFlick.width - 10
            spacing: 14

            // Empty Search / Filter State
            Rectangle {
                Layout.fillWidth: true
                visible: page.filteredPlugins.length === 0
                implicitHeight: emptyCol.implicitHeight + 36
                radius: page.theme.radiusMd
                color: page.theme.card
                border.color: page.theme.border
                border.width: 1

                ColumnLayout {
                    id: emptyCol
                    anchors.centerIn: parent
                    spacing: 8

                    FluxIcon {
                        Layout.alignment: Qt.AlignHCenter
                        theme: page.theme
                        name: "search"
                        size: 22
                        color: page.theme.textMuted
                    }

                    Text {
                        Layout.alignment: Qt.AlignHCenter
                        text: qsTr("No plugins match the current search or filter.")
                        color: page.theme.textSecondary
                        font.pixelSize: page.theme.fontBody
                    }

                    FluxActionButton {
                        Layout.alignment: Qt.AlignHCenter
                        text: qsTr("Clear filters")
                        Layout.preferredHeight: 30
                        fontPixelSize: 11
                        onClicked: {
                            searchField.text = "";
                            page.statusFilter = "all";
                        }
                    }
                }
            }

            // Distinct Card per Official Plugin
            Repeater {
                model: page.filteredPlugins

                delegate: Rectangle {
                    id: pluginCard
                    objectName: "pluginCard_" + modelData.id

                    required property var modelData

                    readonly property bool isThisBusy: Boolean(page.pluginsVm && page.pluginsVm.busyPluginId === modelData.id)
                    readonly property bool isAnyBusy: Boolean(page.pluginsVm && page.pluginsVm.isInstalling)
                    readonly property bool expanded: Boolean(page.expandedIds && page.expandedIds[modelData.id])
                    readonly property color accentColor: page.pluginAccent(modelData.id)

                    Layout.fillWidth: true
                    implicitHeight: cardInner.implicitHeight
                    radius: page.theme.radiusMd
                    color: page.theme.card
                    border.color: modelData.enabled
                        ? Qt.alpha(pluginCard.accentColor, 0.55)
                        : page.theme.borderHighlight
                    border.width: 1
                    clip: true

                    // Left colored identity stripe
                    Rectangle {
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        width: 4
                        color: pluginCard.modelData.enabled
                            ? pluginCard.accentColor
                            : Qt.alpha(pluginCard.accentColor, 0.45)
                    }

                    ColumnLayout {
                        id: cardInner
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 4
                        spacing: 0

                        // ---- Card Header Band (elevated surface + bottom border)
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: headerRow.implicitHeight + 20
                            color: page.theme.surfaceElevated

                            RowLayout {
                                id: headerRow
                                anchors.fill: parent
                                anchors.leftMargin: 14
                                anchors.rightMargin: 14
                                anchors.topMargin: 10
                                anchors.bottomMargin: 10
                                spacing: 12

                                // Dedicated Plugin Icon Badge
                                Rectangle {
                                    Layout.preferredWidth: 34
                                    Layout.preferredHeight: 34
                                    radius: page.theme.radiusSm
                                    color: Qt.alpha(pluginCard.accentColor, 0.14)
                                    border.color: Qt.alpha(pluginCard.accentColor, 0.35)
                                    border.width: 1

                                    FluxIcon {
                                        anchors.centerIn: parent
                                        theme: page.theme
                                        name: page.pluginIcon(pluginCard.modelData.id)
                                        size: 16
                                        color: pluginCard.accentColor
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 4

                                    RowLayout {
                                        spacing: 6

                                        Text {
                                            text: pluginCard.modelData.displayName
                                            color: page.theme.textPrimary
                                            font.pixelSize: 14
                                            font.bold: true
                                        }

                                        // Capability tag
                                        Rectangle {
                                            radius: 4
                                            color: page.theme.surface
                                            border.color: page.theme.border
                                            border.width: 1
                                            implicitHeight: 19
                                            implicitWidth: capText.implicitWidth + 10

                                            Text {
                                                id: capText
                                                anchors.centerIn: parent
                                                text: page.capabilityLabel(pluginCard.modelData.capability)
                                                color: page.theme.textSecondary
                                                font.pixelSize: 10
                                                font.bold: true
                                            }
                                        }

                                        // Version chip
                                        Rectangle {
                                            radius: 4
                                            color: page.theme.surface
                                            border.color: page.theme.border
                                            border.width: 1
                                            implicitHeight: 19
                                            implicitWidth: verText.implicitWidth + 10

                                            Text {
                                                id: verText
                                                anchors.centerIn: parent
                                                text: "v" + (pluginCard.modelData.managedVersion.length > 0
                                                    ? pluginCard.modelData.managedVersion
                                                    : pluginCard.modelData.latestVersion)
                                                color: page.theme.textSecondary
                                                font.pixelSize: 10
                                                font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                                            }
                                        }

                                        // Status pill
                                        Rectangle {
                                            radius: 4
                                            color: page.statusBgColor(pluginCard.modelData.status)
                                            border.color: page.statusColor(pluginCard.modelData.status)
                                            border.width: 1
                                            implicitHeight: 19
                                            implicitWidth: statusText.implicitWidth + 10

                                            Text {
                                                id: statusText
                                                anchors.centerIn: parent
                                                text: page.statusLabel(pluginCard.modelData.status)
                                                color: page.statusColor(pluginCard.modelData.status)
                                                font.pixelSize: 10
                                                font.bold: true
                                            }
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: pluginCard.modelData.license.length > 0
                                            ? qsTr("Official • License: %1").arg(pluginCard.modelData.license)
                                            : qsTr("Official")
                                        color: page.theme.textMuted
                                        font.pixelSize: 10
                                    }
                                }

                                FluxCheckBox {
                                    objectName: "pluginEnableCheck_" + pluginCard.modelData.id
                                    text: qsTr("Enabled")
                                    checked: Boolean(pluginCard.modelData.enabled)
                                    enabled: !pluginCard.isAnyBusy && (Boolean(pluginCard.modelData.isReady) || Boolean(pluginCard.modelData.enabled))
                                    onToggled: {
                                        if (page.pluginsVm) {
                                            page.pluginsVm.setPluginEnabled(pluginCard.modelData.id, checked);
                                        }
                                    }
                                }
                            }

                            Rectangle {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: 1
                                color: page.theme.border
                            }
                        }

                        // ---- Card Body
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.margins: 14
                            spacing: 10

                            Text {
                                Layout.fillWidth: true
                                text: pluginCard.modelData.summary
                                color: page.theme.textSecondary
                                font.pixelSize: page.theme.fontCaption
                                wrapMode: Text.WordWrap
                            }

                            // Active Download / Install Progress
                            ColumnLayout {
                                Layout.fillWidth: true
                                visible: pluginCard.isThisBusy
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

                            // Primary Action Strip + Collapsible Configure Button
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                FluxActionButton {
                                    objectName: "pluginInstallBtn_" + pluginCard.modelData.id
                                    visible: Boolean(pluginCard.modelData.hasPrebuilt)
                                    iconName: "download"
                                    text: pluginCard.modelData.hasManagedInstall ? qsTr("Reinstall") : qsTr("Install")
                                    Layout.preferredHeight: 30
                                    fontPixelSize: 11
                                    enabled: !pluginCard.isAnyBusy
                                    onClicked: if (page.pluginsVm) page.pluginsVm.installPlugin(pluginCard.modelData.id)
                                }

                                FluxActionButton {
                                    objectName: "pluginUninstallBtn_" + pluginCard.modelData.id
                                    visible: Boolean(pluginCard.modelData.hasManagedInstall)
                                    iconName: "delete"
                                    text: qsTr("Uninstall")
                                    Layout.preferredHeight: 30
                                    fontPixelSize: 11
                                    enabled: !pluginCard.isAnyBusy
                                    onClicked: if (page.pluginsVm) page.pluginsVm.uninstallPlugin(pluginCard.modelData.id)
                                }

                                Text {
                                    Layout.fillWidth: true
                                    visible: pluginCard.modelData.resolvedBinaryPath.length > 0
                                    text: pluginCard.modelData.resolvedBinaryPath
                                    color: page.theme.textMuted
                                    font.pixelSize: 10
                                    font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
                                    elide: Text.ElideMiddle
                                }

                                Item {
                                    Layout.fillWidth: true
                                    visible: pluginCard.modelData.resolvedBinaryPath.length === 0
                                }

                                FluxActionButton {
                                    objectName: "pluginConfigureBtn_" + pluginCard.modelData.id
                                    iconName: pluginCard.expanded ? "chevron-up" : "chevron-down"
                                    text: pluginCard.expanded ? qsTr("Hide options") : qsTr("Configure")
                                    Layout.preferredHeight: 30
                                    fontPixelSize: 11
                                    onClicked: page.toggleExpanded(pluginCard.modelData.id)
                                }
                            }

                            // ---- Collapsible Configuration Drawer
                            Rectangle {
                                objectName: "pluginConfigDrawer_" + pluginCard.modelData.id
                                Layout.fillWidth: true
                                visible: pluginCard.expanded
                                implicitHeight: configCol.implicitHeight + 24
                                radius: page.theme.radiusSm
                                color: page.theme.surface
                                border.color: page.theme.border
                                border.width: 1

                                ColumnLayout {
                                    id: configCol
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 12

                                    // Binary Source Selector
                                    SettingsRow {
                                        Layout.fillWidth: true
                                        title: qsTr("Executable source")
                                        description: pluginCard.modelData.hasPrebuilt
                                            ? qsTr("Use GitFlux's SHA-256 verified binary, an existing binary in PATH, or a custom path.")
                                            : qsTr("No upstream precompiled binary is available for this platform. Select System PATH or Custom path.")

                                        FluxSegmentedControl {
                                            enabled: !pluginCard.isAnyBusy
                                            options: [
                                                { value: "managed", label: qsTr("Managed") },
                                                { value: "system", label: qsTr("System PATH") },
                                                { value: "custom", label: qsTr("Custom") }
                                            ]
                                            currentValue: pluginCard.modelData.binaryMode
                                            onActivated: function (value) {
                                                if (page.pluginsVm) {
                                                    page.pluginsVm.setBinaryMode(pluginCard.modelData.id, value);
                                                }
                                            }
                                        }
                                    }

                                    // System PATH Readout
                                    SettingsRow {
                                        Layout.fillWidth: true
                                        visible: pluginCard.modelData.binaryMode === "system"
                                        title: qsTr("Detected executable")
                                        description: pluginCard.modelData.detectedSystemPath.length > 0
                                            ? pluginCard.modelData.detectedSystemPath
                                            : qsTr("'%1' was not found in system PATH. Install it with your package manager or choose Custom.").arg(pluginCard.modelData.executableBaseName)
                                    }

                                    // Custom Path Input
                                    SettingsRow {
                                        Layout.fillWidth: true
                                        visible: pluginCard.modelData.binaryMode === "custom"
                                        title: qsTr("Custom executable path")
                                        description: qsTr("Absolute path to the '%1' executable.").arg(pluginCard.modelData.executableBaseName)
                                        controlWidth: 300

                                        FluxTextField {
                                            id: customPathField
                                            Layout.fillWidth: true
                                            placeholderText: qsTr("Choose executable...")
                                            onEditingFinished: {
                                                if (page.pluginsVm) {
                                                    page.pluginsVm.setCustomBinaryPath(pluginCard.modelData.id, text);
                                                }
                                            }

                                            Binding {
                                                target: customPathField
                                                property: "text"
                                                value: pluginCard.modelData.customBinaryPath
                                                when: !customPathField.activeFocus
                                            }
                                        }

                                        FluxActionButton {
                                            text: qsTr("Browse...")
                                            Layout.preferredHeight: 34
                                            fontPixelSize: 11
                                            onClicked: {
                                                page.customPathTargetPluginId = pluginCard.modelData.id;
                                                page.customPathCurrentValue = pluginCard.modelData.customBinaryPath;
                                                customBinaryDialog.open();
                                            }
                                        }
                                    }

                                    // Interpreter of script plugins (Python 3, never bundled)
                                    SettingsRow {
                                        Layout.fillWidth: true
                                        visible: pluginCard.modelData.runtime === "python3"
                                        title: qsTr("Python interpreter")
                                        description: pluginCard.modelData.runtimeInterpreterPath.length > 0
                                            ? qsTr("Python %1 at %2").arg(pluginCard.modelData.runtimeVersion)
                                                .arg(pluginCard.modelData.runtimeInterpreterPath)
                                            : qsTr("This plugin is a Python script: install Python %1 or newer, or choose an interpreter. Leave empty to look it up in PATH.")
                                                .arg(pluginCard.modelData.minRuntimeVersion)
                                        controlWidth: 300

                                        FluxTextField {
                                            id: interpreterField
                                            objectName: "pluginInterpreterField_" + pluginCard.modelData.id
                                            Layout.fillWidth: true
                                            placeholderText: qsTr("Auto-detect from PATH")
                                            onEditingFinished: {
                                                if (page.pluginsVm) {
                                                    page.pluginsVm.setInterpreterPath(pluginCard.modelData.id, text);
                                                }
                                            }

                                            Binding {
                                                target: interpreterField
                                                property: "text"
                                                value: pluginCard.modelData.interpreterPath || ""
                                                when: !interpreterField.activeFocus
                                            }
                                        }

                                        FluxActionButton {
                                            text: qsTr("Browse...")
                                            Layout.preferredHeight: 34
                                            fontPixelSize: 11
                                            onClicked: {
                                                page.interpreterTargetPluginId = pluginCard.modelData.id;
                                                interpreterDialog.open();
                                            }
                                        }
                                    }

                                    Rectangle {
                                        Layout.fillWidth: true
                                        height: 1
                                        color: page.theme.borderSubtle
                                    }

                                    // Tokei-specific Options
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        visible: pluginCard.modelData.id === "tokei"
                                        spacing: 12

                                        SettingsRow {
                                            Layout.fillWidth: true
                                            title: qsTr("Excluded patterns")
                                            description: qsTr("Comma-separated folders or glob patterns ignored by Tokei in every repository (e.g. build, dist, vendor). Exclusions for one repository are managed in the Code Statistics window.")
                                            controlWidth: 240

                                            FluxTextField {
                                                id: excludeField
                                                Layout.fillWidth: true
                                                placeholderText: qsTr("build, dist, vendor")
                                                onEditingFinished: {
                                                    if (page.pluginsVm) {
                                                        page.pluginsVm.setTokeiOptions(
                                                            text,
                                                            Boolean(pluginCard.modelData.includeHidden),
                                                            pluginCard.modelData.sortBy);
                                                    }
                                                }

                                                Binding {
                                                    target: excludeField
                                                    property: "text"
                                                    value: pluginCard.modelData.excludePatterns || ""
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
                                                checked: Boolean(pluginCard.modelData.includeHidden)
                                                onToggled: {
                                                    if (page.pluginsVm) {
                                                        page.pluginsVm.setTokeiOptions(
                                                            pluginCard.modelData.excludePatterns || "",
                                                            checked,
                                                            pluginCard.modelData.sortBy || "code");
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
                                                currentValue: pluginCard.modelData.sortBy || "code"
                                                onActivated: function (value) {
                                                    if (page.pluginsVm) {
                                                        page.pluginsVm.setTokeiOptions(
                                                            pluginCard.modelData.excludePatterns || "",
                                                            Boolean(pluginCard.modelData.includeHidden),
                                                            value);
                                                    }
                                                }
                                            }
                                        }
                                    }

                                    // Gitleaks-specific Options
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        visible: pluginCard.modelData.id === "gitleaks"
                                        spacing: 12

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
                                                currentValue: pluginCard.modelData.defaultScope || "working_tree"
                                                onActivated: function (value) {
                                                    if (page.pluginsVm) {
                                                        page.pluginsVm.setGitleaksOptions(value, Boolean(pluginCard.modelData.redactSecrets));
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
                                                checked: pluginCard.modelData.redactSecrets !== undefined
                                                    ? Boolean(pluginCard.modelData.redactSecrets) : true
                                                onToggled: {
                                                    if (page.pluginsVm) {
                                                        page.pluginsVm.setGitleaksOptions(
                                                            pluginCard.modelData.defaultScope || "working_tree", checked);
                                                    }
                                                }
                                            }
                                        }
                                    }

                                    // git-cliff-specific Options
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        visible: pluginCard.modelData.id === "git-cliff"
                                        spacing: 12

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
                                                currentValue: pluginCard.modelData.defaultScope || "unreleased"
                                                onActivated: function (value) {
                                                    if (page.pluginsVm) {
                                                        page.pluginsVm.setGitCliffOptions(value, Boolean(pluginCard.modelData.stripHeader));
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
                                                checked: Boolean(pluginCard.modelData.stripHeader)
                                                onToggled: {
                                                    if (page.pluginsVm) {
                                                        page.pluginsVm.setGitCliffOptions(
                                                            pluginCard.modelData.defaultScope || "unreleased", checked);
                                                    }
                                                }
                                            }
                                        }
                                    }

                                    // git-filter-repo: backups taken before every rewrite
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        visible: pluginCard.modelData.id === "git-filter-repo"
                                        spacing: 12

                                        SettingsRow {
                                            Layout.fillWidth: true
                                            title: qsTr("Backup folder")
                                            description: qsTr("A full backup of the repository (git bundle) is saved here before every rewrite. Leave empty for the default folder next to GitFlux's settings.")
                                            controlWidth: 300

                                            FluxTextField {
                                                id: backupDirField
                                                objectName: "pluginBackupDirField_" + pluginCard.modelData.id
                                                Layout.fillWidth: true
                                                placeholderText: qsTr("Default folder")
                                                onEditingFinished: {
                                                    if (page.pluginsVm) {
                                                        page.pluginsVm.setHistoryRewriteOptions(
                                                            text, pluginCard.modelData.keepBackups !== undefined
                                                                  ? pluginCard.modelData.keepBackups : 5);
                                                    }
                                                }

                                                Binding {
                                                    target: backupDirField
                                                    property: "text"
                                                    value: pluginCard.modelData.backupDirectory || ""
                                                    when: !backupDirField.activeFocus
                                                }
                                            }

                                            FluxActionButton {
                                                text: qsTr("Browse...")
                                                Layout.preferredHeight: 34
                                                fontPixelSize: 11
                                                onClicked: {
                                                    page.backupFolderTargetPluginId = pluginCard.modelData.id;
                                                    backupFolderDialog.keepBackups = pluginCard.modelData.keepBackups !== undefined
                                                        ? pluginCard.modelData.keepBackups : 5;
                                                    backupFolderDialog.open();
                                                }
                                            }
                                        }

                                        SettingsRow {
                                            Layout.fillWidth: true
                                            title: qsTr("Backups to keep")
                                            description: qsTr("Older backups of the same repository are deleted after a successful rewrite (0 keeps them all).")
                                            controlWidth: 120

                                            FluxTextField {
                                                id: keepBackupsField
                                                objectName: "pluginKeepBackupsField_" + pluginCard.modelData.id
                                                Layout.fillWidth: true
                                                validator: IntValidator { bottom: 0; top: 100 }
                                                onEditingFinished: {
                                                    if (page.pluginsVm) {
                                                        page.pluginsVm.setHistoryRewriteOptions(
                                                            pluginCard.modelData.backupDirectory || "", parseInt(text || "0"));
                                                    }
                                                }

                                                Binding {
                                                    target: keepBackupsField
                                                    property: "text"
                                                    value: String(pluginCard.modelData.keepBackups !== undefined
                                                                  ? pluginCard.modelData.keepBackups : 5)
                                                    when: !keepBackupsField.activeFocus
                                                }
                                            }
                                        }
                                    }

                                    // ripgrep-specific Options
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        visible: pluginCard.modelData.id === "ripgrep"
                                        spacing: 12

                                        SettingsRow {
                                            Layout.fillWidth: true
                                            title: qsTr("Default file globs")
                                            description: qsTr("Optional comma-separated globs applied when the search glob filter is empty.")
                                            controlWidth: 240

                                            FluxTextField {
                                                id: rgGlobsField
                                                Layout.fillWidth: true
                                                placeholderText: qsTr("*.cpp, *.hpp, !build/**")
                                                onEditingFinished: {
                                                    if (page.pluginsVm) {
                                                        page.pluginsVm.setRipgrepOptions(
                                                            text,
                                                            Boolean(pluginCard.modelData.includeHidden),
                                                            pluginCard.modelData.maxResults || 500);
                                                    }
                                                }

                                                Binding {
                                                    target: rgGlobsField
                                                    property: "text"
                                                    value: pluginCard.modelData.defaultGlobs || ""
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
                                                checked: Boolean(pluginCard.modelData.includeHidden)
                                                onToggled: {
                                                    if (page.pluginsVm) {
                                                        page.pluginsVm.setRipgrepOptions(
                                                            pluginCard.modelData.defaultGlobs || "",
                                                            checked,
                                                            pluginCard.modelData.maxResults || 500);
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    FileDialog {
        id: interpreterDialog
        title: qsTr("Select Python interpreter")
        onAccepted: {
            if (page.pluginsVm && page.interpreterTargetPluginId.length > 0) {
                page.pluginsVm.setInterpreterPath(
                    page.interpreterTargetPluginId,
                    UiUtils.urlToLocalPath(selectedFile));
            }
        }
    }

    FolderDialog {
        id: backupFolderDialog
        property int keepBackups: 5
        title: qsTr("Select backup folder")
        onAccepted: {
            if (page.pluginsVm && page.backupFolderTargetPluginId.length > 0) {
                page.pluginsVm.setHistoryRewriteOptions(UiUtils.urlToLocalPath(selectedFolder), backupFolderDialog.keepBackups);
            }
        }
    }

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
