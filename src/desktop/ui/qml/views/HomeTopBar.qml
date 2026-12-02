import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Rectangle {
    id: topBarRoot
    readonly property FluxTheme fluxTheme: FluxTheme {}

    property var hubVm: null

    signal cloneRequested()
    signal quickOpenRequested()
    signal settingsRequested()

    implicitHeight: 58
    color: fluxTheme.surface
    border.color: fluxTheme.borderSubtle
    border.width: 1

    component SectionTogglePill: Rectangle {
        id: pillRoot
        property bool active: false
        property string iconName: ""
        property string label: ""
        property color activeBgColor: topBarRoot.fluxTheme.infoBg
        property color activeBorderColor: topBarRoot.fluxTheme.info
        property color activeTextColor: topBarRoot.fluxTheme.accentCyan
        property string hideTooltip: ""
        property string showTooltip: ""

        signal toggled()

        height: 28
        implicitWidth: pillInnerRow.implicitWidth + 18
        radius: 7
        color: pillRoot.active ? pillRoot.activeBgColor : (pillMouse.containsMouse ? topBarRoot.fluxTheme.cardHover : "transparent")
        border.color: pillRoot.active ? pillRoot.activeBorderColor : "transparent"
        border.width: 1

        Behavior on color { ColorAnimation { duration: topBarRoot.fluxTheme.animFast } }

        RowLayout {
            id: pillInnerRow
            anchors.centerIn: parent
            spacing: 4
            FluxIcon {
                theme: topBarRoot.fluxTheme
                name: pillRoot.iconName
                size: 13
                color: pillRoot.active ? pillRoot.activeTextColor : topBarRoot.fluxTheme.textMuted
            }
            Text {
                text: pillRoot.label
                color: pillRoot.active ? pillRoot.activeTextColor : topBarRoot.fluxTheme.textMuted
                font.pixelSize: 11
                font.bold: pillRoot.active
            }
        }

        MouseArea {
            id: pillMouse
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            hoverEnabled: true
            ToolTip.visible: containsMouse
            ToolTip.text: pillRoot.active ? pillRoot.hideTooltip : pillRoot.showTooltip
            onClicked: pillRoot.toggled()
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 20
        anchors.rightMargin: 20
        spacing: 16

        // Git Flux Logo & Branding
        RowLayout {
            spacing: 10
            Image {
                Layout.preferredWidth: 28
                Layout.preferredHeight: 28
                Layout.alignment: Qt.AlignVCenter
                sourceSize.width: 28
                sourceSize.height: 28
                source: "qrc:/qt/qml/GitFlux/Desktop/assets/logo.png"
                fillMode: Image.PreserveAspectFit
                smooth: true
                mipmap: true
            }

            Text {
                text: "Git Flux"
                color: topBarRoot.fluxTheme.textPrimary
                font.pixelSize: 16
                font.bold: true
            }
        }

        Item { Layout.preferredWidth: 20 }

        // Reactive Quick Search Field Capsule
        Rectangle {
            Layout.fillWidth: true
            Layout.maximumWidth: 430
            height: 36
            radius: 10
            color: topBarRoot.fluxTheme.inputBg
            border.color: searchInput.activeFocus ? topBarRoot.fluxTheme.accentCyan : topBarRoot.fluxTheme.border
            border.width: 1

            Behavior on border.color { ColorAnimation { duration: topBarRoot.fluxTheme.animFast } }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 8
                spacing: 8

                FluxIcon {
                    theme: topBarRoot.fluxTheme
                    name: "search"
                    size: 14
                    color: searchInput.activeFocus ? topBarRoot.fluxTheme.accentCyan : topBarRoot.fluxTheme.textMuted
                }

                TextInput {
                    id: searchInput
                    Layout.fillWidth: true
                    color: topBarRoot.fluxTheme.textPrimary
                    font.pixelSize: 13
                    selectByMouse: true
                    clip: true
                    onTextChanged: if (topBarRoot.hubVm) topBarRoot.hubVm.searchFilter = text

                    Text {
                        text: qsTr("Filter repositories, groups or workspaces...")
                        color: topBarRoot.fluxTheme.textMuted
                        font.pixelSize: 13
                        visible: !searchInput.text && !searchInput.activeFocus
                    }
                }

                FluxIconButton {
                    visible: searchInput.text.length > 0
                    Layout.preferredWidth: 22
                    Layout.preferredHeight: 22
                    iconName: "close"
                    iconSize: 13
                    cornerRadius: 6
                    hoverColor: topBarRoot.fluxTheme.cardHover
                    iconColor: topBarRoot.fluxTheme.textMuted
                    hoverIconColor: topBarRoot.fluxTheme.textPrimary
                    onClicked: searchInput.text = ""
                }
            }
        }

        Item { Layout.fillWidth: true }

        RowLayout {
            spacing: 10

            // Section View Switcher Pills (Segmented Control)
            Rectangle {
                height: 36
                implicitWidth: sectionPillsLayout.implicitWidth + 10
                radius: 10
                color: topBarRoot.fluxTheme.inputBg
                border.color: topBarRoot.fluxTheme.border
                border.width: 1

                RowLayout {
                    id: sectionPillsLayout
                    anchors.centerIn: parent
                    spacing: 4

                    SectionTogglePill {
                        active: Boolean(topBarRoot.hubVm && topBarRoot.hubVm.showRepositories)
                        iconName: "repository"
                        label: "Repository"
                        activeBgColor: topBarRoot.fluxTheme.infoBg
                        activeBorderColor: topBarRoot.fluxTheme.info
                        activeTextColor: topBarRoot.fluxTheme.accentCyan
                        hideTooltip: qsTr("Hide Repositories section")
                        showTooltip: qsTr("Show Repositories section")
                        onToggled: if (topBarRoot.hubVm) topBarRoot.hubVm.toggleShowRepositories()
                    }

                    SectionTogglePill {
                        active: Boolean(topBarRoot.hubVm && topBarRoot.hubVm.showGroups)
                        iconName: "group"
                        label: qsTr("Groups")
                        activeBgColor: Qt.alpha(topBarRoot.fluxTheme.accentPurple, 0.22)
                        activeBorderColor: topBarRoot.fluxTheme.accentPurple
                        activeTextColor: topBarRoot.fluxTheme.textPrimary
                        hideTooltip: qsTr("Hide Groups section")
                        showTooltip: qsTr("Show Groups section")
                        onToggled: if (topBarRoot.hubVm) topBarRoot.hubVm.toggleShowGroups()
                    }

                    SectionTogglePill {
                        active: Boolean(topBarRoot.hubVm && topBarRoot.hubVm.showWorkspaces)
                        iconName: "workspace"
                        label: "Workspace"
                        activeBgColor: topBarRoot.fluxTheme.successBg
                        activeBorderColor: topBarRoot.fluxTheme.accentTeal
                        activeTextColor: topBarRoot.fluxTheme.accentTeal
                        hideTooltip: qsTr("Hide Workspaces section")
                        showTooltip: qsTr("Show Workspaces section")
                        onToggled: if (topBarRoot.hubVm) topBarRoot.hubVm.toggleShowWorkspaces()
                    }
                }
            }

            // Clone Repository Action
            FluxActionButton {
                Layout.preferredHeight: 36
                theme: topBarRoot.fluxTheme
                iconName: "clone"
                iconSize: 15
                iconColor: topBarRoot.fluxTheme.accentCyan
                text: qsTr("Clone")
                fontPixelSize: 12
                contentSpacing: 6
                horizontalPadding: 14
                cornerRadius: 9
                baseColor: topBarRoot.fluxTheme.surfaceElevated
                hoverColor: topBarRoot.fluxTheme.cardHover
                baseBorderColor: topBarRoot.fluxTheme.border
                hoverBorderColor: topBarRoot.fluxTheme.accentCyan
                textColor: topBarRoot.fluxTheme.textPrimary
                animDuration: topBarRoot.fluxTheme.animFast
                onClicked: topBarRoot.cloneRequested()
            }

            // Quick Open Action
            FluxActionButton {
                Layout.preferredHeight: 36
                theme: topBarRoot.fluxTheme
                iconName: "quick-open"
                iconSize: 15
                iconColor: topBarRoot.fluxTheme.selectionText
                text: "Quick Open"
                fontPixelSize: 12
                contentSpacing: 6
                horizontalPadding: 14
                cornerRadius: 9
                baseColor: topBarRoot.fluxTheme.accentBlue
                hoverColor: topBarRoot.fluxTheme.accentBlueHover
                baseBorderColor: topBarRoot.fluxTheme.accentCyan
                hoverBorderColor: topBarRoot.fluxTheme.accentCyan
                textColor: topBarRoot.fluxTheme.selectionText
                animDuration: topBarRoot.fluxTheme.animFast
                onClicked: topBarRoot.quickOpenRequested()
            }

            // Settings
            FluxIconButton {
                Layout.preferredWidth: 36
                Layout.preferredHeight: 36
                theme: topBarRoot.fluxTheme
                iconName: "settings"
                iconSize: 18
                cornerRadius: 9
                baseColor: topBarRoot.fluxTheme.surfaceElevated
                hoverColor: topBarRoot.fluxTheme.cardHover
                borderColor: topBarRoot.fluxTheme.border
                hoverBorderColor: topBarRoot.fluxTheme.accentCyan
                tooltipText: qsTr("Settings")
                onClicked: topBarRoot.settingsRequested()
            }
        }
    }
}
