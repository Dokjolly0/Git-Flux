.pragma library

// Converts a FolderDialog/FileDialog URL ("file:///D:/x", "file:///home/x") into a local path.
function urlToLocalPath(url) {
    let p = String(url);
    if (p.startsWith("file:///")) {
        p = p.substring(8);
        // Windows drive paths ("D:/x") have no leading slash; POSIX absolute paths keep theirs.
        if (!/^[A-Za-z]:/.test(p)) p = "/" + p;
    } else if (p.startsWith("file://")) {
        p = p.substring(7);
    }
    return decodeURIComponent(p);
}

// Converts a local path into a file URL usable as FolderDialog.currentFolder.
function localPathToUrl(path) {
    if (!path) return "";
    const p = String(path).replace(/\\/g, "/");
    return p.startsWith("/") ? ("file://" + p) : ("file:///" + p);
}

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

function matchesCategoryAndQuery(fileObj, categoryFilter, queryLower) {
    if (!fileObj) return false;
    const cat = categoryFilter || "all";
    if (cat === "M" && fileObj.status !== "M") return false;
    else if (cat === "A" && fileObj.status !== "A") return false;
    else if (cat === "D" && fileObj.status !== "D") return false;
    else if ((cat === "R" || cat === "C") && (fileObj.status !== "R" && fileObj.status !== "C")) return false;
    if (queryLower !== "") {
        const p = (fileObj.path || "").toLowerCase();
        const fn = (fileObj.filename || getFilename(fileObj.path) || "").toLowerCase();
        if (p.indexOf(queryLower) === -1 && fn.indexOf(queryLower) === -1) return false;
    }
    return true;
}

function filterFiles(files, categoryFilter, searchQuery) {
    if (!files) return [];
    const q = (searchQuery || "").trim().toLowerCase();
    const res = [];
    for (let i = 0; i < files.length; ++i) {
        if (matchesCategoryAndQuery(files[i], categoryFilter, q)) {
            res.push(files[i]);
        }
    }
    return res;
}

function buildTreeItemsForFiles(files, scopePrefix, fileSortOrder, collapsedFolders, fileSearchQuery) {
    if (!files || files.length === 0) {
        return [];
    }

    const prefix = scopePrefix || "";
    const rootNode = {name: "", fullPath: "", children: {}, files: [], fileCount: 0};
    for (let i = 0; i < files.length; ++i) {
        const f = files[i];
        if (!f || !f.path) continue;
        const cleanPath = f.path.replace(/\\/g, '/');
        const parts = cleanPath.split('/').filter(function (p) {
            return p.length > 0;
        });
        parts.pop();
        let curr = rootNode;
        let currPath = "";
        for (let p = 0; p < parts.length; ++p) {
            const part = parts[p];
            currPath = currPath ? (currPath + "/" + part) : part;
            if (!curr.children[part]) {
                curr.children[part] = {
                    name: part,
                    fullPath: currPath,
                    children: {},
                    files: [],
                    fileCount: 0
                };
            }
            curr.children[part].fileCount++;
            curr = curr.children[part];
        }
        curr.files.push(f);
        rootNode.fileCount++;
    }

    const items = [];
    const searchTrimmed = (fileSearchQuery || "").trim();
    const collapsed = collapsedFolders || ({});

    function traverse(node, depth) {
        const childKeys = Object.keys(node.children);
        if (fileSortOrder === "name_desc") {
            childKeys.sort(function (a, b) {
                return b.toLowerCase().localeCompare(a.toLowerCase());
            });
        } else {
            childKeys.sort(function (a, b) {
                return a.toLowerCase().localeCompare(b.toLowerCase());
            });
        }

        for (let k = 0; k < childKeys.length; ++k) {
            const child = node.children[childKeys[k]];
            const isCollapsed = (searchTrimmed === "") && !!collapsed[prefix + child.fullPath];
            items.push({
                isFolder: true,
                name: child.name,
                fullPath: child.fullPath,
                depth: depth,
                fileCount: child.fileCount,
                isCollapsed: isCollapsed
            });
            if (!isCollapsed) {
                traverse(child, depth + 1);
            }
        }

        const nodeFiles = node.files.slice(0);
        if (fileSortOrder === "name_desc") {
            nodeFiles.sort(function (a, b) {
                return getFilename(b.path).toLowerCase().localeCompare(getFilename(a.path).toLowerCase());
            });
        } else if (fileSortOrder === "name_asc") {
            nodeFiles.sort(function (a, b) {
                return getFilename(a.path).toLowerCase().localeCompare(getFilename(b.path).toLowerCase());
            });
        }

        for (let fIdx = 0; fIdx < nodeFiles.length; ++fIdx) {
            const fileObj = nodeFiles[fIdx];
            items.push({
                isFolder: false,
                name: getFilename(fileObj.path),
                path: fileObj.path,
                depth: depth,
                file: fileObj,
                status: fileObj.status || "M",
                isStaged: fileObj.isStaged || false,
                additions: fileObj.additions || 0,
                deletions: fileObj.deletions || 0
            });
        }
    }

    traverse(rootNode, 0);
    return items;
}

function markFoldersCollapsed(files, prefix, targetMap) {
    if (!files) return;
    for (let i = 0; i < files.length; ++i) {
        const cleanPath = files[i].path.replace(/\\/g, '/');
        const parts = cleanPath.split('/').filter(function (p) {
            return p.length > 0;
        });
        parts.pop();
        let pStr = "";
        for (let p = 0; p < parts.length; ++p) {
            pStr = pStr ? (pStr + "/" + parts[p]) : parts[p];
            targetMap[prefix + pStr] = true;
        }
    }
}

function isSameBranchRef(a, b) {
    if (!a || !b) return false;
    if (a === b) return true;
    const cleanA = a.startsWith("origin/") ? a.substring(7) : a;
    const cleanB = b.startsWith("origin/") ? b.substring(7) : b;
    return cleanA === cleanB;
}
