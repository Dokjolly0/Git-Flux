import QtQuick
import QtQuick.Layouts

HubCardShell {
    id: repoCardRect

    required property string id
    required property string displayName
    required property string localPath
    required property bool isMissing
    required property string branch

    property var hubVm: null
    property bool isDraggingRepo: false

    readonly property FluxClipboard clipboard: FluxClipboard {}

    signal reconnectRequested(string repoId)
    signal renameRequested(string repoId, string displayName)
    signal addToGroupRequested(string repoId, string displayName)
    signal dragStarted(string repoId, string repoName)
    // `dragMoved(real rootX, real rootY)`, `dragEnded()`, `dragCanceled()` inherited from HubCardShell

    accentColor: fluxTheme.accentCyan
    showAccentBar: false
    baseCardColor: repoCardRect.isMissing ? fluxTheme.dangerBg : fluxTheme.card
    baseBorderColor: repoCardRect.isMissing ? fluxTheme.danger : fluxTheme.borderSubtle
    hoverBorderColor: repoCardRect.isMissing ? fluxTheme.danger : fluxTheme.accentCyan

    showDragGrip: !repoCardRect.isMissing
    dragGripTooltip: qsTr("Drag onto a group or workspace to associate it")
    suppressGripTooltip: repoCardRect.isDraggingRepo
    leadingIconName: repoCardRect.isMissing ? "repository-missing" : "repository"
    leadingIconColor: repoCardRect.isMissing ? fluxTheme.danger : fluxTheme.accentCyan
    leadingIconSize: 16
    titleText: repoCardRect.displayName

    badgeText: repoCardRect.isMissing ? qsTr("Missing") : (repoCardRect.branch || "")
    badgeIcon: repoCardRect.isMissing ? "" : ""
    badgeIconColor: fluxTheme.accentCyan
    badgeBgColor: repoCardRect.isMissing ? fluxTheme.dangerBg : fluxTheme.infoBg
    badgeBorderColor: repoCardRect.isMissing ? fluxTheme.danger : fluxTheme.info
    badgeTextColor: repoCardRect.isMissing ? fluxTheme.danger : fluxTheme.accentCyan
    badgeRadius: repoCardRect.isMissing ? 4 : 9

    primaryActionVisible: true
    primaryActionIconName: repoCardRect.isMissing ? "" : "forward"
    primaryActionIconColor: fluxTheme.selectionText
    primaryActionText: repoCardRect.isMissing ? qsTr("Reconnect") : qsTr("Open")
    primaryActionTextColor: repoCardRect.isMissing ? fluxTheme.accentCyan : fluxTheme.selectionText
    primaryActionBgColor: repoCardRect.isMissing ? fluxTheme.surfaceElevated : fluxTheme.accentBlue
    primaryActionHoverColor: repoCardRect.isMissing ? fluxTheme.cardHover : fluxTheme.accentBlueHover
    primaryActionBorderColor: fluxTheme.accentCyan
    primaryActionHoverBorderColor: fluxTheme.accentCyan
    primaryActionTooltip: repoCardRect.isMissing ? "" : qsTr("Open the project in a session tab")
    onPrimaryActionClicked: {
        if (repoCardRect.isMissing) {
            repoCardRect.reconnectRequested(repoCardRect.id);
        } else if (repoCardRect.hubVm) {
            repoCardRect.hubVm.openRepository(repoCardRect.id);
        }
    }

    interactiveCursor: !repoCardRect.isMissing
    dragEnabled: !repoCardRect.isMissing
    isDragging: repoCardRect.isDraggingRepo
    onDoubleClicked: if (repoCardRect.hubVm) repoCardRect.hubVm.openRepository(repoCardRect.id)
    onDragThresholdReached: repoCardRect.dragStarted(repoCardRect.id, repoCardRect.displayName)

    function openActions() {
        actionMenuLoader.active = true;
        if (actionMenuLoader.item) actionMenuLoader.item.openForTarget();
    }

    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: repoCardRect.openActions()
    }

    Loader {
        id: actionMenuLoader
        active: false
        sourceComponent: Item {
            function openForTarget() { repoActions.openForTarget(); }
            FluxContextMenu {
                id: repoActions
                contextId: "repository"
                objectName: "repositoryActionMenu"
                currentTarget: repoCardRect.visible && repoCardRect.hubVm ? repoCardRect.id : ""
                definitions: ({
                    "repository.open": {
                        available: function() { return !repoCardRect.isMissing; },
                        run: function() { repoCardRect.hubVm.openRepository(repoCardRect.id); }
                    },
                    "repository.reconnect": {
                        available: function() { return repoCardRect.isMissing; },
                        run: function() { repoCardRect.reconnectRequested(repoCardRect.id); }
                    },
                    "repository.fileManager": {
                        available: function() { return !repoCardRect.isMissing; },
                        run: function() { repoCardRect.hubVm.openInFileManager(repoCardRect.localPath); }
                    },
                    "repository.terminal": {
                        available: function() { return !repoCardRect.isMissing; },
                        run: function() { repoCardRect.hubVm.openInTerminal(repoCardRect.localPath); }
                    },
                    "repository.copyPath": {
                        run: function() { repoCardRect.clipboard.copy(repoCardRect.localPath); }
                    },
                    "repository.rename": {
                        run: function() { repoCardRect.renameRequested(repoCardRect.id, repoCardRect.displayName); }
                    },
                    "repository.addToGroup": {
                        available: function() { return !repoCardRect.isMissing; },
                        run: function() { repoCardRect.addToGroupRequested(repoCardRect.id, repoCardRect.displayName); }
                    },
                    "repository.remove": {
                        run: function() { repoCardRect.hubVm.removeRepository(repoCardRect.id); }
                    }
                })
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 4

        Text {
            text: repoCardRect.localPath
            color: repoCardRect.fluxTheme.textMuted
            font.pixelSize: 11
            elide: Text.ElideMiddle
            Layout.fillWidth: true
        }

        HubCardIconButton {
            visible: !repoCardRect.isMissing
            iconName: "folder-open"
            tooltipText: qsTr("Open in file manager")
            onClicked: if (repoCardRect.hubVm) repoCardRect.hubVm.openInFileManager(repoCardRect.localPath)
        }

        HubCardIconButton {
            visible: !repoCardRect.isMissing
            iconName: "terminal"
            tooltipText: qsTr("Open in terminal")
            onClicked: if (repoCardRect.hubVm) repoCardRect.hubVm.openInTerminal(repoCardRect.localPath)
        }

        HubCardIconButton {
            iconName: "copy"
            tooltipText: qsTr("Copy path to clipboard")
            onClicked: repoCardRect.clipboard.copy(repoCardRect.localPath)
        }

        HubCardIconButton {
            iconName: "edit"
            tooltipText: qsTr("Rename display name")
            onClicked: repoCardRect.renameRequested(repoCardRect.id, repoCardRect.displayName)
        }

        HubCardIconButton {
            visible: !repoCardRect.isMissing
            iconName: "group"
            tooltipText: qsTr("Add to a group")
            onClicked: repoCardRect.addToGroupRequested(repoCardRect.id, repoCardRect.displayName)
        }

        HubCardIconButton {
            id: actionsButton
            iconName: "list"
            tooltipText: qsTr("Repository actions")
            Accessible.name: tooltipText
            onClicked: repoCardRect.openActions()
        }

        HubCardIconButton {
            iconName: "close"
            iconColor: repoCardRect.fluxTheme.textMuted
            hoverIconColor: repoCardRect.fluxTheme.danger
            hoverColor: repoCardRect.fluxTheme.dangerBg
            tooltipText: qsTr("Remove from catalog")
            onClicked: if (repoCardRect.hubVm) repoCardRect.hubVm.removeRepository(repoCardRect.id)
        }
    }
}
