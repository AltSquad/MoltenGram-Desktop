# MoltenGram Desktop — Cross-OS Packaging & Installation Guide

This directory contains native packaging definitions and helper scripts for installing **MoltenGram Desktop** (`AltSquad/MoltenGram-Desktop`) on Arch-based Linux, Debian/Ubuntu, Fedora/RHEL/openSUSE, universal Linux (AppImage & Flatpak), Windows (Winget), and macOS (Homebrew).

> **Release Tag & Checksum Status:** Manifest versions currently use `7.4.4` as templates matching `Telegram/build/version` (`AppVersionStr`). Tag `v7.4.4` is **not** published yet — the latest repository tag is `v7.4.4.1`, and the only published GitHub Release is the **`canary`** prerelease. Before submitting binary manifests (AUR `-bin`, Flatpak, Winget, Homebrew) to upstream registries, publish a stable release tag and replace the placeholder SHA-256 checksums (`SKIP` / `REPLACE_WITH_RELEASE_TARBALL_SHA256` / `0000...` / `:no_check`).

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

Installs cleanly under `/opt/moltengram-desktop` with `/usr/bin/moltengram-desktop` symlink and bundled `python/{extera,tgws}` scripts so it coexists with Arch's official `telegram-desktop` package.

```bash
cd packaging/aur/moltengram-desktop-git
# Optional: export TDESKTOP_API_ID=... TDESKTOP_API_HASH=...
makepkg -si
```

> **AUR Auto-Update:** `.github/workflows/update-aur.yml` runs automatically via `workflow_run` after the `Linux build` workflow succeeds on a stable GitHub Release (skipping prereleases like `canary` unless manually dispatched). It updates `packaging/aur/moltengram-desktop-bin/PKGBUILD` and `.SRCINFO` with the release tarball's SHA-256, commits the update back to `main`, and pushes to AUR when `AUR_SSH_PRIVATE_KEY` is configured.

---

## 2. Universal Linux (AppImage, Flatpak, Quick Installer)

### Quick One-Line Installer (Linux & macOS)

Installs the latest stable GitHub Release, or automatically falls back to the `canary` prerelease when no stable release is published yet:

```bash
curl -fsSL https://raw.githubusercontent.com/AltSquad/MoltenGram-Desktop/main/install.sh | sh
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
  packaging/flatpak/io.github.AltSquad.MoltenGramDesktop.yml
flatpak run io.github.AltSquad.MoltenGramDesktop
```

*(Update the release URL tag and `sha256` in `packaging/flatpak/io.github.AltSquad.MoltenGramDesktop.yml` to match a published release tarball before building.)*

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
winget install AltSquad.MoltenGramDesktop
```

Or validate/install locally using the manifests:

```powershell
winget validate --manifest packaging\winget
```

*(Update the release URL tag and replace the placeholder `InstallerSha256` in `packaging/winget/AltSquad.MoltenGramDesktop.installer.yaml` with the SHA-256 of `MoltenGram-Desktop-setup-x64.<version>.exe` before submitting to `winget-pkgs`.)*

---

## 6. macOS (Homebrew Cask)

Install directly from the Cask definition in `packaging/homebrew/Casks/moltengram-desktop.rb`:

```bash
brew install --cask packaging/homebrew/Casks/moltengram-desktop.rb
```

Supports both Apple Silicon (`arm64`) and Intel (`x64`) Macs automatically. Replace `:no_check` with real SHA-256 checksums once a stable DMG release is published.
