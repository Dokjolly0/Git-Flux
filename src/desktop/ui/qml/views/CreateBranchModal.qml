import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Dialog {
    id: root
    readonly property FluxTheme theme: Theme
    title: qsTr("Create new branch")
    modal: true
    width: 480
    height: 300
    padding: 18
    topPadding: 14
    bottomPadding: 16
    anchors.centerIn: Overlay.overlay

    property var branchManager: null

    // Operations are asynchronous: remember which one this dialog started and react to its
    // outcome only (another queued operation may complete first).
    property alias pendingOperationId: opWatcher.pendingOperationId

    FluxBranchOpWatcher {
        id: opWatcher
        branchManager: root.branchManager
        onSucceeded: root.close()
        onFailed: (message) => { branchErrorText.text = message; }
    }
    property string startPoint: ""

    function openWithStartPoint(point) {
        root.startPoint = point ? point : "";
        branchNameField.text = "";
        branchErrorText.text = "";
        root.open();
        branchNameField.forceActiveFocus();
    }

    background: FluxModalBackground {}

    header: FluxModalHeader {
        iconName: "branch-create"
        titleText: qsTr("Create new branch")
        onCloseRequested: root.close()
    }

    contentItem: ColumnLayout {
        spacing: 12

        // Start point indicator
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 36
            color: root.theme.inputBg
            radius: 9
            border.color: root.theme.border
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 8

                Text {
                    text: qsTr("Starting point:")
                    color: root.theme.textSecondary
                    font.pixelSize: 11
                }

                Text {
                    text: root.startPoint.length > 0 ? root.startPoint : qsTr("HEAD (Current branch: %1)").arg((root.branchManager ? root.branchManager.currentBranch : "main"))
                    color: root.theme.borderFocus
                    font.bold: true
                    font.pixelSize: 11
                    font.family: root.startPoint.length > 0 ? "monospace" : "sans-serif"
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }
        }

        // Branch name input
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 5

            Text {
                text: qsTr("Branch name:")
                color: root.theme.textPrimary
                font.bold: true
                font.pixelSize: 11
            }

            FluxTextField {
                id: branchNameField
                Layout.fillWidth: true
                placeholderText: qsTr("e.g. feature/my-feature")
                onAccepted: createBtn.clicked()
            }
        }

        // Checkout checkbox
        FluxCheckBox {
            id: checkoutCheckbox
            text: qsTr("Switch to the new branch after creating it (checkout)")
            checked: true
        }

        // Error message if any
        Text {
            id: branchErrorText
            text: ""
            color: root.theme.danger
            font.pixelSize: 11
            visible: text.length > 0
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }

        Item {
            Layout.fillHeight: true
        }

        // Action Buttons
        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Item {
                Layout.fillWidth: true
            }

            FluxActionButton {
                text: qsTr("Cancel")
                Layout.preferredHeight: 34
                onClicked: root.close()
            }

            FluxActionButton {
                id: createBtn
                text: qsTr("Create branch")
                enabled: branchNameField.text.trim().length > 0
                Layout.preferredHeight: 34
                leftPadding: 16
                rightPadding: 16
                baseColor: root.theme.accentBlue
                hoverColor: root.theme.accentBlueHover
                baseBorderColor: root.theme.borderFocus
                textColor: root.theme.selectionText
                fontBold: true
                onClicked: {
                    const name = branchNameField.text.trim();
                    if (!name) return;
                    if (root.branchManager && root.pendingOperationId === 0) {
                        if (root.branchManager.createBranch(name, checkoutCheckbox.checked, root.startPoint)) {
                            root.pendingOperationId = root.branchManager.lastOperationId;
                        } else {
                            branchErrorText.text = root.branchManager.statusMessage;
                        }
                    }
                }
            }
        }
    }
}
