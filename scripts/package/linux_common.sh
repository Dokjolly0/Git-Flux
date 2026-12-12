#!/usr/bin/env bash
# ==============================================================================
# Git Flux — Shared settings for the Linux packaging scripts (sourced, not run)
# ==============================================================================
# Every Linux package is made from one AppDir that bundles Qt (build_appdir.sh):
#   build/AppDir/AppRun, build/AppDir/usr/{bin,lib,plugins,qml,translations,share}
# The deb, rpm and Arch packages install its usr/ tree in /opt/git-flux and link
# /usr/bin/git_flux to it; the tarball and the AppImage carry the whole AppDir.
# ==============================================================================

GF_PKG_SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${GF_PKG_SCRIPT_DIR}/../.." && pwd)"
APPDIR="${APPDIR:-${ROOT_DIR}/build/AppDir}"
PACKAGE_DIR="${PACKAGE_DIR:-${ROOT_DIR}/build/packages}"
TOOLS_DIR="${ROOT_DIR}/build/tools"
VERSION="${VERSION:-$("${GF_PKG_SCRIPT_DIR}/read_version.sh")}"
ARCH="x86_64"
INSTALL_PREFIX="/opt/git-flux"

PKG_NAME="git-flux"
PKG_SUMMARY="Git Flux — Modern local-first desktop Git client"
PKG_DESCRIPTION="A fast, local-first desktop Git client built with C++23 and Qt Quick. It ships its own Qt, so it does not depend on the distribution's Qt packages."
PKG_URL="https://github.com/Dokjolly0/Git-Flux"
PKG_MAINTAINER="GitFlux Team <support@gitflux.org>"
PKG_LICENSE="MIT"

# Pinned packaging tools: name|url|sha256
GF_LINUX_TOOLS=(
    "linuxdeploy-x86_64.AppImage|https://github.com/linuxdeploy/linuxdeploy/releases/download/1-alpha-20251107-1/linuxdeploy-x86_64.AppImage|c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d"
    "linuxdeploy-plugin-qt-x86_64.AppImage|https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/1-alpha-20250213-1/linuxdeploy-plugin-qt-x86_64.AppImage|15106be885c1c48a021198e7e1e9a48ce9d02a86dd0a1848f00bdbf3c1c92724"
    "appimagetool-x86_64.AppImage|https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage|ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0"
    "runtime-x86_64|https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64|2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d"
)

# AppImages run without FUSE (containers, CI runners)
export APPIMAGE_EXTRACT_AND_RUN=1

# Downloads a pinned tool into build/tools (once) and prints its path; refuses a file whose checksum differs.
fetch_tool() {
    local wanted="$1" entry name url sha path
    for entry in "${GF_LINUX_TOOLS[@]}"; do
        IFS='|' read -r name url sha <<< "${entry}"
        [ "${name}" = "${wanted}" ] || continue
        path="${TOOLS_DIR}/${name}"
        mkdir -p "${TOOLS_DIR}"
        if [ ! -f "${path}" ] || ! echo "${sha}  ${path}" | sha256sum --check --status; then
            echo "⬇️  Downloading ${name}..." >&2
            curl -fsSL --retry 3 -o "${path}.part" "${url}"
            if ! echo "${sha}  ${path}.part" | sha256sum --check --status; then
                rm -f "${path}.part"
                echo "✖ Checksum mismatch for ${name}" >&2
                return 1
            fi
            mv "${path}.part" "${path}"
        fi
        chmod +x "${path}"
        printf '%s\n' "${path}"
        return 0
    done
    echo "✖ Unknown tool ${wanted}" >&2
    return 1
}

# Builds the AppDir unless it is already there for this version.
ensure_appdir() {
    if [ ! -x "${APPDIR}/usr/bin/git_flux" ] || [ "$(cat "${APPDIR}/.gf-version" 2>/dev/null)" != "${VERSION}" ]; then
        bash "${GF_PKG_SCRIPT_DIR}/build_appdir.sh"
    fi
}

# Lays out the system-wide install (used by deb, rpm and Arch) in $1, without the bundled OpenSSL:
#   /opt/git-flux/{bin,lib,plugins,qml,...}  the AppDir's usr/ tree, Qt included
#   /usr/bin/git_flux                         symlink to /opt/git-flux/bin/git_flux
#   /usr/share/{applications,icons,pixmaps,metainfo}
stage_system_install() {
    local root="$1"
    mkdir -p "${root}${INSTALL_PREFIX}" "${root}/usr/bin" "${root}/usr/share"
    cp -a "${APPDIR}/usr/." "${root}${INSTALL_PREFIX}/"
    mv "${root}${INSTALL_PREFIX}/share/applications" "${root}${INSTALL_PREFIX}/share/icons" \
       "${root}${INSTALL_PREFIX}/share/pixmaps" "${root}/usr/share/"
    if [ -d "${root}${INSTALL_PREFIX}/share/metainfo" ]; then
        mv "${root}${INSTALL_PREFIX}/share/metainfo" "${root}/usr/share/"
    fi
    rmdir "${root}${INSTALL_PREFIX}/share" 2>/dev/null || true
    # The system's OpenSSL 3 instead of the copy the portable formats carry (a package dependency)
    rm -f "${root}${INSTALL_PREFIX}/lib/libssl.so.3" "${root}${INSTALL_PREFIX}/lib/libcrypto.so.3"
    ln -s "${INSTALL_PREFIX}/bin/git_flux" "${root}/usr/bin/git_flux"
}
