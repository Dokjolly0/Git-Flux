import QtQuick

// Waits for the BranchManagerViewModel operation whose id is `pendingOperationId` and reports its
// outcome once. Set `pendingOperationId` to `branchManager.lastOperationId` right after starting it.
//
// The root is deliberately an invisible Item with the Connections as a child. With a Connections as
// the root, the watcher declared inside the dialogs (EditCommitMessageModal & co.) never received
// operationFinished, leaving them stuck on "Saving..." (see edit_commit_message_modal_unit_tests).
// Holding the Connections in a typed property of a QtObject root instead made the QML component
// tests hang (flux_ui_kit_qml_unit_tests).
Item {
    id: watcher

    property var branchManager: null
    property int pendingOperationId: 0

    signal succeeded()
    signal failed(string message)

    visible: false
    width: 0
    height: 0

    Connections {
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
