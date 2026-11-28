import QtQuick
import QtQuick.Controls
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
            text: pagerFooter.terminalVm ? pagerFooter.terminalVm.pagerCommand : ""
            color: pagerFooter.theme.textPrimary
            font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
            font.pixelSize: 11
            font.bold: true
            Layout.maximumWidth: 320
            elide: Text.ElideRight
        }

        Text {
            text: "Riga " + pagerFooter.topVisibleLine + " / " + (pagerFooter.terminalVm ? pagerFooter.terminalVm.pagerLineCount : 0)
            color: pagerFooter.theme.borderFocus
            font.family: (typeof gfMonoFont !== "undefined") ? gfMonoFont : "monospace"
            font.pixelSize: 11
            font.bold: true
        }

        Text {
            text: "Seleziona + Ctrl+C copia  •  ↑↓/Spazio scorri  •  g/G inizio/fine  •  q chiudi"
            color: pagerFooter.theme.textMuted
            font.pixelSize: 10
            Layout.fillWidth: true
            elide: Text.ElideRight
        }

        FluxActionButton {
            text: "↑ Inizio"
            Layout.preferredHeight: 24
            leftPadding: 8
            rightPadding: 8
            cornerRadius: pagerFooter.theme.radiusXs
            fontPixelSize: 10
            fontBold: true
            onClicked: pagerFooter.scrollToTopRequested()
        }

        FluxActionButton {
            text: "↓ Fine"
            Layout.preferredHeight: 24
            leftPadding: 8
            rightPadding: 8
            cornerRadius: pagerFooter.theme.radiusXs
            fontPixelSize: 10
            fontBold: true
            onClicked: pagerFooter.scrollToBottomRequested()
        }

        Button {
            id: pagerCopyBtn
            objectName: "pagerCopyBtn"
            readonly property bool isCopied: pagerFooter.copiedFeedbackTarget === "pager"
            Layout.preferredHeight: 24
            leftPadding: 8
            rightPadding: 8
            hoverEnabled: true
            background: Rectangle {
                radius: pagerFooter.theme.radiusXs
                color: pagerCopyBtn.isCopied
                    ? pagerFooter.theme.successBg
                    : (pagerCopyBtn.hovered ? pagerFooter.theme.cardHover : pagerFooter.theme.surfaceElevated)
                border.color: pagerCopyBtn.isCopied ? pagerFooter.theme.success : pagerFooter.theme.borderHighlight
                border.width: 1
            }
            contentItem: Text {
                text: pagerCopyBtn.isCopied ? "✓ Copiato" : "⧉ Copia"
                color: pagerCopyBtn.isCopied ? pagerFooter.theme.successText : pagerFooter.theme.textSecondary
                font.pixelSize: 10
                font.bold: true
                verticalAlignment: Text.AlignVCenter
            }
            onClicked: pagerFooter.copyPagerOutputRequested()
        }

        FluxActionButton {
            text: "✕ Chiudi (q)"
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
