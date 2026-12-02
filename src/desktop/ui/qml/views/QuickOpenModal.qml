import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Item {
    id: root
    readonly property FluxTheme theme: FluxTheme {}
    visible: false

    signal sessionStarted(var repoIds)

    // "groups" | "repositories"
    property string selectionMode: "groups"

    function open() {
        visible = true;
        quickOpenVm.filterText = "";
        quickOpenVm.refreshCatalog();
        if (contentLoader.item) {
            contentLoader.item.focusFilter();
        }
    }

    function close() {
        visible = false;
    }

    // ---- Keyboard cursor over the unified search results (headers are skipped) ----
    function firstResultIndex() {
        const items = quickOpenVm.searchResults;
        for (let i = 0; i < items.length; ++i) {
            if (items[i].kind !== "header")
                return i;
        }
        return -1;
    }

    function moveCursor(step) {
        const view = contentLoader.item ? contentLoader.item.resultsView : null;
        if (!view) return;
        const items = quickOpenVm.searchResults;
        let i = view.currentIndex;
        while (true) {
            i += step;
            if (i < 0 || i >= items.length)
                return;
            if (items[i].kind !== "header") {
                view.currentIndex = i;
                view.positionViewAtIndex(i, ListView.Contain);
                return;
            }
        }
    }

    function activateCursor() {
        const view = contentLoader.item ? contentLoader.item.resultsView : null;
        if (!view) return;
        const items = quickOpenVm.searchResults;
        const i = view.currentIndex;
        if (i < 0 || i >= items.length)
            return;
        const entry = items[i];
        if (entry.kind === "group") {
            quickOpenVm.toggleGroup(entry.id);
        } else if (entry.kind === "repository") {
            const covered = (quickOpenVm.groupCoverage[entry.id] || []).length > 0;
            const selected = quickOpenVm.selectedRepositoryIds.indexOf(entry.id) !== -1;
            if (!covered || selected)
                quickOpenVm.toggleRepository(entry.id);
        }
    }

    function openSession() {
        if (quickOpenVm.openQuickSession())
            root.close();
    }

    Connections {
        target: quickOpenVm
        function onQuickSessionStarted(repoIds) {
            root.sessionStarted(repoIds);
        }
    }

    Component {
        id: resultHeaderComponent

        Item {
            id: resultHeader
            readonly property var entry: parent ? parent.entry : ({})
            implicitHeight: 26

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 4
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 4
                text: (resultHeader.entry.section === "groups" ? qsTr("GROUPS") : qsTr("REPOSITORIES"))
                    + " · " + (resultHeader.entry.count || 0)
                color: root.theme.textMuted
                font.pixelSize: 10
                font.bold: true
                font.letterSpacing: 0.6
            }
        }
    }

    Component {
        id: resultGroupComponent

        QuickOpenGroupRow {
            theme: root.theme
            entry: parent ? parent.entry : ({})
            highlighted: Boolean(parent && parent.isCurrent)
        }
    }

    Component {
        id: resultRepoComponent

        QuickOpenRepoRow {
            theme: root.theme
            entry: parent ? parent.entry : ({})
            highlighted: Boolean(parent && parent.isCurrent)
        }
    }

    Loader {
        id: contentLoader
        anchors.fill: parent
        active: root.visible

        sourceComponent: Component {
            Item {
                id: modalContent
                anchors.fill: parent
                readonly property alias resultsView: searchResultsView

                function focusFilter() {
                    filterField.forceActiveFocus();
                }

    // Darkened backdrop
    Rectangle {
        anchors.fill: parent
        color: root.theme.shadowBase
        opacity: 0.68

        // The modal is a plain Item over the window (not a Popup): it must swallow hover and wheel,
        // otherwise the views underneath keep showing hover states and tooltips and keep scrolling.
        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
            onClicked: root.close()
            onWheel: wheel => wheel.accepted = true
        }
    }

    // Modal container
    Rectangle {
        width: Math.min(parent.width - 64, 840)
        height: Math.min(parent.height - 64, 570)
        anchors.centerIn: parent
        color: root.theme.surfaceElevated
        radius: 16
        border.color: root.theme.borderHighlight
        border.width: 1

        // Soft ambient drop shadow
        Rectangle {
            z: -2
            anchors.fill: parent
            anchors.margins: -10
            radius: 24
            color: root.theme.shadowBase
            opacity: 0.30
        }
        Rectangle {
            z: -1
            anchors.fill: parent
            anchors.margins: -3
            radius: 18
            color: root.theme.shadowBase
            opacity: 0.45
        }

        MouseArea {
            // Prevent inside clicks from closing the modal; swallow hover and wheel (see the backdrop)
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
            onWheel: wheel => wheel.accepted = true
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 22
            spacing: 16

            // Modal Header
            RowLayout {
                Layout.fillWidth: true

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3

                    RowLayout {
                        spacing: 10
                        Rectangle {
                            width: 32
                            height: 32
                            radius: 9
                            color: root.theme.infoBg
                            border.color: root.theme.borderHighlight
                            border.width: 1

                            FluxIcon {
                                anchors.centerIn: parent
                                theme: root.theme
                                name: "quick-open"
                                size: 16
                                color: root.theme.borderFocus
                            }
                        }
                        Text {
                            text: qsTr("Quick open")
                            color: root.theme.textPrimary
                            font.pixelSize: 17
                            font.bold: true
                        }
                    }

                    Text {
                        text: qsTr("Combine groups and individual repositories: shared repositories are merged without duplicates into a volatile session.")
                        color: root.theme.textSecondary
                        font.pixelSize: 12
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                }

                FluxActionButton {
                    iconName: "close"
                    iconSize: 16
                    Layout.preferredWidth: 30
                    Layout.preferredHeight: 30
                    leftPadding: 0
                    rightPadding: 0
                    baseColor: "transparent"
                    hoverColor: root.theme.cardHover
                    baseBorderColor: "transparent"
                    textColor: root.theme.textSecondary
                    hoverTextColor: root.theme.textPrimary
                    fontPixelSize: 14
                    fontBold: true
                    onClicked: root.close()
                }
            }

            Rectangle {
                Layout.fillWidth: true
                height: 1
                color: root.theme.border
            }

            // Two-column body: Left selection (groups / repositories), Right Deduplicated Preview
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 16

                // LEFT COLUMN: Selection
                Rectangle {
                    Layout.fillHeight: true
                    Layout.preferredWidth: 345
                    color: root.theme.inputBg
                    radius: 12
                    border.color: root.theme.border
                    border.width: 1

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            Text {
                                visible: quickOpenVm.isSearching
                                text: qsTr("Search results")
                                color: root.theme.textPrimary
                                font.pixelSize: 13
                                font.bold: true
                                Layout.preferredHeight: 34
                                verticalAlignment: Text.AlignVCenter
                            }

                            FluxSegmentedControl {
                                objectName: "quickOpenModeTabs"
                                visible: !quickOpenVm.isSearching
                                options: [
                                    { value: "groups", label: qsTr("Groups (%1)").arg(quickOpenVm.totalGroupsCount) },
                                    { value: "repositories", label: qsTr("Repositories (%1)").arg(quickOpenVm.totalRepositoriesCount) }
                                ]
                                currentValue: root.selectionMode
                                onActivated: value => root.selectionMode = value
                            }

                            Item {
                                Layout.fillWidth: true
                            }

                            FluxActionButton {
                                visible: root.selectionMode === "groups" && !quickOpenVm.isSearching
                                text: qsTr("All")
                                Layout.preferredHeight: 24
                                leftPadding: 8
                                rightPadding: 8
                                cornerRadius: root.theme.radiusXs
                                baseColor: "transparent"
                                hoverColor: root.theme.infoBg
                                baseBorderColor: "transparent"
                                textColor: root.theme.borderFocus
                                fontBold: true
                                onClicked: quickOpenVm.selectAllGroups()
                            }

                            FluxActionButton {
                                text: qsTr("None")
                                enabled: quickOpenVm.hasSelection
                                Layout.preferredHeight: 24
                                leftPadding: 8
                                rightPadding: 8
                                cornerRadius: root.theme.radiusXs
                                baseColor: "transparent"
                                hoverColor: root.theme.cardHover
                                baseBorderColor: "transparent"
                                textColor: root.theme.textSecondary
                                onClicked: quickOpenVm.clearSelection()
                            }
                        }

                        FluxTextField {
                            id: filterField
                            objectName: "quickOpenFilterField"
                            theme: root.theme
                            Layout.fillWidth: true
                            Layout.preferredHeight: 32
                            showClearButton: true
                            placeholderText: qsTr("Search groups and repositories...")
                            text: quickOpenVm.filterText
                            onTextChanged: {
                                if (quickOpenVm.filterText !== text)
                                    quickOpenVm.filterText = text;
                            }

                            // Up/Down move over the search results, Enter toggles, Ctrl+Enter opens the session
                            Keys.onPressed: event => {
                                const isEnter = event.key === Qt.Key_Return || event.key === Qt.Key_Enter;
                                if (isEnter && (event.modifiers & Qt.ControlModifier)) {
                                    root.openSession();
                                    event.accepted = true;
                                } else if (!quickOpenVm.isSearching) {
                                    return;
                                } else if (isEnter) {
                                    root.activateCursor();
                                    event.accepted = true;
                                } else if (event.key === Qt.Key_Down) {
                                    root.moveCursor(1);
                                    event.accepted = true;
                                } else if (event.key === Qt.Key_Up) {
                                    root.moveCursor(-1);
                                    event.accepted = true;
                                }
                            }
                        }

                        // Groups list (tab)
                        ListView {
                            id: groupSelectListView
                            SmoothWheelScroller {}
                            visible: !quickOpenVm.isSearching && root.selectionMode === "groups"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            maximumFlickVelocity: 6000
                            flickDeceleration: 1000
                            ScrollBar.vertical: FluxScrollBar {
                            }
                            model: quickOpenVm.availableGroups
                            spacing: 6

                            delegate: QuickOpenGroupRow {
                                width: groupSelectListView.width
                                theme: root.theme
                                entry: modelData
                            }
                        }

                        // Individual repositories list (tab)
                        ListView {
                            id: repoSelectListView
                            SmoothWheelScroller {}
                            visible: !quickOpenVm.isSearching && root.selectionMode === "repositories"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            maximumFlickVelocity: 6000
                            flickDeceleration: 1000
                            ScrollBar.vertical: FluxScrollBar {
                            }
                            model: quickOpenVm.availableRepositories
                            spacing: 6

                            delegate: QuickOpenRepoRow {
                                width: repoSelectListView.width
                                theme: root.theme
                                entry: modelData
                            }
                        }

                        // Unified search results: groups and repositories, one section each
                        ListView {
                            id: searchResultsView
                            objectName: "quickOpenSearchResults"
                            SmoothWheelScroller {}
                            visible: quickOpenVm.isSearching
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            maximumFlickVelocity: 6000
                            flickDeceleration: 1000
                            highlightFollowsCurrentItem: false
                            ScrollBar.vertical: FluxScrollBar {
                            }
                            model: quickOpenVm.searchResults
                            onModelChanged: currentIndex = root.firstResultIndex()
                            spacing: 6

                            delegate: Loader {
                                required property var modelData
                                readonly property var entry: modelData
                                readonly property bool isCurrent: ListView.isCurrentItem
                                width: searchResultsView.width
                                sourceComponent: entry.kind === "header" ? resultHeaderComponent
                                    : (entry.kind === "group" ? resultGroupComponent : resultRepoComponent)
                            }
                        }

                        // Empty state for the active list
                        Text {
                            visible: (quickOpenVm.isSearching ? searchResultsView.count
                                : (root.selectionMode === "groups" ? groupSelectListView.count : repoSelectListView.count)) === 0
                            text: quickOpenVm.filterText.length > 0
                                ? qsTr("No results for \"%1\"").arg(quickOpenVm.filterText)
                                : (root.selectionMode === "groups"
                                    ? qsTr("No groups in the catalog")
                                    : qsTr("No repositories in the catalog"))
                            color: root.theme.textMuted
                            font.pixelSize: 12
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            wrapMode: Text.WordWrap
                        }
                    }
                }

                // RIGHT COLUMN: Deduplicated Preview
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    color: root.theme.inputBg
                    radius: 12
                    border.color: root.theme.border
                    border.width: 1

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Text {
                                text: qsTr("Resulting repositories")
                                color: root.theme.textPrimary
                                font.pixelSize: 13
                                font.bold: true
                            }

                            Rectangle {
                                height: 22
                                width: uniqueCountLabel.implicitWidth + 14
                                radius: 11
                                color: root.theme.infoBg
                                border.color: root.theme.borderFocus
                                border.width: 1

                                Text {
                                    id: uniqueCountLabel
                                    anchors.centerIn: parent
                                    text: qsTr("%1 unique").arg(quickOpenVm.resolvedRepositoriesCount)
                                    color: root.theme.borderFocus
                                    font.pixelSize: 11
                                    font.bold: true
                                }
                            }

                            // Deduplicated Pill
                            Rectangle {
                                height: 22
                                width: dedupLabel.implicitWidth + 14
                                radius: 11
                                color: Qt.alpha(root.theme.accentPurple, 0.18)
                                border.color: root.theme.accentPurple
                                border.width: 1
                                visible: quickOpenVm.deduplicatedCount > 0

                                Text {
                                    id: dedupLabel
                                    anchors.centerIn: parent
                                    text: qsTr("%1 duplicates merged").arg(quickOpenVm.deduplicatedCount)
                                    color: root.theme.textPrimary
                                    font.pixelSize: 11
                                    font.bold: true
                                }
                            }

                            Item {
                                Layout.fillWidth: true
                            }
                        }

                        // Resulting repositories list
                        ListView {
                            id: previewListView
                            SmoothWheelScroller {}
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            maximumFlickVelocity: 6000
                            flickDeceleration: 1000
                            ScrollBar.vertical: FluxScrollBar {
                            }
                            model: quickOpenVm.resolvedRepositories
                            spacing: 6

                            delegate: Rectangle {
                                id: previewRow
                                width: previewListView.width
                                height: 48
                                radius: 9
                                color: root.theme.card
                                border.color: root.theme.border
                                border.width: 1

                                readonly property bool fromGroups: modelData.sourceGroups.length > 0

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 8
                                    spacing: 10

                                    FluxIcon {
                                        theme: root.theme
                                        name: "repository"
                                        size: 16
                                        color: root.theme.textSecondary
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 1

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 6

                                            Text {
                                                text: modelData.displayName
                                                color: root.theme.textPrimary
                                                font.pixelSize: 13
                                                font.bold: true
                                                elide: Text.ElideRight
                                                Layout.maximumWidth: previewRow.width * 0.5
                                            }

                                            // Provenance: the groups that include it, or "individual"
                                            Text {
                                                text: previewRow.fromGroups
                                                    ? "· " + modelData.sourceGroups.join(", ")
                                                    : "· " + qsTr("individual")
                                                color: previewRow.fromGroups && modelData.sourceGroupColor
                                                    ? modelData.sourceGroupColor
                                                    : root.theme.borderFocus
                                                font.pixelSize: 11
                                                elide: Text.ElideRight
                                                Layout.fillWidth: true
                                            }
                                        }

                                        Text {
                                            text: modelData.localPath
                                            color: root.theme.textSecondary
                                            font.pixelSize: 11
                                            elide: Text.ElideMiddle
                                            Layout.fillWidth: true
                                        }
                                    }

                                    Rectangle {
                                        visible: modelData.isMissing
                                        height: 20
                                        width: 62
                                        radius: root.theme.radiusXs
                                        color: root.theme.dangerBg
                                        border.color: root.theme.danger
                                        border.width: 1

                                        Text {
                                            anchors.centerIn: parent
                                            text: qsTr("Missing")
                                            color: root.theme.dangerText
                                            font.pixelSize: 10
                                            font.bold: true
                                        }
                                    }

                                    // Only individual picks can be removed from here; group members follow the group
                                    FluxActionButton {
                                        visible: modelData.isExplicit && !previewRow.fromGroups
                                        iconName: "close"
                                        iconSize: 13
                                        Layout.preferredWidth: 24
                                        Layout.preferredHeight: 24
                                        leftPadding: 0
                                        rightPadding: 0
                                        cornerRadius: root.theme.radiusXs
                                        baseColor: "transparent"
                                        hoverColor: root.theme.cardHover
                                        baseBorderColor: "transparent"
                                        textColor: root.theme.textSecondary
                                        hoverTextColor: root.theme.textPrimary
                                        fontPixelSize: 11
                                        onClicked: quickOpenVm.toggleRepository(modelData.id)
                                    }
                                }
                            }

                            // Placeholder when nothing is selected
                            Item {
                                anchors.centerIn: parent
                                visible: quickOpenVm.resolvedRepositoriesCount === 0
                                width: 260
                                height: 80

                                ColumnLayout {
                                    anchors.centerIn: parent
                                    spacing: 4

                                    Text {
                                        text: qsTr("Nothing selected")
                                        color: root.theme.textSecondary
                                        font.pixelSize: 13
                                        font.bold: true
                                        Layout.alignment: Qt.AlignHCenter
                                    }

                                    Text {
                                        text: qsTr("Select groups or individual repositories on the left to generate the volatile multi-repo context.")
                                        color: root.theme.textMuted
                                        font.pixelSize: 11
                                        wrapMode: Text.WordWrap
                                        Layout.maximumWidth: 260
                                        horizontalAlignment: Text.AlignHCenter
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Footer with action buttons
            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                Text {
                    text: quickOpenVm.isSearching
                        ? qsTr("↑↓ move · Enter select · Ctrl+Enter open")
                        : qsTr("Quick sessions do not modify the workspace configuration files.")
                    color: root.theme.textMuted
                    font.pixelSize: 11
                    Layout.fillWidth: true
                }

                FluxActionButton {
                    text: qsTr("Cancel")
                    Layout.preferredHeight: 36
                    leftPadding: 16
                    rightPadding: 16
                    fontPixelSize: 12
                    fontBold: true
                    onClicked: root.close()
                }

                FluxActionButton {
                    enabled: quickOpenVm.resolvedRepositoriesCount > 0
                    iconName: "quick-open"
                    iconColor: root.theme.selectionText
                    text: qsTr("Open quick session (%1 repos)").arg(quickOpenVm.resolvedRepositoriesCount)
                    Layout.preferredHeight: 36
                    leftPadding: 18
                    rightPadding: 18
                    baseColor: root.theme.accentBlue
                    hoverColor: root.theme.accentBlueHover
                    baseBorderColor: root.theme.borderFocus
                    textColor: root.theme.selectionText
                    fontPixelSize: 12
                    fontBold: true
                    onClicked: root.openSession()
                }
            }
        }
    }
            }
        }
    }
}
