import QtQuick
import "../themes"
import GitFlux.Native

// Records one key combination. It takes the keyboard focus when created, shows the modifiers held so far and
// ends by itself at the first key that is not a modifier (recorded). Esc cancels, Backspace / Delete without
// modifiers ask to remove the key, and losing the focus (a click elsewhere) cancels.
// Every key press is claimed (ShortcutOverride), so no window shortcut fires while recording.
Rectangle {
    id: root

    property FluxTheme theme: FluxTheme {}

    property string heldModifiers: ""
    property bool canClear: false

    signal recorded(string key)
    signal cancelled()
    signal clearRequested()

    property bool _finished: false

    // The modifier a modifier key stands for: its own press / release is not always in event.modifiers yet
    function modifierOf(key) {
        switch (key) {
        case Qt.Key_Control: return Qt.ControlModifier;
        case Qt.Key_Shift: return Qt.ShiftModifier;
        case Qt.Key_Alt: return Qt.AltModifier;
        case Qt.Key_Meta: return Qt.MetaModifier;
        default: return 0;
        }
    }

    function finish() {
        root._finished = true;
    }

    implicitWidth: Math.max(170, hint.implicitWidth + 20)
    implicitHeight: 22
    radius: theme.radiusXs
    color: theme.infoBg
    border.color: theme.borderFocus
    border.width: 1
    focus: true

    Component.onCompleted: root.forceActiveFocus()

    onActiveFocusChanged: {
        if (!root.activeFocus && !root._finished) {
            root.finish();
            root.cancelled();
        }
    }

    Keys.onShortcutOverride: function (event) {
        event.accepted = true;
    }

    Keys.onPressed: function (event) {
        event.accepted = true;
        if (root._finished) return;
        const commandModifiers = Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier | Qt.ShiftModifier;
        const plain = (event.modifiers & commandModifiers) === 0;
        if (plain && event.key === Qt.Key_Escape) {
            root.finish();
            root.cancelled();
            return;
        }
        if (plain && root.canClear && (event.key === Qt.Key_Backspace || event.key === Qt.Key_Delete)) {
            root.finish();
            root.clearRequested();
            return;
        }
        const key = FluxShortcuts.keyFromEvent(event.key, event.modifiers);
        if (key.length === 0) {
            root.heldModifiers = FluxShortcuts.modifiersLabel(event.modifiers | root.modifierOf(event.key));
            return;
        }
        root.heldModifiers = "";
        root.recorded(key);
    }

    Keys.onReleased: function (event) {
        event.accepted = true;
        root.heldModifiers = FluxShortcuts.modifiersLabel(event.modifiers & ~root.modifierOf(event.key));
    }

    Text {
        id: hint
        anchors.centerIn: parent
        text: root.heldModifiers.length > 0 ? root.heldModifiers + "…" : qsTr("Press a key combination…")
        color: root.theme.infoText
        font.pixelSize: root.theme.fontCaption
        font.bold: root.heldModifiers.length > 0
    }
}
