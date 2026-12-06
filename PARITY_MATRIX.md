# MoltenGram Android → Desktop Feature Parity Matrix

This matrix tracks feature parity between **MoltenGram Android** (`AltSquad/MoltenGram`) and **MoltenGram Desktop** (`MoltenSt4r/MoltenGram-Desktop`, base Telegram Desktop `7.4.4`, C++20 / Qt 6).

**Legend:**
- ✅ **Implemented** — Feature is present and integrated in Desktop.
- 🟡 **Partial / Desktop-Adapted** — Feature exists with platform-appropriate adaptations or minor gaps.
- ❌ **Android-Only / Planned** — Not yet implemented or specific to mobile OS APIs.

---

## 1. Visual Design & Material 3 Expressive

| Feature | Android | Desktop | Desktop Source / Notes |
| --- | :---: | :---: | --- |
| Material 3 Expressive Styling Layer | ✅ | ✅ | `Telegram/SourceFiles/extera/exd_md3.h`, `exd_md3.cpp` (ShapeScale, G2 SquirclePath, SurfaceTokens, StateLayer, Switch/Slider/Progress specs) |
| Dynamic Monet Color Schemes (9 palettes) | ✅ | ✅ | `exd_md3.cpp` (`TonalSpot`, `Neutral`, `Vibrant`, `Expressive`, `Rainbow`, `FruitSalad`, `Monochrome`, `Fidelity`, `Content`) |
| WCAG AA Contrast Enforcement | ✅ | ✅ | `exd_md3.cpp` (`RelativeLuminance`, `ContrastRatio`, `EnsureWcagAaBody`, `EnsureWcagAaLarge`) |
| Liquid Glass Blur & Refraction | ✅ | ✅ | `exd_md3.cpp` (`LiquidGlassStyle`, `BlurBackdrop`, `PaintLiquidGlass`) |
| Custom Avatar Shapes | ✅ | ✅ | `molten_avatar_shapes.h`, `molten_avatar_shapes.cpp` |
| Custom App Icons & Icon Packs | ✅ | ✅ | `extera_app_icon.cpp`, `exd_md3.cpp` (`ShowIconPacksBox`) |
| Custom Emoji Packs | ✅ | ✅ | `extera_emoji.h`, `extera_emoji.cpp` |
| PillStack Navigation / Floating Composer | ✅ | ✅ | `molten_pillstack.h`, `molten_pillstack.cpp`, `extera_navigation.cpp` |

## 2. Badges & Community Identity

| Feature | Android | Desktop | Desktop Source / Notes |
| --- | :---: | :---: | --- |
| `AltSquad/MoltenGram-Badges` Remote Sync | ✅ | ✅ | `extera_badges.h`, `extera_badges.cpp` (primary: `AltSquad/MoltenGram-Badges`, fallback: `MoltenSt4r/MoltenGram-Desktop`, local `tdata/molten_badges.json` cache) |
| Dual Badges & Custom Badge Text | ✅ | ✅ | `info/profile/info_profile_badge.cpp`, `info_profile_top_bar.cpp`, `settings_extera.cpp` |
| Light-Theme Badge Luma Adaptation | ✅ | ✅ | `Extera::PaintBadgeEmoji` in `extera_badges.cpp` |
| Trusted Plugin Channels & SHA-256 Registry | ✅ | ✅ | `extera_plugin_trust.h`, `extera_plugin_trust.cpp`, `trusted_hashes.json` |

## 3. Unified MoltenGram Settings

| Feature | Android | Desktop | Desktop Source / Notes |
| --- | :---: | :---: | --- |
| Unified MoltenGram Settings Hub | ✅ | ✅ | `Telegram/SourceFiles/settings/sections/settings_extera.h`, `settings_extera.cpp` |
| Categorized Subsections (General, Appearance, Chats, Plugins, Navigation, AI Chat, Privacy, Network, Updates, Support, Other) | ✅ | ✅ | `ExteraGeneralId` .. `ExteraSupportId` registered in `settings_extera.cpp` |
| Settings Cloud / Bot Sync & Export | ✅ | ✅ | `exd_settings_sync.cpp`, `molten_bot_sync.cpp` |
| Streamer Mode | ✅ | ✅ | `extera_streamer.h`, `extera_streamer.cpp` |

