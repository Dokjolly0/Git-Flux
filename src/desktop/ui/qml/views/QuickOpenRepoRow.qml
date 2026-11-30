import QtQuick
import QtQuick.Layouts
import "../themes"

// Selectable repository row of the quick open modal (tab list and unified search results).
// `entry` is an item of QuickOpenViewModel.availableRepositories / searchResults.
Rectangle {
    id: row

    property FluxTheme theme: FluxTheme {}
    property var entry: ({})
    // Keyboard cursor of the search results
    property bool highlighted: false

    readonly property var coveringGroups: quickOpenVm.groupCoverage[entry.id] || []
    readonly property bool isCovered: coveringGroups.length > 0
    readonly property bool isSelected: quickOpenVm.selectedRepositoryIds.indexOf(entry.id) !== -1
    readonly property bool isChecked: isSelected || isCovered
    // Covered by a selected group and not picked individually: shown as included, but not toggleable
    readonly property bool isLocked: isCovered && !isSelected
    // Included by a selected group: the row takes that group's color
    readonly property string coveringColor: quickOpenVm.groupCoverageColors[entry.id] || ""
    readonly property color rowAccent: (isCovered && coveringColor.length > 0) ? coveringColor : theme.borderFocus

    /// Same action as a click; ignored while locked.
    function toggle() {
        if (!isLocked)
            quickOpenVm.toggleRepository(entry.id);
    }

    implicitHeight: 48
    radius: 9
    color: isChecked ? Qt.alpha(rowAccent, isSelected ? 0.16 : 0.12)
        : (((mouseArea.containsMouse && !isLocked) || highlighted) ? theme.cardHover : theme.surface)
    border.color: highlighted ? theme.borderFocus
        : (isChecked ? Qt.alpha(rowAccent, isSelected ? 1.0 : 0.65)
            : (mouseArea.containsMouse ? Qt.alpha(rowAccent, 0.50) : theme.borderSubtle))
    border.width: highlighted ? 1.5 : 1

    Behavior on color {
        ColorAnimation {
            duration: 110
        }
    }

    MouseArea {
        id: mouseArea
        anchors.fill: parent
        hoverEnabled: true
        enabled: !row.isLocked
        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: row.toggle()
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
            color: row.isChecked ? row.rowAccent : row.theme.inputBg
            border.color: row.isChecked ? row.rowAccent : Qt.alpha(row.rowAccent, 0.55)
            border.width: 1.5

            Text {
                anchors.centerIn: parent
                text: "✓"
                color: row.theme.inputBg
                font.pixelSize: 11
                font.bold: true
                visible: row.isChecked
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 1

            Text {
                text: row.entry.displayName || ""
                color: row.theme.textPrimary
                font.pixelSize: 13
                font.bold: row.isSelected
                elide: Text.ElideRight
                Layout.fillWidth: true
            }

            Text {
                text: row.isCovered
                    ? qsTr("Included by %1").arg(row.coveringGroups.join(", "))
                    : (row.entry.localPath || "")
                color: row.isCovered ? row.rowAccent : row.theme.textSecondary
                font.pixelSize: 11
                elide: row.isCovered ? Text.ElideRight : Text.ElideMiddle
                Layout.fillWidth: true
            }
        }

        Text {
            visible: row.entry.isMissing === true
            text: qsTr("Missing")
            color: row.theme.dangerText
            font.pixelSize: 10
            font.bold: true
        }
    }
}
