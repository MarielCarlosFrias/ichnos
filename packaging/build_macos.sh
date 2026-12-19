#!/usr/bin/env bash
# Builds Ichnos.app and a distributable .dmg on macOS (Apple Silicon or Intel).
#
# Requirements: Xcode command line tools, cmake, ninja, Qt 6 (e.g. from
# `brew install qt` or aqtinstall; CMake must find it via CMAKE_PREFIX_PATH or
# Qt6_DIR), and macdeployqt (from the Qt bin directory or QT_ROOT_DIR/bin).
# Set SKIP_BUILD=1 to reuse an existing build/release tree.
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-${ROOT_DIR}/build/release}"
DIST_DIR="${DIST_DIR:-${ROOT_DIR}/dist}"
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

APP="${DIST_DIR}/Ichnos.app"
STAGE="${ROOT_DIR}/build/macos-dmg"
rm -rf "${APP}" "${STAGE}"
mkdir -p "${APP}/Contents/MacOS" "${APP}/Contents/Resources/i18n" \
         "${APP}/Contents/Resources/icons" "${DIST_DIR}"

cp "${BUILD_DIR}/gui/ichnos-gui" "${APP}/Contents/MacOS/Ichnos"
cp "${BUILD_DIR}/cli/ichnos-cli" "${APP}/Contents/MacOS/ichnos-cli"
cp "${BUILD_DIR}/mcp/ichnos-mcp" "${APP}/Contents/MacOS/ichnos-mcp"
chmod +x "${APP}/Contents/MacOS/Ichnos" "${APP}/Contents/MacOS/ichnos-cli" \
         "${APP}/Contents/MacOS/ichnos-mcp"

sed "s/@VERSION@/${VERSION}/g" "${ROOT_DIR}/resources/packaging/Info.plist" \
    > "${APP}/Contents/Info.plist"
cp "${ROOT_DIR}/resources/packaging/ichnos.icns" "${APP}/Contents/Resources/ichnos.icns"
cp "${ROOT_DIR}/resources/icons/"*.png "${APP}/Contents/Resources/icons/"
cp "${ROOT_DIR}/resources/i18n/"*.qm "${APP}/Contents/Resources/i18n/"
cp -R "${ROOT_DIR}/resources/examples" "${APP}/Contents/Resources/examples"
cp -R "${ROOT_DIR}/resources/catalog" "${APP}/Contents/Resources/catalog"
cp "${ROOT_DIR}/LICENSE" "${ROOT_DIR}/THIRD_PARTY_LICENSES.md" \
   "${APP}/Contents/Resources/"

MACDEPLOYQT="${MACDEPLOYQT:-}"
if [[ -z "${MACDEPLOYQT}" ]] && command -v macdeployqt >/dev/null 2>&1; then
    MACDEPLOYQT="$(command -v macdeployqt)"
fi
if [[ -z "${MACDEPLOYQT}" && -n "${QT_ROOT_DIR:-}" && -x "${QT_ROOT_DIR}/bin/macdeployqt" ]]; then
    MACDEPLOYQT="${QT_ROOT_DIR}/bin/macdeployqt"
fi
if [[ -n "${MACDEPLOYQT}" ]]; then
    "${MACDEPLOYQT}" "${APP}" -always-overwrite \
        -executable="${APP}/Contents/MacOS/ichnos-cli" \
        -executable="${APP}/Contents/MacOS/ichnos-mcp"
else
    echo "warning: macdeployqt not found; the bundle will depend on the system Qt install." >&2
fi

# Ad-hoc sign (required on Apple Silicon after bundling/modifying frameworks).
if command -v codesign >/dev/null 2>&1; then
    codesign --force --deep --sign - "${APP}"
fi

mkdir -p "${STAGE}"
cp -R "${APP}" "${STAGE}/Ichnos.app"
ln -s /Applications "${STAGE}/Applications"

DMG="${DIST_DIR}/Ichnos-${VERSION}-macos-${ARCH}.dmg"
rm -f "${DMG}"
hdiutil create -volname "Ichnos ${VERSION}" -srcfolder "${STAGE}" -ov -format UDZO "${DMG}"
# Keep dist/ limited to the DMG (the .app staging copy is not a deliverable).
rm -rf "${APP}"
echo "macOS disk image ready: ${DMG}"
