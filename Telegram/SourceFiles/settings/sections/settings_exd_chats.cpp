#include "settings/sections/settings_exd_common.h"

#include "boxes/reactions_settings_box.h"
#include "ui/boxes/single_choice_box.h"
#include "exd/exd_menu.h"
#include "exd/molten_chat_extras.h"
#include "exd/molten_custom_commands.h"
#include "exd/molten_url_cleaner.h"
#include "lang/lang_keys.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/wrap/vertical_layout_reorder.h"
#include "window/window_session_controller.h"
#include "styles/style_chat.h"
#include "styles/style_chat_style.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

#include <QtCore/QLocale>
#include <QtCore/QTime>
#include <QtGui/QPainterPath>

#include <utility>

namespace Settings::ExdUi {
namespace {

using namespace Builder;

void AddLocalizedChoice(
		SectionBuilder &builder,
		const QString &key,
		const QString &enTitle,
		const QString &ruTitle,
		std::vector<std::pair<QString, QString>> options,
		QStringList keywords = {},
		const style::icon *icon = nullptr,
		std::optional<M3Pair> m3Colors = std::nullopt) {
	const auto controller = builder.controller();
	const auto titleText = [=] { return LocalizedNow(enTitle, ruTitle); };
	const auto optionText = [=](int index) {
		const auto clamped = std::clamp(index, 0, int(options.size()) - 1);
		return LocalizedNow(options[clamped].first, options[clamped].second);
	};
	auto descriptor = (icon && m3Colors)
		? M3Icon(icon, *m3Colors)
		: (icon ? IconDescriptor{ icon } : IconDescriptor{});
	builder.addButton({
		.id = u"exd/"_q + key,
		.title = Localized(enTitle, ruTitle),
		.st = icon ? &st::settingsButton : &st::settingsButtonNoIcon,
		.icon = std::move(descriptor),
		.label = Config().intChanges(key) | rpl::map(optionText),
		.onClick = [=] {
			if (!controller) {
				return;
			}
			auto texts = std::vector<QString>();
			texts.reserve(options.size());
			for (auto i = 0; i != int(options.size()); ++i) {
				texts.push_back(optionText(i));
			}
			const auto current = std::clamp(
				Exd::Int(key),
				0,
				int(options.size()) - 1);
			controller->show(Box([=](not_null<Ui::GenericBox*> box) {
				SingleChoiceBox(box, {
					.title = rpl::single(titleText()),
					.options = texts,
					.initialSelection = current,
					.callback = [=](int index) {
						Config().setInt(key, index);
					},
				});
			}));
		},
		.keywords = std::move(keywords),
	});
}

[[nodiscard]] int RoundPreviewSide(int mode) {
	return (mode == 1)
		? style::ConvertScale(320)
		: (mode == 2)
		? style::ConvertScale(400)
		: int(st::maxVideoMessageSize);
}

[[nodiscard]] QSize RoundPopupSize(int mode) {
	const auto skip = st::exdPreviewSkip;
	const auto side = RoundPreviewSide(mode);
	const auto &font = st::msgDateFont;
	const auto time = QLocale().toString(QTime(12, 30), QLocale::ShortFormat);
	const auto timeWidth = font->width(time) + style::ConvertScale(7) * 2;
	return QSize(
		skip + timeWidth + skip / 2 + side + skip,
		side + skip * 2);
}

[[nodiscard]] int StickerPreviewSide(int value) {
	return std::clamp(
		int(st::maxStickerSize) * value / 14,
		style::ConvertScale(50),
		style::ConvertScale(512));
}

[[nodiscard]] QSize StickerPopupSize(int value) {
	const auto skip = st::exdPreviewSkip;
	const auto side = StickerPreviewSide(value);
	return QSize(
		std::max(side * 2 + skip * 3, style::ConvertScale(260)),
		side + st::exdPreviewBubble + skip * 3);
}

void PaintRoundPreview(QPainter &p, QRect frame, int mode) {
	static const auto image = QImage(u":/gui/art/exd_round_preview.jpg"_q);
	const auto skip = st::exdPreviewSkip;
	const auto side = RoundPreviewSide(mode);
	const auto circle = QRect(
		frame.x() + frame.width() - skip - side,
		frame.y() + skip,
		side,
		side);
	auto hq = PainterHighQualityEnabler(p);
	{
		auto path = QPainterPath();
		path.addEllipse(circle);
		p.save();
		p.setClipPath(path);
		p.drawImage(circle, image);
		p.restore();
	}
	const auto line = std::max(style::ConvertScale(3), 2);
	auto pen = QPen(QColor(255, 255, 255, 220), line);
	pen.setCapStyle(Qt::RoundCap);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);
	const auto arc = QRectF(circle).marginsRemoved(
		{ line * 1.5, line * 1.5, line * 1.5, line * 1.5 });
	p.drawArc(arc, 90 * 16, -130 * 16);
	p.setPen(Qt::NoPen);

