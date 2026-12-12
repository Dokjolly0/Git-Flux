#!/usr/bin/env bash
# ==============================================================================
# Git Flux — Build the AppDir every Linux package is made from
# ==============================================================================
# Usage: QT_ROOT_DIR=<qt>/gcc_64 ./scripts/package/build_appdir.sh
#
# 1. Release build of git_flux against the Qt in QT_ROOT_DIR (.qt-version).
# 2. `cmake --install` into build/AppDir/usr.
# 3. linuxdeploy + its Qt plugin copy the Qt libraries, plugins (xcb, wayland,
#    tls, image formats...) and the QML modules the app imports, write qt.conf
#    and set the rpath to $ORIGIN/../lib. glibc, libGL, fontconfig and the other
#    libraries every desktop has stay out (linuxdeploy's exclude list).
# 4. Checks that every bundled library resolves and that the app starts.
# ==============================================================================
set -euo pipefail

source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/linux_common.sh"

if [ -z "${QT_ROOT_DIR:-}" ] || [ ! -x "${QT_ROOT_DIR}/bin/qmake" ]; then
    echo "✖ QT_ROOT_DIR must point at Qt $(tr -d '[:space:]' < "${ROOT_DIR}/.qt-version") (scripts/linux/install_qt.sh)." >&2
    exit 1
fi

# One build folder per distribution: a container build and a host build must not share a CMake cache
BUILD_DIR="${ROOT_DIR}/build/qt-linux-dist-$(. /etc/os-release && echo "${ID}${VERSION_ID:-}")"

# The packages run on the glibc they were built with and newer: the release builds on Ubuntu 24.04 (2.39)
GLIBC_VERSION="$(ldd --version | awk 'NR == 1 { print $NF }')"
if [ "$(printf '%s\n' "${GLIBC_VERSION}" 2.39 | sort -V | tail -1)" != "2.39" ]; then
    echo "⚠️  Building with glibc ${GLIBC_VERSION}: the packages will only run on distributions with glibc >= ${GLIBC_VERSION}."
    echo "   For packages that run everywhere (glibc 2.39+), use scripts/package/package_linux_in_docker.sh."
fi

echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
echo "🧱 Building the Git Flux ${VERSION} AppDir (Qt from ${QT_ROOT_DIR})"
echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"

cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="${QT_ROOT_DIR}" \
    -DCMAKE_INSTALL_PREFIX=/usr \
    -DGF_BUILD_DESKTOP=ON \
    -DGF_BUILD_TESTING=OFF \
    -DGF_BUILD_BENCHMARKS=OFF
cmake --build "${BUILD_DIR}" --target git_flux -j "$(nproc)"

rm -rf "${APPDIR}"
DESTDIR="${APPDIR}" cmake --install "${BUILD_DIR}" > /dev/null
strip --strip-unneeded "${APPDIR}/usr/bin/git_flux"

LINUXDEPLOY="$(fetch_tool linuxdeploy-x86_64.AppImage)"
fetch_tool linuxdeploy-plugin-qt-x86_64.AppImage > /dev/null

# linuxdeploy finds its Qt plugin next to itself; the plugin finds Qt through qmake
export PATH="${TOOLS_DIR}:${QT_ROOT_DIR}/bin:${PATH}"
export QMAKE="${QT_ROOT_DIR}/bin/qmake"
export LD_LIBRARY_PATH="${QT_ROOT_DIR}/lib${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
export QML_SOURCES_PATHS="${ROOT_DIR}/src/desktop/ui/qml"
# Wayland next to xcb, so the app runs natively on Wayland sessions too; offscreen for --test-startup without a display
export EXTRA_PLATFORM_PLUGINS="libqwayland.so;libqoffscreen.so"
# linuxdeploy's own strip is too old for current binaries; Qt ships stripped already
export NO_STRIP=1

# The Qt plugin deploys the wayland platform plugin but not what it loads at runtime: the xdg-shell
# integration (without it no window opens on Wayland), the window decorations and the EGL buffers
for plugin in wayland-shell-integration/libxdg-shell.so \
              wayland-decoration-client/libbradient.so \
              wayland-decoration-client/libadwaita.so \
              wayland-graphics-integration-client/libqt-plugin-wayland-egl.so; do
    if [ -f "${QT_ROOT_DIR}/plugins/${plugin}" ]; then
        install -Dm755 "${QT_ROOT_DIR}/plugins/${plugin}" "${APPDIR}/usr/plugins/${plugin}"
    fi
done
WAYLAND_DEPS=()
for dir in wayland-shell-integration wayland-decoration-client wayland-graphics-integration-client; do
    [ -d "${APPDIR}/usr/plugins/${dir}" ] && WAYLAND_DEPS+=(--deploy-deps-only "${APPDIR}/usr/plugins/${dir}")
done

# The AppImage and the tarball carry OpenSSL 3 themselves, as the libssl/libcrypto pair of one build (Qt loads
# libssl.so.3 at runtime, so linuxdeploy is told about it): some distributions have already moved to OpenSSL 4
# (Arch). The deb, rpm and Arch packages drop the pair again and depend on the system's OpenSSL 3, which gets the
# distribution's security updates (stage_system_install in linux_common.sh).
SSL_PATH="$(ldconfig -p | awk '$1 == "libssl.so.3" && /x86-64/ && !found { print $NF; found = 1 }')"
if [ -z "${SSL_PATH}" ]; then
    echo "✖ libssl.so.3 not found on the build machine (sudo apt install libssl3t64)" >&2
    exit 1
fi

"${LINUXDEPLOY}" \
    --appdir "${APPDIR}" \
    --executable "${APPDIR}/usr/bin/git_flux" \
    "${WAYLAND_DEPS[@]}" \
    --library "${SSL_PATH}" \
    --desktop-file "${APPDIR}/usr/share/applications/git-flux.desktop" \
    --icon-file "${APPDIR}/usr/share/icons/hicolor/256x256/apps/git-flux.png" \
    --plugin qt

echo "${VERSION}" > "${APPDIR}/.gf-version"

echo "🔎 Checking the bundled libraries..."
missing="$(find "${APPDIR}/usr" -type f \( -name '*.so*' -o -path '*/bin/git_flux' \) -print0 \
    | xargs -0 -n 50 env LD_LIBRARY_PATH="${APPDIR}/usr/lib" ldd 2>/dev/null | grep 'not found' | sort -u || true)"
if [ -n "${missing}" ]; then
    echo "✖ Unresolved libraries in the AppDir:" >&2
    echo "${missing}" >&2
    exit 1
fi

echo "🚀 Startup smoke test..."
env -u LD_LIBRARY_PATH -u QT_PLUGIN_PATH -u QML2_IMPORT_PATH QT_QPA_PLATFORM=offscreen \
    "${APPDIR}/AppRun" --test-startup

echo "✔ AppDir ready: ${APPDIR} ($(du -sh "${APPDIR}" | cut -f1))"
