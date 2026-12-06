%global debug_package %{nil}
%global __brp_strip %{nil}
%global __brp_strip_comment_note %{nil}
%global __brp_strip_static_archive %{nil}

Name:           moltengram-desktop
Version:        7.4.4
Release:        1%{?dist}
Summary:        Material 3 Expressive Telegram Desktop client
License:        GPL-3.0-or-later
URL:            https://github.com/MoltenSt4r/MoltenGram-Desktop
Source0:        %{url}/releases/download/v%{version}/MoltenGram-Desktop-linux-x64.%{version}.tar.gz

ExclusiveArch:  x86_64
AutoReqProv:    no

Requires:       glibc
Requires:       glib2
Requires:       dbus-libs
Requires:       fontconfig
Requires:       freetype
Requires:       hicolor-icon-theme
Requires:       libX11
Requires:       libxcb
Requires:       libxkbcommon
Requires:       libxkbcommon-x11
Requires:       wayland-libs-client
Requires:       xdg-utils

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

%files
/opt/moltengram-desktop
%{_bindir}/moltengram-desktop
%{_datadir}/applications/moltengram-desktop.desktop
%{_datadir}/icons/hicolor/256x256/apps/moltengram-desktop.png
%{_datadir}/mime/packages/moltengram-plugin.xml

%changelog
* Sun Dec 06 2026 MoltenGram Team <https://github.com/MoltenSt4r/MoltenGram-Desktop> - 7.4.4-1
- Initial cross-OS RPM package for MoltenGram Desktop 7.4.4
