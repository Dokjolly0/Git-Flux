#!/usr/bin/env bash
# Git Flux — portable tarball: the AppDir (Qt included) plus a git_flux launcher, runs from any folder
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/linux_common.sh"

ensure_appdir
mkdir -p "${PACKAGE_DIR}"
OUTPUT="${PACKAGE_DIR}/${PKG_NAME}-${VERSION}-linux-${ARCH}.tar.gz"
echo "📦 Packaging the portable tarball ($(basename "${OUTPUT}"))..."

STAGE_DIR="$(mktemp -d)"
trap 'rm -rf "${STAGE_DIR}"' EXIT
TOP="${PKG_NAME}-${VERSION}"
mkdir -p "${STAGE_DIR}/${TOP}"
cp -a "${APPDIR}/." "${STAGE_DIR}/${TOP}/"
rm -f "${STAGE_DIR}/${TOP}/.gf-version"
cat > "${STAGE_DIR}/${TOP}/git_flux" << 'LAUNCHER'
#!/bin/sh
# Starts Git Flux from wherever this folder was extracted (follows symlinks, e.g. from ~/.local/bin)
exec "$(dirname "$(readlink -f "$0")")/AppRun" "$@"
LAUNCHER
chmod 755 "${STAGE_DIR}/${TOP}/git_flux"

tar -C "${STAGE_DIR}" --owner=0 --group=0 -czf "${OUTPUT}" "${TOP}"

echo "✔ Tarball created: ${OUTPUT}"
ls -lh "${OUTPUT}"
