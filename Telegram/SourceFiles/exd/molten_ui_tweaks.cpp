/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop and exteraGram.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "exd/molten_ui_tweaks.h"

#include "base/weak_ptr.h"
#include "exd/exd_config.h"
#include "exd/molten_ai_extras.h"
#include "exd/molten_backup.h"
#include "exd/molten_custom_commands.h"
#include "exd/molten_inline_math.h"
#include "exd/molten_pillstack.h"
#include "exd/molten_plugin_store.h"
#include "lang/lang_keys.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <QtCore/QPointer>
#include <QtGui/QFont>
#include <QtGui/QFontDatabase>
#include <QtWidgets/QApplication>

namespace Exd::UiTweaks {
namespace {

[[nodiscard]] bool IsRuLocale() {
	return Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
}

void AddConfigToggle(
		not_null<Ui::VerticalLayout*> content,
		const QString &key,
		const QString &ru,
		const QString &en) {
	const auto isRu = IsRuLocale();
	const auto btn = content->add(
		object_ptr<Ui::SettingsButton>(
			content,
			rpl::single(isRu ? ru : en),
			st::settingsButtonNoIcon));
	btn->toggleOn(rpl::single(Exd::Bool(key)));
	btn->toggledChanges(
	) | rpl::on_next([=](bool value) {
		Exd::Config::Instance().setBool(key, value);
	}, btn->lifetime());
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
	} else if (id == u"fonts_glass"_q) {
		ShowFontAndGlassBox(controller);
	} else if (id == u"whats_new"_q) {
		ShowWhatsNewBox(controller);
	} else if (id == u"pillstack"_q) {
		Exd::PillStack::ShowSettingsBox(controller);
	} else if (id == u"custom_commands"_q) {
		Exd::MoltenCommands::ShowSettingsBox(controller);
	}
}

} // namespace

std::vector<SettingIndexEntry> SettingsIndex() {
	return {
		{ u"inline_math"_q, u"Inline Math & Converters"_q, u"\u0418\u043D\u043B\u0430\u0439\u043D-\u0432\u044B\u0447\u0438\u0441\u043B\u0435\u043D\u0438\u044F"_q, u"math calc currency unit timezone = "_q, true },
		{ u"plugin_store"_q, u"Plugin Store & Repositories"_q, u"\u041C\u0430\u0433\u0430\u0437\u0438\u043D \u043F\u043B\u0430\u0433\u0438\u043D\u043E\u0432 \u0438 \u0440\u0435\u043F\u043E\u0437\u0438\u0442\u043E\u0440\u0438\u0438"_q, u"plugins store repo channels risk guard"_q, true },
		{ u"backup"_q, u"Backup & Migration"_q, u"\u0411\u044D\u043A\u0430\u043F \u0438 \u043C\u0438\u0433\u0440\u0430\u0446\u0438\u044F"_q, u"backup export import aes exteragram ayugram db"_q, true },
		{ u"ai_catalog"_q, u"AI Models Catalog & Providers"_q, u"\u041A\u0430\u0442\u0430\u043B\u043E\u0433 \u0418\u0418-\u043C\u043E\u0434\u0435\u043B\u0435\u0439"_q, u"ai gemini perplexity openrouter ollama think reasoning"_q, true },
		{ u"hide_elements"_q, u"Hide UI Elements"_q, u"\u0421\u043A\u0440\u044B\u0442\u0438\u0435 \u044D\u043B\u0435\u043C\u0435\u043D\u0442\u043E\u0432 \u0438\u043D\u0442\u0435\u0440\u0444\u0435\u0439\u0441\u0430"_q, u"hide stories gifts reactions promo archive"_q, true },
		{ u"menus_buttons"_q, u"Menus & Profile Buttons"_q, u"\u041C\u0435\u043D\u044E \u0438 \u043A\u043D\u043E\u043F\u043A\u0438 \u043F\u0440\u043E\u0444\u0438\u043B\u044F"_q, u"menu text style color delete profile call video"_q, true },
		{ u"fonts_glass"_q, u"Fonts & Liquid Glass"_q, u"\u0428\u0440\u0438\u0444\u0442\u044B \u0438 Liquid Glass"_q, u"font typography blur glass scrim theme"_q, true },
		{ u"whats_new"_q, u"What's New in MoltenGram"_q, u"\u0427\u0442\u043E \u043D\u043E\u0432\u043E\u0433\u043E \u0432 MoltenGram"_q, u"changelog release notes news"_q, true },
		{ u"pillstack"_q, u"PillStack Status Bar"_q, u"PillStack \u043F\u0430\u043D\u0435\u043B\u044C"_q, u"ping speed ram weather rates"_q, false },
		{ u"custom_commands"_q, u"Custom Commands"_q, u"\u041A\u0430\u0441\u0442\u043E\u043C\u043D\u044B\u0435 \u043A\u043E\u043C\u0430\u043D\u0434\u044B"_q, u"commands autocomplete prefix"_q, false },
	};
}

