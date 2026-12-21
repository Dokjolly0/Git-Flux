import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import GitFlux.Native

import "themes"
import "views"

ApplicationWindow {
    id: appWindow

    // Window and panel sizes of the last run (absent in QML-only tests, which keep the defaults)
    readonly property var layoutVmRef: (typeof sessionLayoutVm !== "undefined") ? sessionLayoutVm : null
    // Context properties read here, not inside SettingsModal: there a binding named like one of its own properties
    // would read that property, and the AI page would get null
    readonly property var aiProviderVmRef: (typeof aiProviderVm !== "undefined") ? aiProviderVm : null
    readonly property var localEngineVmRef: (typeof localEngineVm !== "undefined") ? localEngineVm : null

    // Read once at startup: the view model's values are constant
    x: layoutVmRef ? layoutVmRef.windowX : 0
    y: layoutVmRef ? layoutVmRef.windowY : 0
    width: layoutVmRef ? layoutVmRef.windowWidth : 1560
    height: layoutVmRef ? layoutVmRef.windowHeight : 900
    visibility: (layoutVmRef && layoutVmRef.windowMaximized) ? Window.Maximized : Window.Windowed
    minimumWidth: 1120
    minimumHeight: 640
    title: "Git Flux"
    color: fluxTheme.canvas

    // Only the normal geometry is remembered: maximized, the window keeps the size it goes back to
    function saveWindowGeometry() {
        if (!appWindow.layoutVmRef) return;
        if (appWindow.visibility === Window.Windowed) {
            appWindow.layoutVmRef.setWindowGeometry(appWindow.x, appWindow.y, appWindow.width, appWindow.height);
        }
    }
    onXChanged: saveWindowGeometry()
    onYChanged: saveWindowGeometry()
    onWidthChanged: saveWindowGeometry()
    onHeightChanged: saveWindowGeometry()
    onVisibilityChanged: {
        if (!appWindow.layoutVmRef) return;
        // Minimized and full screen say nothing about how the window should come back
        if (appWindow.visibility === Window.Maximized) {
            appWindow.layoutVmRef.setWindowMaximized(true);
        } else if (appWindow.visibility === Window.Windowed) {
            appWindow.layoutVmRef.setWindowMaximized(false);
            saveWindowGeometry();
        }
    }

    // Tabs open at the last exit (Settings > General can turn it off)
    Component.onCompleted: {
        if (typeof workspaceSessionVm !== "undefined" && workspaceSessionVm && workspaceSessionVm.restoreLastSession()) {
            appWindow.currentView = "session";
        }
    }

    readonly property FluxTheme fluxTheme: Theme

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
    property bool sessionEverOpened: false
    onCurrentViewChanged: {
        if (currentView === "session") {
            sessionEverOpened = true;
        }
    }

    // Not named "settingsVm": a binding "settingsVm: ... settingsVm ..." on a child would resolve to its own property.
    readonly property var settingsVmRef: (typeof settingsVm !== "undefined") ? settingsVm : null
    readonly property var pluginsVmRef: (typeof pluginsVm !== "undefined") ? pluginsVm : null
    readonly property var codeStatsVmRef: (typeof codeStatsVm !== "undefined") ? codeStatsVm : null
    readonly property var secretScanVmRef: (typeof secretScanVm !== "undefined") ? secretScanVm : null
    readonly property var aiEvidenceVmRef: (typeof aiEvidenceVm !== "undefined") ? aiEvidenceVm : null
    readonly property var aiExplainVmRef: (typeof aiExplainVm !== "undefined") ? aiExplainVm : null
    readonly property var changelogVmRef: (typeof changelogVm !== "undefined") ? changelogVm : null
    readonly property var codeSearchVmRef: (typeof codeSearchVm !== "undefined") ? codeSearchVm : null
    readonly property var historyRewriteVmRef: (typeof historyRewriteVm !== "undefined") ? historyRewriteVm : null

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

    // Multi-Repo Session View (Working Tree, Staging, Diff Viewer) — created lazily on first session open
    Loader {
        id: sessionViewLoader
        anchors.fill: parent
        active: appWindow.sessionEverOpened || appWindow.currentView === "session"
        visible: appWindow.currentView === "session"
        sourceComponent: Component {
            WorkspaceSessionView {
                anchors.fill: parent
                sessionVm: (typeof workspaceSessionVm !== "undefined") ? workspaceSessionVm : null
                pluginsVm: appWindow.pluginsVmRef
                codeStatsVm: appWindow.codeStatsVmRef
                secretScanVm: appWindow.secretScanVmRef
                aiEvidenceVm: appWindow.aiEvidenceVmRef
                aiExplainVm: appWindow.aiExplainVmRef
                changelogVm: appWindow.changelogVmRef
                codeSearchVm: appWindow.codeSearchVmRef
                historyRewriteVm: appWindow.historyRewriteVmRef

                onReturnToHomeRequested: {
                    appWindow.currentView = "home";
                }

                onQuickOpenRequested: {
                    quickOpenModal.open();
                }

                onSettingsRequested: settingsModal.open()
                onOpenPluginSettingsRequested: settingsModal.openArea("plugins")
            }
        }
    }

    // Whatever closed the last tab (tab close button, group close, shortcuts), the session view has nothing
    // left to show: go back to the Home. Handled here and not in the tab delegate, which is destroyed by the close.
    Timer {
        id: idleGcTimer
        interval: 250
        repeat: false
        onTriggered: {
            if (appWindow.currentView === "home"
                && (typeof workspaceSessionVm === "undefined" || !workspaceSessionVm || !workspaceSessionVm.hasOpenTabs)) {
                gc();
                UiUtils.reclaimMemory();
            }
        }
    }

    Connections {
        target: (typeof workspaceSessionVm !== "undefined") ? workspaceSessionVm : null
        function onTabsChanged() {
            if (appWindow.currentView === "session" && !workspaceSessionVm.hasOpenTabs) {
                appWindow.currentView = "home";
                idleGcTimer.restart();
            }
        }
    }

    // Application settings, reachable from both the Home and the session view
    SettingsModal {
        id: settingsModal
        objectName: "settingsModal"
        settingsVm: appWindow.settingsVmRef
        pluginsVm: appWindow.pluginsVmRef
        aiProviderVm: appWindow.aiProviderVmRef
        localEngineVm: appWindow.localEngineVmRef
        repositoriesModel: (typeof homeHubVm !== "undefined") ? homeHubVm.repositories : null
    }

    Connections {
        target: ContextActions
        function onEditorRequested(context) { settingsModal.openContextMenu(context); }
    }

    // Read-only list of the current keyboard shortcuts; "Customize..." opens their Settings area
    ShortcutCheatSheet {
        id: shortcutCheatSheet
        objectName: "shortcutCheatSheet"
        settingsVm: appWindow.settingsVmRef
        onCustomizeRequested: {
            shortcutCheatSheet.close();
            settingsModal.openArea("shortcuts");
        }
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
    // Keys come from the FluxShortcuts catalog (src/desktop/qml/flux_shortcut_catalog.cpp), by command id.
    // =========================================================================

    Shortcut {
        sequences: FluxShortcuts.keys["app.quickOpen"]
        onActivated: quickOpenModal.open()
    }

    Shortcut {
        sequences: FluxShortcuts.keys["app.settings"]
        onActivated: settingsModal.open()
    }

    Shortcut {
        sequences: FluxShortcuts.keys["app.shortcuts"]
        onActivated: shortcutCheatSheet.visible ? shortcutCheatSheet.close() : shortcutCheatSheet.open()
    }

    Shortcut {
        sequences: FluxShortcuts.keys["app.addRepository"]
        onActivated: {
            if (appWindow.currentView !== "home") {
                appWindow.currentView = "home";
            }
            homeHubView.openAddRepoDialog();
        }
    }

    Shortcut {
        sequences: FluxShortcuts.keys["app.cloneRepository"]
        onActivated: {
            if (appWindow.currentView !== "home") {
                appWindow.currentView = "home";
            }
            homeHubView.openCloneModal();
        }
    }

    Shortcut {
        sequences: FluxShortcuts.keys["app.refresh"]
        onActivated: {
            if (appWindow.currentView === "home") {
                if (typeof homeHubVm !== "undefined") homeHubVm.refreshAll();
            } else {
                if (typeof workspaceSessionVm !== "undefined") workspaceSessionVm.refreshActiveTab();
            }
        }
    }

    // Integrated bottom terminal
    Shortcut {
        sequences: FluxShortcuts.keys["terminal.toggle"]
        enabled: appWindow.currentView === "session"
        onActivated: {
            if (typeof terminalSessionVm !== "undefined" && terminalSessionVm) {
                terminalSessionVm.toggleVisible();
            }
        }
    }

    // Repository code statistics (Tokei plugin)
    Shortcut {
        sequences: FluxShortcuts.keys["repo.codeStats"]
        enabled: appWindow.currentView === "session"
            && Boolean(appWindow.pluginsVmRef && appWindow.pluginsVmRef.hasEnabledCodeStatsPlugin)
        onActivated: {
            if (sessionViewLoader.item) {
                sessionViewLoader.item.openCodeStats();
            }
        }
    }

    // Repository secret scanner (Gitleaks plugin)
    Shortcut {
        sequences: FluxShortcuts.keys["repo.secretScan"]
        enabled: appWindow.currentView === "session"
            && Boolean(appWindow.pluginsVmRef && appWindow.pluginsVmRef.hasEnabledSecretScannerPlugin)
        onActivated: {
            if (sessionViewLoader.item) {
                sessionViewLoader.item.openSecretScan();
            }
        }
    }

    // Repository changelog generator (git-cliff plugin)
    Shortcut {
        sequences: FluxShortcuts.keys["repo.changelog"]
        enabled: appWindow.currentView === "session"
            && Boolean(appWindow.pluginsVmRef && appWindow.pluginsVmRef.hasEnabledChangelogPlugin)
        onActivated: {
            if (sessionViewLoader.item) {
                sessionViewLoader.item.openChangelog();
            }
        }
    }

    // Repository / workspace code search (ripgrep plugin)
    Shortcut {
        sequences: FluxShortcuts.keys["repo.codeSearch"]
        enabled: appWindow.currentView === "session"
            && Boolean(appWindow.pluginsVmRef && appWindow.pluginsVmRef.hasEnabledCodeSearchPlugin)
        onActivated: {
            if (sessionViewLoader.item) {
                sessionViewLoader.item.openCodeSearch();
            }
        }
    }

    // Close the active repository tab. The terminal keeps the same key (terminal.closeTab) for its own tabs while
    // it has focus: it accepts the ShortcutOverride, so this shortcut does not fire there.
    Shortcut {
        sequences: FluxShortcuts.keys["tabs.closeActive"]
        enabled: appWindow.currentView === "session"
        onActivated: {
            if (typeof workspaceSessionVm !== "undefined") workspaceSessionVm.closeTab(workspaceSessionVm.activeTabIndex);
        }
    }

    Shortcut {
        sequences: FluxShortcuts.keys["tabs.closeAll"]
        enabled: appWindow.currentView === "session"
        onActivated: {
            if (typeof workspaceSessionVm !== "undefined") workspaceSessionVm.closeAllTabs();
        }
    }

    // Reopens the last closed tab, group or "close all"; also from the Home, after closing every tab.
    // The terminal keeps the same key (terminal.newTab) while it has focus.
    Shortcut {
        sequences: FluxShortcuts.keys["tabs.reopenClosed"]
        enabled: typeof workspaceSessionVm !== "undefined" && workspaceSessionVm.canReopenClosedTabs
        onActivated: {
            if (workspaceSessionVm.reopenClosedTabs()) {
                appWindow.currentView = "session";
            }
        }
    }

    // Tab navigation, in the order shown by the tab bar (wrapping around)
    Shortcut {
        sequences: FluxShortcuts.keys["tabs.next"]
        enabled: appWindow.currentView === "session"
        onActivated: workspaceSessionVm.activateAdjacentTab(1)
    }
    Shortcut {
        sequences: FluxShortcuts.keys["tabs.previous"]
        enabled: appWindow.currentView === "session"
        onActivated: workspaceSessionVm.activateAdjacentTab(-1)
    }
    // Ctrl+1 ... Ctrl+8: tab at that position; Ctrl+9: last tab. With multi-digit tab numbers (Settings) the digits
    // are positions with any number of tabs (Ctrl+1, Ctrl+2 = tab 12; Ctrl+9 = tab 9): the view model decides.
    Instantiator {
        model: 8
        delegate: Shortcut {
            required property int index
            sequences: FluxShortcuts.keys["tabs.goTo" + (index + 1)]
            enabled: appWindow.currentView === "session"
            onActivated: workspaceSessionVm.typeTabNumberDigit(index + 1)
        }
    }
    Shortcut {
        sequences: FluxShortcuts.keys["tabs.goToLast"]
        enabled: appWindow.currentView === "session"
        onActivated: workspaceSessionVm.typeTabNumberDigit(9)
    }
    Shortcut {
        sequences: FluxShortcuts.keys["tabs.digit0"]
        enabled: appWindow.currentView === "session" && workspaceSessionVm.multiDigitTabNumbers
        onActivated: workspaceSessionVm.typeTabNumberDigit(0)
    }

    // No-op when the active tab is ungrouped
    Shortcut {
        sequences: FluxShortcuts.keys["tabs.closeGroup"]
        enabled: appWindow.currentView === "session"
        onActivated: {
            if (typeof workspaceSessionVm !== "undefined") workspaceSessionVm.closeActiveGroupTabs();
        }
    }

    // Global Escape: a convention, not an app command, so it stays out of the catalog.
    // Enabled only when it has something to close: a window-level Shortcut takes the key before any
    // Keys handler, so an always-enabled one swallowed every Escape (diff, search, file history...).
    // ModalOverlayWatcher inspects Overlay.overlay reactively so every modal Dialog/Popup at any
    // nesting depth (Settings, FileHistoryModal, CommitGraphMenus, TerminalTabDialogs, BranchSwitcher...)
    // keeps Escape to itself instead of losing it to globalEscapeShortcut.
    ModalOverlayWatcher {
        id: modalOverlayWatcher
        overlay: appWindow.Overlay.overlay
    }
    readonly property bool hasModalOpen: modalOverlayWatcher.hasOpenModal
        || settingsModal.opened || shortcutCheatSheet.opened

    Shortcut {
        id: globalEscapeShortcut
        objectName: "globalEscapeShortcut"
        sequence: "Escape"
        // The terminal pager / completions count only while the session view is visible, no modal
        // dialog is open on top, and the terminal itself is shown.
        enabled: quickOpenModal.visible
            || (appWindow.currentView === "session" && !appWindow.hasModalOpen
                && typeof terminalSessionVm !== "undefined" && terminalSessionVm && terminalSessionVm.isVisible
                && (terminalSessionVm.pagerActive || terminalSessionVm.hasCompletions))
        onActivated: {
            if (quickOpenModal.visible) {
                quickOpenModal.close();
            } else if (typeof terminalSessionVm !== "undefined" && terminalSessionVm && terminalSessionVm.isVisible
                       && terminalSessionVm.pagerActive) {
                terminalSessionVm.closePager();
            } else if (typeof terminalSessionVm !== "undefined" && terminalSessionVm && terminalSessionVm.hasCompletions) {
                terminalSessionVm.dismissCompletions();
            }
        }
    }
}
