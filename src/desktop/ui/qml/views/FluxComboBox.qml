import QtQuick

FluxActionButton {
    id: control

    // [{ value: "local_only", label: "Local only" }, ...]
    property var options: []
    property string currentValue: ""
    property string accessibleName: ""
    signal activated(string value)

    iconName: "chevron-down"
    text: options.find(option => option.value === currentValue)?.label ?? ""
    Accessible.role: Accessible.ComboBox
    Accessible.name: accessibleName
    Accessible.description: text
    onClicked: choices.toggle()

    FluxMenu {
        id: choices
        y: control.height + 2
        width: Math.max(control.width, implicitWidth)

        Instantiator {
            model: control.options

            delegate: FluxMenuItem {
                required property var modelData
                objectName: control.objectName + "_" + modelData.value
                text: modelData.label
                selected: modelData.value === control.currentValue
                Accessible.checkable: true
                Accessible.checked: selected
                onTriggered: control.activated(modelData.value)
            }

            onObjectAdded: (index, item) => choices.insertItem(index, item)
            onObjectRemoved: (index, item) => choices.removeItem(item)
        }
    }
}
