import QtQuick

QtObject {
    id: options

    readonly property var panels: [
        { id: "diff", label: qsTr("History and diff"), icon: "file-code" },
        { id: "inspector", label: qsTr("Details"), icon: "list" },
        { id: "terminal", label: qsTr("Terminal"), icon: "terminal" },
        { id: "staging", label: qsTr("Staging"), icon: "commit" },
        { id: "operations", label: qsTr("Operations"), icon: "quick-open" }
    ]

    function title(panel) {
        if (panel === "graph") return qsTr("History");
        const match = panels.find(function(entry) { return entry.id === panel; });
        return match ? match.label : "";
    }

    function choice(id, label, icon) { return { id: id, label: label, icon: icon }; }

    function forPanel(panel, diffOpen) {
        switch (panel) {
        case "inspector":
            return [choice("left", qsTr("Left side"), "chevron-left"),
                    choice("right", qsTr("Right side"), "chevron-right"),
                    choice("hide", qsTr("Hide details"), "eye-off")];
        case "terminal":
            return [choice("under", qsTr("Below the history"), "terminal"),
                    choice("top", qsTr("Across the top"), "to-top"),
                    choice("bottom", qsTr("Across the bottom"), "to-bottom"),
                    choice("tabs", qsTr("Tab with details"), "grid")];
        case "staging":
        case "operations":
            return [choice("default", panel === "staging" ? qsTr("Follow working tree") : qsTr("Hidden"),
                        panel === "staging" ? "commit" : "eye-off"),
                    choice("tabs", qsTr("Tab with details"), "grid"),
                    choice("opposite", qsTr("Opposite side from details"), "list")];
        case "graph":
            if (!diffOpen)
                return [choice("beforeInspector", qsTr("Left of details"), "chevron-left"),
                        choice("afterInspector", qsTr("Right of details"), "chevron-right")];
            return [choice("left", qsTr("Left of the diff"), "chevron-left"),
                    choice("right", qsTr("Right of the diff"), "chevron-right"),
                    choice("top", qsTr("Above the diff"), "to-top"),
                    choice("bottom", qsTr("Below the diff"), "to-bottom"),
                    choice("tabs", qsTr("Separate tabs"), "grid")];
        default:
            return [choice("replace", qsTr("Diff replaces history"), "file-code"),
                    choice("tabs", qsTr("Separate tabs"), "grid"),
                    choice("left", qsTr("Diff on the left"), "chevron-left"),
                    choice("right", qsTr("Diff on the right"), "chevron-right"),
                    choice("top", qsTr("Diff above history"), "to-top"),
                    choice("bottom", qsTr("Diff below history"), "to-bottom")];
        }
    }

    function current(model, panel) {
        if (panel === "inspector") return model.inspectorHidden ? "hide" : model.inspectorLeft ? "left" : "right";
        if (panel === "graph") {
            if (!model.diffOpen) return model.inspectorLeft ? "afterInspector" : "beforeInspector";
            const diff = model.diffPosition;
            return diff === "left" ? "right" : diff === "right" ? "left"
                 : diff === "top" ? "bottom" : diff === "bottom" ? "top" : diff;
        }
        return model[panel + "Position"];
    }

    function available(model, panel, destination) {
        return model && !model.locked && !model.diffSidebar
            && !(panel === "inspector" && destination === "hide" && model.inspectorHasTabs);
    }

    function place(model, panel, destination) {
        if (panel === "inspector" && destination === "hide") {
            if (!model.inspectorHidden) model.toggleInspector();
        } else {
            model.movePanel(panel, destination);
        }
    }
}
