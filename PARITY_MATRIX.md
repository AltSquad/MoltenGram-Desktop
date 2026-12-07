# MoltenGram Android → Desktop Feature Parity Matrix

This matrix tracks verified, code-grounded feature parity between **MoltenGram Android** (`AltSquad/MoltenGram`) and **MoltenGram Desktop** (`AltSquad/MoltenGram-Desktop`, base Telegram Desktop `7.4.4`, C++20 / Qt 6).

**Legend:**
- ✅ **Implemented** — Feature is wired end-to-end in UI and runtime on Linux, Windows, and macOS.
- 🟡 **Partial / Desktop-Adapted** — Implemented with documented platform or scope limitations.
- ❌ **Deferred / Android-Only** — Multi-PR planned item or mobile OS hardware API.

---

## 1. Visual Design, Material 3 Expressive, Monet & Liquid Glass

| Feature | Android | Desktop | Desktop Source / Notes |
| --- | :---: | :---: | --- |
| Master UI Style Presets (Classic / MD3 / Liquid Glass / Custom) | ✅ | ✅ | `extera/exd_md3.{h,cpp}` (`UiStylePreset`, `CurrentUiStylePreset`, `ApplyUiStylePreset`, `ShowUiStylePresetBox`), live auto-detection & atomic switching in Appearance |
| 100% Disableable MD3 & Liquid Glass | ✅ | ✅ | `md3_icons`, `md3_switches`, `md3_switches_muted`, `md3_sliders` all gated on `Extera::Md3::Enabled()`; `GlassBubbles::Enabled()` gated on `glass_enabled && glass_messages`; Classic player fallback when MD3 is off |
| Material 3 Expressive Styling Layer | ✅ | 🟡 | `extera/exd_md3.{h,cpp}` — live toggles for switches, muted switches, sliders, grouped cards, rounded chat selection, floating composer, drawer corners, expressive motion (`style::SetMd3*`). Standalone helper painters (`PaintLinearProgressBar`, `PaintCircularProgressIndicator`, `SquirclePath`) are internal/preview utilities |
| Dynamic Monet (9 palettes + Tonal Roles + True AMOLED + Contrast + Live Reapply) | ✅ | ✅ | `extera/exd_md3.{h,cpp}`, `window/themes/window_themes_embedded.cpp` (`TonalSpot`..`Content`, `ApplyMonetThemeRoles`, `monet_true_amoled` pure `#000000` in dark theme with clean reload when disabled, `monet_contrast_level` Standard/Medium/High, custom HEX seed, coalesced live reapply) |
| WCAG Contrast Enforcement | ✅ | ✅ | `extera/exd_md3.cpp` (`RelativeLuminance` `0.1791` threshold, `EnsureWcagAaBody`, `EnsureContrastRatio` `4.5`/`5.8`/`7.0` applied in Monet theme roles & controls) |
| Liquid Glass Blur & Refraction | ✅ | 🟡 | `extera/exd_md3.{h,cpp}`, `extera/molten_avatar_shapes.cpp`, `extera/extera_full_player.cpp` — live backdrop blur/refraction on Full Music Player & chat message bubbles (`glass_messages`); dead `glass_menus`/`glass_dialogs`/`glass_headers` toggles removed (full Qt window/menu backdrop shader deferred) |
| Custom Avatar Shapes (44 shapes per peer type) | ✅ | ✅ | `extera/molten_avatar_shapes.{h,cpp}` (users, bots, groups, channels, self) |
| Custom App Icons | ✅ | ✅ | `extera/extera_app_icon.{h,cpp}` (25 bundled icons in `Telegram/Resources/art/molten_icons/`) |
| Icon Packs | ✅ | 🟡 | `extera/exd_md3.cpp` (`ShowIconPacksBox`) — **2 real icon styles** (Standard Telegram & Material/MD3); distinct Solar/Remix/Halloween SVG icon packs deferred |
| Local Premium Emoji & Custom Emoji Packs | ✅ | 🟡 | `extera/extera_emoji.{h,cpp}` — local premium emoji text conversion works; `.ttf` emoji font packs, animated Noto 60fps renderer (dead `noto_animated_emoji` toggle removed), and non-Premium reaction packs deferred |
| PillStack Status Badges | ✅ | ✅ | `extera/molten_pillstack.{h,cpp}`, `dialogs/dialogs_widget.cpp` — live DC ping, net speed, RAM, proxy, ghost, Open-Meteo weather, CoinGecko/FX rates header pills (not a bottom navigation bar) |
| Floating Composer & Drawer Menu Customization | ✅ | ✅ | `extera/extera_navigation.{h,cpp}`, `extera/exd_md3.cpp` (`FloatingField`) |

