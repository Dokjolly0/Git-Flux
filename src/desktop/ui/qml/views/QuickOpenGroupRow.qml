import QtQuick
import QtQuick.Layouts
import "../themes"

// Selectable group row of the quick open modal (tab list and unified search results).
// `entry` is an item of QuickOpenViewModel.availableGroups / searchResults.
Rectangle {
    id: row

    property FluxTheme theme: FluxTheme {}
    property var entry: ({})
    // Keyboard cursor of the search results
    property bool highlighted: false

    readonly property color grpAccent: (entry.groupColor && entry.groupColor.length > 0) ? entry.groupColor : theme.borderFocus
    readonly property bool isSelected: quickOpenVm.selectedGroupIds.indexOf(entry.id) !== -1
    // Matched only through the names of its repositories: say which ones
    readonly property bool showsMatchHint: entry.matchedByName === false
        && Boolean(entry.matchedRepositories && entry.matchedRepositories.length > 0)

    implicitHeight: showsMatchHint ? 50 : 44
    radius: 9
    color: isSelected ? Qt.alpha(grpAccent, 0.16) : ((mouseArea.containsMouse || highlighted) ? theme.cardHover : theme.surface)
    border.color: highlighted ? theme.borderFocus
        : (isSelected ? grpAccent : (mouseArea.containsMouse ? Qt.alpha(grpAccent, 0.50) : theme.borderSubtle))
    border.width: highlighted ? 1.5 : 1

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
        onClicked: quickOpenVm.toggleGroup(row.entry.id)
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        spacing: 10

        Rectangle {
            width: 18
            height: 18
            radius: row.theme.radiusXs
            color: row.isSelected ? row.grpAccent : row.theme.inputBg
            border.color: row.isSelected ? row.grpAccent : Qt.alpha(row.grpAccent, 0.55)
            border.width: 1.5

            Behavior on color {
                ColorAnimation {
                    duration: 110
                }
            }

            Text {
                anchors.centerIn: parent
                text: "✓"
                color: row.theme.inputBg
                font.pixelSize: 11
                font.bold: true
                visible: row.isSelected
            }
        }

        Rectangle {
            width: 8
            height: 8
            radius: 4
            color: row.grpAccent
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 1

            Text {
                text: row.entry.name || ""
                color: row.theme.textPrimary
                font.pixelSize: 13
                font.bold: row.isSelected
                Layout.fillWidth: true
                elide: Text.ElideRight
            }

            Text {
                visible: row.showsMatchHint
                text: row.showsMatchHint ? qsTr("Contains %1").arg(row.entry.matchedRepositories.join(", ")) : ""
                color: row.theme.borderFocus
                font.pixelSize: 11
                Layout.fillWidth: true
                elide: Text.ElideRight
            }
        }

        Rectangle {
            height: 20
            width: countText.implicitWidth + 14
            radius: 10
            color: Qt.alpha(row.grpAccent, 0.14)
            border.color: Qt.alpha(row.grpAccent, 0.45)
            border.width: 1

            Text {
                id: countText
                anchors.centerIn: parent
                text: qsTr("%1 repos").arg(row.entry.repositoryCount || 0)
                color: row.theme.textPrimary
                font.pixelSize: 10
                font.bold: true
            }
        }
    }
}
