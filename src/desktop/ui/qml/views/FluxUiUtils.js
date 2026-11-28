.pragma library

function getDirectory(path) {
    if (!path) return "";
    const lastSlash = Math.max(path.lastIndexOf('/'), path.lastIndexOf('\\'));
    if (lastSlash === -1) return "";
    return path.substring(0, lastSlash + 1);
}

function getFilename(path) {
    if (!path) return "";
    const lastSlash = Math.max(path.lastIndexOf('/'), path.lastIndexOf('\\'));
    if (lastSlash === -1) return path;
    return path.substring(lastSlash + 1);
}

function resolveStashIndex(selector) {
    if (selector) {
        const m = selector.match(/^stash@\{(\d+)\}$/);
        if (m && m.length > 1) {
            return parseInt(m[1], 10);
        }
    }
    return 0;
}
