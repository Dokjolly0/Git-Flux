import QtQuick
import QtQuick.Controls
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
        filterField.forceActiveFocus();
    }

    function close() {
        visible = false;
    }

    Connections {
        target: quickOpenVm
        function onQuickSessionStarted(repoIds) {
            root.sessionStarted(repoIds);
        }
    }

    // Darkened backdrop
    Rectangle {
        anchors.fill: parent
        color: root.theme.shadowBase
        opacity: 0.68

        MouseArea {
            anchors.fill: parent
            onClicked: root.close()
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
            // Prevent inside clicks from closing the modal
            anchors.fill: parent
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

                            Text {
                                anchors.centerIn: parent
                                text: "⚡"
                                font.pixelSize: 16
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
                    text: "✕"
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

                            FluxSegmentedControl {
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
                                visible: root.selectionMode === "groups"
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
                            theme: root.theme
                            Layout.fillWidth: true
                            Layout.preferredHeight: 32
                            showClearButton: true
                            placeholderText: root.selectionMode === "groups"
                                ? qsTr("Filter groups...")
                                : qsTr("Filter repositories by name or path...")
                            text: quickOpenVm.filterText
                            onTextChanged: {
                                if (quickOpenVm.filterText !== text)
                                    quickOpenVm.filterText = text;
                            }
                        }

                        // Groups list
                        ListView {
                            id: groupSelectListView
                            SmoothWheelScroller {}
                            visible: root.selectionMode === "groups"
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

                            delegate: Rectangle {
                                id: qoGrpRow
                                width: groupSelectListView.width
                                height: 44
                                radius: 9
                                readonly property color grpAccent: (modelData.groupColor && modelData.groupColor.length > 0) ? modelData.groupColor : root.theme.borderFocus
                                readonly property bool isSelected: quickOpenVm.selectedGroupIds.indexOf(modelData.id) !== -1
                                color: isSelected ? Qt.alpha(grpAccent, 0.16) : (mouseArea.containsMouse ? root.theme.cardHover : root.theme.surface)
                                border.color: isSelected ? grpAccent : (mouseArea.containsMouse ? Qt.alpha(grpAccent, 0.50) : root.theme.borderSubtle)
                                border.width: 1

                                Behavior on color {
                                    ColorAnimation {
                                        duration: 110
                                    }
                                }
                                Behavior on border.color {
                                    ColorAnimation {
                                        duration: 110
                                    }
                                }

                                MouseArea {
                                    id: mouseArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: quickOpenVm.toggleGroup(modelData.id)
                                }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 12
                                    spacing: 10

                                    Rectangle {
                                        width: 18
                                        height: 18
                                        radius: root.theme.radiusXs
                                        color: qoGrpRow.isSelected ? qoGrpRow.grpAccent : root.theme.inputBg
                                        border.color: qoGrpRow.isSelected ? qoGrpRow.grpAccent : Qt.alpha(qoGrpRow.grpAccent, 0.55)
                                        border.width: 1.5

                                        Behavior on color {
                                            ColorAnimation {
                                                duration: 110
                                            }
                                        }

                                        Text {
                                            anchors.centerIn: parent
                                            text: "✓"
                                            color: root.theme.inputBg
                                            font.pixelSize: 11
                                            font.bold: true
                                            visible: qoGrpRow.isSelected
                                        }
                                    }

                                    Rectangle {
                                        width: 8
                                        height: 8
                                        radius: 4
                                        color: qoGrpRow.grpAccent
                                    }

                                    Text {
                                        text: modelData.name
                                        color: root.theme.textPrimary
                                        font.pixelSize: 13
                                        font.bold: qoGrpRow.isSelected
                                        Layout.fillWidth: true
                                        elide: Text.ElideRight
                                    }

                                    Rectangle {
                                        height: 20
                                        width: countText.implicitWidth + 14
                                        radius: 10
                                        color: Qt.alpha(qoGrpRow.grpAccent, 0.14)
                                        border.color: Qt.alpha(qoGrpRow.grpAccent, 0.45)
                                        border.width: 1

                                        Text {
                                            id: countText
                                            anchors.centerIn: parent
                                            text: qsTr("%1 repos").arg(modelData.repositoryCount)
                                            color: root.theme.textPrimary
                                            font.pixelSize: 10
                                            font.bold: true
                                        }
                                    }
                                }
                            }
                        }

                        // Individual repositories list
                        ListView {
                            id: repoSelectListView
                            SmoothWheelScroller {}
                            visible: root.selectionMode === "repositories"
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

                            delegate: Rectangle {
                                id: qoRepoRow
                                width: repoSelectListView.width
                                height: 48
                                radius: 9
                                readonly property var coveringGroups: quickOpenVm.groupCoverage[modelData.id] || []
                                readonly property bool isCovered: coveringGroups.length > 0
                                readonly property bool isSelected: quickOpenVm.selectedRepositoryIds.indexOf(modelData.id) !== -1
                                readonly property bool isChecked: isSelected || isCovered
                                // Covered and not picked individually: shown as included, but not toggleable
                                readonly property bool isLocked: isCovered && !isSelected
                                readonly property color rowAccent: root.theme.borderFocus
                                opacity: isLocked ? 0.62 : 1.0
                                color: isSelected ? Qt.alpha(rowAccent, 0.16) : (repoMouseArea.containsMouse && !isLocked ? root.theme.cardHover : root.theme.surface)
                                border.color: isSelected ? rowAccent : (repoMouseArea.containsMouse && !isLocked ? Qt.alpha(rowAccent, 0.50) : root.theme.borderSubtle)
                                border.width: 1

                                Behavior on color {
                                    ColorAnimation {
                                        duration: 110
                                    }
                                }

                                MouseArea {
                                    id: repoMouseArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    enabled: !qoRepoRow.isLocked
                                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                    onClicked: quickOpenVm.toggleRepository(modelData.id)
                                }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 12
                                    spacing: 10

                                    Rectangle {
                                        width: 18
                                        height: 18
                                        radius: root.theme.radiusXs
                                        color: qoRepoRow.isChecked ? qoRepoRow.rowAccent : root.theme.inputBg
                                        border.color: qoRepoRow.isChecked ? qoRepoRow.rowAccent : Qt.alpha(qoRepoRow.rowAccent, 0.55)
                                        border.width: 1.5

                                        Text {
                                            anchors.centerIn: parent
                                            text: "✓"
                                            color: root.theme.inputBg
                                            font.pixelSize: 11
                                            font.bold: true
                                            visible: qoRepoRow.isChecked
                                        }
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 1

                                        Text {
                                            text: modelData.displayName
                                            color: root.theme.textPrimary
                                            font.pixelSize: 13
                                            font.bold: qoRepoRow.isSelected
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                        }

                                        Text {
                                            text: qoRepoRow.isCovered
                                                ? qsTr("Included by %1").arg(qoRepoRow.coveringGroups.join(", "))
                                                : modelData.localPath
                                            color: qoRepoRow.isCovered ? root.theme.borderFocus : root.theme.textSecondary
                                            font.pixelSize: 11
                                            elide: qoRepoRow.isCovered ? Text.ElideRight : Text.ElideMiddle
                                            Layout.fillWidth: true
                                        }
                                    }

                                    Text {
                                        visible: modelData.isMissing
                                        text: qsTr("Missing")
                                        color: root.theme.dangerText
                                        font.pixelSize: 10
                                        font.bold: true
                                    }
                                }
                            }
                        }

                        // Empty state for the active list
                        Text {
                            visible: (root.selectionMode === "groups" ? groupSelectListView.count : repoSelectListView.count) === 0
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
                                    text: qsTr("⚡ %1 duplicates merged").arg(quickOpenVm.deduplicatedCount)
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

                                    Text {
                                        text: "📁"
                                        font.pixelSize: 14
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
                                                color: previewRow.fromGroups ? root.theme.textSecondary : root.theme.borderFocus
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
                                        text: "✕"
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
                    text: qsTr("Quick sessions do not modify the workspace configuration files.")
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
                    text: qsTr("⚡ Open quick session (%1 repos)").arg(quickOpenVm.resolvedRepositoriesCount)
                    Layout.preferredHeight: 36
                    leftPadding: 18
                    rightPadding: 18
                    baseColor: root.theme.accentBlue
                    hoverColor: root.theme.accentBlueHover
                    baseBorderColor: root.theme.borderFocus
                    textColor: root.theme.selectionText
                    fontPixelSize: 12
                    fontBold: true
                    onClicked: {
                        if (quickOpenVm.openQuickSession()) {
                            root.close();
                        }
                    }
                }
            }
        }
    }
}
