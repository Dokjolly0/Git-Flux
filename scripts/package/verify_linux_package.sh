#!/usr/bin/env bash
# ==============================================================================
# Git Flux — Install one Linux package on this system and check that it starts
# ==============================================================================
# Usage (as root, inside a clean container of the target distribution):
#   scripts/package/verify_linux_package.sh <package file>
#
# deb, rpm and Arch packages go through the distribution's package manager, so
# their declared dependencies must be enough on their own. The AppImage and the
# tarball get only the libraries every desktop has (GL, fontconfig, X11/Wayland
# client): they carry the rest, OpenSSL included. Then every bundled library must
# resolve and the app must start (offscreen; --test-startup loads the QML engine
# and exits).
# ==============================================================================
set -euo pipefail

PACKAGE="$(readlink -f "$1")"
export QT_QPA_PLATFORM=offscreen

desktop_libraries() {
    if command -v apt-get > /dev/null; then
        apt-get update -qq
        DEBIAN_FRONTEND=noninteractive apt-get install -y -qq --no-install-recommends \
            libgl1 libegl1 libopengl0 libfontconfig1 libx11-xcb1 libwayland-client0 git > /dev/null
    elif command -v dnf > /dev/null; then
        dnf install -y -q mesa-libGL mesa-libEGL libglvnd-opengl fontconfig libX11-xcb libwayland-client git
    elif command -v pacman > /dev/null; then
        pacman -Sy --noconfirm --needed libglvnd fontconfig libx11 wayland git > /dev/null
    fi
}

case "${PACKAGE}" in
    *.deb)
        apt-get update -qq
        DEBIAN_FRONTEND=noninteractive apt-get install -y -qq --no-install-recommends "${PACKAGE}" > /dev/null
        LAUNCH=(git_flux)
        CHECK_DIR=/opt/git-flux
        ;;
    *.rpm)
        if command -v dnf > /dev/null; then
            dnf install -y -q "${PACKAGE}"
        else
            zypper --non-interactive install --allow-unsigned-rpm "${PACKAGE}"
        fi
        LAUNCH=(git_flux)
        CHECK_DIR=/opt/git-flux
        ;;
    *.pkg.tar.zst)
        pacman -Sy --noconfirm > /dev/null
        pacman -U --noconfirm "${PACKAGE}" > /dev/null
        LAUNCH=(git_flux)
        CHECK_DIR=/opt/git-flux
        ;;
    *.AppImage)
        desktop_libraries
        chmod +x "${PACKAGE}"
        export APPIMAGE_EXTRACT_AND_RUN=1
        LAUNCH=("${PACKAGE}")
        # Its contents, for the library check
        EXTRACT_DIR="$(mktemp -d)"
        (cd "${EXTRACT_DIR}" && "${PACKAGE}" --appimage-extract > /dev/null)
        CHECK_DIR="${EXTRACT_DIR}/squashfs-root/usr"
        ;;
    *.tar.gz)
        desktop_libraries
        EXTRACT_DIR="$(mktemp -d)"
        tar -xzf "${PACKAGE}" -C "${EXTRACT_DIR}"
        LAUNCH=("$(find "${EXTRACT_DIR}" -mindepth 2 -maxdepth 2 -name git_flux -type f)")
        CHECK_DIR="$(dirname "${LAUNCH[0]}")/usr"
        ;;
    *)
        echo "✖ Unknown package type: ${PACKAGE}" >&2
        exit 1
        ;;
esac

if [ -n "${CHECK_DIR}" ] && command -v ldd > /dev/null; then
    missing="$(find "${CHECK_DIR}" -type f \( -name '*.so*' -o -name git_flux \) -print0 \
        | xargs -0 -n 50 ldd 2> /dev/null | grep 'not found' | sort -u || true)"
    if [ -n "${missing}" ]; then
        echo "✖ Libraries the package needs but does not get from its dependencies:" >&2
        echo "${missing}" >&2
        exit 1
    fi
fi

"${LAUNCH[@]}" --test-startup
echo "✔ $(basename "${PACKAGE}") installs and starts on $(. /etc/os-release && echo "${PRETTY_NAME}")"
