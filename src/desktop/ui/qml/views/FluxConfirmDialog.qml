import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Dialog {
    id: root

    readonly property FluxTheme theme: Theme

    property string headerText: ""
    property string headerIconName: destructive ? "warning" : "" // the FluxIcons catalog
    property color headerColor: destructive ? theme.dangerText : theme.textPrimary
    property string messageText: ""
    property string detailText: ""
    property string cancelText: qsTr("Cancel")
    property string confirmText: qsTr("Confirm")
    property bool destructive: true
    property bool confirmEnabled: true

    // The dialog closes itself on confirm; any other way of closing it (Cancel, X, Escape,
    // click outside) emits cancelled().
    signal confirmed()
    signal cancelled()

    property bool _confirmedThisTime: false
    onAboutToShow: _confirmedThisTime = false
    onClosed: if (!_confirmedThisTime) cancelled()

    modal: true
    width: 410
    padding: 16
    topPadding: 14
    bottomPadding: 14
    anchors.centerIn: Overlay.overlay

    background: FluxModalBackground {}

    header: FluxModalHeader {
        iconName: root.headerIconName
        iconColor: root.headerColor
        titleText: root.headerText
        titleColor: root.headerColor
        onCloseRequested: root.close()
    }

    contentItem: ColumnLayout {
        spacing: 8

        Text {
            Layout.fillWidth: true
            text: root.messageText
            color: theme.textPrimary
            font.pixelSize: 12
            wrapMode: Text.WordWrap
        }

        Text {
            Layout.fillWidth: true
            visible: text.length > 0
            text: root.detailText
            color: theme.textSecondary
            font.pixelSize: 11
            wrapMode: Text.WordWrap
        }
    }

    footer: FluxModalFooter {
        Item { Layout.fillWidth: true }

        FluxActionButton {
            text: root.cancelText
            Layout.preferredHeight: 32
            onClicked: root.close()
        }

        FluxActionButton {
            objectName: "confirmDialogConfirmButton"
            text: root.confirmText
            enabled: root.confirmEnabled
            Layout.preferredHeight: 32
            leftPadding: 16
            rightPadding: 16
            fontBold: true
            baseColor: root.destructive ? theme.dangerBg : theme.accentBlue
            hoverColor: root.destructive ? theme.danger : theme.accentBlueHover
            disabledColor: theme.surface
            baseBorderColor: root.destructive ? theme.danger : theme.borderFocus
            hoverBorderColor: root.destructive ? theme.dangerText : theme.borderFocus
            textColor: root.destructive ? theme.dangerText : theme.selectionText
            hoverTextColor: theme.selectionText
            onClicked: {
                root._confirmedThisTime = true;
                Qt.callLater(function () {
                    root.close();
                    root.confirmed();
                });
            }
        }
    }
}
