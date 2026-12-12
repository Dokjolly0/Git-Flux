import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

Rectangle {
    id: pagerFooter

    required property FluxTheme theme
    property var terminalVm: null
    property int topVisibleLine: 1
    property string copiedFeedbackTarget: ""

    signal scrollToTopRequested()
    signal scrollToBottomRequested()
    signal copyPagerOutputRequested()

    color: pagerFooter.theme.headerBg

    Rectangle {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 1
        color: pagerFooter.theme.borderHighlight
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 10
        spacing: 8

        Rectangle {
            Layout.preferredHeight: 20
            implicitWidth: pagerBadgeText.implicitWidth + 12
            radius: 5
            color: pagerFooter.theme.infoBg
            border.color: pagerFooter.theme.accentCyan
            border.width: 1
            Text {
                id: pagerBadgeText
                anchors.centerIn: parent
                text: "PAGER"
                color: pagerFooter.theme.accentCyan
                font.pixelSize: 9
                font.bold: true
            }
        }

        Text {
            // A multi-line command shows its first line
            text: {
                const command = pagerFooter.terminalVm ? pagerFooter.terminalVm.pagerCommand : "";
                const lineEnd = command.indexOf("\n");
                return lineEnd < 0 ? command : command.slice(0, lineEnd) + " …";
            }
            color: pagerFooter.theme.textPrimary
            font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
            font.pixelSize: 11
            font.bold: true
            Layout.maximumWidth: 320
            elide: Text.ElideRight
        }

        Text {
            text: qsTr("Line %1 / %2").arg(pagerFooter.topVisibleLine).arg((pagerFooter.terminalVm ? pagerFooter.terminalVm.pagerLineCount : 0))
            color: pagerFooter.theme.borderFocus
            font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
            font.pixelSize: 11
            font.bold: true
        }

        Text {
            text: qsTr("Select + Ctrl+C copy  •  ↑↓/Space scroll  •  g/G start/end  •  q close")
            color: pagerFooter.theme.textMuted
            font.pixelSize: 10
            Layout.fillWidth: true
            elide: Text.ElideRight
        }

        FluxActionButton {
            iconName: "to-top"
            text: qsTr("Start")
            Layout.preferredHeight: 24
            leftPadding: 8
            rightPadding: 8
            cornerRadius: pagerFooter.theme.radiusXs
            fontPixelSize: 10
            fontBold: true
            onClicked: pagerFooter.scrollToTopRequested()
        }

        FluxActionButton {
            iconName: "to-bottom"
            text: qsTr("End")
            Layout.preferredHeight: 24
            leftPadding: 8
            rightPadding: 8
            cornerRadius: pagerFooter.theme.radiusXs
            fontPixelSize: 10
            fontBold: true
            onClicked: pagerFooter.scrollToBottomRequested()
        }

        FluxActionButton {
            id: pagerCopyBtn
            objectName: "pagerCopyBtn"
            readonly property bool isCopied: pagerFooter.copiedFeedbackTarget === "pager"
            Layout.preferredHeight: 24
            horizontalPadding: 8
            cornerRadius: pagerFooter.theme.radiusXs
            baseColor: isCopied ? pagerFooter.theme.successBg : pagerFooter.theme.surfaceElevated
            hoverColor: isCopied ? pagerFooter.theme.successBg : pagerFooter.theme.cardHover
            baseBorderColor: isCopied ? pagerFooter.theme.success : pagerFooter.theme.borderHighlight
            textColor: isCopied ? pagerFooter.theme.successText : pagerFooter.theme.textSecondary
            fontPixelSize: 10
            fontBold: true
            iconName: isCopied ? "check" : "copy"
            iconColor: textColor
            text: isCopied ? qsTr("Copied") : qsTr("Copy")
            onClicked: pagerFooter.copyPagerOutputRequested()
        }

        FluxActionButton {
            iconName: "close"
            text: qsTr("Close (q)")
            Layout.preferredHeight: 24
            leftPadding: 10
            rightPadding: 10
            cornerRadius: pagerFooter.theme.radiusXs
            baseColor: pagerFooter.theme.infoBg
            hoverColor: pagerFooter.theme.surfaceGlass
            baseBorderColor: pagerFooter.theme.borderFocus
            textColor: pagerFooter.theme.textPrimary
            fontPixelSize: 10
            fontBold: true
            onClicked: {
                if (pagerFooter.terminalVm) {
                    pagerFooter.terminalVm.closePager();
                }
            }
        }
    }
}
