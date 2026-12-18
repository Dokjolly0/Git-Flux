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
    // A choice set apart in green, e.g. the model suggested for this computer; "" for none. It is not selected.
    property string suggestedValue: ""
    // Why it is set apart: the segment's tooltip and its description for screen readers
    property string suggestedText: ""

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
                readonly property bool suggested: root.suggestedValue.length > 0 && segment.modelData.value === root.suggestedValue

                theme: root.theme
                Layout.preferredHeight: 26
                text: segment.modelData.label
                fontPixelSize: 12
                horizontalPadding: 12
                cornerRadius: root.theme.radiusSm
                baseColor: segment.selected ? (segment.suggested ? root.theme.successBg : root.theme.infoBg) : "transparent"
                hoverColor: segment.selected ? (segment.suggested ? root.theme.successBg : root.theme.infoBg) : root.theme.cardHover
                baseBorderColor: segment.suggested ? root.theme.success : segment.selected ? root.theme.info : "transparent"
                hoverBorderColor: segment.suggested ? root.theme.success : segment.selected ? root.theme.info : root.theme.borderHighlight
                textColor: segment.suggested ? root.theme.successText : segment.selected ? root.theme.accentCyan : root.theme.textSecondary
                tooltipText: segment.suggested ? root.suggestedText : ""
                Accessible.role: Accessible.RadioButton
                Accessible.name: segment.modelData.label
                Accessible.description: segment.suggested ? root.suggestedText : ""
                Accessible.checkable: true
                Accessible.checked: segment.selected
                onClicked: root.activated(segment.modelData.value)
            }
        }
    }
}
