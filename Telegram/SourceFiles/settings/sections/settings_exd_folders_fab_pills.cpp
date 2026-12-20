/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "settings/sections/settings_exd_common.h"

#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "exd/molten_fab.h"
#include "exd/molten_pillstack.h"
#include "lang/lang_keys.h"
#include "settings/settings_builder.h"
#include "settings/settings_common.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/effects/animations.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/style/style_core.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/color_editor.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <QtCore/QDateTime>
#include <QtCore/QPointF>
#include <QtCore/QRectF>
#include <QtGui/QColor>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>

#include <algorithm>
#include <cmath>
#include <vector>

namespace Settings::ExdUi {
namespace {

[[nodiscard]] int ReadIntOr(const QString &key, int fallback) {
	const auto val = Config().valueOf(key);
	if (val.isUndefined() || val.isNull()) {
		return fallback;
	}
	return val.toInt(fallback);
}

[[nodiscard]] bool ReadBoolOr(const QString &key, bool fallback) {
	const auto val = Config().valueOf(key);
	if (val.isUndefined() || val.isNull()) {
		return fallback;
	}
	return val.toBool(fallback);
}

[[nodiscard]] QString ReadStringOr(const QString &key, const QString &fallback = QString()) {
	const auto val = Config().valueOf(key);
	if (val.isUndefined() || val.isNull() || !val.isString()) {
		return fallback;
	}
	return val.toString(fallback);
}

[[nodiscard]] QColor ParseHexOr(const QString &raw, const QColor &fallback = QColor()) {
	const auto trimmed = raw.trimmed();
	if (trimmed.isEmpty()) {
		return fallback;
	}
	const QColor c(trimmed.startsWith(QLatin1Char('#'))
		? trimmed
		: (QStringLiteral("#") + trimmed));
	return c.isValid() ? c : fallback;
}

[[nodiscard]] QString FormatHex(const QColor &c) {
	if (!c.isValid()) {
		return QString();
	}
	return c.name(QColor::HexRgb).toUpper();
}

void RegisterItem(
		Type sectionId,
		const QString &controlId,
		const QString &enTitle,
		const QString &ruTitle,
		const QString &keywords,
		const QString &enSub = QString(),
		const QString &ruSub = QString()) {
	RegisterSearchEntry({
		.title = LocalizedNow(enTitle, ruTitle),
		.subtitle = enSub.isEmpty() ? QString() : LocalizedNow(enSub, ruSub),
		.keywords = keywords,
		.sectionId = sectionId,
		.controlId = controlId,
	});
}

void AddInlineBoolToggle(
		Builder::SectionBuilder &builder,
		Type sectionId,
		const QString &key,
		const QString &enTitle,
		const QString &ruTitle,
		bool defaultValue,
		const QString &keywords = QString(),
		const style::icon *icon = nullptr,
		std::optional<M3Pair> m3Colors = std::nullopt,
		Fn<void(bool)> onChanged = nullptr) {
	const auto id = QStringLiteral("exd/") + key;
	RegisterItem(sectionId, id, enTitle, ruTitle, keywords);
	const auto descriptor = (icon && m3Colors)
		? M3Icon(icon, *m3Colors)
		: IconDescriptor{ icon };
	if (const auto btn = builder.addButton({
		.id = id,
		.title = Localized(enTitle, ruTitle),
		.icon = descriptor,
		.toggled = rpl::single(ReadBoolOr(key, defaultValue)),
		.keywords = keywords.split(QLatin1Char(' '), Qt::SkipEmptyParts),
	})) {
		btn->toggledChanges() | rpl::on_next([=](bool value) {
			Config().setBool(key, value);
			if (onChanged) {
				onChanged(value);
			}
			Exd::Md3::RepaintAll();
		}, btn->lifetime());
	}
}

void AddInlineChoiceRow(
		Builder::SectionBuilder &builder,
		Type sectionId,
		const QString &key,
		const QString &enTitle,
		const QString &ruTitle,
		std::vector<QString> enOptions,
		std::vector<QString> ruOptions,
		int defaultValue,
		const QString &keywords = QString(),
		const style::icon *icon = nullptr,
		std::optional<M3Pair> m3Colors = std::nullopt) {
	const auto id = QStringLiteral("exd/") + key;
	RegisterItem(sectionId, id, enTitle, ruTitle, keywords);
	const auto count = int(std::min(enOptions.size(), ruOptions.size()));
	const auto optionLabel = [=](int v) -> QString {
		if (count <= 0) {
			return QString();
		}
		const auto idx = std::clamp(v, 0, count - 1);
		return LocalizedNow(enOptions[idx], ruOptions[idx]);
	};
	const auto descriptor = (icon && m3Colors)
		? M3Icon(icon, *m3Colors)
		: IconDescriptor{ icon };
	const auto controller = builder.controller();
	builder.addButton({
		.id = id,
		.title = Localized(enTitle, ruTitle),
		.icon = descriptor,
		.label = rpl::single(optionLabel(ReadIntOr(key, defaultValue)))
			| rpl::then(Config().intChanges(key) | rpl::map(optionLabel)),
		.onClick = [=] {
			if (!controller || count <= 0) {
				return;
			}
			std::vector<QString> localized;
			localized.reserve(count);
			for (int i = 0; i < count; ++i) {
				localized.push_back(optionLabel(i));
			}
			const auto current = std::clamp(ReadIntOr(key, defaultValue), 0, count - 1);
			controller->show(Box([=](not_null<Ui::GenericBox*> box) {
				Ui::SingleChoiceBox(box, {
					.title = Localized(enTitle, ruTitle),
					.options = localized,
					.initialSelection = current,
					.callback = [=](int index) {
						Config().setInt(key, index);
						Exd::Md3::RepaintAll();
					},
				});
			}));
		},
		.keywords = keywords.split(QLatin1Char(' '), Qt::SkipEmptyParts),
	});
}

void AddInlineIntSlider(
		Builder::SectionBuilder &builder,
		Type sectionId,
		const QString &key,
		const QString &enTitle,
		const QString &ruTitle,
		std::vector<int> values,
		int defaultValue,
		Fn<QString(int)> formatValue,
		const QString &keywords = QString(),
		Fn<void(int)> onChanged = nullptr) {
	if (values.size() < 2) {
		return;
	}
	const auto id = QStringLiteral("exd/") + key;
	RegisterItem(sectionId, id, enTitle, ruTitle, keywords);
	builder.add([=](const Builder::WidgetContext &ctx) {
		auto wrap = object_ptr<Ui::VerticalLayout>(ctx.container);
		const auto raw = wrap.data();
		const auto titleLbl = raw->add(
			object_ptr<Ui::FlatLabel>(
				raw,
				Localized(enTitle, ruTitle),
				st::defaultFlatLabel),
			style::margins(style::ConvertScale(16), style::ConvertScale(8), style::ConvertScale(16), 0));
		titleLbl->setAttribute(Qt::WA_TransparentForMouseEvents);

		const auto sampleWidth = std::max(
			st::settingsScaleLabel.style.font->width(formatValue(values.front())),
			st::settingsScaleLabel.style.font->width(formatValue(values.back())));
		auto sliderWithLabel = Settings::MakeSliderWithLabel(
			raw,
			st::settingsScale,
			st::settingsScaleLabel,
			st::normalFont->spacew * 2,
			std::max(sampleWidth, style::ConvertScale(48)),
			true);
		raw->add(
			std::move(sliderWithLabel.widget),
			style::margins(style::ConvertScale(16), style::ConvertScale(2), style::ConvertScale(16), style::ConvertScale(8)));

		const auto slider = sliderWithLabel.slider;
		const auto valLbl = sliderWithLabel.label;
		slider->setMaterialStyle(Exd::Md3::Sliders());

		const auto curVal = ReadIntOr(key, defaultValue);
		valLbl->setText(formatValue(curVal));

		const auto apply = [=](int val) {
			valLbl->setText(formatValue(val));
			if (ReadIntOr(key, defaultValue) != val) {
				Config().setInt(key, val);
				if (onChanged) {
					onChanged(val);
				}
				Exd::Md3::RepaintAll();
			}
		};
		slider->setPseudoDiscrete(
			int(values.size()),
			[values](int idx) {
				return values[std::clamp(idx, 0, int(values.size()) - 1)];
			},
			curVal,
			apply,
			apply);

		return Builder::SectionBuilder::WidgetToAdd{
			.widget = std::move(wrap),
		};
	});
}

void ShowHexColorPickerBox(
		not_null<Window::SessionController*> controller,
		const QString &key,
		rpl::producer<QString> title,
		const QColor &fallbackColor) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setWidth(std::max(st::boxWidth, style::ConvertScale(360)));
		box->setTitle(title);
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto initial = ParseHexOr(ReadStringOr(key), fallbackColor);
		const auto editor = box->addRow(
			object_ptr<ColorEditor>(
				box,
				ColorEditor::Mode::RGBA,
				initial.isValid() ? initial : QColor(0x4F, 0x85, 0xF6)),
			st::boxRowPadding);
		editor->showColor(initial.isValid() ? initial : QColor(0x4F, 0x85, 0xF6));

		const auto save = [=] {
			Config().setString(key, FormatHex(editor->color()));
			Exd::Md3::RepaintAll();
			box->closeBox();
		};
		editor->submitRequests() | rpl::on_next(save, editor->lifetime());

