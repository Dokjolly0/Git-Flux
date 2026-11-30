import QtQuick

// Waits for the BranchManagerViewModel operation whose id is `pendingOperationId` and reports its
// outcome once. Set `pendingOperationId` to `branchManager.lastOperationId` right after starting it.
//
// The root is deliberately a QtObject with the Connections inside it. With a Connections as the
// root, the watcher declared inside the dialogs (EditCommitMessageModal & co.) never received
// operationFinished, leaving them stuck on "Saving..." (see edit_commit_message_modal_unit_tests).
QtObject {
    id: watcher

    property var branchManager: null
    property int pendingOperationId: 0

    signal succeeded()
    signal failed(string message)

    readonly property Connections connections: Connections {
        target: watcher.branchManager
        enabled: watcher.pendingOperationId !== 0

        function onOperationFinished(operationId, success, message) {
            if (operationId !== watcher.pendingOperationId) return;
            watcher.pendingOperationId = 0;
            if (success) {
                watcher.succeeded();
            } else {
                watcher.failed(message);
            }
        }
    }
}
