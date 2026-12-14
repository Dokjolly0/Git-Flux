import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../themes"

// Read-only activity for the running window. Async outcomes can arrive after a repository tab switch.
Rectangle {
    id: activity
    objectName: "dockOperations"
    required property Item dockHost
    required property var sessionVm
    readonly property var manager: sessionVm ? sessionVm.branchManager : null
    readonly property var batch: typeof batchOperationsVm !== "undefined" ? batchOperationsVm : null
    readonly property string running: {
        if (manager && manager.remoteOperation) {
            if (manager.remoteOperation === "fetch") return qsTr("Fetching");
            if (manager.remoteOperation === "pull") return qsTr("Pulling");
            if (manager.remoteOperation === "push") return qsTr("Pushing");
        }
        if (sessionVm && sessionVm.commitBox && sessionVm.commitBox.isBusy) return qsTr("Creating commit");
        if (sessionVm && sessionVm.isRebaseInProgress)
            return qsTr("Rebase in progress · %1").arg(sessionVm.activeRepoName);
        if (sessionVm && sessionVm.workingTree && sessionVm.workingTree.isBusy) return qsTr("Updating working tree");
        return "";
    }
    signal closeRequested()

    color: Theme.surface
    radius: 12
    border.color: Theme.borderSubtle
    clip: true

    ListModel { id: events }

    function record(success, message) {
        if (!message) return;
        events.insert(0, { ok: success, description: message, timeLabel: Qt.formatTime(new Date(), "HH:mm:ss") });
        if (events.count > 50) events.remove(50);
        list.positionViewAtBeginning();
    }

    Connections {
        target: activity.manager
        function onOperationCompleted(success, message) { activity.record(success, message); }
    }
    Connections {
        target: activity.sessionVm ? activity.sessionVm.commitBox : null
        function onCommitFailed(message) { activity.record(false, message); }
        function onCommitSucceeded(sha, summary) {
            activity.record(true, sha.slice(0, 8) + "  " + summary);
        }
    }
    Connections {
        target: activity.sessionVm ? activity.sessionVm.workingTree : null
        function onOperationFailed(message) { activity.record(false, message); }
    }
    Connections {
        target: activity.sessionVm ? activity.sessionVm.stashManager : null
        function onOperationSucceeded(name) { activity.record(true, name); }
        function onOperationFailed(name, message) { activity.record(false, message); }
    }
    Connections {
        target: activity.sessionVm
        function onRebaseFailed(message) { activity.record(false, message); }
        function onRebaseSucceeded(message) { activity.record(true, message); }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 10
        RowLayout {
            Layout.fillWidth: true
            FluxDockGrip {
                dockHost: activity.dockHost
                panelId: "operations"
                Layout.preferredWidth: 22
                Layout.preferredHeight: 26
            }
            Text {
                Layout.fillWidth: true
                text: qsTr("Operations")
                font.pixelSize: 15
                font.bold: true
                color: Theme.textPrimary
            }
            FluxIconButton {
                objectName: "dockCloseOperations"
                visible: activity.dockHost.canMove
                Layout.preferredWidth: 26
                Layout.preferredHeight: 26
                iconName: "close"
                tooltipText: qsTr("Hide operations")
                Accessible.name: tooltipText
                onClicked: activity.closeRequested()
            }
        }
        Text {
            Layout.fillWidth: true
            text: activity.running || qsTr("No operation in progress")
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
            font.pixelSize: 12
            color: activity.running ? Theme.infoText : Theme.textSecondary
        }
        Text {
            Layout.fillWidth: true
            visible: Boolean(activity.batch && activity.batch.totalRepos > 0)
            text: !visible ? "" : activity.batch.isRunning
                ? qsTr("Batch · %1% · %2").arg(activity.batch.progressPercentage).arg(activity.batch.currentRepoName)
                : qsTr("Last batch · %1 succeeded · %2 failed").arg(activity.batch.succeededCount).arg(activity.batch.failedCount)
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            font.pixelSize: 12
            color: activity.batch && activity.batch.failedCount ? Theme.dangerText : Theme.infoText
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: Theme.borderSubtle }
        ListView {
            id: list
            objectName: "dockOperationsList"
            Layout.fillHeight: true
            Layout.fillWidth: true
            clip: true
            spacing: 10
            model: events
            ScrollBar.vertical: FluxScrollBar {}
            Text {
                visible: !list.count
                anchors.centerIn: parent
                text: qsTr("No recent operations")
                font.pixelSize: 12
                color: Theme.textMuted
            }
            delegate: RowLayout {
                required property bool ok
                required property string description
                required property string timeLabel
                width: list.width - 10
                spacing: 8
                Text {
                    Layout.alignment: Qt.AlignTop
                    text: timeLabel
                    font.pixelSize: 11
                    color: Theme.textMuted
                }
                Text {
                    Layout.fillWidth: true
                    text: description
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    font.pixelSize: 12
                    color: ok ? Theme.successText : Theme.dangerText
                }
            }
        }
    }
}