		box->addLeftButton(
			Localized(QStringLiteral("Reset"), QStringLiteral("\u0421\u0431\u0440\u043E\u0441\u0438\u0442\u044C")),
			[=] {
				Config().setString(key, QString());
				Exd::Md3::RepaintAll();
				box->closeBox();
			});
		box->addButton(tr::lng_settings_save(), save);
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

void AddInlineColorRow(
		Builder::SectionBuilder &builder,
		Type sectionId,
		const QString &key,
		const QString &enTitle,
		const QString &ruTitle,
		const QColor &fallbackColor,
		const QString &keywords = QString()) {
	const auto id = QStringLiteral("exd/") + key;
	RegisterItem(sectionId, id, enTitle, ruTitle, keywords);
	const auto controller = builder.controller();
	const auto labelText = [](const QString &raw) {
		const auto trimmed = raw.trimmed();
		return trimmed.isEmpty()
			? LocalizedNow(QStringLiteral("Theme default"), QStringLiteral("\u041F\u043E \u0442\u0435\u043C\u0435"))
			: trimmed.toUpper();
	};
	const auto btn = builder.addButton({
		.id = id,
		.title = Localized(enTitle, ruTitle),
		.label = rpl::single(labelText(ReadStringOr(key)))
			| rpl::then(Config().stringChanges(key) | rpl::map(labelText)),
		.onClick = [=] {
			if (controller) {
				ShowHexColorPickerBox(
					controller,
					key,
					Localized(enTitle, ruTitle),
					fallbackColor);
			}
		},
		.keywords = keywords.split(QLatin1Char(' '), Qt::SkipEmptyParts),
	});
	if (btn) {
		// Color swatch indicator on trailing edge
		const auto swatchSize = style::ConvertScale(18);
		const auto swatch = Ui::CreateChild<Ui::RpWidget>(btn);
		swatch->resize(swatchSize, swatchSize);
		swatch->setAttribute(Qt::WA_TransparentForMouseEvents);
		btn->sizeValue() | rpl::on_next([=](QSize sz) {
			swatch->moveToRight(
				style::ConvertScale(12),
				(sz.height() - swatchSize) / 2);
		}, swatch->lifetime());
		swatch->paintRequest() | rpl::on_next([=] {
			auto p = QPainter(swatch);
			PainterHighQualityEnabler hq(p);
			const auto custom = ParseHexOr(ReadStringOr(key));
			const auto fill = custom.isValid() ? custom : fallbackColor;
			const auto r = QRectF(swatch->rect()).adjusted(1.0, 1.0, -1.0, -1.0);
			const auto tokens = SafeM3Surface();
			p.setPen(QPen(tokens.outlineVariant, style::ConvertScaleExact(1.0)));
			p.setBrush(fill);
			p.drawEllipse(r);
		}, swatch->lifetime());
		Config().stringChanges(key) | rpl::on_next([=] {
			swatch->update();
		}, swatch->lifetime());
	}
}

[[nodiscard]] std::vector<int> MakeStepValues(int minVal, int maxVal, int step) {
	std::vector<int> out;
	for (int v = minVal; v <= maxVal; v += step) {
		out.push_back(v);
	}
	if (out.empty() || out.back() != maxVal) {
		out.push_back(maxVal);
	}
	return out;
}

[[nodiscard]] QString FormatPx(int v) {
	return QString::number(v) + QStringLiteral(" px");
}

[[nodiscard]] QString FormatPercent(int v) {
	return QString::number(v) + QStringLiteral("%");
}

[[nodiscard]] QString FormatMinutes(int v) {
	return LocalizedNow(
		QString::number(v) + QStringLiteral(" min"),
		QString::number(v) + QStringLiteral(" \u043C\u0438\u043D"));
}

// ---------------------------------------------------------------------------
// Chip Folders Live Preview Painter
// ---------------------------------------------------------------------------

void PaintChipFoldersPreview(QPainter &p, QRect frame) {
	const auto tokens = SafeM3Surface();
	const auto bgRect = QRectF(frame);
	Exd::Md3::PaintSquircle(p, bgRect, tokens.surfaceContainer, double(style::ConvertScale(std::clamp(Exd::Int(u"md3_section_radius"_q), 0, 28))), 0.65);

	const auto enabled = ReadBoolOr(QStringLiteral("chip_folders_enabled"), true);
	const auto chipStyle = ReadIntOr(QStringLiteral("chip_folders_style"), 0);
	const auto shapePreset = ReadIntOr(QStringLiteral("chip_folders_shape"), 0);
	const auto baseRadius = std::clamp(ReadIntOr(QStringLiteral("chip_folders_radius"), 14), 0, 24);
	const auto useMd3 = ReadBoolOr(QStringLiteral("chip_folders_md3_colors"), true);
	const auto hideCounter = ReadBoolOr(QStringLiteral("chip_folders_hide_counter"), false);
	const auto scrollDivider = ReadBoolOr(QStringLiteral("chip_folders_scroll_divider"), false);
	const auto sizePreset = ReadIntOr(QStringLiteral("chip_folders_size"), 1);
	const auto spacingPreset = ReadIntOr(QStringLiteral("chip_folders_spacing"), 1);

	const auto rawHeight = (sizePreset == 0)
		? 30
		: (sizePreset == 2)
		? 42
		: (sizePreset == 3)
		? std::clamp(ReadIntOr(QStringLiteral("chip_folders_custom_height"), 38), 30, 52)
		: 36;
	const auto chipH = float64(style::ConvertScale(rawHeight));
	const auto rawGap = (spacingPreset == 0)
		? 4
		: (spacingPreset == 2)
		? 12
		: (spacingPreset == 3)
		? std::clamp(ReadIntOr(QStringLiteral("chip_folders_custom_spacing"), 8), 0, 24)
		: 8;
	const auto gap = float64(style::ConvertScale(rawGap));
	const auto padBottom = float64(style::ConvertScale(std::clamp(
		ReadIntOr(QStringLiteral("chip_folders_bar_bottom_padding"), 0), 0, 14)));

	const auto activeBgCustom = ParseHexOr(ReadStringOr(QStringLiteral("chip_folders_color_active")));
	const auto inactiveBgCustom = ParseHexOr(ReadStringOr(QStringLiteral("chip_folders_color_inactive")));
	const auto activeFgCustom = ParseHexOr(ReadStringOr(QStringLiteral("chip_folders_color_text_active")));
	const auto inactiveFgCustom = ParseHexOr(ReadStringOr(QStringLiteral("chip_folders_color_text_inactive")));

	const auto activeRadiusPx = [&] {
		switch (shapePreset) {
		case 0: return chipH * 0.5;
		case 1: return float64(style::ConvertScale(14));
		case 2: return float64(style::ConvertScale(10));
		case 3: return float64(style::ConvertScale(6));
		case 4: return float64(style::ConvertScale(baseRadius));
		case 5: return float64(style::ConvertScale(std::clamp(ReadIntOr(QStringLiteral("chip_folders_radius_active"), 18), 0, 24)));
		case 6: return float64(style::ConvertScale(std::clamp(ReadIntOr(QStringLiteral("chip_folders_radius_alt_active"), 16), 0, 24)));
		case 7:
		default: return float64(style::ConvertScale(std::clamp(ReadIntOr(QStringLiteral("chip_folders_radius_custom_active"), baseRadius), 0, 24)));
		}
	}();
	const auto inactiveRadiusPx = [&] {
		switch (shapePreset) {
		case 0: return chipH * 0.5;
		case 1: return float64(style::ConvertScale(12));
		case 2: return float64(style::ConvertScale(8));
		case 3: return float64(style::ConvertScale(5));
		case 5: return float64(style::ConvertScale(std::clamp(ReadIntOr(QStringLiteral("chip_folders_radius_outer"), 12), 0, 24)));
		case 6: return float64(style::ConvertScale(std::clamp(ReadIntOr(QStringLiteral("chip_folders_radius_alt_outer"), 10), 0, 24)));
		case 7: return float64(style::ConvertScale(std::clamp(ReadIntOr(QStringLiteral("chip_folders_radius_inactive"), 12), 0, 24)));
		case 4:
		default: return float64(style::ConvertScale(baseRadius));
		}
	}();

	const QStringList labels = {
		LocalizedNow(QStringLiteral("All"), QStringLiteral("\u0412\u0441\u0435")),
		LocalizedNow(QStringLiteral("Private"), QStringLiteral("\u041B\u0438\u0447\u043D\u044B\u0435")),
		LocalizedNow(QStringLiteral("Channels"), QStringLiteral("\u041A\u0430\u043D\u0430\u043B\u044B")),
		LocalizedNow(QStringLiteral("Bots"), QStringLiteral("\u0411\u043E\u0442\u044B")),
	};

	const auto padX = float64(style::ConvertScale(12));
	const auto y = (bgRect.height() - chipH - padBottom * 0.5) * 0.5;
	auto x = bgRect.left() + float64(style::ConvertScale(12));
	p.save();
	p.setClipRect(bgRect);
	for (int i = 0; i < labels.size(); ++i) {
		const auto active = (i == 0);
		auto text = labels[i];
		if (!hideCounter && i == 1) {
			text += QStringLiteral(" 3");
		}
		p.setFont(active ? st::semiboldFont : st::normalFont);
		const auto w = float64(p.fontMetrics().horizontalAdvance(text)) + padX * 2.0;
		const auto r = QRectF(x, bgRect.top() + y, w, chipH);
		const auto rad = std::min(active ? activeRadiusPx : inactiveRadiusPx, chipH * 0.5);

		if (enabled) {
			const auto fillActive = (!useMd3 && activeBgCustom.isValid())
				? activeBgCustom
				: (useMd3 ? tokens.primaryContainer : st::windowBgActive->c);
			const auto fillInactive = (!useMd3 && inactiveBgCustom.isValid())
				? inactiveBgCustom
				: tokens.surfaceContainerHigh;
			if (chipStyle == 2) {
				auto glass = Exd::Md3::CurrentLiquidGlassStyle();
				glass.enabled = true;
				glass.shadow = active ? 14 : 0;
				glass.opacity = active ? 48 : 22;
				Exd::Md3::PaintLiquidGlass(p, r, rad, glass);
			} else if (chipStyle == 1) {
				auto fill = active ? fillActive : QColor(0, 0, 0, 0);
				if (active && useMd3 == false && !activeBgCustom.isValid()) {
					fill.setAlpha(48);
				}
				p.setBrush(fill);
				p.setPen(QPen(active ? (useMd3 ? tokens.primary : st::windowBgActive->c) : tokens.outlineVariant,
					style::ConvertScaleExact(active ? 1.5 : 1.0)));
				p.drawRoundedRect(r, rad, rad);
			} else {
				auto fill = active ? fillActive : fillInactive;
				if (active && !useMd3 && !activeBgCustom.isValid()) {
					fill.setAlpha(60);
				}
				p.setPen(Qt::NoPen);
				p.setBrush(fill);
				p.drawRoundedRect(r, rad, rad);
			}
		} else if (active) {
			p.setPen(Qt::NoPen);
			p.setBrush(st::windowActiveTextFg->c);
			p.drawRoundedRect(
				QRectF(r.left() + padX * 0.5, r.bottom() - style::ConvertScale(3), r.width() - padX, style::ConvertScale(2.5)),
				1.25,
				1.25);
		}

		const auto textColor = active
			? ((!useMd3 && activeFgCustom.isValid())
				? activeFgCustom
				: (enabled && useMd3 ? tokens.onPrimaryContainer : st::windowActiveTextFg->c))
			: ((!useMd3 && inactiveFgCustom.isValid())
				? inactiveFgCustom
				: (enabled ? tokens.onSurface : st::windowFg->c));
		p.setPen(textColor);
		p.drawText(r, Qt::AlignCenter, text);
		x += w + gap;
	}
	if (scrollDivider) {
		auto divColor = tokens.outlineVariant;
		divColor.setAlphaF(0.6);
		p.setPen(Qt::NoPen);
		p.setBrush(divColor);
		p.drawRect(QRectF(bgRect.left(), bgRect.bottom() - style::ConvertScaleExact(1.0), bgRect.width(), style::ConvertScaleExact(1.0)));
	}
	p.restore();
}

// ---------------------------------------------------------------------------
// Interactive 60fps Hover+Click Morphing FAB Live Preview Widget
// ---------------------------------------------------------------------------

class FabLivePreviewWidget final : public Ui::RpWidget {
public:
	explicit FabLivePreviewWidget(QWidget *parent) : Ui::RpWidget(parent) {
		setMouseTracking(true);
		setCursor(style::cur_pointer);
		resize(width(), style::ConvertScale(148));
		_anim.init([=](crl::time now) { step(now); });

		Config().changes() | rpl::filter([](const QString &key) {
			return key.startsWith(QStringLiteral("fab_"))
				|| key.startsWith(QStringLiteral("sub_fab_"))
				|| key == QStringLiteral("md3")
				|| key == QStringLiteral("glass_enabled")
				|| key == QStringLiteral("glass_fab")
				|| key == QStringLiteral("md3_monet_palette")
				|| key == QStringLiteral("md3_monet_color")
				|| key == QStringLiteral("monet_true_amoled");
		}) | rpl::on_next([=](const QString &) {
			update();
		}, lifetime());
	}

	~FabLivePreviewWidget() override {
		_anim.stop();
	}

protected:
	void paintEvent(QPaintEvent *) override {
		auto p = QPainter(this);
		PainterHighQualityEnabler hq(p);
		const auto tokens = SafeM3Surface();
		const auto md3 = Exd::Md3::Enabled();
		const auto r = QRectF(rect()).adjusted(
			style::ConvertScale(12),
			style::ConvertScale(6),
			-style::ConvertScale(12),
			-style::ConvertScale(6));
		p.setPen(Qt::NoPen);
		Exd::Md3::PaintSquircle(
			p,
			r,
			md3 ? tokens.surfaceContainerLow : st::windowBgOver->c,
			double(style::ConvertScale(std::clamp(Exd::Int(u"md3_section_radius"_q), 0, 28))),
			0.65);

		// Subtle mock dialog rows
		auto lineColor = tokens.onSurface;
		lineColor.setAlphaF(0.08);
		p.setBrush(lineColor);
		for (int row = 0; row < 3; ++row) {
			const auto ry = r.top() + style::ConvertScale(18 + row * 32);
			p.drawEllipse(QRectF(r.left() + style::ConvertScale(18), ry, style::ConvertScale(22), style::ConvertScale(22)));
			p.drawRoundedRect(
				QRectF(r.left() + style::ConvertScale(48), ry + style::ConvertScale(5), style::ConvertScale(105 + (row % 2) * 44), style::ConvertScale(10)),
				5.0,
				5.0);
		}

		const auto enabled = Exd::Fab::Enabled();
		const auto baseSize = float64(Exd::Fab::ButtonPixelSize(Exd::Fab::CurrentSize()));
		const auto activeSize = float64(Exd::Fab::ActiveButtonPixelSize());
		const auto morphT = std::clamp(_morphCurrent, 0.0, 1.0);
		const auto btnSide = baseSize + (activeSize - baseSize) * morphT;

		const auto expanded = (_clickMode == 2) && Exd::Fab::SpeedDialEnabled();
		const auto extendLabel = (_hovered || _clickMode == 1) && !expanded && md3 && Exd::Fab::SpeedDialEnabled();
		const auto labelText = LocalizedNow(QStringLiteral("New"), QStringLiteral("\u041D\u043E\u0432\u043E\u0435"));
		const auto targetExpandW = extendLabel
			? (btnSide + st::semiboldFont->width(labelText) + style::ConvertScale(20))
			: btnSide;
		const auto drawW = btnSide + (targetExpandW - btnSide) * std::clamp(_expandCurrent, 0.0, 1.0);
		const auto expandFrac = (targetExpandW > btnSide + 1.0)
			? std::clamp((drawW - btnSide) / (targetExpandW - btnSide), 0.0, 1.0)
			: 0.0;

		const auto margin = style::ConvertScale(20);
		const auto alignLeft = (Exd::Fab::CurrentAlignment() == Exd::Fab::Alignment::Left);
		const auto bx = alignLeft ? (r.left() + margin) : (r.right() - margin - drawW);
		const auto by = r.bottom() - margin - btnSide;
		_fabRect = QRectF(bx, by, drawW, btnSide);

		// Sub-FAB preview when enabled
		if (ReadBoolOr(QStringLiteral("sub_fab_enabled"), false)) {
			const auto subSizeIdx = std::clamp(ReadIntOr(QStringLiteral("sub_fab_size"), 0), 0, 2);
			const auto subSide = float64(style::ConvertScale(subSizeIdx == 2 ? 48 : (subSizeIdx == 1 ? 40 : 34)));
			const auto subShapeId = std::clamp(ReadIntOr(QStringLiteral("sub_fab_shape"), 1), 0, Exd::Fab::ShapesCount() - 1);
			const auto sx = alignLeft
				? (r.left() + margin + (btnSide - subSide) * 0.5)
				: (r.right() - margin - btnSide + (btnSide - subSide) * 0.5);
			const auto sy = by - style::ConvertScale(10) - subSide;
			const QRectF subRect(sx, sy, subSide, subSide);
			p.save();
			if (!enabled) {
				p.setOpacity(0.32);
			}
			p.setPen(Qt::NoPen);
			p.setBrush(tokens.secondaryContainer);
			p.drawPath(Exd::Fab::BuildShapePathById(subRect, subShapeId));
			p.setPen(QPen(tokens.onSecondaryContainer, style::ConvertScaleExact(1.6), Qt::SolidLine, Qt::RoundCap));
			const auto c = subRect.center();
			const auto d = subSide * 0.16;
			p.drawLine(QPointF(c.x() - d, c.y()), QPointF(c.x() + d, c.y()));
			p.drawLine(QPointF(c.x(), c.y() - d), QPointF(c.x(), c.y() + d));
			p.restore();
		}

		p.save();
		if (!enabled) {
			p.setOpacity(0.32);
		}
		Exd::Fab::PaintFabPreviewButton(p, _fabRect, morphT, expandFrac, expanded, _pressed);
		p.restore();

		const auto hint = expanded
			? LocalizedNow(QStringLiteral("Expanded state (click to reset)"), QStringLiteral("\u0420\u0430\u0441\u043A\u0440\u044B\u0442\u043E (\u043D\u0430\u0436\u043C\u0438\u0442\u0435 \u0434\u043B\u044F \u0441\u0431\u0440\u043E\u0441\u0430)"))
			: (_hovered || _clickMode == 1)
			? LocalizedNow(QStringLiteral("Hover shape morph active"), QStringLiteral("\u041C\u043E\u0440\u0444 \u0444\u043E\u0440\u043C\u044B \u043F\u0440\u0438 \u043D\u0430\u0432\u0435\u0434\u0435\u043D\u0438\u0438"))
			: LocalizedNow(QStringLiteral("Hover to morph shape, click to cycle"), QStringLiteral("\u041D\u0430\u0432\u0435\u0434\u0438\u0442\u0435 \u0434\u043B\u044F \u043C\u043E\u0440\u0444\u0430, \u043D\u0430\u0436\u043C\u0438\u0442\u0435 \u0434\u043B\u044F \u0441\u043C\u0435\u043D\u044B"));
		p.setPen(tokens.onSurfaceVariant);
		p.setFont(st::normalFont);
		p.drawText(
			QRectF(r.left() + style::ConvertScale(18), r.bottom() - style::ConvertScale(26), r.width() - style::ConvertScale(36), style::ConvertScale(18)),
			alignLeft ? (Qt::AlignRight | Qt::AlignVCenter) : (Qt::AlignLeft | Qt::AlignVCenter),
			hint);
	}

