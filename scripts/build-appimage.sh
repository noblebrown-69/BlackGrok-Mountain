#!/usr/bin/env bash
# Builds a portable Linux x86_64 AppImage for BlackGrok Mountain.
# Usage: ./scripts/build-appimage.sh [output-dir]
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT_DIR="${1:-/tmp/bgm-appimage}"
BUILD_DIR="/tmp/bgm-appimage-build"
APPDIR="/tmp/bgm-appimage.AppDir"

echo "==> Building Release binary in ${BUILD_DIR}"
cmake -S "${REPO_ROOT}/overlay" -B "${BUILD_DIR}" -DCMAKE_BUILD_TYPE=Release
cmake --build "${BUILD_DIR}" -j"$(nproc)"

VERSION="$("${BUILD_DIR}/blackgrok-mountain" --version | awk '{print $2}')"
echo "==> Verifying self-test for v${VERSION}"
"${REPO_ROOT}/tools/run-bounded.sh" -- "${BUILD_DIR}/blackgrok-mountain" --self-test --config "${REPO_ROOT}/config.example.ini"

echo "==> Staging AppDir at ${APPDIR}"
rm -rf "${APPDIR}"
mkdir -p "${APPDIR}/usr/bin" "${APPDIR}/usr/share/blackgrok-mountain/addon" "${OUT_DIR}"

cp "${BUILD_DIR}/blackgrok-mountain" "${APPDIR}/usr/bin/blackgrok-mountain"
cp "${REPO_ROOT}/config.example.ini" "${APPDIR}/usr/share/blackgrok-mountain/"
cp -r "${REPO_ROOT}/addon/BlackGrokMountain" "${APPDIR}/usr/share/blackgrok-mountain/addon/"

cat > "${APPDIR}/AppRun" <<'EOF'
#!/usr/bin/env bash
HERE="$(dirname "$(readlink -f "$0")")"
exec "${HERE}/usr/bin/blackgrok-mountain" "$@"
EOF
chmod +x "${APPDIR}/AppRun"

cat > "${APPDIR}/blackgrok-mountain.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=BlackGrok Mountain
Comment=Lightweight AI companion HUD for World of Warcraft: Forever
Exec=blackgrok-mountain
Icon=blackgrok-mountain
Categories=Game;Utility;
Terminal=false
EOF

cat > "${APPDIR}/blackgrok-mountain.svg" <<'EOF'
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 128 128">
  <rect width="128" height="128" rx="24" fill="#120f0d"/>
  <circle cx="64" cy="64" r="44" fill="#e07a3c" fill-opacity="0.18"/>
  <polyline points="20,92 46,48 61,68 82,30 108,92" fill="none" stroke="#d8a657" stroke-width="7" stroke-linejoin="round" stroke-linecap="round"/>
  <line x1="16" y1="96" x2="112" y2="96" stroke="#e07a3c" stroke-width="6" stroke-linecap="round"/>
</svg>
EOF

APPIMAGETOOL="$(command -v appimagetool || true)"
if [[ -z "${APPIMAGETOOL}" ]]; then
    APPIMAGETOOL="/tmp/appimagetool-x86_64.AppImage"
    if [[ ! -x "${APPIMAGETOOL}" ]]; then
        echo "==> Downloading appimagetool"
        curl -fsSL -o "${APPIMAGETOOL}"             "https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage"
        chmod +x "${APPIMAGETOOL}"
    fi
fi

OUT_FILE="${OUT_DIR}/BlackGrok-Mountain-${VERSION}-x86_64.AppImage"
echo "==> Packing ${OUT_FILE}"
ARCH=x86_64 "${APPIMAGETOOL}" --appimage-extract-and-run "${APPDIR}" "${OUT_FILE}"
echo "==> Done: ${OUT_FILE}"
