#!/usr/bin/env bash
# Git Flux — AppImage (any distribution with glibc >= 2.39), made from the AppDir
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/linux_common.sh"

ensure_appdir
mkdir -p "${PACKAGE_DIR}"
OUTPUT="${PACKAGE_DIR}/${PKG_NAME}-${VERSION}-${ARCH}.AppImage"
echo "📦 Packaging the AppImage ($(basename "${OUTPUT}"))..."

APPIMAGETOOL="$(fetch_tool appimagetool-x86_64.AppImage)"
# Pinned runtime instead of the one appimagetool would download from the latest release
RUNTIME="$(fetch_tool runtime-x86_64)"
rm -f "${OUTPUT}"
ARCH="${ARCH}" VERSION="${VERSION}" "${APPIMAGETOOL}" --no-appstream --runtime-file "${RUNTIME}" "${APPDIR}" "${OUTPUT}"
chmod +x "${OUTPUT}"

echo "✔ AppImage created: ${OUTPUT}"
ls -lh "${OUTPUT}"