	void mouseMoveEvent(QMouseEvent *e) override {
		const auto over = _fabRect.contains(QPointF(e->pos())) || rect().contains(e->pos());
		if (over != _hovered) {
			_hovered = over;
			syncTargets();
		}
	}

	void leaveEventHook(QEvent *e) override {
		if (_hovered) {
			_hovered = false;
			syncTargets();
		}
		Ui::RpWidget::leaveEventHook(e);
	}

	void mousePressEvent(QMouseEvent *e) override {
		if (e->button() == Qt::LeftButton) {
			_pressed = true;
			update();
		}
	}

	void mouseReleaseEvent(QMouseEvent *e) override {
		if (e->button() == Qt::LeftButton) {
			_pressed = false;
			_clickMode = (_clickMode + 1) % 3;
			syncTargets();
			update();
		}
	}

private:
	void syncTargets() {
		const auto expanded = (_clickMode == 2) && Exd::Fab::SpeedDialEnabled();
		const auto active = expanded || _hovered || (_clickMode == 1);
		_morphTarget = active ? 1.0 : 0.0;
		_expandTarget = ((_hovered || _clickMode == 1) && !expanded) ? 1.0 : 0.0;
		if (!_anim.animating()) {
			_lastTick = crl::now();
			_anim.start();
		}
	}

	void step(crl::time now) {
		const auto rawDt = (_lastTick > 0) ? double(now - _lastTick) / 1000.0 : (1.0 / 60.0);
		_lastTick = now;
		const auto dt = std::clamp(rawDt, 0.001, 0.032);
		const auto speedScale = double(Exd::Fab::CurrentAnimSpeedPercent()) / 100.0;
		const auto animStyle = Exd::Fab::CurrentAnimStyle();
		const auto stiffness = ((animStyle == 2) ? 900.0 : (animStyle == 1 ? 450.0 : 620.0)) * speedScale * speedScale;
		const auto damping = ((animStyle == 2) ? 55.0 : (animStyle == 1 ? 42.0 : 33.0)) * speedScale;

		const int subSteps = std::max(1, int(std::ceil(dt / 0.008)));
		const auto h = dt / double(subSteps);
		for (int s = 0; s < subSteps; ++s) {
			_morphVel += (-stiffness * (_morphCurrent - _morphTarget) - damping * _morphVel) * h;
			_morphCurrent += _morphVel * h;
			_expandVel += (-stiffness * (_expandCurrent - _expandTarget) - damping * _expandVel) * h;
			_expandCurrent += _expandVel * h;
		}
		_morphCurrent = std::clamp(_morphCurrent, -0.05, 1.08);
		_expandCurrent = std::clamp(_expandCurrent, 0.0, 1.05);

		const auto morphDone = (std::abs(_morphCurrent - _morphTarget) < 0.002) && (std::abs(_morphVel) < 0.015);
		const auto expandDone = (std::abs(_expandCurrent - _expandTarget) < 0.002) && (std::abs(_expandVel) < 0.015);
		if (morphDone) {
			_morphCurrent = _morphTarget;
			_morphVel = 0.0;
		}
		if (expandDone) {
			_expandCurrent = _expandTarget;
			_expandVel = 0.0;
		}
		update();
		if (morphDone && expandDone) {
			_anim.stop();
		}
	}

