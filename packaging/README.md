# MoltenGram Desktop — Cross-OS Packaging & Installation Guide

This directory contains native packaging definitions and helper scripts for installing **MoltenGram Desktop** on Arch-based Linux, Debian/Ubuntu, Fedora/RHEL/openSUSE, universal Linux (AppImage & Flatpak), Windows (Winget), and macOS (Homebrew).

---

## 1. Arch Linux & Arch-Based Distros (EndeavourOS, CachyOS, Manjaro, Garuda)

### Precompiled Binary (`moltengram-desktop-bin`) — Recommended

Using an AUR helper (`yay` or `paru`):

```bash
yay -S moltengram-desktop-bin
# or
paru -S moltengram-desktop-bin
```

Build locally from this repository:

```bash
cd packaging/aur/moltengram-desktop-bin
makepkg -si
```

### Build from Latest Git (`moltengram-desktop-git`)

```bash
cd packaging/aur/moltengram-desktop-git
# Optional: export TDESKTOP_API_ID=... TDESKTOP_API_HASH=...
makepkg -si
```

> **AUR Auto-Update:** `.github/workflows/update-aur.yml` automatically updates `packaging/aur/moltengram-desktop-bin/PKGBUILD` and `.SRCINFO` with the release SHA-256 on every GitHub Release, and pushes to AUR when `AUR_SSH_PRIVATE_KEY` is configured.

---

## 2. Universal Linux (AppImage, Flatpak, Quick Installer)

### Quick One-Line Installer (Linux & macOS)

```bash
curl -fsSL https://raw.githubusercontent.com/MoltenSt4r/MoltenGram-Desktop/main/install.sh | sh
```

### AppImage

Build from a published Linux tarball:

```bash
chmod +x packaging/appimage/build-appimage.sh
./packaging/appimage/build-appimage.sh MoltenGram-Desktop-linux-x64.7.4.4.tar.gz 7.4.4
chmod +x MoltenGram-Desktop-7.4.4-x86_64.AppImage
./MoltenGram-Desktop-7.4.4-x86_64.AppImage
```

### Flatpak

```bash
flatpak-builder --user --install --force-clean build-dir \
  packaging/flatpak/io.github.MoltenSt4r.MoltenGramDesktop.yml
flatpak run io.github.MoltenSt4r.MoltenGramDesktop
```

*(Update `sha256` in `packaging/flatpak/io.github.MoltenSt4r.MoltenGramDesktop.yml` to match the release tarball before building.)*

---

## 3. Debian / Ubuntu / Linux Mint / Pop!_OS (`.deb`)

```bash
chmod +x packaging/deb/build-deb.sh
./packaging/deb/build-deb.sh MoltenGram-Desktop-linux-x64.7.4.4.tar.gz 7.4.4
sudo apt install ./moltengram-desktop_7.4.4_amd64.deb
```

---

## 4. Fedora / RHEL / Rocky / openSUSE (`.rpm`)

```bash
mkdir -p ~/rpmbuild/{SOURCES,SPECS}
cp MoltenGram-Desktop-linux-x64.7.4.4.tar.gz ~/rpmbuild/SOURCES/
cp packaging/rpm/moltengram-desktop.spec ~/rpmbuild/SPECS/
rpmbuild -bb ~/rpmbuild/SPECS/moltengram-desktop.spec
sudo dnf install ~/rpmbuild/RPMS/x86_64/moltengram-desktop-7.4.4-1.*.x86_64.rpm
```

---

## 5. Windows (Winget & Inno Setup)

Once submitted to `microsoft/winget-pkgs` (manifests in `packaging/winget/`):

```powershell
winget install MoltenSt4r.MoltenGramDesktop
```

Or validate/install locally using the manifests:

```powershell
winget validate --manifest packaging\winget
```

*(Replace the placeholder `InstallerSha256` in `packaging/winget/MoltenSt4r.MoltenGramDesktop.installer.yaml` with the SHA-256 of `MoltenGram-Desktop-setup-x64.<version>.exe` before submitting to `winget-pkgs`.)*

---

## 6. macOS (Homebrew Cask)

Install directly from the Cask definition in `packaging/homebrew/Casks/moltengram-desktop.rb`:

```bash
brew install --cask packaging/homebrew/Casks/moltengram-desktop.rb
```

Supports both Apple Silicon (`arm64`) and Intel (`x64`) Macs automatically.
