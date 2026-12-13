#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build/release"
APPDIR="${ROOT_DIR}/build/Ichnos.AppDir"

cmake --preset release
cmake --build --preset release

rm -rf "${APPDIR}"
DESTDIR="${APPDIR}" cmake --install "${BUILD_DIR}" --prefix /usr

mkdir -p "${APPDIR}/usr/share/applications" "${APPDIR}/usr/share/icons/hicolor/scalable/apps"
cp "${ROOT_DIR}/resources/ichnos.desktop" "${APPDIR}/ichnos.desktop"
cp "${ROOT_DIR}/resources/icons/ichnos.svg" "${APPDIR}/ichnos.svg"

cat > "${APPDIR}/AppRun" << 'EOF'
#!/usr/bin/env bash
HERE="$(dirname "$(readlink -f "${0}")")"
export PATH="${HERE}/usr/bin:${PATH}"
export LD_LIBRARY_PATH="${HERE}/usr/lib:${LD_LIBRARY_PATH:-}"
exec "${HERE}/usr/bin/ichnos-gui" "$@"
EOF
chmod +x "${APPDIR}/AppRun"

if command -v appimagetool >/dev/null 2>&1; then
    appimagetool "${APPDIR}" "${ROOT_DIR}/build/Ichnos-x86_64.AppImage"
else
    echo "AppDir prepared at ${APPDIR}. Install appimagetool to pack the .AppImage."
fi
