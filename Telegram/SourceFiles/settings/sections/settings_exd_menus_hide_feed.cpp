#include "settings/sections/settings_exd_common.h"

#include "exd/exd_config.h"
#include "exd/exd_feed.h"
#include "exd/exd_md3.h"
#include "exd/molten_ui_tweaks.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "window/window_session_controller.h"
#include "styles/style_menu_icons.h"

namespace Settings::ExdUi {
namespace {

void Reg(
		const QString &en,
		const QString &ru,
		const QString &keywords,
		Type sectionId,
		const QString &controlId) {
	RegisterSearchEntry({
		.title = LocalizedNow(en, ru),
		.subtitle = QString(),
		.keywords = keywords,
		.sectionId = sectionId,
		.controlId = controlId,
	});
}

void AddLocalizedToggle(
		Builder::SectionBuilder &builder,
		const QString &key,
		const QString &en,
		const QString &ru,
		QStringList keywords,
		Type sectionId) {
	AddToggle(builder, key, Localized(en, ru), std::move(keywords));
	Reg(en, ru, key, sectionId, key);
}

void AddLocalizedSubtitleToggle(
		Builder::SectionBuilder &builder,
		const QString &key,
		const QString &en,
		const QString &ru,
		const QString &subEn,
		const QString &subRu,
		QStringList keywords,
		Type sectionId) {
	AddToggle(
		builder,
		key,
		Localized(en, ru),
		std::move(keywords),
		Localized(subEn, subRu));
	Reg(en, ru, key, sectionId, key);
}

} // namespace

// Gaps #46, #47, #48: Full Menus & Buttons matrix matching Android OpenExteraMenusButtonsActivity
void FillMenusButtonsPage(Builder::SectionBuilder &builder) {
	const auto sectionId = ExdMenusButtonsId();

	// 1. Message Menu
	AddCardSection(
		builder,
		Localized(u"Message Menu"_q, u"\u041C\u0435\u043D\u044E \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F"_q),
		[&] {
			AddLocalizedToggle(builder, u"menu_msg_reply"_q, u"Reply"_q, u"\u041E\u0442\u0432\u0435\u0442\u0438\u0442\u044C"_q, { u"menu"_q, u"message"_q, u"reply"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_msg_reply_private"_q, u"Reply in Private"_q, u"\u041E\u0442\u0432\u0435\u0442\u0438\u0442\u044C \u0432 \u043B\u0438\u0447\u043A\u0443"_q, { u"menu"_q, u"reply"_q, u"private"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_msg_forward"_q, u"Forward"_q, u"\u041F\u0435\u0440\u0435\u0441\u043B\u0430\u0442\u044C"_q, { u"menu"_q, u"forward"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_msg_no_quote_forward"_q, u"Forward without Quote"_q, u"\u041F\u0435\u0440\u0435\u0441\u043B\u0430\u0442\u044C \u0431\u0435\u0437 \u0430\u0432\u0442\u043E\u0440\u0430"_q, { u"menu"_q, u"forward"_q, u"quote"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_msg_copy"_q, u"Copy"_q, u"\u041A\u043E\u043F\u0438\u0440\u043E\u0432\u0430\u0442\u044C"_q, { u"menu"_q, u"copy"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_msg_copy_link"_q, u"Copy Link"_q, u"\u041A\u043E\u043F\u0438\u0440\u043E\u0432\u0430\u0442\u044C \u0441\u0441\u044B\u043B\u043A\u0443"_q, { u"menu"_q, u"copy"_q, u"link"_q }, sectionId);
			AddToggle(builder, u"menu_copy_photo"_q, tr::lng_exd_menu_copy_photo(), { u"menu"_q, u"copy"_q, u"photo"_q });
			AddLocalizedToggle(builder, u"menu_msg_copy_frame"_q, u"Copy Frame"_q, u"\u041A\u043E\u043F\u0438\u0440\u043E\u0432\u0430\u0442\u044C \u043A\u0430\u0434\u0440"_q, { u"menu"_q, u"copy"_q, u"frame"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_msg_copy_sticker"_q, u"Copy as Sticker"_q, u"\u041A\u043E\u043F\u0438\u0440\u043E\u0432\u0430\u0442\u044C \u043A\u0430\u043A \u0441\u0442\u0438\u043A\u0435\u0440"_q, { u"menu"_q, u"copy"_q, u"sticker"_q }, sectionId);
			AddToggle(builder, u"menu_details"_q, tr::lng_exd_menu_details(), { u"menu"_q, u"details"_q, u"info"_q });
			AddToggle(builder, u"menu_repeat"_q, tr::lng_exd_menu_repeat(), { u"menu"_q, u"repeat"_q });
			AddLocalizedToggle(builder, u"menu_msg_repeat_copy"_q, u"Repeat as Copy"_q, u"\u041F\u043E\u0432\u0442\u043E\u0440\u0438\u0442\u044C \u043A\u043E\u043F\u0438\u0435\u0439"_q, { u"menu"_q, u"repeat"_q, u"copy"_q }, sectionId);
			AddToggle(builder, u"menu_save"_q, tr::lng_exd_menu_save(), { u"menu"_q, u"save"_q, u"saved"_q });
			AddLocalizedToggle(builder, u"menu_msg_translate"_q, u"Translate"_q, u"\u041F\u0435\u0440\u0435\u0432\u0435\u0441\u0442\u0438"_q, { u"menu"_q, u"translate"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_msg_summarize_ai"_q, u"Summarize (AI)"_q, u"\u041F\u0435\u0440\u0435\u0441\u043A\u0430\u0437\u0430\u0442\u044C (\u0418\u0418)"_q, { u"menu"_q, u"ai"_q, u"summarize"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_msg_bookmark"_q, u"Bookmark"_q, u"\u0412 \u0437\u0430\u043A\u043B\u0430\u0434\u043A\u0438"_q, { u"menu"_q, u"bookmark"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_msg_pin"_q, u"Pin"_q, u"\u0417\u0430\u043A\u0440\u0435\u043F\u0438\u0442\u044C"_q, { u"menu"_q, u"pin"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_msg_select"_q, u"Select"_q, u"\u0412\u044B\u0431\u0440\u0430\u0442\u044C"_q, { u"menu"_q, u"select"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_msg_delete"_q, u"Delete"_q, u"\u0423\u0434\u0430\u043B\u0438\u0442\u044C"_q, { u"menu"_q, u"delete"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_msg_download"_q, u"Download"_q, u"\u0421\u043A\u0430\u0447\u0430\u0442\u044C"_q, { u"menu"_q, u"download"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_msg_speak"_q, u"Speak / Read Aloud"_q, u"\u041E\u0437\u0432\u0443\u0447\u0438\u0442\u044C"_q, { u"menu"_q, u"speak"_q, u"tts"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_msg_report"_q, u"Report"_q, u"\u041F\u043E\u0436\u0430\u043B\u043E\u0432\u0430\u0442\u044C\u0441\u044F"_q, { u"menu"_q, u"report"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_msg_edit"_q, u"Edit"_q, u"\u0418\u0437\u043C\u0435\u043D\u0438\u0442\u044C"_q, { u"menu"_q, u"edit"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_msg_shot"_q, u"Message Shot"_q, u"\u0421\u043A\u0440\u0438\u043D\u0448\u043E\u0442 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F"_q, { u"menu"_q, u"shot"_q, u"image"_q }, sectionId);
			AddToggle(builder, u"menu_history"_q, tr::lng_exd_menu_history(), { u"menu"_q, u"history"_q, u"edit"_q });
			AddLocalizedToggle(builder, u"menu_msg_add_stickers"_q, u"Add to Stickers"_q, u"\u0414\u043E\u0431\u0430\u0432\u0438\u0442\u044C \u0432 \u0441\u0442\u0438\u043A\u0435\u0440\u044B"_q, { u"menu"_q, u"sticker"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_msg_add_favorites"_q, u"Add to Favorites"_q, u"\u0414\u043E\u0431\u0430\u0432\u0438\u0442\u044C \u0432 \u0438\u0437\u0431\u0440\u0430\u043D\u043D\u043E\u0435"_q, { u"menu"_q, u"favorites"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_msg_share"_q, u"Share"_q, u"\u041F\u043E\u0434\u0435\u043B\u0438\u0442\u044C\u0441\u044F"_q, { u"menu"_q, u"share"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_msg_repost_story"_q, u"Repost to Story"_q, u"\u0420\u0435\u043F\u043E\u0441\u0442 \u0432 \u0438\u0441\u0442\u043E\u0440\u0438\u044E"_q, { u"menu"_q, u"story"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_msg_admin_actions"_q, u"Admin Actions"_q, u"\u0414\u0435\u0439\u0441\u0442\u0432\u0438\u044F \u0430\u0434\u043C\u0438\u043D\u0430"_q, { u"menu"_q, u"admin"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_msg_hide"_q, u"Hide Message"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0435"_q, { u"menu"_q, u"hide"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_grouped_message"_q, u"Grouped Message Menu"_q, u"\u041C\u0435\u043D\u044E \u0433\u0440\u0443\u043F\u043F\u044B \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0439"_q, { u"menu"_q, u"grouped"_q, u"album"_q }, sectionId);
		},
		Localized(
			u"Choose which items appear in the message context menu."_q,
			u"\u0412\u044B\u0431\u0435\u0440\u0438\u0442\u0435 \u043F\u0443\u043D\u043A\u0442\u044B, \u043E\u0442\u043E\u0431\u0440\u0430\u0436\u0430\u0435\u043C\u044B\u0435 \u0432 \u043A\u043E\u043D\u0442\u0435\u043A\u0441\u0442\u043D\u043E\u043C \u043C\u0435\u043D\u044E \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F."_q));

	// 2. Chat List Menu
	AddCardSection(
		builder,
		Localized(u"Chat List Menu"_q, u"\u041C\u0435\u043D\u044E \u0441\u043F\u0438\u0441\u043A\u0430 \u0447\u0430\u0442\u043E\u0432"_q),
		[&] {
			AddLocalizedToggle(builder, u"menu_chat_pin"_q, u"Pin"_q, u"\u0417\u0430\u043A\u0440\u0435\u043F\u0438\u0442\u044C"_q, { u"chat"_q, u"menu"_q, u"pin"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_chat_mute"_q, u"Mute"_q, u"\u0411\u0435\u0437 \u0437\u0432\u0443\u043A\u0430"_q, { u"chat"_q, u"menu"_q, u"mute"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_chat_mark_read"_q, u"Mark Read / Unread"_q, u"\u041E\u0442\u043C\u0435\u0442\u0438\u0442\u044C \u043F\u0440\u043E\u0447\u0438\u0442\u0430\u043D\u043D\u044B\u043C"_q, { u"chat"_q, u"menu"_q, u"read"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_chat_archive"_q, u"Archive"_q, u"\u0410\u0440\u0445\u0438\u0432\u0438\u0440\u043E\u0432\u0430\u0442\u044C"_q, { u"chat"_q, u"menu"_q, u"archive"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_chat_folder"_q, u"Add to Folder"_q, u"\u0414\u043E\u0431\u0430\u0432\u0438\u0442\u044C \u0432 \u043F\u0430\u043F\u043A\u0443"_q, { u"chat"_q, u"menu"_q, u"folder"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_chat_hide"_q, u"Hide"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C"_q, { u"chat"_q, u"menu"_q, u"hide"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_chat_leave"_q, u"Leave"_q, u"\u041F\u043E\u043A\u0438\u043D\u0443\u0442\u044C"_q, { u"chat"_q, u"menu"_q, u"leave"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_chat_clear_history"_q, u"Clear History"_q, u"\u041E\u0447\u0438\u0441\u0442\u0438\u0442\u044C \u0438\u0441\u0442\u043E\u0440\u0438\u044E"_q, { u"chat"_q, u"menu"_q, u"clear"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_chat_delete"_q, u"Delete"_q, u"\u0423\u0434\u0430\u043B\u0438\u0442\u044C"_q, { u"chat"_q, u"menu"_q, u"delete"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_chat_ghost_exclude"_q, u"Exclude from Ghost Mode"_q, u"\u0418\u0441\u043A\u043B\u044E\u0447\u0438\u0442\u044C \u0438\u0437 \u0440\u0435\u0436\u0438\u043C\u0430 \u043F\u0440\u0438\u0437\u0440\u0430\u043A\u0430"_q, { u"chat"_q, u"menu"_q, u"ghost"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_chat_keep_locally"_q, u"Keep Locally"_q, u"\u0425\u0440\u0430\u043D\u0438\u0442\u044C \u043B\u043E\u043A\u0430\u043B\u044C\u043D\u043E"_q, { u"chat"_q, u"menu"_q, u"local"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_chat_local_name"_q, u"Set Local Name"_q, u"\u041B\u043E\u043A\u0430\u043B\u044C\u043D\u043E\u0435 \u0438\u043C\u044F"_q, { u"chat"_q, u"menu"_q, u"rename"_q, u"alias"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_chat_add_shortcut"_q, u"Add Shortcut"_q, u"\u0414\u043E\u0431\u0430\u0432\u0438\u0442\u044C \u044F\u0440\u043B\u044B\u043A"_q, { u"chat"_q, u"menu"_q, u"shortcut"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_chat_view_deleted"_q, u"View Deleted Messages"_q, u"\u041F\u0440\u043E\u0441\u043C\u043E\u0442\u0440 \u0443\u0434\u0430\u043B\u0451\u043D\u043D\u044B\u0445"_q, { u"chat"_q, u"menu"_q, u"deleted"_q }, sectionId);
		});

	// 3. ActionBar / Header Buttons
	AddCardSection(
		builder,
		Localized(u"ActionBar & Header Buttons"_q, u"\u041A\u043D\u043E\u043F\u043A\u0438 \u043F\u0430\u043D\u0435\u043B\u0438 \u0434\u0435\u0439\u0441\u0442\u0432\u0438\u0439"_q),
		[&] {
			AddLocalizedToggle(builder, u"menu_header_search"_q, u"Search"_q, u"\u041F\u043E\u0438\u0441\u043A"_q, { u"header"_q, u"actionbar"_q, u"search"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_header_call"_q, u"Call"_q, u"\u0417\u0432\u043E\u043D\u043E\u043A"_q, { u"header"_q, u"actionbar"_q, u"call"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_header_video"_q, u"Video Call"_q, u"\u0412\u0438\u0434\u0435\u043E\u0437\u0432\u043E\u043D\u043E\u043A"_q, { u"header"_q, u"actionbar"_q, u"video"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_header_info"_q, u"Chat Info"_q, u"\u0418\u043D\u0444\u043E\u0440\u043C\u0430\u0446\u0438\u044F \u043E \u0447\u0430\u0442\u0435"_q, { u"header"_q, u"actionbar"_q, u"info"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_header_mute"_q, u"Mute"_q, u"\u0411\u0435\u0437 \u0437\u0432\u0443\u043A\u0430"_q, { u"header"_q, u"actionbar"_q, u"mute"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_header_more"_q, u"More Menu"_q, u"\u041C\u0435\u043D\u044E \u00AB\u0415\u0449\u0451\u00BB"_q, { u"header"_q, u"actionbar"_q, u"more"_q }, sectionId);
		});

	// 4. Profile Buttons
	AddCardSection(
		builder,
		Localized(u"Profile Buttons"_q, u"\u041A\u043D\u043E\u043F\u043A\u0438 \u043F\u0440\u043E\u0444\u0438\u043B\u044F"_q),
		[&] {
			AddLocalizedToggle(builder, u"menu_profile_message"_q, u"Message"_q, u"\u0421\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0435"_q, { u"profile"_q, u"button"_q, u"message"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_profile_call"_q, u"Call"_q, u"\u0417\u0432\u043E\u043D\u043E\u043A"_q, { u"profile"_q, u"button"_q, u"call"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_profile_video"_q, u"Video Call"_q, u"\u0412\u0438\u0434\u0435\u043E\u0437\u0432\u043E\u043D\u043E\u043A"_q, { u"profile"_q, u"button"_q, u"video"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_profile_mute"_q, u"Notifications / Mute"_q, u"\u0423\u0432\u0435\u0434\u043E\u043C\u043B\u0435\u043D\u0438\u044F"_q, { u"profile"_q, u"button"_q, u"mute"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_profile_gift"_q, u"Send Gift"_q, u"\u041F\u043E\u0434\u0430\u0440\u043E\u043A"_q, { u"profile"_q, u"button"_q, u"gift"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_profile_share"_q, u"Share"_q, u"\u041F\u043E\u0434\u0435\u043B\u0438\u0442\u044C\u0441\u044F"_q, { u"profile"_q, u"button"_q, u"share"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_profile_story"_q, u"Story"_q, u"\u0418\u0441\u0442\u043E\u0440\u0438\u044F"_q, { u"profile"_q, u"button"_q, u"story"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_profile_voice_chat"_q, u"Voice Chat"_q, u"\u0413\u043E\u043B\u043E\u0441\u043E\u0432\u043E\u0439 \u0447\u0430\u0442"_q, { u"profile"_q, u"button"_q, u"voice"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_profile_leave"_q, u"Leave"_q, u"\u041F\u043E\u043A\u0438\u043D\u0443\u0442\u044C"_q, { u"profile"_q, u"button"_q, u"leave"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_profile_report"_q, u"Report"_q, u"\u041F\u043E\u0436\u0430\u043B\u043E\u0432\u0430\u0442\u044C\u0441\u044F"_q, { u"profile"_q, u"button"_q, u"report"_q }, sectionId);
		});

	// 5. Media Viewer Menu
	AddCardSection(
		builder,
		Localized(u"Media Viewer Menu"_q, u"\u041C\u0435\u043D\u044E \u043F\u0440\u043E\u0441\u043C\u043E\u0442\u0440\u0449\u0438\u043A\u0430 \u043C\u0435\u0434\u0438\u0430"_q),
		[&] {
			AddLocalizedToggle(builder, u"menu_media_save"_q, u"Save"_q, u"\u0421\u043E\u0445\u0440\u0430\u043D\u0438\u0442\u044C"_q, { u"media"_q, u"viewer"_q, u"save"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_media_forward"_q, u"Forward"_q, u"\u041F\u0435\u0440\u0435\u0441\u043B\u0430\u0442\u044C"_q, { u"media"_q, u"viewer"_q, u"forward"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_media_no_quote_forward"_q, u"Forward without Quote"_q, u"\u041F\u0435\u0440\u0435\u0441\u043B\u0430\u0442\u044C \u0431\u0435\u0437 \u0430\u0432\u0442\u043E\u0440\u0430"_q, { u"media"_q, u"viewer"_q, u"quote"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_media_share"_q, u"Share"_q, u"\u041F\u043E\u0434\u0435\u043B\u0438\u0442\u044C\u0441\u044F"_q, { u"media"_q, u"viewer"_q, u"share"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_media_copy"_q, u"Copy Photo"_q, u"\u041A\u043E\u043F\u0438\u0440\u043E\u0432\u0430\u0442\u044C \u0444\u043E\u0442\u043E"_q, { u"media"_q, u"viewer"_q, u"copy"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_media_copy_frame"_q, u"Copy Frame"_q, u"\u041A\u043E\u043F\u0438\u0440\u043E\u0432\u0430\u0442\u044C \u043A\u0430\u0434\u0440"_q, { u"media"_q, u"viewer"_q, u"frame"_q }, sectionId);
		});

	// 6. Delete Menu & Defaults
	AddCardSection(
		builder,
		Localized(u"Delete Menu & Defaults"_q, u"\u041C\u0435\u043D\u044E \u0443\u0434\u0430\u043B\u0435\u043D\u0438\u044F \u0438 \u043F\u043E\u0432\u0435\u0434\u0435\u043D\u0438\u0435"_q),
		[&] {
			AddLocalizedToggle(builder, u"molten_delete_for_all_default"_q, u"Check 'Delete for everyone' by default"_q, u"\u0423\u0434\u0430\u043B\u044F\u0442\u044C \u0443 \u0432\u0441\u0435\u0445 \u043F\u043E \u0443\u043C\u043E\u043B\u0447\u0430\u043D\u0438\u044E"_q, { u"delete"_q, u"everyone"_q, u"revoke"_q }, sectionId);
			AddToggle(builder, u"hide_copy_toast"_q, tr::lng_exd_hide_copy_toast(), { u"copy"_q, u"toast"_q, u"notification"_q });
			AddLocalizedToggle(builder, u"menu_delete_ban_users"_q, u"Ban Users (default checked)"_q, u"\u0417\u0430\u0431\u043B\u043E\u043A\u0438\u0440\u043E\u0432\u0430\u0442\u044C \u043F\u043E\u043B\u044C\u0437\u043E\u0432\u0430\u0442\u0435\u043B\u044F"_q, { u"delete"_q, u"ban"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_delete_report_spam"_q, u"Report Spam (default checked)"_q, u"\u041F\u043E\u0436\u0430\u043B\u043E\u0432\u0430\u0442\u044C\u0441\u044F \u043D\u0430 \u0441\u043F\u0430\u043C"_q, { u"delete"_q, u"spam"_q, u"report"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_delete_all"_q, u"Delete All Messages (default checked)"_q, u"\u0423\u0434\u0430\u043B\u0438\u0442\u044C \u0432\u0441\u0435 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F"_q, { u"delete"_q, u"all"_q }, sectionId);
			AddLocalizedToggle(builder, u"menu_delete_common_groups"_q, u"Delete in Common Groups"_q, u"\u0423\u0434\u0430\u043B\u044F\u0442\u044C \u0432 \u043E\u0431\u0449\u0438\u0445 \u0433\u0440\u0443\u043F\u043F\u0430\u0445"_q, { u"delete"_q, u"common"_q, u"groups"_q }, sectionId);
		});
}

// Gap #49: Full Hide Elements matrix matching Android OpenExteraHideElementsActivity
void FillHideElementsPage(Builder::SectionBuilder &builder) {
	const auto controller = builder.controller();
	const auto sectionId = ExdHideElementsId();

	// 1. Chat List & Navigation
	AddCardSection(
		builder,
		Localized(u"Chat List & Navigation"_q, u"\u0421\u043F\u0438\u0441\u043E\u043A \u0447\u0430\u0442\u043E\u0432 \u0438 \u043D\u0430\u0432\u0438\u0433\u0430\u0446\u0438\u044F"_q),
		[&] {
			AddCoreToggle(
				builder,
				u"exd/hide_fab"_q,
				Localized(
					u"Hide Floating Action Button (FAB)"_q,
					u"\u0421\u043A\u0440\u044B\u0442\u044C \u043F\u043B\u0430\u0432\u0430\u044E\u0449\u0443\u044E \u043A\u043D\u043E\u043F\u043A\u0443 (FAB)"_q),
				[] { return !Exd::Bool(u"fab_enabled"_q); },
				[](bool hidden) {
					Exd::Config::Instance().setBool(u"fab_enabled"_q, !hidden);
					Exd::Md3::RepaintAll();
				});
			Reg(u"Hide Floating Action Button (FAB)"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u043F\u043B\u0430\u0432\u0430\u044E\u0449\u0443\u044E \u043A\u043D\u043E\u043F\u043A\u0443 (FAB)"_q, u"hide fab button"_q, sectionId, u"exd/hide_fab"_q);

			AddLocalizedToggle(builder, u"hide_search_bar"_q, u"Hide Search Bar"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u0441\u0442\u0440\u043E\u043A\u0443 \u043F\u043E\u0438\u0441\u043A\u0430"_q, { u"hide"_q, u"search"_q, u"bar"_q }, sectionId);
			AddToggle(builder, u"hide_stories"_q, tr::lng_exd_hide_stories(), { u"hide"_q, u"stories"_q });
			if (controller) {
				AddCoreToggle(
					builder,
					u"exd/hide_archive_in_list"_q,
					tr::lng_exd_hide_archive(),
					[=] { return controller->session().settings().archiveInMainMenu(); },
					[=](bool value) {
						auto &settings = controller->session().settings();
						if (settings.archiveInMainMenu() != value) {
							settings.setArchiveInMainMenu(value);
							controller->session().saveSettingsDelayed();
						}
					});
			}
			AddToggle(builder, u"hide_all_chats"_q, tr::lng_exd_hide_all_chats(), { u"hide"_q, u"all"_q, u"chats"_q, u"folder"_q });
			AddLocalizedToggle(builder, u"hide_mute_icon"_q, u"Hide Mute Icon"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u0438\u043A\u043E\u043D\u043A\u0443 \u0431\u0435\u0437 \u0437\u0432\u0443\u043A\u0430"_q, { u"hide"_q, u"mute"_q, u"icon"_q }, sectionId);
			AddLocalizedToggle(builder, u"hide_action_bar_status"_q, u"Hide ActionBar Emoji Status"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u0441\u0442\u0430\u0442\u0443\u0441 \u0432 \u0448\u0430\u043F\u043A\u0435"_q, { u"hide"_q, u"status"_q, u"header"_q }, sectionId);
			AddLocalizedToggle(builder, u"chip_folders_hide_counter"_q, u"Hide Counters on Chip Folders"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u0441\u0447\u0451\u0442\u0447\u0438\u043A\u0438 \u043D\u0430 \u043F\u0430\u043F\u043A\u0430\u0445-\u0447\u0438\u043F\u0430\u0445"_q, { u"hide"_q, u"chip"_q, u"folders"_q, u"counter"_q }, sectionId);
			AddToggle(builder, u"feed_hide_avatars"_q, tr::lng_molten_feed_hide_avatars(), { u"hide"_q, u"feed"_q, u"avatars"_q });
		});

	// 2. Profile & Identity
	AddCardSection(
		builder,
		Localized(u"Profile & Identity"_q, u"\u041F\u0440\u043E\u0444\u0438\u043B\u044C"_q),
		[&] {
			AddToggle(builder, u"hide_phone"_q, tr::lng_exd_hide_phone(), { u"hide"_q, u"phone"_q, u"number"_q });
			AddToggle(builder, u"hide_status"_q, tr::lng_exd_hide_status(), { u"hide"_q, u"status"_q, u"emoji"_q });
			AddLocalizedToggle(builder, u"hide_spam_emoji_status"_q, u"Hide Spam Emoji Statuses"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u0441\u043F\u0430\u043C-\u044D\u043C\u043E\u0434\u0437\u0438 \u0441\u0442\u0430\u0442\u0443\u0441\u044B"_q, { u"hide"_q, u"spam"_q, u"emoji"_q, u"status"_q }, sectionId);
		});

	// 3. Messages & In Chats
	AddCardSection(
		builder,
		Localized(u"In Chats & Messages"_q, u"\u0412 \u0447\u0430\u0442\u0430\u0445 \u0438 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F\u0445"_q),
		[&] {
			AddToggle(builder, u"hide_reactions_private"_q, tr::lng_exd_hide_reactions_private(), { u"hide"_q, u"reactions"_q, u"private"_q });
			AddToggle(builder, u"hide_reactions_groups"_q, tr::lng_exd_hide_reactions_groups(), { u"hide"_q, u"reactions"_q, u"groups"_q });
			AddToggle(builder, u"hide_reactions_channels"_q, tr::lng_exd_hide_reactions_channels(), { u"hide"_q, u"reactions"_q, u"channels"_q });
			AddToggle(builder, u"hide_share_button"_q, tr::lng_exd_hide_share(), { u"hide"_q, u"share"_q, u"button"_q });
			AddToggle(builder, u"hide_send_as"_q, tr::lng_exd_hide_send_as(), { u"hide"_q, u"send"_q, u"as"_q });
			AddToggle(builder, u"hide_gift_button"_q, tr::lng_molten_hide_gift_button(), { u"hide"_q, u"gift"_q, u"button"_q });
			AddLocalizedToggle(builder, u"hide_channel_search_button"_q, u"Hide Channel Search Button"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u043A\u043D\u043E\u043F\u043A\u0443 \u043F\u043E\u0438\u0441\u043A\u0430 \u0432 \u043A\u0430\u043D\u0430\u043B\u0435"_q, { u"hide"_q, u"channel"_q, u"search"_q }, sectionId);
			AddLocalizedToggle(builder, u"hide_call_button"_q, u"Hide Call Button"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u043A\u043D\u043E\u043F\u043A\u0443 \u0437\u0432\u043E\u043D\u043A\u0430"_q, { u"hide"_q, u"call"_q, u"button"_q }, sectionId);
			AddLocalizedToggle(builder, u"hide_money_button"_q, u"Hide Money / Stars Button"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u043A\u043D\u043E\u043F\u043A\u0443 \u043F\u0435\u0440\u0435\u0432\u043E\u0434\u043E\u0432 / \u0437\u0432\u0451\u0437\u0434"_q, { u"hide"_q, u"money"_q, u"stars"_q }, sectionId);
			AddLocalizedToggle(builder, u"hide_camera_tile"_q, u"Hide Camera Tile"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u043F\u043B\u0438\u0442\u043A\u0443 \u043A\u0430\u043C\u0435\u0440\u044B"_q, { u"hide"_q, u"camera"_q, u"tile"_q }, sectionId);
			AddLocalizedToggle(builder, u"disable_trending_stickers"_q, u"Disable Trending Stickers"_q, u"\u041E\u0442\u043A\u043B\u044E\u0447\u0438\u0442\u044C \u043F\u043E\u043F\u0443\u043B\u044F\u0440\u043D\u044B\u0435 \u0441\u0442\u0438\u043A\u0435\u0440\u044B"_q, { u"disable"_q, u"trending"_q, u"stickers"_q }, sectionId);
			AddToggle(builder, u"disable_greeting_sticker"_q, tr::lng_exd_disable_greeting(), { u"disable"_q, u"greeting"_q, u"sticker"_q });
			AddLocalizedToggle(builder, u"hide_floating_date"_q, u"Hide Floating Date"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u043F\u043B\u0430\u0432\u0430\u044E\u0449\u0443\u044E \u0434\u0430\u0442\u0443"_q, { u"hide"_q, u"floating"_q, u"date"_q }, sectionId);
			AddLocalizedToggle(builder, u"hide_pinned_by_default"_q, u"Hide Pinned Bar by Default"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u0437\u0430\u043A\u0440\u0435\u043F \u043F\u043E \u0443\u043C\u043E\u043B\u0447\u0430\u043D\u0438\u044E"_q, { u"hide"_q, u"pinned"_q, u"bar"_q }, sectionId);
			AddToggle(builder, u"disable_colorful_replies"_q, tr::lng_exd_disable_colorful_replies(), { u"disable"_q, u"colorful"_q, u"replies"_q });
		});

	// 4. Telegram AI
	AddCardSection(
		builder,
		Localized(u"Telegram AI"_q, u"\u0418\u0418 Telegram"_q),
		[&] {
			AddToggle(builder, u"disable_telegram_ai"_q, tr::lng_exd_disable_ai(), { u"hide"_q, u"disable"_q, u"ai"_q, u"telegram"_q });
			AddLocalizedToggle(builder, u"hide_ai_editor"_q, u"Hide AI Text Editor"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u0418\u0418-\u0440\u0435\u0434\u0430\u043A\u0442\u043E\u0440 \u0442\u0435\u043A\u0441\u0442\u0430"_q, { u"hide"_q, u"ai"_q, u"editor"_q }, sectionId);
			AddLocalizedToggle(builder, u"hide_ai_summary"_q, u"Hide AI Message Summary"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u0418\u0418-\u0441\u0432\u043E\u0434\u043A\u0443 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0439"_q, { u"hide"_q, u"ai"_q, u"summary"_q }, sectionId);
			AddLocalizedToggle(builder, u"hide_ai_iv_summary"_q, u"Hide AI Instant View Summary"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u0418\u0418-\u0441\u0432\u043E\u0434\u043A\u0443 Instant View"_q, { u"hide"_q, u"ai"_q, u"iv"_q }, sectionId);
		});

	// 5. Premium Elements (8 toggles matching Android)
	AddCardSection(
		builder,
		Localized(u"Premium Elements"_q, u"\u042D\u043B\u0435\u043C\u0435\u043D\u0442\u044B Premium"_q),
		[&] {
			AddLocalizedToggle(builder, u"hide_premium_emoji_status"_q, u"Hide Premium Emoji Status"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u044D\u043C\u043E\u0434\u0437\u0438-\u0441\u0442\u0430\u0442\u0443\u0441 Premium"_q, { u"hide"_q, u"premium"_q, u"status"_q }, sectionId);
			AddLocalizedToggle(builder, u"hide_premium_emoji_in_replies"_q, u"Hide Emoji in Replies"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u044D\u043C\u043E\u0434\u0437\u0438 \u0432 \u043E\u0442\u0432\u0435\u0442\u0430\u0445"_q, { u"hide"_q, u"premium"_q, u"replies"_q, u"emoji"_q }, sectionId);
			AddLocalizedToggle(builder, u"hide_premium_colors_in_replies"_q, u"Hide Custom Colors in Replies"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u0446\u0432\u0435\u0442\u0430 \u0432 \u043E\u0442\u0432\u0435\u0442\u0430\u0445"_q, { u"hide"_q, u"premium"_q, u"replies"_q, u"color"_q }, sectionId);
			AddLocalizedToggle(builder, u"hide_premium_wallpapers"_q, u"Hide Custom Wallpapers"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u043F\u043E\u043B\u044C\u0437\u043E\u0432\u0430\u0442\u0435\u043B\u044C\u0441\u043A\u0438\u0435 \u043E\u0431\u043E\u0438"_q, { u"hide"_q, u"premium"_q, u"wallpaper"_q }, sectionId);
			AddLocalizedToggle(builder, u"hide_premium_video_avatars"_q, u"Hide Video Avatars"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u0432\u0438\u0434\u0435\u043E\u0430\u0432\u0430\u0442\u0430\u0440\u044B"_q, { u"hide"_q, u"premium"_q, u"video"_q, u"avatar"_q }, sectionId);
			AddLocalizedToggle(builder, u"hide_premium_star_reactions"_q, u"Hide Star Reactions"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u0440\u0435\u0430\u043A\u0446\u0438\u0438 \u0437\u0432\u0451\u0437\u0434\u0430\u043C\u0438"_q, { u"hide"_q, u"premium"_q, u"stars"_q, u"reaction"_q }, sectionId);
			AddLocalizedToggle(builder, u"hide_premium_sticker_effects"_q, u"Hide Sticker Effects"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u044D\u0444\u0444\u0435\u043A\u0442\u044B \u0441\u0442\u0438\u043A\u0435\u0440\u043E\u0432"_q, { u"hide"_q, u"premium"_q, u"sticker"_q }, sectionId);
			AddLocalizedToggle(builder, u"hide_premium_boosts"_q, u"Hide Boosts"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u0431\u0443\u0441\u0442\u044B"_q, { u"hide"_q, u"premium"_q, u"boosts"_q }, sectionId);
		});

	// 6. Settings Sections
	AddCardSection(
		builder,
		Localized(u"Settings Sections"_q, u"\u0420\u0430\u0437\u0434\u0435\u043B\u044B \u043D\u0430\u0441\u0442\u0440\u043E\u0435\u043A"_q),
		[&] {
			AddLocalizedToggle(builder, u"hide_settings_accounts"_q, u"Hide Accounts Row"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u0440\u0430\u0437\u0434\u0435\u043B \u00AB\u0410\u043A\u043A\u0430\u0443\u043D\u0442\u044B\u00BB"_q, { u"hide"_q, u"settings"_q, u"accounts"_q }, sectionId);
			AddLocalizedToggle(builder, u"hide_settings_premium"_q, u"Hide Premium Row"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u0440\u0430\u0437\u0434\u0435\u043B \u00ABPremium\u00BB"_q, { u"hide"_q, u"settings"_q, u"premium"_q }, sectionId);
			AddLocalizedToggle(builder, u"hide_settings_help"_q, u"Hide Help Row"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u0440\u0430\u0437\u0434\u0435\u043B \u00AB\u041F\u043E\u043C\u043E\u0449\u044C\u00BB"_q, { u"hide"_q, u"settings"_q, u"help"_q }, sectionId);
		});
}

// Gaps #45 & #61: Full inline Channel Feed settings
void FillFeedPage(Builder::SectionBuilder &builder) {
	const auto controller = builder.controller();
	const auto sectionId = ExdFeedId();

	// 1. General Feed Options
	AddCardSection(
		builder,
		tr::lng_exd_feed_settings(),
		[&] {
			AddToggle(builder, u"feed_in_menu"_q, tr::lng_exd_feed_in_menu(), { u"feed"_q, u"menu"_q });
			AddToggle(builder, u"feed_unread_counter"_q, tr::lng_exd_feed_counter(), { u"feed"_q, u"unread"_q, u"counter"_q });
			AddToggle(builder, u"feed_include_archived"_q, tr::lng_exd_feed_archived(), { u"feed"_q, u"archived"_q });
			AddToggle(builder, u"feed_subscriptions_only"_q, tr::lng_molten_feed_subscriptions_only(), { u"feed"_q, u"subscriptions"_q });
			AddToggle(builder, u"feed_hide_avatars"_q, tr::lng_molten_feed_hide_avatars(), { u"feed"_q, u"hide"_q, u"avatars"_q });
			Reg(u"Channel Feed"_q, u"\u041B\u0435\u043D\u0442\u0430 \u043A\u0430\u043D\u0430\u043B\u043E\u0432"_q, u"feed channel unread archive subscriptions avatars"_q, sectionId, u"feed_in_menu"_q);
		},
		Localized(
			u"Configure how Channel Feed collects and displays posts."_q,
			u"\u041D\u0430\u0441\u0442\u0440\u043E\u0439\u0442\u0435 \u0441\u0431\u043E\u0440 \u0438 \u043E\u0442\u043E\u0431\u0440\u0430\u0436\u0435\u043D\u0438\u0435 \u043F\u043E\u0441\u0442\u043E\u0432 \u0432 \u043B\u0435\u043D\u0442\u0435 \u043A\u0430\u043D\u0430\u043B\u043E\u0432."_q));

	// 2. Posts & Widgets
	AddCardSection(
		builder,
		Localized(u"Posts & Widgets"_q, u"\u041F\u043E\u0441\u0442\u044B \u0438 \u0432\u0438\u0434\u0436\u0435\u0442\u044B"_q),
		[&] {
			AddToggle(builder, u"feed_wide_posts"_q, tr::lng_exd_feed_wide(), { u"feed"_q, u"wide"_q, u"posts"_q });
			AddLocalizedSubtitleToggle(
				builder,
				u"wide_posts"_q,
				u"Wide Channel Posts"_q,
				u"\u0428\u0438\u0440\u043E\u043A\u0438\u0435 \u043F\u043E\u0441\u0442\u044B \u0432 \u043A\u0430\u043D\u0430\u043B\u0430\u0445"_q,
				u"Expand channel post bubbles to use available width."_q,
				u"\u0420\u0430\u0441\u0448\u0438\u0440\u044F\u0442\u044C \u043F\u0443\u0437\u044B\u0440\u0438 \u043F\u043E\u0441\u0442\u043E\u0432 \u043D\u0430 \u0432\u0441\u044E \u0434\u043E\u0441\u0442\u0443\u043F\u043D\u0443\u044E \u0448\u0438\u0440\u0438\u043D\u0443."_q,
				{ u"wide"_q, u"posts"_q, u"channel"_q },
				sectionId);
			AddLocalizedSubtitleToggle(
				builder,
				u"auto_run_widgets"_q,
				u"Auto-Run Widgets"_q,
				u"\u0410\u0432\u0442\u043E\u0437\u0430\u043F\u0443\u0441\u043A \u0432\u0438\u0434\u0436\u0435\u0442\u043E\u0432"_q,
				u"Automatically initialize interactive widgets in channel posts."_q,
				u"\u0410\u0432\u0442\u043E\u043C\u0430\u0442\u0438\u0447\u0435\u0441\u043A\u0438 \u0437\u0430\u043F\u0443\u0441\u043A\u0430\u0442\u044C \u0438\u043D\u0442\u0435\u0440\u0430\u043A\u0442\u0438\u0432\u043D\u044B\u0435 \u0432\u0438\u0434\u0436\u0435\u0442\u044B \u0432 \u043F\u043E\u0441\u0442\u0430\u0445."_q,
				{ u"widgets"_q, u"auto"_q, u"run"_q, u"feed"_q },
				sectionId);
		});

	// 3. Categories & Channels Manager
	AddCardSection(
		builder,
		tr::lng_exd_feed_categories(),
		[&] {
			builder.addButton({
				.id = u"exd/feed_open"_q,
				.title = tr::lng_exd_feed(),
				.icon = M3Icon(&st::menuIconChannel, kM3Orange),
				.onClick = [=] {
					if (controller) {
						Exd::ShowChannelFeed(controller);
					}
				},
				.keywords = { u"feed"_q, u"open"_q, u"channel"_q },
			});
			const auto categories = Exd::FeedCategoriesSummary();
			for (auto i = 0; i != int(categories.size()); ++i) {
				builder.addButton({
					.id = u"exd/feed_cat_"_q + QString::number(i),
					.title = rpl::single(categories[i].title),
					.icon = M3Icon(&st::menuIconTagFilter, kM3SkyBlue),
					.label = rpl::single(QString::number(categories[i].count)),
					.onClick = [=] {
						if (controller) {
							Exd::ShowFeedCategoryEditor(controller, i);
						}
					},
					.keywords = { u"feed"_q, u"category"_q },
				});
			}
			builder.addButton({
				.id = u"exd/feed_cat_new"_q,
				.title = tr::lng_exd_feed_category_new(),
				.icon = M3Icon(&st::menuIconAdd, kM3Green),
				.onClick = [=] {
					if (controller) {
						Exd::ShowFeedCategoryEditor(controller, -1);
					}
				},
				.keywords = { u"feed"_q, u"category"_q, u"new"_q, u"add"_q },
			});
			if (controller) {
				const auto counts = Exd::FeedShownCounts(&controller->session());
				builder.addButton({
					.id = u"exd/feed_shown_channels"_q,
					.title = tr::lng_exd_feed_shown(),
					.icon = M3Icon(&st::menuIconSelect, kM3RoyalBlue),
					.label = rpl::single(tr::lng_exd_feed_shown_count(
						tr::now,
						lt_shown,
						QString::number(counts.first),
						lt_total,
						QString::number(counts.second))),
					.onClick = [=] {
						Exd::ShowFeedShownChannelsPicker(controller);
					},
					.keywords = { u"feed"_q, u"channels"_q, u"shown"_q },
				});
			}
			Reg(u"Feed Categories & Channels"_q, u"\u041A\u0430\u0442\u0435\u0433\u043E\u0440\u0438\u0438 \u0438 \u043A\u0430\u043D\u0430\u043B\u044B \u043B\u0435\u043D\u0442\u044B"_q, u"feed categories channels manager"_q, sectionId, u"exd/feed_cat_new"_q);
		},
		tr::lng_exd_feed_categories_about());
}

} // namespace Settings::ExdUi
