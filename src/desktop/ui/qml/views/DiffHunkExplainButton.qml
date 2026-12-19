import QtQuick
import "../themes"

// "Explain this block with AI" in a hunk header (task 7b.2). Shown only while the diff panel offers it (AI on and
// allowed for the repository, a diff GitFlux can read again) and for a header it can read: the panel emits the
// block's "@@" ranges, never its text.
FluxIconButton {
    id: explainButton

    property var panel: null
    property string headerText: ""
    readonly property var range: explainButton.panel ? explainButton.panel.parseHunkHeader(explainButton.headerText) : null

    visible: Boolean(explainButton.panel && explainButton.panel.aiExplainAvailable && explainButton.range)
    implicitWidth: 22
    implicitHeight: 20
    iconName: "lightbulb"
    iconSize: 12
    iconColor: theme.borderFocus
    tooltipText: qsTr("Explain this block with AI")
    Accessible.name: qsTr("Explain this block with AI")
    onClicked: if (explainButton.range) explainButton.panel.explainHunkRequested(explainButton.range)
}
