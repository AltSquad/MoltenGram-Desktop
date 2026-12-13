/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop and exteraGram.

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
#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "exd/molten_ai_extras.h"
#include "exd/molten_backup.h"
#include "exd/molten_badge_3d.h"
#include "exd/molten_custom_commands.h"
#include "exd/molten_icon_packs.h"
#include "exd/molten_inline_math.h"
#include "exd/molten_pillstack.h"
#include "exd/molten_plugin_store.h"
#include "exd/molten_tor.h"
#include "exd/molten_vosk.h"
#include "lang/lang_keys.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "ui/abstract_button.h"
#include "ui/layers/generic_box.h"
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
	if (id == u"inline_math"_q) {
		Exd::InlineMath::ShowSettingsBox(controller);
	} else if (id == u"plugin_store"_q) {
		Exd::PluginStore::ShowStoreBox(controller);
	} else if (id == u"backup"_q) {
		Exd::MoltenBackup::ShowBackupBox(controller);
	} else if (id == u"ai_catalog"_q) {
		Exd::AiExtras::ShowAiCatalogBox(controller);
	} else if (id == u"hide_elements"_q) {
		ShowHideElementsBox(controller);
	} else if (id == u"menus_buttons"_q) {
		ShowMenusButtonsBox(controller);
	} else if (id == u"whats_new"_q) {
		ShowWhatsNewBox(controller);
	} else if (id == u"badge_3d"_q) {
		Exd::Badge3D::ShowBadgeSheet(controller, u"MoltenGram"_q, 1);
	} else if (id == u"icon_packs"_q) {
		Exd::IconPacks::ShowIconPacksBox(controller);
	} else if (id == u"vosk"_q) {
		Exd::Vosk::ShowSettingsBox(controller);
	} else if (id == u"tor"_q) {
		Exd::Tor::ShowSettingsBox(controller);
	} else if (id == u"pillstack"_q) {
		Exd::PillStack::ShowSettingsBox(controller);
	} else if (id == u"custom_commands"_q) {
		Exd::MoltenCommands::ShowSettingsBox(controller);
	}
}

} // namespace