## 4. Updates & Cross-OS Distribution

| Feature | Android | Desktop | Desktop Source / Notes |
| --- | :---: | :---: | --- |
| OTA GitHub Releases Checker (Stable & Beta) | ✅ | ✅ | `extera_update.h`, `extera_update.cpp`, `exd_update_box.cpp` |
| SHA-256 Digest Verification | ✅ | ✅ | Verified before executing Windows `.exe`, Linux `.AppImage`, or opening macOS `.dmg` |
| System-Managed Package Guard (AUR/Flatpak/deb/rpm) | N/A | ✅ | `IsSystemManagedLinux()` in `extera_update.cpp` avoids clobbering `/usr`, `/opt`, `/app` installs |
| In-App Changelog Viewer + Translation | ✅ | ✅ | `extera_changelog.cpp`, `exd_update_box.cpp` |
| Native OS Packaging (AUR, AppImage, Flatpak, deb, rpm, Winget, Homebrew) | N/A | ✅ | `packaging/` + `.github/workflows/update-aur.yml` |

## 5. Chats, Media, Audio & Power Features

| Feature | Android | Desktop | Desktop Source / Notes |
| --- | :---: | :---: | --- |
| Full-Screen Media Player & Playlists | ✅ | ✅ | `extera_full_player.cpp`, `molten_playlists.cpp`, `molten_nowplaying.cpp` |
| Media Carousel | ✅ | ✅ | `molten_media_carousel.h`, `molten_media_carousel.cpp` |
| Song Recognition (Shazam-like) | ✅ | ✅ | `molten_songrec.h`, `molten_songrec.cpp` |
| Voice Changer | ✅ | ✅ | `molten_voice_changer.h`, `molten_voice_changer.cpp` |
| URL Cleaner & Tracking Parameter Stripping | ✅ | ✅ | `molten_url_cleaner.h`, `molten_url_cleaner.cpp` |
| Custom Slash Commands | ✅ | ✅ | `molten_custom_commands.h`, `molten_custom_commands.cpp` |
| Profile Metadata & Extended Info | ✅ | ✅ | `molten_profile_metadata.h`, `molten_profile_metadata.cpp` |
| QR Code Generator & Reader | ✅ | ✅ | `molten_qr.h`, `molten_qr.cpp` |
| Built-in PDF Viewer | ✅ | ✅ | `extera_pdf_viewer.h`, `extera_pdf_viewer.cpp` |
| Round Video Tools | ✅ | ✅ | `extera_round_video.h`, `extera_round_video.cpp` |
| Chat Feed & Cross-Send | ✅ | ✅ | `extera_feed.cpp`, `extera_cross_send.cpp` |
| AI Chat Assistant | ✅ | ✅ | `extera_ai_chat.cpp`, `exd_ai_chat_section.cpp` |
| Python Plugin Engine + Guard + WebView + Porter | ✅ | ✅ | `extera_plugins.cpp`, `extera_plugins_ui.cpp`, `exd_plugin_guard.cpp`, `exd_plugin_porter.cpp`, `exd_plugin_webview.cpp` |
| Built-in TG WS Proxy | ✅ | ✅ | `extera_ws_proxy.cpp`, `Telegram/SourceFiles/extera/tgws/` |
| Device Spoofing | ✅ | ✅ | `molten_device_spoof.h`, `molten_device_spoof.cpp` |
| CameraX / Mobile Biometric Hardware APIs | ✅ | ❌ | Android-specific hardware APIs (Desktop uses OS keychain / webcam via Qt/WebRTC) |
| Android Auto / Wear OS / Home Screen Widgets | ✅ | ❌ | Mobile-only integrations |