## 2. Badges & Community Identity

| Feature | Android | Desktop | Desktop Source / Notes |
| --- | :---: | :---: | --- |
| `AltSquad/MoltenGram-Badges` Open Registry Sync | ✅ | ✅ | `extera/extera_badges.{h,cpp}`, `badges.json` — canonical `pack`/`roles`/`profiles[]` parser (plus legacy fallback), jsDelivr CDN → raw GitHub → GitHub API fallback, `ETag`/`If-None-Match`, 2 MB bounded streaming, `MTPmessages_GetStickerSet("MoltenGram")` `packIndex` resolution, 9 canonical offline seed profiles, atomic `QSaveFile` cache (`tdata/molten_badges.json`) |
| Disable Badges Toggle & Display Mode | ✅ | ✅ | `molten_badges_enabled` toggle & `molten_badges_display_mode` (`After name` / `Before name` / `Both`) in General settings; async Refresh Badges button (`Extera::RefreshBadges` + `Extera::PluginTrust::Refresh()`) |
| All Badge Surfaces & Deep Link | ✅ | ✅ | Profile (`info_profile_badge.cpp`, `info_profile_top_bar.cpp`, incl. verified peers), chat list & peer lists (`ui/unread_badge.{h,cpp}`, `dialogs_inner_widget.{h,cpp}`, `peer_list_box.{h,cpp}`), main drawer (`window_main_menu.{h,cpp}`), message sender names (`history/view/history_view_message.{h,cpp}` with dual-badge hit-test), `tg://exd_badge?id=<id>` (`local_url_handlers.cpp`) |
| Light-Theme Badge Luma Adaptation | ✅ | ✅ | `Extera::PaintBadgeEmoji` in `extera_badges.cpp` (bounded 128-entry LRU cache; preserves live animations on non-white badges) |
| Trusted Plugin Channels & SHA-256 Registry | ✅ | ✅ | `extera/extera_plugin_trust.{h,cpp}`, `trusted_hashes.json` (synced from `AltSquad/MoltenGram-Desktop`, merged with `Extera::TrustedSources()`, bounded 8 MB streaming & atomic cache) |

## 3. Unified MoltenGram Settings, Privacy & Diagnostics

| Feature | Android | Desktop | Desktop Source / Notes |
| --- | :---: | :---: | --- |
| Unified MoltenGram Settings Hub (Deduplicated & Localized) | ✅ | ✅ | `settings/sections/settings_extera.{h,cpp}`, `extera/extera_lang.cpp`, `Telegram/Resources/langs/lang.strings` — 13 subsections, 0 duplicate toggles/button IDs, EN/RU localization |
| Unified Settings Search (incl. Sub-Dialogs) | ✅ | ✅ | `settings_extera.cpp` (`Builder::SearchRegistry` deep-link entries for sub-dialogs + safe core/special toggle dispatch for `translate_button`, `translate_chats`, `ws_proxy` + result deduplication) |
| Settings Cloud Sync, Secret-Safe Export & Android Import | ✅ | ✅ | `extera/exd_settings_sync.cpp`, `extera/extera_config.{h,cpp}` (`exportJson(bool includeSecrets = false)` defaults to stripping 10 secret/token keys; optional opt-in toggle; exports `moltengram-settings.json`; imports Desktop JSON & Android `.exteraless.json` with 23 mapped keys) |
| Companion Bot Profile Sync & Free Profile Appearance | ✅ | ✅ | `extera/molten_bot_sync.{h,cpp}`, `extera/molten_profile_metadata.{h,cpp}` |
| Ghost Mode & Anti-Recall (Master-Gated) | ✅ | ✅ | `extera/extera_config.{h,cpp}`, `data/data_{session,histories,peer,peer_values}.cpp`, `history/history_item.cpp`, `core/application.cpp` — `ayu_features` master toggle gates Ghost Mode, `SaveDeleted`, `ayu_edit_history`, `ayu_save_bots`, and `ayu_bypass_protection`; bounded 4s + `maxMsgId` ghost-read allowlist |
| Streamer Mode | ✅ | ✅ | `extera/extera_streamer.{h,cpp}` (per-peer-type masking, presets, synchronized Windows global hotkey thread) |
| Crash PII Sanitizer, POSIX Crash Logger & `@moltengrambot` | ✅ | ✅ | `extera/molten_crash_sanitizer.{h,cpp}`, `core/crash_report_window.{h,cpp}`, `extera/extera_config.cpp`, `main/main_domain.cpp` — upstream `tdesktop.com` uploads removed; 15-regex PII/secret redaction gated by `crash_auto_sanitize`; async-signal-safe POSIX `backtrace` dump logger on Linux/macOS + MiniDump on Windows; Copy Sanitized & Send to `@moltengrambot` |
| Device & Session Spoofing | ✅ | ✅ | `extera/molten_device_spoof.{h,cpp}`, `mtproto/session_private.cpp`, `api/api_authorizations.cpp` |

