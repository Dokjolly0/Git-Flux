// No "pragma ComponentBehavior: Bound": on Qt 6.4 (Ubuntu 24.04) a Loader creates its item in a child
// context, and a bound component refuses to be created outside its own, so every Loader here would fail.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"
import GitFlux.Native

// Read-only list of the keyboard shortcuts as they are now (customizations included), grouped by category and
// searchable by command or key. "Customize..." leads to the Settings area where they are edited.
Dialog {
    id: root

    readonly property FluxTheme theme: Theme

    // Followed only to re-translate the command titles when the language changes
    property var settingsVm: null

    signal customizeRequested()

    property string rawFilterText: ""
    readonly property string filterText: root.rawFilterText.trim().toLowerCase()

    readonly property var groups: {
        FluxShortcuts.revision;
        if (root.settingsVm) root.settingsVm.language;
        const ids = FluxShortcuts.ids();
        return FluxShortcuts.categories.map(function (category) {
            return {
                title: FluxShortcuts.categoryTitle(category),
                ids: ids.filter(function (id) {
                    return FluxShortcuts.category(id) === category && root.matchesFilter(id);
                })
            };
        }).filter(function (group) { return group.ids.length > 0; });
    }

    function matchesFilter(id) {
        if (root.filterText.length === 0) return true;
        if (FluxShortcuts.title(id).toLowerCase().indexOf(root.filterText) >= 0) return true;
        return FluxShortcuts.editableKeys(id).some(function (key) {
            return FluxShortcuts.keyLabel(key).toLowerCase().indexOf(root.filterText) >= 0;
        });
    }

    title: qsTr("Keyboard shortcuts")
    modal: true
    width: 620
    height: 560
    padding: 0
    anchors.centerIn: Overlay.overlay

    onOpened: {
        root.rawFilterText = "";
        if (contentLoader.item) {
            contentLoader.item.resetAndFocusSearch();
        }
    }

    background: FluxModalBackground {}

    header: FluxModalHeader {
        iconName: "key"
        titleText: qsTr("Keyboard shortcuts")
        onCloseRequested: root.close()
    }

    contentItem: Loader {
        id: contentLoader
        active: root.visible
        sourceComponent: Component {
            ColumnLayout {
                spacing: 12

                function resetAndFocusSearch() {
                    searchField.text = "";
                    searchField.forceActiveFocus();
                }

                FluxTextField {
                    id: searchField
                    objectName: "cheatSheetSearchField"
                    Layout.fillWidth: true
                    Layout.topMargin: 16
                    Layout.leftMargin: 18
                    Layout.rightMargin: 18
                    Layout.preferredHeight: 32
                    placeholderText: qsTr("Search by command or key...")
                    showClearButton: true
                    onTextChanged: root.rawFilterText = text
                }

                Flickable {
                    id: listFlick
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.leftMargin: 18
                    Layout.rightMargin: 6
                    clip: true
                    contentWidth: width
                    contentHeight: groupsColumn.implicitHeight + 12
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: FluxScrollBar {}

                    ColumnLayout {
                        id: groupsColumn
                        width: listFlick.width - 12
                        spacing: 14

                        Text {
                            Layout.fillWidth: true
                            visible: root.groups.length === 0
                            text: qsTr("No command matches the search.")
                            color: root.theme.textMuted
                            font.pixelSize: root.theme.fontBody
                        }

                        Repeater {
                            model: root.groups

                            delegate: ColumnLayout {
                                id: group
                                required property var modelData

                                Layout.fillWidth: true
                                spacing: 4

                                Text {
                                    Layout.fillWidth: true
                                    text: group.modelData.title
                                    color: root.theme.textSecondary
                                    font.pixelSize: root.theme.fontCaption
                                    font.bold: true
                                    font.capitalization: Font.AllUppercase
                                }

                                Repeater {
                                    model: group.modelData.ids

                                    delegate: Rectangle {
                                        id: line
                                        required property string modelData
                                        required property int index

                                        Layout.fillWidth: true
                                        implicitHeight: 30
                                        radius: root.theme.radiusXs
                                        color: line.index % 2 === 0 ? "transparent" : root.theme.surface

                                        RowLayout {
                                            anchors.fill: parent
                                            anchors.leftMargin: 8
                                            anchors.rightMargin: 8
                                            spacing: 8

                                            Text {
                                                Layout.fillWidth: true
                                                text: FluxShortcuts.context(line.modelData) === "terminal"
                                                    ? qsTr("%1 (terminal focused)").arg(FluxShortcuts.title(line.modelData))
                                                    : FluxShortcuts.title(line.modelData)
                                                color: root.theme.textPrimary
                                                font.pixelSize: root.theme.fontBody
                                                elide: Text.ElideRight
                                            }

                                            Repeater {
                                                model: { FluxShortcuts.revision; return FluxShortcuts.editableKeys(line.modelData); }

                                                delegate: FluxKeyChip {
                                                    required property string modelData
                                                    text: FluxShortcuts.keyLabel(modelData)
                                                }
                                            }

                                            Text {
                                                visible: { FluxShortcuts.revision; return FluxShortcuts.editableKeys(line.modelData).length === 0; }
                                                text: qsTr("No key")
                                                color: root.theme.textPlaceholder
                                                font.pixelSize: root.theme.fontCaption
                                                font.italic: true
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

    footer: FluxModalFooter {
        footerHeight: 54
        horizontalMargin: 18

        FluxActionButton {
            objectName: "cheatSheetCustomizeButton"
            text: qsTr("Customize...")
            iconName: "edit"
            Layout.preferredHeight: 34
            fontPixelSize: 12
            onClicked: root.customizeRequested()
        }

        Item { Layout.fillWidth: true }

        FluxActionButton {
            text: qsTr("Close")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            onClicked: root.close()
        }
    }
}
