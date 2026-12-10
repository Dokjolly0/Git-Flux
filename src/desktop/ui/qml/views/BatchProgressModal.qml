import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Dialog {
    id: root
    // The context property is absent where the dialog is loaded on its own (tests, previews): no ReferenceError
    readonly property var batchVm: (typeof batchOperationsVm !== "undefined") ? batchOperationsVm : null
    // Stays open while the batch runs: closing it hid the progress of an operation still going on
    closePolicy: (root.batchVm && root.batchVm.isRunning) ? Popup.NoAutoClose : Popup.CloseOnEscape
    readonly property FluxTheme theme: Theme
    title: root.batchVm ? root.batchVm.currentOperationName : qsTr("Batch operation")
    modal: true
    width: 620
    height: 490
    padding: 18
    header: null
    anchors.centerIn: Overlay.overlay

    background: FluxModalBackground {}

    contentItem: ColumnLayout {
        spacing: 14

        // =====================================================================
        // HEADER: Operation name and status
        // =====================================================================
        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Rectangle {
                width: 38
                height: 38
                radius: 12
                color: root.batchVm && root.batchVm.isRunning
                    ? root.theme.surfaceGlass
                    : (root.batchVm && root.batchVm.failedCount > 0 ? root.theme.dangerBg : root.theme.successBg)
                border.color: root.batchVm && root.batchVm.isRunning
                    ? root.theme.borderFocus
                    : (root.batchVm && root.batchVm.failedCount > 0 ? root.theme.danger : root.theme.success)

                FluxIcon {
                    anchors.centerIn: parent
                    theme: root.theme
                    name: root.batchVm && root.batchVm.isRunning ? "loading"
                        : (root.batchVm && root.batchVm.failedCount > 0 ? "warning" : "success")
                    size: 20
                    color: root.batchVm && root.batchVm.isRunning ? root.theme.borderFocus
                        : (root.batchVm && root.batchVm.failedCount > 0 ? root.theme.danger : root.theme.success)
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Text {
                    text: root.batchVm ? root.batchVm.currentOperationName : qsTr("Multi-repository operation")
                    color: root.theme.textPrimary
                    font.bold: true
                    font.pixelSize: 15
                }

                Text {
                    text: root.batchVm ? root.batchVm.statusMessage : ""
                    color: root.theme.textSecondary
                    font.pixelSize: 12
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }

            FluxActionButton {
                iconName: "close"
                iconSize: 15
                Layout.preferredWidth: 28
                Layout.preferredHeight: 28
                leftPadding: 0
                rightPadding: 0
                baseColor: "transparent"
                hoverColor: root.theme.cardHover
                baseBorderColor: "transparent"
                textColor: root.theme.textSecondary
                hoverTextColor: root.theme.textPrimary
                fontBold: true
                enabled: !(root.batchVm && root.batchVm.isRunning)
                onClicked: root.close()
            }
        }

        // =====================================================================
        // PROGRESS BAR & PERCENTAGE
        // =====================================================================
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6

            RowLayout {
                Layout.fillWidth: true
                Text {
                    text: root.batchVm && root.batchVm.isRunning
                        ? qsTr("Progress (%1 of %2 repositories)").arg(root.batchVm.completedRepos).arg(root.batchVm.totalRepos)
                        : qsTr("Completed: %1 succeeded, %2 failed").arg((root.batchVm ? root.batchVm.succeededCount : 0)).arg((root.batchVm ? root.batchVm.failedCount : 0))
                    color: root.theme.textSecondary
                    font.pixelSize: 12
                }
                Item {
                    Layout.fillWidth: true
                }
                Text {
                    text: (root.batchVm ? root.batchVm.progressPercentage : 0) + "%"
                    color: root.theme.borderFocus
                    font.bold: true
                    font.pixelSize: 12
                }
            }

            ProgressBar {
                id: batchProgressBar
                Layout.fillWidth: true
                from: 0
                to: 100
                value: root.batchVm ? root.batchVm.progressPercentage : 0

                background: Rectangle {
                    implicitHeight: 8
                    color: root.theme.surfaceGlass
                    radius: 4
                }

                contentItem: Item {
                    implicitHeight: 8
                    Rectangle {
                        width: batchProgressBar.visualPosition * parent.width
                        height: 8
                        radius: 4
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop {
                                position: 0.0; color: root.theme.accentCyan
                            }
                            GradientStop {
                                position: 1.0; color: root.theme.accentBlue
                            }
                        }
                    }
                }
            }
        }

        // =====================================================================
        // REPOSITORY DETAILS LIST
        // =====================================================================
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: root.theme.inputBg
            radius: 10
            border.color: root.theme.border
            border.width: 1
            clip: true

            ListView {
                id: resultsList
                SmoothWheelScroller {}
                anchors.fill: parent
                anchors.margins: 8
                spacing: 6
                boundsBehavior: Flickable.StopAtBounds
                maximumFlickVelocity: 6000
                flickDeceleration: 1000
                ScrollBar.vertical: FluxScrollBar {
                }
                model: root.batchVm ? root.batchVm.lastReportItems : []

                delegate: Rectangle {
                    width: resultsList.width
                    height: 42
                    color: modelData.isFailed ? root.theme.dangerBg : root.theme.card
                    radius: 8
                    border.color: modelData.isFailed ? root.theme.danger : root.theme.border
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        spacing: 10

                        FluxIcon {
                            theme: root.theme
                            name: modelData.isSuccess ? "success" : (modelData.isFailed ? "error" : "loading")
                            size: 15
                            color: modelData.isSuccess ? root.theme.success
                                : (modelData.isFailed ? root.theme.danger : root.theme.textMuted)
                        }

                        Text {
                            text: modelData.repoName
                            color: root.theme.textPrimary
                            font.bold: true
                            font.pixelSize: 12
                            Layout.preferredWidth: 160
                            elide: Text.ElideRight
                        }

                        Text {
                            text: modelData.message
                            color: modelData.isFailed ? root.theme.dangerText : root.theme.textSecondary
                            font.pixelSize: 11
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }

                        Text {
                            text: modelData.durationMs + " ms"
                            color: root.theme.textMuted
                            font.pixelSize: 10
                        }
                    }
                }

                Text {
                    anchors.centerIn: parent
                    visible: resultsList.count === 0
                    text: root.batchVm && root.batchVm.isRunning ? qsTr("Processing...") : qsTr("No recent operations.")
                    color: root.theme.textMuted
                    font.pixelSize: 12
                }
            }
        }

        // =====================================================================
        // BOTTOM ACTIONS
        // =====================================================================
        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Item {
                Layout.fillWidth: true
            }

            FluxActionButton {
                visible: root.batchVm && root.batchVm.isRunning
                text: qsTr("Cancel")
                Layout.preferredHeight: 34
                baseColor: root.theme.dangerBg
                hoverColor: root.theme.danger
                baseBorderColor: root.theme.danger
                textColor: root.theme.dangerText
                hoverTextColor: root.theme.selectionText
                fontPixelSize: 12
                fontBold: true
                onClicked: {
                    if (root.batchVm) {
                        root.batchVm.cancelCurrentOperation()
                    }
                }
            }

            FluxActionButton {
                visible: !root.batchVm || !root.batchVm.isRunning
                text: qsTr("Close")
                Layout.preferredHeight: 34
                leftPadding: 16
                rightPadding: 16
                fontPixelSize: 12
                fontBold: true
                onClicked: root.close()
            }
        }
    }
}
