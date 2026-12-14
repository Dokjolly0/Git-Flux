import QtQuick
import QtQuick.Layouts
import "../themes"

Rectangle {
    id: diagram

    property var cells: []
    property string highlightedPanel: ""

    color: Theme.canvas
    border.color: Theme.borderSubtle
    radius: Theme.radiusMd

    FluxDockOptions { id: dockOptions }

    Item {
        anchors.fill: parent
        anchors.margins: 10

        Repeater {
            model: diagram.cells

            delegate: Rectangle {
                id: cell
                required property var modelData
                readonly property rect frame: modelData.frame
                readonly property var panels: modelData.panels
                readonly property bool highlighted: panels.includes(diagram.highlightedPanel)
                readonly property string title: panels.includes("graph") && panels.includes("diff")
                    ? dockOptions.title("diff") : panels.map(function(panel) {
                        return panel === "diff" ? qsTr("Diff") : dockOptions.title(panel);
                    }).join(" · ")
                x: frame.x * parent.width + 2
                y: frame.y * parent.height + 2
                width: Math.max(0, frame.width * parent.width - 4)
                height: Math.max(0, frame.height * parent.height - 4)
                color: highlighted ? Theme.infoBg : Theme.surfaceElevated
                border.color: highlighted ? Theme.borderFocus : Theme.borderHighlight
                radius: Theme.radiusSm
                clip: true

                Text {
                    anchors.fill: parent
                    anchors.margins: 5
                    verticalAlignment: Text.AlignVCenter
                    horizontalAlignment: Text.AlignHCenter
                    text: cell.title
                    textFormat: Text.PlainText
                    color: cell.highlighted ? Theme.infoText : Theme.textSecondary
                    font.pixelSize: Theme.fontCaption
                    font.bold: cell.highlighted
                    wrapMode: Text.Wrap
                    elide: Text.ElideRight
                    maximumLineCount: 2
                }
            }
        }
    }
}
