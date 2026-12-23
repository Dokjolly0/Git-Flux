import QtQuick
import "../themes"

// Per-hunk Stage / Unstage / Discard pills shown in hunk headers of working-tree diffs.
Row {
    id: stageRoot
    readonly property FluxTheme theme: Theme

    property var panel: null
    property string target: ""
    property int headerRow: -1

    readonly property bool isStaged: Boolean(panel && panel.isStagedScope)
    spacing: 5
    visible: Boolean(panel && panel.canPartialStage && headerRow >= 0)

    // Stage hunk (unstaged / untracked)
    Rectangle {
        objectName: "stageHunkButton"
        visible: !stageRoot.isStaged
        height: 20
        width: stageHunkText.implicitWidth + 14
        radius: stageRoot.theme.radiusXs
        color: stageHunkMouse.containsMouse ? stageRoot.theme.success : stageRoot.theme.successBg
        border.color: stageRoot.theme.success
        border.width: 1

        Behavior on color {
            ColorAnimation { duration: 110 }
        }

        Text {
            id: stageHunkText
            anchors.centerIn: parent
            text: qsTr("Stage hunk")
            color: stageRoot.theme.readableOn(
                stageHunkMouse.containsMouse ? stageRoot.theme.selectionText : stageRoot.theme.successText,
                parent.color)
            font.pixelSize: 9
            font.bold: true
        }
        MouseArea {
            id: stageHunkMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: if (stageRoot.panel) stageRoot.panel.stageHunkAt(stageRoot.target, stageRoot.headerRow)
        }
    }

    // Discard hunk (unstaged / untracked, opens confirmation dialog)
    Rectangle {
        objectName: "discardHunkButton"
        visible: !stageRoot.isStaged
        height: 20
        width: discardHunkText.implicitWidth + 14
        radius: stageRoot.theme.radiusXs
        color: discardHunkMouse.containsMouse ? stageRoot.theme.danger : stageRoot.theme.dangerBg
        border.color: stageRoot.theme.danger
        border.width: 1

        Behavior on color {
            ColorAnimation { duration: 110 }
        }

        Text {
            id: discardHunkText
            anchors.centerIn: parent
            text: qsTr("Discard hunk")
            color: stageRoot.theme.readableOn(
                discardHunkMouse.containsMouse ? stageRoot.theme.selectionText : stageRoot.theme.dangerText,
                parent.color)
            font.pixelSize: 9
            font.bold: true
        }
        MouseArea {
            id: discardHunkMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: if (stageRoot.panel) stageRoot.panel.requestDiscardHunkAt(stageRoot.target, stageRoot.headerRow)
        }
    }

    // Unstage hunk (staged)
    Rectangle {
        objectName: "unstageHunkButton"
        visible: stageRoot.isStaged
        height: 20
        width: unstageHunkText.implicitWidth + 14
        radius: stageRoot.theme.radiusXs
        color: unstageHunkMouse.containsMouse ? stageRoot.theme.warning : stageRoot.theme.warningBg
        border.color: stageRoot.theme.warning
        border.width: 1

        Behavior on color {
            ColorAnimation { duration: 110 }
        }

        Text {
            id: unstageHunkText
            anchors.centerIn: parent
            text: qsTr("Unstage hunk")
            color: stageRoot.theme.readableOn(
                unstageHunkMouse.containsMouse ? stageRoot.theme.selectionText : stageRoot.theme.warningText,
                parent.color)
            font.pixelSize: 9
            font.bold: true
        }
        MouseArea {
            id: unstageHunkMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: if (stageRoot.panel) stageRoot.panel.unstageHunkAt(stageRoot.target, stageRoot.headerRow)
        }
    }
}
