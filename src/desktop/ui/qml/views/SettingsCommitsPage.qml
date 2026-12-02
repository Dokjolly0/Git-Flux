import QtQuick
import QtQuick.Layouts
import "../themes"

// Commits & Diff area: behaviour of the commit history and diff viewer.
ColumnLayout {
    id: page

    readonly property FluxTheme theme: FluxTheme {}

    property var settingsVm: null
    property bool customLimitExpanded: false

    readonly property int currentMaxLines: page.settingsVm ? page.settingsVm.diffMaxLines : 5000
    readonly property var presetValues: [2000, 5000, 15000, 0]
    readonly property bool isPresetValue: presetValues.indexOf(currentMaxLines) >= 0
    readonly property bool showingCustomLimit: customLimitExpanded || !isPresetValue
    readonly property string selectedLimitMode: showingCustomLimit ? "custom" : String(currentMaxLines)

    function applyCustomDiffLimit() {
        if (!page.settingsVm) return;
        const parsed = parseInt(customLimitField.text.trim(), 10);
        if (isNaN(parsed)) {
            customLimitField.text = String(page.currentMaxLines > 0 ? page.currentMaxLines : 10000);
            return;
        }
        const clamped = Math.max(100, Math.min(1000000, parsed));
        page.settingsVm.diffMaxLines = clamped;
        customLimitField.text = String(clamped);
        page.customLimitExpanded = (page.presetValues.indexOf(clamped) < 0);
    }

    spacing: 20

    SettingsSection {
        Layout.fillWidth: true
        title: qsTr("Multi-commit selection")

        SettingsRow {
            Layout.fillWidth: true
            title: qsTr("Selection scope")
            description: qsTr("Which commits can be selected together in the history graph. "
                              + "\"Single branch\" only allows commits on the same line (--first-parent) of one branch; "
                              + "\"Cross-branch\" also lets you select and compare commits of different branches. "
                              + "You can still toggle it from the selection banner.")

            FluxSegmentedControl {
                options: [
                    { value: "single_branch", label: qsTr("Single branch") },
                    { value: "cross_branch", label: qsTr("Cross-branch") }
                ]
                currentValue: page.settingsVm ? page.settingsVm.multiSelectScope : "single_branch"
                onActivated: function (value) {
                    if (page.settingsVm) page.settingsVm.multiSelectScope = value;
                }
            }
        }
    }

    SettingsSection {
        Layout.fillWidth: true
        title: qsTr("Diff viewer")

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 10

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Maximum diff lines")
                    color: page.theme.textPrimary
                    font.pixelSize: page.theme.fontBody
                    font.bold: true
                    elide: Text.ElideRight
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Maximum number of lines rendered in a diff before truncating. "
                               + "Choose \"Full file\" to always inspect every line without truncation.")
                    color: page.theme.textMuted
                    font.pixelSize: page.theme.fontCaption
                    wrapMode: Text.WordWrap
                }
            }

            FluxSegmentedControl {
                objectName: "diffMaxLinesControl"
                options: [
                    { value: "2000", label: "2,000" },
                    { value: "5000", label: "5,000" },
                    { value: "15000", label: "15,000" },
                    { value: "0", label: qsTr("Full file") },
                    { value: "custom", label: qsTr("Custom") }
                ]
                currentValue: page.selectedLimitMode
                onActivated: function (value) {
                    if (value === "custom") {
                        page.customLimitExpanded = true;
                        if (customLimitField.text.trim().length === 0 || page.currentMaxLines === 0) {
                            customLimitField.text = String(page.currentMaxLines > 0 ? page.currentMaxLines : 10000);
                        }
                        customLimitField.forceActiveFocus();
                        customLimitField.selectAll();
                        return;
                    }
                    page.customLimitExpanded = false;
                    if (page.settingsVm) {
                        page.settingsVm.diffMaxLines = parseInt(value, 10);
                    }
                }
            }

            SettingsRow {
                Layout.fillWidth: true
                visible: page.showingCustomLimit
                title: qsTr("Custom line limit")
                description: qsTr("Allowed range: 100 – 1,000,000 lines.")

                FluxTextField {
                    id: customLimitField
                    objectName: "diffMaxLinesCustomField"
                    Layout.preferredWidth: 130
                    placeholderText: "10000"
                    validator: IntValidator { bottom: 100; top: 1000000 }
                    onAccepted: page.applyCustomDiffLimit()
                    onEditingFinished: page.applyCustomDiffLimit()

                    Binding {
                        target: customLimitField
                        property: "text"
                        value: page.currentMaxLines > 0 ? String(page.currentMaxLines) : "10000"
                        when: !customLimitField.activeFocus
                    }
                }

                FluxActionButton {
                    objectName: "diffMaxLinesApplyButton"
                    text: qsTr("Apply")
                    Layout.preferredHeight: 34
                    fontPixelSize: 12
                    onClicked: page.applyCustomDiffLimit()
                }
            }
        }
    }

    Item { Layout.fillHeight: true }
}
