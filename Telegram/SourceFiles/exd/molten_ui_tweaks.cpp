/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "exd/molten_ui_tweaks.h"
#include <QtCore/QFileInfo>
#include <QtGui/QFontDatabase>
#include <QtWidgets/QApplication>
#include <QtWidgets/QFileDialog>
#include "main/main_session.h"
#include "main/main_session_settings.h"

#include "base/weak_ptr.h"
#include "exd/exd_ai_chat_section.h"
#include "exd/exd_config.h"
#include "exd/exd_feed.h"
#include "exd/exd_full_player.h"
#include "exd/exd_md3.h"
#include "exd/exd_plugins_ui.h"
#include "exd/exd_streamer.h"
#include "exd/molten_ai_extras.h"
#include "exd/molten_avatar_shapes.h"
#include "exd/molten_backup.h"
#include "exd/molten_bot_sync.h"
#include "exd/molten_chat_extras.h"
#include "exd/molten_custom_commands.h"
#include "exd/molten_device_spoof.h"
#include "exd/molten_fab.h"
#include "exd/molten_icon_packs.h"
#include "exd/molten_inline_math.h"
#include "exd/molten_nowplaying.h"
#include "exd/molten_pillstack.h"
#include "exd/molten_playlists.h"
#include "exd/molten_plugin_store.h"
#include "exd/molten_songrec.h"
#include "exd/molten_tor.h"
#include "exd/molten_voice_changer.h"
#include "exd/molten_vosk.h"
#include "lang/lang_keys.h"
#include "settings/sections/settings_exd.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "ui/abstract_button.h"
#include "ui/layers/generic_box.h"
#include "ui/style/style_core_font.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <QtCore/QPointer>