	const auto &font = st::msgDateFont;
	const auto padding = style::ConvertScale(7);
	const auto gap = style::ConvertScale(4);
	const auto &mute = st::historyVideoMessageMute;
	const auto label = u"0:12"_q;
	const auto dot = style::ConvertScale(4);
	const auto height = std::max(font->height, mute.height()) + 4;
	const auto width = padding
		+ font->width(label)
		+ gap + dot
		+ gap + mute.width()
		+ padding;
	const auto pill = QRect(
		circle.x(),
		circle.y() + circle.height() - height,
		width,
		height);
	p.setBrush(st::msgServiceBg);
	p.drawRoundedRect(pill, height / 2., height / 2.);
	p.setPen(st::msgServiceFg);
	p.setFont(font);
	auto x = pill.x() + padding;
	p.drawText(
		QRect(x, pill.y(), font->width(label), pill.height()),
		Qt::AlignCenter,
		label);
	x += font->width(label) + gap;
	p.setPen(Qt::NoPen);
	p.setBrush(st::msgServiceFg);
	p.drawEllipse(QRect(x, pill.y() + (pill.height() - dot) / 2, dot, dot));
	x += dot + gap;
	mute.paint(
		p,
		x,
		pill.y() + (pill.height() - mute.height()) / 2,
		frame.width(),
		st::msgServiceFg->c);

	const auto time = QLocale().toString(QTime(12, 30), QLocale::ShortFormat);
	const auto timeWidth = font->width(time) + padding * 2;
	const auto timeRect = QRect(
		circle.x() - timeWidth - skip / 2,
		circle.y() + circle.height() - height,
		timeWidth,
		height);
	p.setBrush(st::msgServiceBg);
	p.drawRoundedRect(timeRect, height / 2., height / 2.);
	p.setPen(st::msgServiceFg);
	p.drawText(timeRect, Qt::AlignCenter, time);
	p.setPen(Qt::NoPen);
}

void PaintStickerPreview(QPainter &p, QRect frame, int value) {
	static const auto image = QImage(u":/gui/art/molten_icons/default.png"_q);
	const auto skip = st::exdPreviewSkip;
	const auto side = StickerPreviewSide(value);
	const auto bubble = QRectF(
		frame.x() + skip,
		frame.y() + skip,
		frame.width() * 0.5,
		st::exdPreviewBubble);
	p.setPen(Qt::NoPen);
	p.setBrush(st::msgInBg);
	p.drawRoundedRect(bubble, st::bubbleRadiusLarge, st::bubbleRadiusLarge);
	PaintTextBars(
		p,
		bubble.marginsRemoved({ 12., 6., 12., 6. }),
		st::msgInDateFg,
		2);
	const auto sticker = QRect(
		frame.x() + frame.width() - skip - side,
		frame.y() + frame.height() - skip - side,
		side,
		side);
	const auto shape = Exd::Int(u"sticker_shape"_q);
	if (shape == 1 || shape == 2) {
		auto hq = PainterHighQualityEnabler(p);
		auto path = QPainterPath();
		const auto radius = (shape == 1) ? side * 0.14 : side * 0.30;
		path.addRoundedRect(QRectF(sticker), radius, radius);
		p.save();
		p.setClipPath(path);
		p.drawImage(sticker, image);
		p.restore();
	} else {
		p.drawImage(sticker, image);
	}
	const auto timeMode = Exd::Int(u"sticker_time"_q);
	if (timeMode != 2) {
		const auto time = QLocale().toString(
			QTime::currentTime(),
			QLocale::ShortFormat);
		const auto &font = st::msgDateFont;
		const auto width = font->width(time) + skip;
		const auto height = font->height + 4;
		const auto rect = (timeMode == 1)
			? QRect(
				sticker.x() - width - skip / 2,
				sticker.bottom() - height,
				width,
				height)
			: QRect(
				sticker.right() - width - 4,
				sticker.bottom() - height - 4,
				width,
				height);
		p.setBrush(st::msgServiceBg);
		p.drawRoundedRect(rect, height / 2., height / 2.);
		p.setPen(st::msgServiceFg);
		p.setFont(font);
		p.drawText(rect, Qt::AlignCenter, time);
		p.setPen(Qt::NoPen);
	}
}

void PaintGesturesPreview(
		QPainter &p,
		QRect frame,
		const std::vector<const Phrase*> &actions) {
	const auto skip = st::exdPreviewSkip;
	const auto height = st::exdPreviewBubble;
	const auto width = frame.width() * 0.5;
	const auto &font = st::normalFont;
	const auto paintBubble = [&](bool out, int top, int action) {
		const auto x = out
			? (frame.x() + frame.width() - skip - width)
			: (frame.x() + skip);
		const auto bubble = QRectF(x, top, width, height);
		p.setPen(Qt::NoPen);
		p.setBrush(out ? st::msgOutBg : st::msgInBg);
		p.drawRoundedRect(
			bubble,
			st::bubbleRadiusLarge,
			st::bubbleRadiusLarge);
		PaintTextBars(
			p,
			bubble.marginsRemoved({ 12., 6., 12., 6. }),
			out ? st::msgOutDateFg : st::msgInDateFg,
			2);
		const auto index = std::clamp(action, 0, int(actions.size()) - 1);
		const auto label = (*actions[index])(tr::now);
		const auto labelWidth = font->width(label) + skip;
		const auto labelHeight = font->height + 6;
		const auto labelRect = QRect(
			out
				? int(bubble.x() - labelWidth - skip / 2)
				: int(bubble.right() + skip / 2),
			int(bubble.y() + (height - labelHeight) / 2),
			labelWidth,
			labelHeight);
		p.setBrush(st::activeButtonBg);
		p.drawRoundedRect(labelRect, labelHeight / 2., labelHeight / 2.);
		p.setPen(st::activeButtonFg);
		p.setFont(font);
		p.drawText(labelRect, Qt::AlignCenter, label);
	};
	paintBubble(
		false,
		frame.y() + skip,
		Exd::Int(u"double_click_incoming"_q));
	paintBubble(
		true,
		frame.y() + skip * 2 + height,
		Exd::Int(u"double_click_outgoing"_q));
}

void ShowGifBotBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(tr::lng_exd_gif_bot());
		const auto field = box->addRow(object_ptr<Ui::InputField>(
			box,
			st::defaultInputField,
			rpl::single(u"@gif"_q),
			Exd::String(u"gif_bot"_q)));
		box->addRow(
			object_ptr<Ui::FlatLabel>(
				box,
				tr::lng_exd_gif_bot_about(),
				st::boxDividerLabel),
			st::exdQuickAboutPadding);
		const auto save = [=] {
			Config().setString(
				u"gif_bot"_q,
				field->getLastText().trimmed().remove('@'));
			box->closeBox();
		};
		field->submits() | rpl::on_next(save, field->lifetime());
		box->setFocusCallback([=] { field->setFocusFast(); });
		box->addButton(tr::lng_settings_save(), save);
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

void ShowQuickActionsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		constexpr auto kLimit = 5;
		box->setTitle(tr::lng_exd_quick_actions_buttons());
		box->addButton(tr::lng_box_done(), [=] { box->closeBox(); });

