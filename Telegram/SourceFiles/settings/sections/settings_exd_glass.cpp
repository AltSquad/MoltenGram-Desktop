#include "settings/sections/settings_exd_common.h"

#include "core/application.h"
#include "core/file_utilities.h"
#include "lang/lang_keys.h"
#include "settings/settings_common.h"
#include "ui/boxes/confirm_box.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

#include <QtCore/QFileInfo>
#include <QtGui/QImage>
#include <QtGui/QLinearGradient>
#include <QtGui/QPainterPath>

#include <algorithm>
#include <utility>
#include <vector>

namespace Settings::ExdUi {
namespace {

using namespace Builder;

constexpr auto kGlassLuminanceThreshold = 0.1791;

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

[[nodiscard]] rpl::producer<QString> StringValue(const QString &key) {
	return rpl::single(
		Exd::String(key)
	) | rpl::then(Config().changes(
	) | rpl::filter([=](const QString &changed) {
		return changed == key;
	}) | rpl::map([=] {
		return Exd::String(key);
	}));
}

class SwatchButton final : public Ui::AbstractButton {
public:
	using Ui::AbstractButton::AbstractButton;

protected:
	void onStateChanged(State was, StateChangeSource source) override {
		Ui::AbstractButton::onStateChanged(was, source);
		update();
	}
};

void PaintSwatchCheck(
		QPainter &p,
		const QPointF &center,
		double size,
		const QColor &color) {
	p.save();
	QPen pen(color, style::ConvertScaleExact(1.8), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);
	const auto s = size * 0.42;
	QPainterPath path;
	path.moveTo(center.x() - s, center.y() + s * 0.05);
	path.lineTo(center.x() - s * 0.2, center.y() + s * 0.8);
	path.lineTo(center.x() + s, center.y() - s * 0.65);
	p.drawPath(path);
	p.restore();
}

void RegisterGlassSearch(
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
		.sectionId = ExdGlassId(),
		.controlId = id,
	});
}

void AddGlassToggle(
		SectionBuilder &builder,
		const QString &key,
		bool def,
		const QString &enTitle,
		const QString &ruTitle,
		const style::icon &icon,
		const M3Pair &colors,
		const QString &keywords,
		bool syncPreset = true,
		const QString &enSub = QString(),
		const QString &ruSub = QString()) {
	const auto id = u"exd/"_q + key;
	RegisterGlassSearch(id, enTitle, ruTitle, keywords, enSub, ruSub);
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
				if (syncPreset) {
					Exd::Md3::SyncUiStylePresetKey();
				}
				Exd::Md3::RepaintAll();
			}
		}, button->lifetime());
	}
}

void AddGlassSlider(
		SectionBuilder &builder,
		const QString &key,
		int def,
		int minVal,
		int maxVal,
		const QString &enTitle,
		const QString &ruTitle,
		const QString &keywords,
		Fn<QString(int)> fmt,
		Fn<void(int)> extraSync = nullptr) {
	const auto id = u"exd/"_q + key;
	RegisterGlassSearch(id, enTitle, ruTitle, keywords);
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
			const auto steps = maxVal - minVal + 1;
			const auto cur = IntOrDefault(key, def, minVal, maxVal);
			valLabel->setText(fmt(cur));
			const auto applyVal = [=](int v) {
				valLabel->setText(fmt(v));
				if (IntOrDefault(key, def, minVal, maxVal) != v) {
					Config().setInt(key, v);
				}
				if (extraSync) {
					extraSync(v);
				}
				Exd::Md3::RepaintAll();
			};
			slider->setPseudoDiscrete(
				steps,
				[=](int idx) { return minVal + idx; },
				cur,
				applyVal,
				applyVal);
			return object_ptr<Ui::RpWidget>(std::move(result));
		},
		.id = id,
		.keywords = keywords.split(QLatin1Char(' '), Qt::SkipEmptyParts),
	});
}

void AddGlassChoice(
		SectionBuilder &builder,
		const QString &key,
		int def,
		const QString &enTitle,
		const QString &ruTitle,
		std::vector<std::pair<QString, QString>> options,
		const style::icon &icon,
		const M3Pair &colors,
		const QString &keywords) {
	const auto controller = builder.controller();
	const auto id = u"exd/"_q + key;
	const auto maxIdx = std::max(0, int(options.size()) - 1);
	RegisterGlassSearch(id, enTitle, ruTitle, keywords);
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
	});
}