namespace Exd::UiTweaks {
namespace {

[[nodiscard]] bool IsRuLocale() {
	return Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
}

void AddConfigToggle(
		not_null<Ui::VerticalLayout*> card,
		const QString &key,
		const QString &ru,
		const QString &en) {
	const auto isRu = IsRuLocale();
	Exd::Md3::AddCardToggle(
		card,
		isRu ? ru : en,
		Exd::Bool(key),
		[=](bool value) { Exd::Config::Instance().setBool(key, value); });
}

void OpenIndexedSetting(
		not_null<Window::SessionController*> controller,
		const QString &id) {
	if (id == u"ui_style_preset"_q) {
		Exd::Md3::ShowUiStylePresetBox(controller);
	} else if (id == u"md3_settings"_q) {
		Exd::Md3::ShowSettingsBox(controller);
	} else if (id == u"monet"_q) {
		Exd::Md3::ShowMonetColorBox(controller);
	} else if (id == u"liquid_glass"_q) {
		Exd::Md3::ShowLiquidGlassBox(controller);
	} else if (id == u"controls_style"_q) {
		Exd::Md3::ShowControlsStyleBox(controller);
	} else if (id == u"avatar_shapes"_q) {
		Exd::AvatarShapes::ShowSettingsBox(controller);
	} else if (id == u"glass_bubbles"_q) {
		Exd::GlassBubbles::ShowSettingsBox(controller);
	} else if (id == u"chip_folders"_q) {
		Exd::Md3::ShowChipFoldersBox(controller);
	} else if (id == u"fab"_q) {
		Exd::Fab::ShowSettingsBox(controller);
	} else if (id == u"pillstack"_q) {
		Exd::PillStack::ShowSettingsBox(controller);
	} else if (id == u"custom_pills"_q) {
		Exd::PillStack::ShowCustomPillsBox(controller);
	} else if (id == u"voice_changer"_q) {
		Exd::VoiceChanger::ShowSettingsBox(controller);
	} else if (id == u"device_spoof"_q) {
		Exd::DeviceSpoof::ShowSettingsBox(controller);
	} else if (id == u"now_playing"_q) {
		Exd::NowPlaying::ShowSettingsBox(controller);
	} else if (id == u"songrec"_q) {
		Exd::SongRec::ShowSettingsBox(controller);
	} else if (id == u"playlists"_q) {
		Exd::Playlists::ShowPlaylistsBox(controller);
	} else if (id == u"full_player"_q) {
		Exd::FullPlayer::ShowSettingsBox(controller);
	} else if (id == u"bookmarks"_q) {
		Exd::ChatExtras::ShowBookmarksBox(controller);
	} else if (id == u"local_names"_q) {
		Exd::ChatExtras::ShowLocalNamesManagerBox(controller);
	} else if (id == u"regex_filters"_q) {
		Exd::ChatExtras::ShowRegexFiltersBox(controller);
	} else if (id == u"chat_extras"_q) {
		Exd::ChatExtras::ShowSettingsBox(controller);
	} else if (id == u"ghost_mode"_q) {
		controller->showSettings(Settings::ExdPrivacyId());
	} else if (id == u"streamer_mode"_q) {
		Exd::Streamer::ShowSettings(controller);
	} else if (id == u"tor"_q) {
		Exd::Tor::ShowSettingsBox(controller);
	} else if (id == u"backup"_q) {
		Exd::MoltenBackup::ShowBackupBox(controller);
	} else if (id == u"plugins"_q) {
		Exd::Plugins::ShowPluginsWindow(controller);
	} else if (id == u"plugin_store"_q) {
		Exd::Plugins::ShowPluginStoreWindow(controller);
	} else if (id == u"ai_chat"_q) {
		Exd::ShowAiChatSection(controller);
	} else if (id == u"ai_catalog"_q) {
		Exd::AiExtras::ShowAiCatalogBox(controller);
	} else if (id == u"icon_packs"_q) {
		Exd::IconPacks::ShowIconPacksBox(controller);
	} else if (id == u"builtin_icon_packs"_q) {
		Exd::Md3::ShowIconPacksBox(controller);
	} else if (id == u"custom_font"_q) {
		ShowCustomFontBox(controller);
	} else if (id == u"profile_styling"_q) {
		Exd::MoltenBotSync::ShowProfileStylingBox(controller);
	} else if (id == u"channel_feed"_q) {
		controller->showSettings(Settings::ExdFeedId());
	} else if (id == u"inline_math"_q) {
		Exd::InlineMath::ShowSettingsBox(controller);
	} else if (id == u"custom_commands"_q) {
		Exd::MoltenCommands::ShowSettingsBox(controller);
	} else if (id == u"vosk"_q) {
		Exd::Vosk::ShowSettingsBox(controller);
	} else if (id == u"hide_elements"_q) {
		controller->showSettings(Settings::ExdHideElementsId());
	} else if (id == u"menus_buttons"_q) {
		controller->showSettings(Settings::ExdMenusButtonsId());
	} else if (id == u"whats_new"_q) {
		ShowWhatsNewBox(controller);
	}
}

} // namespace

std::vector<SettingIndexEntry> SettingsIndex() {
	return {
		{ u"ui_style_preset"_q, u"UI Style Preset"_q, u"Пресет стиля интерфейса"_q, u"preset style md3 expressive liquid glass classic default telegram"_q, true },
		{ u"md3_settings"_q, u"Material Design 3"_q, u"Material Design 3"_q, u"md3 material expressive switches sliders m3 list items"_q, false },
		{ u"monet"_q, u"Monet Dynamic Colors"_q, u"Динамические цвета Monet"_q, u"monet palette theme accent amoled contrast color"_q, true },
		{ u"liquid_glass"_q, u"Liquid Glass"_q, u"Liquid Glass (стекло)"_q, u"glass blur opacity refraction rim frosted"_q, true },
		{ u"controls_style"_q, u"Switches, Sliders & Dividers"_q, u"Стиль переключателей и слайдеров"_q, u"switches sliders dividers controls seekbar"_q, false },
		{ u"avatar_shapes"_q, u"MD3 Avatar Shapes"_q, u"Формы аватаров MD3"_q, u"avatar shapes squircle clover circle peer"_q, true },
		{ u"glass_bubbles"_q, u"Glass Message Bubbles"_q, u"Стеклянные пузыри сообщений"_q, u"glass bubbles messages frosted blur"_q, false },
		{ u"chip_folders"_q, u"Chip Folders"_q, u"Папки-чипы"_q, u"folders chips tabs sidebar startup"_q, false },
		{ u"fab"_q, u"Floating Action Button (FAB)"_q, u"Плавающая кнопка (FAB)"_q, u"fab speed dial action button shape"_q, true },
		{ u"pillstack"_q, u"PillStack Status Bar"_q, u"Панель статуса PillStack"_q, u"pillstack ping speed ram weather rates btc"_q, false },
		{ u"custom_pills"_q, u"Custom HTTP/JSON Pills"_q, u"Кастомные HTTP/JSON пилюли"_q, u"pillstack custom json http api"_q, false },
		{ u"voice_changer"_q, u"Voice Changer & Pitch Shifter"_q, u"Изменение голоса"_q, u"voice changer pitch dsp robot glitch echo"_q, false },
		{ u"device_spoof"_q, u"Device & Session Spoofing"_q, u"Подмена устройства и сессии"_q, u"spoof device model system version mtproto"_q, false },
		{ u"now_playing"_q, u"Now Playing & Last.fm Status"_q, u"Статус «Сейчас играет» и Last.fm"_q, u"music now playing lastfm bio status"_q, false },
		{ u"songrec"_q, u"Song Recognition (Shazam / AudD)"_q, u"Распознавание музыки"_q, u"songrec shazam audd recognize music track"_q, false },
		{ u"playlists"_q, u"Local Audio Playlists"_q, u"Локальные плейлисты"_q, u"playlists music audio tracks queue"_q, false },
		{ u"full_player"_q, u"Full Audio Player & Lyrics"_q, u"Аудиоплеер и тексты песен"_q, u"player lyrics seekbar wavy cover sleep timer"_q, false },
		{ u"bookmarks"_q, u"Local Message Bookmarks"_q, u"Закладки сообщений"_q, u"bookmarks saved messages pin"_q, true },
		{ u"local_names"_q, u"Local Peer Names"_q, u"Локальные имена чатов"_q, u"local names rename alias contact peer"_q, true },
		{ u"regex_filters"_q, u"Regex Message Filters"_q, u"Regex-фильтры сообщений"_q, u"regex filter spam hide collapse"_q, true },
		{ u"chat_extras"_q, u"Double-Tap & Message Actions"_q, u"Двойной клик и действия в чате"_q, u"double tap reaction reply delete animation"_q, false },
		{ u"ghost_mode"_q, u"Ghost Mode & Anti-Delete"_q, u"Режим призрака и история"_q, u"ghost privacy anti delete edit history offline typing"_q, false },
		{ u"streamer_mode"_q, u"Streamer Mode"_q, u"Режим стримера"_q, u"streamer privacy hide blur capture hotkey"_q, false },
		{ u"tor"_q, u"Built-in Tor Proxy"_q, u"Встроенный Tor-прокси"_q, u"tor socks5 proxy onion privacy port"_q, true },
		{ u"backup"_q, u"Backup & Migration"_q, u"Бэкап и миграция"_q, u"backup export import aes migration db json"_q, true },
		{ u"plugins"_q, u"Python Plugins Manager"_q, u"Менеджер Python-плагинов"_q, u"plugins python scripts guard safe mode"_q, false },
		{ u"plugin_store"_q, u"Plugin Store & Repositories"_q, u"Магазин плагинов и репозитории"_q, u"plugins store repo channels risk guard"_q, true },
		{ u"ai_chat"_q, u"AI Chat"_q, u"ИИ-чат"_q, u"ai chat assistant llm gpt claude gemini"_q, false },
		{ u"ai_catalog"_q, u"AI Models Catalog & Providers"_q, u"Каталог ИИ-моделей"_q, u"ai gemini perplexity openrouter ollama think reasoning"_q, true },
		{ u"icon_packs"_q, u"Custom SVG Icon Packs"_q, u"Кастомные SVG-иконпаки"_q, u"icons svg pack theme custom"_q, true },
		{ u"builtin_icon_packs"_q, u"Built-in Icon Style"_q, u"Встроенный стиль иконок"_q, u"icons default material md3"_q, false },
		{ u"custom_font"_q, u"Custom Font Manager"_q, u"Пользовательский шрифт"_q, u"font ttf otf typography snow"_q, false },
		{ u"profile_styling"_q, u"Profile Styling & Bot Sync"_q, u"Стиль профиля и бот-синхронизация"_q, u"profile color emoji status bot sync"_q, false },
		{ u"channel_feed"_q, u"Channel Feed"_q, u"Лента каналов"_q, u"feed channels news timeline"_q, false },
		{ u"inline_math"_q, u"Inline Math & Converters"_q, u"Инлайн-вычисления"_q, u"math calc currency unit timezone ="_q, true },
		{ u"custom_commands"_q, u"Custom Commands"_q, u"Кастомные команды"_q, u"commands autocomplete prefix"_q, false },
		{ u"vosk"_q, u"Offline Speech-to-Text (Vosk)"_q, u"Оффлайн-расшифровка (Vosk)"_q, u"vosk voice stt transcribe offline"_q, true },
		{ u"hide_elements"_q, u"Hide UI Elements"_q, u"Скрытие элементов интерфейса"_q, u"hide stories archive reactions share phone status gift fab ai premium settings search mute camera"_q, true },
		{ u"menus_buttons"_q, u"Menus & Buttons"_q, u"Меню и кнопки"_q, u"menu buttons message chat header actionbar profile media viewer delete revoke everyone toast"_q, true },
		{ u"whats_new"_q, u"What's New in MoltenGram"_q, u"Что нового в MoltenGram"_q, u"changelog release notes news"_q, true },
	};
}

void ShowHideElementsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"Скрытие элементов"_q
			: u"Hide UI Elements"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		Exd::Md3::AddSectionLabel(content, isRu ? u"Список чатов и навигация"_q : u"Chat list & navigation"_q);
		const auto listCard = Exd::Md3::AddCard(content);
		AddConfigToggle(listCard, u"hide_stories"_q, u"Скрыть истории"_q, u"Hide Stories"_q);
		Exd::Md3::AddCardToggle(
			listCard,
			isRu ? u"Скрыть архив в списке чатов"_q : u"Hide Archive in chat list"_q,
			controller->session().settings().archiveInMainMenu(),
			[=](bool value) {
				auto &settings = controller->session().settings();
				if (settings.archiveInMainMenu() != value) {
					settings.setArchiveInMainMenu(value);
					controller->session().saveSettingsDelayed();
				}
			});
		AddConfigToggle(listCard, u"hide_all_chats"_q, u"Скрыть вкладку «Все чаты»"_q, u"Hide 'All Chats' folder"_q);
		AddConfigToggle(listCard, u"chip_folders_hide_counter"_q, u"Скрыть счётчики на папках-чипах"_q, u"Hide counters on chip folders"_q);
		AddConfigToggle(listCard, u"feed_hide_avatars"_q, u"Скрыть аватары в ленте каналов"_q, u"Hide avatars in Channel Feed"_q);
		Exd::Md3::AddCardToggle(
			listCard,
			isRu ? u"Скрыть плавающую кнопку (FAB)"_q : u"Hide Floating Action Button (FAB)"_q,
			!Exd::Bool(u"fab_enabled"_q),
			[](bool hidden) {
				Exd::Config::Instance().setBool(u"fab_enabled"_q, !hidden);
				Exd::Md3::RepaintAll();
			});

