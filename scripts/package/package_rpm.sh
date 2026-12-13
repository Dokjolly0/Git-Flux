#!/usr/bin/env bash
# Git Flux — .rpm for Fedora 40+ / openSUSE Tumbleweed, with Qt bundled in /opt/git-flux
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/linux_common.sh"

if ! command -v rpmbuild > /dev/null; then
    echo "✖ rpmbuild not found (Ubuntu/Debian: sudo apt install rpm, Fedora: sudo dnf install rpm-build)" >&2
    exit 1
fi

ensure_appdir
mkdir -p "${PACKAGE_DIR}"
echo "📦 Packaging for Fedora / openSUSE (.rpm)..."

STAGE_DIR="$(mktemp -d)"
trap 'rm -rf "${STAGE_DIR}"' EXIT
stage_system_install "${STAGE_DIR}/root"

# Sonames shipped in /opt/git-flux/lib, as one regex for the spec's __requires_exclude
BUNDLED_LIBS="$(find "${STAGE_DIR}/root${INSTALL_PREFIX}/lib" -maxdepth 1 -name '*.so*' -printf '%f\n' \
    | sed 's/[.+]/\\&/g' | sort -u | paste -sd'|')"

rpmbuild -bb "${ROOT_DIR}/packaging/rpm/git-flux-bundled.spec" \
    --define "_topdir ${STAGE_DIR}/rpmbuild" \
    --define "_rpmdir ${PACKAGE_DIR}" \
    --define "_build_name_fmt %%{NAME}-%%{VERSION}-%%{RELEASE}.%%{ARCH}.rpm" \
    --define "gf_version ${VERSION}" \
    --define "gf_stage ${STAGE_DIR}/root" \
    --define "gf_bundled_libs ${BUNDLED_LIBS}" > "${STAGE_DIR}/rpmbuild.log" 2>&1 \
    || { cat "${STAGE_DIR}/rpmbuild.log" >&2; exit 1; }

OUTPUT="${PACKAGE_DIR}/${PKG_NAME}-${VERSION}-1.${ARCH}.rpm"
echo "✔ RPM package created: ${OUTPUT}"
echo "  Requires: $(rpm -qp --requires "${OUTPUT}" 2> /dev/null | grep -v '^rpmlib(' | paste -sd' ')"
ls -lh "${OUTPUT}"