std::vector<SettingIndexEntry> SettingsIndex() {
	return {
		{ u"inline_math"_q, u"Inline Math & Converters"_q, u"Инлайн-вычисления"_q, u"math calc currency unit timezone ="_q, true },
		{ u"plugin_store"_q, u"Plugin Store & Repositories"_q, u"Магазин плагинов и репозитории"_q, u"plugins store repo channels risk guard"_q, true },
		{ u"backup"_q, u"Backup & Migration"_q, u"Бэкап и миграция"_q, u"backup export import aes exteragram ayugram db"_q, true },
		{ u"ai_catalog"_q, u"AI Models Catalog & Providers"_q, u"Каталог ИИ-моделей"_q, u"ai gemini perplexity openrouter ollama think reasoning"_q, true },
		{ u"hide_elements"_q, u"Hide UI Elements"_q, u"Скрытие элементов интерфейса"_q, u"hide stories archive reactions share phone status"_q, true },
		{ u"menus_buttons"_q, u"Delete & Message Defaults"_q, u"Удаление и поведение сообщений"_q, u"delete revoke everyone toast send as"_q, true },
		{ u"badge_3d"_q, u"3D Badge Viewer"_q, u"3D-просмотр бейджа"_q, u"badge 3d engraving supporter"_q, true },
		{ u"icon_packs"_q, u"Custom SVG Icon Packs"_q, u"Кастомные SVG-иконпаки"_q, u"icons svg pack theme"_q, true },
		{ u"vosk"_q, u"Offline Speech-to-Text (Vosk)"_q, u"Оффлайн-расшифровка (Vosk)"_q, u"vosk voice stt transcribe offline"_q, true },
		{ u"tor"_q, u"Built-in Tor Proxy"_q, u"Встроенный Tor-прокси"_q, u"tor socks5 proxy onion privacy"_q, true },
		{ u"whats_new"_q, u"What's New in MoltenGram"_q, u"Что нового в MoltenGram"_q, u"changelog release notes news"_q, true },
		{ u"pillstack"_q, u"PillStack Status Bar"_q, u"PillStack панель"_q, u"ping speed ram weather rates"_q, false },
		{ u"custom_commands"_q, u"Custom Commands"_q, u"Кастомные команды"_q, u"commands autocomplete prefix"_q, false },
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
		Exd::Md3::AddHeroHeader(
			content,
			isRu ? u"Чистый интерфейс"_q : u"Clean Interface"_q,
			isRu ? u"Отключите лишние элементы списка чатов и профиля"_q : u"Turn off extra elements in chat list and profile"_q,
			&st::exdIconAppearance);

		Exd::Md3::AddSectionLabel(content, isRu ? u"Список чатов"_q : u"Chat list"_q);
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

		Exd::Md3::AddSectionLabel(content, isRu ? u"Профиль"_q : u"Profile"_q);
		const auto profileCard = Exd::Md3::AddCard(content);
		AddConfigToggle(profileCard, u"hide_phone"_q, u"Скрыть номер телефона"_q, u"Hide phone number"_q);
		AddConfigToggle(profileCard, u"hide_status"_q, u"Скрыть эмодзи-статусы"_q, u"Hide emoji statuses"_q);

		Exd::Md3::AddSectionLabel(content, isRu ? u"Сообщения"_q : u"Messages"_q);
		const auto msgCard = Exd::Md3::AddCard(content);
		AddConfigToggle(msgCard, u"hide_reactions_private"_q, u"Скрыть реакции в личных чатах"_q, u"Hide reactions in private chats"_q);
		AddConfigToggle(msgCard, u"hide_reactions_groups"_q, u"Скрыть реакции в группах"_q, u"Hide reactions in groups"_q);
		AddConfigToggle(msgCard, u"hide_reactions_channels"_q, u"Скрыть реакции в каналах"_q, u"Hide reactions in channels"_q);
		AddConfigToggle(msgCard, u"hide_share_button"_q, u"Скрыть кнопку «Поделиться»"_q, u"Hide share button"_q);
		AddConfigToggle(msgCard, u"hide_send_as"_q, u"Скрыть кнопку «Отправить от имени»"_q, u"Hide 'Send As' button"_q);

		Ui::AddSkip(content, style::ConvertScale(8));
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowMenusButtonsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"Удаление и сообщения"_q
			: u"Delete & Message Defaults"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		Exd::Md3::AddHeroHeader(
			content,
			isRu ? u"Поведение по умолчанию"_q : u"Default Behavior"_q,
			isRu ? u"Удаление сообщений и уведомления"_q : u"Message deletion and notifications"_q,
			&st::exdIconChats);

		const auto card = Exd::Md3::AddCard(content);
		AddConfigToggle(card, u"molten_delete_for_all_default"_q, u"Удалять у всех по умолчанию"_q, u"Check 'Delete for everyone' by default"_q);
		AddConfigToggle(card, u"hide_copy_toast"_q, u"Скрыть уведомление при копировании"_q, u"Hide copy toast notification"_q);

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
		Exd::Md3::AddHeroHeader(
			content,
			isRu ? u"Новые возможности"_q : u"New Features"_q,
			isRu ? u"Нажмите на карточку, чтобы открыть настройку"_q : u"Tap a card to open its settings"_q,
			&st::exdIconOther,
			u"NEW"_q);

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
				},
				u"NEW"_q);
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
			const auto card = Exd::Md3::AddCard(weakList);
			auto any = false;
			for (const auto &entry : SettingsIndex()) {
				if (!needle.isEmpty()
					&& !entry.titleEn.toLower().contains(needle)
					&& !entry.titleRu.toLower().contains(needle)
					&& !entry.tags.toLower().contains(needle)) {
					continue;
				}
				any = true;
				Exd::Md3::AddCardRow(
					card,
					isRu ? entry.titleRu : entry.titleEn,
					QString(),
					[=] {
						box->closeBox();
						if (const auto c = weakController.get()) {
							OpenIndexedSetting(c, entry.id);
						}
					},
					entry.isNew ? u"NEW"_q : QString());
			}
			if (!any) {
				card->add(
					object_ptr<Ui::FlatLabel>(
						card,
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
		auto f = QApplication::font();
		f.setFamily(families.first());
		QApplication::setFont(f);
	}
}

void ShowCustomFontBox(not_null<Window::SessionController*> controller) {
	const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu ? u"Пользовательский шрифт (.ttf / .otf)"_q : u"Custom Font Manager (.ttf / .otf)"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });
		const auto content = box->verticalLayout();
		const auto curPath = Exd::String(u"custom_font_path"_q).trimmed();
		const auto curLabel = curPath.isEmpty()
			? (isRu ? u"Системный (по умолчанию)"_q : u"System Default"_q)
			: QFileInfo(curPath).fileName();
		const auto card = Exd::Md3::AddCard(content);
		Exd::Md3::AddCardRow(
			card,
			isRu ? u"Выбрать файл шрифта..."_q : u"Choose Font File (.ttf / .otf)..."_q,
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
			card,
			isRu ? u"Сбросить шрифт по умолчанию"_q : u"Reset to Default Font"_q,
			QString(),
			[=] {
				Exd::Config::Instance().setString(u"custom_font_path"_q, QString());
				controller->showToast(isRu ? u"Шрифт сброшен (перезапустите клиент)"_q : u"Font reset (restart to apply)"_q);
				box->closeBox();
			});
		Exd::Md3::AddCardToggle(
			card,
			isRu ? u"Принудительный снег в меню (Force Snow)"_q : u"Force Snowfall in Drawer"_q,
			Exd::Bool(u"force_snow"_q),
			[](bool v) { Exd::Config::Instance().setBool(u"force_snow"_q, v); });
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace Exd::UiTweaks