		auto chosen = Exd::String(u"menu_quick_items"_q).split(
			',',
			Qt::SkipEmptyParts);
		auto order = chosen;
		for (const auto &id : Exd::QuickActionIds()) {
			if (!order.contains(id)) {
				order.push_back(id);
			}
		}
		const auto state = box->lifetime().make_state<QStringList>(chosen);
		const auto list = box->addRow(
			object_ptr<Ui::VerticalLayout>(box),
			style::margins());
		const auto dragging = list->lifetime().make_state<bool>(false);
		const auto save = [=] {
			auto result = QStringList();
			for (auto i = 0; i != list->count(); ++i) {
				const auto id = list->widgetAt(i)->property(
					"exd_quick_id").toString();
				if (state->contains(id)) {
					result.push_back(id);
				}
			}
			*state = result;
			Config().setString(u"menu_quick_items"_q, result.join(','));
		};
		for (const auto &id : order) {
			const auto button = list->add(Settings::CreateButtonWithIcon(
				list,
				rpl::single(Exd::QuickActionTitle(id)),
				st::settingsButton,
				{ Exd::QuickActionIcon(id) }));
			button->setProperty("exd_quick_id", id);
			const auto forced = button->lifetime().make_state<
				rpl::event_stream<bool>>();
			button->toggleOn(rpl::single(
				chosen.contains(id)
			) | rpl::then(forced->events()), true);
			button->setClickedCallback([=] {
				if (!*dragging) {
					forced->fire(!button->toggled());
				}
			});
			button->toggledValue(
			) | rpl::skip(1) | rpl::on_next([=](bool on) {
				if (on && !state->contains(id)) {
					if (state->size() >= kLimit) {
						controller->showToast(
							tr::lng_exd_quick_actions_limit(tr::now));
						crl::on_main(button, [=] {
							forced->fire(false);
						});
						return;
					}
					state->push_back(id);
				} else if (!on) {
					state->removeAll(id);
				}
				save();
			}, button->lifetime());
		}
		const auto reorder = list->lifetime().make_state<
			Ui::VerticalLayoutReorder>(list);
		reorder->updates(
		) | rpl::on_next([=](Ui::VerticalLayoutReorder::Single data) {
			using State = Ui::VerticalLayoutReorder::State;
			if (data.state == State::Started) {
				*dragging = true;
				return;
			}
			crl::on_main(list, [=] {
				*dragging = false;
			});
			if (data.state == State::Applied) {
				save();
			}
		}, list->lifetime());
		reorder->start();
		box->addRow(
			object_ptr<Ui::FlatLabel>(
				box,
				tr::lng_exd_quick_actions_about(),
				st::boxDividerLabel),
			st::exdQuickAboutPadding);
	}));
}

void ShowUrlCleanerRulesBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(Localized(
			u"URL Cleaner Tracking Rules"_q,
			u"\u041F\u0440\u0430\u0432\u0438\u043B\u0430 \u043E\u0447\u0438\u0441\u0442\u043A\u0438 URL"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto container = box->verticalLayout();
		AddSafeMd3SectionLabel(
			container,
			LocalizedNow(
				u"New $removeparam rule"_q,
				u"\u041D\u043E\u0432\u043E\u0435 \u043F\u0440\u0430\u0432\u0438\u043B\u043E $removeparam"_q));
		const auto inputCard = AddSafeMd3Card(container, 8);
		const auto field = inputCard->add(
			object_ptr<Ui::InputField>(
				inputCard,
				st::defaultInputField,
				Localized(
					u"e.g. ||example.com^$removeparam=ref or utm_*"_q,
					u"\u043D\u0430\u043F\u0440. ||example.com^$removeparam=ref \u0438\u043B\u0438 utm_*"_q)),
			style::margins(
				style::ConvertScale(16),
				style::ConvertScale(4),
				style::ConvertScale(16),
				style::ConvertScale(8)));
		const auto submitRule = [=] {
			if (Exd::UrlCleaner::AddCustomRule(field->getLastText())) {
				controller->showToast(LocalizedNow(
					u"Tracking rule added"_q,
					u"\u041F\u0440\u0430\u0432\u0438\u043B\u043E \u0434\u043E\u0431\u0430\u0432\u043B\u0435\u043D\u043E"_q));
				box->closeBox();
				ShowUrlCleanerRulesBox(controller);
			} else {
				controller->showToast(LocalizedNow(
					u"Invalid rule syntax"_q,
					u"\u041D\u0435\u043A\u043E\u0440\u0440\u0435\u043A\u0442\u043D\u044B\u0439 \u0441\u0438\u043D\u0442\u0430\u043A\u0441\u0438\u0441 \u043F\u0440\u0430\u0432\u0438\u043B\u0430"_q));
			}
		};
		field->submits() | rpl::on_next(submitRule, field->lifetime());

		const auto actionCard = AddSafeMd3Card(container);
		Exd::Md3::AddCardRow(
			actionCard,
			LocalizedNow(
				u"Add Tracking Rule"_q,
				u"\u0414\u043E\u0431\u0430\u0432\u0438\u0442\u044C \u043F\u0440\u0430\u0432\u0438\u043B\u043E"_q),
			LocalizedNow(
				u"Supports param, prefix*, ||domain^$removeparam=param, /regex/"_q,
				u"\u041F\u043E\u0434\u0434\u0435\u0440\u0436\u043A\u0430 param, prefix*, ||domain^$removeparam=param, /regex/"_q),
			submitRule);

		const auto rules = Exd::UrlCleaner::CustomRulesRaw();
		if (!rules.isEmpty()) {
			AddSafeMd3SectionLabel(
				container,
				LocalizedNow(
					u"Active custom rules (click to remove)"_q,
					u"\u0410\u043A\u0442\u0438\u0432\u043D\u044B\u0435 \u043F\u0440\u0430\u0432\u0438\u043B\u0430 (\u043D\u0430\u0436\u043C\u0438\u0442\u0435 \u0434\u043B\u044F \u0443\u0434\u0430\u043B\u0435\u043D\u0438\u044F)"_q));
			const auto listCard = AddSafeMd3Card(container);
			for (auto i = 0; i != rules.size(); ++i) {
				const auto raw = rules[i];
				const auto parsed = Exd::UrlCleaner::ParseRule(raw);
				const auto scope = (parsed && !parsed->domain.isEmpty())
					? parsed->domain
					: LocalizedNow(u"All domains"_q, u"\u0412\u0441\u0435 \u0434\u043E\u043C\u0435\u043D\u044B"_q);
				Exd::Md3::AddCardRow(
					listCard,
					raw,
					scope,
					[=] {
						Exd::UrlCleaner::RemoveCustomRule(i);
						box->closeBox();
						ShowUrlCleanerRulesBox(controller);
					},
					LocalizedNow(u"Remove"_q, u"\u0423\u0434\u0430\u043B\u0438\u0442\u044C"_q));
			}
			box->addLeftButton(
				Localized(u"Clear All"_q, u"\u041E\u0447\u0438\u0441\u0442\u0438\u0442\u044C \u0432\u0441\u0451"_q),
				[=] {
					Exd::UrlCleaner::ClearCustomRules();
					box->closeBox();
					ShowUrlCleanerRulesBox(controller);
				});
		}

		box->setFocusCallback([=] { field->setFocusFast(); });
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void RegisterChatsSearchEntries() {
	const auto section = ExdChatsId();
	auto add = [&](
			const QString &controlId,
			const QString &title,
			const QString &subtitle,
			const QString &keywords) {
		RegisterSearchEntry({
			.title = title,
			.subtitle = subtitle,
			.keywords = keywords,
			.sectionId = section,
			.controlId = controlId,
		});
	};
	add(u"exd/exd_round_size"_q,
		LocalizedNow(u"Round Video Message Size"_q, u"\u0420\u0430\u0437\u043C\u0435\u0440 \u0432\u0438\u0434\u0435\u043E\u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0439"_q),
		LocalizedNow(u"Small, Medium, Large with live preview"_q, u"\u041C\u0430\u043B\u0435\u043D\u044C\u043A\u0438\u0439, \u0421\u0440\u0435\u0434\u043D\u0438\u0439, \u041A\u0440\u0443\u043F\u043D\u044B\u0439"_q),
		u"round video circle size exd_round_size"_q);
	add(u"exd/delete_animation_style"_q,
		LocalizedNow(u"Delete Animation Style"_q, u"\u0410\u043D\u0438\u043C\u0430\u0446\u0438\u044F \u0443\u0434\u0430\u043B\u0435\u043D\u0438\u044F"_q),
		LocalizedNow(u"Off, MD3 Spring, Dissolve"_q, u"\u0412\u044B\u043A\u043B, MD3 Spring, \u0420\u0430\u0441\u0442\u0432\u043E\u0440\u0435\u043D\u0438\u0435"_q),
		u"delete animation spring dissolve message"_q);
	add(u"exd/colored_text"_q,
		LocalizedNow(u"Colored Text"_q, u"\u0426\u0432\u0435\u0442\u043D\u043E\u0439 \u0442\u0435\u043A\u0441\u0442"_q),
		LocalizedNow(u"Render tg://color formatted text"_q, u"\u041E\u0442\u043E\u0431\u0440\u0430\u0436\u0435\u043D\u0438\u0435 \u0446\u0432\u0435\u0442\u043D\u043E\u0433\u043E \u0442\u0435\u043A\u0441\u0442\u0430 tg://color"_q),
		u"color colored text link"_q);
	add(u"exd/exd_paste_guard"_q,
		LocalizedNow(u"Paste Guard"_q, u"\u0417\u0430\u0449\u0438\u0442\u0430 \u0432\u0441\u0442\u0430\u0432\u043A\u0438"_q),
		LocalizedNow(u"Warn before pasting tokens or secrets"_q, u"\u041F\u0440\u0435\u0434\u0443\u043F\u0440\u0435\u0436\u0434\u0430\u0442\u044C \u043F\u0435\u0440\u0435\u0434 \u0432\u0441\u0442\u0430\u0432\u043A\u043E\u0439 \u0442\u043E\u043A\u0435\u043D\u043E\u0432"_q),
		u"paste guard clipboard token secret exd_paste_guard"_q);
	add(u"exd/exd_keyword_radar"_q,
		LocalizedNow(u"Keyword Radar"_q, u"\u0420\u0430\u0434\u0430\u0440 \u043A\u043B\u044E\u0447\u0435\u0432\u044B\u0445 \u0441\u043B\u043E\u0432"_q),
		LocalizedNow(u"Highlight watched words and name mentions"_q, u"\u041E\u0442\u0441\u043B\u0435\u0436\u0438\u0432\u0430\u0442\u044C \u043A\u043B\u044E\u0447\u0435\u0432\u044B\u0435 \u0441\u043B\u043E\u0432\u0430 \u0438 \u0443\u043F\u043E\u043C\u0438\u043D\u0430\u043D\u0438\u044F"_q),
		u"keyword radar alert mention exd_keyword_radar"_q);
	add(u"exd/url_cleaner_custom_rules"_q,
		LocalizedNow(u"URL Cleaner Rules"_q, u"\u041F\u0440\u0430\u0432\u0438\u043B\u0430 \u043E\u0447\u0438\u0441\u0442\u043A\u0438 URL"_q),
		LocalizedNow(u"Custom $removeparam tracking rules"_q, u"\u041F\u043E\u043B\u044C\u0437\u043E\u0432\u0430\u0442\u0435\u043B\u044C\u0441\u043A\u0438\u0435 \u043F\u0440\u0430\u0432\u0438\u043B\u0430 $removeparam"_q),
		u"url cleaner removeparam tracking utm rule editor"_q);
	add(u"exd/menu_quick_row"_q,
		LocalizedNow(u"Quick Actions Row"_q, u"\u0421\u0442\u0440\u043E\u043A\u0430 \u0431\u044B\u0441\u0442\u0440\u044B\u0445 \u0434\u0435\u0439\u0441\u0442\u0432\u0438\u0439"_q),
		LocalizedNow(u"Enable & configure quick action buttons"_q, u"\u0412\u043A\u043B\u044E\u0447\u0435\u043D\u0438\u0435 \u0438 \u043D\u0430\u0441\u0442\u0440\u043E\u0439\u043A\u0430 \u043A\u043D\u043E\u043F\u043E\u043A"_q),
		u"quick actions swipe hover order"_q);
	add(u"exd/molten_bookmarks"_q,
		LocalizedNow(u"Chat Tools"_q, u"\u0418\u043D\u0441\u0442\u0440\u0443\u043C\u0435\u043D\u0442\u044B \u0447\u0430\u0442\u043E\u0432"_q),
		LocalizedNow(u"Bookmarks, local names, regex filters, custom commands"_q, u"\u0417\u0430\u043A\u043B\u0430\u0434\u043A\u0438, \u043B\u043E\u043A\u0430\u043B\u044C\u043D\u044B\u0435 \u0438\u043C\u0435\u043D\u0430, regex-\u0444\u0438\u043B\u044C\u0442\u0440\u044B, \u043A\u043E\u043C\u0430\u043D\u0434\u044B"_q),
		u"bookmarks local names alias regex filter commands"_q);
}

} // namespace

void FillChatsPage(SectionBuilder &builder) {
	RegisterChatsSearchEntries();
	const auto controller = builder.controller();
	const auto actions = std::vector<const Phrase*>{
		&tr::lng_exd_action_reply,
		&tr::lng_exd_action_reaction,
		&tr::lng_exd_action_edit,
		&tr::lng_exd_action_copy,
		&tr::lng_exd_action_forward,
		&tr::lng_exd_action_none,
	};

	// --- Sub-Pages ---
	AddCardSection(builder, tr::lng_molten_chats_section(), [&] {
		builder.addSectionButton({
			.title = Localized(
				u"Menus & Buttons"_q,
				u"\u041C\u0435\u043D\u044E \u0438 \u043A\u043D\u043E\u043F\u043A\u0438"_q),
			.targetSection = ExdMenusButtonsId(),
			.icon = M3Icon(&st::menuIconSettings, kM3SkyBlue),
		});
		builder.addSectionButton({
			.title = Localized(
				u"Hide Elements"_q,
				u"\u0421\u043A\u0440\u044B\u0442\u044C \u044D\u043B\u0435\u043C\u0435\u043D\u0442\u044B"_q),
			.targetSection = ExdHideElementsId(),
			.icon = M3Icon(&st::menuIconChats, kM3Slate),
		});
		builder.addSectionButton({
			.title = tr::lng_exd_photos_videos(),
			.targetSection = ExdMediaCameraId(),
			.icon = M3Icon(&st::menuIconPhoto, kM3Green),
		});
		builder.addSectionButton({
			.title = tr::lng_molten_feed_settings(),
			.targetSection = ExdFeedId(),
			.icon = M3Icon(&st::menuIconChannel, kM3Orange),
		});
		builder.addSectionButton({
			.title = tr::lng_molten_voice_title(),
			.targetSection = ExdVoiceChangerId(),
			.icon = M3Icon(&st::menuIconSoundOn, kM3Coral),
		});
		builder.addSectionButton({
			.title = tr::lng_molten_inline_math(),
			.targetSection = ExdInlineMathId(),
			.icon = M3Icon(&st::menuIconCustomize, kM3RoyalBlue),
		});
	});

	// --- Stickers & Emoji (Gaps #44, #50, #52) ---
	AddCardSection(builder, tr::lng_exd_stickers(), [&] {
		const auto rounds = std::vector<const Phrase*>{
			&tr::lng_exd_round_size_small,
			&tr::lng_exd_round_size_medium,
			&tr::lng_exd_round_size_large,
		};
		AddSlider(
			builder,
			u"exd_round_size"_q,
			tr::lng_exd_round_size,
			{ 0, 1, 2 },
			{ &tr::lng_exd_round_size_small, &tr::lng_exd_round_size_large },
			[=](int value) { return (*rounds[value])(tr::now); },
			true,
			RoundPopupSize,
			[](QPainter &p, QRect frame, int value) {
				PaintRoundPreview(p, frame, value);
			});
		auto sizes = std::vector<int>();
		for (auto i = 4; i <= 20; ++i) {
			sizes.push_back(i);
		}
		AddSlider(
			builder,
			u"sticker_size"_q,
			tr::lng_exd_sticker_size,
			std::move(sizes),
			{ &tr::lng_exd_sticker_small, &tr::lng_exd_sticker_large },
			[](int value) { return QString::number(value); },
			true,
			StickerPopupSize,
			[](QPainter &p, QRect frame, int value) {
				PaintStickerPreview(p, frame, value);
			});
		AddChoice(
			builder,
			u"sticker_time"_q,
			tr::lng_exd_sticker_time,
			{
				&tr::lng_exd_sticker_time_default,
				&tr::lng_exd_sticker_time_side,
				&tr::lng_exd_sticker_time_hidden,
			});
		builder.addButton({
			.id = u"exd/gif_bot"_q,
			.title = tr::lng_exd_gif_bot(),
			.st = &st::settingsButtonNoIcon,
			.label = Config().stringChanges(
				u"gif_bot"_q
			) | rpl::map([](const QString &bot) {
				return bot.trimmed().isEmpty()
					? u"@gif"_q
					: (u"@"_q + bot.trimmed());
			}),
			.onClick = [=] {
				if (controller) {
					ShowGifBotBox(controller);
				}
			},
			.keywords = { u"gif"_q },
		});
		AddToggle(
			builder,
			u"unlimited_recent_stickers"_q,
			tr::lng_exd_unlimited_stickers());
		builder.addButton({
			.id = u"exd/pinned_reactions"_q,
			.title = tr::lng_exd_pinned_reactions(),
			.st = &st::settingsButtonNoIcon,
			.onClick = [=] {
				if (controller) {
					controller->show(Box(ReactionsSettingsBox, controller));
				}
			},
			.keywords = { u"reactions"_q, u"pin"_q, u"favorite"_q },
		});
	});

	// --- Gestures & Quick Actions (Gaps #10, #59) ---
	AddCardSection(builder, tr::lng_exd_gestures(), [&] {
		AddChoice(
			builder,
			u"double_click_incoming"_q,
			tr::lng_exd_double_click_incoming,
			actions);
		AddChoice(
			builder,
			u"double_click_outgoing"_q,
			tr::lng_exd_double_click_outgoing,
			actions);
		AddChoice(
			builder,
			u"right_click_incoming"_q,
			tr::lng_exd_right_click_incoming,
			actions);
		AddChoice(
			builder,
			u"right_click_outgoing"_q,
			tr::lng_exd_right_click_outgoing,
			actions);
		AddLivePreview(
			builder,
			[] { return st::exdPreviewBubble * 2 + st::exdPreviewSkip * 3; },
			[=](QPainter &p, QRect frame) {
				PaintGesturesPreview(p, frame, actions);
			},
			{ u"double_click_incoming"_q, u"double_click_outgoing"_q });
		AddToggle(
			builder,
			u"menu_quick_row"_q,
			tr::lng_exd_quick_actions(),
			{ u"menu"_q, u"quick"_q, u"swipe"_q },
			tr::lng_exd_quick_actions_about_toggle(),
			true);
		builder.addButton({
			.id = u"exd/menu_quick_items"_q,
			.title = tr::lng_exd_quick_actions_buttons(),
			.st = &st::settingsButtonNoIcon,
			.onClick = [=] {
				if (controller) {
					ShowQuickActionsBox(controller);
				}
			},
			.keywords = { u"menu"_q, u"quick"_q, u"order"_q },
		});
		AddToggle(
			builder,
			u"molten_deleted_reply_quote"_q,
			Localized(
				u"Retain Deleted Reply Quotes"_q,
				u"\u0421\u043E\u0445\u0440\u0430\u043D\u044F\u0442\u044C \u0446\u0438\u0442\u0430\u0442\u044B \u0443\u0434\u0430\u043B\u0451\u043D\u043D\u044B\u0445 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0439"_q),
			{ u"deleted"_q, u"quote"_q, u"reply"_q });
		AddToggle(
			builder,
			u"molten_reply_to_deleted_as_quote"_q,
			Localized(
				u"Reply to Deleted as Quote"_q,
				u"\u041E\u0442\u0432\u0435\u0442 \u043D\u0430 \u0443\u0434\u0430\u043B\u0451\u043D\u043D\u043E\u0435 \u043A\u0430\u043A \u0446\u0438\u0442\u0430\u0442\u0430"_q),
			{ u"deleted"_q, u"quote"_q, u"reply"_q });
	}, tr::lng_exd_double_tap_about());

	// --- Text & Message Animations (Gaps #42, #53, #54) ---
	AddCardSection(
		builder,
		Localized(
			u"Text & Message Animations"_q,
			u"\u0410\u043D\u0438\u043C\u0430\u0446\u0438\u0438 \u0442\u0435\u043A\u0441\u0442\u0430 \u0438 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0439"_q),
		[&] {
			AddLocalizedChoice(
				builder,
				u"delete_animation_style"_q,
				u"Delete Animation Style"_q,
				u"\u0410\u043D\u0438\u043C\u0430\u0446\u0438\u044F \u0443\u0434\u0430\u043B\u0435\u043D\u0438\u044F"_q,
				{
					{ u"Off"_q, u"\u0412\u044B\u043A\u043B"_q },
					{ u"MD3 Spring"_q, u"MD3 Spring"_q },
					{ u"Dissolve"_q, u"\u0420\u0430\u0441\u0442\u0432\u043E\u0440\u0435\u043D\u0438\u0435"_q },
				},
				{ u"delete"_q, u"animation"_q, u"spring"_q, u"dissolve"_q },
				&st::menuIconDelete,
				kM3Coral);
		});

	// --- Chats & Replies ---
	AddCardSection(builder, tr::lng_exd_chats_section(), [&] {
		AddChoice(
			builder,
			u"bottom_button"_q,
			tr::lng_exd_bottom_button,
			{
				&tr::lng_exd_bottom_mute,
				&tr::lng_exd_bottom_discuss,
				&tr::lng_exd_bottom_hidden,
			});
		AddToggle(
			builder,
			u"colored_text"_q,
			Localized(
				u"Colored Text"_q,
				u"\u0426\u0432\u0435\u0442\u043D\u043E\u0439 \u0442\u0435\u043A\u0441\u0442"_q),
			{ u"color"_q, u"colored"_q, u"text"_q },
			tr::lng_molten_colored_text_about(),
			true);
		AddToggle(builder, u"exd_text_preview"_q, tr::lng_exd_text_preview());
		AddToggle(builder, u"comma_after_mention"_q, tr::lng_exd_comma_mention());
		AddToggle(
			builder,
			u"select_service"_q,
			tr::lng_exd_select_service(),
			{ u"select"_q, u"service"_q },
			tr::lng_exd_select_service_about(),
			true);
		AddToggle(
			builder,
			u"full_members"_q,
			tr::lng_exd_full_members(),
			{ u"members"_q, u"participants"_q },
			tr::lng_exd_full_members_about(),
			true);
		AddToggle(
			builder,
			u"quote_reply"_q,
			tr::lng_exd_quote_reply(),
			{ u"quote"_q, u"reply"_q },
			tr::lng_exd_quote_reply_about(),
			true);
		AddToggle(builder, u"chars_counter"_q, tr::lng_exd_chars_counter());
		AddToggle(
			builder,
			u"name_accent"_q,
			tr::lng_exd_name_accent(),
			{ u"color"_q, u"name"_q },
			tr::lng_exd_name_accent_about(),
			true);
	}, tr::lng_exd_hide_send_as_about());

	// --- Messages & Input ---
	AddCardSection(builder, tr::lng_exd_messages(), [&] {
		AddToggle(builder, u"remove_message_tail"_q, tr::lng_exd_remove_tail());
		AddToggle(builder, u"edited_icon"_q, tr::lng_exd_edited_icon());
		AddToggle(builder, u"online_indicator"_q, tr::lng_exd_online_indicator());
		AddToggle(builder, u"forward_count"_q, tr::lng_exd_forward_count());
		AddToggle(
			builder,
			u"exd_noise_collapse"_q,
			tr::lng_exd_noise_collapse(),
			{ u"flood"_q, u"collapse"_q, u"stickers"_q });
		AddToggle(
			builder,
			u"poll_results_before_voting"_q,
			tr::lng_exd_poll_results(),
			{ u"poll"_q },
			tr::lng_exd_poll_results_about(),
			true);
	});

	// --- Links, URL Cleaner & Safety (Gap #56) ---
	AddCardSection(builder, tr::lng_exd_safety_title(), [&] {
		AddToggle(
			builder,
			u"exd_paste_guard"_q,
			tr::lng_exd_paste_guard(),
			{ u"paste"_q, u"token"_q, u"secret"_q });
		AddToggle(
			builder,
			u"exd_link_hint"_q,
			tr::lng_exd_link_hint(),
			{ u"link"_q, u"referral"_q, u"phishing"_q });
		AddReactiveToggle(
			builder,
			u"exd/molten_url_cleaner"_q,
			u"strip_tracking_on_open"_q,
			tr::lng_molten_url_cleaner_toggle(),
			M3Icon(&st::menuIconLink, kM3Green),
			nullptr,
			{ u"url"_q, u"utm"_q, u"tracking"_q, u"link"_q });
		AddReactiveToggle(
			builder,
			u"exd/molten_url_cleaner_paste"_q,
			u"strip_tracking_on_paste"_q,
			tr::lng_molten_url_cleaner_paste(),
			M3Icon(&st::menuIconCopy, kM3Cyan),
			nullptr,
			{ u"url"_q, u"paste"_q, u"tracking"_q, u"link"_q });
		builder.addButton({
			.id = u"exd/url_cleaner_custom_rules"_q,
			.title = Localized(
				u"Custom $removeparam Rules"_q,
				u"\u041F\u0440\u0430\u0432\u0438\u043B\u0430 $removeparam"_q),
			.icon = M3Icon(&st::menuIconTagFilter, kM3Green),
			.label = Config().stringChanges(
				Exd::UrlCleaner::CustomRulesKey()
			) | rpl::map([](const QString &) {
				const auto count = Exd::UrlCleaner::CustomRulesRaw().size();
				return count
					? QString::number(count)
					: LocalizedNow(u"None"_q, u"\u041D\u0435\u0442"_q);
			}),
			.onClick = [=] {
				if (controller) {
					ShowUrlCleanerRulesBox(controller);
				}
			},
			.keywords = { u"url"_q, u"removeparam"_q, u"rule"_q, u"utm"_q, u"tracking"_q },
		});
	}, tr::lng_molten_url_cleaner_about());

	// --- Keyword Radar ---
	AddCardSection(builder, tr::lng_exd_radar_title(), [&] {
		AddToggle(
			builder,
			u"exd_keyword_radar"_q,
			tr::lng_exd_radar(),
			{ u"keyword"_q, u"radar"_q, u"mention"_q });
		AddToggle(
			builder,
			u"exd_radar_name"_q,
			tr::lng_exd_radar_name(),
			{ u"keyword"_q, u"name"_q });
		builder.addButton({
			.id = u"exd/exd_radar_words"_q,
			.title = tr::lng_exd_radar_words(),
			.icon = M3Icon(&st::menuIconSearch, kM3Amber),
			.label = Config().stringChanges(
				u"exd_radar_words"_q
			) | rpl::map([](const QString &words) {
				return words.trimmed().isEmpty()
					? tr::lng_exd_streamer_hotkey_none(tr::now)
					: words.trimmed();
			}),
			.onClick = [=] {
				if (controller) {
					ShowStringBox(
						controller,
						u"exd_radar_words"_q,
						tr::lng_exd_radar_words(),
						tr::lng_exd_radar_words_placeholder());
				}
			},
		});
	}, tr::lng_exd_radar_about());

	// --- Chat Tools (Gap #10: single deduplicated section) ---
	AddCardSection(
		builder,
		Localized(
			u"Chat Tools"_q,
			u"\u0418\u043D\u0441\u0442\u0440\u0443\u043C\u0435\u043D\u0442\u044B \u0447\u0430\u0442\u043E\u0432"_q),
		[&] {
			builder.addButton({
				.id = u"exd/molten_custom_commands"_q,
				.title = tr::lng_molten_commands_title(),
				.icon = M3Icon(&st::menuIconExperimental, kM3Cyan),
				.onClick = [=] {
					if (controller) {
						Exd::MoltenCommands::ShowSettingsBox(controller);
					}
				},
			});
			builder.addButton({
				.id = u"exd/molten_bookmarks"_q,
				.title = tr::lng_molten_bookmarks(),
				.icon = M3Icon(&st::menuIconSavedMessages, kM3Amber),
				.onClick = [=] {
					if (controller) {
						Exd::ChatExtras::ShowBookmarksBox(controller);
					}
				},
				.keywords = { u"bookmarks"_q, u"saved"_q, u"favorites"_q },
			});
			builder.addButton({
				.id = u"exd/molten_local_names"_q,
				.title = tr::lng_molten_local_names(),
				.icon = M3Icon(&st::menuIconEdit, kM3SkyBlue),
				.onClick = [=] {
					if (controller) {
						Exd::ChatExtras::ShowLocalNamesManagerBox(controller);
					}
				},
				.keywords = { u"local"_q, u"alias"_q, u"rename"_q, u"names"_q },
			});
			builder.addButton({
				.id = u"exd/molten_regex_filters"_q,
				.title = tr::lng_molten_regex_filters(),
				.icon = M3Icon(&st::menuIconTagFilter, kM3Coral),
				.onClick = [=] {
					if (controller) {
						Exd::ChatExtras::ShowRegexFiltersBox(controller);
					}
				},
				.keywords = { u"regex"_q, u"filter"_q, u"spam"_q, u"block"_q },
			});
		});
}

} // namespace Settings::ExdUi