		Exd::Md3::AddSectionLabel(content, isRu ? u"Профиль"_q : u"Profile"_q);
		const auto profileCard = Exd::Md3::AddCard(content);
		AddConfigToggle(profileCard, u"hide_phone"_q, u"Скрыть номер телефона"_q, u"Hide phone number"_q);
		AddConfigToggle(profileCard, u"hide_status"_q, u"Скрыть эмодзи-статусы"_q, u"Hide emoji statuses"_q);
		AddConfigToggle(profileCard, u"hide_spam_emoji_status"_q, u"Скрыть спам-эмодзи статусы"_q, u"Hide spam emoji statuses"_q);

		Exd::Md3::AddSectionLabel(content, isRu ? u"Сообщения и чат"_q : u"Messages & chat"_q);
		const auto msgCard = Exd::Md3::AddCard(content);
		AddConfigToggle(msgCard, u"hide_reactions_private"_q, u"Скрыть реакции в личных чатах"_q, u"Hide reactions in private chats"_q);
		AddConfigToggle(msgCard, u"hide_reactions_groups"_q, u"Скрыть реакции в группах"_q, u"Hide reactions in groups"_q);
		AddConfigToggle(msgCard, u"hide_reactions_channels"_q, u"Скрыть реакции в каналах"_q, u"Hide reactions in channels"_q);
		AddConfigToggle(msgCard, u"hide_share_button"_q, u"Скрыть кнопку «Поделиться»"_q, u"Hide share button"_q);
		AddConfigToggle(msgCard, u"hide_send_as"_q, u"Скрыть кнопку «Отправить от имени»"_q, u"Hide 'Send As' button"_q);
		AddConfigToggle(msgCard, u"hide_gift_button"_q, u"Скрыть кнопку подарков"_q, u"Hide gift button"_q);
		AddConfigToggle(msgCard, u"disable_greeting_sticker"_q, u"Отключить приветственный стикер"_q, u"Disable greeting sticker"_q);
		AddConfigToggle(msgCard, u"disable_telegram_ai"_q, u"Отключить встроенный ИИ Telegram"_q, u"Disable Telegram built-in AI"_q);
		AddConfigToggle(msgCard, u"disable_colorful_replies"_q, u"Отключить цветные ответы"_q, u"Disable colorful replies"_q);

