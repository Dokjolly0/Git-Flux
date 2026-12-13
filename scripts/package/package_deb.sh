#!/usr/bin/env bash
# Git Flux — .deb for Debian 13+ and Ubuntu 24.04+, with Qt bundled in /opt/git-flux
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/linux_common.sh"

for tool in dpkg-deb dpkg-shlibdeps; do
    if ! command -v "${tool}" > /dev/null; then
        echo "✖ ${tool} not found (sudo apt install dpkg-dev)" >&2
        exit 1
    fi
done

ensure_appdir
mkdir -p "${PACKAGE_DIR}"
OUTPUT="${PACKAGE_DIR}/${PKG_NAME}_${VERSION}_amd64.deb"
echo "📦 Packaging for Debian / Ubuntu ($(basename "${OUTPUT}"))..."

STAGE_DIR="$(mktemp -d)"
trap 'rm -rf "${STAGE_DIR}"' EXIT
ROOT="${STAGE_DIR}/root"
stage_system_install "${ROOT}"

# System dependencies of everything that is not bundled; the bundled libraries in /opt/git-flux/lib satisfy the rest
mkdir -p "${STAGE_DIR}/debian"
printf 'Source: %s\n\nPackage: %s\nArchitecture: amd64\n' "${PKG_NAME}" "${PKG_NAME}" > "${STAGE_DIR}/debian/control"
mapfile -t ELF_FILES < <(find "${ROOT}${INSTALL_PREFIX}" -type f \( -name '*.so*' -o -perm -u+x \) \
    -exec sh -c 'head -c 4 "$1" | grep -q "ELF" && echo "$1"' _ {} \;)
if ! (cd "${STAGE_DIR}" && dpkg-shlibdeps -O --ignore-missing-info \
        -l"${ROOT}${INSTALL_PREFIX}/lib" "${ELF_FILES[@]}") > "${STAGE_DIR}/shlibs.txt" 2> "${STAGE_DIR}/shlibs.err"; then
    cat "${STAGE_DIR}/shlibs.err" >&2
    exit 1
fi
# Drop the packages whose libraries are bundled: their symbols files name themselves (often with an unexpanded
# ${binary:Version}), but the copy in /opt/git-flux/lib is the one that gets loaded
declare -A BUNDLED_PKGS=()
for lib in "${ROOT}${INSTALL_PREFIX}"/lib/*.so*; do
    while read -r owner; do
        [ -n "${owner}" ] && BUNDLED_PKGS["${owner%%:*}"]=1
    done < <(dpkg -S "*/$(basename "${lib}")" 2> /dev/null | cut -d: -f1 | tr ',' '\n' | tr -d ' ')
done
SHLIBS=""
IFS=',' read -ra DEP_ENTRIES <<< "$(sed -n 's/^shlibs:Depends=//p' "${STAGE_DIR}/shlibs.txt")"
for entry in "${DEP_ENTRIES[@]}"; do
    entry="$(echo "${entry}" | xargs)"
    name="${entry%% *}"
    [[ -z "${entry}" || "${entry}" == *'${'* || -n "${BUNDLED_PKGS[${name}]:-}" ]] && continue
    # The machine's own Qt packages (and their private-ABI virtual packages) when it has Qt installed:
    # Qt is bundled, so they never apply
    [[ "${name}" == qt6-* || "${name}" == libqt6* || "${name}" == qml6-* || "${name}" == *-private-abi ]] && continue
    SHLIBS="${SHLIBS:+${SHLIBS}, }${entry}"
done
if [ -z "${SHLIBS}" ]; then
    echo "✖ dpkg-shlibdeps found no dependencies" >&2
    exit 1
fi
# libssl is loaded at runtime by Qt's TLS backend, so no ELF file names it
DEPENDS="${SHLIBS}, libssl3t64 | libssl3, git"
# The git-filter-repo plugin (History Cleanup) is a Python 3 script; Python is never bundled
RECOMMENDS="python3"

mkdir -p "${ROOT}/DEBIAN"
cat > "${ROOT}/DEBIAN/control" << CONTROL
Package: ${PKG_NAME}
Version: ${VERSION}
Architecture: amd64
Maintainer: ${PKG_MAINTAINER}
Installed-Size: $(du -sk --exclude=DEBIAN "${ROOT}" | cut -f1)
Depends: ${DEPENDS}
Recommends: ${RECOMMENDS}
Section: devel
Priority: optional
Homepage: ${PKG_URL}
Description: ${PKG_SUMMARY}
 ${PKG_DESCRIPTION}
CONTROL

dpkg-deb --root-owner-group -Zxz --build "${ROOT}" "${OUTPUT}" > /dev/null

echo "✔ Debian package created: ${OUTPUT}"
echo "  Depends: ${DEPENDS}"
echo "  Recommends: ${RECOMMENDS}"
ls -lh "${OUTPUT}"
