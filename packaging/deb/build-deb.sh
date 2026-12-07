#!/usr/bin/env bash
set -euo pipefail

# Build a Debian/Ubuntu .deb package from a MoltenGram-Desktop Linux release tarball
# or an unpacked MoltenGram-Desktop directory.
#
# Usage:
#   ./packaging/deb/build-deb.sh <tarball-or-dir> [version] [output-dir]

if [ "$#" -lt 1 ]; then
    echo "Usage: $0 <MoltenGram-Desktop-linux-x64.VERSION.tar.gz|unpacked-dir> [version] [output-dir]" >&2
    exit 1
fi

INPUT="$1"
VERSION="${2:-7.4.4}"
OUT_DIR="${3:-$(pwd)}"

if ! command -v dpkg-deb >/dev/null 2>&1; then
    echo "Error: dpkg-deb not found in PATH." >&2
    exit 1
fi

WORK_DIR="$(mktemp -d)"
trap 'rm -rf "${WORK_DIR}"' EXIT

STAGE="${WORK_DIR}/moltengram-desktop_${VERSION}_amd64"
mkdir -p \
    "${STAGE}/DEBIAN" \
    "${STAGE}/opt/moltengram-desktop" \
    "${STAGE}/usr/bin" \
    "${STAGE}/usr/share/applications" \
    "${STAGE}/usr/share/icons/hicolor/256x256/apps" \
    "${STAGE}/usr/share/mime/packages"

if [ -d "${INPUT}" ]; then
    cp -a "${INPUT}/." "${STAGE}/opt/moltengram-desktop/"
elif [ -f "${INPUT}" ]; then
    tar -xzf "${INPUT}" -C "${WORK_DIR}"
    cp -a "${WORK_DIR}/MoltenGram-Desktop/." "${STAGE}/opt/moltengram-desktop/"
else
    echo "Error: input not found: ${INPUT}" >&2
    exit 1
fi

chmod 0755 \
    "${STAGE}/opt/moltengram-desktop/MoltenGram-Desktop" \
    "${STAGE}/opt/moltengram-desktop/MoltenGram-Desktop-bin"

ln -sf /opt/moltengram-desktop/MoltenGram-Desktop \
    "${STAGE}/usr/bin/moltengram-desktop"

install -Dm644 "${STAGE}/opt/moltengram-desktop/moltengram-desktop.desktop" \
    "${STAGE}/usr/share/applications/moltengram-desktop.desktop"

install -Dm644 "${STAGE}/opt/moltengram-desktop/MoltenGram-Desktop.png" \
    "${STAGE}/usr/share/icons/hicolor/256x256/apps/moltengram-desktop.png"

cat > "${STAGE}/usr/share/mime/packages/moltengram-plugin.xml" <<'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<mime-info xmlns="http://www.freedesktop.org/standards/shared-mime-info">
  <mime-type type="application/x-moltengram-plugin">
    <comment>MoltenGram Desktop plugin</comment>
    <glob pattern="*.plugin"/>
  </mime-type>
</mime-info>
EOF

INSTALLED_SIZE="$(du -sk "${STAGE}/opt" "${STAGE}/usr" | awk '{s+=$1} END {print s}')"

cat > "${STAGE}/DEBIAN/control" <<EOF
Package: moltengram-desktop
Version: ${VERSION}
Section: net
Priority: optional
Architecture: amd64
Installed-Size: ${INSTALLED_SIZE}
Depends: libc6, libglib2.0-0t64 | libglib2.0-0, libdbus-1-3, libfontconfig1, libfreetype6, libx11-6, libxcb1, libxkbcommon0, libxkbcommon-x11-0, libwayland-client0, xdg-utils
Recommends: libgtk-3-0t64 | libgtk-3-0, xdg-desktop-portal
Maintainer: MoltenGram Team <maintainers@moltengram.dev>
Homepage: https://github.com/AltSquad/MoltenGram-Desktop
Description: Material 3 Expressive Telegram Desktop client
 MoltenGram Desktop is a feature-rich Telegram Desktop client with
 Material 3 Expressive styling, dynamic Monet themes, MoltenGram Badges,
 Python plugin engine, enhanced media/audio tools, and TG WS Proxy.
EOF

cat > "${STAGE}/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database -q /usr/share/applications || true
fi
if command -v update-mime-database >/dev/null 2>&1; then
    update-mime-database /usr/share/mime >/dev/null 2>&1 || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor || true
fi
EOF
chmod 0755 "${STAGE}/DEBIAN/postinst"

cat > "${STAGE}/DEBIAN/postrm" <<'EOF'
#!/bin/sh
set -e
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database -q /usr/share/applications || true
fi
if command -v update-mime-database >/dev/null 2>&1; then
    update-mime-database /usr/share/mime >/dev/null 2>&1 || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor || true
fi
EOF
chmod 0755 "${STAGE}/DEBIAN/postrm"

mkdir -p "${OUT_DIR}"
OUT_FILE="${OUT_DIR}/moltengram-desktop_${VERSION}_amd64.deb"
dpkg-deb --root-owner-group --build "${STAGE}" "${OUT_FILE}"
echo "Built Debian package: ${OUT_FILE}"