## 4. Updates, CI & Cross-OS Distribution

| Feature | Android | Desktop | Desktop Source / Notes |
| --- | :---: | :---: | --- |
| Streaming OTA GitHub Releases Checker (Stable & Canary/Beta) | ✅ | ✅ | `extera/extera_update.{h,cpp}`, `extera/exd_update_box.cpp` (`AltSquad/MoltenGram-Desktop`, streaming `readyRead` download to `QSaveFile`, incremental SHA-256 verification, semver/prerelease comparison) |
| System-Managed Package Guard (AUR/Flatpak/deb/rpm/Homebrew) | N/A | ✅ | `extera_update.cpp` avoids clobbering package-manager installs and reports portable `.tar.gz` / Homebrew hints |
| In-App Changelog Viewer + Translation | ✅ | ✅ | `extera/extera_changelog.cpp`, `extera/exd_update_box.cpp` |
| Cross-OS GitHub Actions CI & Packaging | N/A | ✅ | `.github/workflows/{linux,windows,macos}-build.yml`, `update-aur.yml` (`workflow_run`-triggered, pinned AUR Ed25519 host key), Windows `cached_libs` ENOSPC fix & embedded Python plugin deps; `packaging/{aur,appimage,deb,flatpak,homebrew,rpm,winget}/`, `install.sh` (all aligned to `AltSquad/MoltenGram-Desktop`; release checksums pending first `v7.4.4+` stable tag) |

## 5. Chats, Media, Audio & Power Features