	QRectF _fabRect;
	bool _hovered = false;
	bool _pressed = false;
	int _clickMode = 0;
	float64 _morphCurrent = 0.0;
	float64 _morphVel = 0.0;
	float64 _morphTarget = 0.0;
	float64 _expandCurrent = 0.0;
	float64 _expandVel = 0.0;
	float64 _expandTarget = 0.0;
	crl::time _lastTick = 0;
	Ui::Animations::Basic _anim;
};

// ---------------------------------------------------------------------------
// Weather Live Preview Card Painter
// ---------------------------------------------------------------------------

void PaintWeatherPreview(QPainter &p, QRect frame) {
	const auto tokens = SafeM3Surface();
	const auto r = QRectF(frame);
	Exd::Md3::PaintSquircle(p, r, tokens.surfaceContainerLow, double(style::ConvertScale(std::clamp(Exd::Int(u"md3_section_radius"_q), 0, 28))), 0.65);

	const auto isRu = IsRuLocale();
	const auto city = Exd::PillStack::CurrentWeatherCity();
	const auto lat = Exd::PillStack::WeatherLat();
	const auto lon = Exd::PillStack::WeatherLon();
	const auto unit = Exd::PillStack::CurrentWeatherUnit();
	const auto isF = (unit == Exd::PillStack::WeatherUnit::Fahrenheit);
	const auto intervalMin = Exd::PillStack::WeatherRefreshMinutes();

	const auto badgeSide = float64(style::ConvertScale(54));
	const QRectF badgeRect(
		r.left() + style::ConvertScale(18),
		r.center().y() - badgeSide * 0.5,
		badgeSide,
		badgeSide);
	p.setPen(Qt::NoPen);
	p.setBrush(tokens.primaryContainer);
	p.drawRoundedRect(badgeRect, badgeSide * 0.34, badgeSide * 0.34);

	QString tempStr = QStringLiteral("--");
	if (Exd::PillStack::HasWeatherData()) {
		const auto rawC = Exd::PillStack::WeatherTemperatureCelsius();
		const auto shown = isF ? (rawC * 9.0 / 5.0 + 32.0) : rawC;
		const auto rounded = qRound(shown);
		tempStr = (rounded > 0 ? QStringLiteral("+") : QString())
			+ QString::number(rounded)
			+ (isF ? QStringLiteral("\u00B0F") : QStringLiteral("\u00B0C"));
	}
	p.setPen(Exd::Md3::EnsureWcagAaBody(tokens.onPrimaryContainer, tokens.primaryContainer));
	p.setFont(st::semiboldFont);
	p.drawText(badgeRect, Qt::AlignCenter, tempStr);

	const auto textLeft = badgeRect.right() + style::ConvertScale(16);
	const auto textW = std::max(1.0, r.right() - textLeft - style::ConvertScale(18));

	p.setPen(tokens.onSurface);
	p.setFont(st::semiboldFont);
	const auto headline = (city.isEmpty() ? LocalizedNow(QStringLiteral("Unknown"), QStringLiteral("\u041D\u0435\u0438\u0437\u0432\u0435\u0441\u0442\u043D\u043E")) : city)
		+ QStringLiteral("  |  ")
		+ Exd::PillStack::WeatherConditionText(isRu);
	p.drawText(
		QRectF(textLeft, badgeRect.top() + style::ConvertScale(4), textW, style::ConvertScale(22)),
		Qt::AlignLeft | Qt::AlignVCenter,
		st::semiboldFont->elided(headline, int(textW)));

	p.setPen(tokens.onSurfaceVariant);
	p.setFont(st::normalFont);
	const auto meta = QStringLiteral("Coords: ") + lat + QStringLiteral(", ") + lon
		+ QStringLiteral("  |  ")
		+ FormatMinutes(intervalMin);
	p.drawText(
		QRectF(textLeft, badgeRect.top() + style::ConvertScale(28), textW, style::ConvertScale(20)),
		Qt::AlignLeft | Qt::AlignVCenter,
		st::normalFont->elided(meta, int(textW)));
}

// ---------------------------------------------------------------------------
// PillStack Live Preview Painter
// ---------------------------------------------------------------------------

void PaintPillStackPreview(QPainter &p, QRect frame) {
	const auto tokens = SafeM3Surface();
	const auto r = QRectF(frame);
	Exd::Md3::PaintSquircle(p, r, tokens.surfaceContainerLow, double(style::ConvertScale(std::clamp(Exd::Int(u"md3_section_radius"_q), 0, 28))), 0.65);

	std::vector<Exd::PillStack::PillInfo> previewPills;
	const auto addIf = [&](Exd::PillStack::PillType type, const QString &text, const QColor &accent) {
		if (Exd::PillStack::PillEnabled(type)) {
			previewPills.push_back({
				.type = type,
				.id = Exd::PillStack::PillIdForType(type),
				.text = text,
				.accentColor = accent,
				.active = true,
			});
		}
	};
	const auto ping = Exd::PillStack::CurrentDcPingMs();
	addIf(Exd::PillStack::PillType::DcPing, ping >= 0 ? (QString::number(ping) + QStringLiteral("ms")) : QStringLiteral("DC 28ms"), QColor(0x34, 0xA8, 0x53));
	addIf(Exd::PillStack::PillType::NetSpeed, Exd::PillStack::CurrentNetSpeedText(), QColor(0x42, 0x85, 0xF4));
	addIf(Exd::PillStack::PillType::Ram, Exd::PillStack::CurrentRamText(), QColor(0xAB, 0x47, 0xBC));
	addIf(Exd::PillStack::PillType::Weather, Exd::PillStack::CurrentWeatherText(), QColor(0x29, 0xB6, 0xF6));
	addIf(Exd::PillStack::PillType::Rates, Exd::PillStack::CurrentRatesText(), QColor(0xFB, 0xBC, 0x04));
	addIf(Exd::PillStack::PillType::Gold, QStringLiteral("XAU"), QColor(0xF9, 0xA8, 0x25));

	if (previewPills.empty()) {
		p.setPen(tokens.onSurfaceVariant);
		p.setFont(st::normalFont);
		p.drawText(
			r,
			Qt::AlignCenter,
			LocalizedNow(QStringLiteral("Enable pills below to preview"), QStringLiteral("\u0412\u043A\u043B\u044E\u0447\u0438\u0442\u0435 \u0431\u0435\u0439\u0434\u0436\u0438 \u043D\u0438\u0436\u0435 \u0434\u043B\u044F \u043F\u0440\u0435\u0434\u043F\u0440\u043E\u0441\u043C\u043E\u0442\u0440\u0430")));
		return;
	}
	Exd::PillStack::PaintPills(p, frame.adjusted(style::ConvertScale(8), 0, -style::ConvertScale(8), 0), previewPills);
}

} // namespace

// ---------------------------------------------------------------------------
// 1. Chip Folders Page (Gap #37)
// ---------------------------------------------------------------------------

void FillChipFoldersPage(Builder::SectionBuilder &builder) {
	const auto sec = ExdChipFoldersId();
	const auto tokens = SafeM3Surface();

	AddLivePreview(
		builder,
		[] { return style::ConvertScale(80); },
		PaintChipFoldersPreview,
		{
			QStringLiteral("chip_folders_enabled"),
			QStringLiteral("chip_folders_style"),
			QStringLiteral("chip_folders_shape"),
			QStringLiteral("chip_folders_radius"),
			QStringLiteral("chip_folders_radius_active"),
			QStringLiteral("chip_folders_radius_outer"),
			QStringLiteral("chip_folders_radius_inner"),
			QStringLiteral("chip_folders_radius_alt_active"),
			QStringLiteral("chip_folders_radius_alt_outer"),
			QStringLiteral("chip_folders_radius_custom_active"),
			QStringLiteral("chip_folders_radius_inactive"),
			QStringLiteral("chip_folders_md3_colors"),
			QStringLiteral("chip_folders_color_active"),
			QStringLiteral("chip_folders_color_inactive"),
			QStringLiteral("chip_folders_color_text_active"),
			QStringLiteral("chip_folders_color_text_inactive"),
			QStringLiteral("chip_folders_hide_counter"),
			QStringLiteral("chip_folders_scroll_divider"),
			QStringLiteral("chip_folders_size"),
			QStringLiteral("chip_folders_custom_height"),
			QStringLiteral("chip_folders_spacing"),
			QStringLiteral("chip_folders_custom_spacing"),
			QStringLiteral("chip_folders_bar_bottom_padding"),
		});

	AddCardSection(
		builder,
		Localized(QStringLiteral("General"), QStringLiteral("\u041E\u0441\u043D\u043E\u0432\u043D\u043E\u0435")),
		[&] {
			AddInlineBoolToggle(
				builder, sec,
				QStringLiteral("chip_folders_enabled"),
				QStringLiteral("Enable MD3 Chip Folders"),
				QStringLiteral("\u0412\u043A\u043B\u044E\u0447\u0438\u0442\u044C \u0447\u0438\u043F\u0441\u044B \u043F\u0430\u043F\u043E\u043A MD3"),
				true,
				QStringLiteral("chip folder tabs md3 enable"),
				&st::menuIconTagFilter, kM3Cyan);
			AddInlineBoolToggle(
				builder, sec,
				QStringLiteral("chip_folders_md3_colors"),
				QStringLiteral("Use Monet / MD3 Colors"),
				QStringLiteral("\u0418\u0441\u043F\u043E\u043B\u044C\u0437\u043E\u0432\u0430\u0442\u044C \u0446\u0432\u0435\u0442\u0430 Monet / MD3"),
				true,
				QStringLiteral("chip folder monet color theme"));
			AddInlineBoolToggle(
				builder, sec,
				QStringLiteral("chip_folders_hide_counter"),
				QStringLiteral("Hide Folder Unread Counters"),
				QStringLiteral("\u0421\u043A\u0440\u044B\u0442\u044C \u0441\u0447\u0451\u0442\u0447\u0438\u043A\u0438 \u043D\u0430 \u043F\u0430\u043F\u043A\u0430\u0445"),
				false,
				QStringLiteral("chip folder counter badge unread hide"));
			AddInlineBoolToggle(
				builder, sec,
				QStringLiteral("chip_folders_scroll_divider"),
				QStringLiteral("Divider Line on Scroll"),
				QStringLiteral("\u0420\u0430\u0437\u0434\u0435\u043B\u0438\u0442\u0435\u043B\u044C \u043F\u0440\u0438 \u043F\u0440\u043E\u043A\u0440\u0443\u0442\u043A\u0435"),
				false,
				QStringLiteral("chip folder divider line scroll"));
		});

	AddCardSection(
		builder,
		Localized(QStringLiteral("Style & Motion"), QStringLiteral("\u0421\u0442\u0438\u043B\u044C \u0438 \u0430\u043D\u0438\u043C\u0430\u0446\u0438\u044F")),
		[&] {
			AddInlineChoiceRow(
				builder, sec,
				QStringLiteral("chip_folders_style"),
				QStringLiteral("Chip Style"),
				QStringLiteral("\u0421\u0442\u0438\u043B\u044C \u0447\u0438\u043F\u0441\u043E\u0432"),
				{
					QStringLiteral("Filled Tonal (MD3)"),
					QStringLiteral("Outlined"),
					QStringLiteral("Liquid Glass"),
				},
				{
					QStringLiteral("\u0422\u043E\u043D\u0430\u043B\u044C\u043D\u044B\u0435 (MD3 Filled)"),
					QStringLiteral("\u041A\u043E\u043D\u0442\u0443\u0440\u043D\u044B\u0435 (Outlined)"),
					QStringLiteral("\u0421\u0442\u0435\u043A\u043B\u043E (Liquid Glass)"),
				},
				0,
				QStringLiteral("chip style filled outlined glass"));
			AddInlineChoiceRow(
				builder, sec,
				QStringLiteral("chip_folders_shape"),
				QStringLiteral("Shape Preset"),
				QStringLiteral("\u041F\u0440\u0435\u0441\u0435\u0442 \u0444\u043E\u0440\u043C\u044B"),
				{
					QStringLiteral("Capsule"),
					QStringLiteral("Rounded"),
					QStringLiteral("Soft"),
					QStringLiteral("Square"),
					QStringLiteral("Dynamic"),
					QStringLiteral("Expressive"),
					QStringLiteral("Alternative"),
					QStringLiteral("Custom"),
				},
				{
					QStringLiteral("\u041A\u0430\u043F\u0441\u0443\u043B\u0430"),
					QStringLiteral("\u0421\u043A\u0440\u0443\u0433\u043B\u0451\u043D\u043D\u0430\u044F"),
					QStringLiteral("\u041C\u044F\u0433\u043A\u0430\u044F"),
					QStringLiteral("\u041A\u0432\u0430\u0434\u0440\u0430\u0442"),
					QStringLiteral("\u0414\u0438\u043D\u0430\u043C\u0438\u0447\u0435\u0441\u043A\u0430\u044F"),
					QStringLiteral("Expressive"),
					QStringLiteral("\u0410\u043B\u044C\u0442\u0435\u0440\u043D\u0430\u0442\u0438\u0432\u043D\u0430\u044F"),
					QStringLiteral("\u0421\u0432\u043E\u044F"),
				},
				0,
				QStringLiteral("chip shape preset capsule rounded square expressive"));
			AddInlineChoiceRow(
				builder, sec,
				QStringLiteral("chip_folders_anim"),
				QStringLiteral("Selection Animation"),
				QStringLiteral("\u0410\u043D\u0438\u043C\u0430\u0446\u0438\u044F \u0432\u044B\u0431\u043E\u0440\u0430"),
				{
					QStringLiteral("None"),
					QStringLiteral("Jelly"),
					QStringLiteral("Squeeze"),
					QStringLiteral("Press"),
					QStringLiteral("Spring"),
				},
				{
					QStringLiteral("\u041D\u0435\u0442"),
					QStringLiteral("\u0416\u0435\u043B\u0435 (Jelly)"),
					QStringLiteral("\u0421\u0436\u0430\u0442\u0438\u0435 (Squeeze)"),
					QStringLiteral("\u041D\u0430\u0436\u0430\u0442\u0438\u0435 (Press)"),
					QStringLiteral("\u041F\u0440\u0443\u0436\u0438\u043D\u0430 (Spring)"),
				},
				0,
				QStringLiteral("chip animation jelly squeeze press spring"));
			AddInlineIntSlider(
				builder, sec,
				QStringLiteral("chip_folders_anim_speed"),
				QStringLiteral("Animation Speed"),
				QStringLiteral("\u0421\u043A\u043E\u0440\u043E\u0441\u0442\u044C \u0430\u043D\u0438\u043C\u0430\u0446\u0438\u0438"),
				MakeStepValues(50, 200, 10),
				100,
				FormatPercent,
				QStringLiteral("chip animation speed percent"));
		});

	AddCardSection(
		builder,
		Localized(QStringLiteral("Custom Colors"), QStringLiteral("\u041F\u043E\u043B\u044C\u0437\u043E\u0432\u0430\u0442\u0435\u043B\u044C\u0441\u043A\u0438\u0435 \u0446\u0432\u0435\u0442\u0430")),
		[&] {
			AddInlineColorRow(
				builder, sec,
				QStringLiteral("chip_folders_color_active"),
				QStringLiteral("Active Background"),
				QStringLiteral("\u0424\u043E\u043D \u0430\u043A\u0442\u0438\u0432\u043D\u043E\u0439 \u043F\u0430\u043F\u043A\u0438"),
				tokens.primaryContainer,
				QStringLiteral("chip color active background"));
			AddInlineColorRow(
				builder, sec,
				QStringLiteral("chip_folders_color_text_active"),
				QStringLiteral("Active Text"),
				QStringLiteral("\u0422\u0435\u043A\u0441\u0442 \u0430\u043A\u0442\u0438\u0432\u043D\u043E\u0439 \u043F\u0430\u043F\u043A\u0438"),
				tokens.onPrimaryContainer,
				QStringLiteral("chip color active text foreground"));
			AddInlineColorRow(
				builder, sec,
				QStringLiteral("chip_folders_color_inactive"),
				QStringLiteral("Inactive Background"),
				QStringLiteral("\u0424\u043E\u043D \u043D\u0435\u0430\u043A\u0442\u0438\u0432\u043D\u043E\u0439 \u043F\u0430\u043F\u043A\u0438"),
				tokens.surfaceContainerHigh,
				QStringLiteral("chip color inactive background"));
			AddInlineColorRow(
				builder, sec,
				QStringLiteral("chip_folders_color_text_inactive"),
				QStringLiteral("Inactive Text"),
				QStringLiteral("\u0422\u0435\u043A\u0441\u0442 \u043D\u0435\u0430\u043A\u0442\u0438\u0432\u043D\u043E\u0439 \u043F\u0430\u043F\u043A\u0438"),
				tokens.onSurface,
				QStringLiteral("chip color inactive text foreground"));
		},
		Localized(
			QStringLiteral("Disable \"Use Monet / MD3 Colors\" above to apply custom chip colors."),
			QStringLiteral("\u041E\u0442\u043A\u043B\u044E\u0447\u0438\u0442\u0435 \u0446\u0432\u0435\u0442\u0430 Monet / MD3 \u0432\u044B\u0448\u0435, \u0447\u0442\u043E\u0431\u044B \u043F\u0440\u0438\u043C\u0435\u043D\u0438\u0442\u044C \u0441\u0432\u043E\u0438 \u0446\u0432\u0435\u0442\u0430.")));

	AddCardSection(
		builder,
		Localized(QStringLiteral("Size & Spacing"), QStringLiteral("\u0420\u0430\u0437\u043C\u0435\u0440 \u0438 \u043E\u0442\u0441\u0442\u0443\u043F\u044B")),
		[&] {
			AddInlineChoiceRow(
				builder, sec,
				QStringLiteral("chip_folders_size"),
				QStringLiteral("Chip Height Preset"),
				QStringLiteral("\u041F\u0440\u0435\u0441\u0435\u0442 \u0432\u044B\u0441\u043E\u0442\u044B"),
				{
					QStringLiteral("Compact"),
					QStringLiteral("Default"),
					QStringLiteral("Large"),
					QStringLiteral("Custom"),
				},
				{
					QStringLiteral("\u041A\u043E\u043C\u043F\u0430\u043A\u0442\u043D\u044B\u0439"),
					QStringLiteral("\u0421\u0442\u0430\u043D\u0434\u0430\u0440\u0442\u043D\u044B\u0439"),
					QStringLiteral("\u041A\u0440\u0443\u043F\u043D\u044B\u0439"),
					QStringLiteral("\u0421\u0432\u043E\u0439"),
				},
				1,
				QStringLiteral("chip size height preset compact large"));
			AddInlineIntSlider(
				builder, sec,
				QStringLiteral("chip_folders_custom_height"),
				QStringLiteral("Custom Height"),
				QStringLiteral("\u0421\u0432\u043E\u044F \u0432\u044B\u0441\u043E\u0442\u0430 \u0447\u0438\u043F\u0441\u0430"),
				MakeStepValues(36, 64, 2),
				38,
				FormatPx,
				QStringLiteral("chip height custom px"));
			AddInlineChoiceRow(
				builder, sec,
				QStringLiteral("chip_folders_spacing"),
				QStringLiteral("Spacing Preset"),
				QStringLiteral("\u041F\u0440\u0435\u0441\u0435\u0442 \u0438\u043D\u0442\u0435\u0440\u0432\u0430\u043B\u0430"),
				{
					QStringLiteral("Tight"),
					QStringLiteral("Default"),
					QStringLiteral("Wide"),
					QStringLiteral("Custom"),
				},
				{
					QStringLiteral("\u041F\u043B\u043E\u0442\u043D\u043E"),
					QStringLiteral("\u041E\u0431\u044B\u0447\u043D\u043E"),
					QStringLiteral("\u0428\u0438\u0440\u043E\u043A\u043E"),
					QStringLiteral("\u0421\u0432\u043E\u0439"),
				},
				1,
				QStringLiteral("chip spacing gap preset tight wide"));
			AddInlineIntSlider(
				builder, sec,
				QStringLiteral("chip_folders_custom_spacing"),
				QStringLiteral("Custom Spacing"),
				QStringLiteral("\u0421\u0432\u043E\u0439 \u0438\u043D\u0442\u0435\u0440\u0432\u0430\u043B"),
				MakeStepValues(0, 24, 2),
				8,
				FormatPx,
				QStringLiteral("chip spacing gap custom px"));
			AddInlineIntSlider(
				builder, sec,
				QStringLiteral("chip_folders_bar_bottom_padding"),
				QStringLiteral("Bar Bottom Padding"),
				QStringLiteral("\u041D\u0438\u0436\u043D\u0438\u0439 \u043E\u0442\u0441\u0442\u0443\u043F \u043F\u0430\u043D\u0435\u043B\u0438"),
				MakeStepValues(0, 24, 2),
				0,
				FormatPx,
				QStringLiteral("chip bar bottom padding"));
			AddInlineIntSlider(
				builder, sec,
				QStringLiteral("chip_folders_list_top_padding"),
				QStringLiteral("Chat List Top Padding"),
				QStringLiteral("\u0412\u0435\u0440\u0445\u043D\u0438\u0439 \u043E\u0442\u0441\u0442\u0443\u043F \u0441\u043F\u0438\u0441\u043A\u0430 \u0447\u0430\u0442\u043E\u0432"),
				MakeStepValues(0, 24, 2),
				0,
				FormatPx,
				QStringLiteral("chip list top padding"));
		});

	AddCardSection(
		builder,
		Localized(QStringLiteral("Corner Radii"), QStringLiteral("\u0420\u0430\u0434\u0438\u0443\u0441\u044B \u0441\u043A\u0440\u0443\u0433\u043B\u0435\u043D\u0438\u044F")),
		[&] {
			AddInlineIntSlider(
				builder, sec,
				QStringLiteral("chip_folders_radius"),
				QStringLiteral("Base Chip Radius"),
				QStringLiteral("\u0411\u0430\u0437\u043E\u0432\u043E\u0435 \u0441\u043A\u0440\u0443\u0433\u043B\u0435\u043D\u0438\u0435"),
				MakeStepValues(4, 24, 2),
				14,
				FormatPx,
				QStringLiteral("chip corner radius base"));
			AddInlineIntSlider(
				builder, sec,
				QStringLiteral("chip_folders_radius_active"),
				QStringLiteral("Expressive Active Radius"),
				QStringLiteral("\u0420\u0430\u0434\u0438\u0443\u0441 \u0430\u043A\u0442\u0438\u0432\u043D\u043E\u0439 (Expressive)"),
				MakeStepValues(0, 24, 2),
				18,
				FormatPx,
				QStringLiteral("chip radius expressive active"));
			AddInlineIntSlider(
				builder, sec,
				QStringLiteral("chip_folders_radius_outer"),
				QStringLiteral("Expressive Outer Radius"),
				QStringLiteral("\u0412\u043D\u0435\u0448\u043D\u0438\u0439 \u0440\u0430\u0434\u0438\u0443\u0441 (Expressive)"),
				MakeStepValues(0, 24, 2),
				12,
				FormatPx,
				QStringLiteral("chip radius expressive outer"));
			AddInlineIntSlider(
				builder, sec,
				QStringLiteral("chip_folders_radius_inner"),
				QStringLiteral("Expressive Inner Radius"),
				QStringLiteral("\u0412\u043D\u0443\u0442\u0440\u0435\u043D\u043D\u0438\u0439 \u0440\u0430\u0434\u0438\u0443\u0441 (Expressive)"),
				MakeStepValues(0, 24, 2),
				6,
				FormatPx,
				QStringLiteral("chip radius expressive inner"));
			AddInlineIntSlider(
				builder, sec,
				QStringLiteral("chip_folders_radius_alt_active"),
				QStringLiteral("Alternative Active Radius"),
				QStringLiteral("\u0420\u0430\u0434\u0438\u0443\u0441 \u0430\u043A\u0442\u0438\u0432\u043D\u043E\u0439 (Alternative)"),
				MakeStepValues(0, 24, 2),
				16,
				FormatPx,
				QStringLiteral("chip radius alternative active"));
			AddInlineIntSlider(
				builder, sec,
				QStringLiteral("chip_folders_radius_alt_outer"),
				QStringLiteral("Alternative Outer Radius"),
				QStringLiteral("\u0412\u043D\u0435\u0448\u043D\u0438\u0439 \u0440\u0430\u0434\u0438\u0443\u0441 (Alternative)"),
				MakeStepValues(0, 24, 2),
				10,
				FormatPx,
				QStringLiteral("chip radius alternative outer"));
			AddInlineIntSlider(
				builder, sec,
				QStringLiteral("chip_folders_radius_custom_active"),
				QStringLiteral("Custom Active Radius"),
				QStringLiteral("\u0421\u0432\u043E\u0439 \u0440\u0430\u0434\u0438\u0443\u0441 \u0430\u043A\u0442\u0438\u0432\u043D\u043E\u0439"),
				MakeStepValues(0, 24, 2),
				16,
				FormatPx,
				QStringLiteral("chip radius custom active"));
			AddInlineIntSlider(
				builder, sec,
				QStringLiteral("chip_folders_radius_inactive"),
				QStringLiteral("Custom Inactive Radius"),
				QStringLiteral("\u0421\u0432\u043E\u0439 \u0440\u0430\u0434\u0438\u0443\u0441 \u043D\u0435\u0430\u043A\u0442\u0438\u0432\u043D\u043E\u0439"),
				MakeStepValues(0, 24, 2),
				12,
				FormatPx,
				QStringLiteral("chip radius custom inactive"));
		});

	AddCardSection(
		builder,
		Localized(QStringLiteral("Folder Behavior"), QStringLiteral("\u041F\u043E\u0432\u0435\u0434\u0435\u043D\u0438\u0435 \u043F\u0430\u043F\u043E\u043A")),
		[&] {
			AddChoice(
				builder,
				QStringLiteral("startup_folder"),
				tr::lng_molten_startup_folder,
				{
					&tr::lng_molten_startup_folder_default,
					&tr::lng_molten_startup_folder_first,
					&tr::lng_molten_startup_folder_last,
				},
				{ QStringLiteral("startup"), QStringLiteral("folder") });
			AddChoice(
				builder,
				QStringLiteral("folder_title_style"),
				tr::lng_exd_folder_title,
				{
					&tr::lng_exd_folder_title_both,
					&tr::lng_exd_folder_title_text,
					&tr::lng_exd_folder_title_icons,
				},
				{ QStringLiteral("folder"), QStringLiteral("title"), QStringLiteral("icons") });
			AddToggle(
				builder,
				QStringLiteral("hide_all_chats"),
				tr::lng_exd_hide_all_chats(),
				{ QStringLiteral("hide"), QStringLiteral("all"), QStringLiteral("chats"), QStringLiteral("folder") });
			RegisterItem(
				sec,
				QStringLiteral("exd/startup_folder"),
				QStringLiteral("Startup Folder"),
				QStringLiteral("\u0421\u0442\u0430\u0440\u0442\u043E\u0432\u0430\u044F \u043F\u0430\u043F\u043A\u0430"),
				QStringLiteral("startup folder default first last"));
			RegisterItem(
				sec,
				QStringLiteral("exd/folder_title_style"),
				QStringLiteral("Folder Title Style"),
				QStringLiteral("\u0421\u0442\u0438\u043B\u044C \u0437\u0430\u0433\u043E\u043B\u043E\u0432\u043A\u0430 \u043F\u0430\u043F\u043E\u043A"),
				QStringLiteral("folder title style icons text"));
			RegisterItem(
				sec,
				QStringLiteral("exd/hide_all_chats"),
				QStringLiteral("Hide All Chats Tab"),
				QStringLiteral("\u0421\u043A\u0440\u044B\u0442\u044C \u0432\u043A\u043B\u0430\u0434\u043A\u0443 \u0412\u0441\u0435 \u0447\u0430\u0442\u044B"),
				QStringLiteral("hide all chats folder tab"));
		});
}

// ---------------------------------------------------------------------------
// 2. Floating Action Button Studio Page (Gap #40)
// ---------------------------------------------------------------------------

void FillFabPage(Builder::SectionBuilder &builder) {
	const auto sec = ExdFabId();
	const auto controller = builder.controller();
	const auto tokens = SafeM3Surface();

	builder.add([](const Builder::WidgetContext &ctx) {
		return Builder::SectionBuilder::WidgetToAdd{
			.widget = object_ptr<FabLivePreviewWidget>(ctx.container),
		};
	});

	AddCardSection(
		builder,
		Localized(QStringLiteral("General"), QStringLiteral("\u041E\u0441\u043D\u043E\u0432\u043D\u043E\u0435")),
		[&] {
			AddInlineBoolToggle(
				builder, sec,
				QStringLiteral("fab_enabled"),
				QStringLiteral("Show FAB in Chat List"),
				QStringLiteral("\u041F\u043E\u043A\u0430\u0437\u044B\u0432\u0430\u0442\u044C FAB \u0432 \u0441\u043F\u0438\u0441\u043A\u0435 \u0447\u0430\u0442\u043E\u0432"),
				true,
				QStringLiteral("fab floating button enable"),
				&st::menuIconEdit, kM3Coral);
			AddInlineBoolToggle(
				builder, sec,
				QStringLiteral("fab_speed_dial"),
				QStringLiteral("Speed Dial Quick Menu"),
				QStringLiteral("\u041C\u0435\u043D\u044E \u0431\u044B\u0441\u0442\u0440\u044B\u0445 \u0434\u0435\u0439\u0441\u0442\u0432\u0438\u0439 (Speed Dial)"),
				true,
				QStringLiteral("fab speed dial menu expand"));
			AddInlineBoolToggle(
				builder, sec,
				QStringLiteral("glass_fab"),
				QStringLiteral("Liquid Glass for FAB"),
				QStringLiteral("Liquid Glass \u0434\u043B\u044F FAB"),
				true,
				QStringLiteral("fab liquid glass"));
			AddInlineChoiceRow(
				builder, sec,
				QStringLiteral("fab_alignment"),
				QStringLiteral("Alignment"),
				QStringLiteral("\u0420\u0430\u0441\u043F\u043E\u043B\u043E\u0436\u0435\u043D\u0438\u0435"),
				{ QStringLiteral("Left"), QStringLiteral("Right") },
				{ QStringLiteral("\u0421\u043B\u0435\u0432\u0430"), QStringLiteral("\u0421\u043F\u0440\u0430\u0432\u0430") },
				1,
				QStringLiteral("fab alignment left right position"));
			AddInlineChoiceRow(
				builder, sec,
				QStringLiteral("fab_size"),
				QStringLiteral("Idle Button Size"),
				QStringLiteral("\u0420\u0430\u0437\u043C\u0435\u0440 \u043A\u043D\u043E\u043F\u043A\u0438"),
				{
					QStringLiteral("Compact (48px)"),
					QStringLiteral("Standard (56px)"),
					QStringLiteral("Large (64px)"),
				},
				{
					QStringLiteral("\u041A\u043E\u043C\u043F\u0430\u043A\u0442\u043D\u044B\u0439 (48px)"),
					QStringLiteral("\u0421\u0442\u0430\u043D\u0434\u0430\u0440\u0442\u043D\u044B\u0439 (56px)"),
					QStringLiteral("\u041A\u0440\u0443\u043F\u043D\u044B\u0439 (64px)"),
				},
				1,
				QStringLiteral("fab size idle compact standard large"));
			AddInlineIntSlider(
				builder, sec,
				QStringLiteral("fab_active_size"),
				QStringLiteral("Hover / Active Size"),
				QStringLiteral("\u0420\u0430\u0437\u043C\u0435\u0440 \u043F\u0440\u0438 \u043D\u0430\u0432\u0435\u0434\u0435\u043D\u0438\u0438 / \u0440\u0430\u0441\u043A\u0440\u044B\u0442\u0438\u0438"),
				{ 0, 44, 48, 52, 56, 60, 64, 68, 72, 76 },
				0,
				[](int v) {
					return (v <= 0)
						? LocalizedNow(QStringLiteral("Auto"), QStringLiteral("\u0410\u0432\u0442\u043E"))
						: FormatPx(v);
				},
				QStringLiteral("fab active size hover expanded"));
		});

	AddCardSection(
		builder,
		Localized(QStringLiteral("Shapes & Morphing"), QStringLiteral("\u0424\u043E\u0440\u043C\u044B \u0438 \u043C\u043E\u0440\u0444\u0438\u043D\u0433")),
		[&] {
			RegisterItem(
				sec, QStringLiteral("exd/fab_shape"),
				QStringLiteral("Idle Shape (44+ MD3)"),
				QStringLiteral("\u0424\u043E\u0440\u043C\u0430 \u0432 \u043F\u043E\u043A\u043E\u0435 (44+ MD3)"),
				QStringLiteral("fab shape idle squircle circle clover avatar morph"));
			builder.addButton({
				.id = QStringLiteral("exd/fab_shape"),
				.title = Localized(
					QStringLiteral("Idle Shape (44+ MD3)"),
					QStringLiteral("\u0424\u043E\u0440\u043C\u0430 \u0432 \u043F\u043E\u043A\u043E\u0435 (44+ MD3)")),
				.label = rpl::single(Exd::Fab::ShapeIdName(Exd::Fab::CurrentShapeId(), IsRuLocale()))
					| rpl::then(Config().intChanges(QStringLiteral("fab_shape")) | rpl::map([](int v) {
						return Exd::Fab::ShapeIdName(std::clamp(v, 0, Exd::Fab::ShapesCount() - 1), IsRuLocale());
					})),
				.onClick = [=] {
					if (controller) {
						Exd::Fab::ShowShapePickerBox(controller, false, [](int id) {
							Config().setInt(QStringLiteral("fab_shape"), id);
						});
					}
				},
			});
			RegisterItem(
				sec, QStringLiteral("exd/fab_active_shape"),
				QStringLiteral("Hover / Expanded Shape"),
				QStringLiteral("\u0424\u043E\u0440\u043C\u0430 \u043F\u0440\u0438 \u043D\u0430\u0432\u0435\u0434\u0435\u043D\u0438\u0438 / \u0440\u0430\u0441\u043A\u0440\u044B\u0442\u0438\u0438"),
				QStringLiteral("fab active hover expanded shape morph"));
			builder.addButton({
				.id = QStringLiteral("exd/fab_active_shape"),
				.title = Localized(
					QStringLiteral("Hover / Expanded Shape"),
					QStringLiteral("\u0424\u043E\u0440\u043C\u0430 \u043F\u0440\u0438 \u043D\u0430\u0432\u0435\u0434\u0435\u043D\u0438\u0438 / \u0440\u0430\u0441\u043A\u0440\u044B\u0442\u0438\u0438")),
				.label = rpl::single(Exd::Fab::ShapeIdName(Exd::Fab::CurrentActiveShapeId(), IsRuLocale()))
					| rpl::then(Config().intChanges(QStringLiteral("fab_active_shape")) | rpl::map([](int v) {
						return Exd::Fab::ShapeIdName(std::clamp(v, 0, Exd::Fab::ShapesCount() - 1), IsRuLocale());
					})),
				.onClick = [=] {
					if (controller) {
						Exd::Fab::ShowShapePickerBox(controller, true, [](int id) {
							Config().setInt(QStringLiteral("fab_active_shape"), id);
						});
					}
				},
			});
			AddInlineChoiceRow(
				builder, sec,
				QStringLiteral("fab_item_style"),
				QStringLiteral("Speed Dial Item Style"),
				QStringLiteral("\u0421\u0442\u0438\u043B\u044C \u043F\u0443\u043D\u043A\u0442\u043E\u0432 \u043C\u0435\u043D\u044E"),
				{
					QStringLiteral("Capsule (Pill)"),
					QStringLiteral("Card"),
					QStringLiteral("Filled Tonal"),
					QStringLiteral("Glass"),
				},
				{
					QStringLiteral("\u041A\u0430\u043F\u0441\u0443\u043B\u0430 (Pill)"),
					QStringLiteral("\u041A\u0430\u0440\u0442\u043E\u0447\u043A\u0430 (Card)"),
					QStringLiteral("\u0422\u043E\u043D\u0430\u043B\u044C\u043D\u0430\u044F (Filled Tonal)"),
					QStringLiteral("\u0421\u0442\u0435\u043A\u043B\u043E (Glass)"),
				},
				0,
				QStringLiteral("fab item style capsule card tonal glass"));
		});

	AddCardSection(
		builder,
		Localized(QStringLiteral("Colors"), QStringLiteral("\u0426\u0432\u0435\u0442\u0430")),
		[&] {
			AddInlineChoiceRow(
				builder, sec,
				QStringLiteral("fab_color_style"),
				QStringLiteral("Idle Color Role"),
				QStringLiteral("\u0426\u0432\u0435\u0442\u043E\u0432\u0430\u044F \u0440\u043E\u043B\u044C (\u043F\u043E\u043A\u043E\u0439)"),
				{
					QStringLiteral("Primary"),
					QStringLiteral("Primary Container"),
					QStringLiteral("Secondary Container"),
					QStringLiteral("Surface Container"),
				},
				{
					QStringLiteral("\u0410\u043A\u0446\u0435\u043D\u0442 (Primary)"),
					QStringLiteral("\u0422\u043E\u043D\u0430\u043B\u044C\u043D\u044B\u0439 (Primary Container)"),
					QStringLiteral("\u0412\u0442\u043E\u0440\u0438\u0447\u043D\u044B\u0439 (Secondary)"),
					QStringLiteral("\u041F\u043E\u0432\u0435\u0440\u0445\u043D\u043E\u0441\u0442\u044C (Surface)"),
				},
				0,
				QStringLiteral("fab color role idle primary container"));
			AddInlineChoiceRow(
				builder, sec,
				QStringLiteral("fab_active_color_style"),
				QStringLiteral("Active Color Role"),
				QStringLiteral("\u0426\u0432\u0435\u0442\u043E\u0432\u0430\u044F \u0440\u043E\u043B\u044C (\u0430\u043A\u0442\u0438\u0432\u043D\u0430\u044F)"),
				{
					QStringLiteral("Primary"),
					QStringLiteral("Primary Container"),
					QStringLiteral("Secondary Container"),
					QStringLiteral("Surface Container"),
				},
				{
					QStringLiteral("\u0410\u043A\u0446\u0435\u043D\u0442 (Primary)"),
					QStringLiteral("\u0422\u043E\u043D\u0430\u043B\u044C\u043D\u044B\u0439 (Primary Container)"),
					QStringLiteral("\u0412\u0442\u043E\u0440\u0438\u0447\u043D\u044B\u0439 (Secondary)"),
					QStringLiteral("\u041F\u043E\u0432\u0435\u0440\u0445\u043D\u043E\u0441\u0442\u044C (Surface)"),
				},
				1,
				QStringLiteral("fab active color role expanded"));
			AddInlineColorRow(
				builder, sec,
				QStringLiteral("fab_color"),
				QStringLiteral("Custom Idle Color"),
				QStringLiteral("\u0421\u0432\u043E\u0439 \u0446\u0432\u0435\u0442 FAB"),
				tokens.primary,
				QStringLiteral("fab custom color idle background"));
			AddInlineColorRow(
				builder, sec,
				QStringLiteral("fab_icon_color"),
				QStringLiteral("Custom Idle Icon Color"),
				QStringLiteral("\u0421\u0432\u043E\u0439 \u0446\u0432\u0435\u0442 \u0438\u043A\u043E\u043D\u043A\u0438"),
				tokens.onPrimary,
				QStringLiteral("fab custom icon color idle"));
			AddInlineColorRow(
				builder, sec,
				QStringLiteral("fab_active_color"),
				QStringLiteral("Custom Active Color"),
				QStringLiteral("\u0421\u0432\u043E\u0439 \u0430\u043A\u0442\u0438\u0432\u043D\u044B\u0439 \u0446\u0432\u0435\u0442"),
				tokens.primaryContainer,
				QStringLiteral("fab custom active color expanded"));
			AddInlineColorRow(
				builder, sec,
				QStringLiteral("fab_active_icon_color"),
				QStringLiteral("Custom Active Icon Color"),
				QStringLiteral("\u0421\u0432\u043E\u0439 \u0430\u043A\u0442\u0438\u0432\u043D\u044B\u0439 \u0446\u0432\u0435\u0442 \u0438\u043A\u043E\u043D\u043A\u0438"),
				tokens.onPrimaryContainer,
				QStringLiteral("fab custom active icon color"));
		});

	AddCardSection(
		builder,
		Localized(QStringLiteral("Motion"), QStringLiteral("\u0410\u043D\u0438\u043C\u0430\u0446\u0438\u044F")),
		[&] {
			AddInlineChoiceRow(
				builder, sec,
				QStringLiteral("fab_anim_style"),
				QStringLiteral("Animation Curve"),
				QStringLiteral("\u041A\u0440\u0438\u0432\u0430\u044F \u0430\u043D\u0438\u043C\u0430\u0446\u0438\u0438"),
				{
					QStringLiteral("Spring (MD3 Expressive)"),
					QStringLiteral("Smooth (Cubic)"),
					QStringLiteral("Snappy (Quint)"),
				},
				{
					QStringLiteral("\u041F\u0440\u0443\u0436\u0438\u043D\u043D\u0430\u044F (MD3 Expressive)"),
					QStringLiteral("\u041F\u043B\u0430\u0432\u043D\u0430\u044F (Cubic)"),
					QStringLiteral("\u0420\u0435\u0437\u043A\u0430\u044F (Snappy)"),
				},
				0,
				QStringLiteral("fab animation curve spring smooth snappy"));
			AddInlineIntSlider(
				builder, sec,
				QStringLiteral("fab_anim_speed"),
				QStringLiteral("Animation Speed"),
				QStringLiteral("\u0421\u043A\u043E\u0440\u043E\u0441\u0442\u044C \u0430\u043D\u0438\u043C\u0430\u0446\u0438\u0438"),
				MakeStepValues(50, 200, 10),
				100,
				FormatPercent,
				QStringLiteral("fab animation speed percent"));
		});

	AddCardSection(
		builder,
		Localized(QStringLiteral("Speed Dial Actions"), QStringLiteral("\u041F\u0443\u043D\u043A\u0442\u044B Speed Dial")),
		[&] {
			const auto builtinKeys = Exd::Fab::BuiltinActionKeys();
			for (const auto &actionKey : builtinKeys) {
				const auto enLbl = Exd::Fab::BuiltinActionLabel(actionKey, false);
				const auto ruLbl = Exd::Fab::BuiltinActionLabel(actionKey, true);
				const auto id = QStringLiteral("exd/fab_item_") + actionKey;
				RegisterItem(sec, id, enLbl, ruLbl, QStringLiteral("fab action speed dial ") + actionKey);
				if (const auto btn = builder.addButton({
					.id = id,
					.title = Localized(enLbl, ruLbl),
					.toggled = rpl::single(Exd::Fab::ActiveItemKeys().contains(actionKey)),
				})) {
					btn->toggledChanges() | rpl::on_next([=](bool checked) {
						auto keys = Exd::Fab::ActiveItemKeys();
						if (checked) {
							if (!keys.contains(actionKey)) {
								keys.push_back(actionKey);
							}
						} else if (keys.size() > 1) {
							keys.removeAll(actionKey);
						}
						Exd::Fab::SetActiveItemKeys(keys);
					}, btn->lifetime());
				}
			}
			const auto customCountText = [](const QString &) {
				const auto c = int(Exd::Fab::CustomActions().size());
				return (c > 0)
					? QString::number(c)
					: LocalizedNow(QStringLiteral("None"), QStringLiteral("\u041D\u0435\u0442"));
			};
			RegisterItem(
				sec, QStringLiteral("exd/fab_custom_items"),
				QStringLiteral("Custom Actions (Links / @username)"),
				QStringLiteral("\u0421\u0432\u043E\u0438 \u043F\u0443\u043D\u043A\u0442\u044B (\u0441\u0441\u044B\u043B\u043A\u0438 / @username)"),
				QStringLiteral("fab custom actions links username editor"));
			builder.addButton({
				.id = QStringLiteral("exd/fab_custom_items"),
				.title = Localized(
					QStringLiteral("Custom Actions (Links / @username)"),
					QStringLiteral("\u0421\u0432\u043E\u0438 \u043F\u0443\u043D\u043A\u0442\u044B (\u0441\u0441\u044B\u043B\u043A\u0438 / @username)")),
				.label = rpl::single(customCountText(QString()))
					| rpl::then(Config().stringChanges(QStringLiteral("fab_custom_items")) | rpl::map(customCountText)),
				.onClick = [=] {
					if (controller) {
						Exd::Fab::ShowCustomActionsBox(controller);
					}
				},
			});
		});

	AddCardSection(
		builder,
		Localized(QStringLiteral("Secondary Sub-FAB"), QStringLiteral("\u0414\u043E\u043F\u043E\u043B\u043D\u0438\u0442\u0435\u043B\u044C\u043D\u044B\u0439 Sub-FAB")),
		[&] {
			AddInlineBoolToggle(
				builder, sec,
				QStringLiteral("sub_fab_enabled"),
				QStringLiteral("Enable Sub-FAB"),
				QStringLiteral("\u0412\u043A\u043B\u044E\u0447\u0438\u0442\u044C Sub-FAB"),
				false,
				QStringLiteral("sub fab secondary button enable"));
			const auto builtinKeys = Exd::Fab::BuiltinActionKeys();
			std::vector<QString> enActs;
			std::vector<QString> ruActs;
			for (const auto &k : builtinKeys) {
				enActs.push_back(Exd::Fab::BuiltinActionLabel(k, false));
				ruActs.push_back(Exd::Fab::BuiltinActionLabel(k, true));
			}
			const auto curAct = ReadStringOr(QStringLiteral("sub_fab_action"), QStringLiteral("saved"));
			RegisterItem(
				sec, QStringLiteral("exd/sub_fab_action"),
				QStringLiteral("Sub-FAB Action"),
				QStringLiteral("\u0414\u0435\u0439\u0441\u0442\u0432\u0438\u0435 Sub-FAB"),
				QStringLiteral("sub fab action target"));
			const auto actLabel = [=](const QString &k) {
				return Exd::Fab::BuiltinActionLabel(k.isEmpty() ? QStringLiteral("saved") : k, IsRuLocale());
			};
			builder.addButton({
				.id = QStringLiteral("exd/sub_fab_action"),
				.title = Localized(
					QStringLiteral("Sub-FAB Action"),
					QStringLiteral("\u0414\u0435\u0439\u0441\u0442\u0432\u0438\u0435 Sub-FAB")),
				.label = rpl::single(actLabel(curAct))
					| rpl::then(Config().stringChanges(QStringLiteral("sub_fab_action")) | rpl::map(actLabel)),
				.onClick = [=] {
					if (!controller) {
						return;
					}
					const auto current = ReadStringOr(QStringLiteral("sub_fab_action"), QStringLiteral("saved"));
					auto initial = 0;
					std::vector<QString> labels;
					for (int i = 0; i < builtinKeys.size(); ++i) {
						if (builtinKeys[i] == current) {
							initial = i;
						}
						labels.push_back(Exd::Fab::BuiltinActionLabel(builtinKeys[i], IsRuLocale()));
					}
					controller->show(Box([=](not_null<Ui::GenericBox*> box) {
						Ui::SingleChoiceBox(box, {
							.title = Localized(
								QStringLiteral("Sub-FAB Action"),
								QStringLiteral("\u0414\u0435\u0439\u0441\u0442\u0432\u0438\u0435 Sub-FAB")),
							.options = labels,
							.initialSelection = initial,
							.callback = [=](int index) {
								if (index >= 0 && index < builtinKeys.size()) {
									Config().setString(QStringLiteral("sub_fab_action"), builtinKeys[index]);
								}
							},
						});
					}));
				},
			});
			RegisterItem(
				sec, QStringLiteral("exd/sub_fab_shape"),
				QStringLiteral("Sub-FAB Shape"),
				QStringLiteral("\u0424\u043E\u0440\u043C\u0430 Sub-FAB"),
				QStringLiteral("sub fab shape"));
			builder.addButton({
				.id = QStringLiteral("exd/sub_fab_shape"),
				.title = Localized(
					QStringLiteral("Sub-FAB Shape"),
					QStringLiteral("\u0424\u043E\u0440\u043C\u0430 Sub-FAB")),
				.label = rpl::single(Exd::Fab::ShapeIdName(std::clamp(ReadIntOr(QStringLiteral("sub_fab_shape"), 1), 0, Exd::Fab::ShapesCount() - 1), IsRuLocale()))
					| rpl::then(Config().intChanges(QStringLiteral("sub_fab_shape")) | rpl::map([](int v) {
						return Exd::Fab::ShapeIdName(std::clamp(v, 0, Exd::Fab::ShapesCount() - 1), IsRuLocale());
					})),
				.onClick = [=] {
					if (controller) {
						Exd::Fab::ShowShapePickerBox(controller, false, [](int id) {
							Config().setInt(QStringLiteral("sub_fab_shape"), id);
						});
					}
				},
			});
			AddInlineChoiceRow(
				builder, sec,
				QStringLiteral("sub_fab_size"),
				QStringLiteral("Sub-FAB Size"),
				QStringLiteral("\u0420\u0430\u0437\u043C\u0435\u0440 Sub-FAB"),
				{
					QStringLiteral("Compact (34px)"),
					QStringLiteral("Standard (40px)"),
					QStringLiteral("Large (48px)"),
				},
				{
					QStringLiteral("\u041A\u043E\u043C\u043F\u0430\u043A\u0442\u043D\u044B\u0439 (34px)"),
					QStringLiteral("\u0421\u0442\u0430\u043D\u0434\u0430\u0440\u0442\u043D\u044B\u0439 (40px)"),
					QStringLiteral("\u041A\u0440\u0443\u043F\u043D\u044B\u0439 (48px)"),
				},
				0,
				QStringLiteral("sub fab size compact standard large"));
		});

	AddCardSection(
		builder,
		Localized(QStringLiteral("Maintenance"), QStringLiteral("\u0421\u0431\u0440\u043E\u0441")),
		[&] {
			builder.addButton({
				.id = QStringLiteral("exd/fab_reset"),
				.title = Localized(
					QStringLiteral("Reset FAB Settings"),
					QStringLiteral("\u0421\u0431\u0440\u043E\u0441\u0438\u0442\u044C \u043D\u0430\u0441\u0442\u0440\u043E\u0439\u043A\u0438 FAB")),
				.icon = M3Icon(&st::menuIconRestore, kM3Slate),
				.onClick = [=] {
					Exd::Fab::ResetSettings();
					if (controller) {
						controller->showToast(LocalizedNow(
							QStringLiteral("FAB settings reset"),
							QStringLiteral("\u041D\u0430\u0441\u0442\u0440\u043E\u0439\u043A\u0438 FAB \u0441\u0431\u0440\u043E\u0448\u0435\u043D\u044B")));
					}
				},
			});
		});
}

// ---------------------------------------------------------------------------
// 3. PillStack Page (Gap #67)
// ---------------------------------------------------------------------------

void FillPillStackPage(Builder::SectionBuilder &builder) {
	const auto sec = ExdPillStackId();
	const auto controller = builder.controller();

	AddLivePreview(
		builder,
		[] { return style::ConvertScale(54); },
		PaintPillStackPreview,
		{
			QStringLiteral("pillstack_enabled"),
			QStringLiteral("pillstack_dc_ping"),
			QStringLiteral("pillstack_net_speed"),
			QStringLiteral("pillstack_ram"),
			QStringLiteral("pillstack_ghost"),
			QStringLiteral("pillstack_proxy"),
			QStringLiteral("pillstack_weather"),
			QStringLiteral("pillstack_rates"),
			QStringLiteral("pillstack_cpu"),
			QStringLiteral("pillstack_cache"),
			QStringLiteral("pillstack_btc"),
			QStringLiteral("pillstack_eth"),
			QStringLiteral("pillstack_usd"),
			QStringLiteral("pillstack_eur"),
			QStringLiteral("pillstack_gold"),
			QStringLiteral("pillstack_order"),
		});

	AddCardSection(
		builder,
		Localized(QStringLiteral("General"), QStringLiteral("\u041E\u0441\u043D\u043E\u0432\u043D\u043E\u0435")),
		[&] {
			AddInlineBoolToggle(
				builder, sec,
				QStringLiteral("pillstack_enabled"),
				QStringLiteral("Enable PillStack Bar"),
				QStringLiteral("\u041F\u043E\u043A\u0430\u0437\u044B\u0432\u0430\u0442\u044C \u043F\u0430\u043D\u0435\u043B\u044C PillStack"),
				true,
				QStringLiteral("pill pillstack bar enable badges"),
				&st::menuIconReorder, kM3Amber);
			AddInlineChoiceRow(
				builder, sec,
				QStringLiteral("pillstack_position"),
				QStringLiteral("Bar Position"),
				QStringLiteral("\u0420\u0430\u0441\u043F\u043E\u043B\u043E\u0436\u0435\u043D\u0438\u0435 \u043F\u0430\u043D\u0435\u043B\u0438"),
				{ QStringLiteral("Top of Chat List"), QStringLiteral("Bottom of Chat List") },
				{ QStringLiteral("\u0421\u0432\u0435\u0440\u0445\u0443 \u0441\u043F\u0438\u0441\u043A\u0430 \u0447\u0430\u0442\u043E\u0432"), QStringLiteral("\u0421\u043D\u0438\u0437\u0443 \u0441\u043F\u0438\u0441\u043A\u0430 \u0447\u0430\u0442\u043E\u0432") },
				0,
				QStringLiteral("pillstack position top bottom"));
			AddInlineBoolToggle(
				builder, sec,
				QStringLiteral("pillstack_infinite_scrolling"),
				QStringLiteral("Infinite Scrolling"),
				QStringLiteral("\u0411\u0435\u0441\u043A\u043E\u043D\u0435\u0447\u043D\u0430\u044F \u043F\u0440\u043E\u043A\u0440\u0443\u0442\u043A\u0430"),
				false,
				QStringLiteral("pillstack infinite scroll loop wrap"));
			RegisterItem(
				sec, QStringLiteral("exd/pillstack_order"),
				QStringLiteral("Reorder Pills"),
				QStringLiteral("\u041F\u043E\u0440\u044F\u0434\u043E\u043A \u043F\u0438\u043B\u043B\u043E\u0432"),
				QStringLiteral("pillstack order reorder sort"));
			builder.addButton({
				.id = QStringLiteral("exd/pillstack_order"),
				.title = Localized(
					QStringLiteral("Reorder Pills"),
					QStringLiteral("\u041F\u043E\u0440\u044F\u0434\u043E\u043A \u043F\u0438\u043B\u043B\u043E\u0432")),
				.icon = M3Icon(&st::menuIconReorder, kM3Slate),
				.onClick = [=] {
					if (controller) {
						Exd::PillStack::ShowPillOrderBox(controller);
					}
				},
			});
		});

	AddCardSection(
		builder,
		Localized(QStringLiteral("Telemetry & System"), QStringLiteral("\u0422\u0435\u043B\u0435\u043C\u0435\u0442\u0440\u0438\u044F \u0438 \u0441\u0438\u0441\u0442\u0435\u043C\u0430")),
		[&] {
			AddInlineBoolToggle(
				builder, sec, QStringLiteral("pillstack_dc_ping"),
				QStringLiteral("DC Ping & Latency"), QStringLiteral("\u041F\u0438\u043D\u0433 \u0434\u0430\u0442\u0430-\u0446\u0435\u043D\u0442\u0440\u0430 (DC)"),
				true, QStringLiteral("pill dc ping latency rtt"));
			AddInlineBoolToggle(
				builder, sec, QStringLiteral("pillstack_net_speed"),
				QStringLiteral("Network Speed"), QStringLiteral("\u0421\u043A\u043E\u0440\u043E\u0441\u0442\u044C \u0441\u0435\u0442\u0438"),
				true, QStringLiteral("pill network speed throughput"));
			AddInlineBoolToggle(
				builder, sec, QStringLiteral("pillstack_ram"),
				QStringLiteral("RAM Usage"), QStringLiteral("\u041F\u043E\u0442\u0440\u0435\u0431\u043B\u0435\u043D\u0438\u0435 \u041E\u0417\u0423 (RAM)"),
				true, QStringLiteral("pill ram memory rss"));
			AddInlineBoolToggle(
				builder, sec, QStringLiteral("pillstack_cpu"),
				QStringLiteral("CPU Usage"), QStringLiteral("\u0417\u0430\u0433\u0440\u0443\u0437\u043A\u0430 \u043F\u0440\u043E\u0446\u0435\u0441\u0441\u043E\u0440\u0430 (CPU)"),
				false, QStringLiteral("pill cpu usage processor"));
			AddInlineBoolToggle(
				builder, sec, QStringLiteral("pillstack_cache"),
				QStringLiteral("Cache Size"), QStringLiteral("\u0420\u0430\u0437\u043C\u0435\u0440 \u043A\u044D\u0448\u0430"),
				false, QStringLiteral("pill cache size disk"));
			AddInlineBoolToggle(
				builder, sec, QStringLiteral("pillstack_ghost"),
				QStringLiteral("Ghost Mode Toggle"), QStringLiteral("\u0420\u0435\u0436\u0438\u043C \u043F\u0440\u0438\u0437\u0440\u0430\u043A\u0430"),
				true, QStringLiteral("pill ghost mode privacy"));
			AddInlineBoolToggle(
				builder, sec, QStringLiteral("pillstack_proxy"),
				QStringLiteral("Proxy Toggle"), QStringLiteral("\u041F\u0435\u0440\u0435\u043A\u043B\u044E\u0447\u0430\u0442\u0435\u043B\u044C \u043F\u0440\u043E\u043A\u0441\u0438"),
				true, QStringLiteral("pill proxy status network"));
			builder.addButton({
				.id = QStringLiteral("exd/pillstack_dc_status"),
				.title = Localized(
					QStringLiteral("Check All Datacenters (DC1 - DC5)"),
					QStringLiteral("\u041F\u0440\u043E\u0432\u0435\u0440\u0438\u0442\u044C \u0432\u0441\u0435 \u0434\u0430\u0442\u0430-\u0446\u0435\u043D\u0442\u0440\u044B (DC1 - DC5)")),
				.icon = M3Icon(&st::menuIconInfo, kM3Green),
				.onClick = [=] {
					if (controller) {
						Exd::PillStack::ShowDcStatusBox(controller);
					}
				},
			});
		});

	AddCardSection(
		builder,
		Localized(QStringLiteral("Weather, Crypto & Gold"), QStringLiteral("\u041F\u043E\u0433\u043E\u0434\u0430, \u043A\u0440\u0438\u043F\u0442\u043E \u0438 \u0437\u043E\u043B\u043E\u0442\u043E")),
		[&] {
			AddInlineBoolToggle(
				builder, sec, QStringLiteral("pillstack_weather"),
				QStringLiteral("Weather Badge (Open-Meteo)"), QStringLiteral("\u0411\u0435\u0439\u0434\u0436 \u043F\u043E\u0433\u043E\u0434\u044B (Open-Meteo)"),
				true, QStringLiteral("pill weather temperature open meteo"));
			builder.addSectionButton({
				.title = Localized(QStringLiteral("Weather Settings"), QStringLiteral("\u041D\u0430\u0441\u0442\u0440\u043E\u0439\u043A\u0438 \u043F\u043E\u0433\u043E\u0434\u044B")),
				.targetSection = ExdWeatherId(),
				.icon = M3Icon(&st::menuIconInfo, kM3SkyBlue),
			});
			AddInlineBoolToggle(
				builder, sec, QStringLiteral("pillstack_rates"),
				QStringLiteral("Cycling Exchange Rates"), QStringLiteral("\u041E\u0431\u0449\u0438\u0439 \u0431\u0435\u0439\u0434\u0436 \u043A\u0443\u0440\u0441\u043E\u0432"),
				true, QStringLiteral("pill rates crypto currency"));
			builder.addButton({
				.id = QStringLiteral("exd/pillstack_rate_tickers"),
				.title = Localized(
					QStringLiteral("Rate Tickers List"),
					QStringLiteral("\u0421\u043F\u0438\u0441\u043E\u043A \u0442\u0438\u043A\u0435\u0440\u043E\u0432 \u043A\u0443\u0440\u0441\u043E\u0432")),
				.label = rpl::single(Exd::PillStack::CurrentRatesTickers())
					| rpl::then(Config().stringChanges(QStringLiteral("pillstack_rate_tickers"))),
				.onClick = [=] {
					if (controller) {
						ShowStringBox(
							controller,
							QStringLiteral("pillstack_rate_tickers"),
							Localized(
								QStringLiteral("Tickers (comma-separated)"),
								QStringLiteral("\u0422\u0438\u043A\u0435\u0440\u044B \u0447\u0435\u0440\u0435\u0437 \u0437\u0430\u043F\u044F\u0442\u0443\u044E")),
							rpl::single(QStringLiteral("BTC,TON,ETH,SOL,XAU,USD/RUB,EUR/RUB")));
					}
				},
			});
			AddInlineBoolToggle(
				builder, sec, QStringLiteral("pillstack_btc"),
				QStringLiteral("BTC Badge"), QStringLiteral("\u041E\u0442\u0434\u0435\u043B\u044C\u043D\u044B\u0439 \u0431\u0435\u0439\u0434\u0436 BTC"),
				false, QStringLiteral("pill btc bitcoin"));
			AddInlineBoolToggle(
				builder, sec, QStringLiteral("pillstack_eth"),
				QStringLiteral("ETH Badge"), QStringLiteral("\u041E\u0442\u0434\u0435\u043B\u044C\u043D\u044B\u0439 \u0431\u0435\u0439\u0434\u0436 ETH"),
				false, QStringLiteral("pill eth ethereum"));
			AddInlineBoolToggle(
				builder, sec, QStringLiteral("pillstack_usd"),
				QStringLiteral("USD Badge"), QStringLiteral("\u041E\u0442\u0434\u0435\u043B\u044C\u043D\u044B\u0439 \u0431\u0435\u0439\u0434\u0436 USD"),
				false, QStringLiteral("pill usd dollar rub"));
			AddInlineBoolToggle(
				builder, sec, QStringLiteral("pillstack_eur"),
				QStringLiteral("EUR Badge"), QStringLiteral("\u041E\u0442\u0434\u0435\u043B\u044C\u043D\u044B\u0439 \u0431\u0435\u0439\u0434\u0436 EUR"),
				false, QStringLiteral("pill eur euro rub"));
			AddInlineBoolToggle(
				builder, sec, QStringLiteral("pillstack_gold"),
				QStringLiteral("Gold (XAU) Badge"), QStringLiteral("\u041E\u0442\u0434\u0435\u043B\u044C\u043D\u044B\u0439 \u0431\u0435\u0439\u0434\u0436 \u0417\u043E\u043B\u043E\u0442\u043E (XAU)"),
				false, QStringLiteral("pill gold xau metal"));
		});

	AddCardSection(
		builder,
		Localized(QStringLiteral("Custom Pills"), QStringLiteral("\u041A\u0430\u0441\u0442\u043E\u043C\u043D\u044B\u0435 \u043F\u0438\u043B\u043B\u044B")),
		[&] {
			RegisterItem(
				sec, QStringLiteral("exd/pillstack_custom"),
				QStringLiteral("Custom JSON Pills Builder"),
				QStringLiteral("\u041A\u043E\u043D\u0441\u0442\u0440\u0443\u043A\u0442\u043E\u0440 \u043A\u0430\u0441\u0442\u043E\u043C\u043D\u044B\u0445 JSON-\u043F\u0438\u043B\u043B\u043E\u0432"),
				QStringLiteral("pillstack custom json http jsonpath import export"));
			builder.addButton({
				.id = QStringLiteral("exd/pillstack_custom"),
				.title = Localized(
					QStringLiteral("Custom JSON Pills Builder"),
					QStringLiteral("\u041A\u043E\u043D\u0441\u0442\u0440\u0443\u043A\u0442\u043E\u0440 \u043A\u0430\u0441\u0442\u043E\u043C\u043D\u044B\u0445 JSON-\u043F\u0438\u043B\u043B\u043E\u0432")),
				.icon = M3Icon(&st::menuIconEdit, kM3Purple),
				.label = rpl::single(QString::number(Exd::PillStack::CustomPills().size())),
				.onClick = [=] {
					if (controller) {
						Exd::PillStack::ShowCustomPillsBox(controller);
					}
				},
			});
		});
}

// ---------------------------------------------------------------------------
// 4. Weather Settings Sub-Page (Gap #67)
// ---------------------------------------------------------------------------

void FillWeatherPage(Builder::SectionBuilder &builder) {
	const auto sec = ExdWeatherId();
	const auto controller = builder.controller();

	AddLivePreview(
		builder,
		[] { return style::ConvertScale(90); },
		PaintWeatherPreview,
		{
			QStringLiteral("pillstack_location_city"),
			QStringLiteral("pillstack_location_lat"),
			QStringLiteral("pillstack_location_lon"),
			QStringLiteral("pillstack_weather_unit"),
			QStringLiteral("pillstack_weather_interval"),
		});

	AddCardSection(
		builder,
		Localized(QStringLiteral("Location"), QStringLiteral("\u041B\u043E\u043A\u0430\u0446\u0438\u044F")),
		[&] {
			RegisterItem(
				sec, QStringLiteral("exd/pillstack_location_city"),
				QStringLiteral("City"),
				QStringLiteral("\u0413\u043E\u0440\u043E\u0434"),
				QStringLiteral("weather city location name"));
			builder.addButton({
				.id = QStringLiteral("exd/pillstack_location_city"),
				.title = Localized(QStringLiteral("City"), QStringLiteral("\u0413\u043E\u0440\u043E\u0434")),
				.label = rpl::single(Exd::PillStack::CurrentWeatherCity())
					| rpl::then(Config().stringChanges(QStringLiteral("pillstack_location_city"))),
				.onClick = [=] {
					if (controller) {
						ShowStringBox(
							controller,
							QStringLiteral("pillstack_location_city"),
							Localized(QStringLiteral("City"), QStringLiteral("\u0413\u043E\u0440\u043E\u0434")),
							rpl::single(QStringLiteral("Berlin")));
					}
				},
			});
			RegisterItem(
				sec, QStringLiteral("exd/pillstack_location_lat"),
				QStringLiteral("Latitude"),
				QStringLiteral("\u0428\u0438\u0440\u043E\u0442\u0430"),
				QStringLiteral("weather latitude coordinates"));
			builder.addButton({
				.id = QStringLiteral("exd/pillstack_location_lat"),
				.title = Localized(QStringLiteral("Latitude"), QStringLiteral("\u0428\u0438\u0440\u043E\u0442\u0430")),
				.label = rpl::single(Exd::PillStack::WeatherLat())
					| rpl::then(Config().stringChanges(QStringLiteral("pillstack_location_lat"))),
				.onClick = [=] {
					if (controller) {
						ShowStringBox(
							controller,
							QStringLiteral("pillstack_location_lat"),
							Localized(QStringLiteral("Latitude"), QStringLiteral("\u0428\u0438\u0440\u043E\u0442\u0430")),
							rpl::single(QStringLiteral("52.5200")));
					}
				},
			});
			RegisterItem(
				sec, QStringLiteral("exd/pillstack_location_lon"),
				QStringLiteral("Longitude"),
				QStringLiteral("\u0414\u043E\u043B\u0433\u043E\u0442\u0430"),
				QStringLiteral("weather longitude coordinates"));
			builder.addButton({
				.id = QStringLiteral("exd/pillstack_location_lon"),
				.title = Localized(QStringLiteral("Longitude"), QStringLiteral("\u0414\u043E\u043B\u0433\u043E\u0442\u0430")),
				.label = rpl::single(Exd::PillStack::WeatherLon())
					| rpl::then(Config().stringChanges(QStringLiteral("pillstack_location_lon"))),
				.onClick = [=] {
					if (controller) {
						ShowStringBox(
							controller,
							QStringLiteral("pillstack_location_lon"),
							Localized(QStringLiteral("Longitude"), QStringLiteral("\u0414\u043E\u043B\u0433\u043E\u0442\u0430")),
							rpl::single(QStringLiteral("13.4050")));
					}
				},
			});
		});

	AddCardSection(
		builder,
		Localized(QStringLiteral("Display & Refresh"), QStringLiteral("\u041E\u0442\u043E\u0431\u0440\u0430\u0436\u0435\u043D\u0438\u0435 \u0438 \u043E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u0435")),
		[&] {
			AddInlineChoiceRow(
				builder, sec,
				QStringLiteral("pillstack_weather_unit"),
				QStringLiteral("Temperature Units"),
				QStringLiteral("\u0415\u0434\u0438\u043D\u0438\u0446\u044B \u0442\u0435\u043C\u043F\u0435\u0440\u0430\u0442\u0443\u0440\u044B"),
				{
					QStringLiteral("Celsius (\u00B0C)"),
					QStringLiteral("Fahrenheit (\u00B0F)"),
				},
				{
					QStringLiteral("\u0426\u0435\u043B\u044C\u0441\u0438\u0439 (\u00B0C)"),
					QStringLiteral("\u0424\u0430\u0440\u0435\u043D\u0433\u0435\u0439\u0442 (\u00B0F)"),
				},
				0,
				QStringLiteral("weather units celsius fahrenheit"),
				nullptr, std::nullopt);
			AddInlineIntSlider(
				builder, sec,
				QStringLiteral("pillstack_weather_interval"),
				QStringLiteral("Refresh Interval"),
				QStringLiteral("\u0418\u043D\u0442\u0435\u0440\u0432\u0430\u043B \u043E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u044F"),
				{ 5, 10, 15, 30, 60, 120 },
				15,
				FormatMinutes,
				QStringLiteral("weather refresh interval minutes"),
				[](int mins) {
					Exd::PillStack::SetWeatherRefreshMinutes(mins);
				});
			builder.addButton({
				.id = QStringLiteral("exd/weather_refresh_now"),
				.title = Localized(
					QStringLiteral("Refresh Weather Now"),
					QStringLiteral("\u041E\u0431\u043D\u043E\u0432\u0438\u0442\u044C \u043F\u043E\u0433\u043E\u0434\u0443 \u0441\u0435\u0439\u0447\u0430\u0441")),
				.icon = M3Icon(&st::menuIconRestore, kM3SkyBlue),
				.onClick = [=] {
					Exd::PillStack::SetWeatherUnit(Exd::PillStack::CurrentWeatherUnit());
					Exd::PillStack::RefreshWeather(true);
					if (controller) {
						controller->showToast(LocalizedNow(
							QStringLiteral("Weather refresh requested"),
							QStringLiteral("\u0417\u0430\u043F\u0440\u043E\u0441 \u043D\u0430 \u043E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u0435 \u043F\u043E\u0433\u043E\u0434\u044B \u043E\u0442\u043F\u0440\u0430\u0432\u043B\u0435\u043D")));
					}
				},
			});
		});
}

} // namespace Settings::ExdUi