		Ui::AddSkip(content, style::ConvertScale(8));
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowMenusButtonsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"Меню и кнопки"_q
			: u"Menus & Buttons"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		Exd::Md3::AddSectionLabel(content, isRu ? u"Меню удаления и поведение"_q : u"Delete Menu & Defaults"_q);
		const auto card = Exd::Md3::AddCard(content);
		AddConfigToggle(card, u"molten_delete_for_all_default"_q, u"Удалять у всех по умолчанию"_q, u"Check 'Delete for everyone' by default"_q);
		AddConfigToggle(card, u"hide_copy_toast"_q, u"Скрыть уведомление при копировании"_q, u"Hide copy toast notification"_q);
		AddConfigToggle(card, u"menu_delete_ban_users"_q, u"Заблокировать пользователя (по умолчанию)"_q, u"Ban Users (default checked)"_q);
		AddConfigToggle(card, u"menu_delete_report_spam"_q, u"Пожаловаться на спам (по умолчанию)"_q, u"Report Spam (default checked)"_q);
		AddConfigToggle(card, u"menu_delete_all"_q, u"Удалить все сообщения (по умолчанию)"_q, u"Delete All Messages (default checked)"_q);
		AddConfigToggle(card, u"menu_delete_common_groups"_q, u"Удалять в общих группах"_q, u"Delete in Common Groups"_q);

