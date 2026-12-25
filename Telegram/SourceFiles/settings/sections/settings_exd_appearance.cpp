#include "settings/sections/settings_exd_common.h"

#include "core/application.h"
#include "exd/exd_app_icon.h"
#include "exd/molten_icon_packs.h"
#include "lang/lang_keys.h"
#include "settings/settings_common.h"
#include "ui/boxes/confirm_box.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/chat/chat_style_radius.h"
#include "ui/filter_icons.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_chat.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

#include <QtGui/QMouseEvent>
#include <QtGui/QPainterPath>

#include <algorithm>
#include <utility>
#include <vector>

namespace Settings::ExdUi {
namespace {

using namespace Builder;

[[nodiscard]] bool BoolOrDefault(const QString &key, bool def) {
	const auto val = Config().valueOf(key);
	return val.isUndefined() ? def : val.toBool(def);
}

[[nodiscard]] int IntOrDefault(const QString &key, int def, int lo, int hi) {
	const auto val = Config().valueOf(key);
	const auto n = val.isUndefined() ? def : val.toInt(def);
	return std::clamp(n, lo, hi);
}

[[nodiscard]] rpl::producer<bool> BoolValueOrDefault(
		const QString &key,
		bool def) {
	return rpl::single(
		BoolOrDefault(key, def)
	) | rpl::then(Config().changes(
	) | rpl::filter([=](const QString &changed) {
		return changed == key;
	}) | rpl::map([=] {
		return BoolOrDefault(key, def);
	}));
}

[[nodiscard]] rpl::producer<int> IntValueOrDefault(
		const QString &key,
		int def,
		int lo,
		int hi) {
	return rpl::single(
		IntOrDefault(key, def, lo, hi)
	) | rpl::then(Config().changes(
	) | rpl::filter([=](const QString &changed) {
		return changed == key;
	}) | rpl::map([=] {
		return IntOrDefault(key, def, lo, hi);
	}));
}

void RegisterAppearanceSearch(
		const QString &id,
		const QString &enTitle,
		const QString &ruTitle,
		const QString &keywords,
		const QString &enSub = QString(),
		const QString &ruSub = QString()) {
	RegisterSearchEntry({
		.title = LocalizedNow(enTitle, ruTitle),
		.subtitle = LocalizedNow(enSub, ruSub),
		.keywords = keywords,
		.sectionId = ExdAppearanceId(),
		.controlId = id,
	});
}

void AddAppearanceToggle(
		SectionBuilder &builder,
		const QString &key,
		bool def,
		const QString &enTitle,
		const QString &ruTitle,
		const style::icon &icon,
		const M3Pair &colors,
		const QString &keywords,
		bool repaint = true) {
	const auto id = u"exd/"_q + key;
	RegisterAppearanceSearch(id, enTitle, ruTitle, keywords);
	const auto button = builder.addButton({
		.id = id,
		.title = Localized(enTitle, ruTitle),
		.icon = M3Icon(&icon, colors),
		.toggled = BoolValueOrDefault(key, def),
		.keywords = keywords.split(QLatin1Char(' '), Qt::SkipEmptyParts),
	});
	if (button) {
		button->toggledChanges() | rpl::on_next([=](bool value) {
			if (BoolOrDefault(key, def) != value) {
				Config().setBool(key, value);
				if (repaint) {
					Exd::Md3::RepaintAll();
				}
			}
		}, button->lifetime());
	}
}

void AddAppearanceChoice(
		SectionBuilder &builder,
		const QString &key,
		int def,
		const QString &enTitle,
		const QString &ruTitle,
		std::vector<std::pair<QString, QString>> options,
		const style::icon &icon,
		const M3Pair &colors,
		const QString &keywords,
		rpl::producer<bool> shown = nullptr) {
	const auto controller = builder.controller();
	const auto id = u"exd/"_q + key;
	const auto maxIdx = std::max(0, int(options.size()) - 1);
	RegisterAppearanceSearch(id, enTitle, ruTitle, keywords);
	const auto optionText = [=](int idx) {
		const auto clamped = std::clamp(idx, 0, maxIdx);
		return LocalizedNow(options[clamped].first, options[clamped].second);
	};
	builder.addButton({
		.id = id,
		.title = Localized(enTitle, ruTitle),
		.icon = M3Icon(&icon, colors),
		.label = IntValueOrDefault(key, def, 0, maxIdx) | rpl::map(optionText),
		.onClick = [=] {
			if (!controller) {
				return;
			}
			auto texts = std::vector<QString>();
			texts.reserve(options.size());
			for (auto i = 0; i != int(options.size()); ++i) {
				texts.push_back(optionText(i));
			}
			const auto current = IntOrDefault(key, def, 0, maxIdx);
			controller->show(Box([=](not_null<Ui::GenericBox*> box) {
				SingleChoiceBox(box, {
					.title = Localized(enTitle, ruTitle),
					.options = texts,
					.initialSelection = current,
					.callback = [=](int index) {
						Config().setInt(key, std::clamp(index, 0, maxIdx));
						Exd::Md3::RepaintAll();
					},
				});
			}));
		},
		.keywords = keywords.split(QLatin1Char(' '), Qt::SkipEmptyParts),
		.shown = std::move(shown),
	});
}

void PaintAvatarPreview(QPainter &p, QRect frame, int corners) {
	const auto size = st::exdPreviewAvatar;
	const auto left = frame.x() + st::exdPreviewSkip;
	const auto top = frame.y() + (frame.height() - size) / 2;
	const auto radius = size * std::clamp(corners, 0, 28) / 56.;
	p.setBrush(st::windowSubTextFg);
	p.setOpacity(0.5);
	p.drawRoundedRect(QRectF(left, top, size, size), radius, radius);
	const auto line = st::exdPreviewLine;
	const auto textLeft = left + size + st::exdPreviewSkip;
	const auto available = frame.right() - textLeft - st::exdPreviewSkip;
	p.setOpacity(0.3);
	p.drawRoundedRect(
		QRectF(textLeft, top + size / 4. - line / 2., available * 0.45, line),
		line / 2.,
		line / 2.);
	p.drawRoundedRect(
		QRectF(textLeft, top + size * 3 / 4. - line / 2., available * 0.8, line),
		line / 2.,
		line / 2.);
	p.setOpacity(1.);
}

void PaintBubbleRadiusPreview(QPainter &p, QRect frame, int value) {
	const auto large = (value >= Ui::kExdBubbleRadiusDefault)
		? double(st::bubbleRadiusLarge)
		: double(std::max(1, style::ConvertScale(std::max(value, 0))));
	const auto small = std::min(double(st::bubbleRadiusSmall), large);
	const auto skip = st::exdPreviewSkip;
	const auto gap = st::msgMargin.bottom() / 2.;
	const auto height = (frame.height() - skip * 2 - gap) / 2.;
	const auto paint = [&](
			QRectF rect,
			double tl,
			double tr,
			double br,
			double bl,
			const style::color &color,
			double opacity) {
		auto path = QPainterPath();
		path.moveTo(rect.left() + tl, rect.top());
		path.lineTo(rect.right() - tr, rect.top());
		path.quadTo(rect.topRight(), { rect.right(), rect.top() + tr });
		path.lineTo(rect.right(), rect.bottom() - br);
		path.quadTo(rect.bottomRight(), { rect.right() - br, rect.bottom() });
		path.lineTo(rect.left() + bl, rect.bottom());
		path.quadTo(rect.bottomLeft(), { rect.left(), rect.bottom() - bl });
		path.lineTo(rect.left(), rect.top() + tl);
		path.quadTo(rect.topLeft(), { rect.left() + tl, rect.top() });
		path.closeSubpath();
		p.setPen(Qt::NoPen);
		p.setBrush(color);
		p.setOpacity(opacity);
		p.drawPath(path);
		p.setOpacity(0.5);
		PaintTextBars(
			p,
			rect.marginsRemoved({ 12., 6., 12., 6. }),
			st::windowFg,
			1);
		p.setOpacity(1.);
	};
	const auto top = frame.y() + skip;
	const auto inLeft = frame.x() + skip;
	paint(
		QRectF(inLeft, top, frame.width() * 0.5, height),
		large, large, large, small,
		st::windowSubTextFg, 0.3);
	paint(
		QRectF(inLeft, top + height + gap, frame.width() * 0.36, height),
		small, large, large, large,
		st::windowSubTextFg, 0.3);
	const auto outWidth = frame.width() * 0.42;
	paint(
		QRectF(
			frame.x() + frame.width() - skip - outWidth,
			top + (height + gap) / 2.,
			outWidth,
			height),
		large, large, large, large,
		st::windowActiveTextFg, 0.45);
}

void AddAppearanceSlider(
		SectionBuilder &builder,
		const QString &key,
		int def,
		int minVal,
		int maxVal,
		int step,
		const QString &enTitle,
		const QString &ruTitle,
		const QString &keywords,
		Fn<QString(int)> fmt) {
	const auto id = u"exd/"_q + key;
	RegisterAppearanceSearch(id, enTitle, ruTitle, keywords);
	builder.addControl({
		.factory = [=](not_null<Ui::VerticalLayout*> container) {
			auto result = object_ptr<Ui::VerticalLayout>(container);
			const auto raw = result.data();
			Ui::SetupGroupedRowBackground(raw);
			const auto title = raw->add(
				object_ptr<Ui::FlatLabel>(
					raw,
					Localized(enTitle, ruTitle),
					st::defaultFlatLabel),
				QMargins(
					style::ConvertScale(20),
					style::ConvertScale(8),
					style::ConvertScale(20),
					0));
			title->setAttribute(Qt::WA_TransparentForMouseEvents);
			auto sliderWithLabel = MakeSliderWithLabel(
				raw,
				st::settingsScale,
				st::settingsScaleLabel,
				st::normalFont->spacew * 2,
				st::settingsScaleLabel.style.font->width(fmt(maxVal)),
				true);
			raw->add(
				std::move(sliderWithLabel.widget),
				QMargins(
					style::ConvertScale(20),
					style::ConvertScale(2),
					style::ConvertScale(20),
					style::ConvertScale(8)));
			const auto slider = sliderWithLabel.slider;
			const auto valLabel = sliderWithLabel.label;
			slider->setMaterialStyle(Exd::Md3::Sliders());
			const auto steps = std::max(2, ((maxVal - minVal) / std::max(1, step)) + 1);
			const auto cur = IntOrDefault(key, def, minVal, maxVal);
			valLabel->setText(fmt(cur));
			const auto applyVal = [=](int v) {
				valLabel->setText(fmt(v));
				if (IntOrDefault(key, def, minVal, maxVal) != v) {
					Config().setInt(key, v);
				}
				Exd::Md3::RepaintAll();
			};
			slider->setPseudoDiscrete(
				steps,
				[=](int idx) { return minVal + idx * step; },
				cur,
				applyVal,
				applyVal);
			return object_ptr<Ui::RpWidget>(std::move(result));
		},
		.id = id,
		.keywords = keywords.split(QLatin1Char(' '), Qt::SkipEmptyParts),
	});
}

void AddLiveControlsPreview(SectionBuilder &builder) {
	builder.addControl({
		.factory = [](not_null<Ui::VerticalLayout*> container) {
			struct PreviewData {
				bool checked = true;
				double progress = 0.62;
				bool draggingSlider = false;
			};
			auto widget = object_ptr<Ui::FixedHeightWidget>(
				container,
				style::ConvertScale(78));
			const auto raw = widget.data();
			const auto state = raw->lifetime().make_state<PreviewData>();
			const auto switchRectFor = [=] {
				const auto w = style::ConvertScale(60);
				const auto h = style::ConvertScale(36);
				return QRectF(
					style::ConvertScale(18),
					(raw->height() - h) / 2.,
					w,
					h);
			};
			const auto sliderRectFor = [=] {
				const auto left = style::ConvertScale(96);
				const auto right = raw->width() - style::ConvertScale(20);
				const auto h = style::ConvertScale(34);
				return QRectF(
					left,
					(raw->height() - h) / 2.,
					std::max(double(style::ConvertScale(40)), double(right - left)),
					h);
			};
			raw->paintRequest() | rpl::on_next([=] {
				auto p = QPainter(raw);
				PainterHighQualityEnabler hq(p);
				const auto tokens = Exd::Md3::CurrentSurfaceTokens();
				const auto rad = double(style::ConvertScale(
					std::clamp(Exd::Int(u"md3_section_radius"_q), 0, 28)));
				const auto card = QRectF(raw->rect()).marginsRemoved(
					QMarginsF(style::ConvertScale(10), style::ConvertScale(4), style::ConvertScale(10), style::ConvertScale(4)));
				p.setPen(Qt::NoPen);
				p.setBrush(tokens.surfaceContainerLow);
				p.drawRoundedRect(card, std::min(rad, card.height() * 0.5), std::min(rad, card.height() * 0.5));
				Exd::Md3::PaintSwitch(
					p,
					switchRectFor(),
					state->checked,
					false,
					false,
					tokens);
				Exd::Md3::PaintSlider(
					p,
					sliderRectFor(),
					state->progress,
					state->draggingSlider,
					state->draggingSlider,
					Exd::Bool(u"md3_sliders"_q),
					tokens);
			}, raw->lifetime());
			raw->setCursor(style::cur_pointer);
			raw->events() | rpl::on_next([=](not_null<QEvent*> e) {
				if (e->type() == QEvent::MouseButtonPress) {
					const auto pos = static_cast<QMouseEvent*>(e.get())->pos();
					if (switchRectFor().adjusted(-8., -8., 8., 8.).contains(pos)) {
						state->checked = !state->checked;
						raw->update();
					} else if (sliderRectFor().adjusted(-8., -8., 8., 8.).contains(pos)) {
						const auto sr = sliderRectFor();
						state->draggingSlider = true;
						state->progress = std::clamp((pos.x() - sr.left()) / sr.width(), 0.0, 1.0);
						raw->update();
					}
				} else if (e->type() == QEvent::MouseMove && state->draggingSlider) {
					const auto pos = static_cast<QMouseEvent*>(e.get())->pos();
					const auto sr = sliderRectFor();
					state->progress = std::clamp((pos.x() - sr.left()) / sr.width(), 0.0, 1.0);
					raw->update();
				} else if (e->type() == QEvent::MouseButtonRelease && state->draggingSlider) {
					state->draggingSlider = false;
					raw->update();
				}
			}, raw->lifetime());
			Config().changes() | rpl::filter([](const QString &key) {
				return key == u"md3_switches"_q
					|| key == u"md3_switch_style"_q
					|| key == u"md3_switch_size"_q
					|| key == u"md3_switches_muted"_q
					|| key == u"md3_sliders"_q
					|| key == u"md3_slider_thickness"_q
					|| key == u"md3_section_radius"_q
					|| key == u"divider_style"_q
					|| key.startsWith(u"glass_"_q);
			}) | rpl::on_next([=] {
				raw->update();
			}, raw->lifetime());
			return object_ptr<Ui::RpWidget>(std::move(widget));
		},
		.id = u"exd/controls_live_preview"_q,
	});
}

void PaintFolderTabsPreview(QPainter &p, QRect frame) {
	const auto style = Exd::Int(u"folder_title_style"_q);
	struct Tab {
		Ui::FilterIcon icon;
		QString title;
	};
	const auto tabs = std::vector<Tab>{
		{ Ui::FilterIcon::All, tr::lng_filters_all(tr::now) },
		{ Ui::FilterIcon::Groups, tr::lng_filters_type_groups(tr::now) },
		{ Ui::FilterIcon::Channels, tr::lng_filters_type_channels(tr::now) },
	};
	const auto skip = st::exdPreviewSkip;
	const auto &font = st::semiboldFont;
	const auto count = int(tabs.size());
	const auto column = (frame.width() - 2 * skip) / count;
	const auto center = frame.y() + frame.height() / 2;
	const auto showIcon = (style != 1);
	const auto showText = (style != 2);
	for (auto i = 0; i != count; ++i) {
		const auto &tab = tabs[i];
		const auto active = (i == 0);
		const auto &icons = Ui::LookupFilterIcon(tab.icon);
		const auto icon = active ? icons.active : icons.normal;
		const auto iconWidth = showIcon ? icon->width() : 0;
		const auto gap = (showIcon && showText) ? skip / 2 : 0;
		const auto room = std::max(column - iconWidth - gap - skip, 0);
		const auto title = showText ? font->elided(tab.title, room) : QString();
		const auto textWidth = showText ? font->width(title) : 0;
		const auto width = iconWidth + gap + textWidth;
		const auto left = frame.x() + skip + column * i + (column - width) / 2;
		auto x = left;
		if (showIcon) {
			icon->paint(
				p,
				x,
				center - icon->height() / 2,
				frame.width(),
				active ? st::activeButtonBg->c : st::windowSubTextFg->c);
			x += iconWidth + gap;
		}
		if (showText) {
			p.setFont(font);
			p.setPen(active ? st::activeButtonBg : st::windowSubTextFg);
			p.drawText(
				QRect(x, frame.y(), textWidth, frame.height()),
				Qt::AlignVCenter,
				title);
		}
		if (active) {
			p.setPen(Qt::NoPen);
			p.setBrush(st::activeButtonBg);
			const auto line = st::lineWidth * 3;
			p.drawRoundedRect(
				QRect(left, frame.bottom() - line - skip / 2, width, line),
				line / 2.,
				line / 2.);
		}
	}
}

} // namespace

void ShowAppIconBoxImpl(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(tr::lng_exd_app_icon());
		box->setWidth(st::exdAppIconBoxWidth);
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });
		const auto variants = Exd::AppIcon::Variants();
		const auto count = int(variants.size());
		const auto titles = [&] {
			auto result = std::vector<QString>();
			for (const auto &variant : variants) {
				result.push_back(Exd::AppIcon::Title(variant.id));
			}
			return result;
		}();
		const auto currentId = Exd::String(u"app_icon"_q);
		const auto currentSquare = Exd::Bool(u"app_icon_square"_q);
		const auto current = [&] {
			for (auto i = 0; i != count; ++i) {
				if (variants[i].id == currentId) {
					return i;
				}
			}
			return 0;
		}();
		struct State {
			int selected = 0;
			bool square = false;
			std::vector<QImage> images;
		};
		const auto state = box->lifetime().make_state<State>();
		state->selected = current;
		state->square = currentSquare;
		const auto ratio = style::DevicePixelRatio();
		const auto size = st::exdAppIconSize;
		const auto render = [=] {
			state->images.clear();
			for (const auto &variant : variants) {
				auto image = Exd::AppIcon::Render(
					size * ratio,
					variant.id,
					state->square);
				image.setDevicePixelRatio(ratio);
				state->images.push_back(std::move(image));
			}
		};
		render();

		const auto columns = 3;
		const auto cell = st::exdAppIconCellWidth;
		const auto cellHeight = st::exdAppIconCellHeight;
		const auto rows = (count + columns - 1) / columns;
		const auto grid = box->addRow(
			object_ptr<Ui::FixedHeightWidget>(box, rows * cellHeight),
			st::exdAppIconGridPadding);
		const auto skip = [=] {
			return (grid->width() - columns * cell) / 2;
		};
		grid->paintRequest() | rpl::on_next([=] {
			auto p = QPainter(grid);
			auto hq = PainterHighQualityEnabler(p);
			const auto left = skip();
			for (auto i = 0; i != count; ++i) {
				const auto x = left + (i % columns) * cell;
				const auto y = (i / columns) * cellHeight + 4;
				const auto rect = QRect(x + (cell - size) / 2, y, size, size);
				p.drawImage(rect, state->images[i]);
				if (i == state->selected) {
					p.setBrush(Qt::NoBrush);
					p.setPen(QPen(st::windowActiveTextFg, st::lineWidth * 2));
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
					st::exdAppIconCaptionFont->elided(titles[i], cell - 4));
			}
		}, grid->lifetime());
		grid->setCursor(style::cur_pointer);
		grid->events() | rpl::filter([](not_null<QEvent*> e) {
			return e->type() == QEvent::MouseButtonRelease;
		}) | rpl::on_next([=](not_null<QEvent*> e) {
			const auto point = static_cast<QMouseEvent*>(e.get())->pos();
			const auto column = (point.x() - skip()) / cell;
			const auto row = point.y() / cellHeight;
			const auto index = row * columns + column;
			if (point.x() < skip()
				|| column >= columns
				|| index < 0
				|| index >= count) {
				return;
			}
			state->selected = index;
			grid->update();
		}, grid->lifetime());

		const auto square = box->addRow(
			object_ptr<Ui::Checkbox>(
				box,
				tr::lng_exd_app_icon_square(tr::now),
				currentSquare,
				st::defaultBoxCheckbox),
			st::exdAppIconGridPadding);
		square->checkedChanges() | rpl::on_next([=](bool checked) {
			state->square = checked;
			render();
			grid->update();
		}, square->lifetime());

		box->addButton(tr::lng_exd_app_icon_apply(), [=] {
			const auto index = state->selected;
			const auto changed = (index != current)
				|| (state->square != currentSquare);
			box->closeBox();
			if (!changed) {
				return;
			}
			Config().setString(u"app_icon"_q, variants[index].id);
			Config().setBool(u"app_icon_square"_q, state->square);
			Exd::AppIcon::Apply();
		});
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

