#!/usr/bin/env bash
set -euo pipefail

# Build a portable x86_64 AppImage from a MoltenGram-Desktop Linux release tarball
# or an unpacked MoltenGram-Desktop directory.
#
# Usage:
#   ./packaging/appimage/build-appimage.sh <tarball-or-dir> [version] [output-dir]

if [ "$#" -lt 1 ]; then
    echo "Usage: $0 <MoltenGram-Desktop-linux-x64.VERSION.tar.gz|unpacked-dir> [version] [output-dir]" >&2
    exit 1
fi

INPUT="$1"
VERSION="${2:-7.4.4}"
OUT_DIR="${3:-$(pwd)}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

if ! command -v appimagetool >/dev/null 2>&1; then
    echo "Error: appimagetool not found in PATH." >&2
    echo "Download from https://github.com/AppImage/appimagetool/releases" >&2
    exit 1
fi

WORK_DIR="$(mktemp -d)"
trap 'rm -rf "${WORK_DIR}"' EXIT

APPDIR="${WORK_DIR}/MoltenGram-Desktop.AppDir"
mkdir -p \
    "${APPDIR}/usr/bin" \
    "${APPDIR}/usr/lib/moltengram-desktop" \
    "${APPDIR}/usr/share/applications" \
    "${APPDIR}/usr/share/icons/hicolor/256x256/apps" \
    "${APPDIR}/usr/share/metainfo"

if [ -d "${INPUT}" ]; then
    cp -a "${INPUT}/." "${APPDIR}/usr/lib/moltengram-desktop/"
elif [ -f "${INPUT}" ]; then
    tar -xzf "${INPUT}" -C "${WORK_DIR}"
    cp -a "${WORK_DIR}/MoltenGram-Desktop/." "${APPDIR}/usr/lib/moltengram-desktop/"
else
    echo "Error: input not found: ${INPUT}" >&2
    exit 1
fi

cat > "${APPDIR}/AppRun" <<'EOF'
#!/bin/sh
set -eu
HERE="$(dirname "$(readlink -f -- "$0")")"
exec "${HERE}/usr/lib/moltengram-desktop/MoltenGram-Desktop" "$@"
EOF
chmod 0755 "${APPDIR}/AppRun"

ln -sf ../lib/moltengram-desktop/MoltenGram-Desktop "${APPDIR}/usr/bin/moltengram-desktop"

cp "${APPDIR}/usr/lib/moltengram-desktop/MoltenGram-Desktop.png" \
    "${APPDIR}/moltengram-desktop.png"
cp "${APPDIR}/usr/lib/moltengram-desktop/MoltenGram-Desktop.png" \
    "${APPDIR}/usr/share/icons/hicolor/256x256/apps/moltengram-desktop.png"
ln -sf moltengram-desktop.png "${APPDIR}/.DirIcon"

# Strip TryExec so AppImage desktop integrators (e.g. AppImageLauncher) do not
# hide the launcher when moltengram-desktop is absent from host PATH.
grep -v '^TryExec=' "${APPDIR}/usr/lib/moltengram-desktop/moltengram-desktop.desktop" \
    > "${APPDIR}/moltengram-desktop.desktop"
cp "${APPDIR}/moltengram-desktop.desktop" \
    "${APPDIR}/usr/share/applications/moltengram-desktop.desktop"

cp "${SCRIPT_DIR}/io.github.AltSquad.MoltenGramDesktop.appdata.xml" \
    "${APPDIR}/usr/share/metainfo/io.github.AltSquad.MoltenGramDesktop.appdata.xml"

mkdir -p "${OUT_DIR}"
OUT_FILE="${OUT_DIR}/MoltenGram-Desktop-${VERSION}-x86_64.AppImage"
ARCH=x86_64 appimagetool "${APPDIR}" "${OUT_FILE}"
echo "Built AppImage: ${OUT_FILE}"