		Ui::AddSkip(content, style::ConvertScale(8));
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowWhatsNewBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"Что нового в MoltenGram Desktop"_q
			: u"What's New in MoltenGram Desktop"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		const auto weakController = base::make_weak(controller);
		Exd::Md3::AddSectionLabel(content, isRu ? u"Новые возможности"_q : u"New Features"_q);

		const auto card = Exd::Md3::AddCard(content);
		for (const auto &entry : SettingsIndex()) {
			if (!entry.isNew || entry.id == u"whats_new"_q) {
				continue;
			}
			Exd::Md3::AddCardRow(
				card,
				isRu ? entry.titleRu : entry.titleEn,
				QString(),
				[=] {
					box->closeBox();
					if (const auto c = weakController.get()) {
						OpenIndexedSetting(c, entry.id);
					}
				});
		}

		Ui::AddSkip(content, style::ConvertScale(8));
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowSettingsSearchBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"Поиск по настройкам MoltenGram"_q
			: u"Search MoltenGram Settings"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		const auto searchCard = Exd::Md3::AddCard(content, 6);
		const auto queryField = searchCard->add(
			object_ptr<Ui::InputField>(
				searchCard,
				st::defaultInputField,
				rpl::single(isRu ? u"Введите название фишки..."_q : u"Type feature name..."_q)),
			style::margins(style::ConvertScale(14), style::ConvertScale(4), style::ConvertScale(14), style::ConvertScale(6)));

		Ui::AddSkip(content, style::ConvertScale(6));
		const auto listWrap = content->add(object_ptr<Ui::VerticalLayout>(box));
		const auto weakBox = base::make_weak(box.get());
		const auto weakList = QPointer<Ui::VerticalLayout>(listWrap);
		const auto weakController = base::make_weak(controller);

		const auto rebuild = box->lifetime().make_state<Fn<void()>>();
		*rebuild = [=] {
			if (!weakBox || !weakList) {
				return;
			}
			weakList->clear();
			const auto needle = queryField->getLastText().trimmed().toLower();
			const auto c = weakController.get();
			auto any = false;
			if (c && !needle.isEmpty()) {
				const auto groups = Settings::ExdSearchAll(c, needle);
				for (const auto &group : groups) {
					if (group.list.empty()) {
						continue;
					}
					if (!group.title.isEmpty()) {
						Exd::Md3::AddSectionLabel(weakList, group.title);
					}
					const auto card = Exd::Md3::AddCard(weakList);
					for (const auto &found : group.list) {
						any = true;
						Exd::Md3::AddCardRow(
							card,
							found.title.text,
							QString(),
							[=] {
								box->closeBox();
								if (const auto ctrl = weakController.get()) {
									Settings::OpenExdFound(
										ctrl,
										found,
										[=](Settings::Type type) {
											ctrl->showSettings(type);
										});
								}
							});
					}
				}
			} else {
				const auto card = Exd::Md3::AddCard(weakList);
				for (const auto &entry : SettingsIndex()) {
					any = true;
					Exd::Md3::AddCardRow(
						card,
						isRu ? entry.titleRu : entry.titleEn,
						QString(),
						[=] {
							box->closeBox();
							if (const auto ctrl = weakController.get()) {
								OpenIndexedSetting(ctrl, entry.id);
							}
						});
				}
			}
			if (!any) {
				const auto emptyCard = Exd::Md3::AddCard(weakList);
				emptyCard->add(
					object_ptr<Ui::FlatLabel>(
						emptyCard,
						rpl::single(isRu ? u"Ничего не найдено"_q : u"Nothing found"_q),
						st::boxDividerLabel),
					style::margins(style::ConvertScale(16), style::ConvertScale(12), style::ConvertScale(16), style::ConvertScale(12)));
			}
			weakList->resizeToWidth(weakBox->width());
		};
		queryField->changes(
		) | rpl::on_next([=] {
			if (weakBox && *rebuild) {
				(*rebuild)();
			}
		}, queryField->lifetime());
		(*rebuild)();