void FillAppearancePage(SectionBuilder &builder) {
	const auto controller = builder.controller();
	if (!controller) {
		return;
	}

	AddCardSection(builder, tr::lng_molten_design_section(), [&] {
		const auto presetLabel = rpl::single(
			Exd::Md3::UiStylePresetName(
				Exd::Md3::CurrentUiStylePreset(),
				IsRuLocale())
		) | rpl::then(Config().changes(
		) | rpl::filter([](const QString &key) {
			return key == u"ui_style_preset"_q;
		}) | rpl::map([] {
			return Exd::Md3::UiStylePresetName(
				Exd::Md3::CurrentUiStylePreset(),
				IsRuLocale());
		}));
		builder.addButton({
			.id = u"exd/molten_ui_preset"_q,
			.title = tr::lng_molten_ui_preset(),
			.icon = M3Icon(&st::menuIconPalette, kM3Orange),
			.label = std::move(presetLabel),
			.onClick = [=] { Exd::Md3::ShowUiStylePresetBox(controller); },
			.keywords = { u"preset"_q, u"style"_q, u"md3"_q, u"glass"_q },
		});
		AddReactiveToggle(
			builder,
			u"exd/molten_monet_dynamic"_q,
			u"md3_monet_dynamic"_q,
			tr::lng_exd_monet_dynamic(),
			M3Icon(&st::exdIconAppearance, kM3Purple),
			[](bool) { Exd::Md3::ReapplyMonetTheme(); },
			{ u"monet"_q, u"material you"_q, u"theme"_q, u"dynamic"_q });
		builder.addButton({
			.id = u"exd/molten_monet"_q,
			.title = tr::lng_molten_search_monet_palette(),
			.icon = M3Icon(&st::menuIconPalette, kM3RoyalBlue),
			.onClick = [=] { Exd::Md3::ShowMonetColorBox(controller); },
			.keywords = { u"monet"_q, u"palette"_q, u"accent"_q, u"amoled"_q },
		});
		RegisterAppearanceSearch(
			u"exd/glass_subpage"_q,
			u"Liquid Glass Effects"_q,
			u"\u042D\u0444\u0444\u0435\u043A\u0442\u044B Liquid Glass"_q,
			u"glass liquid blur opacity refraction tint surfaces bubbles"_q);
		builder.addSectionButton({
			.title = tr::lng_molten_liquid_glass(),
			.targetSection = ExdGlassId(),
			.icon = M3Icon(&st::menuIconCustomize, kM3Cyan),
		});
		builder.addButton({
			.id = u"exd/md3"_q,
			.title = tr::lng_exd_md3_title(),
			.icon = M3Icon(&st::menuIconSettings, kM3Purple),
			.onClick = [=] { Exd::Md3::ShowSettingsBox(controller); },
			.keywords = { u"material"_q, u"md3"_q, u"design"_q },
		});
		builder.addButton({
			.id = u"exd/md3_home"_q,
			.title = tr::lng_exd_md3_home(),
			.icon = M3Icon(&st::menuIconChatBubble, kM3SkyBlue),
			.onClick = [=] { Exd::Md3::ShowHomeSettingsBox(controller); },
			.keywords = { u"home"_q, u"screen"_q, u"clock"_q, u"welcome"_q },
		});
	});

	AddCardSection(
		builder,
		// TODO(settings-integrator): lng_molten_avatars_icons_section
		Localized(
			u"Avatars, Icons & Fonts"_q,
			u"\u0410\u0432\u0430\u0442\u0430\u0440\u044B, \u0438\u043A\u043E\u043D\u043A\u0438 \u0438 \u0448\u0440\u0438\u0444\u0442\u044B"_q),
		[&] {
			builder.addButton({
				.id = u"exd/app_icon"_q,
				.title = tr::lng_exd_app_icon(),
				.icon = M3Icon(&st::exdIconAppearance, kM3Purple),
				.onClick = [=] { ShowAppIconBoxImpl(controller); },
			});
			builder.addSectionButton({
				.title = tr::lng_molten_avatar_shapes(),
				.targetSection = ExdAvatarShapesId(),
				.icon = M3Icon(&st::menuIconProfile, kM3SkyBlue),
			});
			builder.addSectionButton({
				.title = tr::lng_molten_icon_packs(),
				.targetSection = ExdIconsId(),
				.icon = M3Icon(&st::exdIconAppearance, kM3Green),
				.keywords = { u"icons"_q, u"icon"_q, u"pack"_q, u"svg"_q },
			});
			builder.addButton({
				.id = u"exd/molten_custom_icon_packs"_q,
				.title = tr::lng_molten_custom_icon_packs(),
				.icon = M3Icon(&st::menuIconDownload, kM3Orange),
				.onClick = [=] { Exd::IconPacks::ShowIconPacksBox(controller); },
				.keywords = { u"svg"_q, u"icon"_q, u"packs"_q, u"custom"_q },
			});
			builder.addSectionButton({
				.title = tr::lng_molten_custom_font(),
				.targetSection = ExdFontsId(),
				.icon = M3Icon(&st::menuIconEdit, kM3Amber),
			});
		});

	AddCardSection(
		builder,
		Localized(
			u"Switches & Sliders"_q,
			u"\u0422\u0443\u043C\u0431\u043B\u0435\u0440\u044B \u0438 \u0441\u043B\u0430\u0439\u0434\u0435\u0440\u044B"_q),
		[&] {
			AddLiveControlsPreview(builder);
			AddAppearanceToggle(
				builder,
				u"md3_switches"_q,
				true,
				u"Material 3 Switches"_q,
				u"\u0422\u0443\u043C\u0431\u043B\u0435\u0440\u044B Material 3"_q,
				st::menuIconSelect,
				kM3RoyalBlue,
				u"md3 switch toggle material"_q);
			AddAppearanceChoice(
				builder,
				u"md3_switch_style"_q,
				0,
				u"Switch Style"_q,
				u"\u0421\u0442\u0438\u043B\u044C \u0442\u0443\u043C\u0431\u043B\u0435\u0440\u043E\u0432"_q,
				{
					{ u"MD3 Expressive"_q, u"MD3 Expressive"_q },
					{ u"Telegram Classic"_q, u"\u041A\u043B\u0430\u0441\u0441\u0438\u0447\u0435\u0441\u043A\u0438\u0439 Telegram"_q },
					{ u"iOS"_q, u"iOS"_q },
				},
				st::menuIconCustomize,
				kM3Purple,
				u"switch style md3 ios telegram classic toggle"_q);
			AddAppearanceChoice(
				builder,
				u"md3_switch_size"_q,
				1,
				u"Switch Size"_q,
				u"\u0420\u0430\u0437\u043C\u0435\u0440 \u0442\u0443\u043C\u0431\u043B\u0435\u0440\u043E\u0432"_q,
				{
					{ u"Compact"_q, u"\u041A\u043E\u043C\u043F\u0430\u043A\u0442\u043D\u044B\u0439"_q },
					{ u"Default"_q, u"\u041E\u0431\u044B\u0447\u043D\u044B\u0439"_q },
					{ u"Large"_q, u"\u041A\u0440\u0443\u043F\u043D\u044B\u0439"_q },
				},
				st::menuIconReorder,
				kM3SkyBlue,
				u"switch size compact default large toggle"_q);
			AddAppearanceToggle(
				builder,
				u"md3_switches_muted"_q,
				false,
				u"Muted Switch Colors"_q,
				u"\u041F\u0440\u0438\u0433\u043B\u0443\u0448\u0451\u043D\u043D\u044B\u0435 \u0446\u0432\u0435\u0442\u0430 \u0442\u0443\u043C\u0431\u043B\u0435\u0440\u043E\u0432"_q,
				st::menuIconPalette,
				kM3Slate,
				u"switch muted tonal subtle colors"_q);
			AddAppearanceToggle(
				builder,
				u"md3_sliders"_q,
				true,
				u"Material 3 Sliders"_q,
				u"\u0421\u043B\u0430\u0439\u0434\u0435\u0440\u044B Material 3"_q,
				st::menuIconCustomize,
				kM3Cyan,
				u"slider md3 seekbar expressive"_q);
			AddAppearanceSlider(
				builder,
				u"md3_slider_thickness"_q,
				14,
				6,
				20,
				2,
				u"Slider Thickness"_q,
				u"\u0422\u043E\u043B\u0449\u0438\u043D\u0430 \u0441\u043B\u0430\u0439\u0434\u0435\u0440\u043E\u0432"_q,
				u"slider thickness height size md3"_q,
				[](int v) { return QString::number(v) + u" px"_q; });
			AddAppearanceChoice(
				builder,
				u"divider_style"_q,
				0,
				u"Divider Style"_q,
				u"\u0421\u0442\u0438\u043B\u044C \u0440\u0430\u0437\u0434\u0435\u043B\u0438\u0442\u0435\u043B\u0435\u0439"_q,
				{
					{ u"Segments / Default"_q, u"\u0421\u0435\u0433\u043C\u0435\u043D\u0442\u044B / \u043F\u043E \u0443\u043C\u043E\u043B\u0447\u0430\u043D\u0438\u044E"_q },
					{ u"Hidden"_q, u"\u0421\u043A\u0440\u044B\u0442\u044C"_q },
					{ u"Thin Line"_q, u"\u0422\u043E\u043D\u043A\u0430\u044F \u043B\u0438\u043D\u0438\u044F"_q },
				},
				st::menuIconReorder,
				kM3Amber,
				u"divider line segments hidden style"_q);
			AddAppearanceSlider(
				builder,
				u"md3_section_radius"_q,
				24,
				0,
				28,
				2,
				u"Section Card Radius"_q,
				u"\u0420\u0430\u0434\u0438\u0443\u0441 \u043A\u0430\u0440\u0442\u043E\u0447\u0435\u043A \u0438 \u0441\u0435\u043A\u0446\u0438\u0439"_q,
				u"section card radius corners round"_q,
				[](int v) { return QString::number(v) + u" px"_q; });
		});

	AddCardSection(
		builder,
		// TODO(settings-integrator): lng_molten_controls_layout_section
		Localized(
			u"Controls & Layout"_q,
			u"\u042D\u043B\u0435\u043C\u0435\u043D\u0442\u044B \u0438 \u043C\u0430\u043A\u0435\u0442"_q),
		[&] {
			AddReactiveToggle(
				builder,
				u"exd/molten_m3_list_items"_q,
				u"m3_list_items"_q,
				tr::lng_molten_m3_list_items(),
				M3Icon(&st::menuIconSelect, kM3Crimson));
			AddToggle(
				builder,
				u"settings_wide"_q,
				tr::lng_exd_settings_layout(),
				{ u"wide"_q, u"layout"_q, u"preview"_q, u"settings"_q },
				tr::lng_exd_settings_intro_text(),
				true);
			AddToggle(
				builder,
				u"smooth_scroll"_q,
				tr::lng_exd_smooth_scroll(),
				{ u"scroll"_q, u"smooth"_q });
			auto corners = std::vector<int>();
			for (auto i = 0; i <= 28; ++i) {
				corners.push_back(i);
			}
			AddSlider(
				builder,
				u"avatar_corners"_q,
				tr::lng_exd_avatar_corners,
				std::move(corners),
				{ &tr::lng_exd_corners_square, &tr::lng_exd_corners_circle },
				[](int value) { return QString::number(value); });
			AddPreview(
				builder,
				u"avatar_corners"_q,
				st::exdPreviewAvatarHeight,
				PaintAvatarPreview);
			AddToggle(
				builder,
				u"single_corner_radius"_q,
				tr::lng_exd_single_corner());
			auto radii = std::vector<int>();
			for (auto i = 0; i <= Ui::kExdBubbleRadiusDefault; ++i) {
				radii.push_back(i);
			}
			AddSlider(
				builder,
				u"bubble_radius"_q,
				tr::lng_exd_bubble_radius,
				std::move(radii),
				{ &tr::lng_exd_corners_square, &tr::lng_exd_bubble_rounded },
				[](int value) { return QString::number(value); });
			AddPreview(
				builder,
				u"bubble_radius"_q,
				st::exdPreviewBubblesHeight,
				PaintBubbleRadiusPreview);
		},
		tr::lng_exd_single_corner_about());

	AddCardSection(
		builder,
		Localized(
			u"Winter & Snow"_q,
			u"\u0417\u0438\u043C\u0430 \u0438 \u0441\u043D\u0435\u0433"_q),
		[&] {
			AddAppearanceChoice(
				builder,
				u"winter_mode"_q,
				0,
				u"Winter Mode"_q,
				u"\u0417\u0438\u043C\u043D\u0438\u0439 \u0440\u0435\u0436\u0438\u043C"_q,
				{
					{ u"Auto"_q, u"\u0410\u0432\u0442\u043E"_q },
					{ u"Always"_q, u"\u0412\u0441\u0435\u0433\u0434\u0430"_q },
					{ u"Off"_q, u"\u0412\u044B\u043A\u043B\u044E\u0447\u0435\u043D\u043E"_q },
				},
				st::menuIconCustomize,
				kM3SkyBlue,
				u"winter snow season mode auto always off"_q);
			AddAppearanceToggle(
				builder,
				u"winter_snow"_q,
				true,
				u"Snow Overlay"_q,
				u"\u0421\u043D\u0435\u0433 \u043D\u0430 \u044D\u043A\u0440\u0430\u043D\u0435"_q,
				st::menuIconShowAll,
				kM3Cyan,
				u"winter snow overlay flakes"_q);
			AddAppearanceToggle(
				builder,
				u"winter_hat"_q,
				true,
				u"Logo Hat"_q,
				u"\u0428\u0430\u043F\u043A\u0430 \u043D\u0430 \u043B\u043E\u0433\u043E\u0442\u0438\u043F\u0435"_q,
				st::menuIconProfile,
				kM3Coral,
				u"winter hat logo decoration"_q);
			AddAppearanceChoice(
				builder,
				u"winter_density"_q,
				1,
				u"Snow Density"_q,
				u"\u041F\u043B\u043E\u0442\u043D\u043E\u0441\u0442\u044C \u0441\u043D\u0435\u0433\u0430"_q,
				{
					{ u"Light"_q, u"\u041B\u0451\u0433\u043A\u0430\u044F"_q },
					{ u"Medium"_q, u"\u0421\u0440\u0435\u0434\u043D\u044F\u044F"_q },
					{ u"Heavy"_q, u"\u0421\u0438\u043B\u044C\u043D\u0430\u044F"_q },
				},
				st::menuIconReorder,
				kM3Slate,
				u"winter snow density amount"_q);
		});

	AddCardSection(builder, tr::lng_exd_folders(), [&] {
		builder.addSectionButton({
			.title = tr::lng_molten_chip_folders(),
			.targetSection = ExdChipFoldersId(),
			.icon = M3Icon(&st::menuIconTagFilter, kM3Cyan),
		});
		builder.addSectionButton({
			.title = tr::lng_exd_nav_title(),
			.targetSection = ExdNavigationId(),
			.icon = M3Icon(&st::menuIconReorder, kM3Cyan),
		});
		builder.addSectionButton({
			.title = tr::lng_molten_fab(),
			.targetSection = ExdFabId(),
			.icon = M3Icon(&st::menuIconEdit, kM3Coral),
		});
		AddChoice(
			builder,
			u"folder_title_style"_q,
			tr::lng_exd_folder_title,
			{
				&tr::lng_exd_folder_title_both,
				&tr::lng_exd_folder_title_text,
				&tr::lng_exd_folder_title_icons,
			});
		AddLivePreview(
			builder,
			[] { return st::exdPreviewAvatarHeight; },
			PaintFolderTabsPreview,
			{ u"folder_title_style"_q });
		AddChoice(
			builder,
			u"folder_counter"_q,
			tr::lng_exd_folder_counter,
			{
				&tr::lng_exd_counter_all,
				&tr::lng_exd_counter_unmuted,
			});
		AddChoice(
			builder,
			u"startup_folder"_q,
			tr::lng_molten_startup_folder,
			{
				&tr::lng_molten_startup_folder_default,
				&tr::lng_molten_startup_folder_first,
				&tr::lng_molten_startup_folder_last,
			});
	});

	AddCardSection(builder, tr::lng_exd_chat_list(), [&] {
		builder.addSectionButton({
			.title = tr::lng_molten_pillstack_setup(),
			.targetSection = ExdPillStackId(),
			.icon = M3Icon(&st::menuIconReorder, kM3Amber),
		});
		builder.addSectionButton({
			.title = tr::lng_molten_hide_elements(),
			.targetSection = ExdHideElementsId(),
			.icon = M3Icon(&st::menuIconStealth, kM3Slate),
		});
		AddToggle(builder, u"sender_mini_avatars"_q, tr::lng_exd_mini_avatars());
	}, tr::lng_exd_chat_list_about());

	AddCardSection(builder, tr::lng_exd_appearance(), [&] {
		RegisterAppearanceSearch(
			u"exd/md3_media_carousel"_q,
			u"MD3 Media Carousel"_q,
			u"MD3 \u043A\u0430\u0440\u0443\u0441\u0435\u043B\u044C \u043C\u0435\u0434\u0438\u0430"_q,
			u"media carousel album md3 photos videos"_q);
		AddReactiveToggle(
			builder,
			u"exd/md3_media_carousel"_q,
			u"md3_media_carousel"_q,
			tr::lng_molten_media_carousel(),
			M3Icon(&st::menuIconPhoto, kM3Orange),
			[](bool) { Exd::Md3::RepaintAll(); },
			{ u"carousel"_q, u"media"_q, u"album"_q, u"md3"_q });
		AddAppearanceChoice(
			builder,
			u"carousel_scroll_mode"_q,
			0,
			u"Carousel Scroll Mode"_q,
			u"\u0420\u0435\u0436\u0438\u043C \u043F\u0440\u043E\u043A\u0440\u0443\u0442\u043A\u0438 \u043A\u0430\u0440\u0443\u0441\u0435\u043B\u0438"_q,
			{
				{ u"Wheel"_q, u"\u041A\u043E\u043B\u0451\u0441\u0438\u043A\u043E"_q },
				{ u"Hover"_q, u"\u041F\u043E \u043A\u0443\u0440\u0441\u043E\u0440\u0443"_q },
			},
			st::menuIconReorder,
			kM3Cyan,
			u"carousel scroll mode wheel hover cursor album"_q,
			BoolValueOrDefault(u"md3_media_carousel"_q, true));
		builder.addSectionButton({
			.title = tr::lng_molten_player_settings(),
			.targetSection = ExdPlayerId(),
			.icon = M3Icon(&st::menuIconSoundOn, kM3Green),
		});
		builder.addSectionButton({
			.title = tr::lng_molten_qr_custom(),
			.targetSection = ExdQrId(),
			.icon = M3Icon(&st::menuIconPhoto, kM3RoyalBlue),
		});
		AddToggle(builder, u"system_emoji"_q, tr::lng_exd_system_emoji());
		AddToggle(builder, u"custom_chat_themes"_q, tr::lng_exd_custom_themes());
		AddToggle(
			builder,
			u"exd_profile_music_card"_q,
			tr::lng_exd_profile_music_card(),
			{ u"music"_q, u"profile"_q, u"player"_q });
	}, tr::lng_exd_custom_themes_about());
}

} // namespace Settings::ExdUi
