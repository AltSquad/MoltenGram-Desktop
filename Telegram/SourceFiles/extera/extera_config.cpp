#include "extera/extera_config.h"

#include <QtCore/QJsonDocument>

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>
#include <QtCore/QFile>
#include <QtCore/QSaveFile>
#include <QtCore/QDir>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <DbgHelp.h>
#elif defined(__linux__) || defined(__APPLE__)
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <unistd.h>
#if __has_include(<execinfo.h>)
#include <execinfo.h>
#define MOLTEN_HAS_EXECINFO 1
#endif
#endif
#include <rpl/combine.h>

namespace Extera {
namespace {

constexpr auto kSaveDelay = crl::time(1000);

[[nodiscard]] const QJsonObject &Defaults() {
	static const auto result = QJsonObject{
		{ u"translate_provider"_q, 0 },
		{ u"translate_target"_q, QString() },
		{ u"translate_follow_app"_q, false },
		{ u"translate_skip"_q, QString() },
		{ u"disable_number_rounding"_q, false },
		{ u"time_with_seconds"_q, true },
		{ u"filter_zalgo"_q, true },
		{ u"download_boost"_q, 0 },
		{ u"upload_boost"_q, false },
		{ u"relative_last_seen"_q, false },
		{ u"hide_phone"_q, true },
		{ u"hide_phone_mode"_q, 0 },
		{ u"ayu_features"_q, true },
		{ u"ayu_ghost"_q, false },
		{ u"ayu_ghost_read"_q, true },
		{ u"ayu_ghost_stories"_q, true },
		{ u"ayu_ghost_online"_q, true },
		{ u"ayu_ghost_typing"_q, true },
		{ u"ayu_ghost_offline"_q, true },
		{ u"ayu_ghost_read_after"_q, true },
		{ u"ayu_save_deleted"_q, true },
		{ u"ghost_read"_q, false },
		{ u"ghost_stories"_q, false },
		{ u"ghost_online"_q, false },
		{ u"ghost_typing"_q, false },
		{ u"ghost_offline"_q, false },
		{ u"ayu_keep_deleted"_q, true },
		{ u"plugins_guard"_q, 0 },
		{ u"ai_chat_main"_q, true },
		{ u"ayu_edit_history"_q, true },
		{ u"guard_llm_provider"_q, 0 },
		{ u"guard_llm_key"_q, QString() },
		{ u"guard_llm_model"_q, QString() },
		{ u"port_llm_provider"_q, 0 },
		{ u"port_llm_key"_q, QString() },
		{ u"port_llm_model"_q, QString() },
		{ u"port_llm_endpoint"_q, QString() },
		{ u"port_llm_mode"_q, 0 },
		{ u"guard_model_check"_q, 0 },
		{ u"guard_model_version"_q, QString() },
		{ u"plugins_guard_blocked"_q, QString() },
		{ u"ayu_save_bots"_q, true },
		{ u"ayu_bypass_protection"_q, true },
		{ u"deleted_mark"_q, 2 },
		{ u"translucent_deleted"_q, true },
		{ u"disable_colorful_replies"_q, false },
		{ u"install_conf"_q, QString() },
		{ u"show_id_dc"_q, 1 },
		{ u"hide_archive"_q, false },

		{ u"avatar_corners"_q, 28 },
		{ u"single_corner_radius"_q, true },
		{ u"hide_status"_q, false },
		{ u"hide_stories"_q, false },
		{ u"sender_mini_avatars"_q, false },
		{ u"folder_title_style"_q, 0 },
		{ u"folder_counter"_q, 0 },
		{ u"hide_all_chats"_q, false },
		{ u"streamer_mode"_q, false },
		{ u"streamer_full"_q, false },
		{ u"streamer_capture"_q, 0 },
		{ u"menu_order"_q, QString() },
		{ u"menu_hidden"_q, QString() },
		{ u"streamer_name"_q, true },
		{ u"streamer_avatar"_q, true },
		{ u"streamer_profile"_q, true },
		{ u"streamer_private"_q, true },
		{ u"streamer_channels"_q, true },
		{ u"streamer_phone"_q, 0 },
		{ u"streamer_username"_q, 0 },
		{ u"streamer_id"_q, 0 },
		{ u"streamer_private_avatar"_q, true },
		{ u"streamer_private_name"_q, true },
		{ u"streamer_private_text"_q, true },
		{ u"streamer_bots_avatar"_q, true },
		{ u"streamer_bots_name"_q, true },
		{ u"streamer_bots_text"_q, true },
		{ u"streamer_groups_avatar"_q, true },
		{ u"streamer_groups_name"_q, true },
		{ u"streamer_groups_text"_q, true },
		{ u"streamer_channels_avatar"_q, false },
		{ u"streamer_channels_name"_q, false },
		{ u"streamer_channels_text"_q, true },
		{ u"streamer_shown"_q, QString() },
		{ u"streamer_hidden"_q, QString() },
		{ u"streamer_notifications_off"_q, true },
		{ u"streamer_everywhere"_q, false },
		{ u"streamer_presets"_q, QString() },
		{ u"streamer_hotkey"_q, QString() },
		{ u"streamer_hotkey_shot"_q, QString() },
		{ u"feed_in_menu"_q, true },
		{ u"feed_wide_posts"_q, true },
		{ u"feed_unread_counter"_q, true },
		{ u"feed_include_archived"_q, true },
		{ u"feed_subscriptions_only"_q, false },
		{ u"feed_hide_avatars"_q, false },
		{ u"feed_hidden"_q, QString() },
		{ u"feed_categories"_q, QString() },
		{ u"feed_category"_q, 0 },
		{ u"system_emoji"_q, false },

		{ u"sticker_size"_q, 14 },
		{ u"sticker_time"_q, 0 },
		{ u"unlimited_recent_stickers"_q, true },
		{ u"hide_reactions_private"_q, false },
		{ u"hide_reactions_groups"_q, false },
		{ u"hide_reactions_channels"_q, false },
		{ u"double_click_incoming"_q, 0 },
		{ u"double_click_outgoing"_q, 0 },
		{ u"right_click_incoming"_q, 5 },
		{ u"right_click_outgoing"_q, 5 },
		{ u"disable_notification_delay"_q, false },
		{ u"disable_telegram_ai"_q, false },
		{ u"disable_greeting_sticker"_q, false },
		{ u"comma_after_mention"_q, false },
		{ u"hide_copy_toast"_q, false },
		{ u"capture_protection"_q, false },
		{ u"sbx_leak_tokens"_q, false },
		{ u"profile_music_cover"_q, true },
		{ u"exd_profile_music_card"_q, true },
		{ u"keep_locally_peers"_q, QString() },
		{ u"chars_counter"_q, true },
		{ u"select_service"_q, true },
		{ u"gif_bot"_q, QString() },
		{ u"favorite_emoji"_q, QString() },
		{ u"auto_update"_q, 1 },
		{ u"plugins_no_auto_safe"_q, false },
		{ u"plugins_dev_server"_q, false },
		{ u"quote_reply"_q, false },
		{ u"name_accent"_q, false },
		{ u"inline_math"_q, true },
		{ u"hide_send_as"_q, false },
		{ u"remove_message_tail"_q, false },
		{ u"edited_icon"_q, true },
		{ u"online_indicator"_q, true },
		{ u"forward_count"_q, true },
		{ u"hide_share_button"_q, false },
		{ u"menu_copy_photo"_q, true },
		{ u"menu_save"_q, true },
		{ u"menu_repeat"_q, false },
		{ u"menu_quick_row"_q, true },
		{ u"menu_quick_items"_q, u"reply,delete,copy,forward,pin"_q },
		{ u"menu_history"_q, true },
		{ u"menu_details"_q, true },
		{ u"always_send_hd"_q, true },
		{ u"video_seek_step"_q, 5 },
		{ u"prefer_original_quality"_q, true },
		{ u"pause_on_minimize_video"_q, false },
		{ u"pause_on_minimize_voice"_q, false },
		{ u"pause_on_minimize_round"_q, false },

		{ u"md3_switches"_q, true },
		{ u"md3_sliders"_q, true },
		{ u"material_design"_q, true },
		{ u"md3"_q, true },
		{ u"md3_google_sans"_q, true },
		{ u"md3_grouped"_q, true },
		{ u"md3_icons"_q, true },
		{ u"smooth_scroll"_q, true },
		{ u"exd_text_preview"_q, true },
		{ u"md3_intro_shown"_q, false },
		{ u"md3_rounded_selection"_q, true },
		{ u"md3_floating_field"_q, true },
		{ u"md3_drawer_corners"_q, true },
		{ u"md3_expressive"_q, true },
		{ u"exd_sync_auto"_q, false },
		{ u"exd_sync_keys"_q, false },
		{ u"exd_sync_date"_q, 0 },
		{ u"exd_presets_changed"_q, 0 },
		{ u"exd_update_beta"_q, false },
		{ u"exd_update_skip"_q, QString() },
		{ u"custom_chat_themes"_q, true },
		{ u"app_icon"_q, QString() },
		{ u"app_icon_square"_q, false },
		{ u"full_members"_q, true },
		{ u"ws_proxy"_q, true },
		{ u"ws_proxy_secret"_q, QString() },
		{ u"ws_proxy_port"_q, 0 },
		{ u"ws_proxy_dc_ip"_q, QString() },
		{ u"ws_proxy_buf_kb"_q, 256 },
		{ u"ws_proxy_pool"_q, 4 },
		{ u"ws_proxy_cf"_q, false },
		{ u"ws_proxy_cf_domain"_q, QString() },
		{ u"ws_proxy_cf_worker"_q, QString() },
		{ u"ws_proxy_h2"_q, true },
		{ u"ws_proxy_secure"_q, true },
		{ u"ws_proxy_fake_tls"_q, QString() },
		{ u"ws_proxy_log"_q, false },
		{ u"welcome_shown"_q, false },
		{ u"wizard_shown"_q, false },
		{ u"changelog_seen"_q, 0 },
		{ u"notify_sound"_q, QString() },
		{ u"local_premium_emoji"_q, true },
		{ u"local_premium"_q, false },
		{ u"premium_no_ads"_q, true },
		{ u"transcribe_provider"_q, 0 },
		{ u"premium_wizard_shown"_q, false },
		{ u"poll_results_before_voting"_q, true },
		{ u"bottom_button"_q, 0 },
		{ u"exd_round_size"_q, 0 },
		{ u"wide_posts"_q, false },
		{ u"ai_chat_key"_q, QString() },
		{ u"ai_chat_provider"_q, 0 },
		{ u"ai_chat_base_url"_q, QString() },
		{ u"ai_chat_custom_model"_q, QString() },
		{ u"ai_chat_reasoning_effort"_q, 0 },
		{ u"ai_chat_system_prompt"_q, QString() },
		{ u"ai_chat_persona"_q, 0 },
		{ u"ai_chat_model"_q, 0 },
		{ u"ai_chat_role"_q, 0 },
		{ u"ai_chat_history"_q, 3 },
		{ u"ai_chat_streaming"_q, true },
		{ u"ai_chat_temperature"_q, 10 },
		{ u"plugins_enabled"_q, true },
		{ u"plugins_pinned"_q, QString() },
		{ u"plugins_developer_mode"_q, false },
		{ u"plugins_compact_view"_q, false },
		{ u"plugins_unknown_sources"_q, false },
		{ u"plugins_safe_mode"_q, false },
		{ u"plugins_guard_level"_q, 0 },

		{ u"molten_custom_emoji_status"_q, true },
		{ u"molten_free_profile_appearance"_q, true },
		{ u"molten_bot_profile_sync"_q, false },
		{ u"molten_clean_bio_display"_q, true },
		{ u"avatar_shape_users"_q, 0 },
		{ u"avatar_shape_bots"_q, 0 },
		{ u"avatar_shape_groups"_q, 0 },
		{ u"avatar_shape_channels"_q, 0 },
		{ u"avatar_shape_self"_q, 0 },
		{ u"md3_media_carousel"_q, false },
		{ u"glass_messages"_q, false },
		{ u"glass_messages_opacity"_q, 65 },
		{ u"glass_messages_stroke"_q, true },
		{ u"glass_enabled"_q, false },
		{ u"glass_opacity"_q, 65 },
		{ u"glass_blur"_q, 16 },
		{ u"glass_refraction"_q, 35 },
		{ u"glass_index"_q, 15 },
		{ u"glass_dispersion"_q, 25 },
		{ u"glass_rim"_q, 45 },
		{ u"glass_highlight"_q, 40 },
		{ u"glass_shadow"_q, 30 },
		{ u"glass_vibrancy"_q, 50 },
		{ u"glass_tint_color"_q, QString() },
		{ u"glass_tint_amount"_q, 15 },
		{ u"glass_player"_q, true },
		{ u"glass_menus"_q, true },
		{ u"glass_dialogs"_q, true },
		{ u"glass_headers"_q, true },
		{ u"glass_controls"_q, true },
		{ u"player_wavy_seekbar"_q, true },
		{ u"player_online_cover"_q, true },
		{ u"player_lrclib_lyrics"_q, true },
		{ u"player_bg_style"_q, 2 },
		{ u"player_color_style"_q, 0 },
		{ u"player_monet_palette"_q, -1 },
		{ u"player_cover_shape"_q, -1 },
		{ u"player_cover_radius"_q, 20 },
		{ u"player_cover_scale"_q, 100 },
		{ u"player_crop_cover"_q, true },
		{ u"player_title_align"_q, 0 },
		{ u"player_auto_center"_q, true },
		{ u"player_button_scale"_q, 100 },
		{ u"player_wave_amplitude"_q, 4 },
		{ u"player_wave_speed"_q, 6 },
		{ u"player_seekbar_thickness"_q, 4 },
		{ u"player_seekbar_indicator"_q, 0 },
		{ u"player_swipe_track"_q, true },
		{ u"player_lyrics_align"_q, 1 },
		{ u"player_lyrics_size"_q, 1 },
		{ u"player_lyrics_autoscroll"_q, true },
		{ u"player_lyrics_blur"_q, false },
		{ u"player_show_speed_btn"_q, true },
		{ u"player_show_lyrics_btn"_q, true },
		{ u"player_show_playlists_btn"_q, true },
		{ u"player_show_sleep_btn"_q, true },
		{ u"player_show_songrec_btn"_q, true },
		{ u"player_show_save_btn"_q, true },
		{ u"player_remember_speed"_q, true },
		{ u"player_playback_speed"_q, 100 },
		{ u"player_lyrics_source"_q, 0 },
		{ u"md3_switches_muted"_q, false },
		{ u"md3_monet_palette"_q, -1 },
		{ u"custom_commands_enabled"_q, true },
		{ u"custom_command_prefixes"_q, u".,!,$,?"_q },
		{ u"strip_tracking_on_open"_q, true },
		{ u"colored_text"_q, true },
		{ u"md3_monet_dynamic"_q, false },
		{ u"md3_monet_color"_q, QString() },
		{ u"md3_progress"_q, true },
		{ u"icon_pack"_q, 0 },
		{ u"noto_animated_emoji"_q, true },

		{ u"pillstack_enabled"_q, true },
		{ u"pillstack_dc_ping"_q, true },
		{ u"pillstack_net_speed"_q, true },
		{ u"pillstack_ram"_q, true },
		{ u"pillstack_ghost"_q, true },
		{ u"pillstack_proxy"_q, true },
		{ u"pillstack_weather"_q, true },
		{ u"pillstack_rates"_q, true },
		{ u"pillstack_location_city"_q, QString("Berlin") },
		{ u"pillstack_location_lat"_q, QString("52.5200") },
		{ u"pillstack_location_lon"_q, QString("13.4050") },
		{ u"pillstack_weather_unit"_q, 0 },
		{ u"pillstack_rate_pair"_q, 0 },
		{ u"pillstack_rate_tickers"_q, QString("BTC,TON,ETH,SOL,USD/RUB,EUR/RUB") },
		{ u"pillstack_speed_mode"_q, 0 },
		{ u"pillstack_ram_mode"_q, 0 },
		{ u"pillstack_position"_q, 0 },

		{ u"spoof_device_enabled"_q, false },
		{ u"spoof_device_preset"_q, u"moltenstar"_q },
		{ u"spoof_custom_model"_q, QString() },
		{ u"spoof_custom_sys_ver"_q, QString() },
		{ u"spoof_custom_app_ver"_q, QString() },

		{ u"nowplaying_enabled"_q, false },
		{ u"nowplaying_to_bio"_q, true },
		{ u"nowplaying_to_emoji_status"_q, false },
		{ u"nowplaying_zero_width_hidden"_q, true },
		{ u"nowplaying_lastfm_user"_q, QString() },
		{ u"nowplaying_lastfm_session_key"_q, QString() },
		{ u"nowplaying_lastfm_api_key"_q, QString() },
		{ u"nowplaying_lastfm_api_secret"_q, QString() },

		{ u"songrec_enabled"_q, true },
		{ u"songrec_provider"_q, 0 },
		{ u"songrec_audd_token"_q, QString("test") },
		{ u"songrec_online_artwork"_q, true },

		{ u"molten_doubletap_enabled"_q, true },
		{ u"molten_doubletap_action"_q, u"reaction"_q },
		{ u"molten_doubletap_action_out"_q, u"reply"_q },
		{ u"molten_doubletap_reaction"_q, u"👍"_q },
		{ u"molten_deleted_reply_quote"_q, true },
		{ u"molten_reply_to_deleted_as_quote"_q, true },

		{ u"voice_changer_enabled"_q, false },
		{ u"voice_changer_preview"_q, false },
		{ u"voice_changer_preset"_q, 0 },
		{ u"voice_changer_pitch"_q, 0 },
		{ u"voice_changer_tempo"_q, 100 },
		{ u"voice_changer_freq_crush"_q, 48000 },
		{ u"voice_changer_bit_crush"_q, 16 },
		{ u"voice_changer_echo_delay"_q, 0 },
		{ u"voice_changer_echo_feedback"_q, 0 },
		{ u"voice_changer_robot_rate"_q, 0 },
		{ u"voice_changer_telephone"_q, false },
		{ u"voice_changer_glitch_rate"_q, 0 },
		{ u"voice_changer_glitch_repeats"_q, 4 },

		{ u"qr_dot_style"_q, 0 },
		{ u"qr_md3_card"_q, true },
		{ u"qr_molten_logo"_q, true },

		{ u"molten_badges_enabled"_q, true },
		{ u"molten_badges_display_mode"_q, 0 },
		{ u"ui_style_preset"_q, 3 },
		{ u"monet_true_amoled"_q, false },
		{ u"monet_contrast_level"_q, 0 },
		{ u"video_seekbar_mode"_q, 0 },
		{ u"video_wave_amplitude"_q, 4 },
		{ u"video_wave_speed"_q, 6 },
		{ u"video_seekbar_thickness"_q, 4 },
		{ u"video_seekbar_indicator"_q, 1 },
		{ u"delete_animation_style"_q, 1 },
		{ u"crash_auto_sanitize"_q, true },
	};
	return result;
}

struct AndroidKeyMapping {
	QString androidKey;
	QString desktopKey;
	bool invertBool = false;
	bool clampInt = false;
	int minInt = 0;
	int maxInt = 0;
};

[[nodiscard]] const std::vector<AndroidKeyMapping> &AndroidKeyMappings() {
	static const auto result = std::vector<AndroidKeyMapping>{
		{ u"OEAppearanceVideoSeekbarMode"_q, u"video_seekbar_mode"_q, false, true, 0, 3 },
		{ u"OEAppearanceVideoWaveAmplitude"_q, u"video_wave_amplitude"_q, false, true, 1, 16 },
		{ u"OEAppearanceVideoWaveSpeed"_q, u"video_wave_speed"_q, false, true, 1, 20 },
		{ u"OEAppearanceVideoSeekbarThickness"_q, u"video_seekbar_thickness"_q, false, true, 2, 16 },
		{ u"OEAppearanceVideoSeekbarIndicator"_q, u"video_seekbar_indicator"_q, false, true, 0, 2 },
		{ u"OEChatsDeleteAnimationStyle"_q, u"delete_animation_style"_q, false, true, 0, 2 },
		{ u"MG_uiStylePreset"_q, u"ui_style_preset"_q, false, true, 0, 3 },
		{ u"disableMoltenBadges"_q, u"molten_badges_enabled"_q, true, false, 0, 0 },
		{ u"OEGeneralMoltenBadgesEnabled"_q, u"molten_badges_enabled"_q, false, false, 0, 0 },
		{ u"OEGeneralMoltenBadgesDisplayMode"_q, u"molten_badges_display_mode"_q, false, true, 0, 2 },
		{ u"OEAppearanceMonetContrastLevel"_q, u"monet_contrast_level"_q, false, true, -1, 2 },
		{ u"OEGeneralDownloadSpeedBoost"_q, u"download_boost"_q, false, true, 0, 2 },
		{ u"monet_true_amoled"_q, u"monet_true_amoled"_q, false, false, 0, 0 },
		{ u"onlySubscriptions"_q, u"feed_subscriptions_only"_q, false, false, 0, 0 },
		{ u"includeArchived"_q, u"feed_include_archived"_q, false, false, 0, 0 },
		{ u"useSystemEmoji"_q, u"system_emoji"_q, false, false, 0, 0 },
		{ u"showSeconds"_q, u"time_with_seconds"_q, false, false, 0, 0 },
		{ u"hidePhoneNumber"_q, u"hide_phone"_q, false, false, 0, 0 },
		{ u"hideAllChats"_q, u"hide_all_chats"_q, false, false, 0, 0 },
		{ u"hideStories"_q, u"hide_stories"_q, false, false, 0, 0 },
		{ u"filterZalgo"_q, u"filter_zalgo"_q, false, false, 0, 0 },
		{ u"disableNumberRounding"_q, u"disable_number_rounding"_q, false, false, 0, 0 },
		{ u"uploadSpeedBoost"_q, u"upload_boost"_q, false, false, 0, 0 },
	};
	return result;
}

[[nodiscard]] QString StripAndroidTypeSuffix(const QString &key) {
	if (key.endsWith(u"_long"_q)) {
		return key.left(key.size() - 5);
	} else if (key.endsWith(u"_float"_q)) {
		return key.left(key.size() - 6);
	}
	return key;
}

[[nodiscard]] const AndroidKeyMapping *FindAndroidMapping(const QString &rawKey) {
	const auto key = StripAndroidTypeSuffix(rawKey);
	for (const auto &entry : AndroidKeyMappings()) {
		if (entry.androidKey == key) {
			return &entry;
		}
	}
	return nullptr;
}

} // namespace

Config &Config::Instance() {
	static const auto result = new Config();
	return *result;
}

Config::Config()
: _saveTimer([=] { saveNow(); }) {
}

void Config::setWorkingDir(const QString &path) {
	_path = path + u"tdata/extera.json"_q;
	_loaded = false;
	_values = QJsonObject();
	load();
}

QString Config::path() const {
	return _path;
}

void Config::load() {
	if (_loaded) {
		return;
	}
	if (_path.isEmpty()) {
		return;
	}
	_loaded = true;
	auto file = QFile(path());
	if (!file.open(QIODevice::ReadOnly)) {
		return;
	}
	const auto document = QJsonDocument::fromJson(file.readAll());
	if (document.isObject()) {
		_values = document.object();
	}
	const auto old = [&](const QString &key, bool fallback) {
		return _values.contains(key)
			? _values.value(key).toBool()
			: fallback;
	};
	if (!_values.contains(u"migrated_local_premium"_q)) {
		_values.insert(u"local_premium"_q, false);
		_values.insert(u"migrated_local_premium"_q, true);
	}
	const auto features = old(u"ayu_features"_q, false);
	if (!_values.contains(u"ayu_keep_deleted"_q)) {
		_values.insert(
			u"ayu_keep_deleted"_q,
			features && old(u"ayu_save_deleted"_q, true));
	}
	if (!_values.contains(u"ghost_read"_q)) {
		const auto ghost = features && old(u"ayu_ghost"_q, false);
		for (const auto &key : {
				u"read"_q,
				u"stories"_q,
				u"online"_q,
				u"typing"_q,
				u"offline"_q }) {
			_values.insert(
				u"ghost_"_q + key,
				ghost && old(u"ayu_ghost_"_q + key, true));
		}
	}
}

void Config::applyInstallChoice(const QStringList &paths) {
	load();
	for (const auto &path : paths) {
		auto file = QFile(path);
		if (!file.open(QIODevice::ReadOnly)) {
			continue;
		}
		const auto content = QString::fromUtf8(file.readAll()).trimmed();
		const auto stored = _values.value(u"install_conf"_q).toString();
		if (content.isEmpty() || stored == content) {
			return;
		} else if (stored.isEmpty() && !_values.isEmpty()) {
			setString(u"install_conf"_q, content);
			return;
		}
		for (const auto &line : content.split('\n')) {
			const auto parts = line.trimmed().split('=');
			if (parts.size() != 2) {
				continue;
			} else if (parts[0] == u"ayu"_q) {
				setBool(u"ayu_features"_q, parts[1] == u"1"_q);
				setBool(u"ayu_keep_deleted"_q, parts[1] == u"1"_q);
			}
		}
		setString(u"install_conf"_q, content);
		return;
	}
}

QJsonValue Config::valueOf(const QString &key) const {
	return value(key);
}

void Config::setValue(const QString &key, QJsonValue value) {
	set(key, std::move(value));
}

QJsonValue Config::value(const QString &key) const {
	const_cast<Config*>(this)->load();
	const auto i = _values.constFind(key);
	if (i != _values.constEnd()) {
		return *i;
	}
	return Defaults().value(key);
}

void Config::set(const QString &key, QJsonValue value) {
	load();
	if (value == Defaults().value(key)) {
		if (!_values.contains(key)) {
			return;
		}
		_values.remove(key);
	} else if (_values.value(key) == value) {
		return;
	} else {
		_values.insert(key, value);
	}
	_saveTimer.callOnce(kSaveDelay);
	_changes.fire_copy(key);
}

bool Config::boolValue(const QString &key) const {
	return value(key).toBool();
}

int Config::intValue(const QString &key) const {
	return value(key).toInt();
}

QString Config::stringValue(const QString &key) const {
	return value(key).toString();
}

void Config::setBool(const QString &key, bool value) {
	set(key, value);
}

void Config::setInt(const QString &key, int value) {
	set(key, value);
}

void Config::setString(const QString &key, const QString &value) {
	set(key, value);
}

rpl::producer<bool> Config::boolChanges(const QString &key) const {
	return rpl::single(
		boolValue(key)
	) | rpl::then(_changes.events(
	) | rpl::filter(
		rpl::mappers::_1 == key
	) | rpl::map([=] {
		return boolValue(key);
	})) | rpl::distinct_until_changed();
}

rpl::producer<QString> Config::stringChanges(const QString &key) const {
	return rpl::single(
		stringValue(key)
	) | rpl::then(_changes.events(
	) | rpl::filter(
		rpl::mappers::_1 == key
	) | rpl::map([=] {
		return stringValue(key);
	})) | rpl::distinct_until_changed();
}

rpl::producer<int> Config::intChanges(const QString &key) const {
	return rpl::single(
		intValue(key)
	) | rpl::then(_changes.events(
	) | rpl::filter(
		rpl::mappers::_1 == key
	) | rpl::map([=] {
		return intValue(key);
	})) | rpl::distinct_until_changed();
}

rpl::producer<QString> Config::changes() const {
	return _changes.events();
}

QByteArray Config::exportJson(bool includeSecrets) const {
	const_cast<Config*>(this)->load();
	if (includeSecrets) {
		return QJsonDocument(_values).toJson(QJsonDocument::Indented);
	}
	auto filtered = QJsonObject();
	for (auto i = _values.constBegin(); i != _values.constEnd(); ++i) {
		if (!IsSecretKey(i.key())) {
			filtered.insert(i.key(), i.value());
		}
	}
	return QJsonDocument(filtered).toJson(QJsonDocument::Indented);
}

bool Config::importJson(const QByteArray &data) {
	const auto document = QJsonDocument::fromJson(data);
	if (!document.isObject()) {
		return false;
	}
	load();
	const auto &defaults = Defaults();
	const auto imported = document.object();
	const auto applyAndroidObject = [&](const QJsonObject &obj, bool skipDirectDesktop) {
		const auto hasExplicitBadges = obj.contains(u"OEGeneralMoltenBadgesEnabled"_q);
		for (auto i = obj.constBegin(); i != obj.constEnd(); ++i) {
			if (skipDirectDesktop && defaults.contains(i.key())) {
				continue;
			}
			const auto *mapping = FindAndroidMapping(i.key());
			if (!mapping || !defaults.contains(mapping->desktopKey)) {
				continue;
			}
			if (hasExplicitBadges && mapping->androidKey == u"disableMoltenBadges"_q) {
				continue;
			}
			const auto defVal = defaults.value(mapping->desktopKey);
			const auto val = i.value();
			if (defVal.isBool() && val.isBool()) {
				set(mapping->desktopKey, mapping->invertBool ? !val.toBool() : val.toBool());
			} else if (defVal.isDouble() && val.isDouble()) {
				const auto raw = val.toDouble();
				if (!std::isfinite(raw)) {
					continue;
				}
				const auto lo = mapping->clampInt ? double(mapping->minInt) : -1e9;
				const auto hi = mapping->clampInt ? double(mapping->maxInt) : 1e9;
				const auto bounded = std::clamp(raw, lo, hi);
				auto parsed = static_cast<int>(std::llround(bounded));
				if (mapping->clampInt) {
					parsed = std::clamp(parsed, mapping->minInt, mapping->maxInt);
				}
				set(mapping->desktopKey, parsed);
			} else if (defVal.isString() && val.isString()) {
				set(mapping->desktopKey, val.toString());
			}
		}
	};
	for (auto i = imported.constBegin(); i != imported.constEnd(); ++i) {
		if (i.value().isObject()) {
			applyAndroidObject(i.value().toObject(), false);
		}
	}
	applyAndroidObject(imported, true);
	for (auto i = imported.constBegin(); i != imported.constEnd(); ++i) {
		if (defaults.contains(i.key())) {
			set(i.key(), i.value());
		}
	}
	return true;
}

void Config::reset() {
	load();
	const auto keys = _values.keys();
	for (const auto &key : keys) {
		set(key, Defaults().value(key));
	}
}

void Config::saveNow() {
	_saveTimer.cancel();
	if (_path.isEmpty()) {
		return;
	}
	auto file = QSaveFile(path());
	if (!file.open(QIODevice::WriteOnly)) {
		return;
	}
	file.write(QJsonDocument(_values).toJson(QJsonDocument::Indented));
	file.commit();
}

bool IsBoolKey(const QString &key) {
	return Defaults().value(key).isBool();
}

bool IsSecretKey(const QString &key) {
	const auto lower = key.toLower();
	for (const auto &part : {
			u"token"_q,
			u"secret"_q,
			u"password"_q,
			u"passwd"_q,
			u"api_key"_q,
			u"apikey"_q,
			u"_key"_q,
			u"auth"_q,
			u"cookie"_q,
			u"session"_q }) {
		if (lower.contains(part)) {
			return true;
		}
	}
	return false;
}

#ifdef Q_OS_WIN
namespace {

using MiniDumpWriteDumpType = BOOL(WINAPI*)(
	HANDLE,
	DWORD,
	HANDLE,
	MINIDUMP_TYPE,
	PMINIDUMP_EXCEPTION_INFORMATION,
	PMINIDUMP_USER_STREAM_INFORMATION,
	PMINIDUMP_CALLBACK_INFORMATION);

wchar_t DumpFolder[MAX_PATH] = { 0 };
MiniDumpWriteDumpType DumpWriter = nullptr;
LPTOP_LEVEL_EXCEPTION_FILTER PreviousFilter = nullptr;

LONG WINAPI WriteCrashDump(EXCEPTION_POINTERS *info) {
	static volatile LONG entered = 0;
	if (DumpWriter && !InterlockedExchange(&entered, 1)) {
		SYSTEMTIME time;
		GetLocalTime(&time);
		wchar_t path[MAX_PATH + 64] = { 0 };
		swprintf_s(
			path,
			L"%sexd-%04d%02d%02d-%02d%02d%02d.dmp",
			DumpFolder,
			time.wYear,
			time.wMonth,
			time.wDay,
			time.wHour,
			time.wMinute,
			time.wSecond);
		const auto file = CreateFileW(
			path,
			GENERIC_WRITE,
			0,
			nullptr,
			CREATE_ALWAYS,
			FILE_ATTRIBUTE_NORMAL,
			nullptr);
		if (file != INVALID_HANDLE_VALUE) {
			auto exception = MINIDUMP_EXCEPTION_INFORMATION();
			exception.ThreadId = GetCurrentThreadId();
			exception.ExceptionPointers = info;
			exception.ClientPointers = FALSE;
			DumpWriter(
				GetCurrentProcess(),
				GetCurrentProcessId(),
				file,
				MINIDUMP_TYPE(MiniDumpWithIndirectlyReferencedMemory
					| MiniDumpWithThreadInfo
					| MiniDumpWithUnloadedModules),
				info ? &exception : nullptr,
				nullptr,
				nullptr);
			CloseHandle(file);
		}
	}
	return PreviousFilter
		? PreviousFilter(info)
		: EXCEPTION_CONTINUE_SEARCH;
}

} // namespace

void InstallCrashDumps(const QString &folder) {
	QDir().mkpath(folder);
	const auto native = QDir::toNativeSeparators(folder).toStdWString();
	if (native.size() + 1 >= MAX_PATH) {
		return;
	}
	wcscpy_s(DumpFolder, native.c_str());
	if (const auto library = LoadLibraryW(L"dbghelp.dll")) {
		DumpWriter = reinterpret_cast<MiniDumpWriteDumpType>(
			GetProcAddress(library, "MiniDumpWriteDump"));
	}
	if (DumpWriter) {
		PreviousFilter = SetUnhandledExceptionFilter(WriteCrashDump);
	}
}
#elif defined(__linux__) || defined(__APPLE__)
namespace {

constexpr auto kPosixCrashPathMax = size_t(4096);
constexpr auto kPosixMaxBacktraceFrames = 64;
char PosixCrashLogPath[kPosixCrashPathMax] = { 0 };
std::atomic_flag PosixCrashEntered{};

void WriteAllFd(int fd, const char *data, size_t len) {
	while (len > 0) {
		const auto written = ::write(fd, data, len);
		if (written <= 0) {
			if (written < 0 && errno == EINTR) {
				continue;
			}
			break;
		}
		data += written;
		len -= static_cast<size_t>(written);
	}
}

void WriteStrFd(int fd, const char *str) {
	size_t len = 0;
	while (str[len] != '\0') {
		++len;
	}
	WriteAllFd(fd, str, len);
}

void WriteIntFd(int fd, long long value) {
	char buf[32];
	size_t pos = sizeof(buf);
	const auto negative = (value < 0);
	unsigned long long v = negative
		? (0ULL - static_cast<unsigned long long>(value))
		: static_cast<unsigned long long>(value);
	do {
		buf[--pos] = static_cast<char>('0' + (v % 10ULL));
		v /= 10ULL;
	} while (v != 0ULL);
	if (negative) {
		buf[--pos] = '-';
	}
	WriteAllFd(fd, buf + pos, sizeof(buf) - pos);
}

const char *PosixSignalName(int sig) {
	switch (sig) {
	case SIGSEGV: return "SIGSEGV";
	case SIGABRT: return "SIGABRT";
	case SIGBUS: return "SIGBUS";
	case SIGFPE: return "SIGFPE";
	case SIGILL: return "SIGILL";
	default: return "UNKNOWN";
	}
}

void HandlePosixCrashSignal(int sig) {
	if (!PosixCrashEntered.test_and_set(std::memory_order_acq_rel)
		&& PosixCrashLogPath[0] != '\0') {
		const int fd = ::open(
			PosixCrashLogPath,
			O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC,
			0600);
		if (fd >= 0) {
			WriteStrFd(fd, "MoltenGram Desktop POSIX Crash Log\nSignal: ");
			WriteStrFd(fd, PosixSignalName(sig));
			WriteStrFd(fd, " (");
			WriteIntFd(fd, sig);
			WriteStrFd(fd, ")\nPID: ");
			WriteIntFd(fd, static_cast<long long>(::getpid()));
			WriteStrFd(fd, "\nTimestamp: ");
			WriteIntFd(fd, static_cast<long long>(::time(nullptr)));
			WriteStrFd(fd, "\n");
#ifdef MOLTEN_HAS_EXECINFO
			void *frames[kPosixMaxBacktraceFrames];
			const int count = ::backtrace(frames, kPosixMaxBacktraceFrames);
			WriteStrFd(fd, "Backtrace frames: ");
			WriteIntFd(fd, count);
			WriteStrFd(fd, "\n");
			if (count > 0) {
				::backtrace_symbols_fd(frames, count, fd);
			}
#else
			WriteStrFd(fd, "Backtrace: unavailable (execinfo.h not present)\n");
#endif
			::close(fd);
		}
	}
	struct sigaction sa = {};
	sa.sa_handler = SIG_DFL;
	::sigemptyset(&sa.sa_mask);
	::sigaction(sig, &sa, nullptr);
	sigset_t unblock;
	::sigemptyset(&unblock);
	::sigaddset(&unblock, sig);
	::sigprocmask(SIG_UNBLOCK, &unblock, nullptr);
	::raise(sig);
}

} // namespace

void InstallCrashDumps(const QString &folder) {
	QDir().mkpath(folder);
	const auto fullPath = QDir(folder).filePath(u"molten-crash.log"_q);
	const auto encoded = QFile::encodeName(fullPath);
	if (encoded.isEmpty()
		|| static_cast<size_t>(encoded.size()) >= kPosixCrashPathMax) {
		return;
	}
	std::memcpy(
		PosixCrashLogPath,
		encoded.constData(),
		static_cast<size_t>(encoded.size()));
	PosixCrashLogPath[encoded.size()] = '\0';
#ifdef MOLTEN_HAS_EXECINFO
	// Preload unwind tables outside signal context to avoid lazy dlopen/malloc on crash.
	void *warmup[1];
	(void)::backtrace(warmup, 1);
#endif
	struct sigaction sa = {};
	sa.sa_handler = HandlePosixCrashSignal;
	::sigemptyset(&sa.sa_mask);
	sa.sa_flags = SA_RESETHAND;
	for (const int sig : { SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL }) {
		::sigaction(sig, &sa, nullptr);
	}
}
#else
void InstallCrashDumps(const QString &folder) {
	Q_UNUSED(folder);
}
#endif

bool Bool(const QString &key) {
	return Config::Instance().boolValue(key);
}

int Int(const QString &key) {
	return Config::Instance().intValue(key);
}

QString String(const QString &key) {
	return Config::Instance().stringValue(key);
}

bool AyuEnabled(const QString &key) {
	return Bool(u"ayu_features"_q) && Bool(key);
}

const QStringList &GhostKeys() {
	static const auto result = QStringList{
		u"ghost_read"_q,
		u"ghost_stories"_q,
		u"ghost_online"_q,
		u"ghost_typing"_q,
		u"ghost_offline"_q,
	};
	return result;
}

void SetGhostAll(bool enabled) {
	for (const auto &key : GhostKeys()) {
		Config::Instance().setBool(key, enabled);
	}
}

rpl::producer<bool> GhostActiveValue() {
	auto list = std::vector<rpl::producer<bool>>();
	list.push_back(Config::Instance().boolChanges(u"ayu_features"_q));
	for (const auto &key : GhostKeys()) {
		list.push_back(Config::Instance().boolChanges(key));
	}
	return rpl::combine(
		std::move(list)
	) | rpl::map([](const std::vector<bool> &values) {
		if (values.empty() || !values.front()) {
			return false;
		}
		return std::any_of(
			values.begin() + 1,
			values.end(),
			[](bool v) { return v; });
	}) | rpl::distinct_until_changed();
}

namespace {

constexpr auto kGhostReadAllowWindow = crl::time(4000);

struct GhostReadAllowance {
	crl::time expiresAt = 0;
	int64 maxMsgId = 0;
};

[[nodiscard]] std::map<uint64, GhostReadAllowance> &GhostReadAllowed() {
	static auto result = std::map<uint64, GhostReadAllowance>();
	return result;
}

void PruneExpiredGhostReads(crl::time now) {
	auto &allowed = GhostReadAllowed();
	for (auto i = allowed.begin(); i != allowed.end();) {
		if (now > i->second.expiresAt) {
			i = allowed.erase(i);
		} else {
			++i;
		}
	}
}

} // namespace

void AllowGhostRead(uint64 peerId, int64 maxMsgId) {
	const auto now = crl::now();
	PruneExpiredGhostReads(now);
	auto &entry = GhostReadAllowed()[peerId];
	entry.expiresAt = now + kGhostReadAllowWindow;
	entry.maxMsgId = (maxMsgId > 0)
		? std::max(entry.maxMsgId, maxMsgId)
		: 0;
}

bool ConsumeGhostRead(uint64 peerId, int64 tillId) {
	const auto now = crl::now();
	PruneExpiredGhostReads(now);
	auto &allowed = GhostReadAllowed();
	const auto i = allowed.find(peerId);
	if (i == allowed.end()) {
		return false;
	}
	const auto entry = i->second;
	allowed.erase(i);
	if (now > entry.expiresAt) {
		return false;
	}
	if (entry.maxMsgId > 0 && tillId > 0 && tillId > entry.maxMsgId) {
		return false;
	}
	return true;
}

bool GhostActive() {
	if (!Bool(u"ayu_features"_q)) {
		return false;
	}
	for (const auto &key : GhostKeys()) {
		if (Bool(key)) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] bool GhostOption(const QString &key) {
	return AyuEnabled(key);
}

bool GhostRead() {
	return GhostOption(u"ghost_read"_q);
}

bool GhostStories() {
	return GhostOption(u"ghost_stories"_q);
}

bool KeepLocallyFor(uint64 peerId) {
	return String(u"keep_locally_peers"_q).split(
		',',
		Qt::SkipEmptyParts).contains(QString::number(peerId));
}

void SetKeepLocallyFor(uint64 peerId, bool value) {
	auto list = String(u"keep_locally_peers"_q).split(
		',',
		Qt::SkipEmptyParts);
	const auto key = QString::number(peerId);
	if (value == list.contains(key)) {
		return;
	}
	if (value) {
		list.push_back(key);
	} else {
		list.removeAll(key);
	}
	Config::Instance().setString(u"keep_locally_peers"_q, list.join(','));
}

bool GhostOnline() {
	return GhostOption(u"ghost_online"_q);
}

bool GhostTyping() {
	return GhostOption(u"ghost_typing"_q);
}

bool GhostOffline() {
	return GhostOption(u"ghost_offline"_q);
}

bool GhostReadAfterAction() {
	return GhostRead() && Bool(u"ayu_ghost_read_after"_q);
}

bool SaveDeleted() {
	return AyuEnabled(u"ayu_keep_deleted"_q);
}

int RecentStickersLimit(int serverLimit) {
	return Bool(u"unlimited_recent_stickers"_q)
		? std::max(serverLimit, 200)
		: serverLimit;
}

} // namespace Extera
