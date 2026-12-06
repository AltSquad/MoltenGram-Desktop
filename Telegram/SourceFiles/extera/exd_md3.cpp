#include "ui/widgets/scroll_area.h"
#include "extera/exd_md3.h"

#include "core/application.h"
#include "extera/extera_ai_chat.h"
#include "extera/extera_feed.h"
#include "extera/extera_full_player.h"
#include "extera/extera_pdf_viewer.h"
#include "window/window_controller.h"
#include "core/core_settings.h"
#include "extera/extera_config.h"
#include "lang/lang_instance.h"
#include "lang/lang_keys.h"
#include "settings/settings_common.h"
#include "ui/boxes/confirm_box.h"
#include "ui/effects/animation_value.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/style/style_core.h"
#include "ui/style/style_core_font.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/padding_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_dialogs.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"

#include <QtGui/QLinearGradient>
#include <QtGui/QPainterPath>
#include <QtGui/QRadialGradient>
#include <QtWidgets/QApplication>
#include <cmath>
#include <algorithm>
#include <utility>
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/menu/menu.h"
#include "styles/style_menu_icons.h"
#include "styles/style_widgets.h"

namespace Extera::Md3 {
namespace {

constexpr auto kGoogleSans = "Google Sans";

struct PreviewState {
	bool enabled = true;
	bool grouped = true;
	bool rounded = true;
	bool floating = true;
};

[[nodiscard]] PreviewState ReadState() {
	return {
		.enabled = Enabled(),
		.grouped = Bool(u"md3_grouped"_q),
		.rounded = Bool(u"md3_rounded_selection"_q),
		.floating = Bool(u"md3_floating_field"_q),
	};
}

[[nodiscard]] QColor Mix(QColor a, QColor b, float64 amount) {
	return QColor(
		int(a.red() + (b.red() - a.red()) * amount),
		int(a.green() + (b.green() - a.green()) * amount),
		int(a.blue() + (b.blue() - a.blue()) * amount));
}

void RequestRestart(not_null<Window::SessionController*> controller) {
	controller->show(Ui::MakeConfirmBox({
		.text = tr::lng_exd_md3_restart(),
		.confirmed = [] {
			Config::Instance().saveNow();
			Core::Restart();
		},
		.confirmText = tr::lng_extera_restart(),
	}));
}

void RepaintAll() {
	for (const auto widget : QApplication::topLevelWidgets()) {
		widget->update();
	}
}

void PaintBar(QPainter &p, QRectF rect, const QColor &color) {
	p.setBrush(color);
	p.drawRoundedRect(rect, rect.height() / 2., rect.height() / 2.);
}

} // namespace

double ShapeRadius(ShapeScale scale) {
	switch (scale) {
	case ShapeScale::None: return kShapeRadiusNone;
	case ShapeScale::ExtraSmall: return kShapeRadiusExtraSmall;
	case ShapeScale::Small: return kShapeRadiusSmall;
	case ShapeScale::Medium: return kShapeRadiusMedium;
	case ShapeScale::Large: return kShapeRadiusLarge;
	case ShapeScale::ExtraLarge: return kShapeRadiusExtraLarge;
	case ShapeScale::Full: return kShapeRadiusFull;
	}
	return kShapeRadiusNone;
}

QPainterPath SquirclePath(
		const QRectF &rect,
		double radius,
		double smoothing) {
	QPainterPath path;
	if (rect.isEmpty()) {
		return path;
	}
	const auto w = rect.width();
	const auto h = rect.height();
	const auto maxR = std::min(w, h) * 0.5;
	const auto r = std::clamp(radius, 0., maxR);
	if (r <= 0.001) {
		path.addRect(rect);
		return path;
	}
	const auto s = std::clamp(smoothing, 0., 1.);
	const auto d = std::min(maxR, r * (1. + 0.28 * s));
	const auto kCircleK = (4. / 3.) * (std::sqrt(2.) - 1.);
	const auto handle = std::min(d, kCircleK * r * (1. + 0.55 * s));

	const auto left = rect.left();
	const auto top = rect.top();
	const auto right = rect.right();
	const auto bottom = rect.bottom();

	path.moveTo(left + d, top);
	path.lineTo(right - d, top);
	path.cubicTo(right - d + handle, top, right, top + d - handle, right, top + d);

	path.lineTo(right, bottom - d);
	path.cubicTo(right, bottom - d + handle, right - d + handle, bottom, right - d, bottom);

	path.lineTo(left + d, bottom);
	path.cubicTo(left + d - handle, bottom, left, bottom - d + handle, left, bottom - d);

	path.lineTo(left, top + d);
	path.cubicTo(left, top + d - handle, left + d - handle, top, left + d, top);

	path.closeSubpath();
	return path;
}

void PaintSquircle(
		QPainter &p,
		const QRectF &rect,
		const QBrush &brush,
		double radius,
		double smoothing) {
	auto hq = PainterHighQualityEnabler(p);
	p.setPen(Qt::NoPen);
	p.fillPath(SquirclePath(rect, radius, smoothing), brush);
}

namespace {
static double SrgbToLinear(double val) {
	return (val <= 0.04045)
		? (val / 12.92)
		: std::pow((val + 0.055) / 1.055, 2.4);
}
} // namespace

double RelativeLuminance(const QColor &color) {
	const auto r = SrgbToLinear(color.redF());
	const auto g = SrgbToLinear(color.greenF());
	const auto b = SrgbToLinear(color.blueF());
	return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

double ContrastRatio(const QColor &c1, const QColor &c2) {
	auto l1 = RelativeLuminance(c1);
	auto l2 = RelativeLuminance(c2);
	if (l1 < l2) {
		std::swap(l1, l2);
	}
	return (l1 + 0.05) / (l2 + 0.05);
}

bool MeetsWcagAaBody(const QColor &text, const QColor &bg) {
	return ContrastRatio(text, bg) >= 4.5;
}

bool MeetsWcagAaLarge(const QColor &text, const QColor &bg) {
	return ContrastRatio(text, bg) >= 3.0;
}

static QColor EnsureWcagAaInternal(const QColor &text, const QColor &bg, double targetRatio) {
	if (ContrastRatio(text, bg) >= targetRatio) {
		return text;
	}
	const auto bgLum = RelativeLuminance(bg);
	const auto lighten = (bgLum < 0.5);
	auto r = text.red();
	auto g = text.green();
	auto b = text.blue();
	for (auto step = 0; step < 50; ++step) {
		if (ContrastRatio(QColor(r, g, b), bg) >= targetRatio) {
			return QColor(r, g, b);
		}
		if (lighten) {
			r = std::min(255, int(r * 1.05 + 2));
			g = std::min(255, int(g * 1.05 + 2));
			b = std::min(255, int(b * 1.05 + 2));
			if (r == 255 && g == 255 && b == 255) break;
		} else {
			r = std::max(0, int(r * 0.95 - 2));
			g = std::max(0, int(g * 0.95 - 2));
			b = std::max(0, int(b * 0.95 - 2));
			if (r == 0 && g == 0 && b == 0) break;
		}
	}
	return lighten ? QColor(255, 255, 255) : QColor(0, 0, 0);
}

QColor EnsureWcagAaBody(const QColor &text, const QColor &bg) {
	return EnsureWcagAaInternal(text, bg, 4.5);
}

QColor EnsureWcagAaLarge(const QColor &text, const QColor &bg) {
	return EnsureWcagAaInternal(text, bg, 3.0);
}

SurfaceTokens ComputeSurfaceTokens(
		bool dark,
		const QColor &bg,
		const QColor &fg,
		const QColor &accent) {
	SurfaceTokens tokens;
	tokens.surface = bg;
	tokens.primary = accent;
	tokens.onPrimary = (RelativeLuminance(accent) > 0.4)
		? QColor(0, 0, 0)
		: QColor(255, 255, 255);

	if (dark) {
		tokens.surfaceDim = Mix(bg, QColor(0, 0, 0), 0.15);
		tokens.surfaceBright = Mix(bg, fg, 0.10);
		tokens.surfaceContainerLowest = Mix(bg, QColor(0, 0, 0), 0.20);
		tokens.surfaceContainerLow = Mix(bg, fg, 0.04);
		tokens.surfaceContainer = Mix(bg, fg, 0.08);
		tokens.surfaceContainerHigh = Mix(bg, fg, 0.12);
		tokens.surfaceContainerHighest = Mix(bg, fg, 0.16);

		tokens.onSurface = EnsureWcagAaBody(Mix(fg, QColor(255, 255, 255), 0.10), tokens.surfaceContainer);
		tokens.onSurfaceVariant = EnsureWcagAaBody(Mix(fg, bg, 0.30), tokens.surfaceContainerHighest);
		tokens.outline = Mix(fg, bg, 0.45);
		tokens.outlineVariant = Mix(fg, bg, 0.70);

		tokens.primaryContainer = Mix(bg, accent, 0.25);
		tokens.onPrimaryContainer = EnsureWcagAaBody(Mix(accent, QColor(255, 255, 255), 0.40), tokens.primaryContainer);
		tokens.secondaryContainer = Mix(bg, fg, 0.15);
		tokens.onSecondaryContainer = EnsureWcagAaBody(tokens.onSurface, tokens.secondaryContainer);
	} else {
		tokens.surfaceDim = Mix(bg, fg, 0.05);
		tokens.surfaceBright = QColor(255, 255, 255);
		tokens.surfaceContainerLowest = QColor(255, 255, 255);
		tokens.surfaceContainerLow = Mix(bg, fg, 0.03);
		tokens.surfaceContainer = Mix(bg, fg, 0.06);
		tokens.surfaceContainerHigh = Mix(bg, fg, 0.09);
		tokens.surfaceContainerHighest = Mix(bg, fg, 0.12);

		tokens.onSurface = EnsureWcagAaBody(fg, tokens.surfaceContainer);
		tokens.onSurfaceVariant = EnsureWcagAaBody(Mix(fg, bg, 0.35), tokens.surfaceContainerHighest);
		tokens.outline = Mix(fg, bg, 0.50);
		tokens.outlineVariant = Mix(fg, bg, 0.80);

		tokens.primaryContainer = Mix(bg, accent, 0.15);
		tokens.onPrimaryContainer = EnsureWcagAaBody(Mix(accent, QColor(0, 0, 0), 0.30), tokens.primaryContainer);
		tokens.secondaryContainer = Mix(bg, fg, 0.10);
		tokens.onSecondaryContainer = EnsureWcagAaBody(tokens.onSurface, tokens.secondaryContainer);
	}
	return tokens;
}

SurfaceTokens CurrentSurfaceTokens() {
	const auto bg = st::windowBg->c;
	const auto fg = st::windowFg->c;
	const auto accent = st::windowBgActive->c;
	const auto dark = (RelativeLuminance(bg) < 0.35);
	auto tokens = ComputeSurfaceTokens(dark, bg, fg, accent);
	if (MonetDynamic()) {
		auto seed = accent;
		const auto hex = MonetColor();
		if (!hex.isEmpty()) {
			const auto custom = QColor(hex);
			if (custom.isValid()) {
				seed = custom;
			}
		}
		const auto palette = ComputeMonetPalette(seed, MonetPalette(), dark);
		tokens.primary = palette.primary;
		tokens.onPrimary = palette.onPrimary;
		tokens.primaryContainer = palette.primaryContainer;
		tokens.onPrimaryContainer = palette.onPrimaryContainer;
		tokens.outline = palette.outline;
		if (MonetPalette() != int(MonetPaletteStyle::FollowTheme)) {
			tokens.surface = palette.surface;
			tokens.surfaceContainer = palette.surfaceContainer;
			tokens.surfaceContainerHigh = palette.surfaceContainerHigh;
			tokens.surfaceContainerLow = Mix(bg, palette.surfaceContainer, 0.5);
			tokens.surfaceContainerHighest = Mix(
				palette.surfaceContainerHigh,
				fg,
				dark ? 0.05 : 0.04);
			tokens.onSurface = EnsureWcagAaBody(fg, tokens.surfaceContainer);
			tokens.onSurfaceVariant = EnsureWcagAaBody(
				Mix(fg, bg, 0.30),
				tokens.surfaceContainerHighest);
			tokens.onPrimaryContainer = EnsureWcagAaBody(
				palette.onPrimaryContainer,
				tokens.primaryContainer);
		}
	}
	return tokens;
}

int MonetPalette() {
	const auto val = Config::Instance().valueOf(u"md3_monet_palette"_q);
	const auto p = val.isUndefined() ? -1 : val.toInt(-1);
	return (p >= -1 && p <= 8) ? p : -1;
}

void SetMonetPalette(int style) {
	const auto clamped = (style >= -1 && style <= 8) ? style : -1;
	Config::Instance().setInt(u"md3_monet_palette"_q, clamped);
}

std::vector<int> MonetPaletteStyles() {
	return { -1, 0, 1, 2, 3, 4, 5, 6, 7, 8 };
}

QString MonetPaletteName(int style, bool isRu) {
	switch (MonetPaletteStyle(style)) {
	case MonetPaletteStyle::FollowTheme:
		return isRu ? u"Как в теме"_q : u"Follow Theme"_q;
	case MonetPaletteStyle::TonalSpot:
		return isRu ? u"Тональный (Tonal Spot)"_q : u"Tonal Spot"_q;
	case MonetPaletteStyle::Neutral:
		return isRu ? u"Нейтральный"_q : u"Neutral"_q;
	case MonetPaletteStyle::Vibrant:
		return isRu ? u"Яркий (Vibrant)"_q : u"Vibrant"_q;
	case MonetPaletteStyle::Expressive:
		return isRu ? u"Выразительный (Expressive)"_q : u"Expressive"_q;
	case MonetPaletteStyle::Rainbow:
		return isRu ? u"Радуга (Rainbow)"_q : u"Rainbow"_q;
	case MonetPaletteStyle::FruitSalad:
		return isRu ? u"Фруктовый (Fruit Salad)"_q : u"Fruit Salad"_q;
	case MonetPaletteStyle::Monochrome:
		return isRu ? u"Монохромный"_q : u"Monochrome"_q;
	case MonetPaletteStyle::Fidelity:
		return isRu ? u"Точный (Fidelity)"_q : u"Fidelity"_q;
	case MonetPaletteStyle::Content:
		return isRu ? u"Контентный (Content)"_q : u"Content"_q;
	}
	return isRu ? u"Как в теме"_q : u"Follow Theme"_q;
}

namespace {

[[nodiscard]] QColor HslColor(
		float hueDeg,
		float sat,
		float light,
		int alpha = 255) {
	while (hueDeg < 0.f) {
		hueDeg += 360.f;
	}
	while (hueDeg >= 360.f) {
		hueDeg -= 360.f;
	}
	return QColor::fromHslF(
		std::clamp(hueDeg / 360.f, 0.f, 0.9999f),
		std::clamp(sat, 0.f, 1.f),
		std::clamp(light, 0.f, 1.f),
		std::clamp(alpha / 255.f, 0.f, 1.f));
}

[[nodiscard]] int ClampedConfigInt(const QString &key, int def, int lo, int hi) {
	const auto val = Config::Instance().valueOf(key);
	const auto n = val.isUndefined() ? def : val.toInt(def);
	return std::clamp(n, lo, hi);
}

[[nodiscard]] bool ConfigBoolDef(const QString &key, bool def) {
	const auto val = Config::Instance().valueOf(key);
	return val.isUndefined() ? def : val.toBool(def);
}

} // namespace

MonetPaletteColors ComputeMonetPalette(
		QColor seed,
		int style,
		bool dark) {
	if (!seed.isValid()) {
		seed = QColor(0x5B, 0x8F, 0xF9);
	}
	auto hue = float(seed.hslHueF());
	auto sat = float(seed.hslSaturationF());
	auto light = float(seed.lightnessF());
	if (hue < 0.f) {
		hue = 215.f / 360.f;
		sat = 0.55f;
	}
	const auto h = hue * 360.f;
	float pH = h, sH = h, tH = h + 60.f;
	float pS = sat, sS = sat * 0.45f, tS = sat * 0.65f, surfS = 0.06f;

	switch (MonetPaletteStyle(style)) {
	case MonetPaletteStyle::FollowTheme:
		pH = h; sH = h; tH = h + 40.f;
		pS = std::clamp(sat, 0.2f, 0.9f);
		sS = pS * 0.4f;
		tS = pS * 0.6f;
		surfS = dark ? 0.08f : 0.05f;
		break;
	case MonetPaletteStyle::TonalSpot:
		pH = h; sH = h; tH = h + 60.f;
		pS = 0.62f; sS = 0.28f; tS = 0.45f; surfS = 0.07f;
		break;
	case MonetPaletteStyle::Neutral:
		pH = h; sH = h; tH = h + 25.f;
		pS = 0.24f; sS = 0.14f; tS = 0.20f; surfS = 0.03f;
		break;
	case MonetPaletteStyle::Vibrant:
		pH = h; sH = h + 15.f; tH = h + 40.f;
		pS = 0.88f; sS = 0.48f; tS = 0.68f; surfS = 0.11f;
		break;
	case MonetPaletteStyle::Expressive:
		pH = h + 18.f; sH = h + 48.f; tH = h - 60.f;
		pS = 0.72f; sS = 0.36f; tS = 0.60f; surfS = 0.10f;
		break;
	case MonetPaletteStyle::Rainbow:
		pH = h; sH = h + 115.f; tH = h + 230.f;
		pS = 0.75f; sS = 0.42f; tS = 0.56f; surfS = 0.04f;
		break;
	case MonetPaletteStyle::FruitSalad:
		pH = h - 50.f; sH = h + 12.f; tH = h;
		pS = 0.78f; sS = 0.40f; tS = 0.64f; surfS = 0.09f;
		break;
	case MonetPaletteStyle::Monochrome:
		pS = 0.f; sS = 0.f; tS = 0.f; surfS = 0.f;
		break;
	case MonetPaletteStyle::Fidelity:
		pH = h; sH = h; tH = h + 35.f;
		pS = sat; sS = sat * 0.55f; tS = sat * 0.70f;
		surfS = std::clamp(sat * 0.12f, 0.02f, 0.14f);
		break;
	case MonetPaletteStyle::Content:
		pH = h; sH = h; tH = h + 50.f;
		pS = std::clamp(sat * 0.92f, 0.05f, 0.92f);
		sS = pS * 0.50f; tS = pS * 0.65f;
		surfS = std::clamp(sat * 0.14f, 0.03f, 0.15f);
		break;
	}

	MonetPaletteColors out;
	if (dark) {
		const auto pL = (MonetPaletteStyle(style) == MonetPaletteStyle::Fidelity
			|| MonetPaletteStyle(style) == MonetPaletteStyle::Content)
			? std::clamp(light, 0.58f, 0.80f)
			: 0.76f;
		out.primary = HslColor(pH, pS, pL);
		out.onPrimary = HslColor(pH, pS * 0.5f, 0.14f);
		out.primaryContainer = HslColor(pH, pS * 0.7f, 0.27f);
		out.onPrimaryContainer = HslColor(pH, pS * 0.85f, 0.90f);
		out.secondary = HslColor(sH, sS, 0.72f);
		out.tertiary = HslColor(tH, tS, 0.76f);
		out.surface = HslColor(pH, surfS, 0.08f);
		out.surfaceContainer = HslColor(pH, surfS * 1.15f, 0.13f);
		out.surfaceContainerHigh = HslColor(pH, surfS * 1.25f, 0.18f);
		out.outline = HslColor(pH, surfS * 1.5f, 0.50f);
	} else {
		const auto pL = (MonetPaletteStyle(style) == MonetPaletteStyle::Fidelity
			|| MonetPaletteStyle(style) == MonetPaletteStyle::Content)
			? std::clamp(light, 0.30f, 0.48f)
			: 0.42f;
		out.primary = HslColor(pH, pS, pL);
		out.onPrimary = QColor(255, 255, 255);
		out.primaryContainer = HslColor(pH, pS * 0.75f, 0.88f);
		out.onPrimaryContainer = HslColor(pH, pS * 0.8f, 0.15f);
		out.secondary = HslColor(sH, sS, 0.44f);
		out.tertiary = HslColor(tH, tS, 0.45f);
		out.surface = HslColor(pH, surfS, 0.97f);
		out.surfaceContainer = HslColor(pH, surfS * 1.1f, 0.93f);
		out.surfaceContainerHigh = HslColor(pH, surfS * 1.2f, 0.88f);
		out.outline = HslColor(pH, surfS * 1.4f, 0.52f);
	}
	return out;
}

LiquidGlassStyle CurrentLiquidGlassStyle() {
	LiquidGlassStyle s;
	s.enabled = ConfigBoolDef(u"glass_enabled"_q, false);
	s.opacity = ClampedConfigInt(u"glass_opacity"_q, 65, 10, 95);
	s.blur = ClampedConfigInt(u"glass_blur"_q, 16, 0, 40);
	s.refraction = ClampedConfigInt(u"glass_refraction"_q, 35, 0, 100);
	s.index = ClampedConfigInt(u"glass_index"_q, 15, 10, 25);
	s.dispersion = ClampedConfigInt(u"glass_dispersion"_q, 25, 0, 100);
	s.rim = ClampedConfigInt(u"glass_rim"_q, 45, 0, 100);
	s.highlight = ClampedConfigInt(u"glass_highlight"_q, 40, 0, 100);
	s.shadow = ClampedConfigInt(u"glass_shadow"_q, 30, 0, 100);
	s.vibrancy = ClampedConfigInt(u"glass_vibrancy"_q, 50, 0, 100);
	s.tintAmount = ClampedConfigInt(u"glass_tint_amount"_q, 15, 0, 80);
	const auto tintHex = String(u"glass_tint_color"_q);
	if (!tintHex.isEmpty()) {
		const auto parsed = QColor(tintHex);
		if (parsed.isValid()) {
			s.tint = parsed;
		}
	}
	if (!s.tint.isValid()) {
		s.tint = st::windowBgActive->c;
	}
	return s;
}

QImage BlurBackdrop(
		const QImage &source,
		int blurRadius,
		int vibrancyPct) {
	if (source.isNull()) {
		return QImage();
	}
	const auto radius = std::clamp(blurRadius, 0, 48);
	const auto vibrancy = std::clamp(vibrancyPct, 0, 100);
	auto img = source;
	if (vibrancy != 50) {
		auto adjusted = img.convertToFormat(QImage::Format_ARGB32);
		const auto delta = (vibrancy - 50) / 50.0;
		for (auto y = 0; y < adjusted.height(); ++y) {
			auto *line = reinterpret_cast<QRgb*>(adjusted.scanLine(y));
			for (auto x = 0; x < adjusted.width(); ++x) {
				auto c = QColor::fromRgba(line[x]);
				float h = 0.f, s = 0.f, l = 0.f, a = 1.f;
				c.getHslF(&h, &s, &l, &a);
				const auto newS = std::clamp(
					s * float(1.0 + delta * 0.55),
					0.f,
					1.f);
				c.setHslF(h, newS, l, a);
				line[x] = c.rgba();
			}
		}
		img = adjusted;
	}
	if (radius <= 0) {
		return img;
	}
	const auto origSize = img.size();
	const auto factor = std::clamp(1.0 / (1.0 + radius / 5.5), 0.06, 1.0);
	const auto smallW = std::max(4, int(std::round(origSize.width() * factor)));
	const auto smallH = std::max(4, int(std::round(origSize.height() * factor)));
	auto small = img.scaled(
		smallW,
		smallH,
		Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation);
	// Second soft pass blends blockiness cleanly.
	const auto halfW = std::max(4, smallW * 3 / 4);
	const auto halfH = std::max(4, smallH * 3 / 4);
	small = small.scaled(halfW, halfH, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
		.scaled(smallW, smallH, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
	return small.scaled(
		origSize,
		Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation);
}

void PaintLiquidGlass(
		QPainter &p,
		const QRectF &rect,
		float64 radius,
		const LiquidGlassStyle &style,
		const QImage *backdrop,
		QRect backdropRegion) {
	if (rect.width() <= 1. || rect.height() <= 1.) {
		return;
	}
	p.save();
	p.setRenderHint(QPainter::Antialiasing, true);
	const auto clampedRadius = std::min(
		radius,
		std::min(rect.width(), rect.height()) / 2.);
	auto path = QPainterPath();
	path.addRoundedRect(rect, clampedRadius, clampedRadius);

	if (style.shadow > 0) {
		const auto shadowK = style.shadow / 100.;
		for (auto i = 3; i >= 1; --i) {
			const auto spread = i * 2.2;
			auto shadowPath = QPainterPath();
			shadowPath.addRoundedRect(
				rect.adjusted(-spread, -spread + 1.5, spread, spread + 2.5),
				clampedRadius + spread,
				clampedRadius + spread);
			auto sc = QColor(0, 0, 0);
			sc.setAlphaF(0.055 * shadowK * (4 - i) / 3.);
			p.fillPath(shadowPath, sc);
		}
	}

	p.setClipPath(path);

	const auto hasBackdrop = backdrop && !backdrop->isNull()
		&& !backdropRegion.isEmpty();
	if (hasBackdrop) {
		const auto refrZoom = (style.refraction / 100.)
			* ((style.index - 10) / 15.) * 0.14;
		auto src = QRectF(backdropRegion);
		if (refrZoom > 0.001) {
			const auto dx = src.width() * refrZoom * 0.5;
			const auto dy = src.height() * refrZoom * 0.5;
			src.adjust(dx, dy, -dx, -dy);
		}
		p.drawImage(rect, *backdrop, src);
	}

	const auto dark = (RelativeLuminance(st::windowBg->c) < 0.35);
	auto baseColor = st::windowBg->c;
	baseColor.setAlphaF(std::clamp(
		(style.opacity / 100.) * (hasBackdrop ? 0.52 : 0.88),
		0.08,
		0.96));
	p.fillPath(path, baseColor);

	if (style.tintAmount > 0 && style.tint.isValid()) {
		auto tintColor = style.tint;
		tintColor.setAlphaF((style.tintAmount / 100.) * 0.58);
		p.fillPath(path, tintColor);
	}

	if (style.refraction > 0) {
		const auto refrK = style.refraction / 100.;
		const auto band = std::max(2.0, std::min(rect.width(), rect.height()) * 0.08);
		QLinearGradient refrGrad(rect.topLeft(), rect.bottomRight());
		auto edgeLight = dark ? QColor(255, 255, 255) : QColor(255, 255, 255);
		edgeLight.setAlphaF(0.24 * refrK);
		auto edgeClear = edgeLight;
		edgeClear.setAlphaF(0.0);
		auto bottomRefr = style.tint.isValid() ? style.tint : QColor(255, 255, 255);
		bottomRefr.setAlphaF(0.18 * refrK);
		refrGrad.setColorAt(0.0, edgeLight);
		refrGrad.setColorAt(0.28, edgeClear);
		refrGrad.setColorAt(0.75, edgeClear);
		refrGrad.setColorAt(1.0, bottomRefr);
		p.setPen(QPen(QBrush(refrGrad), band));
		p.setBrush(Qt::NoBrush);
		p.drawPath(path);
	}

	if (style.dispersion > 0) {
		const auto dispK = style.dispersion / 100.;
		const auto offset = 0.8 + dispK * 1.4;
		auto warm = QColor(255, 110, 110);
		warm.setAlphaF(0.16 * dispK);
		p.setPen(QPen(warm, 1.4));
		p.setBrush(Qt::NoBrush);
		p.drawRoundedRect(
			rect.adjusted(offset, offset * 0.6, -offset * 0.4, -offset * 0.4),
			clampedRadius,
			clampedRadius);
		auto cool = QColor(90, 225, 245);
		cool.setAlphaF(0.16 * dispK);
		p.setPen(QPen(cool, 1.4));
		p.drawRoundedRect(
			rect.adjusted(-offset * 0.4, -offset * 0.4, -offset, -offset * 0.6),
			clampedRadius,
			clampedRadius);
	}

	if (style.highlight > 0) {
		const auto hlK = style.highlight / 100.;
		QLinearGradient sheen(rect.topLeft(), QPointF(rect.left(), rect.bottom()));
		auto topWhite = QColor(255, 255, 255);
		topWhite.setAlphaF((dark ? 0.22 : 0.45) * hlK);
		auto midWhite = QColor(255, 255, 255);
		midWhite.setAlphaF((dark ? 0.04 : 0.10) * hlK);
		auto zero = QColor(255, 255, 255, 0);
		sheen.setColorAt(0.0, topWhite);
		sheen.setColorAt(0.35, midWhite);
		sheen.setColorAt(0.65, zero);
		p.fillPath(path, sheen);
	}

	p.setClipping(false);
	if (style.rim > 0) {
		const auto rimK = style.rim / 100.;
		QLinearGradient rimGrad(rect.topLeft(), rect.bottomRight());
		auto c1 = QColor(255, 255, 255);
		c1.setAlphaF((dark ? 0.45 : 0.72) * rimK);
		auto c2 = QColor(255, 255, 255);
		c2.setAlphaF((dark ? 0.10 : 0.22) * rimK);
		auto c3 = style.tint.isValid() ? style.tint : QColor(255, 255, 255);
		c3.setAlphaF((dark ? 0.30 : 0.45) * rimK);
		rimGrad.setColorAt(0.0, c1);
		rimGrad.setColorAt(0.5, c2);
		rimGrad.setColorAt(1.0, c3);
		p.setPen(QPen(QBrush(rimGrad), style::ConvertScaleExact(1.2)));
		p.setBrush(Qt::NoBrush);
		p.drawPath(path);
	}
	p.restore();
}

QColor SurfaceContainerLowest() { return CurrentSurfaceTokens().surfaceContainerLowest; }
QColor SurfaceContainerLow() { return CurrentSurfaceTokens().surfaceContainerLow; }
QColor SurfaceContainerDefault() { return CurrentSurfaceTokens().surfaceContainer; }
QColor SurfaceContainerHigh() { return CurrentSurfaceTokens().surfaceContainerHigh; }
QColor SurfaceContainerHighest() { return CurrentSurfaceTokens().surfaceContainerHighest; }

double StateLayerOpacity(StateLayer state, bool expressive) {
	switch (state) {
	case StateLayer::Hover: return 0.08;
	case StateLayer::Focus: return 0.10;
	case StateLayer::Pressed: return expressive ? 0.12 : 0.10;
	case StateLayer::Dragged: return 0.16;
	}
	return 0.;
}

QColor StateLayerColor(const QColor &contentColor, StateLayer state, bool expressive) {
	auto c = contentColor;
	c.setAlphaF(StateLayerOpacity(state, expressive));
	return c;
}

void PaintStateLayer(
		QPainter &p,
		const QRectF &rect,
		const QColor &contentColor,
		StateLayer state,
		double radius,
		bool expressive) {
	auto hq = PainterHighQualityEnabler(p);
	p.setPen(Qt::NoPen);
	p.setBrush(StateLayerColor(contentColor, state, expressive));
	if (radius <= 0.) {
		p.drawRect(rect);
	} else {
		p.drawRoundedRect(rect, radius, radius);
	}
}

SwitchSpec GetSwitchSpec() {
	return SwitchSpec{};
}

SliderSpec GetSliderSpec(bool expressive) {
	SliderSpec spec;
	return spec;
}

ProgressBarSpec GetProgressBarSpec(bool expressive) {
	ProgressBarSpec spec;
	return spec;
}

void PaintSwitch(
		QPainter &p,
		const QRectF &rect,
		bool checked,
		bool hovered,
		bool pressed,
		const SurfaceTokens &tokens) {
	auto hq = PainterHighQualityEnabler(p);
	const auto spec = GetSwitchSpec();
	const auto r = QRectF(rect.topLeft(), QSizeF(spec.trackWidth, spec.trackHeight));
	const auto radius = spec.trackRadius;

	if (checked) {
		p.setPen(Qt::NoPen);
		p.setBrush(tokens.primary);
		p.drawRoundedRect(r, radius, radius);
	} else {
		p.setPen(QPen(tokens.outline, 2.));
		p.setBrush(tokens.surfaceContainerHighest);
		p.drawRoundedRect(r.adjusted(1., 1., -1., -1.), radius - 1., radius - 1.);
	}

	const auto thumbSize = pressed
		? spec.thumbPressedSize
		: (checked ? spec.thumbSelectedSize : spec.thumbUnselectedSize);
	const auto trackInner = spec.trackWidth - thumbSize - 8.;
	const auto thumbX = checked ? (r.left() + 4. + trackInner) : (r.left() + 4.);
	const auto thumbY = r.top() + (spec.trackHeight - thumbSize) / 2.;
	const auto thumbRect = QRectF(thumbX, thumbY, thumbSize, thumbSize);

	p.setPen(Qt::NoPen);
	p.setBrush(checked ? tokens.onPrimary : tokens.outline);
	p.drawEllipse(thumbRect);

	if (ConfigBoolDef(u"glass_enabled"_q, false)
		&& ConfigBoolDef(u"glass_controls"_q, true)) {
		QLinearGradient rim(r.topLeft(), r.bottomRight());
		rim.setColorAt(0., QColor(255, 255, 255, 110));
		rim.setColorAt(1., QColor(255, 255, 255, 25));
		p.setPen(QPen(QBrush(rim), 1.2));
		p.setBrush(Qt::NoBrush);
		p.drawRoundedRect(r.adjusted(0.6, 0.6, -0.6, -0.6), radius, radius);
		p.setPen(QPen(QColor(255, 255, 255, 130), 1.));
		p.drawEllipse(thumbRect.adjusted(0.6, 0.6, -0.6, -0.6));
	}

	if (hovered) {
		PaintStateLayer(
			p,
			thumbRect.adjusted(-6., -6., 6., 6.),
			checked ? tokens.primary : tokens.onSurface,
			StateLayer::Hover,
			(thumbSize + 12.) / 2.);
	}
}

void PaintSlider(
		QPainter &p,
		const QRectF &rect,
		double progress,
		bool hovered,
		bool pressed,
		bool expressive,
		const SurfaceTokens &tokens) {
	auto hq = PainterHighQualityEnabler(p);
	const auto spec = GetSliderSpec(expressive);
	const auto trackH = expressive ? spec.trackHeightExpressive : spec.trackHeightStandard;
	const auto cy = rect.center().y();
	const auto trackRect = QRectF(rect.left(), cy - trackH / 2., rect.width(), trackH);
	const auto clampedProg = std::clamp(progress, 0., 1.);
	const auto activeW = trackRect.width() * clampedProg;
	const auto activeRect = QRectF(trackRect.left(), trackRect.top(), activeW, trackH);
	const auto inactiveLeft = activeRect.right() + (expressive ? spec.stopIndicatorGap : 0.);
	const auto inactiveW = std::max(0., trackRect.right() - inactiveLeft);
	const auto inactiveRect = QRectF(inactiveLeft, trackRect.top(), inactiveW, trackH);

	p.setPen(Qt::NoPen);
	p.setBrush(tokens.primary);
	p.drawRoundedRect(activeRect, trackH / 2., trackH / 2.);

	if (inactiveW > 0.) {
		p.setBrush(tokens.surfaceContainerHighest);
		p.drawRoundedRect(inactiveRect, trackH / 2., trackH / 2.);
	}

	if (expressive) {
		const auto thumbW = spec.thumbWidthExpressive;
		const auto thumbH = spec.thumbHeightExpressive;
		const auto thumbRect = QRectF(activeRect.right() - thumbW / 2., cy - thumbH / 2., thumbW, thumbH);
		p.setBrush(tokens.onPrimary);
		p.drawRoundedRect(thumbRect, thumbW / 2., thumbW / 2.);
		if (ConfigBoolDef(u"glass_enabled"_q, false)
			&& ConfigBoolDef(u"glass_controls"_q, true)) {
			p.setPen(QPen(QColor(255, 255, 255, 140), 1.1));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(thumbRect, thumbW / 2., thumbW / 2.);
		}
	} else {
		const auto thumbR = spec.thumbRadiusStandard;
		const auto thumbRect = QRectF(activeRect.right() - thumbR, cy - thumbR, thumbR * 2., thumbR * 2.);
		p.setBrush(tokens.primary);
		p.drawEllipse(thumbRect);
		if (ConfigBoolDef(u"glass_enabled"_q, false)
			&& ConfigBoolDef(u"glass_controls"_q, true)) {
			p.setPen(QPen(QColor(255, 255, 255, 140), 1.1));
			p.setBrush(Qt::NoBrush);
			p.drawEllipse(thumbRect);
		}
	}
}

void PaintLinearProgressBar(
		QPainter &p,
		const QRectF &rect,
		double progress,
		bool expressive,
		const SurfaceTokens &tokens) {
	auto hq = PainterHighQualityEnabler(p);
	const auto spec = GetProgressBarSpec(expressive);
	const auto trackH = expressive ? spec.trackHeightExpressive : spec.trackHeightStandard;
	const auto cy = rect.center().y();
	const auto trackRect = QRectF(rect.left(), cy - trackH / 2., rect.width(), trackH);
	const auto clampedProg = std::clamp(progress, 0., 1.);

	p.setPen(Qt::NoPen);
	p.setBrush(tokens.surfaceContainerHighest);
	p.drawRoundedRect(trackRect, trackH / 2., trackH / 2.);

	const auto activeW = trackRect.width() * clampedProg;
	if (activeW > 0.) {
		p.setBrush(tokens.primary);
		p.drawRoundedRect(QRectF(trackRect.left(), trackRect.top(), activeW, trackH), trackH / 2., trackH / 2.);
	}

	if (clampedProg < 0.98) {
		const auto dotSize = spec.stopIndicatorSize;
		p.setBrush(tokens.primary);
		p.drawEllipse(QRectF(trackRect.right() - dotSize - 2., cy - dotSize / 2., dotSize, dotSize));
	}
}

void PaintCircularProgressIndicator(
		QPainter &p,
		const QRectF &rect,
		double progress,
		double penWidth,
		const SurfaceTokens &tokens) {
	auto hq = PainterHighQualityEnabler(p);
	const auto r = rect.adjusted(penWidth / 2., penWidth / 2., -penWidth / 2., -penWidth / 2.);
	QPen trackPen(tokens.surfaceContainerHighest, penWidth, Qt::SolidLine, Qt::RoundCap);
	p.setBrush(Qt::NoBrush);
	p.setPen(trackPen);
	p.drawEllipse(r);

	QPen activePen(tokens.primary, penWidth, Qt::SolidLine, Qt::RoundCap);
	p.setPen(activePen);
	const auto spanAngle = int(std::clamp(progress, 0., 1.) * 360. * 16.);
	p.drawArc(r, 90 * 16, -spanAngle);
}

namespace {

void PaintPreview(QPainter &p, QRect rect, const PreviewState &state) {
	auto hq = PainterHighQualityEnabler(p);
	p.setPen(Qt::NoPen);
	const auto md3 = state.enabled;
	const auto tokens = CurrentSurfaceTokens();
	const auto outer = md3 ? ShapeRadius(ShapeScale::Large) : 6.;
	const auto frame = md3 ? tokens.surfaceContainerLowest : Mix(st::windowBg->c, st::windowFg->c, 0.03);
	const auto card = md3 ? tokens.surfaceContainerHigh : Mix(st::windowBg->c, st::windowFg->c, 0.09);
	const auto bg = md3 ? tokens.surfaceContainer : st::windowBg->c;
	const auto fg = tokens.onSurface;
	const auto sub = tokens.onSurfaceVariant;

	p.setBrush(frame);
	if (md3) {
		PaintSquircle(p, QRectF(rect), frame, outer, 0.65);
	} else {
		p.drawRoundedRect(rect, outer, outer);
	}

	const auto pad = 12;
	const auto inner = rect.marginsRemoved({ pad, pad, pad, pad });
	const auto listWidth = inner.width() * 4 / 10;
	const auto list = QRect(inner.x(), inner.y(), listWidth, inner.height());
	const auto chat = QRect(
		list.x() + list.width() + pad,
		inner.y(),
		inner.width() - listWidth - pad,
		inner.height());

	const auto containerRadius = md3 ? ShapeRadius(ShapeScale::Medium) : 3.;
	if (md3) {
		PaintSquircle(p, QRectF(list), bg, containerRadius, 0.65);
		PaintSquircle(p, QRectF(chat), bg, containerRadius, 0.65);
	} else {
		p.setBrush(bg);
		p.drawRoundedRect(list, containerRadius, containerRadius);
		p.drawRoundedRect(chat, containerRadius, containerRadius);
	}

	const auto rowHeight = list.height() / 4;
	const auto colors = std::array<QColor, 4>{
		QColor(0xF4, 0x8F, 0xB1),
		QColor(0x81, 0xC7, 0x84),
		QColor(0x64, 0xB5, 0xF6),
		QColor(0xFF, 0xB7, 0x4D),
	};
	for (auto i = 0; i != 4; ++i) {
		const auto row = QRect(
			list.x(),
			list.y() + i * rowHeight,
			list.width(),
			rowHeight);
		const auto active = (i == 1);
		if (active) {
			if (md3 && state.rounded) {
				const auto activeRect = QRectF(row).marginsRemoved({ 4., 2., 4., 2. });
				PaintSquircle(p, activeRect, tokens.primaryContainer, ShapeRadius(ShapeScale::Medium), 0.65);
			} else {
				p.setBrush(st::dialogsBgActive->c);
				p.drawRect(row);
			}
		}
		const auto size = rowHeight - 12;
		const auto avatarRect = QRectF(
			row.x() + 8,
			row.y() + (rowHeight - size) / 2,
			size,
			size);
		if (md3) {
			PaintSquircle(p, avatarRect, colors[i], size * 0.35, 0.70);
		} else {
			p.setBrush(colors[i]);
			p.drawEllipse(avatarRect);
		}
		const auto textLeft = row.x() + 16 + size;
		const auto textWidth = row.width() - (textLeft - row.x()) - 10;
		PaintBar(p, QRectF(
			textLeft,
			row.y() + rowHeight * 0.3,
			textWidth * 0.7,
			6), active ? tokens.onPrimaryContainer : fg);
		PaintBar(p, QRectF(
			textLeft,
			row.y() + rowHeight * 0.58,
			textWidth,
			5), active ? tokens.onPrimaryContainer : sub);
	}

	const auto groupLeft = chat.x() + 10;
	const auto groupWidth = chat.width() - 20;
	const auto groupTop = chat.y() + 10;
	const auto itemHeight = 26;
	for (auto i = 0; i != 3; ++i) {
		const auto item = QRectF(
			groupLeft,
			groupTop + i * itemHeight,
			groupWidth,
			itemHeight);
		if (md3 && state.grouped) {
			const auto shape = item.marginsRemoved({
				0.,
				(i > 0) ? 1. : 0.,
				0.,
				(i < 2) ? 1. : 0. });
			const auto big = ShapeRadius(ShapeScale::Medium);
			const auto small = ShapeRadius(ShapeScale::ExtraSmall);
			const auto topR = (i == 0) ? big : small;
			const auto bottomR = (i == 2) ? big : small;
			auto path = QPainterPath();
			path.moveTo(shape.left() + topR, shape.top());
			path.lineTo(shape.right() - topR, shape.top());
			path.quadTo(shape.right(), shape.top(), shape.right(), shape.top() + topR);
			path.lineTo(shape.right(), shape.bottom() - bottomR);
			path.quadTo(shape.right(), shape.bottom(), shape.right() - bottomR, shape.bottom());
			path.lineTo(shape.left() + bottomR, shape.bottom());
			path.quadTo(shape.left(), shape.bottom(), shape.left(), shape.bottom() - bottomR);
			path.lineTo(shape.left(), shape.top() + topR);
			path.quadTo(shape.left(), shape.top(), shape.left() + topR, shape.top());
			p.fillPath(path, card);
		} else if (i > 0) {
			p.setBrush(tokens.outlineVariant);
			p.drawRect(QRectF(item.left(), item.top(), item.width(), 1));
		}
		PaintBar(p, QRectF(
			item.left() + 12,
			item.top() + itemHeight / 2. - 3,
			item.width() * 0.45,
			6), fg);
		p.setBrush(md3 ? tokens.primary : sub);
		const auto toggle = QRectF(
			item.right() - 34,
			item.top() + itemHeight / 2. - 7,
			24,
			14);
		p.drawRoundedRect(toggle, 7., 7.);
	}

	const auto fieldHeight = 30.;
	const auto fieldTop = chat.bottom() - fieldHeight - 8.;
	const auto sendSize = fieldHeight;
	if (md3 && state.floating) {
		const auto field = QRectF(
			chat.x() + 8,
			fieldTop,
			chat.width() - 24 - sendSize,
			fieldHeight);
		PaintSquircle(p, field, card, fieldHeight / 2, 0.65);
		PaintSquircle(p, QRectF(field.right() + 8, fieldTop, sendSize, sendSize), tokens.primary, sendSize / 2, 0.65);
		PaintBar(p, QRectF(field.left() + 14, fieldTop + 12, field.width() * 0.4, 6), sub);
	} else {
		p.setBrush(card);
		const auto bar = QRectF(
			chat.x(),
			fieldTop - 4,
			chat.width(),
			chat.bottom() - fieldTop + 5);
		p.drawRect(bar);
		PaintBar(p, QRectF(bar.left() + 14, fieldTop + 12, bar.width() * 0.4, 6), sub);
	}
}

not_null<Ui::SettingsButton*> AddOption(
		not_null<Ui::VerticalLayout*> container,
		rpl::producer<QString> title,
		const QString &key,
		Fn<void(bool)> changed) {
	const auto button = container->add(object_ptr<Ui::SettingsButton>(
		container,
		std::move(title),
		st::settingsButtonNoIcon));
	button->setAllowTextLines();
	button->toggleOn(rpl::single(Bool(key)));
	button->toggledChanges(
	) | rpl::filter([=](bool value) {
		return value != Bool(key);
	}) | rpl::on_next([=](bool value) {
		Config::Instance().setBool(key, value);
		changed(value);
	}, button->lifetime());
	return button;
}

} // namespace

void ApplyBeforeStyles() {
	const auto on = Enabled();
	style::SetMd3(on, on ? 1 : 0, false);
	style::SetMd3Grouped(on && Bool(u"md3_grouped"_q));
	style::SetMd3Icons(Bool(u"md3_icons"_q));
	Ui::SetSmoothScroll(Bool(u"smooth_scroll"_q));
	static auto smoothLifetime = rpl::lifetime();
	if (!smoothLifetime) {
		Config::Instance().boolChanges(
			u"smooth_scroll"_q
		) | rpl::on_next([](bool enabled) {
			Ui::SetSmoothScroll(enabled);
		}, smoothLifetime);
	}
	style::SetMd3Floating(on && Bool(u"md3_floating_field"_q));
	anim::SetExpressive(on && Bool(u"md3_expressive"_q));
	if (on
		&& Bool(u"md3_google_sans"_q)
		&& Core::App().settings().customFontFamily().isEmpty()) {
		style::SetCustomFont(QString::fromLatin1(kGoogleSans));
	}
}

bool Enabled() {
	return Bool(u"md3"_q);
}

bool RoundedSelection() {
	return Enabled() && Bool(u"md3_rounded_selection"_q);
}

bool FloatingField() {
	return Enabled() && Bool(u"md3_floating_field"_q);
}

bool Expressive() {
	return Enabled() && Bool(u"md3_expressive"_q);
}

bool DrawerCorners() {
	return Enabled() && Bool(u"md3_drawer_corners"_q);
}

bool ProgressBars() {
	return Enabled() && Bool(u"md3_progress"_q);
}

bool MonetDynamic() {
	return Bool(u"md3_monet_dynamic"_q);
}

QString MonetColor() {
	return String(u"md3_monet_color"_q);
}

const std::vector<MonetPreset> &MonetPresets() {
	static const auto presets = std::vector<MonetPreset>{
		{ u"Pixel Coral"_q, QColor(0xFF, 0x84, 0x5E) },
		{ u"Material Orange"_q, QColor(0xFE, 0xBB, 0x5B) },
		{ u"Material Violet"_q, QColor(0xB6, 0x94, 0xF9) },
		{ u"Material Green"_q, QColor(0x9A, 0xD1, 0x64) },
		{ u"Material Cyan"_q, QColor(0x5B, 0xCB, 0xE3) },
		{ u"Material Blue"_q, QColor(0x5C, 0xAF, 0xFA) },
		{ u"Material Pink"_q, QColor(0xFF, 0x8A, 0xAC) },
		{ u"Molten Flame"_q, QColor(0xE9, 0x59, 0x33) },
		{ u"Deep Ocean"_q, QColor(0x3B, 0x78, 0xE7) },
		{ u"Forest Jade"_q, QColor(0x2E, 0x7D, 0x32) },
		{ u"Lavender Mist"_q, QColor(0x9C, 0x7A, 0x97) },
		{ u"Monochrome"_q, QColor(0x75, 0x75, 0x75) },
	};
	return presets;
}

void SetMonetColor(const QString &hex) {
	Config::Instance().setString(u"md3_monet_color"_q, hex);
	Config::Instance().setBool(u"md3_monet_dynamic"_q, true);
	RepaintAll();
}

void ShowMonetColorBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
		box->setTitle(tr::lng_exd_monet_color());
		const auto boxW = std::max(st::boxWideWidth, style::ConvertScale(560));
		box->setWidth(boxW);

		const auto container = box->verticalLayout();
		const auto &presets = MonetPresets();
		const auto count = int(presets.size());
		const auto currentHex = MonetColor().toUpper();

		const auto selected = box->lifetime().make_state<rpl::variable<QString>>(currentHex);
		const auto paletteVar = box->lifetime().make_state<rpl::variable<int>>(MonetPalette());

		// Live Monet palette tone preview strip.
		const auto strip = container->add(
			object_ptr<Ui::FixedHeightWidget>(container, style::ConvertScale(56)),
			style::margins(style::ConvertScale(16), style::ConvertScale(8), style::ConvertScale(16), style::ConvertScale(4)));
		strip->paintRequest() | rpl::on_next([=] {
			auto p = QPainter(strip);
			auto hq = PainterHighQualityEnabler(p);
			const auto hex = selected->current();
			auto seed = st::windowBgActive->c;
			if (!hex.isEmpty()) {
				const auto c = QColor(hex);
				if (c.isValid()) {
					seed = c;
				}
			}
			const auto dark = (RelativeLuminance(st::windowBg->c) < 0.35);
			const auto pal = ComputeMonetPalette(seed, paletteVar->current(), dark);
			const std::pair<QString, QColor> tones[] = {
				{ isRu ? u"Основной"_q : u"Primary"_q, pal.primary },
				{ isRu ? u"Контейнер"_q : u"Container"_q, pal.primaryContainer },
				{ isRu ? u"Вторичный"_q : u"Secondary"_q, pal.secondary },
				{ isRu ? u"Акцент 3"_q : u"Tertiary"_q, pal.tertiary },
				{ isRu ? u"Фон"_q : u"Surface"_q, pal.surfaceContainerHigh },
			};
			const auto n = int(std::size(tones));
			const auto gap = style::ConvertScale(6);
			const auto w = std::max(1, (strip->width() - (n - 1) * gap) / n);
			for (auto i = 0; i != n; ++i) {
				const auto r = QRect(i * (w + gap), 0, w, strip->height());
				p.setPen(QPen(pal.outline, 1.));
				p.setBrush(tones[i].second);
				p.drawRoundedRect(r, style::ConvertScale(10), style::ConvertScale(10));
				const auto textColor = (RelativeLuminance(tones[i].second) > 0.42)
					? QColor(20, 20, 20)
					: QColor(245, 245, 245);
				p.setPen(textColor);
				p.setFont(st::normalFont);
				p.drawText(r.adjusted(4, 0, -4, 0), Qt::AlignCenter, tones[i].first);
			}
		}, strip->lifetime());

		rpl::merge(
			selected->changes() | rpl::to_empty,
			paletteVar->changes() | rpl::to_empty
		) | rpl::on_next([=] {
			strip->update();
		}, strip->lifetime());

		constexpr auto kCols = 4;
		const auto kRows = (count + kCols - 1) / kCols;
		const auto cellH = style::ConvertScale(88);
		const auto gap = style::ConvertScale(8);
		const auto padX = style::ConvertScale(16);
		const auto padY = style::ConvertScale(10);
		const auto cellW = (boxW - padX * 2 - (kCols - 1) * gap) / kCols;

		const auto grid = container->add(object_ptr<Ui::RpWidget>(container));
		const auto totalH = padY * 2 + kRows * cellH + (kRows - 1) * gap;
		grid->resize(boxW, totalH);
		grid->setMinimumHeight(totalH);

		for (auto i = 0; i < count; ++i) {
			const auto row = i / kCols;
			const auto col = i % kCols;
			const auto btn = Ui::CreateChild<Ui::AbstractButton>(grid);
			btn->setGeometry(
				padX + col * (cellW + gap),
				padY + row * (cellH + gap),
				cellW,
				cellH);
			const auto &preset = presets[i];
			const auto hex = preset.color.name().toUpper();

			btn->paintRequest() | rpl::on_next([=] {
				auto p = QPainter(btn);
				auto hq = PainterHighQualityEnabler(p);
				const auto active = (selected->current() == hex);
				const auto r = QRectF(btn->rect()).adjusted(1., 1., -1., -1.);

				if (active) {
					auto fill = preset.color;
					fill.setAlphaF(0.2);
					p.setBrush(fill);
					p.setPen(QPen(preset.color, style::ConvertScale(2.)));
				} else {
					auto fill = st::windowFg->c;
					fill.setAlphaF(btn->isOver() ? 0.08 : 0.03);
					p.setBrush(fill);
					p.setPen(Qt::NoPen);
				}
				p.drawRoundedRect(r, style::ConvertScale(12.), style::ConvertScale(12.));

				const auto circleSize = style::ConvertScale(32.);
				const auto circleRect = QRectF(
					(btn->width() - circleSize) * 0.5,
					style::ConvertScale(10.),
					circleSize,
					circleSize);
				p.setPen(Qt::NoPen);
				p.setBrush(preset.color);
				p.drawEllipse(circleRect);

				p.setFont(st::normalFont);
				p.setPen(active ? preset.color : st::windowFg->c);
				const auto textRect = QRect(
					style::ConvertScale(4),
					int(circleRect.bottom()) + style::ConvertScale(5),
					btn->width() - style::ConvertScale(8),
					btn->height() - int(circleRect.bottom()) - style::ConvertScale(6));
				p.drawText(
					textRect,
					Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
					preset.name);
			}, btn->lifetime());

			selected->changes() | rpl::on_next([=] {
				btn->update();
			}, btn->lifetime());

			btn->setClickedCallback([=] {
				*selected = hex;
				SetMonetColor(hex);
			});
		}

		Ui::AddSubsectionTitle(
			container,
			rpl::single(isRu ? u"Стиль палитры Monet"_q : u"Monet Palette Style"_q));
		const auto palStyles = MonetPaletteStyles();
		const auto palRow = container->add(object_ptr<Ui::RpWidget>(container));
		const auto palCols = 2;
		const auto palRows = (int(palStyles.size()) + palCols - 1) / palCols;
		const auto palBtnH = style::ConvertScale(38);
		const auto palGap = style::ConvertScale(6);
		const auto palCellW = (boxW - padX * 2 - palGap) / palCols;
		const auto palTotalH = palRows * palBtnH + (palRows - 1) * palGap + style::ConvertScale(8);
		palRow->resize(boxW, palTotalH);
		palRow->setMinimumHeight(palTotalH);
		for (auto i = 0; i != int(palStyles.size()); ++i) {
			const auto styleId = palStyles[i];
			const auto r = i / palCols;
			const auto c = i % palCols;
			const auto chip = Ui::CreateChild<Ui::AbstractButton>(palRow);
			chip->setGeometry(
				padX + c * (palCellW + palGap),
				r * (palBtnH + palGap),
				palCellW,
				palBtnH);
			chip->paintRequest() | rpl::on_next([=] {
				auto p = QPainter(chip);
				auto hq = PainterHighQualityEnabler(p);
				const auto active = (paletteVar->current() == styleId);
				const auto accent = st::windowBgActive->c;
				auto bg = active ? accent : st::windowFg->c;
				bg.setAlphaF(active ? 0.18 : (chip->isOver() ? 0.08 : 0.04));
				p.setBrush(bg);
				p.setPen(active ? QPen(accent, style::ConvertScaleExact(1.6)) : Qt::NoPen);
				p.drawRoundedRect(
					QRectF(chip->rect()).adjusted(0.8, 0.8, -0.8, -0.8),
					style::ConvertScale(10.),
					style::ConvertScale(10.));

				const auto dark = (RelativeLuminance(st::windowBg->c) < 0.35);
				const auto seed = selected->current().isEmpty()
					? accent
					: (QColor(selected->current()).isValid()
						? QColor(selected->current())
						: accent);
				const auto previewPal = ComputeMonetPalette(seed, styleId, dark);
				const auto dot = style::ConvertScale(12);
				const auto dy = (chip->height() - dot) / 2;
				p.setPen(Qt::NoPen);
				p.setBrush(previewPal.primary);
				p.drawEllipse(style::ConvertScale(10), dy, dot, dot);
				p.setBrush(previewPal.tertiary);
				p.drawEllipse(style::ConvertScale(18), dy, dot, dot);

				p.setPen(active ? accent : st::windowFg->c);
				p.setFont(active ? st::semiboldFont : st::normalFont);
				const auto textLeft = style::ConvertScale(36);
				p.drawText(
					QRect(textLeft, 0, chip->width() - textLeft - style::ConvertScale(6), chip->height()),
					Qt::AlignLeft | Qt::AlignVCenter,
					MonetPaletteName(styleId, isRu));
			}, chip->lifetime());
			paletteVar->changes() | rpl::on_next([=] {
				chip->update();
			}, chip->lifetime());
			selected->changes() | rpl::on_next([=] {
				chip->update();
			}, chip->lifetime());
			chip->setClickedCallback([=] {
				*paletteVar = styleId;
				SetMonetPalette(styleId);
				if (!MonetDynamic()) {
					Config::Instance().setBool(u"md3_monet_dynamic"_q, true);
				}
				RepaintAll();
			});
		}

		Ui::AddSkip(container);
		const auto hexField = box->addRow(object_ptr<Ui::InputField>(
			box,
			st::defaultInputField,
			rpl::single(isRu ? u"Свой HEX цвет (напр. #5B8FF9)"_q : u"Custom HEX color (e.g. #5B8FF9)"_q),
			currentHex));
		hexField->setMaxLength(9);

		Ui::AddSkip(container);
		Ui::AddDividerText(
			container,
			tr::lng_exd_monet_color_about());

		box->addLeftButton(rpl::single(isRu ? u"Как в теме"_q : u"Follow Theme"_q), [=] {
			*selected = QString();
			*paletteVar = int(MonetPaletteStyle::FollowTheme);
			Config::Instance().setString(u"md3_monet_color"_q, QString());
			SetMonetPalette(int(MonetPaletteStyle::FollowTheme));
			Config::Instance().setBool(u"md3_monet_dynamic"_q, true);
			RepaintAll();
			box->closeBox();
		});

		box->addButton(rpl::single(isRu ? u"Применить"_q : u"Apply"_q), [=] {
			auto raw = hexField->getLastText().trimmed();
			if (!raw.isEmpty()) {
				if (!raw.startsWith(QChar('#'))) {
					raw.prepend(QChar('#'));
				}
				const auto c = QColor(raw);
				if (c.isValid()) {
					SetMonetColor(c.name().toUpper());
				}
			}
			box->closeBox();
		});
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowIconPacksBox(not_null<Window::SessionController*> controller) {
	const auto options = std::vector<QString>{
		tr::lng_exd_icon_pack_default(tr::now),
		tr::lng_exd_icon_pack_solar(tr::now),
		tr::lng_exd_icon_pack_remix(tr::now),
		tr::lng_exd_icon_pack_material(tr::now),
		tr::lng_exd_icon_pack_halloween(tr::now),
	};
	const auto current = Config::Instance().valueOf(u"icon_pack"_q).toInt(0);
	controller->show(Box([=](not_null<Ui::GenericBox*> choice) {
		choice->setWidth(std::max(st::boxWideWidth, style::ConvertScale(480)));
		SingleChoiceBox(choice, {
			.title = tr::lng_exd_icon_packs(),
			.options = options,
			.initialSelection = std::clamp(current, 0, int(options.size()) - 1),
			.callback = [=](int index) {
				Config::Instance().setInt(u"icon_pack"_q, index);
				Config::Instance().setBool(u"md3_icons"_q, index != 0);
				style::SetMd3Icons(index != 0);
				RepaintAll();
			},
		});
	}));
}

void ShowLiquidGlassBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
		box->setTitle(rpl::single(isRu ? u"Liquid Glass — Эффекты стекла"_q : u"Liquid Glass Effects"_q));
		const auto boxW = std::max(st::boxWideWidth, style::ConvertScale(540));
		box->setWidth(boxW);
		const auto content = box->verticalLayout();

		// Live interactive preview banner.
		Ui::AddSkip(content);
		const auto preview = content->add(
			object_ptr<Ui::FixedHeightWidget>(content, style::ConvertScale(148)),
			style::margins(style::ConvertScale(16), 0, style::ConvertScale(16), style::ConvertScale(6)));
		struct GlassPreviewCache {
			QImage rawBackdrop;
			QImage blurredBackdrop;
			int blur = -1;
			int vibrancy = -1;
			QSize size;
		};
		const auto cache = preview->lifetime().make_state<GlassPreviewCache>();
		preview->paintRequest() | rpl::on_next([=] {
			auto p = QPainter(preview);
			auto hq = PainterHighQualityEnabler(p);
			const auto w = preview->width();
			const auto h = preview->height();
			if (w <= 0 || h <= 0) {
				return;
			}
			const auto st = CurrentLiquidGlassStyle();
			if (cache->rawBackdrop.size() != QSize(w, h)) {
				cache->rawBackdrop = QImage(w, h, QImage::Format_ARGB32_Premultiplied);
				QPainter bp(&cache->rawBackdrop);
				bp.setRenderHint(QPainter::Antialiasing, true);
				QLinearGradient grad(0, 0, w, h);
				grad.setColorAt(0.0, QColor(0x3B, 0x82, 0xF6));
				grad.setColorAt(0.5, QColor(0x8B, 0x5C, 0xF6));
				grad.setColorAt(1.0, QColor(0xEC, 0x48, 0x99));
				bp.fillRect(0, 0, w, h, grad);
				bp.setPen(Qt::NoPen);
				bp.setBrush(QColor(0x34, 0xD3, 0x99, 200));
				bp.drawEllipse(QPointF(w * 0.22, h * 0.35), h * 0.34, h * 0.34);
				bp.setBrush(QColor(0xFB, 0xBF, 0x24, 210));
				bp.drawEllipse(QPointF(w * 0.78, h * 0.68), h * 0.36, h * 0.36);
				bp.setBrush(QColor(255, 255, 255, 90));
				bp.drawRoundedRect(QRectF(w * 0.42, h * 0.14, w * 0.24, h * 0.72), 18, 18);
				cache->blur = -1;
			}
			if (cache->blur != st.blur || cache->vibrancy != st.vibrancy || cache->size != QSize(w, h)) {
				cache->blurredBackdrop = BlurBackdrop(cache->rawBackdrop, st.blur, st.vibrancy);
				cache->blur = st.blur;
				cache->vibrancy = st.vibrancy;
				cache->size = QSize(w, h);
			}
			auto bgClip = QPainterPath();
			bgClip.addRoundedRect(QRectF(0, 0, w, h), style::ConvertScale(18), style::ConvertScale(18));
			p.setClipPath(bgClip);
			p.drawImage(0, 0, cache->rawBackdrop);

			const auto cardRect = QRectF(
				w * 0.10,
				h * 0.18,
				w * 0.80,
				h * 0.64);
			if (st.enabled) {
				PaintLiquidGlass(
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
				p.setPen(QPen(st::windowSubTextFg->c, 1.));
				p.drawRoundedRect(cardRect, style::ConvertScale(20), style::ConvertScale(20));
			}
			p.setClipping(false);
			p.setPen(st::windowFg->c);
			p.setFont(st::semiboldFont);
			p.drawText(
				cardRect.adjusted(16, 12, -16, -24),
				Qt::AlignLeft | Qt::AlignVCenter,
				isRu ? u"Эффект Liquid Glass (живое превью)"_q : u"Liquid Glass Live Preview"_q);
			p.setPen(st::windowSubTextFg->c);
			p.setFont(st::normalFont);
			p.drawText(
				cardRect.adjusted(16, 30, -16, -8),
				Qt::AlignLeft | Qt::AlignVCenter,
				isRu
					? QString(u"Прозрачность %1% • Размытие %2 • Преломление %3%"_q)
						.arg(st.opacity)
						.arg(st.blur)
						.arg(st.refraction)
					: QString(u"Opacity %1% • Blur %2 • Refraction %3%"_q)
						.arg(st.opacity)
						.arg(st.blur)
						.arg(st.refraction));
		}, preview->lifetime());

		Config::Instance().changes() | rpl::filter([](const QString &key) {
			return key.startsWith(u"glass_"_q);
		}) | rpl::on_next([=] {
			preview->update();
			RepaintAll();
		}, preview->lifetime());

		AddOption(
			content,
			rpl::single(isRu ? u"Включить Liquid Glass"_q : u"Enable Liquid Glass"_q),
			u"glass_enabled"_q,
			[=](bool) { preview->update(); });

		Ui::AddSubsectionTitle(
			content,
			rpl::single(isRu ? u"Оптические параметры"_q : u"Optical Properties"_q));

		const auto addIntSlider = [&](
				const QString &key,
				const QString &labelText,
				int minVal,
				int maxVal,
				Fn<QString(int)> fmt,
				Fn<void(int)> extraSync = nullptr) {
			const auto row = content->add(
				object_ptr<Ui::VerticalLayout>(content));
			auto sliderWithLabel = Settings::MakeSliderWithLabel(
				row,
				st::settingsScale,
				st::settingsScaleLabel,
				st::normalFont->spacew * 2,
				st::settingsScaleLabel.style.font->width(fmt(maxVal)),
				true);
			const auto titleLbl = row->add(
				object_ptr<Ui::FlatLabel>(
					row,
					rpl::single(labelText),
					st::defaultFlatLabel),
				QMargins(st::boxRowPadding.left(), style::ConvertScale(6), st::boxRowPadding.right(), 0));
			titleLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
			row->add(
				std::move(sliderWithLabel.widget),
				st::settingsBigScalePadding);
			const auto slider = sliderWithLabel.slider;
			const auto valLabel = sliderWithLabel.label;
			slider->setMaterialStyle(true);
			const auto steps = maxVal - minVal + 1;
			const auto cur = ClampedConfigInt(key, minVal, minVal, maxVal);
			valLabel->setText(fmt(cur));
			slider->setPseudoDiscrete(
				steps,
				[=](int idx) { return minVal + idx; },
				cur,
				[=](int v) {
					valLabel->setText(fmt(v));
					Config::Instance().setInt(key, v);
					if (extraSync) extraSync(v);
					preview->update();
				},
				[=](int v) {
					valLabel->setText(fmt(v));
					Config::Instance().setInt(key, v);
					if (extraSync) extraSync(v);
					preview->update();
				});
		};

		addIntSlider(
			u"glass_opacity"_q,
			isRu ? u"Прозрачность стекла"_q : u"Glass Opacity"_q,
			10,
			95,
			[](int v) { return QString::number(v) + u"%"_q; },
			[](int v) { Config::Instance().setInt(u"glass_messages_opacity"_q, v); });
		addIntSlider(
			u"glass_blur"_q,
			isRu ? u"Сила размытия фона"_q : u"Backdrop Blur Radius"_q,
			0,
			40,
			[](int v) { return QString::number(v) + u" px"_q; });
		addIntSlider(
			u"glass_refraction"_q,
			isRu ? u"Преломление по краям"_q : u"Edge Refraction"_q,
			0,
			100,
			[](int v) { return QString::number(v) + u"%"_q; });
		addIntSlider(
			u"glass_index"_q,
			isRu ? u"Коэффициент преломления (IOR)"_q : u"Refractive Index (IOR)"_q,
			10,
			25,
			[](int v) { return QString::number(v / 10.0, 'f', 1); });
		addIntSlider(
			u"glass_dispersion"_q,
			isRu ? u"Хроматическая дисперсия"_q : u"Chromatic Dispersion"_q,
			0,
			100,
			[](int v) { return QString::number(v) + u"%"_q; });
		addIntSlider(
			u"glass_rim"_q,
			isRu ? u"Свечение грани (Rim)"_q : u"Specular Rim Highlight"_q,
			0,
			100,
			[](int v) { return QString::number(v) + u"%"_q; },
			[](int v) { Config::Instance().setBool(u"glass_messages_stroke"_q, v > 0); });
		addIntSlider(
			u"glass_highlight"_q,
			isRu ? u"Блик поверхности"_q : u"Surface Specular Sheen"_q,
			0,
			100,
			[](int v) { return QString::number(v) + u"%"_q; });
		addIntSlider(
			u"glass_shadow"_q,
			isRu ? u"Мягкая тень"_q : u"Drop Shadow"_q,
			0,
			100,
			[](int v) { return QString::number(v) + u"%"_q; });
		addIntSlider(
			u"glass_vibrancy"_q,
			isRu ? u"Насыщенность фона (Vibrancy)"_q : u"Backdrop Vibrancy"_q,
			0,
			100,
			[](int v) { return QString::number(v) + u"%"_q; });
		addIntSlider(
			u"glass_tint_amount"_q,
			isRu ? u"Сила оттенка (Tint)"_q : u"Tint Overlay Strength"_q,
			0,
			80,
			[](int v) { return QString::number(v) + u"%"_q; });

		Ui::AddSkip(content);
		Ui::AddSubsectionTitle(
			content,
			rpl::single(isRu ? u"Оттенок стекла (Tint)"_q : u"Glass Tint Color"_q));
		const struct TintSwatch { QString label; QString hex; QColor color; } swatches[] = {
			{ isRu ? u"Тема"_q : u"Theme"_q, QString(), st::windowBgActive->c },
			{ isRu ? u"Лёд"_q : u"Ice"_q, u"#38BDF8"_q, QColor(0x38, 0xBD, 0xF8) },
			{ isRu ? u"Фиолет"_q : u"Violet"_q, u"#A78BFA"_q, QColor(0xA7, 0x8B, 0xFA) },
			{ isRu ? u"Мята"_q : u"Mint"_q, u"#34D399"_q, QColor(0x34, 0xD3, 0x99) },
			{ isRu ? u"Персик"_q : u"Peach"_q, u"#FB923C"_q, QColor(0xFB, 0x92, 0x3C) },
			{ isRu ? u"Роза"_q : u"Rose"_q, u"#FB7185"_q, QColor(0xFB, 0x71, 0x85) },
			{ isRu ? u"Белый"_q : u"Frost"_q, u"#FFFFFF"_q, QColor(0xFF, 0xFF, 0xFF) },
		};
		const auto tintRow = content->add(
			object_ptr<Ui::FixedHeightWidget>(content, style::ConvertScale(54)),
			style::margins(style::ConvertScale(16), style::ConvertScale(4), style::ConvertScale(16), style::ConvertScale(4)));
		const auto tintVar = box->lifetime().make_state<rpl::variable<QString>>(
			String(u"glass_tint_color"_q).toUpper());
		const auto sCount = int(std::size(swatches));
		const auto sGap = style::ConvertScale(6);
		const auto sW = (boxW - style::ConvertScale(32) - (sCount - 1) * sGap) / sCount;
		for (auto i = 0; i != sCount; ++i) {
			const auto sw = swatches[i];
			const auto b = Ui::CreateChild<Ui::AbstractButton>(tintRow);
			b->setGeometry(i * (sW + sGap), 0, sW, style::ConvertScale(52));
			b->paintRequest() | rpl::on_next([=] {
				auto p = QPainter(b);
				auto hq = PainterHighQualityEnabler(p);
				const auto active = (tintVar->current() == sw.hex.toUpper());
				auto bg = st::windowFg->c;
				bg.setAlphaF(active ? 0.14 : 0.04);
				p.setBrush(bg);
				p.setPen(active ? QPen(st::windowBgActive->c, 1.5) : Qt::NoPen);
				p.drawRoundedRect(QRectF(b->rect()).adjusted(0.8, 0.8, -0.8, -0.8), 10, 10);
				p.setPen(QPen(st::windowSubTextFg->c, 0.8));
				p.setBrush(sw.color);
				const auto d = style::ConvertScale(20);
				p.drawEllipse((b->width() - d) / 2, style::ConvertScale(6), d, d);
				p.setPen(st::windowFg->c);
				p.setFont(st::normalFont);
				p.drawText(
					QRect(2, style::ConvertScale(28), b->width() - 4, style::ConvertScale(20)),
					Qt::AlignCenter,
					sw.label);
			}, b->lifetime());
			tintVar->changes() | rpl::on_next([=] { b->update(); }, b->lifetime());
			b->setClickedCallback([=] {
				*tintVar = sw.hex.toUpper();
				Config::Instance().setString(u"glass_tint_color"_q, sw.hex);
				preview->update();
			});
		}

		Ui::AddSkip(content);
		Ui::AddSubsectionTitle(
			content,
			rpl::single(isRu ? u"Где применять Liquid Glass"_q : u"Where to Apply Liquid Glass"_q));
		AddOption(content, rpl::single(isRu ? u"Пузыри сообщений в чатах"_q : u"Chat Message Bubbles"_q), u"glass_messages"_q, [=](bool) { preview->update(); });
		AddOption(content, rpl::single(isRu ? u"Полноэкранный плеер и панели"_q : u"Full Music Player & Cards"_q), u"glass_player"_q, [=](bool) { preview->update(); });
		AddOption(content, rpl::single(isRu ? u"Меню и карточки настроек"_q : u"Menus & Settings Cards"_q), u"glass_menus"_q, [=](bool) { preview->update(); });
		AddOption(content, rpl::single(isRu ? u"Диалоги и всплывающие окна"_q : u"Dialogs & Popups"_q), u"glass_dialogs"_q, [=](bool) { preview->update(); });
		AddOption(content, rpl::single(isRu ? u"Заголовки и верхние панели"_q : u"Headers & Top Bars"_q), u"glass_headers"_q, [=](bool) { preview->update(); });
		AddOption(content, rpl::single(isRu ? u"Элементы управления MD3"_q : u"MD3 Switches & Sliders"_q), u"glass_controls"_q, [=](bool) { preview->update(); });
		Ui::AddSkip(content);

		box->addLeftButton(rpl::single(isRu ? u"Сбросить"_q : u"Reset"_q), [=] {
			Config::Instance().setBool(u"glass_enabled"_q, false);
			Config::Instance().setInt(u"glass_opacity"_q, 65);
			Config::Instance().setInt(u"glass_messages_opacity"_q, 65);
			Config::Instance().setInt(u"glass_blur"_q, 16);
			Config::Instance().setInt(u"glass_refraction"_q, 35);
			Config::Instance().setInt(u"glass_index"_q, 15);
			Config::Instance().setInt(u"glass_dispersion"_q, 25);
			Config::Instance().setInt(u"glass_rim"_q, 45);
			Config::Instance().setBool(u"glass_messages_stroke"_q, true);
			Config::Instance().setInt(u"glass_highlight"_q, 40);
			Config::Instance().setInt(u"glass_shadow"_q, 30);
			Config::Instance().setInt(u"glass_vibrancy"_q, 50);
			Config::Instance().setString(u"glass_tint_color"_q, QString());
			Config::Instance().setInt(u"glass_tint_amount"_q, 15);
			box->closeBox();
			ShowLiquidGlassBox(controller);
		});
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowSettingsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
		box->setTitle(tr::lng_exd_md3_title());
		box->setWidth(std::max(st::boxWideWidth, style::ConvertScale(540)));
		const auto content = box->verticalLayout();
		const auto restart = box->lifetime().make_state<bool>(false);
		const auto state = box->lifetime().make_state<PreviewState>(
			ReadState());

		Ui::AddSkip(content);
		const auto preview = content->add(
			object_ptr<Ui::FixedHeightWidget>(
				content,
				style::ConvertScale(150)),
			style::Md3Grouped()
				? style::margins(
					style::ConvertScale(10),
					0,
					style::ConvertScale(10),
					0)
				: st::boxRowPadding);
		preview->paintRequest(
		) | rpl::on_next([=] {
			auto p = QPainter(preview);
			PaintPreview(p, preview->rect(), *state);
		}, preview->lifetime());
		const auto refresh = [=] {
			*state = ReadState();
			preview->update();
		};

		Ui::AddSkip(content);
		AddOption(content, tr::lng_exd_md3_title(), u"md3"_q, [=](bool) {
			*restart = true;
			refresh();
		});
		Ui::AddSkip(content);
		Ui::AddDividerText(content, tr::lng_exd_md3_about());

		Ui::AddSkip(content);
		Ui::AddSubsectionTitle(content, tr::lng_exd_md3_view());
		const auto fontName = [] {
			return Bool(u"md3_google_sans"_q)
				? QString::fromLatin1(kGoogleSans)
				: tr::lng_exd_md3_font_telegram(tr::now);
		};
		const auto fontLabel = content->lifetime().make_state<
			rpl::variable<QString>>(fontName());
		Settings::AddButtonWithLabel(
			content,
			tr::lng_exd_md3_font(),
			fontLabel->value(),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			const auto options = std::vector<QString>{
				QString::fromLatin1(kGoogleSans),
				tr::lng_exd_md3_font_telegram(tr::now),
			};
			const auto weakBox = base::make_weak(box.get());
			const auto weakController = base::make_weak(controller);
			controller->show(Box([=](not_null<Ui::GenericBox*> choice) {
				SingleChoiceBox(choice, {
					.title = tr::lng_exd_md3_font(),
					.options = options,
					.initialSelection = Bool(u"md3_google_sans"_q) ? 0 : 1,
					.callback = crl::guard(weakBox, [=](int index) {
						const auto google = (index == 0);
						if (google != Bool(u"md3_google_sans"_q)) {
							Config::Instance().setBool(
								u"md3_google_sans"_q,
								google);
							*fontLabel = fontName();
							*restart = true;
						}
					}),
				});
			}));
		});
		Ui::AddSkip(content);
		Ui::AddSubsectionTitle(content, tr::lng_exd_md3_icons());
		const auto cardHeight = st::exteraIconsCardHeight;
		const auto labelSkip = style::ConvertScale(8);
		const auto labelHeight = st::semiboldFont->height;
		const auto picker = content->add(
			object_ptr<Ui::FixedHeightWidget>(
				content,
				cardHeight + labelSkip + labelHeight + style::ConvertScale(6)),
			st::boxRowPadding);
		const auto selected = picker->lifetime().make_state<
			rpl::variable<bool>>(Bool(u"md3_icons"_q));
		for (auto i = 0; i != 2; ++i) {
			const auto md3 = (i == 1);
			const auto button = Ui::CreateChild<Ui::AbstractButton>(picker);
			picker->sizeValue(
			) | rpl::on_next([=](QSize size) {
				const auto gap = style::ConvertScale(12);
				const auto width = (size.width() - gap) / 2;
				button->setGeometry(i * (width + gap), 0, width, size.height());
			}, button->lifetime());
			button->paintRequest(
			) | rpl::on_next([=] {
				auto p = QPainter(button);
				PainterHighQualityEnabler hq(p);
				const auto active = (selected->current() == md3);
				const auto accent = st::windowActiveTextFg->c;
				const auto border = style::ConvertScale(2);
				const auto card = QRectF(button->rect().left(), 0, button->width(), cardHeight)
					.marginsRemoved(QMarginsF(border, border, border, border) / 2.);
				const auto radius = card.height() / 2.;
				p.setPen(active ? QPen(accent, border) : Qt::NoPen);
				p.setBrush(active ? Mix(st::windowBgOver->c, accent, 0.12) : st::windowBgOver->c);
				p.drawRoundedRect(card, radius, radius);
				const auto icons = md3
					? std::array{
						&st::exteraIconsNoMd3MgFolder,
						&st::exteraIconsNoMd3MgChats,
						&st::exteraIconsNoMd3MgSend }
					: std::array{
						&st::exteraIconsNoMd3StdFolder,
						&st::exteraIconsNoMd3StdChats,
						&st::exteraIconsNoMd3StdSend };
				const auto gap = style::ConvertScale(16);
				auto total = gap * 2;
				for (const auto icon : icons) {
					total += icon->width();
				}
				auto x = int(card.center().x()) - total / 2;
				const auto color = active ? accent : st::windowSubTextFg->c;
				for (const auto icon : icons) {
					icon->paint(
						p,
						x,
						int(card.center().y()) - icon->height() / 2,
						button->width(),
						color);
					x += icon->width() + gap;
				}
				p.setFont(st::semiboldFont);
				p.setPen(active ? accent : st::windowFg->c);
				p.drawText(
					QRect(0, cardHeight + labelSkip, button->width(), labelHeight),
					md3
						? tr::lng_exd_md3_icons_material(tr::now)
						: tr::lng_exd_md3_icons_standard(tr::now),
					style::al_top);
			}, button->lifetime());
			selected->changes(
			) | rpl::on_next([=] {
				button->update();
			}, button->lifetime());
			button->setClickedCallback([=] {
				if (selected->current() == md3) {
					return;
				}
				*selected = md3;
				Config::Instance().setBool(u"md3_icons"_q, md3);
				*restart = true;
			});
		}
		Ui::AddSkip(content);
		AddOption(
			content,
			tr::lng_exd_md3_grouped(),
			u"md3_grouped"_q,
			[=](bool value) {
				style::SetMd3Grouped(Enabled() && value);
				refresh();
				RepaintAll();
			});
		AddOption(
			content,
			tr::lng_exd_md3_rounded_selection(),
			u"md3_rounded_selection"_q,
			[=](bool) {
				refresh();
				RepaintAll();
			});
		AddOption(
			content,
			tr::lng_exd_md3_floating_field(),
			u"md3_floating_field"_q,
			[=](bool value) {
				style::SetMd3Floating(Enabled() && value);
				refresh();
				RepaintAll();
			});
		AddOption(
			content,
			tr::lng_exd_md3_drawer_corners(),
			u"md3_drawer_corners"_q,
			[=](bool) { refresh(); });
		AddOption(
			content,
			tr::lng_exd_md3_expressive(),
			u"md3_expressive"_q,
			[=](bool value) { anim::SetExpressive(Enabled() && value); });
		Ui::AddSkip(content);
		Ui::AddDividerText(content, tr::lng_exd_md3_view_about());

		Ui::AddSkip(content);
		Ui::AddSubsectionTitle(content, tr::lng_exd_md3_controls());
		AddOption(
			content,
			tr::lng_extera_md3_switches(),
			u"md3_switches"_q,
			[=](bool) { RepaintAll(); });
		AddOption(
			content,
			tr::lng_exd_md3_switches_muted(),
			u"md3_switches_muted"_q,
			[=](bool) { RepaintAll(); });
		AddOption(
			content,
			tr::lng_extera_md3_sliders(),
			u"md3_sliders"_q,
			[=](bool) { RepaintAll(); });
		AddOption(
			content,
			tr::lng_exd_md3_progress(),
			u"md3_progress"_q,
			[=](bool) { RepaintAll(); });
		Ui::AddSkip(content);

		Ui::AddSubsectionTitle(content, tr::lng_exd_monet_dynamic());
		AddOption(
			content,
			tr::lng_exd_monet_dynamic(),
			u"md3_monet_dynamic"_q,
			[=](bool) { RepaintAll(); });
		Settings::AddButtonWithLabel(
			content,
			tr::lng_exd_monet_color(),
			Config::Instance().stringChanges(
				u"md3_monet_color"_q
			) | rpl::map([=](const QString &c) {
				return c.isEmpty()
					? (isRu ? u"Как в теме"_q : u"System Accent"_q)
					: c;
			}),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			ShowMonetColorBox(controller);
		});
		Settings::AddButtonWithLabel(
			content,
			rpl::single(isRu ? u"Стиль палитры Monet"_q : u"Monet Palette Style"_q),
			Config::Instance().intChanges(
				u"md3_monet_palette"_q
			) | rpl::map([=](int styleId) {
				return MonetPaletteName(styleId, isRu);
			}),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			ShowMonetColorBox(controller);
		});
		Settings::AddButtonWithLabel(
			content,
			rpl::single(isRu ? u"Liquid Glass (стекло и размытие)"_q : u"Liquid Glass (Blur & Refraction)"_q),
			Config::Instance().boolChanges(
				u"glass_enabled"_q
			) | rpl::map([=](bool on) {
				return on
					? (isRu ? u"Вкл"_q : u"On"_q)
					: (isRu ? u"Выкл"_q : u"Off"_q);
			}),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			ShowLiquidGlassBox(controller);
		});
		Settings::AddButtonWithLabel(
			content,
			tr::lng_exd_icon_packs(),
			Config::Instance().intChanges(
				u"icon_pack"_q
			) | rpl::map([](int pack) {
				switch (pack) {
				case 1: return tr::lng_exd_icon_pack_solar(tr::now);
				case 2: return tr::lng_exd_icon_pack_remix(tr::now);
				case 3: return tr::lng_exd_icon_pack_material(tr::now);
				case 4: return tr::lng_exd_icon_pack_halloween(tr::now);
				default: return tr::lng_exd_icon_pack_default(tr::now);
				}
			}),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			ShowIconPacksBox(controller);
		});
		Ui::AddSkip(content);

		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
		const auto weakController = base::make_weak(controller);
		box->boxClosing() | rpl::on_next([=] {
			if (*restart) {
				if (const auto strong = weakController.get()) {
					RequestRestart(strong);
				}
			}
		}, box->lifetime());
	}));
}