| Feature | Android | Desktop | Desktop Source / Notes |
| --- | :---: | :---: | --- |
| MD3 Media Carousel for Albums | ✅ | ✅ | `extera/molten_media_carousel.{h,cpp}`, `history/view/media/history_view_media_grouped.{h,cpp}`, `history_view_{gif,photo}.cpp`, `history_view_message.cpp` — persistent cached links, smooth 220ms cubic snap, discrete wheel + pixel trackpad/touch horizontal scroll, antialiased viewport/card clip, autoplay & corner badge inset, selection count pill, bounded 256-entry LRU index memory, RTL mirroring |
| Full-Screen Media Player, Mini-Player & Local Playlists | ✅ | ✅ | `extera/extera_full_player.{h,cpp}`, `media/player/media_player_widget.cpp`, `extera/molten_playlists.{h,cpp}`, `extera/molten_nowplaying.{h,cpp}` (user-supplied Last.fm API key/secret; hardcoded secrets removed) |
| Customizable Video & Mini-Player Seekbars (Default / MD3 / Wavy) | ✅ | ✅ | `extera/exd_md3.{h,cpp}`, `media/view/media_view_playback_controls.{h,cpp}`, `media/player/media_player_widget.cpp` (`video_seekbar_mode`, `video_wave_amplitude`, `video_wave_speed`, `video_seekbar_thickness`, `video_seekbar_indicator`) |
| Unified Double-Tap Actions & Deleted Reply Quotes | ✅ | ✅ | `extera/molten_chat_extras.{h,cpp}`, `history/history_inner_widget.cpp`, `history/view/history_view_list_widget.cpp`, `history/view/history_view_reply.cpp` — single 8-action engine across main chats & threads/topics, account-partitioned O(1) LRU atomic `QSaveFile` quote store |
| Message Delete Animations (Off / MD3 Spring / Dissolve) | ✅ | ✅ | `extera/molten_chat_extras.{h,cpp}`, `history_inner_widget.cpp`, `history_view_list_widget.cpp` (power-saving & batch-count guarded) |
| Song Recognition (Shazam + AudD) | ✅ | ✅ | `extera/molten_songrec.{h,cpp}` |
| Voice Changer & Pitch Shifter | ✅ | ✅ | `extera/molten_voice_changer.{h,cpp}`, `history/view/controls/history_view_voice_record_bar.cpp` |
| URL Cleaner & `tg://color` Links | ✅ | 🟡 | `extera/molten_url_cleaner.{h,cpp}`, `core/click_handler_types.cpp` — UTM/tracker stripping wired; `tg://color` click handler is gated on `colored_text` (inline colored text painting deferred) |
| Custom Slash / Prefix Commands | ✅ | ✅ | `extera/molten_custom_commands.{h,cpp}`, `chat_helpers/field_autocomplete.cpp` (includes configurable comma-separated prefixes editor) |
| QR Code Generator | ✅ | 🟡 | `extera/molten_qr.{h,cpp}` — **generator only** (6 dot styles, `qr_md3_card`, `qr_molten_logo`); QR image/camera reader deferred |
| Built-in PDF Viewer | ✅ | 🟡 | `extera/extera_pdf_viewer.{h,cpp}` — **Windows-only** (WinRT `Windows.Data.Pdf`); Linux & macOS delegate to `File::Launch(path)` |
| Round Video Tools | ✅ | ✅ | `extera/extera_round_video.{h,cpp}` (FFmpeg cross-platform) |
| Channel Feed & Cross-Send | ✅ | ✅ | `extera/extera_feed.{h,cpp}` (categories, `feed_subscriptions_only`, `feed_hide_avatars`), `extera/extera_cross_send.{h,cpp}` |
| AI Chat Assistant & Voice Transcription | ✅ | ✅ | `extera/extera_ai_chat.{h,cpp}`, `extera/exd_ai_chat_section.{h,cpp}`, `api/api_transcribes.cpp` |
| Python Plugin Engine, Guard, Sandbox, WebView & Porter | ✅ | ✅ | `extera/extera_plugins*.cpp`, `extera/exd_plugin_{guard,porter,webview}.cpp`, `extera/python/*` — two-layer Python `exd_sandbox.py` + C++ `exd_plugin_guard.cpp` sandbox, default-OFF `0/7` permissions, `threading.Thread` context inheritance, import-lock UI deadlock guard, O(1) `sys.addaudithook` fast-path, relevance-ranked plugin search, Python 3.11–3.14 compatibility, Zip-Slip/SHA-256 wheel validation, isolated per-plugin webview storage, bounded `ParseNpy` & streaming guard model downloads, joinable watchdog (`72/72` live `0/7` audit plugin checks passing) |
| Built-in TG WS Proxy | ✅ | ✅ | `extera/extera_ws_proxy.{h,cpp}`, `extera/tgws/` (bundled on Windows/macOS/Linux; secret passed via `EXD_TGWS_SECRET` env var) |
| Download / Upload Boost & Inline Math | ✅ | ✅ | `storage/{download_manager_mtproto,file_upload}.cpp`, `extera/extera_utils.cpp` (basic `=` evaluation; currency/unit/time conversions deferred) |
| Local Premium Limits (up to 100 accounts) | ✅ | ✅ | `main/main_domain.h` (`kMaxAccounts = 100`), `data/data_user.cpp` |

## 6. Deferred Multi-PR & Android-Only Features

| Feature | Android | Desktop | Reason / Status |
| --- | :---: | :---: | --- |
| Cross-Platform Built-in PDF Viewer (Linux/macOS) | ✅ | ❌ | Multi-PR: requires PDFium / Poppler / QtPdf dependency |
| QR Code Reader / Decoder | ✅ | ❌ | Multi-PR: requires `ZXing-cpp` / `quirc` dependency |
| Distinct Solar / Remix / Halloween SVG Icon Packs | ✅ | ❌ | Multi-PR: requires vector asset authoring & pack loader |
| Custom `.ttf` Emoji Font Packs & Noto 60fps Renderer | ✅ | ❌ | Multi-PR: requires emoji atlas replacement |
| Full Qt Window/Menu Liquid Glass Backdrop Shaders | ✅ | ❌ | Multi-PR: OS compositor/RHI integration required |
| Built-in Tor Proxy & Offline Vosk STT | ✅ | ❌ | Multi-PR: large native binaries / model managers |
| `.molten` Zip Backup Archive & `AyuDatabaseImport` SQLite | ✅ | ❌ | Multi-PR: flat/sectioned `.exteraless.json` already supported |
| Extra Translators (DeepL, Yandex, Baidu, LLM), Text Send Animations, 3D Cylinder Scroll | ✅ | ❌ | Multi-PR deferred enhancements |
| CameraX / Multi-Lens Camera / `MoltenHaptics` / Nothing Glyph / Shizuku / `MoltenHook` | ✅ | ❌ | Android-only OS / hardware APIs |
| Android Auto / Wear OS / Home Screen Widgets / Predictive Back / `FLAG_SECURE` | ✅ | ❌ | Mobile-only integrations |