bool LiquidGlassEnabled() {
	return Exd::Bool(u"molten_liquid_glass"_q);
}

QString CustomFontFamily() {
	return Exd::String(u"molten_custom_font"_q).trimmed();
}

void ShowHideElementsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		box->setTitle(rpl::single(isRu
			? u"\u0421\u043A\u0440\u044B\u0442\u0438\u0435 \u044D\u043B\u0435\u043C\u0435\u043D\u0442\u043E\u0432"_q
			: u"Hide UI Elements"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		AddConfigToggle(content, u"hide_stories"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u0438\u0441\u0442\u043E\u0440\u0438\u0438"_q, u"Hide Stories"_q);
		AddConfigToggle(content, u"molten_hide_gifts_button"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u043A\u043D\u043E\u043F\u043A\u0443 \u043F\u043E\u0434\u0430\u0440\u043A\u043E\u0432"_q, u"Hide Gift button in compose bar"_q);
		AddConfigToggle(content, u"molten_hide_promo_banners"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u043F\u0440\u043E\u043C\u043E-\u0431\u0430\u043D\u043D\u0435\u0440\u044B"_q, u"Hide promo banners"_q);
		AddConfigToggle(content, u"molten_hide_quick_reactions"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u0431\u044B\u0441\u0442\u0440\u044B\u0435 \u0440\u0435\u0430\u043A\u0446\u0438\u0438"_q, u"Hide quick reaction bar"_q);
		AddConfigToggle(content, u"molten_hide_bot_commands_btn"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u043A\u043D\u043E\u043F\u043A\u0443 \u043C\u0435\u043D\u044E \u0431\u043E\u0442\u0430"_q, u"Hide bot menu button"_q);
		AddConfigToggle(content, u"molten_hide_archive_row"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C \u0430\u0440\u0445\u0438\u0432 \u0432 \u0441\u043F\u0438\u0441\u043A\u0435 \u0447\u0430\u0442\u043E\u0432"_q, u"Hide archive row in chat list"_q);

		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowMenusButtonsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		box->setTitle(rpl::single(isRu
			? u"\u041C\u0435\u043D\u044E \u0438 \u043A\u043D\u043E\u043F\u043A\u0438"_q
			: u"Menus & Profile Buttons"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		Ui::AddSubsectionTitle(content, rpl::single(isRu ? u"\u041A\u043D\u043E\u043F\u043A\u0438 \u043F\u0440\u043E\u0444\u0438\u043B\u044F"_q : u"Profile Action Buttons"_q));
		AddConfigToggle(content, u"molten_profile_btn_call"_q, u"\u041F\u043E\u043A\u0430\u0437\u044B\u0432\u0430\u0442\u044C \u043A\u043D\u043E\u043F\u043A\u0443 \u0437\u0432\u043E\u043D\u043A\u0430"_q, u"Show Call button"_q);
		AddConfigToggle(content, u"molten_profile_btn_video"_q, u"\u041F\u043E\u043A\u0430\u0437\u044B\u0432\u0430\u0442\u044C \u043A\u043D\u043E\u043F\u043A\u0443 \u0432\u0438\u0434\u0435\u043E\u0437\u0432\u043E\u043D\u043A\u0430"_q, u"Show Video Call button"_q);
		AddConfigToggle(content, u"molten_profile_btn_search"_q, u"\u041F\u043E\u043A\u0430\u0437\u044B\u0432\u0430\u0442\u044C \u043A\u043D\u043E\u043F\u043A\u0443 \u043F\u043E\u0438\u0441\u043A\u0430"_q, u"Show Search button"_q);

		Ui::AddSkip(content, 4);
		Ui::AddDivider(content);
		Ui::AddSkip(content, 4);
		Ui::AddSubsectionTitle(content, rpl::single(isRu ? u"\u041C\u0435\u043D\u044E \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0439 \u0438 \u0441\u0442\u0438\u043B\u0435\u0439"_q : u"Text Styles & Delete Defaults"_q));
		AddConfigToggle(content, u"molten_text_style_color"_q, u"\u041F\u0443\u043D\u043A\u0442 \u0446\u0432\u0435\u0442\u0430 \u0432 \u043C\u0435\u043D\u044E \u0444\u043E\u0440\u043C\u0430\u0442\u0438\u0440\u043E\u0432\u0430\u043D\u0438\u044F"_q, u"Show color item in text style menu"_q);
		AddConfigToggle(content, u"molten_delete_for_all_default"_q, u"\u0423\u0434\u0430\u043B\u044F\u0442\u044C \u0443 \u0432\u0441\u0435\u0445 \u043F\u043E \u0443\u043C\u043E\u043B\u0447\u0430\u043D\u0438\u044E"_q, u"Check 'Delete for everyone' by default"_q);

		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowFontAndGlassBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		box->setTitle(rpl::single(isRu
			? u"\u0428\u0440\u0438\u0444\u0442\u044B \u0438 Liquid Glass"_q
			: u"Fonts & Liquid Glass"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		AddConfigToggle(
			content,
			u"molten_liquid_glass"_q,
			u"\u042D\u0444\u0444\u0435\u043A\u0442 Liquid Glass \u0434\u043B\u044F \u0448\u0430\u043F\u043E\u043A \u0438 \u043F\u0430\u043D\u0435\u043B\u0435\u0439"_q,
			u"Enable Liquid Glass headers & scrim"_q);

		Ui::AddSkip(content, 4);
		Ui::AddDivider(content);
		Ui::AddSkip(content, 4);
		Ui::AddSubsectionTitle(content, rpl::single(isRu ? u"\u041A\u0430\u0441\u0442\u043E\u043C\u043D\u044B\u0439 \u0448\u0440\u0438\u0444\u0442"_q : u"Custom Font Family"_q));

		const auto fontField = content->add(
			object_ptr<Ui::InputField>(
				content,
				st::defaultInputField,
				rpl::single(isRu
					? u"\u041D\u0430\u0437\u0432\u0430\u043D\u0438\u0435 \u0448\u0440\u0438\u0444\u0442\u0430 (\u043D\u0430\u043F\u0440. Inter, Google Sans, \u043F\u0443\u0441\u0442\u043E = \u0441\u0438\u0441\u0442\u0435\u043C\u043D\u044B\u0439)"_q
					: u"Font family (e.g. Inter, Google Sans; empty = default)"_q),
				CustomFontFamily()),
			st::boxRowPadding);

		const auto weakController = base::make_weak(controller);
		box->addButton(tr::lng_settings_save(), [=] {
			const auto fam = fontField->getLastText().trimmed();
			Exd::Config::Instance().setString(u"molten_custom_font"_q, fam);
			Exd::Config::Instance().saveNow();
			if (!fam.isEmpty() && QApplication::instance()) {
				auto f = QApplication::font();
				f.setFamily(fam);
				QApplication::setFont(f);
			}
			box->closeBox();
			if (const auto c = weakController.get()) {
				c->showToast(isRu
					? u"\u0428\u0440\u0438\u0444\u0442 \u0441\u043E\u0445\u0440\u0430\u043D\u0451\u043D (\u043F\u043E\u043B\u043D\u043E\u0435 \u043F\u0440\u0438\u043C\u0435\u043D\u0435\u043D\u0438\u0435 \u043F\u043E\u0441\u043B\u0435 \u043F\u0435\u0440\u0435\u0437\u0430\u043F\u0443\u0441\u043A\u0430)"_q
					: u"Font saved (restart for full effect)"_q);
			}
		});
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

void ShowWhatsNewBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		box->setTitle(rpl::single(isRu
			? u"\u0427\u0442\u043E \u043D\u043E\u0432\u043E\u0433\u043E \u0432 MoltenGram Desktop"_q
			: u"What's New in MoltenGram Desktop"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		const auto weakController = base::make_weak(controller);

		for (const auto &entry : SettingsIndex()) {
			if (!entry.isNew || entry.id == u"whats_new"_q) {
				continue;
			}
			const auto label = u"[NEW] "_q + (isRu ? entry.titleRu : entry.titleEn);
			const auto btn = content->add(
				object_ptr<Ui::SettingsButton>(
					content,
					rpl::single(label),
					st::settingsButtonNoIcon));
			btn->setClickedCallback([=] {
				box->closeBox();
				if (const auto c = weakController.get()) {
					OpenIndexedSetting(c, entry.id);
				}
			});
		}

		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowSettingsSearchBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		box->setTitle(rpl::single(isRu
			? u"\u041F\u043E\u0438\u0441\u043A \u043F\u043E \u043D\u0430\u0441\u0442\u0440\u043E\u0439\u043A\u0430\u043C MoltenGram"_q
			: u"Search MoltenGram Settings"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		const auto queryField = content->add(
			object_ptr<Ui::InputField>(
				content,
				st::defaultInputField,
				rpl::single(isRu ? u"\u0412\u0432\u0435\u0434\u0438\u0442\u0435 \u043D\u0430\u0437\u0432\u0430\u043D\u0438\u0435 \u0444\u0438\u0448\u043A\u0438..."_q : u"Type feature name..."_q)),
			st::boxRowPadding);

		const auto listWrap = content->add(object_ptr<Ui::VerticalLayout>(box));
		const auto weakBox = base::make_weak(box.get());
		const auto weakList = QPointer<Ui::VerticalLayout>(listWrap);
		const auto weakController = base::make_weak(controller);

		const auto rebuild = box->lifetime().make_state<Fn<void()>>();
		*rebuild = [=] {
			if (!weakBox || !weakList) {
				return;
			}
			while (weakList->count() > 0) {
				delete weakList->widgetAt(0);
			}
			const auto needle = queryField->getLastText().trimmed().toLower();
			for (const auto &entry : SettingsIndex()) {
				if (!needle.isEmpty()
					&& !entry.titleEn.toLower().contains(needle)
					&& !entry.titleRu.toLower().contains(needle)
					&& !entry.tags.toLower().contains(needle)) {
					continue;
				}
				auto label = isRu ? entry.titleRu : entry.titleEn;
				if (entry.isNew) {
					label = u"[NEW] "_q + label;
				}
				const auto btn = weakList->add(
					object_ptr<Ui::SettingsButton>(
						weakList,
						rpl::single(label),
						st::settingsButtonNoIcon));
				btn->setClickedCallback([=] {
					box->closeBox();
					if (const auto c = weakController.get()) {
						OpenIndexedSetting(c, entry.id);
					}
				});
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

} // namespace Exd::UiTweaks
