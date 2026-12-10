#!/usr/bin/env bash
# Reads project(GitFlux VERSION X.Y.Z ...) from the repository root CMakeLists.txt
# so every packaging script and workflow shares a single source of truth.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/../.." && pwd)"
CMAKE_FILE="${ROOT_DIR}/CMakeLists.txt"

if [ ! -f "${CMAKE_FILE}" ]; then
    echo "ERROR: CMakeLists.txt not found at ${CMAKE_FILE}" >&2
    exit 1
fi

VERSION="$(awk '
    /project\(GitFlux/ { in_proj = 1 }
    in_proj && /VERSION[[:space:]]+[0-9]+\.[0-9]+\.[0-9]+/ {
        for (i = 1; i <= NF; ++i) {
            if ($i == "VERSION" && (i + 1) <= NF) {
                gsub(/[^0-9.]/, "", $(i + 1))
                print $(i + 1)
                exit
            }
        }
    }
    in_proj && /\)/ { in_proj = 0 }
' "${CMAKE_FILE}")"

if [ -z "${VERSION}" ]; then
    echo "ERROR: Could not extract project(GitFlux VERSION ...) from ${CMAKE_FILE}" >&2
    exit 1
fi

printf '%s\n' "${VERSION}"