bool ShowIntroIfNeeded(not_null<Window::SessionController*> controller) {
	if (Bool(u"md3_intro_shown"_q)) {
		return false;
	}
	Config::Instance().setBool(u"md3_intro_shown"_q, true);
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		Ui::ConfirmBox(box, {
			.text = tr::lng_exd_md3_intro_text(),
			.confirmed = [](Fn<void()> close) { close(); },
			.cancelled = [](Fn<void()> close) {
				close();
				if (Enabled()) {
					Config::Instance().setBool(u"md3"_q, false);
					Config::Instance().saveNow();
					Core::Restart();
				}
			},
			.confirmText = tr::lng_exd_md3_intro_keep(),
			.cancelText = tr::lng_exd_md3_intro_revert(),
			.title = tr::lng_exd_md3_intro_title(),
			.strictCancel = true,
		});
		const auto &button = st::defaultBoxButton;
		const auto text = [&](const QString &value) {
			return button.style.font->width(value) - std::min(button.width, 0);
		};
		const auto padding = st::defaultBox.buttonPadding;
		const auto buttons = text(tr::lng_exd_md3_intro_keep(tr::now))
			+ text(tr::lng_exd_md3_intro_revert(tr::now))
			+ padding.left()
			+ padding.right()
			+ st::defaultBox.buttonPadding.left() * 2
			+ style::ConvertScale(24);
		box->setWidth(std::max(st::boxWidth, buttons));
	}));
	return true;
}

} // namespace Extera::Md3
