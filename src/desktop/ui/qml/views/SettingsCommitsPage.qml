import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

// Commits & Diff area: behaviour of the commit history and diff viewer.
ColumnLayout {
    id: page

    readonly property FluxTheme theme: Theme

    property var settingsVm: null
    readonly property var layoutCoordinator: (typeof workspaceSessionVm !== "undefined" && workspaceSessionVm)
        ? workspaceSessionVm.layoutCoordinator : null
    readonly property var diffOverrides: layoutCoordinator ? layoutCoordinator.diffOverrides : []

    function diffFieldLabel(field) {
        switch (field) {
        case "mode": return qsTr("view mode");
        case "contextLines": return qsTr("context lines");
        case "wrapCode": return qsTr("code wrapping");
        case "wrapMarkdown": return qsTr("Markdown wrapping");
        case "markdownPreview": return qsTr("Markdown preview");
        case "svgPreview": return qsTr("SVG preview");
        case "sidebarSide": return qsTr("sidebar position");
        default: return field;
        }
    }
    property bool customLimitExpanded: false

    readonly property int currentMaxLines: page.settingsVm ? page.settingsVm.diffMaxLines : 5000
    readonly property var presetValues: [2000, 5000, 15000, 0]
    readonly property bool isPresetValue: presetValues.indexOf(currentMaxLines) >= 0
    readonly property bool showingCustomLimit: customLimitExpanded || !isPresetValue
    readonly property string selectedLimitMode: showingCustomLimit ? "custom" : String(currentMaxLines)

    // Default diff context: -1 = full file
    property bool customContextExpanded: false
    readonly property int currentContextLines: page.settingsVm ? page.settingsVm.diffDefaultContextLines : 10
    readonly property var contextPresetValues: [3, 10, 25, 50, -1]
    readonly property bool isContextPreset: contextPresetValues.indexOf(currentContextLines) >= 0
    readonly property bool showingCustomContext: customContextExpanded || !isContextPreset
    readonly property string selectedContextMode: showingCustomContext ? "custom" : String(currentContextLines)

    function applyCustomContext() {
        if (!page.settingsVm) return;
        const parsed = parseInt(customContextField.text.trim(), 10);
        if (isNaN(parsed)) {
            customContextField.text = String(page.currentContextLines >= 0 ? page.currentContextLines : 10);
            return;
        }
        const clamped = Math.max(0, Math.min(5000, parsed));
        page.settingsVm.diffDefaultContextLines = clamped;
        customContextField.text = String(clamped);
        page.customContextExpanded = (page.contextPresetValues.indexOf(clamped) < 0);
    }

    function applyCustomDiffLimit() {
        if (!page.settingsVm) return;
        const parsed = parseInt(customLimitField.text.trim(), 10);
        if (isNaN(parsed)) {
            customLimitField.text = String(page.currentMaxLines > 0 ? page.currentMaxLines : 10000);
            return;
        }
        const clamped = Math.max(100, Math.min(1000000, parsed));
        page.settingsVm.diffMaxLines = clamped;
        customLimitField.text = String(clamped);
        page.customLimitExpanded = (page.presetValues.indexOf(clamped) < 0);
    }

    spacing: 20

    SettingsSection {
        Layout.fillWidth: true
        title: qsTr("Multi-commit selection")

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Selection scope")
            description: qsTr("Which commits can be selected together in the history graph. "
                              + "\"Single branch\" only allows commits on the same line (--first-parent) of one branch; "
                              + "\"Cross-branch\" also lets you select and compare commits of different branches. "
                              + "You can still toggle it from the selection banner.")

            FluxSegmentedControl {
                options: [
                    { value: "single_branch", label: qsTr("Single branch") },
                    { value: "cross_branch", label: qsTr("Cross-branch") }
                ]
                currentValue: page.settingsVm ? page.settingsVm.multiSelectScope : "single_branch"
                onActivated: function (value) {
                    if (page.settingsVm) page.settingsVm.multiSelectScope = value;
                }
            }
        }
    }

    SettingsSection {
        Layout.fillWidth: true
        title: qsTr("Commit list")

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Inline commit description")
            description: qsTr("Displays the commit description inline in the remaining space between the commit title and the author column.")

            FluxCheckBox {
                objectName: "showInlineCommitDescriptionCheck"
                text: qsTr("Enabled")
                checked: page.settingsVm ? page.settingsVm.showInlineCommitDescription : false
                onToggled: if (page.settingsVm) page.settingsVm.showInlineCommitDescription = checked
            }
        }
    }

    SettingsSection {
        Layout.fillWidth: true
        title: qsTr("Diff viewer")

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 10

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Maximum diff lines")
                    color: page.theme.textPrimary
                    font.pixelSize: page.theme.fontBody
                    font.bold: true
                    elide: Text.ElideRight
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Maximum number of lines rendered in a diff before truncating. "
                               + "Choose \"Full file\" to always inspect every line without truncation.")
                    color: page.theme.textMuted
                    font.pixelSize: page.theme.fontCaption
                    wrapMode: Text.WordWrap
                }
            }

            FluxSegmentedControl {
                objectName: "diffMaxLinesControl"
                options: [
                    { value: "2000", label: "2,000" },
                    { value: "5000", label: "5,000" },
                    { value: "15000", label: "15,000" },
                    { value: "0", label: qsTr("Full file") },
                    { value: "custom", label: qsTr("Custom") }
                ]
                currentValue: page.selectedLimitMode
                onActivated: function (value) {
                    if (value === "custom") {
                        page.customLimitExpanded = true;
                        if (customLimitField.text.trim().length === 0 || page.currentMaxLines === 0) {
                            customLimitField.text = String(page.currentMaxLines > 0 ? page.currentMaxLines : 10000);
                        }
                        customLimitField.forceActiveFocus();
                        customLimitField.selectAll();
                        return;
                    }
                    page.customLimitExpanded = false;
                    if (page.settingsVm) {
                        page.settingsVm.diffMaxLines = parseInt(value, 10);
                    }
                }
            }

            SettingsRow {
                Layout.fillWidth: true
                visible: page.showingCustomLimit
                title: qsTr("Custom line limit")
                description: qsTr("Allowed range: 100 – 1,000,000 lines.")

                FluxTextField {
                    id: customLimitField
                    objectName: "diffMaxLinesCustomField"
                    Layout.preferredWidth: 130
                    placeholderText: "10000"
                    validator: IntValidator { bottom: 100; top: 1000000 }
                    onEditingFinished: page.applyCustomDiffLimit()

                    Binding {
                        target: customLimitField
                        property: "text"
                        value: page.currentMaxLines > 0 ? String(page.currentMaxLines) : "10000"
                        when: !customLimitField.activeFocus
                    }
                }

                FluxActionButton {
                    objectName: "diffMaxLinesApplyButton"
                    text: qsTr("Apply")
                    Layout.preferredHeight: 34
                    fontPixelSize: 12
                    onClicked: page.applyCustomDiffLimit()
                }
            }
        }
    }

    SettingsSection {
        Layout.fillWidth: true
        title: qsTr("Diff defaults")

        Text {
            Layout.fillWidth: true
            text: qsTr("Every diff opens with these options. Changing them from the diff toolbar affects only the file on screen.")
            color: page.theme.textMuted
            font.pixelSize: page.theme.fontCaption
            wrapMode: Text.WordWrap
        }

        // A workspace that fixed some diff fields (Layout presets) keeps them: say so, and offer to drop them.
        RowLayout {
            objectName: "diffOverrideNotice"
            Layout.fillWidth: true
            visible: page.diffOverrides.length > 0
            spacing: 8
            Text {
                Layout.fillWidth: true
                text: page.layoutCoordinator
                    ? qsTr("The workspace %1 uses its own values for: %2.").arg(page.layoutCoordinator.targetName)
                        .arg(page.diffOverrides.map(page.diffFieldLabel).join(", "))
                    : ""
                color: page.theme.warningText
                font.pixelSize: page.theme.fontCaption
                wrapMode: Text.WordWrap
            }
            FluxActionButton {
                objectName: "diffUseShared"
                text: qsTr("Use shared diff values in this workspace")
                Layout.preferredHeight: 30
                onClicked: page.layoutCoordinator.resetSection("diff")
            }
        }

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("View mode")
            description: qsTr("Layout of the diff: unified (Inline), side by side (Split) or one card per change (Hunk).")

            FluxSegmentedControl {
                objectName: "diffDefaultViewModeControl"
                options: [
                    { value: "inline", label: "Inline" },
                    { value: "split", label: "Split" },
                    { value: "hunk", label: "Hunk" }
                ]
                currentValue: page.settingsVm ? page.settingsVm.diffDefaultViewMode : "split"
                onActivated: function (value) {
                    if (page.settingsVm) page.settingsVm.diffDefaultViewMode = value;
                }
            }
        }

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Sidebar position")
            description: qsTr("In the history of a file or of a selection, the commit list and the commit details form a "
                              + "sidebar next to the open diff. Drag the dividers to resize it: the sizes are kept.")

            FluxSegmentedControl {
                objectName: "diffSidebarSideControl"
                options: [
                    { value: "left", label: qsTr("Left") },
                    { value: "right", label: qsTr("Right") }
                ]
                currentValue: page.settingsVm ? page.settingsVm.diffSidebarSide : "left"
                onActivated: function (value) {
                    if (page.settingsVm) page.settingsVm.diffSidebarSide = value;
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 10

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Context lines")
                    color: page.theme.textPrimary
                    font.pixelSize: page.theme.fontBody
                    font.bold: true
                    elide: Text.ElideRight
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Unchanged lines shown around each change. \"Full file\" shows the whole file.")
                    color: page.theme.textMuted
                    font.pixelSize: page.theme.fontCaption
                    wrapMode: Text.WordWrap
                }
            }

            FluxSegmentedControl {
                objectName: "diffDefaultContextControl"
                options: [
                    { value: "3", label: "3" },
                    { value: "10", label: "10" },
                    { value: "25", label: "25" },
                    { value: "50", label: "50" },
                    { value: "-1", label: qsTr("Full file") },
                    { value: "custom", label: qsTr("Custom") }
                ]
                currentValue: page.selectedContextMode
                onActivated: function (value) {
                    if (value === "custom") {
                        page.customContextExpanded = true;
                        if (customContextField.text.trim().length === 0 || page.currentContextLines < 0) {
                            customContextField.text = String(page.currentContextLines >= 0 ? page.currentContextLines : 10);
                        }
                        customContextField.forceActiveFocus();
                        customContextField.selectAll();
                        return;
                    }
                    page.customContextExpanded = false;
                    if (page.settingsVm) {
                        page.settingsVm.diffDefaultContextLines = parseInt(value, 10);
                    }
                }
            }

            SettingsRow {
                Layout.fillWidth: true
                visible: page.showingCustomContext
                title: qsTr("Custom context")
                description: qsTr("Allowed range: 0 – 5,000 lines.")

                FluxTextField {
                    id: customContextField
                    objectName: "diffDefaultContextCustomField"
                    Layout.preferredWidth: 130
                    placeholderText: "10"
                    validator: IntValidator { bottom: 0; top: 5000 }
                    onEditingFinished: page.applyCustomContext()

                    Binding {
                        target: customContextField
                        property: "text"
                        value: page.currentContextLines >= 0 ? String(page.currentContextLines) : "10"
                        when: !customContextField.activeFocus
                    }
                }

                FluxActionButton {
                    objectName: "diffDefaultContextApplyButton"
                    text: qsTr("Apply")
                    Layout.preferredHeight: 34
                    fontPixelSize: 12
                    onClicked: page.applyCustomContext()
                }
            }
        }

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Wrap code lines")
            description: qsTr("Long lines of code wrap instead of scrolling horizontally.")

            FluxCheckBox {
                objectName: "diffWrapCodeCheck"
                text: qsTr("Enabled")
                checked: page.settingsVm ? page.settingsVm.diffWrapCode : false
                onToggled: if (page.settingsVm) page.settingsVm.diffWrapCode = checked
            }
        }

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Wrap Markdown lines")
            description: qsTr("Long lines of Markdown files wrap instead of scrolling horizontally.")

            FluxCheckBox {
                objectName: "diffWrapMarkdownCheck"
                text: qsTr("Enabled")
                checked: page.settingsVm ? page.settingsVm.diffWrapMarkdown : true
                onToggled: if (page.settingsVm) page.settingsVm.diffWrapMarkdown = checked
            }
        }

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Open Markdown as preview")
            description: qsTr("Markdown files open in the rendered preview instead of the code diff.")

            FluxCheckBox {
                objectName: "diffMarkdownPreviewCheck"
                text: qsTr("Enabled")
                checked: page.settingsVm ? page.settingsVm.diffMarkdownPreview : false
                onToggled: if (page.settingsVm) page.settingsVm.diffMarkdownPreview = checked
            }
        }

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Open SVG as image")
            description: qsTr("SVG files open in the image preview instead of the code diff.")

            FluxCheckBox {
                objectName: "diffSvgPreviewCheck"
                text: qsTr("Enabled")
                checked: page.settingsVm ? page.settingsVm.diffSvgPreview : false
                onToggled: if (page.settingsVm) page.settingsVm.diffSvgPreview = checked
            }
        }

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Author avatars from the remote server")
            description: qsTr("Looks up the avatar of commit authors on the server of the repository's remote (GitHub, GitLab, Gitea/Forgejo, Bitbucket), using the token saved for it, and the avatar of your own accounts in the saved profiles. Authors without an avatar show their initials.")

            FluxCheckBox {
                objectName: "onlineAvatarLookupCheck"
                text: qsTr("Enabled")
                checked: page.settingsVm ? page.settingsVm.onlineAvatarLookup : true
                onToggled: if (page.settingsVm) page.settingsVm.onlineAvatarLookup = checked
            }
        }

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Custom avatar")
            description: qsTr("Image shown for the commits of the e-mail addresses below, even with online avatars off.")

            FluxAvatarBadge {
                objectName: "customAvatarPreview"
                Layout.preferredWidth: 36
                Layout.preferredHeight: 36
                avatarUrl: page.settingsVm ? page.settingsVm.customAvatarUrl : ""
                initials: "?"
                initialsFontSize: 13
            }

            FluxActionButton {
                objectName: "customAvatarChooseButton"
                text: qsTr("Choose image...")
                Layout.preferredHeight: 36
                fontPixelSize: 12
                onClicked: customAvatarDialog.open()
            }

            FluxActionButton {
                objectName: "customAvatarRemoveButton"
                text: qsTr("Remove")
                visible: page.settingsVm ? page.settingsVm.customAvatarUrl.length > 0 : false
                Layout.preferredHeight: 36
                fontPixelSize: 12
                onClicked: if (page.settingsVm) page.settingsVm.clearCustomAvatarImage()
            }
        }

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Custom avatar e-mail addresses")
            description: qsTr("Addresses whose commits show the custom avatar, separated by commas. '*' matches any text, e.g. *@company.com.")
            controlWidth: 360

            FluxTextField {
                id: customAvatarEmailsField
                objectName: "customAvatarEmailsField"
                Layout.fillWidth: true
                placeholderText: qsTr("me@example.com, *@company.com")
                onEditingFinished: {
                    if (page.settingsVm)
                        page.settingsVm.customAvatarEmails = text.split(/[,;\s]+/).filter(e => e.length > 0);
                }

                // Keep the field in sync with the setting without breaking the binding while typing.
                Binding {
                    target: customAvatarEmailsField
                    property: "text"
                    value: page.settingsVm ? page.settingsVm.customAvatarEmails.join(", ") : ""
                    when: !customAvatarEmailsField.activeFocus
                }
            }
        }
    }

    Item { Layout.fillHeight: true }

    FileDialog {
        id: customAvatarDialog
        title: qsTr("Select the custom avatar image")
        nameFilters: [qsTr("Images (*.png *.jpg *.jpeg *.webp *.gif *.bmp)")]
        onAccepted: {
            if (page.settingsVm) page.settingsVm.setCustomAvatarImage(UiUtils.urlToLocalPath(selectedFile));
        }
    }
}
