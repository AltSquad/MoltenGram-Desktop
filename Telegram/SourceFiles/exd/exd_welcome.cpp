#include "exd/exd_welcome.h"

#include "base/call_delayed.h"
#include "core/application.h"
#include "core/version.h"
#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "styles/style_boxes.h"
#include "ui/widgets/checkbox.h"
#include "ui/boxes/confirm_box.h"
#include "exd/exd_ws_proxy.h"
#include "exd/exd_app_icon.h"
#include "exd/exd_ai_chat.h"
#include "ui/boxes/single_choice_box.h"
#include "lang/lang_keys.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "settings/settings_common.h"
#include "ui/basic_click_handlers.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/padding_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/main_window.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"

namespace Exd {
namespace {

rpl::lifetime &Lifetime() {
	static auto result = rpl::lifetime();
	return result;
}

void AddPoint(
		not_null<Ui::VerticalLayout*> container,
		rpl::producer<QString> text) {
	container->add(
		object_ptr<Ui::FlatLabel>(
			container,
			std::move(text),
			st::boxLabel),
		style::margins(
			style::ConvertScale(16),
			style::ConvertScale(4),
			style::ConvertScale(16),
			style::ConvertScale(4)));
}

void AddLinkRow(
		not_null<Ui::VerticalLayout*> card,
		const QString &title,
		const QString &label,
		const QString &url,
		const style::icon *icon) {
	Exd::Md3::AddCardRow(
		card,
		title,
		label,
		[=] { UrlClickHandler::Open(url); },
		QString(),
		QColor(),
		QColor(),
		false,
		icon);
}

} // namespace

void FillUnofficialInfo(not_null<Ui::VerticalLayout*> container) {
	const auto infoCard = Exd::Md3::AddCard(container, 10);
	AddPoint(infoCard, tr::lng_exd_unofficial_text());
	AddPoint(infoCard, tr::lng_exd_welcome_supported());
	AddPoint(infoCard, tr::lng_exd_welcome_features());
	AddPoint(infoCard, tr::lng_exd_welcome_help());
	Ui::AddSkip(container, style::ConvertScale(8));
	const auto linksCard = Exd::Md3::AddCard(container, 0);
	AddLinkRow(
		linksCard,
		tr::lng_exd_welcome_site(tr::now),
		u"moltenstar.space"_q,
		u"https://moltenstar.space"_q,
		&st::exdIconWebsite);
	AddLinkRow(
		linksCard,
		tr::lng_exd_welcome_dev(tr::now),
		u"@moltenst4r"_q,
		u"https://t.me/moltenst4r"_q,
		&st::exdIconDeveloper);
	AddLinkRow(
		linksCard,
		tr::lng_exd_welcome_channel(tr::now),
		u"@MoltenGram"_q,
		u"https://t.me/MoltenGram"_q,
		&st::exdIconChannel);
}

void FillPremium(
		not_null<Ui::VerticalLayout*> content,
		not_null<Window::SessionController*> controller) {
	const auto card = Exd::Md3::AddCard(content, 0);
	const auto toggle = [=](
			rpl::producer<QString> title,
			bool initial,
			Fn<void(bool)> apply) {
		const auto button = card->add(
			object_ptr<Ui::SettingsButton>(
				card,
				std::move(title),
				st::settingsButtonNoIcon));
		button->toggleOn(rpl::single(initial));
		button->toggledChanges(
		) | rpl::on_next(apply, button->lifetime());
	};
	const auto key = [=](const QString &key) {
		return [=](bool value) { Config::Instance().setBool(key, value); };
	};
	toggle(
		tr::lng_exd_premium_limits(),
		Bool(u"local_premium"_q),
		key(u"local_premium"_q));
	toggle(
		tr::lng_exd_premium_no_ads(),
		Bool(u"premium_no_ads"_q),
		key(u"premium_no_ads"_q));
	toggle(
		tr::lng_exd_premium_emoji(),
		Bool(u"local_premium_emoji"_q),
		key(u"local_premium_emoji"_q));
	const auto settings = &Core::App().settings();
	toggle(
		tr::lng_exd_premium_translate(),
		settings->translateChatEnabled(),
		[=](bool value) {
			settings->setTranslateChatEnabled(value);
			Core::App().saveSettingsDelayed();
		});
	const auto provider = content->lifetime().make_state<
		rpl::variable<int>>(Int(u"transcribe_provider"_q));
	const auto options = std::vector<QString>{
		tr::lng_exd_premium_transcribe_telegram(tr::now),
		tr::lng_exd_premium_transcribe_gemini(tr::now),
	};
	const auto transcribe = card->add(
		object_ptr<Ui::SettingsButton>(
			card,
			tr::lng_exd_premium_transcribe(),
			st::settingsButtonNoIcon));
	Settings::CreateRightLabel(
		transcribe,
		provider->value() | rpl::map([=](int index) {
			return options[std::clamp(index, 0, 1)];
		}),
		st::settingsButtonNoIcon,
		tr::lng_exd_premium_transcribe());
	transcribe->setClickedCallback([=] {
		controller->show(Box([=](not_null<Ui::GenericBox*> box) {
			SingleChoiceBox(box, {
				.title = tr::lng_exd_premium_transcribe(),
				.options = options,
				.initialSelection = provider->current(),
				.callback = [=](int index) {
					Config::Instance().setInt(u"transcribe_provider"_q, index);
					*provider = index;
					if (index == 1
						&& String(u"ai_chat_key"_q).trimmed().isEmpty()) {
						ShowKeyBox(controller);
					}
				},
			});
		}));
	});
	content->add(
		object_ptr<Ui::FlatLabel>(
			content,
			tr::lng_exd_premium_wizard_about(),
			st::exdWelcomeText),
		style::margins(
			style::ConvertScale(18),
			style::ConvertScale(10),
			style::ConvertScale(18),
			style::ConvertScale(8)),
		style::al_top);
}

void ShowPremiumBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(tr::lng_exd_premium_title());
		box->setWidth(Exd::Md3::BoxWidth());
		const auto content = box->verticalLayout();
		content->add(
			object_ptr<Ui::FlatLabel>(
				content,
				tr::lng_exd_premium_wizard_text(),
				st::exdUpdateCardText),
			style::margins(
				style::ConvertScale(18),
				style::ConvertScale(2),
				style::ConvertScale(18),
				style::ConvertScale(12)));
		FillPremium(content, controller);
		box->addButton(tr::lng_exd_wizard_finish(), [=] {
			box->closeBox();
		});
		box->boxClosing() | rpl::on_next([=] {
			Config::Instance().setBool(u"premium_wizard_shown"_q, true);
		}, box->lifetime());
	}));
}

void ShowWelcomeBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(AppName.utf16()));
		const auto boxWidth = Exd::Md3::BoxWidth();
		box->setWidth(boxWidth);
		struct State {
			int step = 0;
			QString iconId;
			bool square = false;
			QString initialIconId;
			bool initialSquare = false;
		};
		const auto state = box->lifetime().make_state<State>();
		state->iconId = state->initialIconId = String(u"app_icon"_q);
		state->square = state->initialSquare = Bool(u"app_icon_square"_q);
		const auto content = box->verticalLayout();
		const auto rebuild = std::make_shared<Fn<void()>>();
		const auto addTitle = [=](rpl::producer<QString> text) {
			content->add(
				object_ptr<Ui::FlatLabel>(
					content,
					std::move(text),
					st::exdWelcomeTitle),
				st::exdWelcomeTitlePadding,
				style::al_top);
		};
		const auto addText = [=](rpl::producer<QString> text) {
			content->add(
				object_ptr<Ui::FlatLabel>(
					content,
					std::move(text),
					st::exdWelcomeText),
				style::margins(
					style::ConvertScale(22),
					style::ConvertScale(2),
					style::ConvertScale(22),
					style::ConvertScale(12)),
				style::al_top);
		};
		const auto addBackButton = [=](int targetStep) {
			box->addLeftButton(tr::lng_create_group_back(), [=] {
				crl::on_main(box, [=] {
					state->step = targetStep;
					(*rebuild)();
				});
			});
		};
		const auto finish = [=] {
			Config::Instance().setBool(u"wizard_shown"_q, true);
			const auto changed = (state->iconId != state->initialIconId)
				|| (state->square != state->initialSquare);
			box->closeBox();
			if (changed) {
				Config::Instance().setString(u"app_icon"_q, state->iconId);
				Config::Instance().setBool(
					u"app_icon_square"_q,
					state->square);
				AppIcon::Apply();
			}
		};
		const auto fillWelcome = [=] {
			const auto size = st::exdWelcomeLogoSize;
			const auto logo = content->add(
				object_ptr<Ui::FixedHeightWidget>(content, size),
				st::exdWelcomeLogoPadding);
			logo->paintRequest(
			) | rpl::on_next([=] {
				auto p = QPainter(logo);
				auto hq = PainterHighQualityEnabler(p);
				p.drawImage(
					QRect((logo->width() - size) / 2, 0, size, size),
					Window::Logo());
			}, logo->lifetime());
			addTitle(tr::lng_exd_wizard_welcome());
			addText(tr::lng_exd_wizard_welcome_text());
			const auto linksCard = Exd::Md3::AddCard(content, 0);
			AddLinkRow(
				linksCard,
				tr::lng_exd_port_developer(tr::now),
				u"@moltenst4r"_q,
				u"https://t.me/moltenst4r"_q,
				&st::exdIconDeveloper);
			AddLinkRow(
				linksCard,
				tr::lng_exd_channel(tr::now),
				u"@MoltenGram"_q,
				u"https://t.me/MoltenGram"_q,
				&st::exdIconChannel);
			AddLinkRow(
				linksCard,
				tr::lng_exd_forum(tr::now),
				u"AltSquad/MoltenGram-Desktop"_q,
				u"https://github.com/AltSquad/MoltenGram-Desktop"_q,
				&st::exdIconForum);
			AddLinkRow(
				linksCard,
				tr::lng_exd_website(tr::now),
				u"moltenstar.space"_q,
				u"https://moltenstar.space"_q,
				&st::exdIconWebsite);
			box->addButton(tr::lng_exd_wizard_setup(), [=] {
				crl::on_main(box, [=] {
					state->step = 1;
					(*rebuild)();
				});
			});
		};
		const auto fillIcon = [=] {
			addTitle(tr::lng_exd_wizard_icon());
			Ui::AddSkip(content, style::ConvertScale(4));
			const auto variants = AppIcon::Variants();
			const auto count = int(variants.size());
			const auto titles = [&] {
				auto result = std::vector<QString>();
				for (const auto &variant : variants) {
					result.push_back(AppIcon::Title(variant.id));
				}
				return result;
			}();
			const auto images = std::make_shared<std::vector<QImage>>();
			const auto ratio = style::DevicePixelRatio();
			const auto size = st::exdAppIconSize;
			const auto render = [=] {
				images->clear();
				for (const auto &variant : variants) {
					auto image = AppIcon::Render(
						size * ratio,
						variant.id,
						state->square);
					image.setDevicePixelRatio(ratio);
					images->push_back(std::move(image));
				}
			};
			render();
			const auto columns = 3;
			const auto cell = st::exdAppIconCellWidth;
			const auto cellHeight = st::exdAppIconCellHeight;
			const auto rows = (count + columns - 1) / columns;
			const auto gridCard = Exd::Md3::AddCard(content, 10);
			const auto grid = gridCard->add(
				object_ptr<Ui::FixedHeightWidget>(
					gridCard,
					rows * cellHeight),
				style::margins(
					style::ConvertScale(12),
					style::ConvertScale(6),
					style::ConvertScale(12),
					style::ConvertScale(4)));
			const auto left = [=] {
				return (grid->width() - columns * cell) / 2;
			};
			const auto selected = [=] {
				for (auto i = 0; i != count; ++i) {
					if (variants[i].id == state->iconId) {
						return i;
					}
				}
				return 0;
			};
			grid->paintRequest() | rpl::on_next([=] {
				auto p = QPainter(grid);
				auto hq = PainterHighQualityEnabler(p);
				for (auto i = 0; i != count; ++i) {
					const auto x = left() + (i % columns) * cell;
					const auto y = (i / columns) * cellHeight + 4;
					const auto rect = QRect(
						x + (cell - size) / 2,
						y,
						size,
						size);
					p.drawImage(rect, (*images)[i]);
					if (i == selected()) {
						p.setBrush(Qt::NoBrush);
						p.setPen(QPen(
							st::windowActiveTextFg,
							st::lineWidth * 2));
						const auto outer = rect.marginsAdded({ 4, 4, 4, 4 });
						if (state->square) {
							const auto radius = outer.width() * 0.25;
							p.drawRoundedRect(outer, radius, radius);
						} else {
							p.drawEllipse(outer);
						}
					}
					p.setPen(st::windowFg);
					p.setFont(st::exdAppIconCaptionFont);
					p.drawText(
						QRect(
							x,
							y + size + st::exdAppIconCaptionSkip,
							cell,
							st::exdAppIconCaptionFont->height),
						Qt::AlignHCenter | Qt::AlignTop,
						st::exdAppIconCaptionFont->elided(
							titles[i],
							cell - 4));
				}
			}, grid->lifetime());
			grid->setCursor(style::cur_pointer);
			grid->events(
			) | rpl::filter([](not_null<QEvent*> e) {
				return e->type() == QEvent::MouseButtonRelease;
			}) | rpl::on_next([=](not_null<QEvent*> e) {
				const auto point = static_cast<QMouseEvent*>(e.get())->pos();
				const auto column = (point.x() - left()) / cell;
				const auto row = point.y() / cellHeight;
				const auto index = row * columns + column;
				if (point.x() < left()
					|| column >= columns
					|| index < 0
					|| index >= count) {
					return;
				}
				state->iconId = variants[index].id;
				grid->update();
			}, grid->lifetime());
			Ui::AddSkip(content, style::ConvertScale(8));
			const auto shapeCard = Exd::Md3::AddCard(content, 0);
			Exd::Md3::AddCardToggle(
				shapeCard,
				tr::lng_exd_app_icon_square(tr::now),
				state->square,
				[=](bool checked) {
					state->square = checked;
					render();
					grid->update();
				});
			addBackButton(0);
			box->addButton(tr::lng_exd_wizard_next(), [=] {
				crl::on_main(box, [=] {
					state->step = 2;
					(*rebuild)();
				});
			});
		};
		const auto fillSettings = [=] {
			addTitle(tr::lng_exd_wizard_settings());
			Ui::AddSkip(content, style::ConvertScale(4));
			const auto card = Exd::Md3::AddCard(content, 0);
			const auto toggle = [=](
					const QString &key,
					rpl::producer<QString> title,
					Fn<void(bool)> apply) {
				const auto button = card->add(
					object_ptr<Ui::SettingsButton>(
						card,
						std::move(title),
						st::settingsButtonNoIcon));
				button->toggleOn(rpl::single(Bool(key)));
				button->toggledChanges(
				) | rpl::on_next([=](bool value) {
					if (apply) {
						apply(value);
					} else {
						Config::Instance().setBool(key, value);
					}
				}, button->lifetime());
			};
			if (WsProxy::Available()) {
				toggle(
					u"ws_proxy"_q,
					tr::lng_exd_ws_proxy(),
					[](bool v) { WsProxy::SetEnabled(v); });
			}
			toggle(
				u"time_with_seconds"_q,
				tr::lng_exd_time_seconds(),
				nullptr);
			toggle(u"hide_phone"_q, tr::lng_exd_hide_phone(), nullptr);
			toggle(
				u"local_premium_emoji"_q,
				tr::lng_exd_premium_emoji(),
				nullptr);
			toggle(u"chars_counter"_q, tr::lng_exd_chars_counter(), nullptr);
			{
				const auto button = card->add(
					object_ptr<Ui::SettingsButton>(
						card,
						tr::lng_exd_default_client(),
						st::settingsButtonNoIcon));
				button->toggleOn(rpl::single(false));
				button->toggledChanges(
				) | rpl::filter(
					rpl::mappers::_1
				) | rpl::on_next([=] {
					AppIcon::MakeDefaultClient();
				}, button->lifetime());
			}
			Ui::AddSkip(content, style::ConvertScale(6));
			addText(tr::lng_exd_wizard_settings_about());
			addBackButton(1);
			box->addButton(tr::lng_exd_wizard_next(), [=] {
				crl::on_main(box, [=] {
					state->step = 3;
					(*rebuild)();
				});
			});
		};
		const auto fillPremium = [=] {
			addTitle(tr::lng_exd_premium_title());
			addText(tr::lng_exd_premium_wizard_text());
			FillPremium(content, controller);
			addBackButton(2);
			box->addButton(tr::lng_exd_wizard_finish(), [=] {
				Config::Instance().setBool(u"premium_wizard_shown"_q, true);
				finish();
			});
		};
		*rebuild = [=] {
			box->clearButtons();
			box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });
			content->clear();
			switch (state->step) {
			case 0: fillWelcome(); break;
			case 1: fillIcon(); break;
			case 2: fillSettings(); break;
			default: fillPremium(); break;
			}
			content->resizeToWidth(boxWidth);
		};
		(*rebuild)();
		box->boxClosing() | rpl::on_next([=] {
			Config::Instance().setBool(u"wizard_shown"_q, true);
		}, box->lifetime());
	}));
}

void StartWelcome() {
	static auto started = false;
	if (started) {
		return;
	}
	started = true;
	Core::App().domain().activeSessionValue(
	) | rpl::filter([](Main::Session *session) {
		return session != nullptr;
	}) | rpl::take(1) | rpl::on_next([](Main::Session *session) {
		const auto premiumOnly = Bool(u"wizard_shown"_q);
		if (premiumOnly && Bool(u"premium_wizard_shown"_q)) {
			return;
		}
		base::call_delayed(1500, [=] {
			const auto window = Core::App().activePrimaryWindow();
			const auto controller = window
				? window->sessionController()
				: nullptr;
			if (!controller) {
				return;
			}
			if (premiumOnly) {
				ShowPremiumBox(controller);
			} else {
				ShowWelcomeBox(controller);
			}
		});
	}, Lifetime());
}

} // namespace Exd
