pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import "../themes"

// Compact single-choice selector (segmented control).
Rectangle {
    id: root

    readonly property FluxTheme theme: Theme

    // [{ value: "en", label: "English" }, ...]
    property var options: []
    property string currentValue: ""
    // What the choice is about, for screen readers ("Default mode", "Language")
    property string accessibleName: ""

    signal activated(string value)

    implicitHeight: 34
    implicitWidth: segmentsRow.implicitWidth + 8
    radius: theme.radiusMd
    color: theme.inputBg
    border.color: theme.border
    border.width: 1

    // A group of radio buttons for assistive technology: each segment says whether it is the current choice
    Accessible.role: Accessible.Grouping
    Accessible.name: root.accessibleName

    RowLayout {
        id: segmentsRow
        anchors.centerIn: parent
        spacing: 4

        Repeater {
            model: root.options

            delegate: FluxActionButton {
                id: segment

                required property var modelData
                readonly property bool selected: segment.modelData.value === root.currentValue

                theme: root.theme
                Layout.preferredHeight: 26
                text: segment.modelData.label
                fontPixelSize: 12
                horizontalPadding: 12
                cornerRadius: root.theme.radiusSm
                baseColor: segment.selected ? root.theme.infoBg : "transparent"
                hoverColor: segment.selected ? root.theme.infoBg : root.theme.cardHover
                baseBorderColor: segment.selected ? root.theme.info : "transparent"
                hoverBorderColor: segment.selected ? root.theme.info : root.theme.borderHighlight
                textColor: segment.selected ? root.theme.accentCyan : root.theme.textSecondary
                Accessible.role: Accessible.RadioButton
                Accessible.name: segment.modelData.label
                Accessible.checkable: true
                Accessible.checked: segment.selected
                onClicked: root.activated(segment.modelData.value)
            }
        }
    }
}
