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

	// Message Menu (live controls only)
	AddCardSection(
		builder,
		Localized(u"Message Menu"_q, u"\u041C\u0435\u043D\u044E \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F"_q),
		[&] {
			AddToggle(builder, u"menu_copy_photo"_q, tr::lng_exd_menu_copy_photo(), { u"menu"_q, u"copy"_q, u"photo"_q });
			AddToggle(builder, u"menu_details"_q, tr::lng_exd_menu_details(), { u"menu"_q, u"details"_q, u"info"_q });
			AddToggle(builder, u"menu_repeat"_q, tr::lng_exd_menu_repeat(), { u"menu"_q, u"repeat"_q });
			AddToggle(builder, u"menu_save"_q, tr::lng_exd_menu_save(), { u"menu"_q, u"save"_q, u"saved"_q });
			AddToggle(builder, u"menu_history"_q, tr::lng_exd_menu_history(), { u"menu"_q, u"history"_q, u"edit"_q });
		},
		Localized(
			u"Choose which extra items appear in the message context menu."_q,
			u"\u0412\u044B\u0431\u0435\u0440\u0438\u0442\u0435 \u0434\u043E\u043F\u043E\u043B\u043D\u0438\u0442\u0435\u043B\u044C\u043D\u044B\u0435 \u043F\u0443\u043D\u043A\u0442\u044B \u043A\u043E\u043D\u0442\u0435\u043A\u0441\u0442\u043D\u043E\u0433\u043E \u043C\u0435\u043D\u044E \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F."_q));

	// Delete Menu & Defaults (live controls only)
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

// Hide Elements (live controls only, zero duplicates)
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
			AddLocalizedToggle(builder, u"chip_folders_hide_counter"_q, u"Hide Counters on Chip Folders"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u0441\u0447\u0451\u0442\u0447\u0438\u043A\u0438 \u043D\u0430 \u043F\u0430\u043F\u043A\u0430\u0445-\u0447\u0438\u043F\u0430\u0445"_q, { u"hide"_q, u"chip"_q, u"folders"_q, u"counter"_q }, sectionId);
		});

	// 2. Profile & Identity
	AddCardSection(
		builder,
		Localized(u"Profile & Identity"_q, u"\u041F\u0440\u043E\u0444\u0438\u043B\u044C"_q),
		[&] {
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
			AddToggle(builder, u"disable_greeting_sticker"_q, tr::lng_exd_disable_greeting(), { u"disable"_q, u"greeting"_q, u"sticker"_q });
			AddToggle(builder, u"disable_colorful_replies"_q, tr::lng_exd_disable_colorful_replies(), { u"disable"_q, u"colorful"_q, u"replies"_q });
		});

	// 4. Telegram AI
	AddCardSection(
		builder,
		Localized(u"Telegram AI"_q, u"\u0418\u0418 Telegram"_q),
		[&] {
			AddToggle(builder, u"disable_telegram_ai"_q, tr::lng_exd_disable_ai(), { u"hide"_q, u"disable"_q, u"ai"_q, u"telegram"_q });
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
