import QtQuick
import QtQuick.Controls.Basic

import "themes"
import "views"

ApplicationWindow {
    id: appWindow
    visible: true
    width: 1560
    height: 900
    minimumWidth: 1120
    minimumHeight: 640
    title: "Git Flux"
    color: fluxTheme.canvas

    FluxTheme {
        id: fluxTheme
    }

    Item {
        visible: false
        Component.onCompleted: {
            if (ToolTip.toolTip) {
                ToolTip.toolTip.topPadding = 7;
                ToolTip.toolTip.bottomPadding = 7;
                ToolTip.toolTip.leftPadding = 11;
                ToolTip.toolTip.rightPadding = 11;
                ToolTip.toolTip.font.pixelSize = 11;
                const bg = ToolTip.toolTip.background as Rectangle;
                if (bg) {
                    bg.radius = fluxTheme.radiusSm;
                    bg.color = Qt.binding(function () { return fluxTheme.surfaceElevated; });
                    bg.border.color = Qt.binding(function () { return fluxTheme.borderHighlight; });
                }
                const ci = ToolTip.toolTip.contentItem as Text;
                if (ci) {
                    ci.color = Qt.binding(function () { return fluxTheme.textPrimary; });
                }
            }
        }
    }

    property string currentView: "home" // "home" or "session"

    // Not named "settingsVm": a binding "settingsVm: ... settingsVm ..." on a child would resolve to its own property.
    readonly property var settingsVmRef: (typeof settingsVm !== "undefined") ? settingsVm : null

    // Main View: 3-Column Home Hub
    HomeHubView {
        id: homeHubView
        anchors.fill: parent
        visible: appWindow.currentView === "home"

        onQuickOpenRequested: {
            quickOpenModal.open();
        }

        onSettingsRequested: settingsModal.open()

        onRepositoryOpened: function (repoId, name, path) {
            if (typeof workspaceSessionVm !== "undefined") {
                workspaceSessionVm.openRepository(repoId, name, path);
                appWindow.currentView = "session";
            }
        }

        onGroupOpened: function (groupId, groupName, repoIds) {
            if (typeof workspaceSessionVm !== "undefined") {
                workspaceSessionVm.openGroup(groupName, repoIds, groupId);
                appWindow.currentView = "session";
            }
        }

        onWorkspaceOpened: function (workspaceId) {
            if (typeof workspaceSessionVm !== "undefined") {
                workspaceSessionVm.openWorkspace(workspaceId);
                appWindow.currentView = "session";
            }
        }
    }

    // Multi-Repo Session View (Working Tree, Staging, Diff Viewer)
    WorkspaceSessionView {
        anchors.fill: parent
        visible: appWindow.currentView === "session"
        sessionVm: (typeof workspaceSessionVm !== "undefined") ? workspaceSessionVm : null

        onReturnToHomeRequested: {
            appWindow.currentView = "home";
        }

        onQuickOpenRequested: {
            quickOpenModal.open();
        }

        onSettingsRequested: settingsModal.open()
    }

    // Whatever closed the last tab (tab close button, group close, shortcuts), the session view has nothing
    // left to show: go back to the Home. Handled here and not in the tab delegate, which is destroyed by the close.
    Connections {
        target: (typeof workspaceSessionVm !== "undefined") ? workspaceSessionVm : null
        function onTabsChanged() {
            if (appWindow.currentView === "session" && !workspaceSessionVm.hasOpenTabs) {
                appWindow.currentView = "home";
            }
        }
    }

    // Application settings, reachable from both the Home and the session view
    SettingsModal {
        id: settingsModal
        objectName: "settingsModal"
        settingsVm: appWindow.settingsVmRef
    }

    // Modal Overlay: Multi-Group Quick Open
    QuickOpenModal {
        id: quickOpenModal
        anchors.fill: parent

        onSessionStarted: function (repoIds) {
            if (typeof workspaceSessionVm !== "undefined") {
                workspaceSessionVm.openRepositories(repoIds);
                appWindow.currentView = "session";
            }
        }
    }

    // =========================================================================
    // GLOBAL KEYBOARD SHORTCUTS
    // =========================================================================

    // Quick Open (Ctrl+P / Cmd+P)
    Shortcut {
        sequence: "Ctrl+P"
        onActivated: quickOpenModal.open()
    }
    Shortcut {
        sequence: "Ctrl+Shift+P"
        onActivated: quickOpenModal.open()
    }

    // Settings (Ctrl+,)
    Shortcut {
        sequence: "Ctrl+,"
        onActivated: settingsModal.open()
    }

    // Add Local Repository (Ctrl+O)
    Shortcut {
        sequences: [StandardKey.Open]
        onActivated: {
            if (appWindow.currentView !== "home") {
                appWindow.currentView = "home";
            }
            homeHubView.openAddRepoDialog();
        }
    }

    // Clone Remote Repository (Ctrl+Shift+O / Ctrl+N)
    Shortcut {
        sequence: "Ctrl+Shift+O"
        onActivated: {
            if (appWindow.currentView !== "home") {
                appWindow.currentView = "home";
            }
            homeHubView.openCloneModal();
        }
    }
    Shortcut {
        sequences: [StandardKey.New]
        onActivated: {
            if (appWindow.currentView !== "home") {
                appWindow.currentView = "home";
            }
            homeHubView.openCloneModal();
        }
    }

    // Global Refresh (F5 / Ctrl+R)
    Shortcut {
        sequences: [StandardKey.Refresh]
        onActivated: {
            if (appWindow.currentView === "home") {
                if (typeof homeHubVm !== "undefined") homeHubVm.refreshAll();
            } else {
                if (typeof workspaceSessionVm !== "undefined") workspaceSessionVm.refreshActiveTab();
            }
        }
    }

    // Toggle Integrated Bottom Terminal (Ctrl+T)
    Shortcut {
        sequence: "Ctrl+T"
        enabled: appWindow.currentView === "session"
        onActivated: {
            if (typeof terminalSessionVm !== "undefined" && terminalSessionVm) {
                terminalSessionVm.toggleVisible();
            }
        }
    }

    // Close the active repository tab (Ctrl+W). The terminal keeps Ctrl+W for its own tabs while it has focus
    // (it accepts the ShortcutOverride, so this shortcut does not fire there).
    Shortcut {
        sequence: "Ctrl+W"
        enabled: appWindow.currentView === "session"
        onActivated: {
            if (typeof workspaceSessionVm !== "undefined") workspaceSessionVm.closeTab(workspaceSessionVm.activeTabIndex);
        }
    }

    // Close all tabs (Ctrl+Shift+W)
    Shortcut {
        sequence: "Ctrl+Shift+W"
        enabled: appWindow.currentView === "session"
        onActivated: {
            if (typeof workspaceSessionVm !== "undefined") workspaceSessionVm.closeAllTabs();
        }
    }

    // Close the tabs of the active tab's group (Ctrl+Alt+W); no-op when the active tab is ungrouped
    Shortcut {
        sequence: "Ctrl+Alt+W"
        enabled: appWindow.currentView === "session"
        onActivated: {
            if (typeof workspaceSessionVm !== "undefined") workspaceSessionVm.closeActiveGroupTabs();
        }
    }

    // Global Escape
    Shortcut {
        sequence: "Escape"
        onActivated: {
            if (quickOpenModal.visible) {
                quickOpenModal.close();
            } else if (typeof terminalSessionVm !== "undefined" && terminalSessionVm && terminalSessionVm.pagerActive) {
                terminalSessionVm.closePager();
            } else if (typeof terminalSessionVm !== "undefined" && terminalSessionVm && terminalSessionVm.hasCompletions) {
                terminalSessionVm.dismissCompletions();
            }
        }
    }
}
