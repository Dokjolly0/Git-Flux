#!/usr/bin/env bash
# Git Flux — Arch Linux package (.pkg.tar.zst), with Qt bundled in /opt/git-flux
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/linux_common.sh"

PKGREL="1"
ensure_appdir
mkdir -p "${PACKAGE_DIR}"
OUTPUT="${PACKAGE_DIR}/${PKG_NAME}-${VERSION}-${PKGREL}-${ARCH}.pkg.tar.zst"
echo "📦 Packaging for Arch Linux ($(basename "${OUTPUT}"))..."

STAGE_DIR="$(mktemp -d)"
trap 'rm -rf "${STAGE_DIR}"' EXIT
ROOT="${STAGE_DIR}/root"
stage_system_install "${ROOT}"

SIZE=$(du -sb "${ROOT}" | awk '{print $1}')
BUILD_DATE=$(date +%s)
# The system libraries the bundle links to (everything else is in /opt/git-flux/lib), by Arch package.
# openssl-3, not openssl: Arch's openssl is already 4.x, and Qt 6.12 uses OpenSSL 3
DEPENDS=(glibc gcc-libs zlib fontconfig freetype2 libglvnd libx11 libxcb wayland e2fsprogs libgpg-error openssl-3 git)
# The git-filter-repo plugin (History Cleanup) is a Python 3 script; Python is never bundled
OPTDEPENDS=("python: History Cleanup (git-filter-repo plugin)")

{
    echo "pkgname = ${PKG_NAME}"
    echo "pkgbase = ${PKG_NAME}"
    echo "pkgver = ${VERSION}-${PKGREL}"
    echo "pkgdesc = ${PKG_SUMMARY}"
    echo "url = ${PKG_URL}"
    echo "builddate = ${BUILD_DATE}"
    echo "packager = ${PKG_MAINTAINER}"
    echo "size = ${SIZE}"
    echo "arch = ${ARCH}"
    echo "license = ${PKG_LICENSE}"
    for dep in "${DEPENDS[@]}"; do echo "depend = ${dep}"; done
    for dep in "${OPTDEPENDS[@]}"; do echo "optdepend = ${dep}"; done
} > "${ROOT}/.PKGINFO"

(cd "${ROOT}" && tar --zstd --owner=0 --group=0 -cf "${OUTPUT}" .PKGINFO opt usr)

echo "✔ Arch Linux package created: ${OUTPUT}"
ls -lh "${OUTPUT}"
