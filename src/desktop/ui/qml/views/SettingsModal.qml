// No "pragma ComponentBehavior: Bound": on Qt 6.4 (Ubuntu 24.04) a Loader creates its item in a child
// context, and a bound component refuses to be created outside its own, so every Loader here would fail.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

// Application settings: a sidebar of areas and one page per area. To add an area, create a
// Settings<Name>Page.qml, add it to `areas` and to the page Loader's switch below (by area id).
// The AI area exists only while AI is enabled; it comes last so the other areas keep their index.
Dialog {
    id: root

    readonly property FluxTheme theme: Theme

    property var settingsVm: null
    property var pluginsVm: null
    // AiProviderViewModel: API key and connection test of the AI provider
    property var aiProviderVm: null
    property var localEngineVm: null
    // Registered repositories (RepositoryListModel: id, displayName, localPath) for the AI exceptions
    property var repositoriesModel: null
    property int currentArea: 0
    property string requestedMenuContext: "commit"

    readonly property bool aiEnabled: Boolean(settingsVm && settingsVm.aiEnabled)
    readonly property var areas: {
        const list = [
            { id: "general", iconName: "settings", title: qsTr("General") },
            { id: "appearance", iconName: "palette", title: qsTr("Appearance") },
            { id: "commits", iconName: "commit", title: qsTr("Commits") },
            { id: "terminal", iconName: "terminal", title: qsTr("Terminal") },
            { id: "shortcuts", iconName: "key", title: qsTr("Shortcuts") },
            { id: "plugins", iconName: "grid", title: qsTr("Plugins") },
            { id: "context-menus", iconName: "list", title: qsTr("Context menus") }
        ];
        if (aiEnabled) list.push({ id: "ai", iconName: "lightbulb", title: qsTr("AI") });
        return list;
    }

    // AI turned off while its area is shown (only possible from outside the modal): back to General
    onAreasChanged: if (currentArea >= areas.length) currentArea = 0

    // Opens the modal on an area ("general", "appearance", "commits", "terminal", "shortcuts", "plugins", "ai")
    function openArea(areaId) {
        const index = root.areas.findIndex(function (area) { return area.id === areaId; });
        if (index >= 0) root.currentArea = index;
        root.open();
    }

    function openContextMenu(context) {
        requestedMenuContext = context;
        openArea("context-menus");
    }

    title: qsTr("Settings")
    modal: true
    readonly property bool editingContextMenus: areas[currentArea]?.id === "context-menus"
    width: editingContextMenus ? Math.min(1010, Overlay.overlay ? Overlay.overlay.width - 48 : 1010) : 760
    height: editingContextMenus ? Math.min(630, Overlay.overlay ? Overlay.overlay.height - 26 : 630) : 560
    padding: 0
    anchors.centerIn: Overlay.overlay

    background: FluxModalBackground {}

    header: FluxModalHeader {
        iconName: "settings"
        titleText: qsTr("Settings")
        onCloseRequested: root.close()
    }

    Component {
        id: generalPageComponent
        SettingsGeneralPage { settingsVm: root.settingsVm }
    }

    Component {
        id: appearancePageComponent
        SettingsAppearancePage { settingsVm: root.settingsVm }
    }

    Component {
        id: commitsPageComponent
        SettingsCommitsPage { settingsVm: root.settingsVm }
    }

    Component {
        id: terminalPageComponent
        SettingsTerminalPage { settingsVm: root.settingsVm }
    }

    Component {
        id: shortcutsPageComponent
        SettingsShortcutsPage { settingsVm: root.settingsVm }
    }

    Component {
        id: pluginsPageComponent
        SettingsPluginsPage { pluginsVm: root.pluginsVm }
    }

    Component {
        id: aiPageComponent
        SettingsAiPage {
            settingsVm: root.settingsVm
            aiProviderVm: root.aiProviderVm
            localEngineVm: root.localEngineVm
            repositoriesModel: root.repositoriesModel
        }
    }

    Component {
        id: contextMenusPageComponent
        SettingsContextMenusPage { requestedContext: root.requestedMenuContext }
    }

    contentItem: Loader {
        id: contentLoader
        active: root.visible
        sourceComponent: Component {
            RowLayout {
                spacing: 0

                Rectangle {
                    Layout.preferredWidth: 190
                    Layout.fillHeight: true
                    color: root.theme.surface

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 4

                        Repeater {
                            model: root.areas

                            delegate: SettingsNavItem {
                                required property int index
                                required property var modelData

                                Layout.fillWidth: true
                                iconName: modelData.iconName
                                label: modelData.title
                                selected: root.currentArea === index
                                onClicked: root.currentArea = index
                            }
                        }

                        Item { Layout.fillHeight: true }
                    }
                }

                Rectangle {
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    color: root.theme.border
                }

                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    // A page taller than the dialog scrolls instead of being squeezed (rows overlapping) or
                    // drawn past the dialog. Pages with their own scroll view fill the view.
                    Flickable {
                        id: pageFlick
                        objectName: "settingsPageFlick"
                        anchors.fill: parent
                        anchors.margins: 20
                        clip: true
                        contentWidth: width
                        contentHeight: pageLoader.height
                        boundsBehavior: Flickable.StopAtBounds
                        interactive: contentHeight > height
                        ScrollBar.vertical: FluxScrollBar {}

                        Loader {
                            id: pageLoader
                            readonly property string areaId: root.areas[root.currentArea] ? root.areas[root.currentArea].id : ""
                            readonly property bool scrollsItself: areaId === "shortcuts" || areaId === "plugins"
                                || areaId === "context-menus" || areaId === "ai"
                            width: pageFlick.width
                            height: scrollsItself ? pageFlick.height
                                : Math.max(pageFlick.height, item ? item.implicitHeight : 0)
                            onSourceComponentChanged: pageFlick.contentY = 0
                            sourceComponent: {
                                switch (areaId) {
                                case "appearance": return appearancePageComponent;
                                case "commits": return commitsPageComponent;
                                case "terminal": return terminalPageComponent;
                                case "shortcuts": return shortcutsPageComponent;
                                case "plugins": return pluginsPageComponent;
                                case "context-menus": return contextMenusPageComponent;
                                case "ai": return root.aiEnabled ? aiPageComponent : generalPageComponent;
                                default: return generalPageComponent;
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

        Item { Layout.fillWidth: true }

        FluxActionButton {
            text: qsTr("Close")
            Layout.preferredHeight: 34
            fontPixelSize: 12
            onClicked: root.close()
        }
    }
}