void AddGlassPreviewCard(SectionBuilder &builder) {
	builder.addControl({
		.factory = [](not_null<Ui::VerticalLayout*> container) {
			auto widget = object_ptr<Ui::FixedHeightWidget>(
				container,
				style::ConvertScale(152));
			const auto raw = widget.data();
			struct PreviewCache {
				QImage rawBackdrop;
				QImage blurredBackdrop;
				QImage bubbleBg;
				QString bubbleBgPath;
				int blur = -1;
				int vibrancy = -1;
				int dpr = 0;
				QSize size;
			};
			const auto cache = raw->lifetime().make_state<PreviewCache>();
			raw->paintRequest() | rpl::on_next([=] {
				auto p = QPainter(raw);
				auto hq = PainterHighQualityEnabler(p);
				const auto w = raw->width();
				const auto h = raw->height();
				if (w <= 0 || h <= 0) {
					return;
				}
				const auto st = Exd::Md3::CurrentLiquidGlassStyle();
				const auto dpr = std::max(1, style::DevicePixelRatio());
				const auto pixelSize = QSize(w * dpr, h * dpr);
				const auto bgPath = Exd::String(u"custom_message_bubble_bg"_q);
				if (cache->bubbleBgPath != bgPath) {
					cache->bubbleBgPath = bgPath;
					cache->bubbleBg = (!bgPath.isEmpty() && QFileInfo::exists(bgPath))
						? QImage(bgPath)
						: QImage();
					cache->blur = -1;
				}
				if (cache->rawBackdrop.size() != pixelSize || cache->dpr != dpr || cache->blur == -1) {
					cache->rawBackdrop = QImage(pixelSize, QImage::Format_ARGB32_Premultiplied);
					cache->rawBackdrop.setDevicePixelRatio(dpr);
					cache->rawBackdrop.fill(Qt::transparent);
					QPainter bp(&cache->rawBackdrop);
					bp.setRenderHint(QPainter::Antialiasing, true);
					if (!cache->bubbleBg.isNull()) {
						const auto scaled = cache->bubbleBg.scaled(
							pixelSize,
							Qt::KeepAspectRatioByExpanding,
							Qt::SmoothTransformation);
						const auto sx = std::max(0, (scaled.width() - pixelSize.width()) / 2);
						const auto sy = std::max(0, (scaled.height() - pixelSize.height()) / 2);
						bp.drawImage(
							QRect(0, 0, w, h),
							scaled,
							QRect(sx, sy, pixelSize.width(), pixelSize.height()));
					} else {
						QLinearGradient grad(0, 0, w, h);
						grad.setColorAt(0.0, QColor(0x3B, 0x82, 0xF6));
						grad.setColorAt(0.5, QColor(0x8B, 0x5C, 0xF6));
						grad.setColorAt(1.0, QColor(0xEC, 0x48, 0x99));
						bp.fillRect(0, 0, w, h, grad);
						bp.setPen(Qt::NoPen);
						bp.setBrush(QColor(0x34, 0xD3, 0x99, 205));
						bp.drawEllipse(QPointF(w * 0.22, h * 0.34), h * 0.34, h * 0.34);
						bp.setBrush(QColor(0xFB, 0xBF, 0x24, 210));
						bp.drawEllipse(QPointF(w * 0.78, h * 0.68), h * 0.36, h * 0.36);
						bp.setBrush(QColor(255, 255, 255, 92));
						bp.drawRoundedRect(QRectF(w * 0.42, h * 0.14, w * 0.24, h * 0.72), 18, 18);
					}
					cache->dpr = dpr;
					cache->blur = -1;
				}
				if (cache->blur != st.blur || cache->vibrancy != st.vibrancy || cache->size != QSize(w, h)) {
					cache->blurredBackdrop = Exd::Md3::BlurBackdrop(
						cache->rawBackdrop,
						st.blur,
						st.vibrancy);
					cache->blur = st.blur;
					cache->vibrancy = st.vibrancy;
					cache->size = QSize(w, h);
				}

				const auto outerPad = style::ConvertScale(14);
				const auto outerRect = QRectF(
					outerPad,
					style::ConvertScale(4),
					std::max(1, w - outerPad * 2),
					std::max(1, h - style::ConvertScale(8)));
				auto clipPath = QPainterPath();
				clipPath.addRoundedRect(
					outerRect,
					style::ConvertScale(18),
					style::ConvertScale(18));
				p.save();
				p.setClipPath(clipPath, Qt::IntersectClip);
				p.drawImage(outerRect, cache->rawBackdrop);

				const auto cardRect = outerRect.adjusted(
					outerRect.width() * 0.08,
					outerRect.height() * 0.16,
					-outerRect.width() * 0.08,
					-outerRect.height() * 0.16);
				if (st.enabled) {
					Exd::Md3::PaintLiquidGlass(
						p,
						cardRect,
						style::ConvertScale(20),
						st,
						&cache->blurredBackdrop,
						cardRect.toRect());
				} else {
					auto flat = st::windowBg->c;
					flat.setAlpha(235);
					p.setBrush(flat);
					p.setPen(Qt::NoPen);
					p.drawRoundedRect(
						cardRect,
						style::ConvertScale(20),
						style::ConvertScale(20));
				}
				p.restore();

				const auto lookName = (st.previewLook == 1)
					? LocalizedNow(u"Clear"_q, u"\u041F\u0440\u043E\u0437\u0440\u0430\u0447\u043D\u044B\u0439"_q)
					: (st.previewLook == 2)
					? LocalizedNow(u"Vibrant"_q, u"\u041D\u0430\u0441\u044B\u0449\u0435\u043D\u043D\u044B\u0439"_q)
					: LocalizedNow(u"Frosted"_q, u"\u041C\u0430\u0442\u043E\u0432\u044B\u0439"_q);

				p.setPen(st::windowFg->c);
				p.setFont(st::semiboldFont);
				p.drawText(
					cardRect.adjusted(16, 12, -16, -28),
					Qt::AlignLeft | Qt::AlignVCenter,
					LocalizedNow(u"Liquid Glass Live Preview"_q, u"\u0416\u0438\u0432\u043E\u0435 \u043F\u0440\u0435\u0432\u044C\u044E Liquid Glass"_q));
				p.setPen(st::windowSubTextFg->c);
				p.setFont(st::normalFont);
				p.drawText(
					cardRect.adjusted(16, 26, -16, -8),
					Qt::AlignLeft | Qt::AlignVCenter,
					LocalizedNow(
						QString(u"%1 | Opacity %2% | Blur %3 px | Thick %4%"_q)
							.arg(lookName)
							.arg(st.opacity)
							.arg(st.blur)
							.arg(st.thickness),
						QString(u"%1 | \u041F\u0440\u043E\u0437\u0440. %2% | \u0420\u0430\u0437\u043C. %3 px | \u0422\u043E\u043B\u0449. %4%"_q)
							.arg(lookName)
							.arg(st.opacity)
							.arg(st.blur)
							.arg(st.thickness)));
			}, raw->lifetime());

			Config().changes() | rpl::filter([](const QString &key) {
				return key.startsWith(u"glass_"_q)
					|| key == u"custom_message_bubble_bg"_q;
			}) | rpl::on_next([=] {
				raw->update();
			}, raw->lifetime());
			return object_ptr<Ui::RpWidget>(std::move(widget));
		},
		.id = u"exd/glass_live_preview"_q,
	});
}

