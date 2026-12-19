#!/usr/bin/env bash
# Builds a self-contained Linux AppImage (Qt runtime, plugins, icons, i18n).
#
# Requirements:
#   - cmake, ninja, g++, Qt 6 development files (>= 6.4; the app uses APIs
#     introduced there, e.g. QMenu::addAction(text, shortcut, receiver, slot)
#     and QFormLayout::setRowVisible)
#   - linuxdeploy + linuxdeploy-plugin-qt (bundles Qt) and appimagetool
#     (linuxdeploy calls appimagetool automatically)
# Install them on PATH, or point LINUXDEPLOY / APPIMAGETOOL at extracted binaries.
# If QT_ROOT_DIR is set (e.g. by jurplel/install-qt-action), its Qt is used for
# both the CMake configure and the qmake that linuxdeploy-plugin-qt needs.
# Set SKIP_BUILD=1 to reuse an existing build/release tree.
set -euo pipefail

# Prefer a QT_ROOT_DIR-provided Qt (aqtinstall / install-qt-action) over any
# system Qt: CMake honours the CMAKE_PREFIX_PATH environment variable.
if [[ -n "${QT_ROOT_DIR:-}" && -d "${QT_ROOT_DIR}" ]]; then
    export CMAKE_PREFIX_PATH="${QT_ROOT_DIR}${CMAKE_PREFIX_PATH:+:${CMAKE_PREFIX_PATH}}"
fi

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-${ROOT_DIR}/build/release}"
DIST_DIR="${DIST_DIR:-${ROOT_DIR}/dist}"
APPDIR="${ROOT_DIR}/build/Ichnos.AppDir"
ARCH="${ARCH:-$(uname -m)}"
VERSION="$(sed -n 's/^[[:space:]]*VERSION[[:space:]]\{1,\}\([0-9][0-9.]*\).*/\1/p' "${ROOT_DIR}/CMakeLists.txt" | head -n1)"
if [[ -z "${VERSION}" ]]; then
    echo "error: could not read project VERSION from CMakeLists.txt" >&2
    exit 1
fi

if [[ -z "${SKIP_BUILD:-}" ]]; then
    cmake --preset release
    cmake --build --preset release
fi

rm -rf "${APPDIR}"
mkdir -p "${APPDIR}" "${DIST_DIR}"

# Install binaries + resources into the AppDir using the relocatable layout:
# usr/bin/ichnos-gui finds usr/share/ichnos/{icons,i18n} via ../share/ichnos.
cmake --install "${BUILD_DIR}" --prefix "${APPDIR}/usr"
# linuxdeploy-plugin-qt symlinks the bundled .qm files into usr/translations
# but does not create that directory itself; do it so the links don't fail.
mkdir -p "${APPDIR}/usr/translations"

# AppImage metadata: root desktop file + root icon + AppRun.
cp "${ROOT_DIR}/resources/ichnos.desktop" "${APPDIR}/ichnos.desktop"
cp "${ROOT_DIR}/resources/packaging/ichnos.png" "${APPDIR}/ichnos.png"
ln -sf ichnos.png "${APPDIR}/.DirIcon"

cat > "${APPDIR}/AppRun" << 'EOF'
#!/usr/bin/env bash
HERE="$(dirname "$(readlink -f "${0}")")"
export PATH="${HERE}/usr/bin:${PATH}"
export LD_LIBRARY_PATH="${HERE}/usr/lib:${HERE}/usr/lib/x86_64-linux-gnu:${LD_LIBRARY_PATH:-}"
export QT_PLUGIN_PATH="${HERE}/usr/plugins:${HERE}/usr/lib/qt6/plugins:${QT_PLUGIN_PATH:-}"
export XDG_DATA_DIRS="${HERE}/usr/share:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}"
exec "${HERE}/usr/bin/ichnos-gui" "$@"
EOF
chmod +x "${APPDIR}/AppRun"

LINUXDEPLOY_BIN="${LINUXDEPLOY:-}"
if [[ -z "${LINUXDEPLOY_BIN}" ]] && command -v linuxdeploy >/dev/null 2>&1; then
    LINUXDEPLOY_BIN="$(command -v linuxdeploy)"
fi
APPIMAGETOOL_BIN="${APPIMAGETOOL:-}"
if [[ -z "${APPIMAGETOOL_BIN}" ]] && command -v appimagetool >/dev/null 2>&1; then
    APPIMAGETOOL_BIN="$(command -v appimagetool)"
fi

OUTPUT="${DIST_DIR}/Ichnos-${VERSION}-${ARCH}.AppImage"
rm -f "${OUTPUT}"

if [[ -n "${LINUXDEPLOY_BIN}" ]]; then
    # Find a qmake for linuxdeploy-plugin-qt (Qt 6 installs it as qmake6 on
    # several distributions; it is not always on PATH).
    if [[ -z "${QMAKE:-}" ]]; then
        for candidate in ${QT_ROOT_DIR:+${QT_ROOT_DIR}/bin/}qmake6 ${QT_ROOT_DIR:+${QT_ROOT_DIR}/bin/}qmake \
                         qmake6 qmake /usr/lib/qt6/bin/qmake6 /usr/lib/x86_64-linux-gnu/qt6/bin/qmake6; do
            if command -v "${candidate}" >/dev/null 2>&1; then
                QMAKE="$(command -v "${candidate}")"
                break
            fi
            if [[ -x "${candidate}" ]]; then
                QMAKE="${candidate}"
                break
            fi
        done
    fi
    if [[ -n "${QMAKE:-}" ]]; then
        export QMAKE
    fi
    # Helper tools may themselves be AppImages without FUSE on CI runners.
    export APPIMAGE_EXTRACT_AND_RUN="${APPIMAGE_EXTRACT_AND_RUN:-1}"

    STAGE_OUT="$(mktemp -d "${ROOT_DIR}/build/appimage-out.XXXXXX")"
    (
        cd "${STAGE_OUT}"
        "${LINUXDEPLOY_BIN}" \
            --appdir "${APPDIR}" \
            --executable "${APPDIR}/usr/bin/ichnos-gui" \
            --desktop-file "${APPDIR}/usr/share/applications/ichnos.desktop" \
            --icon-file "${ROOT_DIR}/resources/packaging/ichnos.png" \
            --plugin qt \
            --output appimage
    )
    BUILT_APPIMAGE="$(find "${STAGE_OUT}" -maxdepth 1 -name '*.AppImage' -print -quit)"
    if [[ -z "${BUILT_APPIMAGE}" ]]; then
        echo "error: linuxdeploy finished without producing an AppImage" >&2
        exit 1
    fi
    mv "${BUILT_APPIMAGE}" "${OUTPUT}"
    rm -rf "${STAGE_OUT}"
    echo "AppImage ready: ${OUTPUT}"
elif [[ -n "${APPIMAGETOOL_BIN}" ]]; then
    echo "warning: linuxdeploy not found; packing AppDir without bundled Qt libraries." >&2
    ARCH="${ARCH}" "${APPIMAGETOOL_BIN}" "${APPDIR}" "${OUTPUT}"
    echo "AppImage ready: ${OUTPUT}"
else
    echo "AppDir prepared at ${APPDIR}." >&2
    echo "Install linuxdeploy + linuxdeploy-plugin-qt and appimagetool to pack the .AppImage" >&2
    echo "(or set LINUXDEPLOY / APPIMAGETOOL to extracted binaries and re-run)." >&2
    exit 0
fi
