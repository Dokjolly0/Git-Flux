.pragma library

// Icon catalog: app-level icon names -> Lucide SVG files (src/desktop/ui/qml/icons, ISC license).
// Views only use these names (FluxIcon { name: "..." }, iconName: "..." on the Flux buttons and
// menu items). To change an icon, or the whole set, edit this table and the SVG files only.
const files = {
    // ---- Generic actions
    "add": "plus",
    "remove": "minus",
    "close": "x",
    "edit": "pencil",
    "delete": "trash-2",
    "copy": "copy",
    "paste": "clipboard-paste",
    "save": "save",
    "search": "search",
    "settings": "settings",
    "refresh": "refresh-cw",
    "download": "download",
    "upload": "upload",
    "open-external": "external-link",
    "browse": "folder-search",
    "select-all": "square-check-big",
    "clear": "delete",
    "eraser": "eraser",
    "stop": "square",
    "play": "play",
    "skip": "skip-forward",
    "zoom-in-text": "a-arrow-up",
    "zoom-out-text": "a-arrow-down",
    "zoom-in": "zoom-in",
    "zoom-out": "zoom-out",
    "wrap": "wrap-text",
    "sort": "arrow-up-down",
    "list": "list",
    "tree": "list-tree",
    "pointer": "mouse-pointer-click",
    "grip": "grip-vertical",
    "palette": "palette",
    "quick-open": "zap",
    "pin": "map-pin",
    "inbox": "inbox",
    "link": "link",
    "globe": "globe",
    "lock": "lock",
    "key": "key-round",
    "eye": "eye",
    "eye-off": "eye-off",
    "star": "star",
    "target": "target",
    "lightbulb": "lightbulb",
    "history": "history",
    "terminal": "square-terminal",
    "prompt": "chevron-right",
    "monitor": "monitor",
    "cloud": "cloud",

    // ---- Navigation / disclosure
    "chevron-down": "chevron-down",
    "chevron-up": "chevron-up",
    "chevron-right": "chevron-right",
    "chevron-left": "chevron-left",
    "back": "arrow-left",
    "forward": "arrow-right",
    "arrow-up": "arrow-up",
    "arrow-down": "arrow-down",
    "to-top": "arrow-up-to-line",
    "to-bottom": "arrow-down-to-line",
    "expand-vertical": "unfold-vertical",
    "expand-horizontal": "move-horizontal",
    "swap": "arrow-left-right",
    "maximize": "maximize-2",
    "restore": "minimize-2",

    // ---- Status / feedback
    "check": "check",
    "success": "circle-check",
    "error": "circle-x",
    "warning": "triangle-alert",
    "info": "info",
    "important": "circle-alert",
    "caution": "flame",
    "loading": "loader-circle",
    "dot": "circle-dot",
    "circle": "circle",

    // ---- Files and folders
    "file": "file",
    "file-text": "file-text",
    "file-code": "file-code",
    "file-added": "file-plus",
    "file-deleted": "file-minus",
    "file-modified": "file-pen",
    "file-image": "file-image",
    "file-archive": "file-archive",
    "file-audio": "file-audio",
    "file-video": "file-video",
    "file-font": "file-type",
    "file-database": "database",
    "file-binary": "binary",
    "file-json": "file-json",
    "file-terminal": "file-terminal",
    "folder": "folder",
    "folder-open": "folder-open",
    "repository": "folder-git-2",
    "repository-missing": "folder-x",
    "group": "folders",
    "workspace": "briefcase",
    "diagram": "workflow",
    "grid": "grid-2x2",

    // ---- Git
    "branch": "git-branch",
    "branch-create": "git-branch-plus",
    "commit": "git-commit-horizontal",
    "merge": "git-merge",
    "rebase": "git-compare-arrows",
    "pull-request": "git-pull-request",
    "fetch": "cloud-download",
    "pull": "arrow-down-to-line",
    "push": "arrow-up-from-line",
    "clone": "download",
    "stash": "package",
    "stash-apply": "package-open",
    "stash-pop": "archive-restore",
    "tag": "tag",
    "worktree": "folder-tree",
    "conflict": "swords",
    "checkout": "log-in",
    "cherry-pick": "cherry",
    "revert": "undo-2",
    "reset": "rotate-ccw",
    "fast-forward": "fast-forward",
    "renamed": "arrow-right-left",
    "blame": "user-round",
    "view-inline": "rows-3",
    "view-split": "columns-2",
    "view-hunk": "square-split-vertical",

    // ---- Languages (no brand logos in Lucide: grouped by kind)
    "lang-code": "file-code-2",
    "lang-markup": "code-xml",
    "lang-style": "palette",
    "lang-data": "braces",
    "lang-config": "file-cog",
    "lang-shell": "terminal",
    "lang-markdown": "file-text",
    "lang-database": "database",
    "lang-container": "container",
    "lang-git": "git-branch"
};

function has(name) {
    return Object.prototype.hasOwnProperty.call(files, name);
}

/// URL of the SVG for an app icon name; "" (and a warning) for unknown names.
function url(name) {
    if (!name || name.length === 0) {
        return "";
    }
    if (!has(name)) {
        console.warn("FluxIcons: unknown icon name '" + name + "'");
        return "";
    }
    return Qt.resolvedUrl("../icons/" + files[name] + ".svg");
}

function names() {
    return Object.keys(files);
}

function fileFor(name) {
    return has(name) ? files[name] : "";
}