void AddTintSwatchRow(SectionBuilder &builder) {
	RegisterGlassSearch(
		u"exd/glass_tint_color"_q,
		u"Glass Tint Color"_q,
		u"\u0426\u0432\u0435\u0442 \u043E\u0442\u0442\u0435\u043D\u043A\u0430 \u0441\u0442\u0435\u043A\u043B\u0430"_q,
		u"glass tint color swatch ice violet mint peach rose frost"_q);
	builder.addControl({
		.factory = [](not_null<Ui::VerticalLayout*> container) {
			auto holder = object_ptr<Ui::VerticalLayout>(container);
			const auto rawHolder = holder.data();
			Ui::SetupGroupedRowBackground(rawHolder);
			struct TintSwatch {
				QString en;
				QString ru;
				QString hex;
				QColor color;
			};
			const std::vector<TintSwatch> swatches = {
				{ u"Theme"_q, u"\u0422\u0435\u043C\u0430"_q, QString(), st::windowBgActive->c },
				{ u"Ice"_q, u"\u041B\u0451\u0434"_q, u"#38BDF8"_q, QColor(0x38, 0xBD, 0xF8) },
				{ u"Violet"_q, u"\u0424\u0438\u043E\u043B\u0435\u0442"_q, u"#A78BFA"_q, QColor(0xA7, 0x8B, 0xFA) },
				{ u"Mint"_q, u"\u041C\u044F\u0442\u0430"_q, u"#34D399"_q, QColor(0x34, 0xD3, 0x99) },
				{ u"Peach"_q, u"\u041F\u0435\u0440\u0441\u0438\u043A"_q, u"#FB923C"_q, QColor(0xFB, 0x92, 0x3C) },
				{ u"Rose"_q, u"\u0420\u043E\u0437\u0430"_q, u"#FB7185"_q, QColor(0xFB, 0x71, 0x85) },
				{ u"Frost"_q, u"\u0418\u043D\u0435\u0439"_q, u"#FFFFFF"_q, QColor(0xFF, 0xFF, 0xFF) },
			};
			const auto row = rawHolder->add(
				object_ptr<Ui::FixedHeightWidget>(rawHolder, style::ConvertScale(58)),
				QMargins(
					style::ConvertScale(14),
					style::ConvertScale(8),
					style::ConvertScale(14),
					style::ConvertScale(8)));
			const auto tintVar = row->lifetime().make_state<rpl::variable<QString>>(
				Exd::String(u"glass_tint_color"_q).toUpper());
			const auto count = int(swatches.size());
			const auto gap = style::ConvertScale(6);
			const auto chipH = style::ConvertScale(54);
			for (auto i = 0; i != count; ++i) {
				const auto sw = swatches[i];
				const auto btn = Ui::CreateChild<SwatchButton>(row);
				btn->setCursor(style::cur_pointer);
				row->sizeValue() | rpl::on_next([=](QSize size) {
					const auto swW = std::max(
						1,
						(size.width() - (count - 1) * gap) / count);
					btn->setGeometry(i * (swW + gap), 0, swW, chipH);
				}, btn->lifetime());
				btn->paintRequest() | rpl::on_next([=] {
					auto p = QPainter(btn);
					auto hq = PainterHighQualityEnabler(p);
					const auto active = (tintVar->current() == sw.hex.toUpper());
					const auto tokens = SafeM3Surface();
					const auto rect = QRectF(btn->rect());
					const auto chipRad = float64(style::ConvertScale(12));
					const auto bg = active
						? tokens.primaryContainer
						: tokens.surfaceContainerHigh;
					p.setBrush(bg);
					p.setPen(Qt::NoPen);
					p.drawRoundedRect(rect, chipRad, chipRad);
					const auto stateFg = active ? tokens.onPrimaryContainer : tokens.onSurface;
					if (btn->isDown()) {
						Exd::Md3::PaintStateLayer(p, rect, stateFg, Exd::Md3::StateLayer::Pressed, chipRad);
					} else if (btn->isOver()) {
						Exd::Md3::PaintStateLayer(p, rect, stateFg, Exd::Md3::StateLayer::Hover, chipRad);
					}
					const auto d = style::ConvertScale(22);
					const auto circleRect = QRectF(
						(btn->width() - d) * 0.5,
						style::ConvertScale(6),
						d,
						d);
					auto ring = tokens.outlineVariant;
					ring.setAlphaF(0.65);
					p.setPen(QPen(ring, style::ConvertScaleExact(1.0)));
					p.setBrush(sw.color);
					p.drawEllipse(circleRect);
					if (active) {
						const auto checkColor = (Exd::Md3::RelativeLuminance(sw.color) > kGlassLuminanceThreshold)
							? QColor(20, 20, 24)
							: QColor(255, 255, 255);
						PaintSwatchCheck(p, circleRect.center(), style::ConvertScale(10), checkColor);
					}
					const auto &font = active ? st::semiboldFont : st::normalFont;
					p.setPen(active
						? Exd::Md3::EnsureWcagAaBody(tokens.onPrimaryContainer, bg)
						: Exd::Md3::EnsureWcagAaBody(tokens.onSurface, bg));
					p.setFont(font);
					const auto labelW = std::max(1, btn->width() - 4);
					p.drawText(
						QRect(2, style::ConvertScale(31), labelW, style::ConvertScale(19)),
						Qt::AlignCenter,
						font->elided(LocalizedNow(sw.en, sw.ru), labelW));
				}, btn->lifetime());
				tintVar->changes() | rpl::on_next([=] {
					btn->update();
				}, btn->lifetime());
				btn->setClickedCallback([=] {
					*tintVar = sw.hex.toUpper();
					Config().setString(u"glass_tint_color"_q, sw.hex);
					Exd::Md3::RepaintAll();
				});
			}
			Config().changes() | rpl::filter([](const QString &key) {
				return key == u"glass_tint_color"_q;
			}) | rpl::on_next([=] {
				*tintVar = Exd::String(u"glass_tint_color"_q).toUpper();
			}, row->lifetime());
			return object_ptr<Ui::RpWidget>(std::move(holder));
		},
		.id = u"exd/glass_tint_color"_q,
		.keywords = { u"glass"_q, u"tint"_q, u"color"_q, u"swatch"_q },
	});
}

} // namespace