		Ui::AddSkip(content, style::ConvertScale(8));
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
		box->setFocusCallback([=] { queryField->setFocusFast(); });
	}));
}


void ApplyCustomFont() {
	const auto path = Exd::String(u"custom_font_path"_q).trimmed();
	if (path.isEmpty() || !QFileInfo::exists(path)) {
		return;
	}
	const auto fontId = QFontDatabase::addApplicationFont(path);
	if (fontId < 0) {
		return;
	}
	const auto families = QFontDatabase::applicationFontFamilies(fontId);
	if (!families.isEmpty()) {
		style::SetCustomFont(families.first());
		auto f = QApplication::font();
		f.setFamily(families.first());
		QApplication::setFont(f);
	}
}

void ShowCustomFontBox(not_null<Window::SessionController*> controller) {
	const auto isRu = IsRuLocale();
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu ? u"Пользовательский шрифт"_q : u"Custom Font"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });
		const auto content = box->verticalLayout();
		const auto curPath = Exd::String(u"custom_font_path"_q).trimmed();
		const auto curLabel = curPath.isEmpty()
			? (isRu ? u"Системный (по умолчанию)"_q : u"System Default"_q)
			: QFileInfo(curPath).fileName();

		Exd::Md3::AddSectionLabel(content, isRu ? u"Шрифт (.ttf / .otf)"_q : u"Font (.ttf / .otf)"_q);
		const auto fontCard = Exd::Md3::AddCard(content);
		Exd::Md3::AddCardRow(
			fontCard,
			isRu ? u"Выбрать файл шрифта..."_q : u"Choose Font File..."_q,
			curLabel,
			[=] {
				const auto picked = QFileDialog::getOpenFileName(
					nullptr,
					isRu ? u"Выбрать шрифт"_q : u"Select Font File"_q,
					QString(),
					u"Fonts (*.ttf *.otf)"_q);
				if (!picked.isEmpty()) {
					Exd::Config::Instance().setString(u"custom_font_path"_q, picked);
					ApplyCustomFont();
					Exd::Md3::RepaintAll();
					controller->showToast(isRu ? u"Шрифт применён (для полного эффекта перезапустите клиент)"_q : u"Font applied (restart for full coverage)"_q);
					box->closeBox();
				}
			});
		Exd::Md3::AddCardRow(
			fontCard,
			isRu ? u"Сбросить шрифт по умолчанию"_q : u"Reset to Default Font"_q,
			QString(),
			[=] {
				Exd::Config::Instance().setString(u"custom_font_path"_q, QString());
				style::SetCustomFont(QString());
				controller->showToast(isRu ? u"Шрифт сброшен (перезапустите клиент)"_q : u"Font reset (restart to apply)"_q);
				box->closeBox();
			});

		Exd::Md3::AddSectionLabel(content, isRu ? u"Боковое меню"_q : u"Drawer"_q);
		const auto drawerCard = Exd::Md3::AddCard(content);
		Exd::Md3::AddCardToggle(
			drawerCard,
			isRu ? u"Принудительный снег в меню"_q : u"Force Snowfall in Drawer"_q,
			Exd::Bool(u"force_snow"_q),
			[](bool v) { Exd::Config::Instance().setBool(u"force_snow"_q, v); });

		Ui::AddSkip(content, style::ConvertScale(8));
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace Exd::UiTweaks
