#!/usr/bin/env bash
# ==============================================================================
# Git Flux — Install the Qt version the project builds with (.qt-version)
# ==============================================================================
# Usage:
#   ./scripts/linux/install_qt.sh [install-root]     (default: ~/Qt)
#
# Downloads the official Qt binaries with aqtinstall (in a private venv under
# ~/.local/share/gitflux-tools), the same Qt that CI and the release use. Then
# point the build at it:
#   export QT_ROOT_DIR=<install-root>/<version>/gcc_64
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/../.." && pwd)"
QT_VERSION="$(tr -d '[:space:]' < "${ROOT_DIR}/.qt-version")"
INSTALL_ROOT="${1:-${HOME}/Qt}"
VENV_DIR="${HOME}/.local/share/gitflux-tools/aqt-venv"
# Same aqtinstall as CI (AQT_SOURCE in .github/workflows): 3.3.0 cannot install the Windows kits of Qt >= 6.11
AQT_SOURCE="git+https://github.com/miurahr/aqtinstall.git@4c759852b1108cc801d8e24979136b895b5155d4"
QT_DIR="${INSTALL_ROOT}/${QT_VERSION}/gcc_64"

# Qt Task Tree: optional for the app, but without it CMake warns that QmlAssetDownloader cannot be found
QT_MODULES=(qttasktree)

if [ -x "${QT_DIR}/bin/qmake" ] && [ -d "${QT_DIR}/lib/cmake/Qt6TaskTree" ]; then
    echo "✔ Qt ${QT_VERSION} is already installed in ${QT_DIR}"
else
    if [ ! -x "${VENV_DIR}/bin/aqt" ]; then
        echo "📦 Installing aqtinstall in ${VENV_DIR}..."
        python3 -m venv "${VENV_DIR}"
        "${VENV_DIR}/bin/pip" install --quiet "${AQT_SOURCE}"
    fi
    echo "⬇️  Installing Qt ${QT_VERSION} (linux_gcc_64) in ${INSTALL_ROOT}..."
    # The base install holds every module the app uses (Quick, QuickControls2, Svg, LinguistTools, Wayland)
    "${VENV_DIR}/bin/aqt" install-qt linux desktop "${QT_VERSION}" linux_gcc_64 --outputdir "${INSTALL_ROOT}" \
        -m "${QT_MODULES[@]}"
fi

echo ""
echo "Point the build at it (add it to your shell profile to keep it):"
echo "  export QT_ROOT_DIR=${QT_DIR}"
