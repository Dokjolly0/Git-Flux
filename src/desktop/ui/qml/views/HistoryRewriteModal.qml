import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

// History Cleanup modal backed by HistoryRewriteViewModel (git-filter-repo official plugin).
// Laid out like Settings: one sidebar entry per kind of change, each editing the plan directly (what is picked is
// what will be removed). Review runs the preflight checks and asks for the repository name; Done offers the
// lease-protected force push. Backups of past rewrites can be restored from the sidebar.
Dialog {
    id: root

    readonly property FluxTheme theme: Theme
    readonly property string monoFont: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"

    property var historyRewriteVm: null
    property string section: "files"
    property string filesMode: "remove"
    property bool showPatterns: false

    readonly property var vm: root.historyRewriteVm
    readonly property bool busy: Boolean(root.vm && root.vm.isBusy)
    readonly property string errorText: root.vm ? root.vm.errorMessage : ""
    readonly property string page: root.vm ? root.vm.page : "plan"
    readonly property bool hasPlan: Boolean(root.vm && root.vm.hasPlan)
    readonly property bool hasInventory: Boolean(root.vm && root.vm.hasInventory)
    readonly property var planState: root.vm ? root.vm.planState : ({})
    readonly property var counts: root.planState.counts || ({})
    readonly property var rewriteSummary: root.vm ? root.vm.rewriteSummary : ({})
    readonly property bool showSidebar: root.page === "plan" || root.page === "backups"

    readonly property var sections: [
        { key: "files", title: qsTr("Files and Folders"), iconName: "folder" },
        { key: "large", title: qsTr("Large Files"), iconName: "file-archive" },
        { key: "text", title: qsTr("Secrets in Files"), iconName: "key" },
        { key: "messages", title: qsTr("Commit Messages"), iconName: "commit" },
        { key: "authors", title: qsTr("Authors"), iconName: "blame" },
        { key: "structure", title: qsTr("Folder Structure"), iconName: "group" },
        { key: "tags", title: qsTr("Tags"), iconName: "tag" }
    ]

    signal openPluginSettingsRequested()
    // The history of the repository changed (rewrite or restore): the session must reload it.
    signal repositoryRewritten()

    function openForRepository(repoPath, repoName) {
        if (root.vm) root.vm.prepareRepository(repoPath, repoName);
        root.open();
        root.ensureInventory();
    }

    // The pickers need the inventory of the history: read it (with git) whenever the plan page shows without it.
    function ensureInventory() {
        if (root.vm && root.visible && root.page === "plan" && !root.hasInventory && !root.busy
                && root.errorText.length === 0) {
            root.vm.loadInventory();
        }
    }

    function formatDuration(ms) {
        const totalSeconds = Math.max(0, Math.floor((ms || 0) / 1000));
        const minutes = Math.floor(totalSeconds / 60);
        const seconds = totalSeconds % 60;
        return (minutes < 10 ? "0" + minutes : String(minutes)) + ":" + (seconds < 10 ? "0" + seconds : String(seconds));
    }

    function applyFiles() {
        if (root.vm) root.vm.applyPathSelection(root.filesMode === "keep", patternsArea.text);
    }

    title: qsTr("History Cleanup")
    modal: true
    // Sized on the window overlay, not on `parent` (a 0x0 Loader in the workspace): a size computed from it was
    // negative and pushed the dialog off-centre.
    width: Overlay.overlay ? Math.max(720, Math.min(1080, Overlay.overlay.width - 40)) : 1080
    height: Overlay.overlay ? Math.max(480, Math.min(720, Overlay.overlay.height - 40)) : 720
    padding: 0
    anchors.centerIn: Overlay.overlay
    closePolicy: root.busy ? Popup.NoAutoClose : (Popup.CloseOnEscape | Popup.CloseOnPressOutside)

    onClosed: {
        if (root.vm && (root.vm.busyTask === "inventory" || root.vm.busyTask === "preflight")) root.vm.cancel();
    }

    Connections {
        target: root.vm
        function onRepositoryRewritten() { root.repositoryRewritten(); }
        function onStateChanged() { root.ensureInventory(); }
        function onPlanChanged() {
            // The plan may change from elsewhere (secret scan, Clear All): the editors follow it unless in use.
            if (root.planState.pathMode) root.filesMode = root.planState.pathMode;
            // The size field is also a preview: it shows the plan's limit when there is one, and stays otherwise.
            if (!sizeField.activeFocus && (root.planState.stripBytes || 0) > 0) {
                sizeField.text = root.planState.stripInput || "";
                root.vm.largeFileModel.minBlobBytes = root.planState.stripBytes || 0;
            }
            if (!patternsArea.activeFocus) patternsArea.text = (root.planState.patterns || []).join("\n");
        }
    }

    background: FluxModalBackground {}

    // ---------------------------------------------------------------------------------------------------------
    // Cleanup presets: pick what a preset matches, preview it as a filter, keep your own presets
    // ---------------------------------------------------------------------------------------------------------

    Popup {
        id: presetsPopup
        objectName: "historyPresetsPopup"
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        // Escape closes it only with the focus.
        focus: true
        padding: 0
        width: Math.min(700, (parent ? parent.width : 700) - 60)
        height: Math.min(580, (parent ? parent.height : 580) - 60)
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        // -2 = the list, -1 = a new preset, otherwise the index of the preset being edited.
        property int editIndex: -2
        readonly property bool editing: presetsPopup.editIndex !== -2
        property string editError: ""
        // Presets that match something first, then the others; the order of the ViewModel inside each group.
        readonly property var presets: {
            const all = root.vm ? root.vm.cleanupPresets : [];
            return all.filter(p => p.matched).concat(all.filter(p => !p.matched));
        }

        function edit(preset) {
            presetsPopup.editError = "";
            presetsPopup.editIndex = preset ? preset.index : -1;
            presetName.text = preset ? preset.name : "";
            presetRules.text = preset ? preset.rules : "";
            presetReviewRules.text = preset ? preset.reviewRules : "";
            presetName.forceActiveFocus();
        }

        onOpened: {
            presetsPopup.editIndex = -2;
            if (root.vm) root.vm.refreshPresetMatches();
        }

        background: FluxModalBackground {}

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                Text {
                    Layout.fillWidth: true
                    text: presetsPopup.editIndex === -1 ? qsTr("New Preset")
                        : (presetsPopup.editing ? qsTr("Edit Preset") : qsTr("Cleanup Presets"))
                    color: root.theme.textPrimary
                    font.pixelSize: 15
                    font.bold: true
                }
                FluxIconButton {
                    iconName: "close"
                    tooltipText: qsTr("Close")
                    onClicked: presetsPopup.close()
                }
            }

            // --- List ---
            Text {
                Layout.fillWidth: true
                visible: !presetsPopup.editing
                text: qsTr("A preset selects what its rules (.gitignore syntax) match in the history; you can uncheck anything afterwards. Rules marked to review, such as bin/ or build/, often hold real files: what they match is added only when asked.")
                wrapMode: Text.WordWrap
                color: root.theme.textMuted
                font.pixelSize: root.theme.fontCaption
            }

            RowLayout {
                Layout.fillWidth: true
                visible: !presetsPopup.editing
                spacing: 10
                FluxCheckBox {
                    id: includeReviewCheck
                    objectName: "historyPresetsIncludeReview"
                    text: qsTr("Also add what the rules to review match")
                }
                Item { Layout.fillWidth: true }
                FluxActionButton {
                    objectName: "historyPresetsNew"
                    text: qsTr("New Preset")
                    iconName: "add"
                    Layout.preferredHeight: 28
                    onClicked: presetsPopup.edit(null)
                }
            }

            Card {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: !presetsPopup.editing

                ListView {
                    id: presetList
                    objectName: "historyPresetsList"
                    anchors.fill: parent
                    anchors.margins: 4
                    clip: true
                    spacing: 2
                    boundsBehavior: Flickable.StopAtBounds
                    model: presetsPopup.presets
                    ScrollBar.vertical: FluxScrollBar {}

                    delegate: Rectangle {
                        id: presetRow
                        required property var modelData
                        readonly property var p: presetRow.modelData
                        readonly property bool shown: Boolean(root.vm && root.vm.shownPreset === presetRow.p.index)
                        width: presetList.width
                        height: 62
                        radius: root.theme.radiusSm
                        color: presetRow.shown ? Qt.alpha(root.theme.accentBlue, 0.12)
                                               : (presetMouse.containsMouse ? root.theme.cardHover : "transparent")

                        MouseArea {
                            id: presetMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.NoButton
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 8
                            spacing: 8

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2

                                RowLayout {
                                    spacing: 6
                                    Text {
                                        text: presetRow.p.name
                                        textFormat: Text.PlainText
                                        color: presetRow.p.matched ? root.theme.textPrimary : root.theme.textSecondary
                                        font.pixelSize: 13
                                        font.bold: true
                                    }
                                    Rectangle {
                                        implicitHeight: 16
                                        implicitWidth: presetKind.implicitWidth + 10
                                        radius: 8
                                        color: root.theme.surfaceElevated
                                        Text {
                                            id: presetKind
                                            anchors.centerIn: parent
                                            text: presetRow.p.isGitignore ? qsTr("repository") : (presetRow.p.builtIn ? qsTr("built-in") : qsTr("yours"))
                                            color: root.theme.textMuted
                                            font.pixelSize: 10
                                        }
                                    }
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: {
                                        const p = presetRow.p;
                                        if (!p.counted) return qsTr("Counting...");
                                        if (!p.matched) return qsTr("Matches nothing in this history.");
                                        let text = p.safeFiles === 1 ? qsTr("1 file · %1").arg(p.safeSizeText)
                                                                     : qsTr("%1 files · %2").arg(p.safeFiles).arg(p.safeSizeText);
                                        if (p.reviewFiles > 0)
                                            text += " · " + qsTr("%1 to review · %2").arg(p.reviewFiles).arg(p.reviewSizeText);
                                        return text;
                                    }
                                    color: presetRow.p.matched ? root.theme.textSecondary : root.theme.textMuted
                                    font.pixelSize: root.theme.fontCaption
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: (presetRow.p.rules + (presetRow.p.reviewRules.length > 0 ? "\n" + presetRow.p.reviewRules : "")).split("\n").join("  ")
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    color: root.theme.textMuted
                                    font.family: root.monoFont
                                    font.pixelSize: 11
                                }
                            }

                            FluxIconButton {
                                iconName: presetRow.shown ? "eye-off" : "eye"
                                tooltipText: presetRow.shown ? qsTr("Stop showing its matches") : qsTr("Show only its matches in the list")
                                enabled: Boolean(presetRow.p.matched)
                                onClicked: {
                                    root.vm.showPresetMatches(presetRow.shown ? -1 : presetRow.p.index);
                                    if (!presetRow.shown) presetsPopup.close();
                                }
                            }
                            FluxIconButton {
                                visible: presetRow.p.editable
                                iconName: "edit"
                                tooltipText: qsTr("Edit")
                                onClicked: presetsPopup.edit(presetRow.p)
                            }
                            FluxIconButton {
                                iconName: "copy"
                                tooltipText: qsTr("Duplicate to change it")
                                onClicked: {
                                    const index = root.vm.duplicatePreset(presetRow.p.index);
                                    const copy = index >= 0 ? root.vm.cleanupPresets[index] : null;
                                    if (copy) presetsPopup.edit(copy);
                                }
                            }
                            FluxIconButton {
                                visible: presetRow.p.editable
                                iconName: "delete"
                                tooltipText: qsTr("Delete")
                                onClicked: root.vm.deletePreset(presetRow.p.index)
                            }
                            FluxActionButton {
                                objectName: "historyPresetAdd_" + presetRow.p.id
                                text: qsTr("Add")
                                variant: "primary"
                                Layout.preferredHeight: 28
                                enabled: Boolean(presetRow.p.counted && (presetRow.p.safeFiles > 0 || (includeReviewCheck.checked && presetRow.p.reviewFiles > 0)))
                                tooltipText: qsTr("Add what it matches to the selection")
                                onClicked: {
                                    if (root.vm.applyPreset(presetRow.p.index, includeReviewCheck.checked)) root.applyFiles();
                                }
                            }
                        }
                    }
                }
            }

            // --- Editor ---
            FluxTextField {
                id: presetName
                objectName: "historyPresetName"
                Layout.fillWidth: true
                visible: presetsPopup.editing
                placeholderText: qsTr("Name, e.g. Generated data")
            }
            Text {
                visible: presetsPopup.editing
                text: qsTr("Rules, one per line, as in a .gitignore (e.g. *.log, build/, !keep.log):")
                color: root.theme.textSecondary
                font.pixelSize: root.theme.fontCaption
            }
            Card {
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: presetsPopup.editing
                ScrollView {
                    anchors.fill: parent
                    anchors.margins: 6
                    TextArea {
                        id: presetRules
                        objectName: "historyPresetRules"
                        textFormat: TextEdit.PlainText
                        wrapMode: TextEdit.NoWrap
                        selectByMouse: true
                        color: root.theme.textPrimary
                        font.family: root.monoFont
                        font.pixelSize: 12
                        background: null
                    }
                }
            }
            Text {
                visible: presetsPopup.editing
                text: qsTr("Rules to review: shown, added only when asked:")
                color: root.theme.textSecondary
                font.pixelSize: root.theme.fontCaption
            }
            Card {
                Layout.fillWidth: true
                Layout.preferredHeight: 90
                visible: presetsPopup.editing
                ScrollView {
                    anchors.fill: parent
                    anchors.margins: 6
                    TextArea {
                        id: presetReviewRules
                        objectName: "historyPresetReviewRules"
                        textFormat: TextEdit.PlainText
                        wrapMode: TextEdit.NoWrap
                        selectByMouse: true
                        color: root.theme.textPrimary
                        font.family: root.monoFont
                        font.pixelSize: 12
                        background: null
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: presetsPopup.editing
                spacing: 10
                Text {
                    Layout.fillWidth: true
                    text: presetsPopup.editError
                    wrapMode: Text.WordWrap
                    color: root.theme.dangerText
                    font.pixelSize: root.theme.fontCaption
                }
                FluxActionButton {
                    text: qsTr("Cancel")
                    Layout.preferredHeight: 28
                    onClicked: presetsPopup.editIndex = -2
                }
                FluxActionButton {
                    objectName: "historyPresetSave"
                    text: qsTr("Save")
                    variant: "primary"
                    Layout.preferredHeight: 28
                    onClicked: {
                        const index = root.vm.savePreset(presetsPopup.editIndex, presetName.text, presetRules.text, presetReviewRules.text);
                        if (index < 0) {
                            presetsPopup.editError = root.errorText.length > 0 ? root.errorText
                                : qsTr("Give the preset a name and at least one rule.");
                            return;
                        }
                        presetsPopup.editIndex = -2;
                        root.vm.refreshPresetMatches();
                    }
                }
            }
        }
    }


    header: FluxModalHeader {
        iconName: "history"
        titleText: root.vm && root.vm.repositoryName.length > 0
            ? qsTr("History Cleanup — %1").arg(root.vm.repositoryName)
            : qsTr("History Cleanup")
        onCloseRequested: if (!root.busy) root.close()
    }

    // ---------------------------------------------------------------------------------------------------------
    // Reusable pieces
    // ---------------------------------------------------------------------------------------------------------

    component SectionHeader: ColumnLayout {
        id: sectionHeader
        property string title: ""
        property string description: ""
        Layout.fillWidth: true
        spacing: 4

        Text {
            Layout.fillWidth: true
            text: sectionHeader.title
            color: root.theme.textPrimary
            font.pixelSize: 15
            font.bold: true
        }
        Text {
            Layout.fillWidth: true
            visible: text.length > 0
            text: sectionHeader.description
            wrapMode: Text.WordWrap
            color: root.theme.textMuted
            font.pixelSize: root.theme.fontCaption
        }
    }

    // Checkbox look of FluxCheckBox with a third, "something inside is selected" state.
    component TriCheck: Rectangle {
        property int checkValue: 0 // 0 none, 1 checked, 2 partial
        property bool hovered: false
        implicitWidth: 16
        implicitHeight: 16
        radius: root.theme.radiusXs
        color: checkValue === 1 ? (hovered ? root.theme.accentBlueHover : root.theme.accentBlue)
                                : (hovered ? root.theme.cardHover : root.theme.inputBg)
        border.color: checkValue !== 0 ? root.theme.borderFocus : (hovered ? root.theme.borderHighlight : root.theme.border)
        border.width: 1

        FluxIcon {
            anchors.centerIn: parent
            theme: root.theme
            name: parent.checkValue === 2 ? "remove" : "check"
            size: 11
            color: parent.checkValue === 1 ? root.theme.selectionText : root.theme.accentCyan
            visible: parent.checkValue !== 0
        }
    }

    component Card: Rectangle {
        radius: root.theme.radiusMd
        color: root.theme.card
        border.color: root.theme.borderSubtle
        border.width: 1
        clip: true
    }

    component EmptyText: Text {
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        color: root.theme.textMuted
        font.pixelSize: root.theme.fontCaption
    }

    // Popup with one checkbox per item, for the multi-choice filters (types, authors).
    component ChoicePopup: Popup {
        id: choice
        property var items: [] // [{ key, label, detail }]
        property var chosen: [] // keys
        property string emptyText: ""
        signal toggledKey(var key)
        padding: 6
        width: 300
        height: Math.min(360, choiceList.contentHeight + 12 + (choice.items.length === 0 ? 40 : 0))
        background: Rectangle {
            color: root.theme.surfaceElevated
            border.color: root.theme.border
            border.width: 1
            radius: root.theme.radiusMd
        }

        ListView {
            id: choiceList
            anchors.fill: parent
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: choice.items
            ScrollBar.vertical: FluxScrollBar {}
            delegate: Rectangle {
                id: choiceRow
                required property var modelData
                readonly property bool isChosen: choice.chosen.indexOf(choiceRow.modelData.key) >= 0
                width: choiceList.width
                height: 28
                radius: root.theme.radiusSm
                color: choiceMouse.containsMouse ? root.theme.cardHover : "transparent"

                MouseArea {
                    id: choiceMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: choice.toggledKey(choiceRow.modelData.key)
                }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 8
                    TriCheck {
                        checkValue: choiceRow.isChosen ? 1 : 0
                        hovered: choiceMouse.containsMouse
                    }
                    Text {
                        Layout.fillWidth: true
                        text: choiceRow.modelData.label
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: root.theme.textPrimary
                        font.pixelSize: 12
                    }
                    Text {
                        text: choiceRow.modelData.detail || ""
                        color: root.theme.textMuted
                        font.pixelSize: 11
                    }
                }
            }
        }
        EmptyText {
            anchors.centerIn: parent
            width: parent.width - 20
            visible: choice.items.length === 0
            text: choice.emptyText
        }
    }

    // Every path of the history, as a flat list or a tree, with search and filters. `pathList` is a
    // HistoryPathListModel.
    component PathPicker: ColumnLayout {
        id: picker
        property var pathList: null
        property bool treeToggle: true
        property bool sortToggle: true
        property bool showMaxBlob: false
        // Status, type, size and author filters, preset chip, bulk selection.
        property bool showFilters: false
        property string emptyText: qsTr("No path matches the search.")
        signal toggled(int row)

        readonly property bool checkable: Boolean(picker.pathList && picker.pathList.selectionMode !== "none")
        readonly property bool multi: Boolean(picker.pathList && picker.pathList.selectionMode === "multi")
        readonly property bool tree: Boolean(picker.pathList && picker.pathList.viewMode === "tree")
        readonly property bool filtering: Boolean(picker.pathList && picker.pathList.filtersActive)
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            FluxTextField {
                objectName: "historyPathSearch"
                Layout.fillWidth: true
                placeholderText: qsTr("Search paths...")
                showClearButton: true
                text: picker.pathList ? picker.pathList.filterText : ""
                onTextChanged: if (picker.pathList && picker.pathList.filterText !== text) picker.pathList.filterText = text
            }

            FluxSegmentedControl {
                visible: picker.sortToggle && !picker.tree
                options: [
                    { value: "name", label: qsTr("Name") },
                    { value: "size", label: qsTr("Size") }
                ]
                currentValue: picker.pathList ? picker.pathList.sortMode : "name"
                onActivated: function (value) { if (picker.pathList) picker.pathList.sortMode = value; }
            }

            FluxSegmentedControl {
                objectName: "historyPathViewMode"
                visible: picker.treeToggle
                options: [
                    { value: "flat", label: qsTr("List") },
                    { value: "tree", label: qsTr("Tree") }
                ]
                currentValue: picker.pathList ? picker.pathList.viewMode : "flat"
                onActivated: function (value) { if (picker.pathList) picker.pathList.viewMode = value; }
            }
        }

        Flow {
            Layout.fillWidth: true
            visible: picker.showFilters
            spacing: 8

            FluxSegmentedControl {
                objectName: "historyPathStatusFilter"
                options: [
                    { value: "all", label: qsTr("All") },
                    { value: "inHead", label: qsTr("In HEAD") },
                    { value: "historyOnly", label: qsTr("Only in history") }
                ]
                currentValue: picker.pathList ? picker.pathList.statusFilter : "all"
                onActivated: function (value) { if (picker.pathList) picker.pathList.statusFilter = value; }
            }

            FluxActionButton {
                id: typeButton
                objectName: "historyPathTypeFilter"
                height: 28
                iconName: "file-code"
                text: {
                    const n = picker.pathList ? picker.pathList.typeFilter.length : 0;
                    return n === 0 ? qsTr("Type") : qsTr("Type (%1)").arg(n);
                }
                variant: picker.pathList && picker.pathList.typeFilter.length > 0 ? "primary" : ""
                onClicked: typePopup.open()

                ChoicePopup {
                    id: typePopup
                    y: typeButton.height + 4
                    items: {
                        const list = [];
                        const types = picker.pathList ? picker.pathList.availableTypes : [];
                        for (let i = 0; i < types.length; ++i)
                            list.push({ key: types[i].key, label: types[i].label,
                                        detail: qsTr("%1 files · %2").arg(types[i].fileCount).arg(types[i].sizeText) });
                        return list;
                    }
                    chosen: picker.pathList ? picker.pathList.typeFilter : []
                    emptyText: qsTr("No file in the history.")
                    onToggledKey: function (key) { picker.pathList.toggleType(key); }
                }
            }

            FluxActionButton {
                id: authorButton
                objectName: "historyPathAuthorFilter"
                height: 28
                iconName: "blame"
                text: {
                    const n = picker.pathList ? picker.pathList.authorFilter.length : 0;
                    return n === 0 ? qsTr("Author") : qsTr("Author (%1)").arg(n);
                }
                variant: picker.pathList && picker.pathList.authorFilter.length > 0 ? "primary" : ""
                onClicked: authorPopup.open()

                ChoicePopup {
                    id: authorPopup
                    y: authorButton.height + 4
                    width: 360
                    items: {
                        const list = [];
                        const ids = root.vm ? root.vm.identities : [];
                        for (let i = 0; i < ids.length; ++i)
                            list.push({ key: i, label: ids[i].name + " <" + ids[i].email + ">",
                                        detail: ids[i].commits === 1 ? qsTr("1 commit") : qsTr("%1 commits").arg(ids[i].commits) });
                        return list;
                    }
                    chosen: picker.pathList ? picker.pathList.authorFilter : []
                    emptyText: qsTr("No author in the history.")
                    onToggledKey: function (key) { picker.pathList.toggleAuthor(key); }
                }
            }

            FluxTextField {
                id: minSizeField
                objectName: "historyPathMinSize"
                width: 130
                height: 28
                placeholderText: qsTr("Bigger than...")
                showClearButton: true
                text: ""
                onTextChanged: {
                    if (!picker.pathList || !root.vm) return;
                    const bytes = root.vm.sizeTextToBytes(text);
                    picker.pathList.minBlobBytes = text.trim().length === 0 ? 0 : Math.max(0, bytes);
                }
                Connections {
                    target: picker.pathList
                    // Cleared from elsewhere (Clear Filters).
                    function onViewChanged() {
                        if (picker.pathList && picker.pathList.minBlobBytes === 0 && minSizeField.text.length > 0
                                && root.vm && root.vm.sizeTextToBytes(minSizeField.text) > 0)
                            minSizeField.text = "";
                    }
                }
            }

            Rectangle {
                objectName: "historyPathPresetChip"
                visible: Boolean(picker.pathList && picker.pathList.presetFilter.length > 0)
                height: 28
                width: presetChipRow.implicitWidth + 16
                radius: 14
                color: Qt.alpha(root.theme.accentBlue, 0.18)
                border.color: root.theme.borderFocus
                border.width: 1

                RowLayout {
                    id: presetChipRow
                    anchors.centerIn: parent
                    spacing: 6
                    Text {
                        text: picker.pathList ? qsTr("Preset: %1").arg(picker.pathList.presetFilter) : ""
                        textFormat: Text.PlainText
                        color: root.theme.textPrimary
                        font.pixelSize: 12
                    }
                    FluxIcon {
                        theme: root.theme
                        name: "close"
                        size: 12
                        color: root.theme.textSecondary
                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -4
                            cursorShape: Qt.PointingHandCursor
                            onClicked: picker.pathList.clearPresetFilter()
                        }
                    }
                }
            }

            FluxActionButton {
                objectName: "historyPathClearFilters"
                visible: Boolean(picker.pathList && picker.pathList.activeFilterCount > 0)
                height: 28
                text: qsTr("Clear Filters")
                onClicked: picker.pathList.clearFilters()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: picker.showFilters && picker.filtering
            spacing: 8

            Text {
                objectName: "historyPathVisibleCount"
                Layout.fillWidth: true
                text: picker.pathList ? qsTr("%1 of %2 files shown").arg(picker.pathList.visibleFileCount).arg(picker.pathList.totalFiles) : ""
                color: root.theme.textMuted
                font.pixelSize: root.theme.fontCaption
            }
            FluxActionButton {
                objectName: "historyPathSelectVisible"
                visible: picker.multi
                Layout.preferredHeight: 26
                text: qsTr("Select Shown")
                enabled: Boolean(picker.pathList && picker.pathList.visibleFileCount > 0)
                onClicked: {
                    picker.pathList.selectVisible();
                    picker.toggled(-1);
                }
            }
            FluxActionButton {
                objectName: "historyPathUnselectVisible"
                visible: picker.multi
                Layout.preferredHeight: 26
                text: qsTr("Unselect Shown")
                enabled: Boolean(picker.pathList && picker.pathList.selectedCount > 0)
                onClicked: {
                    picker.pathList.unselectVisible();
                    picker.toggled(-1);
                }
            }
        }

        Card {
            Layout.fillWidth: true
            Layout.fillHeight: true

            ListView {
                id: pathListView
                objectName: "historyPathList"
                anchors.fill: parent
                anchors.margins: 4
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: picker.pathList
                reuseItems: true
                ScrollBar.vertical: FluxScrollBar {}

                delegate: Rectangle {
                    id: pathRow
                    required property int index
                    required property string path
                    required property string name
                    required property int depth
                    required property bool isDirectory
                    required property bool inHead
                    required property string sizeText
                    required property string maxBlobText
                    required property int fileCount
                    required property bool expanded
                    required property bool hasChildren
                    required property int checkState
                    required property int deletedFileCount
                    required property string deletedSizeText
                    required property int matchCount
                    required property bool presetReview

                    width: pathListView.width
                    height: 28
                    radius: root.theme.radiusSm
                    color: pathRow.checkState === 1 ? Qt.alpha(root.theme.accentBlue, 0.18)
                                                    : (rowMouse.containsMouse ? root.theme.cardHover : "transparent")

                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: picker.checkable ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: {
                            if (!picker.checkable || !picker.pathList) return;
                            picker.pathList.toggleChecked(pathRow.index);
                            picker.toggled(pathRow.index);
                        }
                        onDoubleClicked: {
                            if (!picker.tree || !pathRow.hasChildren || !picker.pathList) return;
                            // The first click of the double click has toggled the folder: opening it changes nothing.
                            if (picker.checkable) {
                                picker.pathList.revertLastToggle();
                                picker.toggled(pathRow.index);
                            }
                            picker.pathList.toggleExpanded(pathRow.index);
                        }
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8 + pathRow.depth * 16
                        anchors.rightMargin: 10
                        spacing: 6

                        TriCheck {
                            visible: picker.checkable
                            checkValue: pathRow.checkState
                            hovered: rowMouse.containsMouse
                        }

                        Item {
                            visible: picker.tree
                            implicitWidth: 14
                            implicitHeight: 14

                            FluxIcon {
                                anchors.centerIn: parent
                                visible: pathRow.hasChildren
                                theme: root.theme
                                name: pathRow.expanded ? "chevron-down" : "chevron-right"
                                size: 13
                                color: root.theme.textMuted
                            }
                            MouseArea {
                                anchors.fill: parent
                                enabled: pathRow.hasChildren
                                cursorShape: Qt.PointingHandCursor
                                onClicked: if (picker.pathList) picker.pathList.toggleExpanded(pathRow.index)
                            }
                        }

                        FluxIcon {
                            theme: root.theme
                            name: pathRow.isDirectory ? (pathRow.expanded && picker.tree ? "folder-open" : "folder") : "file"
                            size: 14
                            color: pathRow.isDirectory ? root.theme.accentCyan : root.theme.textSecondary
                        }

                        Text {
                            Layout.fillWidth: true
                            text: pathRow.name + (pathRow.isDirectory ? "/" : "")
                            textFormat: Text.PlainText
                            color: pathRow.inHead ? root.theme.textPrimary : root.theme.textSecondary
                            font.pixelSize: 12
                            elide: picker.tree ? Text.ElideRight : Text.ElideMiddle
                        }

                        Rectangle {
                            visible: pathRow.presetReview
                            implicitHeight: 16
                            implicitWidth: reviewLabel.implicitWidth + 10
                            radius: 8
                            color: Qt.alpha(root.theme.warningText, 0.18)

                            Text {
                                id: reviewLabel
                                anchors.centerIn: parent
                                text: qsTr("to review")
                                color: root.theme.warningText
                                font.pixelSize: 10
                            }
                        }

                        Rectangle {
                            visible: !pathRow.inHead
                            implicitHeight: 16
                            implicitWidth: deletedLabel.implicitWidth + 10
                            radius: 8
                            color: root.theme.surfaceElevated

                            Text {
                                id: deletedLabel
                                anchors.centerIn: parent
                                text: pathRow.isDirectory ? qsTr("gone") : qsTr("deleted")
                                color: root.theme.textMuted
                                font.pixelSize: 10
                            }
                        }

                        Text {
                            objectName: "historyPathFolderInfo"
                            visible: pathRow.isDirectory
                            text: {
                                // With filters: how many files below match. Without: the files, and those gone
                                // from HEAD in a folder that still exists.
                                if (pathRow.matchCount >= 0)
                                    return pathRow.matchCount === 1 ? qsTr("1 match") : qsTr("%1 matches").arg(pathRow.matchCount);
                                const files = pathRow.fileCount === 1 ? qsTr("1 file") : qsTr("%1 files").arg(pathRow.fileCount);
                                if (!pathRow.inHead || pathRow.deletedFileCount === 0) return files;
                                return qsTr("%1, %2 deleted (%3)").arg(files).arg(pathRow.deletedFileCount).arg(pathRow.deletedSizeText);
                            }
                            color: root.theme.textMuted
                            font.pixelSize: 11
                        }

                        Text {
                            Layout.preferredWidth: 72
                            horizontalAlignment: Text.AlignRight
                            text: picker.showMaxBlob ? pathRow.maxBlobText : pathRow.sizeText
                            color: root.theme.textMuted
                            font.pixelSize: 11
                            font.family: root.monoFont
                        }
                    }
                }
            }

            EmptyText {
                anchors.centerIn: parent
                width: parent.width - 40
                visible: pathListView.count === 0
                text: picker.filtering ? qsTr("Nothing matches the filters.") : picker.emptyText
            }
        }
    }

    // A list of "text → replacement" (secrets are masked by the ViewModel) with a form to add more.
    component ReplacementEditor: ColumnLayout {
        id: editor
        property var rows: []
        property string textPlaceholder: ""
        signal addRequested(string text, string replacement)
        signal removeRequested(int index)
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            FluxTextField {
                id: findField
                objectName: "historyReplaceFind"
                Layout.fillWidth: true
                placeholderText: editor.textPlaceholder
                onAccepted: addButton.clicked()
            }
            FluxTextField {
                id: withField
                Layout.preferredWidth: 220
                placeholderText: qsTr("Replace with ***REMOVED***")
                onAccepted: addButton.clicked()
            }
            FluxActionButton {
                id: addButton
                objectName: "historyReplaceAdd"
                iconName: "add"
                text: qsTr("Add")
                Layout.preferredHeight: 30
                enabled: findField.text.length > 0
                onClicked: {
                    if (findField.text.length === 0) return;
                    editor.addRequested(findField.text, withField.text);
                    findField.text = "";
                }
            }
        }

        Card {
            Layout.fillWidth: true
            Layout.fillHeight: true

            ListView {
                id: replacementList
                anchors.fill: parent
                anchors.margins: 4
                clip: true
                model: editor.rows
                ScrollBar.vertical: FluxScrollBar {}

                delegate: Rectangle {
                    id: replacementRow
                    required property int index
                    required property var modelData
                    width: replacementList.width
                    height: 32
                    radius: root.theme.radiusSm
                    color: replacementMouse.containsMouse ? root.theme.cardHover : "transparent"

                    MouseArea {
                        id: replacementMouse
                        anchors.fill: parent
                        hoverEnabled: true
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 4
                        spacing: 8

                        Text {
                            text: replacementRow.modelData.text
                            textFormat: Text.PlainText
                            color: root.theme.textPrimary
                            font.pixelSize: 12
                            font.family: root.monoFont
                        }
                        FluxIcon {
                            theme: root.theme
                            name: "forward"
                            size: 12
                            color: root.theme.textMuted
                        }
                        Text {
                            Layout.fillWidth: true
                            text: replacementRow.modelData.replacement
                            textFormat: Text.PlainText
                            color: root.theme.textSecondary
                            font.pixelSize: 12
                            font.family: root.monoFont
                            elide: Text.ElideRight
                        }
                        FluxIconButton {
                            iconName: "close"
                            tooltipText: qsTr("Remove")
                            onClicked: editor.removeRequested(replacementRow.index)
                        }
                    }
                }
            }

            EmptyText {
                anchors.centerIn: parent
                width: parent.width - 40
                visible: replacementList.count === 0
                text: qsTr("Nothing to replace yet.")
            }
        }
    }

    // A row of the plan shown in the side lists ("current: X  [x]").
    component PlanChip: Rectangle {
        id: chip
        property string text: ""
        property string iconName: ""
        signal removeRequested()
        Layout.fillWidth: true
        implicitHeight: 32
        radius: root.theme.radiusSm
        color: root.theme.surface
        border.color: root.theme.borderSubtle
        border.width: 1

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 4
            spacing: 8
            FluxIcon {
                visible: chip.iconName.length > 0
                theme: root.theme
                name: chip.iconName
                size: 13
                color: root.theme.accentCyan
            }
            Text {
                Layout.fillWidth: true
                text: chip.text
                textFormat: Text.PlainText
                color: root.theme.textPrimary
                font.pixelSize: 12
                elide: Text.ElideMiddle
            }
            FluxIconButton {
                iconName: "close"
                tooltipText: qsTr("Remove")
                onClicked: chip.removeRequested()
            }
        }
    }

    // ---------------------------------------------------------------------------------------------------------
    // Content
    // ---------------------------------------------------------------------------------------------------------

    contentItem: Item {
        implicitWidth: 1080
        implicitHeight: 600

        RowLayout {
            anchors.fill: parent
            spacing: 0

            Rectangle {
                objectName: "historyRewriteSidebar"
                visible: root.showSidebar
                Layout.preferredWidth: 210
                Layout.fillHeight: true
                color: root.theme.surface

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 4

                    Repeater {
                        model: root.sections
                        delegate: SettingsNavItem {
                            required property var modelData
                            objectName: "historyRewriteNav_" + modelData.key
                            Layout.fillWidth: true
                            iconName: modelData.iconName
                            label: modelData.title
                            badgeText: (root.counts[modelData.key] || 0) > 0 ? String(root.counts[modelData.key]) : ""
                            selected: root.page === "plan" && root.section === modelData.key
                            onClicked: {
                                root.section = modelData.key;
                                if (root.vm && root.page !== "plan") root.vm.setPage("plan");
                            }
                        }
                    }

                    Item { Layout.fillHeight: true }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 1
                        color: root.theme.border
                    }

                    SettingsNavItem {
                        objectName: "historyRewriteNav_backups"
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                        iconName: "stash-pop"
                        label: qsTr("Backups")
                        selected: root.page === "backups"
                        onClicked: if (root.vm && !root.busy) root.vm.setPage("backups")
                    }
                }
            }

            Rectangle {
                visible: root.showSidebar
                Layout.preferredWidth: 1
                Layout.fillHeight: true
                color: root.theme.border
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.margins: 20
                spacing: 12

                // Error banner
                Rectangle {
                    objectName: "historyRewriteErrorBanner"
                    Layout.fillWidth: true
                    visible: root.errorText.length > 0 && !root.busy
                    implicitHeight: errorRow.implicitHeight + 16
                    radius: root.theme.radiusMd
                    color: root.theme.dangerBg
                    border.color: root.theme.danger
                    border.width: 1

                    RowLayout {
                        id: errorRow
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 8

                        FluxIcon {
                            theme: root.theme
                            name: "warning"
                            size: 14
                            color: root.theme.dangerText
                        }
                        Text {
                            Layout.fillWidth: true
                            text: root.errorText
                            textFormat: Text.PlainText
                            wrapMode: Text.WordWrap
                            color: root.theme.dangerText
                            font.pixelSize: 12
                        }
                        FluxActionButton {
                            visible: Boolean(root.vm && root.vm.missingBinaryError)
                            iconName: "settings"
                            text: qsTr("Open Plugin Settings...")
                            Layout.preferredHeight: 28
                            onClicked: {
                                root.close();
                                root.openPluginSettingsRequested();
                            }
                        }
                        FluxActionButton {
                            visible: !root.hasInventory && root.page === "plan"
                            iconName: "refresh"
                            text: qsTr("Try Again")
                            Layout.preferredHeight: 28
                            onClicked: if (root.vm) { root.vm.clearError(); root.vm.loadInventory(); }
                        }
                        FluxIconButton {
                            iconName: "close"
                            onClicked: if (root.vm) root.vm.clearError()
                        }
                    }
                }

                // Busy state: spinner, live elapsed time and the tool's progress
                ColumnLayout {
                    id: busyState
                    objectName: "historyRewriteBusyState"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    visible: root.busy
                    spacing: 10

                    Item { Layout.fillHeight: true }

                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter
                        spacing: 10

                        FluxIcon {
                            theme: root.theme
                            name: "loading"
                            size: 20
                            color: root.theme.accentCyan

                            RotationAnimation on rotation {
                                from: 0
                                to: 360
                                duration: 950
                                loops: Animation.Infinite
                                running: busyState.visible
                            }
                        }

                        Text {
                            text: {
                                const task = root.vm ? root.vm.busyTask : "";
                                if (task === "inventory") return qsTr("Reading the history...");
                                if (task === "preflight") return qsTr("Checking the repository...");
                                if (task === "rewrite") return qsTr("Rewriting history with git-filter-repo...");
                                if (task === "push") return qsTr("Force-pushing...");
                                if (task === "restore") return qsTr("Restoring from the backup...");
                                return qsTr("Working...");
                            }
                            color: root.theme.textPrimary
                            font.pixelSize: 13
                            font.bold: true
                        }
                    }

                    Text {
                        Layout.alignment: Qt.AlignHCenter
                        text: root.vm ? qsTr("Elapsed: %1").arg(root.formatDuration(root.vm.liveElapsedMs)) : ""
                        color: root.theme.accentCyan
                        font.pixelSize: 12
                        font.family: root.monoFont
                    }

                    Text {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.maximumWidth: 700
                        visible: text.length > 0
                        text: root.vm ? root.vm.progressMessage : ""
                        textFormat: Text.PlainText
                        color: root.theme.textMuted
                        font.pixelSize: 11
                        font.family: root.monoFont
                        elide: Text.ElideMiddle
                    }

                    Text {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.maximumWidth: 640
                        visible: Boolean(root.vm && root.vm.busyTask === "rewrite")
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        text: qsTr("The repository is locked until the rewrite ends. Cancelling restores it from the backup.")
                        color: root.theme.textMuted
                        font.pixelSize: 11
                    }

                    FluxActionButton {
                        objectName: "historyRewriteCancelButton"
                        Layout.alignment: Qt.AlignHCenter
                        visible: Boolean(root.vm && root.vm.busyTask !== "restore")
                        text: qsTr("Cancel")
                        Layout.preferredHeight: 32
                        onClicked: if (root.vm) root.vm.cancel()
                    }

                    Item { Layout.fillHeight: true }
                }

                StackLayout {
                    objectName: "historyRewritePages"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    visible: !root.busy
                    currentIndex: ({ "plan": 0, "review": 1, "done": 2, "backups": 3 })[root.page] || 0

                    // ===== Plan: one editor per sidebar entry =====
                    StackLayout {
                        objectName: "historyRewritePlanPage"
                        currentIndex: Math.max(0, root.sections.findIndex(s => s.key === root.section))

                        // --- Files and folders ---
                        ColumnLayout {
                            objectName: "historyRewriteFilesSection"
                            spacing: 10

                            SectionHeader {
                                title: qsTr("Files and Folders")
                                description: root.filesMode === "keep"
                                    ? qsTr("Everything that is not selected is removed from every commit. Selecting a folder keeps all of it.")
                                    : qsTr("What you select is removed from every commit, including files deleted long ago that still take space. Selecting a folder removes all of it.")
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10

                                FluxSegmentedControl {
                                    objectName: "historyRewriteFilesMode"
                                    options: [
                                        { value: "remove", label: qsTr("Remove selected") },
                                        { value: "keep", label: qsTr("Keep only selected") }
                                    ]
                                    currentValue: root.filesMode
                                    onActivated: function (value) {
                                        root.filesMode = value;
                                        root.applyFiles();
                                    }
                                }

                                Item { Layout.fillWidth: true }

                                Text {
                                    visible: Boolean(root.vm && root.hasInventory)
                                    text: root.vm ? qsTr("%1 files in the history, %2 no longer in HEAD")
                                                        .arg(root.vm.inventorySummary.fileCount || 0)
                                                        .arg(root.vm.inventorySummary.deletedCount || 0) : ""
                                    color: root.theme.textMuted
                                    font.pixelSize: root.theme.fontCaption
                                }
                            }

                            PathPicker {
                                objectName: "historyRewriteFilesPicker"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                pathList: root.vm ? root.vm.pathModel : null
                                showFilters: true
                                onToggled: root.applyFiles()
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10

                                Text {
                                    objectName: "historyRewriteSelectionSummary"
                                    Layout.fillWidth: true
                                    text: {
                                        const m = root.vm ? root.vm.pathModel : null;
                                        if (!m || m.selectedCount === 0) return qsTr("Nothing selected.");
                                        let text = (m.selectedFileCount === 1 ? qsTr("1 file selected") : qsTr("%1 files selected").arg(m.selectedFileCount))
                                                   + " · " + m.selectedSizeText;
                                        if (m.hiddenSelectedFileCount > 0)
                                            text += " · " + (m.hiddenSelectedFileCount === 1 ? qsTr("1 hidden by the filters")
                                                                                             : qsTr("%1 hidden by the filters").arg(m.hiddenSelectedFileCount));
                                        return text;
                                    }
                                    color: root.theme.textSecondary
                                    font.pixelSize: root.theme.fontCaption
                                }

                                FluxActionButton {
                                    objectName: "historyRewritePresetsButton"
                                    text: qsTr("Presets...")
                                    iconName: "target"
                                    Layout.preferredHeight: 28
                                    enabled: root.hasInventory
                                    tooltipText: qsTr("Select files usually committed by mistake: build output, caches, the repository's .gitignore...")
                                    onClicked: presetsPopup.open()
                                }

                                FluxActionButton {
                                    text: root.showPatterns ? qsTr("Hide Patterns") : qsTr("Patterns...")
                                    iconName: "search"
                                    Layout.preferredHeight: 28
                                    tooltipText: qsTr("Match files by name pattern, such as *.log")
                                    onClicked: root.showPatterns = !root.showPatterns
                                }

                                FluxActionButton {
                                    text: qsTr("Clear Selection")
                                    Layout.preferredHeight: 28
                                    enabled: Boolean(root.vm && root.vm.pathModel.selectedCount > 0)
                                    onClicked: {
                                        root.vm.pathModel.clearSelection();
                                        root.applyFiles();
                                    }
                                }
                            }

                            Card {
                                id: patternsBox
                                Layout.fillWidth: true
                                Layout.preferredHeight: 92
                                visible: root.showPatterns || (root.planState.patterns || []).length > 0

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    spacing: 8

                                    ScrollView {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true

                                        TextArea {
                                            id: patternsArea
                                            objectName: "historyRewritePatterns"
                                            textFormat: TextEdit.PlainText
                                            wrapMode: TextEdit.NoWrap
                                            selectByMouse: true
                                            color: root.theme.textPrimary
                                            font.family: root.monoFont
                                            font.pixelSize: 12
                                            placeholderText: qsTr("One pattern per line, e.g. *.log or build/*.tmp")
                                            placeholderTextColor: root.theme.textMuted
                                            background: null
                                        }
                                    }

                                    FluxActionButton {
                                        Layout.alignment: Qt.AlignTop
                                        text: qsTr("Apply")
                                        Layout.preferredHeight: 28
                                        onClicked: root.applyFiles()
                                    }
                                }
                            }
                        }

                        // --- Large files ---
                        ColumnLayout {
                            objectName: "historyRewriteLargeSection"
                            spacing: 10

                            SectionHeader {
                                title: qsTr("Large Files")
                                description: qsTr("Files with a version bigger than the size. Check a file to remove it with all its versions, or remove every version bigger than the size, wherever it is.")
                            }

                            RowLayout {
                                spacing: 10
                                Text {
                                    text: qsTr("Files bigger than")
                                    color: root.theme.textSecondary
                                    font.pixelSize: 12
                                }
                                FluxTextField {
                                    id: sizeField
                                    objectName: "historyRewriteSizeField"
                                    Layout.preferredWidth: 140
                                    placeholderText: qsTr("e.g. 10M")
                                    onTextEdited: {
                                        if (!root.vm) return;
                                        const bytes = root.vm.sizeTextToBytes(text);
                                        root.vm.largeFileModel.minBlobBytes = Math.max(0, bytes);
                                        // The limit follows the size while it is on.
                                        if (stripCheck.checked) {
                                            if (text.trim().length === 0) root.vm.setLargeFileLimit("");
                                            else if (bytes > 0) root.vm.setLargeFileLimit(text);
                                        }
                                    }
                                }
                                Text {
                                    visible: sizeField.text.trim().length > 0 && root.vm && root.vm.sizeTextToBytes(sizeField.text) < 0
                                    text: qsTr("Use a size such as 500K, 10M or 1G.")
                                    color: root.theme.dangerText
                                    font.pixelSize: root.theme.fontCaption
                                }
                                Item { Layout.fillWidth: true }
                            }

                            FluxCheckBox {
                                id: stripCheck
                                objectName: "historyRewriteStripCheck"
                                text: qsTr("Remove every version bigger than this size, wherever it is (a file that later got smaller keeps its small versions)")
                                checked: (root.planState.stripBytes || 0) > 0
                                enabled: checked || Boolean(root.vm && root.vm.sizeTextToBytes(sizeField.text) > 0)
                                onToggled: {
                                    if (!root.vm) return;
                                    root.vm.setLargeFileLimit(checked ? sizeField.text : "");
                                }
                            }

                            Text {
                                visible: Boolean(root.vm && root.vm.largeFileModel.minBlobBytes > 0)
                                text: !root.vm ? "" : (root.vm.largeFileModel.count === 1
                                      ? qsTr("1 file in the history has a bigger version:")
                                      : qsTr("%1 files in the history have a bigger version:").arg(root.vm.largeFileModel.count))
                                color: root.theme.textSecondary
                                font.pixelSize: root.theme.fontCaption
                            }

                            PathPicker {
                                objectName: "historyRewriteLargePicker"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                visible: Boolean(root.vm && root.vm.largeFileModel.minBlobBytes > 0)
                                pathList: root.vm ? root.vm.largeFileModel : null
                                treeToggle: false
                                sortToggle: false
                                showMaxBlob: true
                                emptyText: qsTr("No file is bigger than this.")
                                onToggled: root.applyFiles()
                            }

                            Text {
                                objectName: "historyRewriteLargeSummary"
                                Layout.fillWidth: true
                                visible: Boolean(root.vm && root.vm.largeFileModel.minBlobBytes > 0)
                                text: {
                                    const m = root.vm ? root.vm.pathModel : null;
                                    if (!m || m.selectedCount === 0) return qsTr("Checked files are removed with all their versions, like in Files and Folders.");
                                    return (m.selectedFileCount === 1 ? qsTr("1 file selected for removal in Files and Folders")
                                                                      : qsTr("%1 files selected for removal in Files and Folders").arg(m.selectedFileCount));
                                }
                                wrapMode: Text.WordWrap
                                color: root.theme.textMuted
                                font.pixelSize: root.theme.fontCaption
                            }

                            EmptyText {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                visible: Boolean(root.vm && root.vm.largeFileModel.minBlobBytes <= 0)
                                verticalAlignment: Text.AlignVCenter
                                text: qsTr("Enter a size to see the files that have a bigger version.")
                            }
                        }

                        // --- Secrets in files ---
                        ColumnLayout {
                            objectName: "historyRewriteTextSection"
                            spacing: 10

                            SectionHeader {
                                title: qsTr("Secrets in Files")
                                description: qsTr("Replaces a text, such as a leaked password or token, in every version of every file. The files stay; only the text changes.")
                            }

                            ReplacementEditor {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                rows: root.planState.replace || []
                                textPlaceholder: qsTr("Text to remove, e.g. a token")
                                onAddRequested: function (text, replacement) { if (root.vm) root.vm.addReplaceText(text, replacement); }
                                onRemoveRequested: function (index) { if (root.vm) root.vm.removeReplaceText(index); }
                            }
                        }

                        // --- Commit messages ---
                        ColumnLayout {
                            objectName: "historyRewriteMessagesSection"
                            spacing: 10

                            SectionHeader {
                                title: qsTr("Commit Messages")
                                description: qsTr("Replaces a text in every commit and tag message.")
                            }

                            ReplacementEditor {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                rows: root.planState.messages || []
                                textPlaceholder: qsTr("Text to remove from messages")
                                onAddRequested: function (text, replacement) { if (root.vm) root.vm.addMessageReplacement(text, replacement); }
                                onRemoveRequested: function (index) { if (root.vm) root.vm.removeMessageReplacement(index); }
                            }
                        }

                        // --- Authors ---
                        ColumnLayout {
                            id: authorsSection
                            objectName: "historyRewriteAuthorsSection"
                            spacing: 10

                            property var picked: null
                            readonly property var allIdentities: root.vm ? root.vm.identities : []
                            readonly property var shownIdentities: {
                                const q = identitySearch.text.trim().toLowerCase();
                                if (q.length === 0) return authorsSection.allIdentities;
                                return authorsSection.allIdentities.filter(i => (i.name + " " + i.email).toLowerCase().indexOf(q) >= 0);
                            }

                            SectionHeader {
                                title: qsTr("Authors")
                                description: qsTr("Pick an identity to give its commits a new name or email, as a .mailmap file would.")
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                spacing: 14

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    spacing: 8

                                    FluxTextField {
                                        id: identitySearch
                                        Layout.fillWidth: true
                                        placeholderText: qsTr("Search authors...")
                                        showClearButton: true
                                    }

                                    Card {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true

                                        ListView {
                                            id: identityList
                                            objectName: "historyRewriteIdentityList"
                                            anchors.fill: parent
                                            anchors.margins: 4
                                            clip: true
                                            model: authorsSection.shownIdentities
                                            ScrollBar.vertical: FluxScrollBar {}

                                            delegate: Rectangle {
                                                id: identityRow
                                                required property var modelData
                                                readonly property bool isPicked: Boolean(authorsSection.picked
                                                    && authorsSection.picked.email === modelData.email
                                                    && authorsSection.picked.name === modelData.name)
                                                width: identityList.width
                                                height: 40
                                                radius: root.theme.radiusSm
                                                color: isPicked ? Qt.alpha(root.theme.accentBlue, 0.18)
                                                                : (identityMouse.containsMouse ? root.theme.cardHover : "transparent")

                                                MouseArea {
                                                    id: identityMouse
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: {
                                                        authorsSection.picked = identityRow.modelData;
                                                        newNameField.text = identityRow.modelData.name;
                                                        newEmailField.text = identityRow.modelData.email;
                                                    }
                                                }

                                                RowLayout {
                                                    anchors.fill: parent
                                                    anchors.leftMargin: 8
                                                    anchors.rightMargin: 10
                                                    spacing: 10

                                                    FluxAvatarBadge {
                                                        theme: root.theme
                                                        Layout.preferredWidth: 26
                                                        Layout.preferredHeight: 26
                                                        initials: (identityRow.modelData.name || "?").split(" ").filter(p => p.length > 0)
                                                                      .slice(0, 2).map(p => p[0].toUpperCase()).join("") || "?"
                                                    }

                                                    ColumnLayout {
                                                        Layout.fillWidth: true
                                                        spacing: 0
                                                        Text {
                                                            Layout.fillWidth: true
                                                            text: identityRow.modelData.name
                                                            textFormat: Text.PlainText
                                                            color: root.theme.textPrimary
                                                            font.pixelSize: 12
                                                            elide: Text.ElideRight
                                                        }
                                                        Text {
                                                            Layout.fillWidth: true
                                                            text: identityRow.modelData.email
                                                            textFormat: Text.PlainText
                                                            color: root.theme.textMuted
                                                            font.pixelSize: 11
                                                            elide: Text.ElideRight
                                                        }
                                                    }

                                                    Text {
                                                        text: identityRow.modelData.commits === 1 ? qsTr("1 commit") : qsTr("%1 commits").arg(identityRow.modelData.commits)
                                                        color: root.theme.textMuted
                                                        font.pixelSize: 11
                                                    }
                                                }
                                            }
                                        }

                                        EmptyText {
                                            anchors.centerIn: parent
                                            width: parent.width - 40
                                            visible: identityList.count === 0
                                            text: qsTr("No author matches the search.")
                                        }
                                    }
                                }

                                ColumnLayout {
                                    Layout.preferredWidth: 320
                                    Layout.fillHeight: true
                                    spacing: 8

                                    Card {
                                        Layout.fillWidth: true
                                        implicitHeight: identityForm.implicitHeight + 24

                                        ColumnLayout {
                                            id: identityForm
                                            anchors.fill: parent
                                            anchors.margins: 12
                                            spacing: 8

                                            Text {
                                                Layout.fillWidth: true
                                                text: authorsSection.picked
                                                    ? qsTr("Commits by %1").arg(authorsSection.picked.email)
                                                    : qsTr("Pick an author on the left.")
                                                textFormat: Text.PlainText
                                                color: root.theme.textSecondary
                                                font.pixelSize: 12
                                                elide: Text.ElideMiddle
                                            }
                                            FluxTextField {
                                                id: newNameField
                                                objectName: "historyRewriteNewName"
                                                Layout.fillWidth: true
                                                enabled: authorsSection.picked !== null
                                                placeholderText: qsTr("New name")
                                            }
                                            FluxTextField {
                                                id: newEmailField
                                                objectName: "historyRewriteNewEmail"
                                                Layout.fillWidth: true
                                                enabled: authorsSection.picked !== null
                                                placeholderText: qsTr("New email")
                                            }
                                            FluxActionButton {
                                                objectName: "historyRewriteAddIdentity"
                                                Layout.alignment: Qt.AlignRight
                                                iconName: "add"
                                                text: qsTr("Add Correction")
                                                Layout.preferredHeight: 30
                                                enabled: authorsSection.picked !== null
                                                         && (newNameField.text !== authorsSection.picked.name
                                                             || newEmailField.text !== authorsSection.picked.email)
                                                onClicked: {
                                                    const p = authorsSection.picked;
                                                    const name = newNameField.text !== p.name ? newNameField.text : "";
                                                    const email = newEmailField.text !== p.email ? newEmailField.text : "";
                                                    if (root.vm && root.vm.addIdentityMapping(p.name, p.email, name, email))
                                                        authorsSection.picked = null;
                                                }
                                            }
                                        }
                                    }

                                    Repeater {
                                        model: root.planState.identities || []
                                        delegate: PlanChip {
                                            required property int index
                                            required property var modelData
                                            iconName: "blame"
                                            text: modelData.oldEmail + "  →  "
                                                  + [modelData.newName, modelData.newEmail.length > 0 ? "<" + modelData.newEmail + ">" : ""]
                                                        .filter(s => s.length > 0).join(" ")
                                            onRemoveRequested: if (root.vm) root.vm.removeIdentityMapping(index)
                                        }
                                    }

                                    Item { Layout.fillHeight: true }
                                }
                            }
                        }

                        // --- Folder structure ---
                        ColumnLayout {
                            id: structureSection
                            objectName: "historyRewriteStructureSection"
                            spacing: 10

                            readonly property string picked: root.vm ? root.vm.pickModel.selectedPath : ""

                            SectionHeader {
                                title: qsTr("Folder Structure")
                                description: qsTr("Pick a file or folder to move it in every commit, or make a folder the new root of the repository.")
                            }

                            PathPicker {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                pathList: root.vm ? root.vm.pickModel : null
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Text {
                                    Layout.preferredWidth: 220
                                    text: structureSection.picked.length > 0 ? structureSection.picked : qsTr("Nothing selected.")
                                    textFormat: Text.PlainText
                                    color: structureSection.picked.length > 0 ? root.theme.textPrimary : root.theme.textMuted
                                    font.pixelSize: 12
                                    font.family: structureSection.picked.length > 0 ? root.monoFont : Qt.application.font.family
                                    elide: Text.ElideMiddle
                                }
                                FluxTextField {
                                    id: moveToField
                                    objectName: "historyRewriteMoveTo"
                                    Layout.fillWidth: true
                                    enabled: structureSection.picked.length > 0
                                    placeholderText: qsTr("New path (empty = repository root)")
                                }
                                FluxActionButton {
                                    objectName: "historyRewriteAddMove"
                                    iconName: "renamed"
                                    text: qsTr("Move")
                                    Layout.preferredHeight: 30
                                    enabled: structureSection.picked.length > 0
                                    onClicked: {
                                        if (root.vm && root.vm.addRenamePath(structureSection.picked, moveToField.text)) {
                                            moveToField.text = "";
                                            root.vm.pickModel.clearSelection();
                                        }
                                    }
                                }
                                FluxActionButton {
                                    objectName: "historyRewriteMakeRoot"
                                    iconName: "repository"
                                    text: qsTr("Make It the Root")
                                    Layout.preferredHeight: 30
                                    tooltipText: qsTr("Keep only this folder's history, with its content at the root")
                                    enabled: structureSection.picked.endsWith("/")
                                    onClicked: if (root.vm && root.vm.setExtractSubdirectory(structureSection.picked.slice(0, -1)))
                                        root.vm.pickModel.clearSelection()
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Text {
                                    Layout.preferredWidth: 220
                                    text: qsTr("Move everything into")
                                    color: root.theme.textSecondary
                                    font.pixelSize: 12
                                }
                                FluxTextField {
                                    id: nestField
                                    objectName: "historyRewriteNestField"
                                    Layout.fillWidth: true
                                    placeholderText: qsTr("Folder, e.g. legacy/app")
                                    onAccepted: nestButton.clicked()
                                }
                                FluxActionButton {
                                    id: nestButton
                                    text: qsTr("Apply")
                                    Layout.preferredHeight: 30
                                    enabled: nestField.text.trim().length > 0
                                    onClicked: if (root.vm && root.vm.setMoveToSubdirectory(nestField.text)) nestField.text = ""
                                }
                            }

                            PlanChip {
                                visible: Boolean(root.planState.extract)
                                iconName: "repository"
                                text: qsTr("New root: %1/").arg(root.planState.extract || "")
                                onRemoveRequested: if (root.vm) root.vm.removeOperationKind("extract")
                            }
                            PlanChip {
                                visible: Boolean(root.planState.nest)
                                iconName: "folder"
                                text: qsTr("Everything moves into %1/").arg(root.planState.nest || "")
                                onRemoveRequested: if (root.vm) root.vm.removeOperationKind("nest")
                            }
                            Repeater {
                                model: root.planState.renames || []
                                delegate: PlanChip {
                                    required property int index
                                    required property var modelData
                                    iconName: "renamed"
                                    text: modelData.from + "  →  " + (modelData.to.length > 0 ? modelData.to : qsTr("(repository root)"))
                                    onRemoveRequested: if (root.vm) root.vm.removeRenamePath(index)
                                }
                            }
                        }

                        // --- Tags ---
                        ColumnLayout {
                            objectName: "historyRewriteTagsSection"
                            spacing: 10

                            SectionHeader {
                                title: qsTr("Tags")
                                description: qsTr("Renames every tag that starts with a prefix. Either prefix may be empty.")
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                FluxTextField {
                                    id: tagOldField
                                    objectName: "historyRewriteTagOld"
                                    Layout.preferredWidth: 180
                                    placeholderText: qsTr("Old prefix, e.g. v")
                                    text: root.planState.tagOld || ""
                                }
                                FluxIcon {
                                    theme: root.theme
                                    name: "forward"
                                    size: 13
                                    color: root.theme.textMuted
                                }
                                FluxTextField {
                                    id: tagNewField
                                    objectName: "historyRewriteTagNew"
                                    Layout.preferredWidth: 180
                                    placeholderText: qsTr("New prefix, e.g. release-")
                                    text: root.planState.tagNew || ""
                                }
                                FluxActionButton {
                                    text: qsTr("Apply")
                                    Layout.preferredHeight: 30
                                    enabled: (tagOldField.text.length > 0 || tagNewField.text.length > 0)
                                             && (root.planState.tagOld === undefined
                                                 || tagOldField.text !== root.planState.tagOld || tagNewField.text !== root.planState.tagNew)
                                    onClicked: if (root.vm) root.vm.setTagRename(tagOldField.text, tagNewField.text)
                                }
                                FluxActionButton {
                                    visible: root.planState.tagOld !== undefined
                                    text: qsTr("Remove")
                                    Layout.preferredHeight: 30
                                    onClicked: {
                                        if (!root.vm) return;
                                        root.vm.removeOperationKind("tags");
                                        tagOldField.text = "";
                                        tagNewField.text = "";
                                    }
                                }
                                Item { Layout.fillWidth: true }
                            }

                            Card {
                                Layout.fillWidth: true
                                Layout.fillHeight: true

                                ListView {
                                    id: tagList
                                    anchors.fill: parent
                                    anchors.margins: 4
                                    clip: true
                                    model: root.vm ? root.vm.previewTagRename(tagOldField.text, tagNewField.text) : []
                                    ScrollBar.vertical: FluxScrollBar {}

                                    delegate: RowLayout {
                                        id: tagRow
                                        required property var modelData
                                        width: tagList.width
                                        height: 28
                                        spacing: 8

                                        FluxIcon {
                                            Layout.leftMargin: 10
                                            theme: root.theme
                                            name: "tag"
                                            size: 13
                                            color: tagRow.modelData.renamed.length > 0 ? root.theme.accentCyan : root.theme.textMuted
                                        }
                                        Text {
                                            text: tagRow.modelData.name
                                            textFormat: Text.PlainText
                                            color: tagRow.modelData.renamed.length > 0 ? root.theme.textSecondary : root.theme.textMuted
                                            font.pixelSize: 12
                                            font.family: root.monoFont
                                            font.strikeout: tagRow.modelData.renamed.length > 0
                                        }
                                        FluxIcon {
                                            visible: tagRow.modelData.renamed.length > 0
                                            theme: root.theme
                                            name: "forward"
                                            size: 12
                                            color: root.theme.textMuted
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            text: tagRow.modelData.renamed
                                            textFormat: Text.PlainText
                                            color: root.theme.textPrimary
                                            font.pixelSize: 12
                                            font.family: root.monoFont
                                            elide: Text.ElideRight
                                        }
                                    }
                                }

                                EmptyText {
                                    anchors.centerIn: parent
                                    width: parent.width - 40
                                    visible: tagList.count === 0
                                    text: qsTr("This repository has no tags.")
                                }
                            }
                        }
                    }

                    // ===== Review =====
                    Flickable {
                        objectName: "historyRewriteReviewPage"
                        clip: true
                        contentHeight: reviewCol.implicitHeight
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: FluxScrollBar {}

                        ColumnLayout {
                            id: reviewCol
                            width: parent.width - 12
                            spacing: 14

                            SectionHeader {
                                title: qsTr("Review the rewrite")
                                description: qsTr("Every commit id changes. A verified backup of the whole repository is taken first and restored automatically if anything fails. Afterwards the branches must be force-pushed, and everyone else must clone the repository again: merging an old clone brings the removed content back.")
                            }

                            SettingsSection {
                                Layout.fillWidth: true
                                title: qsTr("Changes")

                                Repeater {
                                    model: root.vm ? root.vm.planOperations : []
                                    delegate: ColumnLayout {
                                        id: reviewOp
                                        required property var modelData
                                        Layout.fillWidth: true
                                        spacing: 3

                                        Text {
                                            Layout.fillWidth: true
                                            text: reviewOp.modelData.title
                                            color: root.theme.textPrimary
                                            font.pixelSize: 12
                                            font.bold: true
                                        }
                                        Repeater {
                                            model: reviewOp.modelData.details.slice(0, 6)
                                            delegate: Text {
                                                required property var modelData
                                                Layout.fillWidth: true
                                                Layout.leftMargin: 12
                                                text: modelData
                                                textFormat: Text.PlainText
                                                color: root.theme.textSecondary
                                                font.pixelSize: 11
                                                font.family: root.monoFont
                                                elide: Text.ElideMiddle
                                            }
                                        }
                                        Text {
                                            Layout.leftMargin: 12
                                            visible: reviewOp.modelData.count > 6
                                            text: qsTr("and %1 more").arg(reviewOp.modelData.count - 6)
                                            color: root.theme.textMuted
                                            font.pixelSize: 11
                                        }
                                    }
                                }
                            }

                            SettingsSection {
                                Layout.fillWidth: true
                                title: qsTr("Checks")

                                Repeater {
                                    model: root.vm ? root.vm.preflightBlockers.map(i => Object.assign({ blocking: true }, i))
                                                     .concat(root.vm.preflightWarnings.map(i => Object.assign({ blocking: false }, i))) : []
                                    delegate: RowLayout {
                                        id: checkRow
                                        required property var modelData
                                        objectName: modelData.blocking ? "historyRewriteBlocker" : "historyRewriteWarning"
                                        Layout.fillWidth: true
                                        spacing: 8

                                        FluxIcon {
                                            Layout.alignment: Qt.AlignTop
                                            theme: root.theme
                                            name: checkRow.modelData.blocking ? "error" : "warning"
                                            size: 14
                                            color: checkRow.modelData.blocking ? root.theme.dangerText : root.theme.warningText
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            wrapMode: Text.WordWrap
                                            textFormat: Text.PlainText
                                            text: checkRow.modelData.message
                                                  + (checkRow.modelData.detail.length > 0 ? " (" + checkRow.modelData.detail + ")" : "")
                                            color: checkRow.modelData.blocking ? root.theme.dangerText : root.theme.textPrimary
                                            font.pixelSize: 12
                                        }
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    visible: Boolean(root.vm && root.vm.hasPreflight && root.vm.preflightBlockers.length === 0)
                                    spacing: 8
                                    FluxIcon {
                                        theme: root.theme
                                        name: "success"
                                        size: 14
                                        color: root.theme.success
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: qsTr("The repository can be rewritten.")
                                        color: root.theme.textPrimary
                                        font.pixelSize: 12
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    wrapMode: Text.WrapAnywhere
                                    color: root.theme.textMuted
                                    font.pixelSize: 11
                                    text: root.vm ? qsTr("Backup folder: %1").arg(root.vm.backupRootPath) : ""
                                }
                            }

                            SettingsSection {
                                Layout.fillWidth: true
                                visible: Boolean(root.vm && root.vm.canRewrite)
                                title: qsTr("Confirm")

                                Text {
                                    Layout.fillWidth: true
                                    text: root.vm ? qsTr("Type %1 to confirm.").arg(root.vm.repositoryName) : ""
                                    textFormat: Text.PlainText
                                    color: root.theme.textSecondary
                                    font.pixelSize: 12
                                }
                                FluxTextField {
                                    id: confirmField
                                    objectName: "historyRewriteConfirmField"
                                    Layout.preferredWidth: 360
                                    placeholderText: root.vm ? root.vm.repositoryName : ""
                                }
                            }
                        }
                    }

                    // ===== Done =====
                    Flickable {
                        objectName: "historyRewriteDonePage"
                        clip: true
                        contentHeight: doneCol.implicitHeight
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: FluxScrollBar {}

                        ColumnLayout {
                            id: doneCol
                            width: parent.width - 12
                            spacing: 14

                            RowLayout {
                                spacing: 10
                                FluxIcon {
                                    theme: root.theme
                                    name: "success"
                                    size: 20
                                    color: root.theme.success
                                }
                                Text {
                                    text: root.rewriteSummary.restored ? qsTr("Repository restored from the backup")
                                                                       : qsTr("History rewritten")
                                    color: root.theme.textPrimary
                                    font.pixelSize: 15
                                    font.bold: true
                                }
                            }

                            SettingsSection {
                                Layout.fillWidth: true
                                visible: root.rewriteSummary.commitsSeen !== undefined
                                title: qsTr("Result")

                                Text {
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    color: root.theme.textPrimary
                                    font.pixelSize: 12
                                    text: qsTr("%1 commits rewritten, %2 emptied commits removed, %3 references changed.")
                                              .arg(root.rewriteSummary.commitsRewritten || 0)
                                              .arg(root.rewriteSummary.commitsRemoved || 0)
                                              .arg(root.rewriteSummary.changedRefs || 0)
                                }
                                Text {
                                    Layout.fillWidth: true
                                    visible: Boolean(root.rewriteSummary.backupPath)
                                    wrapMode: Text.WrapAnywhere
                                    color: root.theme.textMuted
                                    font.pixelSize: 11
                                    text: qsTr("Backup (%1): %2").arg(root.rewriteSummary.backupSizeText || "").arg(root.rewriteSummary.backupPath || "")
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    visible: Boolean(root.rewriteSummary.hasSecrets)
                                    objectName: "historyRewriteRotateReminder"
                                    spacing: 8
                                    FluxIcon {
                                        Layout.alignment: Qt.AlignTop
                                        theme: root.theme
                                        name: "warning"
                                        size: 14
                                        color: root.theme.warningText
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        wrapMode: Text.WordWrap
                                        color: root.theme.warningText
                                        font.pixelSize: 12
                                        text: qsTr("Removing a secret from history does not make it safe again: anyone who cloned or forked the repository still has it. Revoke and rotate the leaked credentials.")
                                    }
                                }
                            }

                            SettingsSection {
                                id: pushSection
                                Layout.fillWidth: true
                                visible: Boolean(root.vm && root.vm.pushRemotes.length > 0)
                                title: qsTr("Publish the rewritten branches")

                                property string remote: root.vm ? root.vm.defaultPushRemote : ""

                                Text {
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    color: root.theme.textMuted
                                    font.pixelSize: 11
                                    text: qsTr("Each branch is pushed only if the remote still has the commit it had before the rewrite (force with lease): new work pushed by others is never overwritten.")
                                }

                                FluxSegmentedControl {
                                    objectName: "historyRewriteRemotePicker"
                                    visible: root.vm && root.vm.pushRemotes.length > 1
                                    options: root.vm ? root.vm.pushRemotes.map(r => ({ value: r, label: r })) : []
                                    currentValue: pushSection.remote
                                    onActivated: function (value) { pushSection.remote = value; }
                                }

                                Repeater {
                                    id: branchRepeater
                                    model: root.vm ? root.vm.pushBranches : []
                                    delegate: FluxCheckBox {
                                        required property var modelData
                                        readonly property string remoteValue: modelData.remoteValues[pushSection.remote] || ""
                                        objectName: "historyRewritePushBranch_" + modelData.name
                                        checked: modelData.changed && remoteValue.length > 0
                                        text: remoteValue.length > 0
                                            ? qsTr("%1 (replaces %2 on %3)").arg(modelData.name).arg(remoteValue).arg(pushSection.remote)
                                            : qsTr("%1 (new on %2)").arg(modelData.name).arg(pushSection.remote)
                                    }
                                }

                                FluxActionButton {
                                    objectName: "historyRewriteForcePushButton"
                                    iconName: "push"
                                    text: qsTr("Force Push with Lease")
                                    Layout.preferredHeight: 32
                                    variant: "danger"
                                    onClicked: {
                                        const branches = [];
                                        for (let i = 0; i < branchRepeater.count; ++i) {
                                            const item = branchRepeater.itemAt(i);
                                            if (item && item.checked) branches.push(item.modelData.name);
                                        }
                                        if (root.vm) root.vm.forcePush(pushSection.remote, branches);
                                    }
                                }

                                Repeater {
                                    model: root.vm ? root.vm.pushResults : []
                                    delegate: RowLayout {
                                        id: pushResultRow
                                        required property var modelData
                                        Layout.fillWidth: true
                                        spacing: 6

                                        FluxIcon {
                                            theme: root.theme
                                            name: pushResultRow.modelData.pushed ? "success" : "error"
                                            size: 13
                                            color: pushResultRow.modelData.pushed ? root.theme.success : root.theme.dangerText
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            textFormat: Text.PlainText
                                            wrapMode: Text.WordWrap
                                            text: pushResultRow.modelData.branch + "  " + pushResultRow.modelData.summary
                                            color: pushResultRow.modelData.pushed ? root.theme.success : root.theme.dangerText
                                            font.pixelSize: 12
                                            font.family: root.monoFont
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // ===== Backups =====
                    ColumnLayout {
                        objectName: "historyRewriteBackupsPage"
                        spacing: 10

                        SectionHeader {
                            title: qsTr("Backups")
                            description: qsTr("A backup is taken before every rewrite. Restoring one puts back every branch, tag and remote as they were, and discards any later commit.")
                        }

                        RowLayout {
                            spacing: 8
                            Text {
                                text: root.vm ? qsTr("Type %1 to restore").arg(root.vm.repositoryName) : ""
                                textFormat: Text.PlainText
                                color: root.theme.textSecondary
                                font.pixelSize: 12
                            }
                            FluxTextField {
                                id: restoreConfirmField
                                objectName: "historyRewriteRestoreConfirmField"
                                Layout.preferredWidth: 280
                                placeholderText: root.vm ? root.vm.repositoryName : ""
                            }
                        }

                        Card {
                            Layout.fillWidth: true
                            Layout.fillHeight: true

                            ListView {
                                id: backupList
                                objectName: "historyRewriteBackupList"
                                anchors.fill: parent
                                anchors.margins: 4
                                spacing: 2
                                clip: true
                                model: root.vm ? root.vm.backups : []
                                ScrollBar.vertical: FluxScrollBar {}

                                delegate: Rectangle {
                                    id: backupItem
                                    required property var modelData
                                    width: backupList.width
                                    implicitHeight: backupCol.implicitHeight + 16
                                    radius: root.theme.radiusSm
                                    color: backupMouse.containsMouse ? root.theme.cardHover : "transparent"

                                    MouseArea {
                                        id: backupMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                    }

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.margins: 8
                                        spacing: 8

                                        FluxIcon {
                                            theme: root.theme
                                            name: "file-archive"
                                            size: 15
                                            color: root.theme.accentCyan
                                        }

                                        ColumnLayout {
                                            id: backupCol
                                            Layout.fillWidth: true
                                            spacing: 2
                                            Text {
                                                text: qsTr("%1 · %2 · HEAD %3").arg(backupItem.modelData.createdText)
                                                          .arg(backupItem.modelData.sizeText).arg(backupItem.modelData.headCommit)
                                                color: root.theme.textPrimary
                                                font.pixelSize: 12
                                                font.bold: true
                                            }
                                            Text {
                                                Layout.fillWidth: true
                                                text: backupItem.modelData.plan.join(" · ")
                                                textFormat: Text.PlainText
                                                color: root.theme.textMuted
                                                font.pixelSize: 11
                                                elide: Text.ElideRight
                                            }
                                        }

                                        FluxIconButton {
                                            iconName: "copy"
                                            tooltipText: qsTr("Copy the backup folder path")
                                            onClicked: if (root.vm) root.vm.copyBackupPath(backupItem.modelData.index)
                                        }

                                        FluxActionButton {
                                            objectName: "historyRewriteRestoreButton"
                                            text: qsTr("Restore")
                                            Layout.preferredHeight: 28
                                            enabled: !root.busy && root.vm
                                                     && restoreConfirmField.text.trim() === root.vm.repositoryName.trim()
                                            onClicked: if (root.vm)
                                                root.vm.restoreBackup(backupItem.modelData.index, restoreConfirmField.text)
                                        }
                                    }
                                }
                            }

                            EmptyText {
                                anchors.centerIn: parent
                                width: parent.width - 40
                                visible: backupList.count === 0
                                text: qsTr("No backups for this repository.")
                            }
                        }
                    }
                }
            }
        }
    }

    footer: FluxModalFooter {
        footerHeight: 54
        horizontalMargin: 18

        Text {
            objectName: "historyRewritePlanSummary"
            visible: root.page === "plan"
            text: {
                const n = root.vm ? root.vm.planOperations.length : 0;
                if (n === 0) return qsTr("Nothing to change yet.");
                return n === 1 ? qsTr("1 change planned") : qsTr("%1 changes planned").arg(n);
            }
            color: root.theme.textSecondary
            font.pixelSize: 12
        }

        Text {
            objectName: "historyRewritePlanError"
            Layout.fillWidth: true
            Layout.leftMargin: 10
            visible: root.page === "plan" && text.length > 0
            text: root.vm ? root.vm.planError : ""
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: root.theme.dangerText
            font.pixelSize: 12
        }

        Item {
            Layout.fillWidth: true
            visible: !(root.page === "plan" && root.vm && root.vm.planError.length > 0)
        }

        FluxActionButton {
            visible: root.page === "plan" && root.hasPlan
            text: qsTr("Clear All")
            Layout.preferredHeight: 34
            enabled: !root.busy
            onClicked: if (root.vm) root.vm.clearPlan()
        }

        FluxActionButton {
            visible: root.page === "review" || root.page === "backups" || root.page === "done"
            iconName: "back"
            text: root.page === "done" ? qsTr("New Cleanup") : qsTr("Back")
            Layout.preferredHeight: 34
            enabled: !root.busy
            onClicked: if (root.vm) root.vm.setPage("plan")
        }

        FluxActionButton {
            objectName: "historyRewriteNextButton"
            visible: root.page === "plan"
            text: qsTr("Review")
            iconName: "forward"
            variant: "primary"
            Layout.preferredHeight: 34
            enabled: !root.busy && root.hasPlan
            onClicked: if (root.vm) root.vm.setPage("review")
        }

        FluxActionButton {
            objectName: "historyRewriteRunButton"
            visible: root.page === "review"
            iconName: "warning"
            text: qsTr("Rewrite History")
            Layout.preferredHeight: 34
            variant: "danger"
            enabled: Boolean(!root.busy && root.vm && root.vm.canRewrite
                             && confirmField.text.trim() === root.vm.repositoryName.trim())
            onClicked: {
                root.vm.rewrite(confirmField.text);
                confirmField.text = "";
            }
        }

        FluxActionButton {
            text: qsTr("Close")
            Layout.preferredHeight: 34
            enabled: !root.busy
            onClicked: root.close()
        }
    }
}
