%global debug_package %{nil}
%global __brp_strip %{nil}
%global __brp_strip_comment_note %{nil}
%global __brp_strip_static_archive %{nil}
%global __brp_python_bytecompile %{nil}
%global __brp_mangle_shebangs %{nil}

Name:           moltengram-desktop
# NOTE: v7.4.4 is a pending stable release template matching Telegram/build/version
# (currently only tag v7.4.4.1 and prerelease 'canary' exist on GitHub).
Version:        7.4.4
Release:        1%{?dist}
Summary:        Material 3 Expressive Telegram Desktop client
License:        GPL-3.0-or-later
URL:            https://github.com/AltSquad/MoltenGram-Desktop
Source0:        %{url}/releases/download/v%{version}/MoltenGram-Desktop-linux-x64.%{version}.tar.gz

ExclusiveArch:  x86_64
AutoReqProv:    no

Requires:       glibc
Requires:       fontconfig
Requires:       hicolor-icon-theme
Requires:       xdg-utils
%if 0%{?suse_version}
Requires:       libglib-2_0-0
Requires:       libdbus-1-3
Requires:       libfreetype6
Requires:       libX11-6
Requires:       libxcb1
Requires:       libxkbcommon0
Requires:       libxkbcommon-x11-0
Requires:       libwayland-client0
%else
Requires:       glib2
Requires:       dbus-libs
Requires:       freetype
Requires:       libX11
Requires:       libxcb
Requires:       libxkbcommon
Requires:       libxkbcommon-x11
Requires:       wayland-libs-client
%endif

%description
MoltenGram Desktop is an open-source Telegram Desktop client enhanced with
Material 3 Expressive styling, dynamic Monet color palettes, Liquid Glass
effects, AltSquad MoltenGram Badges, a Python plugin engine, enhanced
media/audio tools, and built-in TG WS Proxy.

%prep
%setup -q -n MoltenGram-Desktop

%build
# Precompiled binary release tarball; no compilation required.

%install
install -d %{buildroot}/opt/moltengram-desktop
cp -a . %{buildroot}/opt/moltengram-desktop/

chmod 0755 \
    %{buildroot}/opt/moltengram-desktop/MoltenGram-Desktop \
    %{buildroot}/opt/moltengram-desktop/MoltenGram-Desktop-bin

install -d %{buildroot}%{_bindir}
ln -sf /opt/moltengram-desktop/MoltenGram-Desktop \
    %{buildroot}%{_bindir}/moltengram-desktop

install -Dm644 moltengram-desktop.desktop \
    %{buildroot}%{_datadir}/applications/moltengram-desktop.desktop

install -Dm644 MoltenGram-Desktop.png \
    %{buildroot}%{_datadir}/icons/hicolor/256x256/apps/moltengram-desktop.png

install -d %{buildroot}%{_datadir}/mime/packages
cat > %{buildroot}%{_datadir}/mime/packages/moltengram-plugin.xml <<'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<mime-info xmlns="http://www.freedesktop.org/standards/shared-mime-info">
  <mime-type type="application/x-moltengram-plugin">
    <comment>MoltenGram Desktop plugin</comment>
    <glob pattern="*.plugin"/>
  </mime-type>
</mime-info>
EOF

%post
/usr/bin/update-desktop-database -q %{_datadir}/applications >/dev/null 2>&1 || :
/usr/bin/update-mime-database %{_datadir}/mime >/dev/null 2>&1 || :
/usr/bin/gtk-update-icon-cache -q -t -f %{_datadir}/icons/hicolor >/dev/null 2>&1 || :

%postun
/usr/bin/update-desktop-database -q %{_datadir}/applications >/dev/null 2>&1 || :
/usr/bin/update-mime-database %{_datadir}/mime >/dev/null 2>&1 || :
/usr/bin/gtk-update-icon-cache -q -t -f %{_datadir}/icons/hicolor >/dev/null 2>&1 || :

%files
/opt/moltengram-desktop
%{_bindir}/moltengram-desktop
%{_datadir}/applications/moltengram-desktop.desktop
%{_datadir}/icons/hicolor/256x256/apps/moltengram-desktop.png
%{_datadir}/mime/packages/moltengram-plugin.xml

%changelog
* Mon Dec 07 2026 MoltenGram Team <maintainers@moltengram.dev> - 7.4.4-1
- Initial cross-OS RPM package for MoltenGram Desktop 7.4.4 (AltSquad repo, BRP guards, openSUSE deps)