void FillGlassPage(SectionBuilder &builder) {
	const auto controller = builder.controller();

	AddGlassPreviewCard(builder);

	AddCardSection(
		builder,
		tr::lng_molten_liquid_glass(),
		[&] {
			AddGlassToggle(
				builder,
				u"glass_enabled"_q,
				false,
				u"Enable Liquid Glass"_q,
				u"\u0412\u043A\u043B\u044E\u0447\u0438\u0442\u044C Liquid Glass"_q,
				st::menuIconCustomize,
				kM3Cyan,
				u"glass liquid enable master blur refraction"_q);
			AddGlassChoice(
				builder,
				u"glass_preview_look"_q,
				0,
				u"Glass Look"_q,
				u"\u0421\u0442\u0438\u043B\u044C \u0441\u0442\u0435\u043A\u043B\u0430"_q,
				{
					{ u"Frosted"_q, u"\u041C\u0430\u0442\u043E\u0432\u044B\u0439"_q },
					{ u"Clear"_q, u"\u041F\u0440\u043E\u0437\u0440\u0430\u0447\u043D\u044B\u0439"_q },
					{ u"Vibrant"_q, u"\u041D\u0430\u0441\u044B\u0449\u0435\u043D\u043D\u044B\u0439"_q },
				},
				st::menuIconPalette,
				kM3SkyBlue,
				u"glass preview look frosted clear vibrant"_q);
			AddGlassChoice(
				builder,
				u"glass_outline_style"_q,
				0,
				u"Glass Outline Style"_q,
				u"\u0421\u0442\u0438\u043B\u044C \u043E\u0431\u0432\u043E\u0434\u043A\u0438 \u0441\u0442\u0435\u043A\u043B\u0430"_q,
				{
					{ u"Default"_q, u"\u041F\u043E \u0443\u043C\u043E\u043B\u0447\u0430\u043D\u0438\u044E"_q },
					{ u"Crisp Rim"_q, u"\u0427\u0451\u0442\u043A\u0430\u044F \u0433\u0440\u0430\u043D\u044C"_q },
					{ u"Soft Glow"_q, u"\u041C\u044F\u0433\u043A\u043E\u0435 \u0441\u0432\u0435\u0447\u0435\u043D\u0438\u0435"_q },
					{ u"None"_q, u"\u0411\u0435\u0437 \u043E\u0431\u0432\u043E\u0434\u043A\u0438"_q },
				},
				st::menuIconCustomize,
				kM3RoyalBlue,
				u"glass outline border rim glow style"_q);
		},
		Localized(
			u"Frosted backdrop blur, edge refraction, specular sheen and translucent surfaces."_q,
			u"\u0420\u0430\u0437\u043C\u044B\u0442\u0438\u0435 \u0444\u043E\u043D\u0430, \u043F\u0440\u0435\u043B\u043E\u043C\u043B\u0435\u043D\u0438\u0435, \u0431\u043B\u0438\u043A\u0438 \u0438 \u043F\u043E\u043B\u0443\u043F\u0440\u043E\u0437\u0440\u0430\u0447\u043D\u044B\u0435 \u043F\u043E\u0432\u0435\u0440\u0445\u043D\u043E\u0441\u0442\u0438."_q));

	AddCardSection(
		builder,
		Localized(
			u"Optical Properties"_q,
			u"\u041E\u043F\u0442\u0438\u0447\u0435\u0441\u043A\u0438\u0435 \u043F\u0430\u0440\u0430\u043C\u0435\u0442\u0440\u044B"_q),
		[&] {
			AddGlassSlider(
				builder,
				u"glass_opacity"_q,
				65,
				10,
				95,
				u"Panel Opacity"_q,
				u"\u041F\u0440\u043E\u0437\u0440\u0430\u0447\u043D\u043E\u0441\u0442\u044C \u043F\u0430\u043D\u0435\u043B\u0435\u0439"_q,
				u"glass opacity panel alpha transparency"_q,
				[](int v) { return QString::number(v) + u"%"_q; },
				[](int v) { Config().setInt(u"glass_messages_opacity"_q, v); });
			AddGlassSlider(
				builder,
				u"glass_blur"_q,
				16,
				0,
				40,
				u"Backdrop Blur Radius"_q,
				u"\u0421\u0438\u043B\u0430 \u0440\u0430\u0437\u043C\u044B\u0442\u0438\u044F \u0444\u043E\u043D\u0430"_q,
				u"glass blur radius frosted backdrop"_q,
				[](int v) { return QString::number(v) + u" px"_q; });
			AddGlassSlider(
				builder,
				u"glass_thickness"_q,
				50,
				0,
				100,
				u"Glass Thickness"_q,
				u"\u0422\u043E\u043B\u0449\u0438\u043D\u0430 \u0441\u0442\u0435\u043A\u043B\u0430"_q,
				u"glass thickness rim border depth"_q,
				[](int v) { return QString::number(v) + u"%"_q; });
			AddGlassSlider(
				builder,
				u"glass_refraction"_q,
				35,
				0,
				100,
				u"Edge Refraction"_q,
				u"\u041F\u0440\u0435\u043B\u043E\u043C\u043B\u0435\u043D\u0438\u0435 \u043F\u043E \u043A\u0440\u0430\u044F\u043C"_q,
				u"glass refraction edge lens"_q,
				[](int v) { return QString::number(v) + u"%"_q; });
			AddGlassSlider(
				builder,
				u"glass_index"_q,
				15,
				10,
				25,
				u"Refractive Index (IOR)"_q,
				u"\u041A\u043E\u044D\u0444\u0444\u0438\u0446\u0438\u0435\u043D\u0442 \u043F\u0440\u0435\u043B\u043E\u043C\u043B\u0435\u043D\u0438\u044F (IOR)"_q,
				u"glass index ior refraction"_q,
				[](int v) { return QString::number(v / 10.0, 'f', 1); });
			AddGlassSlider(
				builder,
				u"glass_dispersion"_q,
				25,
				0,
				100,
				u"Chromatic Dispersion"_q,
				u"\u0425\u0440\u043E\u043C\u0430\u0442\u0438\u0447\u0435\u0441\u043A\u0430\u044F \u0434\u0438\u0441\u043F\u0435\u0440\u0441\u0438\u044F"_q,
				u"glass dispersion chromatic prism"_q,
				[](int v) { return QString::number(v) + u"%"_q; });
			AddGlassSlider(
				builder,
				u"glass_rim"_q,
				45,
				0,
				100,
				u"Specular Rim & Border"_q,
				u"\u0421\u0432\u0435\u0447\u0435\u043D\u0438\u0435 \u0433\u0440\u0430\u043D\u0438 \u0438 \u0440\u0430\u043C\u043A\u0430"_q,
				u"glass rim border edge highlight"_q,
				[](int v) { return QString::number(v) + u"%"_q; },
				[](int v) { Config().setBool(u"glass_messages_stroke"_q, v > 0); });
			AddGlassSlider(
				builder,
				u"glass_highlight"_q,
				40,
				0,
				100,
				u"Surface Specular Sheen"_q,
				u"\u0411\u043B\u0438\u043A \u043F\u043E\u0432\u0435\u0440\u0445\u043D\u043E\u0441\u0442\u0438"_q,
				u"glass highlight sheen glare specular"_q,
				[](int v) { return QString::number(v) + u"%"_q; });
			AddGlassSlider(
				builder,
				u"glass_shadow"_q,
				30,
				0,
				100,
				u"Drop Shadow"_q,
				u"\u041C\u044F\u0433\u043A\u0430\u044F \u0442\u0435\u043D\u044C"_q,
				u"glass shadow depth elevation"_q,
				[](int v) { return QString::number(v) + u"%"_q; });
			AddGlassSlider(
				builder,
				u"glass_vibrancy"_q,
				50,
				0,
				100,
				u"Backdrop Vibrancy"_q,
				u"\u041D\u0430\u0441\u044B\u0449\u0435\u043D\u043D\u043E\u0441\u0442\u044C \u0444\u043E\u043D\u0430 (Vibrancy)"_q,
				u"glass vibrancy saturation backdrop"_q,
				[](int v) { return QString::number(v) + u"%"_q; });
			AddGlassSlider(
				builder,
				u"glass_tint_amount"_q,
				15,
				0,
				80,
				u"Tint Overlay Strength"_q,
				u"\u0421\u0438\u043B\u0430 \u043E\u0442\u0442\u0435\u043D\u043A\u0430 (Tint)"_q,
				u"glass tint overlay strength color"_q,
				[](int v) { return QString::number(v) + u"%"_q; });
		});

	AddCardSection(
		builder,
		Localized(
			u"Glass Tint Color"_q,
			u"\u041E\u0442\u0442\u0435\u043D\u043E\u043A \u0441\u0442\u0435\u043A\u043B\u0430 (Tint)"_q),
		[&] {
			AddTintSwatchRow(builder);
		});

	AddCardSection(
		builder,
		Localized(
			u"Surfaces"_q,
			u"\u041F\u043E\u0432\u0435\u0440\u0445\u043D\u043E\u0441\u0442\u0438"_q),
		[&] {
			AddGlassToggle(
				builder,
				u"glass_headers"_q,
				true,
				u"Chat Headers & Info Bars"_q,
				u"\u0428\u0430\u043F\u043A\u0438 \u0447\u0430\u0442\u043E\u0432 \u0438 \u0438\u043D\u0444\u043E-\u043F\u0430\u043D\u0435\u043B\u0438"_q,
				st::menuIconChats,
				kM3RoyalBlue,
				u"glass headers top bar info"_q);
			AddGlassToggle(
				builder,
				u"glass_main_header"_q,
				true,
				u"Main Chat List Header"_q,
				u"\u0413\u043B\u0430\u0432\u043D\u0430\u044F \u0448\u0430\u043F\u043A\u0430 \u0441\u043F\u0438\u0441\u043A\u0430 \u0447\u0430\u0442\u043E\u0432"_q,
				st::menuIconChats,
				kM3SkyBlue,
				u"glass main header dialogs title"_q);
			AddGlassToggle(
				builder,
				u"glass_dialogs"_q,
				true,
				u"Chat List & Sidebar"_q,
				u"\u0421\u043F\u0438\u0441\u043E\u043A \u0447\u0430\u0442\u043E\u0432 \u0438 \u0431\u043E\u043A\u043E\u0432\u0430\u044F \u043F\u0430\u043D\u0435\u043B\u044C"_q,
				st::menuIconReorder,
				kM3Cyan,
				u"glass dialogs sidebar chat list"_q);
			AddGlassToggle(
				builder,
				u"glass_folders"_q,
				true,
				u"Folder Chips & Tabs"_q,
				u"\u0427\u0438\u043F\u0441\u044B \u0438 \u0432\u043A\u043B\u0430\u0434\u043A\u0438 \u043F\u0430\u043F\u043E\u043A"_q,
				st::menuIconTagFilter,
				kM3Green,
				u"glass folders chips tabs"_q);
			AddGlassToggle(
				builder,
				u"glass_sheets"_q,
				true,
				u"Bottom Sheets & Dialogs"_q,
				u"\u041C\u043E\u0434\u0430\u043B\u044C\u043D\u044B\u0435 \u043B\u0438\u0441\u0442\u044B \u0438 \u043E\u043A\u043D\u0430"_q,
				st::menuIconShowAll,
				kM3Purple,
				u"glass sheets dialogs modals layers"_q);
			AddGlassToggle(
				builder,
				u"glass_header_buttons"_q,
				true,
				u"Header Action Buttons"_q,
				u"\u041A\u043D\u043E\u043F\u043A\u0438 \u0432 \u0448\u0430\u043F\u043A\u0430\u0445"_q,
				st::menuIconInfo,
				kM3Slate,
				u"glass header buttons actions"_q);
			AddGlassToggle(
				builder,
				u"glass_messages"_q,
				false,
				u"Chat Message Bubbles"_q,
				u"\u041F\u0443\u0437\u044B\u0440\u0438 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0439 \u0432 \u0447\u0430\u0442\u0430\u0445"_q,
				st::menuIconChatBubble,
				kM3Amber,
				u"glass messages bubbles chat"_q);
			AddGlassToggle(
				builder,
				u"glass_message_menu"_q,
				true,
				u"Message Context Menu"_q,
				u"\u041C\u0435\u043D\u044E \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0439"_q,
				st::menuIconSelect,
				kM3Orange,
				u"glass message menu context"_q);
			AddGlassToggle(
				builder,
				u"glass_player"_q,
				true,
				u"Music Player & Mini Player"_q,
				u"\u041C\u0443\u0437\u044B\u043A\u0430\u043B\u044C\u043D\u044B\u0439 \u043F\u043B\u0435\u0435\u0440 \u0438 \u043C\u0438\u043D\u0438-\u043F\u043B\u0435\u0435\u0440"_q,
				st::menuIconSoundOn,
				kM3Green,
				u"glass player music mini"_q);
			AddGlassToggle(
				builder,
				u"glass_controls"_q,
				true,
				u"Compose Pill & MD3 Controls"_q,
				u"\u041F\u043E\u043B\u0435 \u0432\u0432\u043E\u0434\u0430 \u0438 \u044D\u043B\u0435\u043C\u0435\u043D\u0442\u044B MD3"_q,
				st::menuIconCustomize,
				kM3Coral,
				u"glass controls compose input pill md3"_q);
			AddGlassToggle(
				builder,
				u"glass_menus"_q,
				true,
				u"Popup & Context Menus"_q,
				u"\u041A\u043E\u043D\u0442\u0435\u043A\u0441\u0442\u043D\u044B\u0435 \u0438 \u0432\u0441\u043F\u043B\u044B\u0432\u0430\u044E\u0449\u0438\u0435 \u043C\u0435\u043D\u044E"_q,
				st::menuIconSettings,
				kM3Slate,
				u"glass menus popup context"_q);
			AddGlassToggle(
				builder,
				u"glass_fab"_q,
				true,
				u"Floating Action Button (FAB)"_q,
				u"\u041F\u043B\u0430\u0432\u0430\u044E\u0449\u0430\u044F \u043A\u043D\u043E\u043F\u043A\u0430 (FAB)"_q,
				st::menuIconEdit,
				kM3Crimson,
				u"glass fab floating button"_q);
		});

	AddCardSection(
		builder,
		Localized(
			u"Message Bubbles"_q,
			u"\u041F\u0443\u0437\u044B\u0440\u0438 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0439"_q),
		[&] {
			AddGlassSlider(
				builder,
				u"glass_messages_opacity"_q,
				65,
				10,
				95,
				u"Bubble Opacity"_q,
				u"\u041F\u0440\u043E\u0437\u0440\u0430\u0447\u043D\u043E\u0441\u0442\u044C \u043F\u0443\u0437\u044B\u0440\u0435\u0439"_q,
				u"glass messages bubble opacity alpha"_q,
				[](int v) { return QString::number(v) + u"%"_q; });
			AddGlassToggle(
				builder,
				u"glass_messages_stroke"_q,
				true,
				u"Bubble Glass Stroke"_q,
				u"\u041E\u0431\u0432\u043E\u0434\u043A\u0430 \u0441\u0442\u0435\u043A\u043B\u044F\u043D\u043D\u044B\u0445 \u043F\u0443\u0437\u044B\u0440\u0435\u0439"_q,
				st::menuIconCustomize,
				kM3Cyan,
				u"glass messages bubble stroke border"_q,
				false);
			AddGlassSlider(
				builder,
				u"glass_messages_refraction"_q,
				35,
				0,
				100,
				u"Bubble Refraction"_q,
				u"\u041F\u0440\u0435\u043B\u043E\u043C\u043B\u0435\u043D\u0438\u0435 \u043F\u0443\u0437\u044B\u0440\u0435\u0439"_q,
				u"glass messages bubble refraction"_q,
				[](int v) { return QString::number(v) + u"%"_q; });
			AddGlassSlider(
				builder,
				u"glass_messages_stroke_width"_q,
				10,
				0,
				30,
				u"Bubble Stroke Width"_q,
				u"\u0422\u043E\u043B\u0449\u0438\u043D\u0430 \u043E\u0431\u0432\u043E\u0434\u043A\u0438 \u043F\u0443\u0437\u044B\u0440\u0435\u0439"_q,
				u"glass messages bubble stroke width border"_q,
				[](int v) { return QString::number(v / 10.0, 'f', 1) + u" px"_q; });

			RegisterGlassSearch(
				u"exd/custom_message_bubble_bg"_q,
				u"Custom Bubble Background Image"_q,
				u"\u0421\u0432\u043E\u0451 \u0438\u0437\u043E\u0431\u0440\u0430\u0436\u0435\u043D\u0438\u0435 \u0444\u043E\u043D\u0430 \u043F\u0443\u0437\u044B\u0440\u0435\u0439"_q,
				u"custom message bubble background image wallpaper picker"_q);
			builder.addButton({
				.id = u"exd/custom_message_bubble_bg"_q,
				.title = Localized(
					u"Custom Bubble Background"_q,
					u"\u0424\u043E\u043D \u043F\u0443\u0437\u044B\u0440\u0435\u0439 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0439"_q),
				.icon = M3Icon(&st::menuIconPhoto, kM3Orange),
				.label = StringValue(u"custom_message_bubble_bg"_q) | rpl::map([](const QString &path) {
					return path.isEmpty()
						? LocalizedNow(u"None"_q, u"\u041D\u0435\u0442"_q)
						: QFileInfo(path).fileName();
				}),
				.onClick = [=] {
					FileDialog::GetOpenPath(
						Core::App().getFileDialogParent(),
						LocalizedNow(
							u"Choose Bubble Background Image"_q,
							u"\u0412\u044B\u0431\u0435\u0440\u0438\u0442\u0435 \u0444\u043E\u043D \u043F\u0443\u0437\u044B\u0440\u0435\u0439"_q),
						u"Images (*.png *.jpg *.jpeg *.webp *.bmp)"_q,
						[](FileDialog::OpenResult &&result) {
							if (result.paths.isEmpty()) {
								return;
							}
							Config().setString(
								u"custom_message_bubble_bg"_q,
								result.paths.front());
							Exd::Md3::RepaintAll();
						});
				},
				.keywords = { u"bubble"_q, u"background"_q, u"image"_q, u"custom"_q },
			});
			builder.addButton({
				.id = u"exd/custom_message_bubble_bg_clear"_q,
				.title = Localized(
					u"Clear Bubble Background"_q,
					u"\u0421\u0431\u0440\u043E\u0441\u0438\u0442\u044C \u0444\u043E\u043D \u043F\u0443\u0437\u044B\u0440\u0435\u0439"_q),
				.icon = M3Icon(&st::menuIconDelete, kM3Coral),
				.onClick = [] {
					Config().setString(u"custom_message_bubble_bg"_q, QString());
					Exd::Md3::RepaintAll();
				},
				.keywords = { u"clear"_q, u"reset"_q, u"bubble"_q, u"background"_q },
				.shown = StringValue(u"custom_message_bubble_bg"_q) | rpl::map([](const QString &path) {
					return !path.isEmpty();
				}),
			});
		});

	AddCardSection(
		builder,
		Localized(
			u"Actions"_q,
			u"\u0414\u0435\u0439\u0441\u0442\u0432\u0438\u044F"_q),
		[&] {
			RegisterGlassSearch(
				u"exd/glass_reset"_q,
				u"Reset Liquid Glass"_q,
				u"\u0421\u0431\u0440\u043E\u0441\u0438\u0442\u044C Liquid Glass"_q,
				u"glass reset default"_q);
			builder.addButton({
				.id = u"exd/glass_reset"_q,
				.title = Localized(
					u"Reset Liquid Glass Settings"_q,
					u"\u0421\u0431\u0440\u043E\u0441\u0438\u0442\u044C \u043D\u0430\u0441\u0442\u0440\u043E\u0439\u043A\u0438 Liquid Glass"_q),
				.icon = M3Icon(&st::menuIconRestore, kM3Coral),
				.onClick = [=] {
					const auto applyReset = [] {
						auto &cfg = Config();
						cfg.setBool(u"glass_enabled"_q, false);
						cfg.setInt(u"glass_opacity"_q, 65);
						cfg.setInt(u"glass_messages_opacity"_q, 65);
						cfg.setInt(u"glass_blur"_q, 16);
						cfg.setInt(u"glass_thickness"_q, 50);
						cfg.setInt(u"glass_refraction"_q, 35);
						cfg.setInt(u"glass_index"_q, 15);
						cfg.setInt(u"glass_dispersion"_q, 25);
						cfg.setInt(u"glass_rim"_q, 45);
						cfg.setBool(u"glass_messages_stroke"_q, true);
						cfg.setInt(u"glass_messages_refraction"_q, 35);
						cfg.setInt(u"glass_messages_stroke_width"_q, 10);
						cfg.setString(u"custom_message_bubble_bg"_q, QString());
						cfg.setInt(u"glass_highlight"_q, 40);
						cfg.setInt(u"glass_shadow"_q, 30);
						cfg.setInt(u"glass_vibrancy"_q, 50);
						cfg.setString(u"glass_tint_color"_q, QString());
						cfg.setInt(u"glass_tint_amount"_q, 15);
						cfg.setInt(u"glass_preview_look"_q, 0);
						cfg.setInt(u"glass_outline_style"_q, 0);
						cfg.setBool(u"glass_messages"_q, false);
						cfg.setBool(u"glass_message_menu"_q, true);
						cfg.setBool(u"glass_player"_q, true);
						cfg.setBool(u"glass_headers"_q, true);
						cfg.setBool(u"glass_main_header"_q, true);
						cfg.setBool(u"glass_dialogs"_q, true);
						cfg.setBool(u"glass_folders"_q, true);
						cfg.setBool(u"glass_sheets"_q, true);
						cfg.setBool(u"glass_header_buttons"_q, true);
						cfg.setBool(u"glass_controls"_q, true);
						cfg.setBool(u"glass_menus"_q, true);
						cfg.setBool(u"glass_fab"_q, true);
						Exd::Md3::SyncUiStylePresetKey();
						Exd::Md3::RepaintAll();
					};
					if (controller) {
						controller->show(Ui::MakeConfirmBox({
							.text = Localized(
								u"Reset all Liquid Glass parameters to defaults?"_q,
								u"\u0421\u0431\u0440\u043E\u0441\u0438\u0442\u044C \u0432\u0441\u0435 \u043F\u0430\u0440\u0430\u043C\u0435\u0442\u0440\u044B Liquid Glass \u043A \u0437\u043D\u0430\u0447\u0435\u043D\u0438\u044F\u043C \u043F\u043E \u0443\u043C\u043E\u043B\u0447\u0430\u043D\u0438\u044E?"_q),
							.confirmed = [=](Fn<void()> close) {
								applyReset();
								close();
							},
							.confirmText = Localized(u"Reset"_q, u"\u0421\u0431\u0440\u043E\u0441\u0438\u0442\u044C"_q),
						}));
					} else {
						applyReset();
					}
				},
				.keywords = { u"glass"_q, u"reset"_q, u"default"_q },
			});
		});
}

} // namespace Settings::ExdUi
