#!/usr/bin/env bash
# ==============================================================================
# Git Flux — Build every Linux package in an Ubuntu 24.04 container, as the release does
# ==============================================================================
# Usage: QT_ROOT_DIR=<qt>/gcc_64 ./scripts/package/package_linux_in_docker.sh [package script]
#        (default: package_all_linux.sh; e.g. package_deb.sh for the .deb only)
#
# Built on the oldest supported glibc (2.39), the packages run on every supported
# distribution; built on a newer host they would need that host's glibc or newer.
# Needs docker (or podman) and the Qt from scripts/linux/install_qt.sh.
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/../.." && pwd)"
TARGET_SCRIPT="${1:-package_all_linux.sh}"
ENGINE="$(command -v docker || command -v podman || true)"

if [ -z "${ENGINE}" ]; then
    echo "✖ docker or podman is required" >&2
    exit 1
fi
if [ -z "${QT_ROOT_DIR:-}" ] || [ ! -d "${QT_ROOT_DIR}" ]; then
    echo "✖ QT_ROOT_DIR must point at the project's Qt (scripts/linux/install_qt.sh)" >&2
    exit 1
fi

"${ENGINE}" run --rm \
    -v "${ROOT_DIR}:${ROOT_DIR}" \
    -v "${QT_ROOT_DIR}:/opt/qt:ro" \
    -w "${ROOT_DIR}" \
    -e TARGET_SCRIPT="${TARGET_SCRIPT}" \
    ubuntu:24.04 bash -c '
        set -euo pipefail
        export DEBIAN_FRONTEND=noninteractive
        apt-get update -qq
        apt-get install -y -qq --no-install-recommends build-essential cmake ninja-build git ca-certificates curl \
            file dpkg-dev rpm zstd libgl1-mesa-dev libegl1 libssl-dev libfontconfig1 libxkbcommon-dev \
            libxkbcommon-x11-0 libxcb-cursor0 libxcb-icccm4 libxcb-image0 libxcb-keysyms1 libxcb-randr0 \
            libxcb-render-util0 libxcb-shape0 libxcb-xinerama0 libxcb-xkb1 libwayland-client0 libwayland-cursor0 \
            libwayland-egl1 libdbus-1-3 libglib2.0-0t64 > /dev/null
        git config --global --add safe.directory "*"
        QT_ROOT_DIR=/opt/qt bash "scripts/package/${TARGET_SCRIPT}"
        # Files created in the container belong to the user who ran it, not root
        chown -R "$(stat -c %u:%g .)" build 2> /dev/null || true
    '
