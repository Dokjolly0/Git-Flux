#!/usr/bin/env bash
# ==============================================================================
# Git Flux — All Linux packages from one AppDir with Qt bundled
# ==============================================================================
# Usage: QT_ROOT_DIR=<qt>/gcc_64 ./scripts/package/package_all_linux.sh
# Build on the oldest supported distribution (Ubuntu 24.04, glibc 2.39), as the
# release does: the packages then run on every newer one.
# ==============================================================================
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/linux_common.sh"

echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
echo "🚀 Git Flux ${VERSION} — Building All Linux Packages"
echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"

bash "${GF_PKG_SCRIPT_DIR}/build_appdir.sh"
export GF_APPDIR_READY=1
bash "${GF_PKG_SCRIPT_DIR}/package_appimage.sh"
bash "${GF_PKG_SCRIPT_DIR}/package_tarball.sh"
bash "${GF_PKG_SCRIPT_DIR}/package_deb.sh"
bash "${GF_PKG_SCRIPT_DIR}/package_arch.sh"
if command -v rpmbuild > /dev/null; then
    bash "${GF_PKG_SCRIPT_DIR}/package_rpm.sh"
else
    echo "ℹ️  Skipping the RPM (rpmbuild not installed: sudo apt install rpm)."
fi

echo ""
echo "============================================================"
echo "📦 GENERATED PACKAGES:"
ls -lh "${PACKAGE_DIR}"
echo "============================================================"
