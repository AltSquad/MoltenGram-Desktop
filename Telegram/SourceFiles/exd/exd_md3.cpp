#include "ui/widgets/scroll_area.h"
#include "exd/exd_md3.h"
#include "exd/molten_fab.h"
#include "exd/molten_ui_tweaks.h"

#include "base/event_filter.h"
#include "core/application.h"
#include "core/deep_links/deep_links_settings.h"
#include "settings/sections/settings_exd.h"
#include "exd/exd_ai_chat.h"
#include "exd/exd_feed.h"
#include "exd/exd_full_player.h"
#include "exd/exd_pdf_viewer.h"
#include "window/window_controller.h"
#include "core/core_settings.h"
#include "exd/exd_config.h"
#include "lang/lang_instance.h"
#include "lang/lang_keys.h"
#include "settings/settings_common.h"
#include "ui/boxes/confirm_box.h"
#include "ui/effects/animation_value.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/abstract_button.h"
#include "ui/style/style_core.h"
#include "ui/style/style_core_font.h"
#include "ui/style/style_core_palette.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/box_content_divider.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/padding_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/themes/window_theme.h"
#include "window/themes/window_themes_embedded.h"
#include "window/window_session_controller.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_dialogs.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEvent>
#include <QtGui/QClipboard>
#include <QtGui/QCursor>
#include <QtGui/QGuiApplication>
#include <QtGui/QLinearGradient>
#include <QtGui/QPaintEngine>
#include <QtGui/QPainterPath>
#include <QtGui/QRadialGradient>
#include <QtWidgets/QApplication>
#include <cmath>
#include <algorithm>
#include <array>
#include <memory>
#include <numbers>
#include <utility>
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/menu/menu.h"
#include "styles/style_menu_icons.h"
#include "styles/style_widgets.h"

namespace Exd::Md3 {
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


bool &MonetBatchSuppressed() {
	static auto suppressed = false;
	return suppressed;
}

void ScheduleMonetReapply() {
	if (MonetBatchSuppressed()) {
		return;
	}
	static auto pending = false;
	if (pending) {
		return;
	}
	pending = true;
	crl::on_main([] {
		pending = false;
		if (!Core::Quitting()) {
			ReapplyMonetTheme();
		}
	});
}

constexpr auto kWcagLuminanceThreshold = 0.1791;
constexpr auto kSeekbarWaveTau = 2.0 * std::numbers::pi;

void PaintBar(QPainter &p, QRectF rect, const QColor &color) {
	p.setBrush(color);
	p.drawRoundedRect(rect, rect.height() / 2., rect.height() / 2.);
}

} // namespace

void SyncUiStylePresetKey() {
	Config::Instance().setInt(
		u"ui_style_preset"_q,
		int(CurrentUiStylePreset()));
}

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
	auto effectiveBg = bg;
	if (effectiveBg.alpha() < 255) {
		const auto base = st::windowBg->c;
		const auto alpha = effectiveBg.alphaF();
		effectiveBg = QColor(
			int(std::lround(effectiveBg.red() * alpha + base.red() * (1. - alpha))),
			int(std::lround(effectiveBg.green() * alpha + base.green() * (1. - alpha))),
			int(std::lround(effectiveBg.blue() * alpha + base.blue() * (1. - alpha))),
			255);
	}
	if (ContrastRatio(text, effectiveBg) >= targetRatio) {
		return text;
	}
	const auto bgLum = RelativeLuminance(effectiveBg);
	const auto lighten = (bgLum < kWcagLuminanceThreshold);
	auto r = text.red();
	auto g = text.green();
	auto b = text.blue();
	const auto a = text.alpha();
	for (auto step = 0; step < 64; ++step) {
		const auto candidate = QColor(r, g, b, a);
		if (ContrastRatio(candidate, effectiveBg) >= targetRatio) {
			return candidate;
		}
		if (lighten) {
			r = std::min(255, int(std::ceil(r * 1.06 + 3.0)));
			g = std::min(255, int(std::ceil(g * 1.06 + 3.0)));
			b = std::min(255, int(std::ceil(b * 1.06 + 3.0)));
			if (r == 255 && g == 255 && b == 255) break;
		} else {
			r = std::max(0, int(std::floor(r * 0.94 - 3.0)));
			g = std::max(0, int(std::floor(g * 0.94 - 3.0)));
			b = std::max(0, int(std::floor(b * 0.94 - 3.0)));
			if (r == 0 && g == 0 && b == 0) break;
		}
	}
	return lighten ? QColor(255, 255, 255, a) : QColor(0, 0, 0, a);
}

QColor EnsureWcagAaBody(const QColor &text, const QColor &bg) {
	return EnsureWcagAaInternal(text, bg, 4.5);
}

QColor EnsureWcagAaLarge(const QColor &text, const QColor &bg) {
	return EnsureWcagAaInternal(text, bg, 3.0);
}

QColor EnsureContrastRatio(
		const QColor &text,
		const QColor &bg,
		double targetRatio) {
	return EnsureWcagAaInternal(text, bg, std::clamp(targetRatio, 1.0, 21.0));
}

SurfaceTokens ComputeSurfaceTokens(
		bool dark,
		const QColor &bg,
		const QColor &fg,
		const QColor &accent) {
	SurfaceTokens tokens;
	tokens.surface = bg;
	tokens.primary = accent;
	tokens.onPrimary = (RelativeLuminance(accent) > kWcagLuminanceThreshold)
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
	const auto dark = (RelativeLuminance(bg) < kWcagLuminanceThreshold);
	const auto contrastLevel = MonetContrastLevel();
	const auto bodyRatio = (contrastLevel == 2)
		? 7.0
		: (contrastLevel == 1)
		? 5.8
		: (contrastLevel < 0)
		? 3.8
		: 4.5;
	auto tokens = ComputeSurfaceTokens(dark, bg, fg, accent);
	const auto trueAmoled = dark && MonetTrueAmoled();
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
		if (trueAmoled) {
			tokens.surface = QColor(0, 0, 0);
			tokens.surfaceDim = QColor(0, 0, 0);
			tokens.surfaceContainerLowest = QColor(0, 0, 0);
			tokens.surfaceContainerLow = Mix(QColor(0, 0, 0), palette.surfaceContainer, 0.45);
			tokens.surfaceContainer = Mix(QColor(0, 0, 0), palette.surfaceContainer, 0.72);
			tokens.surfaceContainerHigh = Mix(QColor(0, 0, 0), palette.surfaceContainerHigh, 0.85);
			tokens.surfaceContainerHighest = Mix(tokens.surfaceContainerHigh, fg, 0.08);
		} else if (MonetPalette() != int(MonetPaletteStyle::FollowTheme)) {
			tokens.surface = palette.surface;
			tokens.surfaceContainer = palette.surfaceContainer;
			tokens.surfaceContainerHigh = palette.surfaceContainerHigh;
			tokens.surfaceContainerLow = Mix(bg, palette.surfaceContainer, 0.5);
			tokens.surfaceContainerHighest = Mix(
				palette.surfaceContainerHigh,
				fg,
				dark ? 0.05 : 0.04);
		}
		tokens.onSurface = EnsureContrastRatio(fg, tokens.surfaceContainer, bodyRatio);
		tokens.onSurfaceVariant = EnsureContrastRatio(
			Mix(fg, tokens.surface, 0.30),
			tokens.surfaceContainerHighest,
			std::max(3.0, bodyRatio - 1.0));
		tokens.onPrimaryContainer = EnsureContrastRatio(
			palette.onPrimaryContainer,
			tokens.primaryContainer,
			bodyRatio);
	} else if (trueAmoled) {
		const auto pureBlack = QColor(0, 0, 0);
		tokens.surface = pureBlack;
		tokens.surfaceDim = pureBlack;
		tokens.surfaceContainerLowest = pureBlack;
		tokens.surfaceContainerLow = Mix(pureBlack, fg, 0.04);
		tokens.surfaceContainer = Mix(pureBlack, fg, 0.07);
		tokens.surfaceContainerHigh = Mix(pureBlack, fg, 0.11);
		tokens.surfaceContainerHighest = Mix(pureBlack, fg, 0.15);
		tokens.onSurface = EnsureContrastRatio(fg, tokens.surfaceContainer, bodyRatio);
		tokens.onSurfaceVariant = EnsureContrastRatio(
			Mix(fg, tokens.surface, 0.30),
			tokens.surfaceContainerHighest,
			std::max(3.0, bodyRatio - 1.0));
	} else if (contrastLevel > 0) {
		tokens.onSurface = EnsureContrastRatio(tokens.onSurface, tokens.surfaceContainer, bodyRatio);
		tokens.onSurfaceVariant = EnsureContrastRatio(
			tokens.onSurfaceVariant,
			tokens.surfaceContainerHighest,
			std::max(4.5, bodyRatio - 1.0));
	} else if (contrastLevel < 0) {
		tokens.onSurface = EnsureContrastRatio(
			Mix(fg, bg, 0.08),
			tokens.surfaceContainer,
			bodyRatio);
		tokens.onSurfaceVariant = EnsureContrastRatio(
			Mix(fg, bg, dark ? 0.38 : 0.44),
			tokens.surfaceContainerHighest,
			3.0);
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
	ScheduleMonetReapply();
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
		out.onPrimary = (RelativeLuminance(out.primary) > kWcagLuminanceThreshold)
			? EnsureWcagAaBody(HslColor(pH, pS * 0.5f, 0.14f), out.primary)
			: QColor(255, 255, 255);
		out.primaryContainer = HslColor(pH, pS * 0.7f, 0.27f);
		out.onPrimaryContainer = EnsureWcagAaBody(
			HslColor(pH, pS * 0.85f, 0.90f),
			out.primaryContainer);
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
		out.onPrimary = (RelativeLuminance(out.primary) > kWcagLuminanceThreshold)
			? QColor(0, 0, 0)
			: QColor(255, 255, 255);
		out.primaryContainer = HslColor(pH, pS * 0.75f, 0.88f);
		out.onPrimaryContainer = EnsureWcagAaBody(
			HslColor(pH, pS * 0.8f, 0.15f),
			out.primaryContainer);
		out.secondary = HslColor(sH, sS, 0.44f);
		out.tertiary = HslColor(tH, tS, 0.45f);
		out.surface = HslColor(pH, surfS, 0.97f);
		out.surfaceContainer = HslColor(pH, surfS * 1.1f, 0.93f);
		out.surfaceContainerHigh = HslColor(pH, surfS * 1.2f, 0.88f);
		out.outline = HslColor(pH, surfS * 1.4f, 0.52f);
	}
	return out;
}

bool ApplyMonetThemeRoles(
		style::palette &palette,
		bool dark,
		const QColor &seed) {
	const auto trueAmoled = dark && MonetTrueAmoled();
	const auto monetDynamic = MonetDynamic();
	const auto rawStyle = MonetPalette();
	const auto paletteStyle = (monetDynamic
		&& rawStyle == int(MonetPaletteStyle::FollowTheme))
		? int(MonetPaletteStyle::TonalSpot)
		: rawStyle;
	const auto contrastLevel = MonetContrastLevel();
	const auto hasTonalPalette = monetDynamic;
	if (!trueAmoled && !hasTonalPalette && contrastLevel == 0) {
		return false;
	}

	auto changed = false;
	const auto readColor = [&](QLatin1String name) -> QColor {
		const auto index = style::internal::GetPaletteIndex(name);
		return (index > 1) ? palette.colorAtIndex(index)->c : QColor();
	};
	const auto setRole = [&](QLatin1String name, const QColor &color) {
		if (!color.isValid()) {
			return;
		}
		const auto index = style::internal::GetPaletteIndex(name);
		if (index <= 1) {
			return;
		}
		const auto existing = palette.colorAtIndex(index)->c;
		auto next = color;
		if (existing.alpha() != 255) {
			next.setAlpha(existing.alpha());
		}
		if (existing.rgba() != next.rgba()) {
			palette.setColor(name, next);
			changed = true;
		}
	};

	auto effectiveSeed = seed.isValid()
		? seed
		: readColor(QLatin1String("windowBgActive"));
	if (monetDynamic) {
		const auto hex = MonetColor();
		if (!hex.isEmpty()) {
			const auto custom = QColor(hex);
			if (custom.isValid()) {
				effectiveSeed = custom;
			}
		}
	}
	const auto pal = ComputeMonetPalette(
		effectiveSeed,
		monetDynamic ? paletteStyle : int(MonetPaletteStyle::Neutral),
		dark);

	if (trueAmoled) {
		const auto pureBlack = QColor(0, 0, 0);
		const auto amoledFg = readColor(QLatin1String("windowFg")).isValid()
			? readColor(QLatin1String("windowFg"))
			: QColor(242, 242, 245);
		const auto surfLow = monetDynamic
			? Mix(pureBlack, pal.surfaceContainer, 0.45)
			: Mix(pureBlack, amoledFg, 0.04);
		const auto surfMid = monetDynamic
			? Mix(pureBlack, pal.surfaceContainer, 0.72)
			: Mix(pureBlack, amoledFg, 0.07);
		const auto surfHigh = monetDynamic
			? Mix(pureBlack, pal.surfaceContainerHigh, 0.85)
			: Mix(pureBlack, amoledFg, 0.11);
		for (const auto key : {
				QLatin1String("windowBg"),
				QLatin1String("dialogsBg"),
				QLatin1String("boxBg"),
				QLatin1String("mainMenuBg"),
				QLatin1String("topBarBg"),
				QLatin1String("titleBg"),
				QLatin1String("titleBgActive"),
				QLatin1String("sideBarBg"),
				QLatin1String("historyComposeAreaBg"),
				QLatin1String("windowShadowFgFallback"),
				QLatin1String("lightButtonBg"),
			}) {
			setRole(key, pureBlack);
		}
		for (const auto key : {
				QLatin1String("historyPinnedBg"),
				QLatin1String("historyReplyBg"),
				QLatin1String("mediaPlayerBg"),
				QLatin1String("emojiPanCategories"),
				QLatin1String("searchedBarBg"),
			}) {
			setRole(key, surfLow);
		}
		for (const auto key : {
				QLatin1String("menuBg"),
				QLatin1String("emojiPanBg"),
				QLatin1String("windowBgOver"),
				QLatin1String("dialogsBgOver"),
				QLatin1String("lightButtonBgOver"),
				QLatin1String("historyToDownBg"),
				QLatin1String("filterInputInactiveBg"),
				QLatin1String("msgInBg"),
			}) {
			setRole(key, surfMid);
		}
		for (const auto key : {
				QLatin1String("windowBgRipple"),
				QLatin1String("menuBgOver"),
				QLatin1String("filterInputActiveBg"),
			}) {
			setRole(key, surfHigh);
		}
	} else if (hasTonalPalette) {
		const auto baseFg = dark
			? QColor(242, 242, 245)
			: QColor(24, 24, 28);
		const auto tokens = ComputeSurfaceTokens(
			dark,
			pal.surface,
			baseFg,
			pal.primary);
		for (const auto key : {
				QLatin1String("windowBg"),
				QLatin1String("dialogsBg"),
				QLatin1String("boxBg"),
				QLatin1String("mainMenuBg"),
				QLatin1String("windowShadowFgFallback"),
				QLatin1String("lightButtonBg"),
			}) {
			setRole(key, tokens.surface);
		}
		for (const auto key : {
				QLatin1String("topBarBg"),
				QLatin1String("titleBg"),
				QLatin1String("titleBgActive"),
				QLatin1String("sideBarBg"),
				QLatin1String("historyComposeAreaBg"),
				QLatin1String("mediaPlayerBg"),
				QLatin1String("historyPinnedBg"),
				QLatin1String("historyReplyBg"),
				QLatin1String("searchedBarBg"),
			}) {
			setRole(key, tokens.surfaceContainerLow);
		}
		for (const auto key : {
				QLatin1String("windowBgOver"),
				QLatin1String("dialogsBgOver"),
				QLatin1String("menuBg"),
				QLatin1String("emojiPanBg"),
				QLatin1String("emojiPanCategories"),
				QLatin1String("lightButtonBgOver"),
				QLatin1String("filterInputInactiveBg"),
				QLatin1String("historyToDownBg"),
			}) {
			setRole(key, tokens.surfaceContainer);
		}
		for (const auto key : {
				QLatin1String("windowBgRipple"),
				QLatin1String("menuBgOver"),
				QLatin1String("filterInputActiveBg"),
			}) {
			setRole(key, tokens.surfaceContainerHigh);
		}
	}

	if (monetDynamic) {
		const auto primaryOver = Mix(pal.primary, dark ? QColor(255, 255, 255) : QColor(0, 0, 0), 0.12);
		const auto primaryRipple = Mix(pal.primary, dark ? QColor(255, 255, 255) : QColor(0, 0, 0), 0.22);
		for (const auto key : {
				QLatin1String("windowBgActive"),
				QLatin1String("activeButtonBg"),
				QLatin1String("dialogsBgActive"),
				QLatin1String("dialogsUnreadBg"),
				QLatin1String("sideBarBadgeBg"),
				QLatin1String("sliderBgActive"),
				QLatin1String("mediaPlayerActiveFg"),
				QLatin1String("checkboxFg"),
				QLatin1String("activeLineFg"),
			}) {
			setRole(key, pal.primary);
		}
		for (const auto key : {
				QLatin1String("activeButtonBgOver"),
				QLatin1String("dialogsBgActiveOver"),
			}) {
			setRole(key, primaryOver);
		}
		setRole(QLatin1String("activeButtonBgRipple"), primaryRipple);
		for (const auto key : {
				QLatin1String("windowActiveTextFg"),
				QLatin1String("lightButtonFg"),
				QLatin1String("lightButtonFgOver"),
				QLatin1String("sideBarTextFgActive"),
				QLatin1String("sideBarIconFgActive"),
				QLatin1String("historySendIconFg"),
				QLatin1String("historySendIconFgOver"),
				QLatin1String("menuIconFgOver"),
				QLatin1String("msgOutReplyBarColor"),
				QLatin1String("msgInReplyBarColor"),
				QLatin1String("historyOutIconFg"),
				QLatin1String("historySendingOutIconFg"),
			}) {
			setRole(key, pal.primary);
		}
		const auto msgOut = dark
			? Mix(pal.primaryContainer, pal.surfaceContainerHigh, 0.25)
			: Mix(pal.primaryContainer, QColor(255, 255, 255), 0.15);
		const auto msgOutSel = Mix(msgOut, pal.primary, 0.22);
		const auto msgIn = trueAmoled
			? Mix(QColor(0, 0, 0), pal.surfaceContainer, 0.72)
			: pal.surfaceContainer;
		const auto msgInSel = Mix(msgIn, pal.primary, 0.18);
		setRole(QLatin1String("msgOutBg"), msgOut);
		setRole(QLatin1String("msgOutBgSelected"), msgOutSel);
		setRole(QLatin1String("msgInBg"), msgIn);
		setRole(QLatin1String("msgInBgSelected"), msgInSel);

		// MD3 Expressive: guarantee legible onPrimary foregrounds on active surfaces.
		const auto onPrimarySoft = EnsureContrastRatio(
			Mix(pal.onPrimary, pal.primary, 0.22),
			pal.primary,
			4.0);
		const auto onPrimaryMuted = EnsureContrastRatio(
			Mix(pal.onPrimary, pal.primary, 0.30),
			pal.primary,
			3.5);
		setRole(QLatin1String("windowFgActive"), pal.onPrimary);
		setRole(QLatin1String("activeButtonFg"), pal.onPrimary);
		setRole(QLatin1String("activeButtonFgOver"), pal.onPrimary);
		setRole(QLatin1String("activeButtonSecondaryFg"), onPrimarySoft);
		setRole(QLatin1String("activeButtonSecondaryFgOver"), pal.onPrimary);
		setRole(QLatin1String("dialogsNameFgActive"), pal.onPrimary);
		setRole(QLatin1String("dialogsTextFgActive"), onPrimarySoft);
		setRole(QLatin1String("dialogsTextFgServiceActive"), pal.onPrimary);
		setRole(QLatin1String("dialogsDateFgActive"), onPrimaryMuted);
		setRole(QLatin1String("dialogsSentIconFgActive"), pal.onPrimary);
		setRole(QLatin1String("dialogsSendingIconFgActive"), onPrimaryMuted);
		setRole(QLatin1String("dialogsVerifiedIconBgActive"), pal.onPrimary);
		setRole(QLatin1String("dialogsVerifiedIconFgActive"), pal.primary);
		setRole(QLatin1String("dialogsUnreadBgActive"), pal.onPrimary);
		setRole(QLatin1String("dialogsUnreadFgActive"), pal.primary);
		setRole(QLatin1String("dialogsUnreadFg"), pal.onPrimary);
		setRole(QLatin1String("sideBarBadgeFg"), pal.onPrimary);
		setRole(QLatin1String("sideBarBgActive"), pal.primaryContainer);
		setRole(QLatin1String("sideBarTextFgActive"), pal.onPrimaryContainer);
		setRole(QLatin1String("sideBarIconFgActive"), pal.onPrimaryContainer);
		setRole(QLatin1String("dialogsBgRipple"), Mix(pal.surfaceContainerHigh, pal.primary, 0.14));

		// Guarantee WCAG AA contrast for message text & timestamps inside Monet bubbles.
		const auto outText = EnsureWcagAaBody(
			dark ? pal.onPrimaryContainer : QColor(20, 20, 24),
			msgOut);
		const auto outSub = EnsureContrastRatio(
			Mix(outText, msgOut, 0.32),
			msgOut,
			3.8);
		const auto inText = EnsureWcagAaBody(
			dark ? QColor(242, 242, 245) : QColor(20, 20, 24),
			msgIn);
		const auto inSub = EnsureContrastRatio(
			Mix(inText, msgIn, 0.38),
			msgIn,
			3.8);
		setRole(QLatin1String("historyTextOutFg"), outText);
		setRole(QLatin1String("msgOutDateFg"), outSub);
		setRole(QLatin1String("msgOutDateFgSelected"), outText);
		setRole(QLatin1String("msgOutServiceFg"), outText);
		setRole(QLatin1String("historyTextInFg"), inText);
		setRole(QLatin1String("msgInDateFg"), inSub);
	}

	const auto bodyRatio = (contrastLevel == 2)
		? 7.0
		: (contrastLevel == 1)
		? 5.8
		: (contrastLevel < 0)
		? 3.8
		: 4.5;
	const auto subRatio = (contrastLevel == 2)
		? 5.5
		: (contrastLevel == 1)
		? 4.5
		: (contrastLevel < 0)
		? 2.8
		: 3.2;
	if (contrastLevel < 0) {
		const auto winBg = readColor(QLatin1String("windowBg"));
		if (winBg.isValid()) {
			const auto softenRole = [&](QLatin1String fgKey, float64 amount, double minRatio) {
				const auto fgColor = readColor(fgKey);
				if (fgColor.isValid() && fgColor.alpha() == 255) {
					setRole(
						fgKey,
						EnsureContrastRatio(Mix(fgColor, winBg, amount), winBg, minRatio));
				}
			};
			softenRole(QLatin1String("windowSubTextFg"), 0.14, subRatio);
			softenRole(QLatin1String("windowActiveTextFg"), 0.12, bodyRatio);
		}
	}
	const auto ensurePair = [&](
			QLatin1String fgKey,
			QLatin1String bgKey,
			double ratio) {
		const auto fgColor = readColor(fgKey);
		const auto bgColor = readColor(bgKey);
		if (!fgColor.isValid() || !bgColor.isValid() || fgColor.alpha() != 255) {
			return;
		}
		const auto adjusted = EnsureContrastRatio(fgColor, bgColor, ratio);
		if (adjusted.rgba() != fgColor.rgba()) {
			setRole(fgKey, adjusted);
		}
	};

	ensurePair(QLatin1String("windowFg"), QLatin1String("windowBg"), bodyRatio);
	ensurePair(QLatin1String("windowBoldFg"), QLatin1String("windowBg"), bodyRatio);
	ensurePair(QLatin1String("windowSubTextFg"), QLatin1String("windowBg"), subRatio);
	ensurePair(QLatin1String("windowActiveTextFg"), QLatin1String("windowBg"), bodyRatio);
	ensurePair(QLatin1String("lightButtonFg"), QLatin1String("lightButtonBg"), bodyRatio);
	ensurePair(QLatin1String("dialogsNameFg"), QLatin1String("dialogsBg"), bodyRatio);
	ensurePair(QLatin1String("windowFgActive"), QLatin1String("windowBgActive"), bodyRatio);
	ensurePair(QLatin1String("activeButtonFg"), QLatin1String("activeButtonBg"), bodyRatio);
	ensurePair(QLatin1String("dialogsNameFgActive"), QLatin1String("dialogsBgActive"), bodyRatio);

	return changed;
}

void ReapplyMonetTheme() {
	static auto reapplying = false;
	if (reapplying || Core::Quitting()) {
		return;
	}
	reapplying = true;
	const auto guard = gsl::finally([] { reapplying = false; });

	if (const auto background = Window::Theme::Background()) {
		const auto &object = background->themeObject();
		const auto embedded = Window::Theme::CurrentEmbeddedType();
		const auto isEmbedded = embedded.has_value()
			&& !object.cloud.id
			&& !background->editingTheme()
			&& Window::Theme::IsEmbeddedTheme(object.pathAbsolute);
		if (isEmbedded) {
			Window::Theme::ApplyDefaultWithPath(object.pathAbsolute);
			Window::Theme::KeepApplied();
		}
		if (!background->editingTheme()) {
			const auto dark = (RelativeLuminance(st::windowBg->c) < 0.35);
			const auto needsRoles = (dark && MonetTrueAmoled())
				|| MonetDynamic()
				|| (MonetContrastLevel() != 0);
			if (needsRoles) {
				auto seed = st::windowBgActive->c;
				if (const auto sys = Window::Theme::SystemAccentColor()) {
					seed = *sys;
				}
				const auto hex = MonetColor();
				if (!hex.isEmpty()) {
					const auto custom = QColor(hex);
					if (custom.isValid()) {
						seed = custom;
					}
				}
				auto copy = style::palette();
				copy.finalize();
				copy = *style::main_palette::get();
				if (ApplyMonetThemeRoles(copy, dark, seed)) {
					style::main_palette::apply(copy);
					background->saveAdjustableColors();
					style::NotifyPaletteChanged();
				}
			}
		}
	}
	RepaintAll();
}

SeekbarStyle EffectiveVideoSeekbarStyle() {
	const auto rawMode = ClampedConfigInt(u"video_seekbar_mode"_q, 0, 0, 3);
	auto result = SeekbarStyle();
	if (rawMode == int(SeekbarMode::FollowAudio)) {
		if (!Enabled()) {
			result.mode = SeekbarMode::Default;
			return result;
		}
		const auto wavy = ConfigBoolDef(u"player_wavy_seekbar"_q, true);
		result.mode = wavy ? SeekbarMode::Wavy : SeekbarMode::Md3;
		result.waveAmplitude = ClampedConfigInt(u"player_wave_amplitude"_q, 4, 1, 12);
		result.waveSpeed = ClampedConfigInt(u"player_wave_speed"_q, 6, 1, 20);
		result.thickness = ClampedConfigInt(u"player_seekbar_thickness"_q, 4, 2, 10);
		// Map player_seekbar_indicator (0=Dot, 1=Bar, 2=Hidden) -> canonical (0=Hidden, 1=Circle, 2=Bar).
		const auto audioInd = ClampedConfigInt(u"player_seekbar_indicator"_q, 0, 0, 2);
		result.indicator = (audioInd == 2)
			? SeekbarIndicator::Hidden
			: (audioInd == 1)
			? SeekbarIndicator::Bar
			: SeekbarIndicator::Circle;
		return result;
	}
	result.mode = SeekbarMode(rawMode);
	result.waveAmplitude = ClampedConfigInt(u"video_wave_amplitude"_q, 4, 1, 12);
	result.waveSpeed = ClampedConfigInt(u"video_wave_speed"_q, 6, 1, 20);
	result.thickness = ClampedConfigInt(u"video_seekbar_thickness"_q, 4, 2, 10);
	result.indicator = SeekbarIndicator(
		ClampedConfigInt(u"video_seekbar_indicator"_q, 1, 0, 2));
	return result;
}

SeekbarStyle EffectiveMiniPlayerSeekbarStyle() {
	auto result = SeekbarStyle();
	if (!Enabled()) {
		result.mode = SeekbarMode::Default;
		return result;
	}
	const auto wavy = ConfigBoolDef(u"player_wavy_seekbar"_q, true);
	result.mode = wavy ? SeekbarMode::Wavy : SeekbarMode::Md3;
	result.waveAmplitude = ClampedConfigInt(u"player_wave_amplitude"_q, 4, 1, 12);
	result.waveSpeed = ClampedConfigInt(u"player_wave_speed"_q, 6, 1, 20);
	result.thickness = ClampedConfigInt(u"player_seekbar_thickness"_q, 4, 2, 10);
	const auto audioInd = ClampedConfigInt(u"player_seekbar_indicator"_q, 0, 0, 2);
	result.indicator = (audioInd == 2)
		? SeekbarIndicator::Hidden
		: (audioInd == 1)
		? SeekbarIndicator::Bar
		: SeekbarIndicator::Circle;
	return result;
}

void PaintCustomSeekbar(
		QPainter &p,
		const QRectF &rect,
		float64 value,
		float64 receivedTill,
		float64 overFactor,
		bool dragging,
		bool disabled,
		float64 waveAmplitudePx,
		float64 wavePhase,
		const SeekbarStyle &style,
		const QColor &activeColor,
		const QColor &bufferedColor,
		const QColor &inactiveColor,
		const QColor &handleColor,
		QPainterPath &scratchPath,
		const std::vector<float64> *dividers,
		bool compactMini) {
	if (rect.width() <= 2. || rect.height() <= 1.) {
		return;
	}
	const auto s = [](int v) { return float64(style::ConvertScale(v)); };
	const auto clampedVal = std::clamp(value, 0., 1.);
	const auto clampedRecv = std::clamp(receivedTill, 0., 1.);
	const auto over = std::clamp(overFactor, 0., 1.);
	const auto activeBoost = dragging ? 1. : over;

	const auto rawStroke = s(std::clamp(style.thickness, 2, 10));
	const auto miniHi = std::min(s(4), rect.height() * 0.45);
	const auto miniLo = std::min(s(2), miniHi);
	const auto strokeW = compactMini
		? std::clamp(rawStroke * 0.65 + activeBoost * s(1), miniLo, miniHi)
		: std::min(rawStroke, std::max(s(2), rect.height() * 0.48));
	const auto capHalf = strokeW * 0.5;

	auto handleW = 0.;
	auto handleH = 0.;
	if (!disabled && style.indicator == SeekbarIndicator::Circle) {
		if (compactMini) {
			handleW = activeBoost * s(7);
			handleH = handleW;
		} else {
			handleW = std::min(
				rect.height(),
				std::max(strokeW + s(4), s(10) + activeBoost * s(4)));
			handleH = handleW;
		}
	} else if (!disabled && style.indicator == SeekbarIndicator::Bar) {
		if (compactMini) {
			handleW = (activeBoost > 0.05) ? s(3) : 0.;
			handleH = std::min(rect.height(), s(8) * activeBoost);
		} else {
			handleW = dragging ? s(3) : s(4);
			handleH = std::min(
				rect.height(),
				std::max(strokeW + s(6), s(14) + activeBoost * s(4)));
		}
	}

	const auto pad = std::max(capHalf, handleW * 0.5);
	const auto left = rect.left() + pad;
	const auto right = std::max(left + 1., rect.right() - pad);
	const auto span = right - left;
	const auto cy = compactMini
		? (rect.bottom() - std::max(capHalf, std::max(waveAmplitudePx + capHalf, handleH * 0.5)))
		: rect.center().y();

	const auto handleX = left + span * clampedVal;
	const auto gap = (handleW > 0.5)
		? (compactMini ? (s(2) * activeBoost) : (s(3) + strokeW * 0.25))
		: 0.;
	const auto activeEnd = (handleW > 0.5)
		? (handleX - handleW * 0.5 - gap - capHalf)
		: handleX;
	const auto restStart = (handleW > 0.5)
		? std::min(right, handleX + handleW * 0.5 + gap + capHalf)
		: std::min(right, handleX);

	const auto maxAllowedAmp = std::max(
		0.,
		(compactMini
			? std::min(s(3), (rect.height() - strokeW) * 0.42)
			: (rect.height() - strokeW) * 0.45));
	const auto effAmp = (style.mode == SeekbarMode::Wavy && !disabled && !dragging)
		? std::clamp(waveAmplitudePx, 0., maxAllowedAmp)
		: 0.;

	p.save();
	auto hq = PainterHighQualityEnabler(p);

	// Inactive track segment.
	if (restStart < right && inactiveColor.alpha() > 0) {
		p.setBrush(Qt::NoBrush);
		p.setPen(QPen(inactiveColor, strokeW, Qt::SolidLine, Qt::RoundCap));
		p.drawLine(QPointF(restStart, cy), QPointF(right, cy));
	}

	// Buffered / receivedTill segment (video player).
	if (clampedRecv > clampedVal && bufferedColor.alpha() > 0) {
		const auto recvX = left + span * clampedRecv;
		if (recvX > restStart) {
			p.setBrush(Qt::NoBrush);
			p.setPen(QPen(bufferedColor, strokeW, Qt::SolidLine, Qt::RoundCap));
			p.drawLine(QPointF(restStart, cy), QPointF(std::min(right, recvX), cy));
		}
	}

	// Active track (wavy sine or MD3 straight pill).
	if (activeEnd > left && activeColor.alpha() > 0) {
		p.setBrush(Qt::NoBrush);
		p.setPen(QPen(activeColor, strokeW, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		if (effAmp > 0.05) {
			const auto lambda = compactMini ? s(22) : s(30);
			const auto step = std::max(1.5, s(2));
#if QT_VERSION >= QT_VERSION_CHECK(5, 13, 0)
			scratchPath.clear();
#else
			scratchPath = QPainterPath();
#endif
			auto first = true;
			for (auto px = left; ; px += step) {
				const auto last = (px >= activeEnd);
				const auto cx = last ? activeEnd : px;
				// Taper smoothly at the two ends near 0 / handle for clean MD3 joins.
				const auto distStart = std::clamp((cx - left) / (lambda * 0.35), 0., 1.);
				const auto distEnd = std::clamp((activeEnd - cx) / (lambda * 0.35), 0., 1.);
				const auto env = std::min(distStart, distEnd);
				const auto y = cy + effAmp * env * std::sin(
					kSeekbarWaveTau * (cx - left) / lambda - wavePhase);
				if (first) {
					scratchPath.moveTo(cx, y);
					first = false;
				} else {
					scratchPath.lineTo(cx, y);
				}
				if (last) {
					break;
				}
			}
			p.drawPath(scratchPath);
		} else {
			p.drawLine(QPointF(left, cy), QPointF(activeEnd, cy));
		}
	}

	// Chapter / timestamp markers (video player).
	if (dividers && !dividers->empty()) {
		const auto tickW = std::max(1.5, s(2));
		const auto tickH = std::min(rect.height(), strokeW + s(4));
		p.setPen(Qt::NoPen);
		for (const auto pos : *dividers) {
			if (pos <= 0. || pos >= 1.) {
				continue;
			}
			const auto tx = left + span * pos;
			if (handleW > 0.5 && std::abs(tx - handleX) < (handleW * 0.5 + gap)) {
				continue;
			}
			const auto trackColor = (pos <= clampedVal) ? activeColor : inactiveColor;
			auto tickColor = EnsureContrastRatio(
				CurrentSurfaceTokens().onSurface,
				trackColor,
				3.0);
			tickColor.setAlphaF(0.75);
			p.setBrush(tickColor);
			p.drawRoundedRect(
				QRectF(tx - tickW * 0.5, cy - tickH * 0.5, tickW, tickH),
				tickW * 0.5,
				tickW * 0.5);
		}
	}

	// End stop indicator dot (MD3 style, non-compact only).
	if (!compactMini && !disabled && right > restStart + s(2) && activeColor.alpha() > 0) {
		p.setPen(Qt::NoPen);
		p.setBrush(activeColor);
		const auto dotR = std::max(1.0, std::min(s(2), strokeW * 0.45));
		p.drawEllipse(QPointF(right, cy), dotR, dotR);
	}

	// Indicator handle (Circle / vertical MD3 Bar).
	if (handleW > 0.5 && handleH > 0.5 && handleColor.alpha() > 0) {
		p.setPen(Qt::NoPen);
		p.setBrush(handleColor);
		if (style.indicator == SeekbarIndicator::Circle) {
			p.drawEllipse(QPointF(handleX, cy), handleW * 0.5, handleH * 0.5);
		} else if (style.indicator == SeekbarIndicator::Bar) {
			p.drawRoundedRect(
				QRectF(handleX - handleW * 0.5, cy - handleH * 0.5, handleW, handleH),
				handleW * 0.5,
				handleW * 0.5);
		}
	}

	p.restore();
}

LiquidGlassStyle CurrentLiquidGlassStyle() {
	struct Cache {
		bool valid = false;
		bool subscribed = false;
		bool usesDefaultTint = false;
		QRgb accentRgba = 0;
		LiquidGlassStyle style;
	};
	static Cache cache;
	auto &config = Config::Instance();
	static rpl::lifetime subscription;
	if (!cache.subscribed) {
		cache.subscribed = true;
		config.changes(
		) | rpl::filter([](const QString &key) {
			return key.startsWith(u"glass_"_q);
		}) | rpl::on_next([](const QString &) {
			cache.valid = false;
		}, subscription);
	}
	const auto accent = st::windowBgActive->c;
	const auto accentRgba = accent.rgba();
	if (cache.valid) {
		if (cache.usesDefaultTint && cache.accentRgba != accentRgba) {
			cache.style.tint = accent;
			cache.accentRgba = accentRgba;
		}
		return cache.style;
	}
	LiquidGlassStyle s;
	s.enabled = ConfigBoolDef(u"glass_enabled"_q, false);
	s.opacity = ClampedConfigInt(u"glass_opacity"_q, 38, 10, 95);
	s.blur = ClampedConfigInt(u"glass_blur"_q, 18, 0, 40);
	s.refraction = ClampedConfigInt(u"glass_refraction"_q, 35, 0, 100);
	s.index = ClampedConfigInt(u"glass_index"_q, 14, 10, 25);
	s.dispersion = ClampedConfigInt(u"glass_dispersion"_q, 30, 0, 100);
	s.rim = ClampedConfigInt(u"glass_rim"_q, 35, 0, 100);
	s.highlight = ClampedConfigInt(u"glass_highlight"_q, 35, 0, 100);
	s.shadow = ClampedConfigInt(u"glass_shadow"_q, 25, 0, 100);
	s.vibrancy = ClampedConfigInt(u"glass_vibrancy"_q, 50, 0, 100);
	s.tintAmount = ClampedConfigInt(u"glass_tint_amount"_q, 20, 0, 80);
	s.thickness = ClampedConfigInt(u"glass_thickness"_q, 65, 0, 100);
	s.previewLook = ClampedConfigInt(u"glass_preview_look"_q, 0, 0, 2);
	s.outlineStyle = ClampedConfigInt(u"glass_outline_style"_q, 0, 0, 3);
	const auto tintHex = String(u"glass_tint_color"_q);
	auto usesDefaultTint = false;
	if (!tintHex.isEmpty()) {
		const auto parsed = QColor(tintHex);
		if (parsed.isValid()) {
			s.tint = parsed;
		}
	}
	if (!s.tint.isValid()) {
		s.tint = accent;
		usesDefaultTint = true;
	}
	cache.style = s;
	cache.usesDefaultTint = usesDefaultTint;
	cache.accentRgba = accentRgba;
	cache.valid = true;
	return cache.style;
}

QColor LiquidGlassPanelBaseColor(
		const LiquidGlassStyle &style,
		const QColor &baseColor) {
	const auto base = baseColor.isValid() ? baseColor : st::windowBg->c;
	if (!style.enabled) {
		return base;
	}
	const auto dark = (RelativeLuminance(st::windowBg->c) < kWcagLuminanceThreshold);
	const auto opNorm = std::clamp(style.opacity / 100., 0.0, 1.0);
	const auto airiness = 1.0 - opNorm;
	auto out = dark
		? Mix(base, QColor(255, 255, 255), 0.025 + 0.035 * airiness)
		: ((RelativeLuminance(base) < 0.90)
			? Mix(base, QColor(255, 255, 255), 0.22 + 0.24 * airiness)
			: Mix(base, st::windowBgActive->c, 0.018 + 0.018 * airiness));
	if (style.tintAmount > 0 && style.tint.isValid()) {
		const auto tintAlpha = (style.tintAmount / 100.) * 0.18;
		out = Mix(out, style.tint, tintAlpha);
	}
	out.setAlpha(255);
	return out;
}

void PaintLiquidGlassDockedBar(
		QPainter &p,
		const QRectF &rect,
		const LiquidGlassStyle &style,
		const QColor &baseColor,
		Qt::Edges dividerEdges) {
	if (rect.width() <= 0. || rect.height() <= 0.) {
		return;
	}
	const auto surface = LiquidGlassPanelBaseColor(style, baseColor);
	p.fillRect(rect, surface);
	if (style.enabled && style.highlight > 0) {
		const auto dark = (RelativeLuminance(st::windowBg->c) < kWcagLuminanceThreshold);
		const auto hlK = std::clamp(style.highlight / 100., 0.0, 1.0);
		const auto sheenH = std::min(rect.height(), style::ConvertScaleExact(24.0));
		if (sheenH > 1.0) {
			QLinearGradient sheen(rect.topLeft(), QPointF(rect.left(), rect.top() + sheenH));
			auto top = QColor(255, 255, 255);
			top.setAlphaF((dark ? 0.045 : 0.24) * hlK);
			auto zero = QColor(255, 255, 255, 0);
			sheen.setColorAt(0.0, top);
			sheen.setColorAt(1.0, zero);
			p.fillRect(QRectF(rect.left(), rect.top(), rect.width(), sheenH), sheen);
		}
	}
	if (dividerEdges == Qt::Edges{}) {
		return;
	}
	const auto line = style.enabled
		? std::max(0.75, style::ConvertScaleExact(0.75))
		: float64(std::max(1, st::lineWidth));
	auto divider = style.enabled
		? ((RelativeLuminance(st::windowBg->c) < kWcagLuminanceThreshold)
			? QColor(255, 255, 255, 18)
			: QColor(0, 0, 0, 16))
		: st::shadowFg->c;
	if (divider.alpha() <= 0) {
		divider = st::windowFg->c;
		divider.setAlphaF(0.08);
	}
	if (dividerEdges & Qt::TopEdge) {
		p.fillRect(QRectF(rect.left(), rect.top(), rect.width(), line), divider);
	}
	if (dividerEdges & Qt::BottomEdge) {
		p.fillRect(QRectF(rect.left(), rect.bottom() - line, rect.width(), line), divider);
	}
	if (dividerEdges & Qt::LeftEdge) {
		p.fillRect(QRectF(rect.left(), rect.top(), line, rect.height()), divider);
	}
	if (dividerEdges & Qt::RightEdge) {
		p.fillRect(QRectF(rect.right() - line, rect.top(), line, rect.height()), divider);
	}
}

namespace {

void SeparableBoxBlurPass(QImage &img, int boxRadius) {
	const auto w = img.width();
	const auto h = img.height();
	if (w < 2 || h < 2 || boxRadius < 1) {
		return;
	}
	const auto r = std::clamp(boxRadius, 1, 24);
	const auto div = 2 * r + 1;
	const auto half = div >> 1;
	std::vector<QRgb> buf(std::size_t(w) * std::size_t(h));

	// Horizontal pass into buf.
	for (auto y = 0; y < h; ++y) {
		const auto *src = reinterpret_cast<const QRgb*>(img.constScanLine(y));
		auto *dst = buf.data() + std::size_t(y) * std::size_t(w);
		auto sumA = 0;
		auto sumR = 0;
		auto sumG = 0;
		auto sumB = 0;
		for (auto i = -r; i <= r; ++i) {
			const auto px = src[std::clamp(i, 0, w - 1)];
			sumA += qAlpha(px);
			sumR += qRed(px);
			sumG += qGreen(px);
			sumB += qBlue(px);
		}
		for (auto x = 0; x < w; ++x) {
			dst[x] = qRgba(
				(sumR + half) / div,
				(sumG + half) / div,
				(sumB + half) / div,
				(sumA + half) / div);
			const auto addPx = src[std::min(x + r + 1, w - 1)];
			const auto subPx = src[std::max(x - r, 0)];
			sumA += qAlpha(addPx) - qAlpha(subPx);
			sumR += qRed(addPx) - qRed(subPx);
			sumG += qGreen(addPx) - qGreen(subPx);
			sumB += qBlue(addPx) - qBlue(subPx);
		}
	}

	// Vertical pass from buf back into img.
	for (auto x = 0; x < w; ++x) {
		auto sumA = 0;
		auto sumR = 0;
		auto sumG = 0;
		auto sumB = 0;
		for (auto i = -r; i <= r; ++i) {
			const auto px = buf[std::size_t(std::clamp(i, 0, h - 1)) * std::size_t(w) + std::size_t(x)];
			sumA += qAlpha(px);
			sumR += qRed(px);
			sumG += qGreen(px);
			sumB += qBlue(px);
		}
		for (auto y = 0; y < h; ++y) {
			auto *dstLine = reinterpret_cast<QRgb*>(img.scanLine(y));
			dstLine[x] = qRgba(
				(sumR + half) / div,
				(sumG + half) / div,
				(sumB + half) / div,
				(sumA + half) / div);
			const auto addPx = buf[std::size_t(std::min(y + r + 1, h - 1)) * std::size_t(w) + std::size_t(x)];
			const auto subPx = buf[std::size_t(std::max(y - r, 0)) * std::size_t(w) + std::size_t(x)];
			sumA += qAlpha(addPx) - qAlpha(subPx);
			sumR += qRed(addPx) - qRed(subPx);
			sumG += qGreen(addPx) - qGreen(subPx);
			sumB += qBlue(addPx) - qBlue(subPx);
		}
	}
}

[[nodiscard]] double SdfRoundedRect(
		double px,
		double py,
		double halfW,
		double halfH,
		double radius) {
	const auto qx = std::abs(px) - halfW + radius;
	const auto qy = std::abs(py) - halfH + radius;
	const auto ox = std::max(qx, 0.0);
	const auto oy = std::max(qy, 0.0);
	return std::hypot(ox, oy) + std::min(std::max(qx, qy), 0.0) - radius;
}

[[nodiscard]] QRgb SampleBilinearPremul(
		const QImage &img,
		double u,
		double v) {
	const auto maxX = img.width() - 1;
	const auto maxY = img.height() - 1;
	const auto x = std::clamp(u, 0.0, double(maxX));
	const auto y = std::clamp(v, 0.0, double(maxY));
	const auto x0 = int(x);
	const auto y0 = int(y);
	const auto x1 = std::min(x0 + 1, maxX);
	const auto y1 = std::min(y0 + 1, maxY);
	const auto fx = x - x0;
	const auto fy = y - y0;
	const auto *row0 = reinterpret_cast<const QRgb*>(img.constScanLine(y0));
	const auto *row1 = reinterpret_cast<const QRgb*>(img.constScanLine(y1));
	const auto p00 = row0[x0];
	const auto p10 = row0[x1];
	const auto p01 = row1[x0];
	const auto p11 = row1[x1];
	const auto w00 = (1.0 - fx) * (1.0 - fy);
	const auto w10 = fx * (1.0 - fy);
	const auto w01 = (1.0 - fx) * fy;
	const auto w11 = fx * fy;
	const auto lerpCh = [&](int shift) {
		const auto val = ((p00 >> shift) & 0xFF) * w00
			+ ((p10 >> shift) & 0xFF) * w10
			+ ((p01 >> shift) & 0xFF) * w01
			+ ((p11 >> shift) & 0xFF) * w11;
		return std::clamp(int(std::lround(val)), 0, 255);
	};
	return qRgba(lerpCh(16), lerpCh(8), lerpCh(0), lerpCh(24));
}

// CPU port of MoltenGram Android solegram_glass_shader.agsl:
// SDF bevel Snell refraction + 5-tap spectral dispersion + directional Fresnel rim & far shade.
[[nodiscard]] QImage ApplyOpticalGlassRefraction(
		const QImage &backdrop,
		const QRectF &srcRect,
		double radiusLogical,
		double rectWidthLogical,
		const LiquidGlassStyle &style) {
	const auto srcAligned = srcRect.toAlignedRect().intersected(backdrop.rect());
	if (srcAligned.width() < 4 || srcAligned.height() < 4) {
		return QImage();
	}
	const auto maxDim = 220.0;
	const auto longest = double(std::max(srcAligned.width(), srcAligned.height()));
	const auto scale = std::min(1.0, maxDim / longest);
	const auto outW = std::max(4, int(std::lround(srcAligned.width() * scale)));
	const auto outH = std::max(4, int(std::lround(srcAligned.height() * scale)));
	const auto cropped = backdrop.copy(srcAligned)
		.convertToFormat(QImage::Format_ARGB32_Premultiplied)
		.scaled(outW, outH, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

	auto out = QImage(outW, outH, QImage::Format_ARGB32_Premultiplied);
	const auto halfW = outW * 0.5;
	const auto halfH = outH * 0.5;
	const auto minSide = std::min(double(outW), double(outH));
	const auto pxPerLogical = (rectWidthLogical > 1.0)
		? (outW / rectWidthLogical)
		: 1.0;
	const auto rPx = std::clamp(radiusLogical * pxPerLogical, 0.0, minSide * 0.5);
	const auto thicknessScale = std::clamp(style.thickness / 100.0, 0.0, 1.5);
	const auto baseThick = 11.0 * pxPerLogical * thicknessScale;
	const auto maxThick = std::min(
		minSide / 5.0 * std::max(1.0, thicknessScale),
		minSide / 2.5);
	const auto safeThickness = std::max(1.5, std::min(baseThick, maxThick));
	const auto refrIntensity = (style.refraction / 100.0) * 0.75;
	const auto ior = 1.0 + std::max(0, style.index - 10) * 0.1;
	const auto eta = 1.0 / std::max(1.0, ior);
	const auto disp = style.dispersion / 200.0;
	const auto rimStrength = (style.outlineStyle == 3)
		? 0.0
		: std::clamp(style.rim / 100.0, 0.0, 1.0);
	const auto rimBoost = (style.outlineStyle == 1)
		? 1.15
		: (style.outlineStyle == 2 ? 1.05 : 1.0);
	const auto lineK = (0.2 + 0.55 * rimStrength) * rimBoost;
	const auto glowK = (0.05 + 0.25 * rimStrength) * rimBoost;
	const auto maxOffset = std::max(minSide * 0.75, safeThickness * 4.0);
	const auto maxDisp = std::max(safeThickness * 0.35, 3.5);
	const auto lightDir = -0.70710678;

	for (auto y = 0; y < outH; ++y) {
		auto *dstLine = reinterpret_cast<QRgb*>(out.scanLine(y));
		const auto py = (y + 0.5) - halfH;
		for (auto x = 0; x < outW; ++x) {
			const auto px = (x + 0.5) - halfW;
			const auto sdRaw = SdfRoundedRect(px, py, halfW, halfH, rPx);
			const auto sd = std::min(sdRaw, 0.0);
			auto u = x + 0.5;
			auto v = y + 0.5;
			auto offX = 0.0;
			auto offY = 0.0;
			auto edge = 0.0;
			auto nx = 0.0;
			auto ny = -1.0;

			if (rPx >= 1.5 && (refrIntensity > 0.001 || rimStrength > 0.001)) {
				const auto sdX = SdfRoundedRect(px + 0.5, py, halfW, halfH, rPx)
					- SdfRoundedRect(px - 0.5, py, halfW, halfH, rPx);
				const auto sdY = SdfRoundedRect(px, py + 0.5, halfW, halfH, rPx)
					- SdfRoundedRect(px, py - 0.5, halfW, halfH, rPx);
				const auto gLen = std::hypot(sdX, sdY);
				if (gLen > 0.0001) {
					nx = sdX / gLen;
					ny = sdY / gLen;
				}
			}

			if (rPx >= 1.5 && refrIntensity > 0.001 && sd > -safeThickness) {
				const auto nCos = std::clamp((safeThickness + sd) / safeThickness, 0.0, 1.0);
				const auto nCosSoft = nCos * 0.96;
				const auto nSin = std::sqrt(std::max(1.0 - nCosSoft * nCosSoft, 0.02));
				const auto normX = nx * nCosSoft;
				const auto normY = ny * nCosSoft;
				const auto normZ = nSin;
				const auto normLen = std::sqrt(normX * normX + normY * normY + normZ * normZ);
				const auto nnx = normX / normLen;
				const auto nny = normY / normLen;
				const auto nnz = normZ / normLen;
				// refract((0, 0, -1), normal, eta)
				const auto dotNI = -nnz;
				const auto k = 1.0 - eta * eta * (1.0 - dotNI * dotNI);
				if (k > 0.0) {
					const auto scaleN = eta * dotNI + std::sqrt(k);
					const auto refrX = -scaleN * nnx;
					const auto refrY = -scaleN * nny;
					const auto refrZ = -eta - scaleN * nnz;
					const auto h = std::sqrt(std::max(sd * (-2.0 * safeThickness - sd), 0.0));
					const auto refrLen = (h + 8.0 * safeThickness) / std::max(-refrZ, 0.15);
					offX = refrX * refrLen * refrIntensity;
					offY = refrY * refrLen * refrIntensity;
					const auto offLen = std::hypot(offX, offY);
					if (offLen > maxOffset) {
						const auto s = maxOffset / offLen;
						offX *= s;
						offY *= s;
					}
					u += offX;
					v += offY;
				}
				edge = nCos;
			}

			const auto minU = 0.5;
			const auto maxU = outW - 0.5;
			const auto minV = 0.5;
			const auto maxV = outH - 0.5;
			u = std::clamp(u, minU, maxU);
			v = std::clamp(v, minV, maxV);

			const auto cCenter = SampleBilinearPremul(cropped, u, v);
			auto outR = double(qRed(cCenter));
			auto outG = double(qGreen(cCenter));
			auto outB = double(qBlue(cCenter));
			auto outA = double(qAlpha(cCenter));

			if (disp > 0.001 && (offX != 0.0 || offY != 0.0) && sdRaw < 0.0) {
				auto dX = offX * disp;
				auto dY = offY * disp;
				const auto dLen = std::hypot(dX, dY);
				if (dLen > maxDisp) {
					const auto s = maxDisp / dLen;
					dX *= s;
					dY *= s;
				}
				const auto c0 = SampleBilinearPremul(cropped, std::clamp(u + dX, minU, maxU), std::clamp(v + dY, minV, maxV));
				const auto c1 = SampleBilinearPremul(cropped, std::clamp(u + dX * 0.5, minU, maxU), std::clamp(v + dY * 0.5, minV, maxV));
				const auto c3 = SampleBilinearPremul(cropped, std::clamp(u - dX * 0.5, minU, maxU), std::clamp(v - dY * 0.5, minV, maxV));
				const auto c4 = SampleBilinearPremul(cropped, std::clamp(u - dX, minU, maxU), std::clamp(v - dY, minV, maxV));
				outR = qRed(c0) * 0.45 + qRed(c1) * 0.35 + outR * 0.20;
				outG = qGreen(c1) * 0.20 + outG * 0.55 + qGreen(c3) * 0.25;
				outB = outB * 0.10 + qBlue(c3) * 0.40 + qBlue(c4) * 0.50;
				outA = qAlpha(c0) * 0.15 + qAlpha(c1) * 0.20 + outA * 0.30 + qAlpha(c3) * 0.20 + qAlpha(c4) * 0.15;
				outR = std::min(outR, outA);
				outG = std::min(outG, outA);
				outB = std::min(outB, outA);
			}

			if (rimStrength > 0.001 && sdRaw < 0.0 && (edge > 0.0 || -sd < 3.0)) {
				const auto facing = nx * lightDir + ny * lightDir;
				const auto lit = 0.3 + 0.7 * facing * facing;
				const auto near = (facing > 0.0) ? 1.0 : 0.7;
				const auto tOut = std::clamp((-sd - 0.8) / 2.0, 0.0, 1.0);
				const auto smoothOut = tOut * tOut * (3.0 - 2.0 * tOut);
				const auto outline = 1.0 - smoothOut;
				const auto e2 = edge * edge;
				const auto spec = std::clamp((lineK * outline + glowK * e2 * e2) * lit * near, 0.0, 1.0);
				// Screen blend (premultiplied): luminous on dark, delicate on light.
				outR = outR + spec * (outA - outR);
				outG = outG + spec * (outA - outG);
				outB = outB + spec * (outA - outB);
				const auto far = (facing < 0.0) ? -facing : 0.0;
				const auto shade = 1.0 - 0.07 * rimStrength * far * e2;
				outR *= shade;
				outG *= shade;
				outB *= shade;
			}

			const auto a = std::clamp(int(std::lround(outA)), 0, 255);
			const auto r = std::clamp(int(std::lround(outR)), 0, a);
			const auto g = std::clamp(int(std::lround(outG)), 0, a);
			const auto b = std::clamp(int(std::lround(outB)), 0, a);
			dstLine[x] = qRgba(r, g, b, a);
		}
	}
	return out;
}

} // namespace

QImage BlurBackdrop(
		const QImage &source,
		int blurRadius,
		int vibrancyPct) {
	if (source.isNull()) {
		return QImage();
	}
	const auto radius = std::clamp(blurRadius, 0, 48);
	const auto vibrancy = std::clamp(vibrancyPct, 0, 100);
	const auto dpr = source.devicePixelRatio();
	const auto origSize = source.size();

	const auto applyVibrancy = [&](QImage img) -> QImage {
		if (vibrancy == 50 || img.isNull()) {
			return img;
		}
		auto adjusted = img.convertToFormat(QImage::Format_ARGB32);
		const auto delta = (vibrancy - 50) / 50.0;
		const auto scaleFP = std::clamp(
			int(std::lround((1.0 + delta * 0.55) * 256.0)),
			0,
			512);
		for (auto y = 0; y < adjusted.height(); ++y) {
			auto *line = reinterpret_cast<QRgb*>(adjusted.scanLine(y));
			for (auto x = 0; x < adjusted.width(); ++x) {
				const auto px = line[x];
				const auto a = qAlpha(px);
				if (a == 0) {
					continue;
				}
				const auto r = qRed(px);
				const auto g = qGreen(px);
				const auto b = qBlue(px);
				const auto luma = (77 * r + 150 * g + 29 * b + 128) >> 8;
				const auto nr = std::clamp(
					luma + (((r - luma) * scaleFP) >> 8),
					0,
					255);
				const auto ng = std::clamp(
					luma + (((g - luma) * scaleFP) >> 8),
					0,
					255);
				const auto nb = std::clamp(
					luma + (((b - luma) * scaleFP) >> 8),
					0,
					255);
				line[x] = qRgba(nr, ng, nb, a);
			}
		}
		return adjusted;
	};

	if (radius <= 0) {
		auto out = applyVibrancy(source);
		out.setDevicePixelRatio(dpr);
		return out;
	}

	const auto factor = std::clamp(1.0 / (1.0 + radius / 14.0), 0.25, 1.0);
	const auto smallW = std::max(8, int(std::lround(origSize.width() * factor)));
	const auto smallH = std::max(8, int(std::lround(origSize.height() * factor)));
	auto small = source.scaled(
		smallW,
		smallH,
		Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation)
		.convertToFormat(QImage::Format_ARGB32_Premultiplied);

	const auto boxRadius = std::clamp(int(std::lround(radius * factor * 0.5)), 1, 16);
	const auto passes = (radius >= 8) ? 3 : 2;
	for (auto pass = 0; pass < passes; ++pass) {
		SeparableBoxBlurPass(small, boxRadius);
	}

	small = applyVibrancy(std::move(small));
	auto out = small.scaled(
		origSize,
		Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation);
	out.setDevicePixelRatio(dpr);
	return out;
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
	const auto isFloating = (clampedRadius > 0.5);
	auto path = QPainterPath();
	path.addRoundedRect(rect, clampedRadius, clampedRadius);

	const auto dark = (RelativeLuminance(st::windowBg->c) < kWcagLuminanceThreshold);
	if (isFloating && style.shadow > 0) {
		const auto shadowK = style.shadow / 100.;
		const auto yOff1 = style::ConvertScaleExact(1.0);
		const auto yOff2 = style::ConvertScaleExact(2.0);
		const auto shadowBase = st::shadowFg->c;
		const auto baseAlpha = dark ? 0.032 : 0.024;
		for (auto i = 3; i >= 1; --i) {
			const auto spread = i * style::ConvertScaleExact(1.6);
			auto shadowPath = QPainterPath();
			shadowPath.addRoundedRect(
				rect.adjusted(-spread, -spread + yOff1, spread, spread + yOff2),
				clampedRadius + spread,
				clampedRadius + spread);
			auto sc = shadowBase;
			sc.setAlphaF(baseAlpha * shadowK * (4 - i) / 3.);
			p.fillPath(shadowPath, sc);
		}
	}

	p.save();
	p.setClipPath(path, Qt::IntersectClip);

	const auto hasBackdrop = backdrop && !backdrop->isNull()
		&& !backdropRegion.isEmpty();
	auto opticalApplied = false;
	if (hasBackdrop) {
		const auto imgDpr = (backdrop->devicePixelRatio() > 0.)
			? backdrop->devicePixelRatio()
			: 1.;
		auto src = QRectF(
			backdropRegion.x() * imgDpr,
			backdropRegion.y() * imgDpr,
			backdropRegion.width() * imgDpr,
			backdropRegion.height() * imgDpr)
			.intersected(QRectF(QPointF(0., 0.), QSizeF(backdrop->size())));
		if (!src.isEmpty()) {
			if (isFloating && (style.refraction > 0 || style.dispersion > 0 || style.rim > 0)) {
				auto refracted = ApplyOpticalGlassRefraction(
					*backdrop,
					src,
					clampedRadius,
					rect.width(),
					style);
				if (!refracted.isNull()) {
					p.setRenderHint(QPainter::SmoothPixmapTransform, true);
					p.drawImage(rect, refracted);
					opticalApplied = true;
				}
			}
			if (!opticalApplied) {
				p.setRenderHint(QPainter::SmoothPixmapTransform, true);
				p.drawImage(rect, *backdrop, src);
			}
		}
	}

	const auto opNorm = std::clamp(style.opacity / 100., 0.0, 1.0);
	const auto thicknessK = 0.65 + (style.thickness / 100.) * 0.70;
	const auto lookVeilScale = (style.previewLook == 1)
		? 0.58
		: (style.previewLook == 2 ? 0.85 : 1.0);
	const auto specularWhite = QColor(255, 255, 255);
	if (hasBackdrop) {
		auto baseColor = st::windowBg->c;
		const auto veilAlpha = std::clamp(
			(0.06 + opNorm * (dark ? 0.16 : 0.18)) * lookVeilScale,
			0.03,
			0.28);
		baseColor.setAlphaF(veilAlpha);
		p.fillPath(path, baseColor);
	} else {
		// Airy optical frosted glass fill matching Android SolegramGlass (no muddy gray slab).
		auto baseColor = dark
			? Mix(st::windowBg->c, CurrentSurfaceTokens().surfaceContainerHigh, 0.32)
			: Mix(st::windowBg->c, specularWhite, 0.38);
		const auto fillAlpha = dark
			? std::clamp((0.26 + opNorm * 0.28) * lookVeilScale, 0.14, 0.60)
			: std::clamp((0.34 + opNorm * 0.26) * lookVeilScale, 0.18, 0.66);
		baseColor.setAlphaF(fillAlpha);
		p.fillPath(path, baseColor);

		QLinearGradient innerLum(rect.topLeft(), rect.bottomRight());
		auto topLum = specularWhite;
		topLum.setAlphaF(dark ? 0.08 : 0.22);
		auto midLum = specularWhite;
		midLum.setAlphaF(dark ? 0.015 : 0.04);
		auto botLum = QColor(dark ? 0 : 255, dark ? 0 : 255, dark ? 0 : 255);
		botLum.setAlphaF(dark ? 0.05 : 0.08);
		innerLum.setColorAt(0.0, topLum);
		innerLum.setColorAt(0.45, midLum);
		innerLum.setColorAt(1.0, botLum);
		p.fillPath(path, innerLum);
	}

	if (style.tintAmount > 0 && style.tint.isValid()) {
		auto tintColor = style.tint;
		tintColor.setAlphaF((style.tintAmount / 100.) * (hasBackdrop ? 0.22 : 0.24));
		p.fillPath(path, tintColor);
	}

	if (isFloating && !opticalApplied && style.refraction > 0) {
		const auto refrK = style.refraction / 100.;
		const auto rimWidth = std::max(0.75, style::ConvertScaleExact(0.75 * thicknessK));
		const auto inset = rimWidth * 0.5;
		QLinearGradient refrGrad(rect.topLeft(), rect.bottomRight());
		auto edgeLight = specularWhite;
		edgeLight.setAlphaF(dark ? (0.09 + 0.06 * refrK) : (0.18 + 0.14 * refrK));
		auto edgeClear = QColor(255, 255, 255, 0);
		auto bottomShade = dark ? QColor(0, 0, 0) : specularWhite;
		bottomShade.setAlphaF(dark ? (0.05 + 0.04 * refrK) : (0.08 + 0.05 * refrK));
		refrGrad.setColorAt(0.0, edgeLight);
		refrGrad.setColorAt(0.32, edgeClear);
		refrGrad.setColorAt(0.72, edgeClear);
		refrGrad.setColorAt(1.0, bottomShade);
		p.setPen(QPen(QBrush(refrGrad), rimWidth));
		p.setBrush(Qt::NoBrush);
		p.drawRoundedRect(
			rect.adjusted(inset, inset, -inset, -inset),
			std::max(0.0, clampedRadius - inset),
			std::max(0.0, clampedRadius - inset));
	}

	if (style.highlight > 0) {
		const auto hlK = style.highlight / 100.;
		QLinearGradient sheen(rect.topLeft(), QPointF(rect.left(), rect.bottom()));
		auto topWhite = specularWhite;
		topWhite.setAlphaF((dark ? 0.09 : 0.18) * hlK);
		auto midWhite = specularWhite;
		midWhite.setAlphaF((dark ? 0.02 : 0.04) * hlK);
		auto zero = QColor(255, 255, 255, 0);
		sheen.setColorAt(0.0, topWhite);
		sheen.setColorAt(0.24, midWhite);
		sheen.setColorAt(0.42, zero);
		p.fillPath(path, sheen);
	}

	p.restore();
	if (isFloating && !opticalApplied && style.rim > 0 && style.outlineStyle != 3) {
		const auto rimK = style.rim / 100.;
		const auto glowMode = (style.outlineStyle == 2);
		const auto crispMode = (style.outlineStyle == 1);
		if (glowMode) {
			auto outerGlow = style.tint.isValid() ? style.tint : specularWhite;
			outerGlow.setAlphaF((dark ? 0.10 : 0.14) * rimK);
			p.setPen(QPen(outerGlow, style::ConvertScaleExact(1.6 * thicknessK)));
			p.setBrush(Qt::NoBrush);
			p.drawPath(path);
		}
		QLinearGradient rimGrad(rect.topLeft(), rect.bottomRight());
		const auto boost = crispMode ? 1.15 : (glowMode ? 1.05 : 1.0);
		auto c1 = specularWhite;
		c1.setAlphaF(std::min(1.0, (dark ? 0.22 : 0.42) * rimK * boost));
		auto c2 = specularWhite;
		c2.setAlphaF(std::min(1.0, (dark ? 0.025 : 0.04) * rimK * boost));
		auto c3 = style.tint.isValid()
			? Mix(specularWhite, style.tint, glowMode ? 0.45 : 0.20)
			: specularWhite;
		c3.setAlphaF(std::min(1.0, (dark ? 0.11 : 0.22) * rimK * boost));
		rimGrad.setColorAt(0.0, c1);
		rimGrad.setColorAt(0.5, c2);
		rimGrad.setColorAt(1.0, c3);
		const auto penW = std::max(
			0.75,
			style::ConvertScaleExact((crispMode ? 1.0 : 0.75) * thicknessK));
		p.setPen(QPen(QBrush(rimGrad), penW));
		p.setBrush(Qt::NoBrush);
		p.drawPath(path);
	} else if (isFloating && opticalApplied && style.outlineStyle == 2 && style.rim > 0) {
		const auto rimK = style.rim / 100.;
		auto outerGlow = style.tint.isValid() ? style.tint : specularWhite;
		outerGlow.setAlphaF((dark ? 0.10 : 0.14) * rimK);
		p.setPen(QPen(outerGlow, style::ConvertScaleExact(1.6 * thicknessK)));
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
	const auto switchStyle = std::clamp(Int(u"md3_switch_style"_q), 0, 2);
	const auto switchSize = std::clamp(Int(u"md3_switch_size"_q), 0, 2);
	const auto muted = Bool(u"md3_switches_muted"_q);
	const auto sizeScale = (switchSize == 0) ? 0.84 : (switchSize == 2 ? 1.16 : 1.0);
	const auto spec = GetSwitchSpec();
	const auto trackW = spec.trackWidth * sizeScale;
	const auto trackH = spec.trackHeight * sizeScale;
	const auto radius = trackH / 2.;
	const auto r = QRectF(
		rect.left(),
		rect.center().y() - trackH / 2.,
		trackW,
		trackH);
	const auto dark = (RelativeLuminance(st::windowBg->c) < kWcagLuminanceThreshold);
	const auto activeTrack = muted
		? Mix(tokens.primary, tokens.surfaceContainerHighest, dark ? 0.35 : 0.30)
		: tokens.primary;
	const auto inactiveTrack = (switchStyle == 2)
		? Mix(tokens.surfaceContainerHighest, tokens.outline, 0.25)
		: tokens.surfaceContainerHighest;

	if (switchStyle == 1) {
		// Telegram Classic slim track + protruding circular thumb.
		const auto slimH = trackH * 0.48;
		const auto slimR = QRectF(r.left() + 2., r.center().y() - slimH / 2., trackW - 4., slimH);
		p.setPen(Qt::NoPen);
		p.setBrush(checked ? Mix(activeTrack, st::windowBg->c, 0.40) : Mix(tokens.outline, st::windowBg->c, 0.45));
		p.drawRoundedRect(slimR, slimH / 2., slimH / 2.);
		const auto thumbD = trackH * (pressed ? 0.86 : 0.78);
		const auto tx = checked ? (r.right() - thumbD) : r.left();
		const auto ty = r.center().y() - thumbD / 2.;
		const auto thumbRect = QRectF(tx, ty, thumbD, thumbD);
		p.setBrush(checked ? activeTrack : tokens.surfaceContainerLowest);
		p.setPen(checked ? Qt::NoPen : QPen(tokens.outline, std::max(1.0, 1.5 * sizeScale)));
		p.drawEllipse(thumbRect);
		if (hovered) {
			PaintStateLayer(p, thumbRect.adjusted(-5., -5., 5., 5.), checked ? activeTrack : tokens.onSurface, StateLayer::Hover, (thumbD + 10.) / 2.);
		}
		return;
	}

	if (switchStyle == 2) {
		// iOS smooth borderless pill + crisp white thumb with soft elevation shadow.
		p.setPen(Qt::NoPen);
		p.setBrush(checked ? (muted ? Mix(activeTrack, QColor(0x34, 0xC7, 0x59), 0.35) : QColor(0x34, 0xC7, 0x59)) : inactiveTrack);
		p.drawRoundedRect(r, radius, radius);
		const auto pad = 2.5 * sizeScale;
		const auto thumbD = trackH - pad * 2.;
		const auto thumbW = pressed ? (thumbD * 1.18) : thumbD;
		const auto tx = checked ? (r.right() - pad - thumbW) : (r.left() + pad);
		const auto ty = r.top() + pad;
		const auto thumbRect = QRectF(tx, ty, thumbW, thumbD);
		p.setBrush(QColor(0, 0, 0, 34));
		p.drawRoundedRect(thumbRect.translated(0., 1.2 * sizeScale), thumbD / 2., thumbD / 2.);
		p.setBrush(QColor(255, 255, 255));
		p.drawRoundedRect(thumbRect, thumbD / 2., thumbD / 2.);
		if (hovered) {
			PaintStateLayer(p, thumbRect.adjusted(-4., -4., 4., 4.), checked ? activeTrack : tokens.onSurface, StateLayer::Hover, (thumbD + 8.) / 2.);
		}
		return;
	}

	// MD3 Expressive (Android Material3SwitchHelper parity with animated check/cross glyph).
	if (checked) {
		p.setPen(Qt::NoPen);
		p.setBrush(activeTrack);
		p.drawRoundedRect(r, radius, radius);
	} else {
		const auto strokeW = std::max(1.2, 2.0 * sizeScale);
		p.setPen(QPen(tokens.outline, strokeW));
		p.setBrush(tokens.surfaceContainerHighest);
		p.drawRoundedRect(
			r.adjusted(strokeW * 0.5, strokeW * 0.5, -strokeW * 0.5, -strokeW * 0.5),
			radius - strokeW * 0.5,
			radius - strokeW * 0.5);
	}

	const auto thumbSize = (pressed
		? spec.thumbPressedSize
		: (checked ? spec.thumbSelectedSize : spec.thumbUnselectedSize)) * sizeScale;
	const auto edgePad = (trackH - thumbSize) / 2.;
	const auto thumbX = checked ? (r.right() - edgePad - thumbSize) : (r.left() + edgePad);
	const auto thumbY = r.top() + edgePad;
	const auto thumbRect = QRectF(thumbX, thumbY, thumbSize, thumbSize);

	p.setPen(Qt::NoPen);
	p.setBrush(checked ? tokens.onPrimary : tokens.outline);
	p.drawEllipse(thumbRect);

	// Check / Cross glyph inside thumb (matching Android Material3SwitchHelper).
	const auto cx = thumbRect.center().x();
	const auto cy = thumbRect.center().y();
	const auto gs = thumbSize * 0.24;
	QPen glyphPen(
		checked ? activeTrack : tokens.surfaceContainerHighest,
		std::max(1.2, 1.8 * sizeScale),
		Qt::SolidLine,
		Qt::RoundCap,
		Qt::RoundJoin);
	p.setPen(glyphPen);
	if (checked) {
		QPainterPath check;
		check.moveTo(cx - gs * 1.15, cy + gs * 0.08);
		check.lineTo(cx - gs * 0.30, cy + gs * 0.92);
		check.lineTo(cx + gs * 1.20, cy - gs * 0.85);
		p.drawPath(check);
	} else {
		p.drawLine(QPointF(cx - gs * 0.8, cy - gs * 0.8), QPointF(cx + gs * 0.8, cy + gs * 0.8));
		p.drawLine(QPointF(cx - gs * 0.8, cy + gs * 0.8), QPointF(cx + gs * 0.8, cy - gs * 0.8));
	}

	if (ConfigBoolDef(u"glass_enabled"_q, false)
		&& ConfigBoolDef(u"glass_controls"_q, true)) {
		QLinearGradient rim(r.topLeft(), r.bottomRight());
		rim.setColorAt(0., QColor(255, 255, 255, dark ? 44 : 72));
		rim.setColorAt(1., QColor(255, 255, 255, dark ? 10 : 20));
		p.setPen(QPen(QBrush(rim), 0.75));
		p.setBrush(Qt::NoBrush);
		p.drawRoundedRect(r.adjusted(0.4, 0.4, -0.4, -0.4), radius, radius);
	}

	if (hovered) {
		PaintStateLayer(
			p,
			thumbRect.adjusted(-6. * sizeScale, -6. * sizeScale, 6. * sizeScale, 6. * sizeScale),
			checked ? activeTrack : tokens.onSurface,
			StateLayer::Hover,
			(thumbSize + 12. * sizeScale) / 2.);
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
	const auto cfgTh = Int(u"md3_slider_thickness"_q);
	const auto thClamped = std::clamp((cfgTh >= 6) ? cfgTh : 14, 6, 20);
	const auto trackH = expressive
		? double(thClamped)
		: std::clamp(thClamped * 0.35, 3.0, 6.0);
	const auto muted = Bool(u"md3_switches_muted"_q);
	const auto dark = (RelativeLuminance(st::windowBg->c) < kWcagLuminanceThreshold);
	const auto activeColor = muted
		? Mix(tokens.primary, tokens.surfaceContainerHighest, dark ? 0.32 : 0.28)
		: tokens.primary;
	const auto cy = rect.center().y();
	const auto trackRect = QRectF(rect.left(), cy - trackH / 2., rect.width(), trackH);
	const auto clampedProg = std::clamp(progress, 0., 1.);
	const auto activeW = trackRect.width() * clampedProg;
	const auto gap = expressive ? spec.stopIndicatorGap : 0.;
	const auto handleX = trackRect.left() + activeW;
	const auto leftEnd = expressive ? std::max(trackRect.left(), handleX - gap) : handleX;
	const auto inactiveStart = expressive ? std::min(trackRect.right(), handleX + gap) : handleX;
	const auto inactiveW = std::max(0., trackRect.right() - inactiveStart);

	p.setPen(Qt::NoPen);
	if (leftEnd > trackRect.left()) {
		p.setBrush(activeColor);
		p.drawRoundedRect(
			QRectF(trackRect.left(), trackRect.top(), leftEnd - trackRect.left(), trackH),
			trackH / 2.,
			trackH / 2.);
	}
	if (inactiveW > 0.) {
		p.setBrush(tokens.surfaceContainerHighest);
		p.drawRoundedRect(
			QRectF(inactiveStart, trackRect.top(), inactiveW, trackH),
			trackH / 2.,
			trackH / 2.);
		if (expressive && clampedProg < 0.96 && inactiveW > 6.) {
			const auto dot = std::min(4.0, trackH * 0.45);
			p.setBrush(activeColor);
			p.drawEllipse(QPointF(trackRect.right() - trackH * 0.5, cy), dot * 0.5, dot * 0.5);
		}
	}

	if (expressive) {
		const auto thumbW = pressed ? 3.5 : spec.thumbWidthExpressive;
		const auto thumbH = std::max(trackH + 14., spec.thumbHeightExpressive);
		const auto thumbRect = QRectF(handleX - thumbW / 2., cy - thumbH / 2., thumbW, thumbH);
		if (hovered || pressed) {
			PaintStateLayer(
				p,
				thumbRect.adjusted(-6., -4., 6., 4.),
				activeColor,
				pressed ? StateLayer::Pressed : StateLayer::Hover,
				(thumbW + 12.) / 2.);
		}
		p.setBrush(activeColor);
		p.drawRoundedRect(thumbRect, thumbW / 2., thumbW / 2.);
	} else {
		const auto thumbR = pressed ? (spec.thumbRadiusStandard + 1.5) : spec.thumbRadiusStandard;
		const auto thumbRect = QRectF(handleX - thumbR, cy - thumbR, thumbR * 2., thumbR * 2.);
		if (hovered || pressed) {
			PaintStateLayer(
				p,
				thumbRect.adjusted(-6., -6., 6., 6.),
				activeColor,
				pressed ? StateLayer::Pressed : StateLayer::Hover,
				thumbR + 6.);
		}
		p.setBrush(activeColor);
		p.drawEllipse(thumbRect);
		if (ConfigBoolDef(u"glass_enabled"_q, false)
			&& ConfigBoolDef(u"glass_controls"_q, true)) {
			p.setPen(QPen(QColor(255, 255, 255, 56), 0.75));
			p.setBrush(Qt::NoBrush);
			p.drawEllipse(thumbRect.adjusted(0.4, 0.4, -0.4, -0.4));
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
	Exd::UiTweaks::ApplyCustomFont();
	const auto on = Enabled();
	style::SetMd3(on, on ? 1 : 0, false);
	style::SetMd3Grouped(on && Bool(u"md3_grouped"_q));
	style::SetMd3Icons(Icons());
	Ui::SetSmoothScroll(Bool(u"smooth_scroll"_q));
	Ui::SetMaterialSwitchStyle(on ? Int(u"md3_switch_style"_q) : 1);
	Ui::SetMaterialSwitchSize(on ? Int(u"md3_switch_size"_q) : 1);
	Ui::SetDividerStyle(on ? Int(u"divider_style"_q) : 0);
	Ui::SetGlassMenus(
		ConfigBoolDef(u"glass_enabled"_q, false)
			&& ConfigBoolDef(u"glass_menus"_q, true),
		ClampedConfigInt(u"glass_opacity"_q, 38, 10, 95));
	static auto smoothLifetime = rpl::lifetime();
	if (!smoothLifetime) {
		if (const auto app = QCoreApplication::instance()) {
			QObject::connect(app, &QCoreApplication::aboutToQuit, [] {
				smoothLifetime.destroy();
			});
		}
		Config::Instance().boolChanges(
			u"smooth_scroll"_q
		) | rpl::on_next([](bool enabled) {
			Ui::SetSmoothScroll(enabled);
		}, smoothLifetime);
		Config::Instance().changes(
		) | rpl::filter([](const QString &key) {
			return key == u"md3_monet_dynamic"_q
				|| key == u"md3_monet_color"_q
				|| key == u"md3_monet_palette"_q
				|| key == u"monet_true_amoled"_q
				|| key == u"monet_contrast_level"_q;
		}) | rpl::on_next([](const QString &) {
			ScheduleMonetReapply();
		}, smoothLifetime);
		Config::Instance().changes(
		) | rpl::filter([](const QString &key) {
			return key == u"md3"_q
				|| key == u"md3_switches"_q
				|| key == u"md3_switches_muted"_q
				|| key == u"md3_switch_style"_q
				|| key == u"md3_switch_size"_q
				|| key == u"divider_style"_q
				|| key == u"glass_enabled"_q
				|| key == u"glass_menus"_q
				|| key == u"glass_opacity"_q;
		}) | rpl::on_next([](const QString &) {
			const auto md3On = Enabled();
			Ui::SetMaterialSwitches(md3On && Bool(u"md3_switches"_q));
			Ui::SetMutedSwitches(md3On && Bool(u"md3_switches_muted"_q));
			Ui::SetMaterialSwitchStyle(md3On ? Int(u"md3_switch_style"_q) : 1);
			Ui::SetMaterialSwitchSize(md3On ? Int(u"md3_switch_size"_q) : 1);
			Ui::SetDividerStyle(md3On ? Int(u"divider_style"_q) : 0);
			Ui::SetGlassMenus(
				ConfigBoolDef(u"glass_enabled"_q, false)
					&& ConfigBoolDef(u"glass_menus"_q, true),
				ClampedConfigInt(u"glass_opacity"_q, 38, 10, 95));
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

bool Icons() {
	return Enabled() && Bool(u"md3_icons"_q);
}

bool Sliders() {
	return Enabled() && Bool(u"md3_sliders"_q);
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

bool PanelsGlass() {
	return false;
}

QColor PlaqueBg(QColor base) {
	if (!base.isValid()) {
		base = st::windowBg->c;
	}
	const auto lum = RelativeLuminance(base);
	if (lum < kWcagLuminanceThreshold) {
		return Mix(base, QColor(255, 255, 255), 0.065);
	}
	if (lum > 0.90) {
		return Mix(base, st::windowFg->c, 0.042);
	}
	return Mix(base, QColor(255, 255, 255), 0.65);
}

QColor PlaqueOutline(QColor base) {
	if (!base.isValid()) {
		base = st::windowBg->c;
	}
	const auto dark = (RelativeLuminance(base) < kWcagLuminanceThreshold);
	auto outline = dark ? QColor(255, 255, 255) : st::windowFg->c;
	outline.setAlphaF(dark ? 0.10 : 0.08);
	return outline;
}

void SetupBoxLinks(
		not_null<QWidget*> content,
		not_null<Window::SessionController*> controller,
		const char *property,
		Fn<QString(QString key)> link) {
	for (const auto child : content->findChildren<QWidget*>()) {
		const auto key = child->property(property).toString();
		if (key.isEmpty() || child->property("exdBoxLinkSet").toBool()) {
			continue;
		}
		child->setProperty("exdBoxLinkSet", true);
		const auto menu = std::make_shared<
			base::unique_qptr<Ui::PopupMenu>>();
		base::install_event_filter(child, [=](not_null<QEvent*> e) {
			if (e->type() != QEvent::ContextMenu) {
				return base::EventFilterResult::Continue;
			}
			const auto url = link(key);
			if (url.isEmpty()) {
				return base::EventFilterResult::Continue;
			}
			*menu = base::make_unique_q<Ui::PopupMenu>(
				child,
				st::popupMenuWithIcons);
			(*menu)->addAction(tr::lng_context_copy_link(tr::now), [=] {
				QGuiApplication::clipboard()->setText(url);
				controller->showToast(
					tr::lng_exd_settings_link_copied(tr::now));
			}, &st::menuIconLink);
			(*menu)->popup(QCursor::pos());
			return base::EventFilterResult::Cancel;
		});
	}
}

void ShowHomeSettingsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(tr::lng_exd_md3_home());
		const auto content = box->verticalLayout();
		const auto option = [=](const QString &key, rpl::producer<QString> title) {
			const auto button = AddOption(
				content,
				std::move(title),
				key,
				[](bool) { RepaintAll(); });
			button->setProperty("exdMd3Key", key);
			controller->checkHighlightControl(
				u"exd/md3/"_q + key.mid(4),
				button);
		};
		Ui::AddSkip(content);
		option(u"md3_home"_q, tr::lng_exd_md3_home());
		Ui::AddDividerText(content, tr::lng_exd_home_about());
		Ui::AddSkip(content);
		option(u"md3_home_clock"_q, tr::lng_exd_home_clock());
		option(u"md3_home_summary"_q, tr::lng_exd_md3_home_summary());
		option(u"md3_home_waiting"_q, tr::lng_exd_home_waiting());
		option(u"md3_home_reveal"_q, tr::lng_exd_home_keep());
		Ui::AddSkip(content);
		option(u"md3_home_recommendations"_q, tr::lng_exd_home_recommended());
		Ui::AddDividerText(content, tr::lng_exd_home_tips());
		SetupBoxLinks(content, controller, "exdMd3Key", [](QString key) {
			return Core::DeepLinks::SettingsDeepLink(
				::Settings::ExdAppearanceId(),
				u"exd/md3/"_q + key.mid(4));
		});
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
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

bool MonetTrueAmoled() {
	return ConfigBoolDef(u"monet_true_amoled"_q, false);
}

void SetMonetTrueAmoled(bool enabled) {
	Config::Instance().setBool(u"monet_true_amoled"_q, enabled);
	ScheduleMonetReapply();
}

int MonetContrastLevel() {
	return ClampedConfigInt(u"monet_contrast_level"_q, 0, -1, 2);
}

void SetMonetContrastLevel(int level) {
	Config::Instance().setInt(
		u"monet_contrast_level"_q,
		std::clamp(level, -1, 2));
	ScheduleMonetReapply();
}

QString MonetContrastLevelName(int level, bool isRu) {
	switch (std::clamp(level, -1, 2)) {
	case -1: return isRu ? u"Пониженный"_q : u"Reduced"_q;
	case 1: return isRu ? u"Средний"_q : u"Medium"_q;
	case 2: return isRu ? u"Высокий"_q : u"High"_q;
	default: return isRu ? u"Стандарт"_q : u"Standard"_q;
	}
}

UiStylePreset CurrentUiStylePreset() {
	const auto md3 = Bool(u"md3"_q);
	const auto glass = ConfigBoolDef(u"glass_enabled"_q, false);
	const auto glassHeaders = ConfigBoolDef(u"glass_headers"_q, true);
	const auto glassDialogs = ConfigBoolDef(u"glass_dialogs"_q, true);
	const auto glassMsg = ConfigBoolDef(u"glass_messages"_q, false);
	const auto glassPlayer = ConfigBoolDef(u"glass_player"_q, true);
	const auto glassControls = ConfigBoolDef(u"glass_controls"_q, true);
	const auto glassMenus = ConfigBoolDef(u"glass_menus"_q, true);
	const auto glassFab = ConfigBoolDef(u"glass_fab"_q, true);
	const auto grouped = Bool(u"md3_grouped"_q);
	const auto icons = Bool(u"md3_icons"_q);
	const auto rounded = Bool(u"md3_rounded_selection"_q);
	const auto floating = Bool(u"md3_floating_field"_q);
	const auto drawer = Bool(u"md3_drawer_corners"_q);
	const auto expressive = Bool(u"md3_expressive"_q);
	const auto switches = Bool(u"md3_switches"_q);
	const auto sliders = Bool(u"md3_sliders"_q);
	const auto progress = Bool(u"md3_progress"_q);
	const auto m3List = Bool(u"m3_list_items"_q);
	const auto chipFolders = Bool(u"chip_folders_enabled"_q);
	const auto miniPlayer = Bool(u"md3_mini_player"_q);

	if (!md3 && !glass && !glassMsg && !icons && !switches && !sliders
		&& !m3List && !chipFolders && !miniPlayer) {
		return UiStylePreset::Classic;
	}
	if (glass && glassHeaders && glassDialogs && glassMsg
		&& glassPlayer && glassControls && glassMenus && glassFab
		&& !floating && !expressive && !chipFolders && !miniPlayer) {
		return UiStylePreset::LiquidGlass;
	}
	if (!glass && !glassMsg
		&& md3 && grouped && icons && rounded && floating
		&& drawer && expressive && switches && sliders
		&& progress && m3List && chipFolders && miniPlayer) {
		return UiStylePreset::Md3Expressive;
	}
	return UiStylePreset::Custom;
}

QString UiStylePresetName(UiStylePreset preset, bool isRu) {
	switch (preset) {
	case UiStylePreset::Classic:
		return isRu ? u"Классический Telegram"_q : u"Default Telegram"_q;
	case UiStylePreset::Md3Expressive:
		return u"Material 3 Expressive"_q;
	case UiStylePreset::LiquidGlass:
		return u"Liquid Glass"_q;
	case UiStylePreset::Custom:
	default:
		return isRu ? u"Пользовательский"_q : u"Custom"_q;
	}
}

void ApplyUiStylePreset(UiStylePreset preset) {
	auto &cfg = Config::Instance();
	if (preset == UiStylePreset::Custom) {
		cfg.setInt(u"ui_style_preset"_q, int(UiStylePreset::Custom));
		return;
	}
	const auto prevSuppressed = std::exchange(MonetBatchSuppressed(), true);
	const auto restore = gsl::finally([&] {
		MonetBatchSuppressed() = prevSuppressed;
	});

	switch (preset) {
	case UiStylePreset::Classic:
		cfg.setBool(u"md3"_q, false);
		cfg.setBool(u"md3_grouped"_q, false);
		cfg.setBool(u"md3_icons"_q, false);
		cfg.setInt(u"icon_pack"_q, 0);
		cfg.setBool(u"md3_rounded_selection"_q, false);
		cfg.setBool(u"md3_floating_field"_q, false);
		cfg.setBool(u"md3_drawer_corners"_q, false);
		cfg.setBool(u"md3_expressive"_q, false);
		cfg.setBool(u"md3_switches"_q, false);
		cfg.setBool(u"md3_switches_muted"_q, false);
		cfg.setInt(u"md3_switch_style"_q, 1);
		cfg.setBool(u"md3_sliders"_q, false);
		cfg.setBool(u"md3_progress"_q, false);
		cfg.setBool(u"m3_list_items"_q, false);
		cfg.setBool(u"chip_folders_enabled"_q, false);
		cfg.setBool(u"md3_mini_player"_q, false);
		cfg.setBool(u"md3_media_carousel"_q, false);
		cfg.setBool(u"fab_speed_dial"_q, false);
		cfg.setInt(u"fab_shape"_q, 1);
		cfg.setBool(u"qr_md3_card"_q, false);
		cfg.setBool(u"md3_google_sans"_q, false);
		cfg.setInt(u"divider_style"_q, 0);
		cfg.setBool(u"player_wavy_seekbar"_q, false);
		cfg.setInt(u"video_seekbar_mode"_q, 1);
		cfg.setBool(u"glass_enabled"_q, false);
		cfg.setBool(u"glass_headers"_q, false);
		cfg.setBool(u"glass_dialogs"_q, false);
		cfg.setBool(u"glass_messages"_q, false);
		cfg.setBool(u"glass_player"_q, false);
		cfg.setBool(u"glass_controls"_q, false);
		cfg.setBool(u"glass_menus"_q, false);
		cfg.setBool(u"glass_fab"_q, false);
		break;
	case UiStylePreset::Md3Expressive:
		cfg.setBool(u"glass_enabled"_q, false);
		cfg.setBool(u"glass_headers"_q, false);
		cfg.setBool(u"glass_dialogs"_q, false);
		cfg.setBool(u"glass_messages"_q, false);
		cfg.setBool(u"glass_player"_q, false);
		cfg.setBool(u"glass_controls"_q, false);
		cfg.setBool(u"glass_menus"_q, false);
		cfg.setBool(u"glass_fab"_q, false);
		cfg.setBool(u"md3"_q, true);
		cfg.setBool(u"md3_grouped"_q, true);
		cfg.setBool(u"md3_icons"_q, true);
		cfg.setInt(u"icon_pack"_q, 1);
		cfg.setBool(u"md3_rounded_selection"_q, true);
		cfg.setBool(u"md3_floating_field"_q, true);
		cfg.setBool(u"md3_drawer_corners"_q, true);
		cfg.setBool(u"md3_expressive"_q, true);
		cfg.setBool(u"md3_switches"_q, true);
		cfg.setBool(u"md3_switches_muted"_q, false);
		cfg.setInt(u"md3_switch_style"_q, 0);
		cfg.setBool(u"md3_sliders"_q, true);
		cfg.setBool(u"md3_progress"_q, true);
		cfg.setBool(u"m3_list_items"_q, true);
		cfg.setBool(u"chip_folders_enabled"_q, true);
		cfg.setBool(u"md3_mini_player"_q, true);
		cfg.setBool(u"md3_media_carousel"_q, true);
		cfg.setBool(u"fab_speed_dial"_q, true);
		cfg.setInt(u"fab_shape"_q, 0);
		cfg.setBool(u"qr_md3_card"_q, true);
		cfg.setInt(u"divider_style"_q, 0);
		cfg.setBool(u"player_wavy_seekbar"_q, true);
		cfg.setInt(u"video_seekbar_mode"_q, 0);
		break;
	case UiStylePreset::LiquidGlass:
		cfg.setBool(u"glass_enabled"_q, true);
		cfg.setBool(u"glass_headers"_q, true);
		cfg.setBool(u"glass_dialogs"_q, true);
		cfg.setBool(u"glass_folders"_q, true);
		cfg.setBool(u"glass_messages"_q, true);
		cfg.setBool(u"glass_player"_q, true);
		cfg.setBool(u"glass_controls"_q, true);
		cfg.setBool(u"glass_menus"_q, true);
		cfg.setBool(u"glass_fab"_q, true);
		cfg.setInt(u"glass_opacity"_q, 38);
		cfg.setInt(u"glass_messages_opacity"_q, 48);
		cfg.setInt(u"glass_blur"_q, 18);
		cfg.setInt(u"glass_refraction"_q, 35);
		cfg.setInt(u"glass_index"_q, 14);
		cfg.setInt(u"glass_dispersion"_q, 30);
		cfg.setInt(u"glass_rim"_q, 35);
		cfg.setInt(u"glass_thickness"_q, 65);
		cfg.setBool(u"glass_messages_stroke"_q, true);
		cfg.setInt(u"glass_highlight"_q, 35);
		cfg.setInt(u"glass_shadow"_q, 25);
		cfg.setInt(u"glass_vibrancy"_q, 50);
		cfg.setInt(u"glass_tint_amount"_q, 20);
		cfg.setBool(u"md3"_q, true);
		cfg.setBool(u"md3_grouped"_q, true);
		cfg.setBool(u"md3_icons"_q, true);
		cfg.setInt(u"icon_pack"_q, 1);
		cfg.setBool(u"md3_rounded_selection"_q, true);
		cfg.setBool(u"md3_floating_field"_q, true);
		cfg.setBool(u"md3_drawer_corners"_q, true);
		cfg.setBool(u"md3_expressive"_q, true);
		cfg.setBool(u"md3_switches"_q, true);
		cfg.setBool(u"md3_switches_muted"_q, false);
		cfg.setInt(u"md3_switch_style"_q, 0);
		cfg.setBool(u"md3_sliders"_q, true);
		cfg.setBool(u"md3_progress"_q, true);
		cfg.setBool(u"chip_folders_enabled"_q, false);
		cfg.setBool(u"md3_mini_player"_q, false);
		cfg.setBool(u"md3_media_carousel"_q, true);
		cfg.setBool(u"qr_md3_card"_q, true);
		break;
	case UiStylePreset::Custom:
		break;
	}
	cfg.setInt(u"ui_style_preset"_q, int(preset));

	const auto on = Enabled();
	style::SetMd3(on, on ? 1 : 0, false);
	style::SetMd3Grouped(on && Bool(u"md3_grouped"_q));
	style::SetMd3Icons(Icons());
	style::SetMd3Floating(on && Bool(u"md3_floating_field"_q));
	anim::SetExpressive(on && Bool(u"md3_expressive"_q));
	Ui::SetMaterialSwitches(on && Bool(u"md3_switches"_q));
	Ui::SetMutedSwitches(on && Bool(u"md3_switches_muted"_q));
	Ui::SetMaterialSwitchStyle(on ? Int(u"md3_switch_style"_q) : 1);
	Ui::SetMaterialSwitchSize(on ? Int(u"md3_switch_size"_q) : 1);
	Ui::SetDividerStyle(on ? Int(u"divider_style"_q) : 0);
	Ui::SetGlassMenus(
		ConfigBoolDef(u"glass_enabled"_q, false)
			&& ConfigBoolDef(u"glass_menus"_q, true),
		ClampedConfigInt(u"glass_opacity"_q, 38, 10, 95));

	style::NotifyPaletteChanged();
	RepaintAll();
}

namespace {

[[nodiscard]] float64 CardOuterRadius() {
	const auto customR = Int(u"md3_section_radius"_q);
	return (customR >= 0 && customR <= 28)
		? float64(style::ConvertScale(customR))
		: float64(style::ConvertScale(24));
}

[[nodiscard]] QPainterPath SegmentedRectPath(
		const QRectF &rect,
		double topRadius,
		double bottomRadius) {
	QPainterPath path;
	if (rect.isEmpty()) {
		return path;
	}
	const auto maxR = std::min(rect.width(), rect.height()) * 0.5;
	const auto tr = std::clamp(topRadius, 0., maxR);
	const auto br = std::clamp(bottomRadius, 0., maxR);
	const auto l = rect.left();
	const auto t = rect.top();
	const auto r = rect.right();
	const auto b = rect.bottom();
	path.moveTo(l + tr, t);
	path.lineTo(r - tr, t);
	if (tr > 0.01) {
		path.arcTo(r - 2. * tr, t, 2. * tr, 2. * tr, 90., -90.);
	}
	path.lineTo(r, b - br);
	if (br > 0.01) {
		path.arcTo(r - 2. * br, b - 2. * br, 2. * br, 2. * br, 0., -90.);
	}
	path.lineTo(l + br, b);
	if (br > 0.01) {
		path.arcTo(l, b - 2. * br, 2. * br, 2. * br, 270., -90.);
	}
	path.lineTo(l, t + tr);
	if (tr > 0.01) {
		path.arcTo(l, t, 2. * tr, 2. * tr, 180., -90.);
	}
	path.closeSubpath();
	return path;
}

[[nodiscard]] QPainterPath HorizontalSegmentedRectPath(
		const QRectF &rect,
		double leftRadius,
		double rightRadius) {
	QPainterPath path;
	if (rect.isEmpty()) {
		return path;
	}
	const auto maxR = std::min(rect.width(), rect.height()) * 0.5;
	const auto lr = std::clamp(leftRadius, 0., maxR);
	const auto rr = std::clamp(rightRadius, 0., maxR);
	const auto l = rect.left();
	const auto t = rect.top();
	const auto r = rect.right();
	const auto b = rect.bottom();
	path.moveTo(l + lr, t);
	path.lineTo(r - rr, t);
	if (rr > 0.01) {
		path.arcTo(r - 2. * rr, t, 2. * rr, 2. * rr, 90., -90.);
	}
	path.lineTo(r, b - rr);
	if (rr > 0.01) {
		path.arcTo(r - 2. * rr, b - 2. * rr, 2. * rr, 2. * rr, 0., -90.);
	}
	path.lineTo(l + lr, b);
	if (lr > 0.01) {
		path.arcTo(l, b - 2. * lr, 2. * lr, 2. * lr, 270., -90.);
	}
	path.lineTo(l, t + lr);
	if (lr > 0.01) {
		path.arcTo(l, t, 2. * lr, 2. * lr, 180., -90.);
	}
	path.closeSubpath();
	return path;
}

[[nodiscard]] double SegmentedInnerRadius(double outerRadius) {
	return std::min(float64(style::ConvertScale(6)), outerRadius * 0.5);
}

class ReactiveButton final : public Ui::AbstractButton {
public:
	using Ui::AbstractButton::AbstractButton;

protected:
	void onStateChanged(State was, StateChangeSource source) override {
		Ui::AbstractButton::onStateChanged(was, source);
		update();
	}
};

void PaintCheckmark(
		QPainter &p,
		const QPointF &center,
		double size,
		const QColor &color,
		double strokeWidth = 1.9) {
	QPainterPath check;
	check.moveTo(center.x() - size * 0.36, center.y() + size * 0.02);
	check.lineTo(center.x() - size * 0.08, center.y() + size * 0.30);
	check.lineTo(center.x() + size * 0.38, center.y() - size * 0.28);
	p.setBrush(Qt::NoBrush);
	p.setPen(QPen(
		color,
		style::ConvertScaleExact(strokeWidth),
		Qt::SolidLine,
		Qt::RoundCap,
		Qt::RoundJoin));
	p.drawPath(check);
}

} // namespace

void ShowUiStylePresetBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
		box->setTitle(rpl::single(isRu ? u"Пресет оформления"_q : u"UI Style Preset"_q));
		box->setWidth(BoxWidth());
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		const auto currentVar = box->lifetime().make_state<
			rpl::variable<UiStylePreset>>(CurrentUiStylePreset());

		AddHeroHeader(
			content,
			isRu ? u"Стиль интерфейса"_q : u"UI Style Preset"_q,
			isRu
				? u"Мгновенное переключение между Material 3, Default Telegram и Liquid Glass"_q
				: u"Switch cleanly between Material 3 Expressive, Default Telegram & Liquid Glass"_q,
			&st::menuIconPalette);

		struct PresetCard {
			UiStylePreset preset;
			QString title;
			QString subtitle;
		};
		const auto cards = std::vector<PresetCard>{
			{
				UiStylePreset::Classic,
				UiStylePresetName(UiStylePreset::Classic, isRu),
				isRu
					? u"Полностью отключает MD3 и Liquid Glass. Оригинальный вид Telegram."_q
					: u"Disables all MD3 & Liquid Glass layers for stock Telegram look."_q,
			},
			{
				UiStylePreset::Md3Expressive,
				UiStylePresetName(UiStylePreset::Md3Expressive, isRu),
				isRu
					? u"Скруглённые карточки, плавающие панели, иконки и анимации Material 3."_q
					: u"Grouped cards, floating panels, Material icons, switches & sliders."_q,
			},
			{
				UiStylePreset::LiquidGlass,
				UiStylePresetName(UiStylePreset::LiquidGlass, isRu),
				isRu
					? u"Полупрозрачные стеклянные пузыри, плеер и мягкое размытие фона."_q
					: u"Frosted translucent message bubbles, player glass & backdrop blur."_q,
			},
		};

		AddSectionLabel(
			content,
			isRu ? u"Выберите режим"_q : u"Choose Style"_q);
		const auto presetCard = AddCard(content, 0);
		const auto totalCards = int(cards.size());
		for (auto idx = 0; idx != totalCards; ++idx) {
			const auto &item = cards[idx];
			const auto isFirst = (idx == 0);
			const auto isLast = (idx + 1 == totalCards);
			const auto cardH = style::ConvertScale(72);
			const auto btn = presetCard->add(
				object_ptr<ReactiveButton>(presetCard));
			btn->setProperty("exd_md3_seg_row", true);
			btn->resize(btn->width(), cardH);
			btn->setMinimumHeight(cardH);
			btn->paintRequest() | rpl::on_next([=] {
				auto p = QPainter(btn);
				auto hq = PainterHighQualityEnabler(p);
				const auto active = (currentVar->current() == item.preset);
				const auto tokens = CurrentSurfaceTokens();
				const auto md3On = Enabled();
				const auto full = QRectF(btn->rect());
				QColor cardBg;
				if (md3On) {
					const auto gapHalf = style::ConvertScaleExact(1.5);
					const auto segRect = full.adjusted(
						0.,
						isFirst ? 0. : gapHalf,
						0.,
						isLast ? 0. : -gapHalf);
					const auto outerR = CardOuterRadius();
					const auto innerR = SegmentedInnerRadius(outerR);
					const auto segPath = SegmentedRectPath(
						segRect,
						isFirst ? outerR : innerR,
						isLast ? outerR : innerR);
					cardBg = active
						? tokens.primaryContainer
						: tokens.surfaceContainer;
					p.setPen(Qt::NoPen);
					p.fillPath(segPath, cardBg);
					const auto stateFg = active
						? tokens.onPrimaryContainer
						: tokens.onSurface;
					if (btn->isDown()) {
						p.fillPath(segPath, StateLayerColor(stateFg, StateLayer::Pressed));
					} else if (btn->isOver()) {
						p.fillPath(segPath, StateLayerColor(stateFg, StateLayer::Hover));
					}
				} else {
					cardBg = active
						? Mix(st::windowBg->c, st::windowBgActive->c, 0.12)
						: (btn->isDown() || btn->isOver())
						? st::windowBgOver->c
						: st::windowBg->c;
					p.fillRect(full, cardBg);
					if (!isLast) {
						p.fillRect(
							QRectF(full.left(), full.bottom() - 1., full.width(), 1.),
							st::boxDividerBg->c);
					}
				}

				const auto accent = md3On ? tokens.primary : st::windowBgActive->c;
				const auto padX = style::ConvertScale(16);
				const auto radioR = style::ConvertScale(9);
				const auto radioCx = btn->width() - padX - radioR;
				const auto radioCy = btn->height() / 2;
				const auto radioColor = active
					? EnsureWcagAaLarge(accent, cardBg)
					: (md3On ? tokens.outline : st::windowSubTextFg->c);
				p.setPen(QPen(radioColor, style::ConvertScaleExact(1.8)));
				p.setBrush(Qt::NoBrush);
				p.drawEllipse(QPointF(radioCx, radioCy), radioR, radioR);
				if (active) {
					p.setPen(Qt::NoPen);
					p.setBrush(radioColor);
					p.drawEllipse(QPointF(radioCx, radioCy), radioR * 0.50, radioR * 0.50);
				}

				const auto textW = std::max(
					style::ConvertScale(80),
					radioCx - radioR - padX * 2);
				p.setFont(st::semiboldFont);
				p.setPen(active
					? EnsureWcagAaBody(md3On ? tokens.onPrimaryContainer : accent, cardBg)
					: EnsureWcagAaBody(md3On ? tokens.onSurface : st::windowFg->c, cardBg));
				p.drawText(
					QRect(padX, style::ConvertScale(11), textW, st::semiboldFont->height + 2),
					Qt::AlignLeft | Qt::AlignVCenter,
					st::semiboldFont->elided(item.title, textW));
				p.setFont(st::normalFont);
				const auto subFg = (md3On && active)
					? Mix(tokens.onPrimaryContainer, tokens.primaryContainer, 0.22)
					: (md3On ? tokens.onSurfaceVariant : st::windowSubTextFg->c);
				p.setPen(EnsureWcagAaBody(subFg, cardBg));
				p.drawText(
					QRect(
						padX,
						style::ConvertScale(13) + st::semiboldFont->height,
						textW,
						btn->height() - style::ConvertScale(18) - st::semiboldFont->height),
					Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
					item.subtitle);
			}, btn->lifetime());
			currentVar->changes() | rpl::on_next([=] {
				btn->update();
			}, btn->lifetime());
			btn->setClickedCallback([=] {
				ApplyUiStylePreset(item.preset);
				*currentVar = CurrentUiStylePreset();
			});
		}

		Ui::AddSkip(content);
		Ui::AddDividerText(
			content,
			currentVar->value() | rpl::map([=](UiStylePreset preset) {
				if (preset == UiStylePreset::Custom) {
					return isRu
						? u"Текущий режим: Пользовательский (отдельные параметры изменены вручную). Для полного сброса шрифта и статических иконок может потребоваться перезапуск."_q
						: u"Current mode: Custom (individual options were modified). Some font or static icon changes take full effect after restart."_q;
				}
				return isRu
					? u"Пресет применяется сразу. Для полного обновления шрифта и некоторых статических иконок может потребоваться перезапуск."_q
					: u"Changes apply immediately. Some font or static icon metrics take full effect after restart."_q;
			}));

		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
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
	ScheduleMonetReapply();
}

void ShowMonetColorBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
		box->setTitle(tr::lng_exd_monet_color());
		const auto boxW = std::max(st::boxWideWidth, style::ConvertScale(560));
		box->setWidth(boxW);
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto container = box->verticalLayout();
		const auto &presets = MonetPresets();
		const auto count = int(presets.size());
		const auto currentHex = MonetColor().toUpper();

		const auto selected = box->lifetime().make_state<rpl::variable<QString>>(currentHex);
		const auto paletteVar = box->lifetime().make_state<rpl::variable<int>>(MonetPalette());
		const auto amoledVar = box->lifetime().make_state<rpl::variable<bool>>(MonetTrueAmoled());
		const auto contrastVar = box->lifetime().make_state<rpl::variable<int>>(MonetContrastLevel());
		const auto hexFieldPtr = box->lifetime().make_state<Ui::InputField*>(nullptr);

		AddHeroHeader(
			container,
			isRu ? u"Динамические цвета Monet"_q : u"Dynamic Monet Colors"_q,
			isRu
				? u"Акцент, палитры, True AMOLED и уровень контраста"_q
				: u"Accent seed, tonal palettes, True AMOLED & contrast levels"_q,
			&st::menuIconPalette);

		// Live Monet palette tone preview strip.
		const auto stripCard = AddCard(container, 8);
		const auto strip = stripCard->add(
			object_ptr<Ui::FixedHeightWidget>(stripCard, style::ConvertScale(48)),
			style::margins(style::ConvertScale(10), 0, style::ConvertScale(10), 0));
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
			const auto dark = (RelativeLuminance(st::windowBg->c) < kWcagLuminanceThreshold);
			auto pal = ComputeMonetPalette(seed, paletteVar->current(), dark);
			const auto surfColor = (dark && amoledVar->current())
				? QColor(0, 0, 0)
				: pal.surfaceContainerHigh;
			const auto cLvl = contrastVar->current();
			const auto targetRatio = (cLvl == 2) ? 7.0 : (cLvl == 1) ? 5.8 : (cLvl < 0) ? 3.8 : 4.5;
			const auto primaryShown = (cLvl > 0)
				? EnsureContrastRatio(pal.primary, surfColor, targetRatio)
				: pal.primary;
			const std::pair<QString, QColor> tones[] = {
				{ isRu ? u"Основной"_q : u"Primary"_q, primaryShown },
				{ isRu ? u"Контейнер"_q : u"Container"_q, pal.primaryContainer },
				{ isRu ? u"Вторичный"_q : u"Secondary"_q, pal.secondary },
				{ isRu ? u"Акцент 3"_q : u"Tertiary"_q, pal.tertiary },
				{ isRu ? u"Фон"_q : u"Surface"_q, surfColor },
			};
			const auto n = int(std::size(tones));
			const auto gap = style::ConvertScale(6);
			const auto w = std::max(1, (strip->width() - (n - 1) * gap) / n);
			const auto tokens = CurrentSurfaceTokens();
			for (auto i = 0; i != n; ++i) {
				const auto r = QRect(i * (w + gap), 0, w, strip->height());
				const auto rf = QRectF(r).adjusted(0.5, 0.5, -0.5, -0.5);
				const auto rad = style::ConvertScale(12);
				p.setBrush(tones[i].second);
				if (i == n - 1 && ContrastRatio(tones[i].second, tokens.surfaceContainer) < 1.35) {
					auto ring = tokens.outlineVariant;
					ring.setAlphaF(0.65);
					p.setPen(QPen(ring, style::ConvertScaleExact(1.0)));
				} else {
					p.setPen(Qt::NoPen);
				}
				p.drawRoundedRect(rf, rad, rad);
				const auto baseText = (RelativeLuminance(tones[i].second) > kWcagLuminanceThreshold)
					? QColor(20, 20, 20)
					: QColor(245, 245, 245);
				p.setPen(EnsureContrastRatio(baseText, tones[i].second, std::max(4.5, targetRatio)));
				p.setFont(st::normalFont);
				p.drawText(
					r.adjusted(4, 0, -4, 0),
					Qt::AlignCenter,
					st::normalFont->elided(tones[i].first, std::max(1, r.width() - 8)));
			}
		}, strip->lifetime());

		rpl::merge(
			selected->changes() | rpl::to_empty,
			paletteVar->changes() | rpl::to_empty,
			amoledVar->changes() | rpl::to_empty,
			contrastVar->changes() | rpl::to_empty
		) | rpl::on_next([=] {
			strip->update();
		}, strip->lifetime());

		AddSectionLabel(
			container,
			isRu ? u"Базовый цвет"_q : u"Accent Seed"_q);
		const auto presetsCard = AddCard(container, 6);
		constexpr auto kCols = 4;
		const auto kRows = (count + kCols - 1) / kCols;
		const auto cellH = style::ConvertScale(78);
		const auto gap = style::ConvertScale(6);
		const auto padX = style::ConvertScale(10);
		const auto padY = style::ConvertScale(4);

		const auto grid = presetsCard->add(object_ptr<Ui::RpWidget>(presetsCard));
		const auto totalH = padY * 2 + kRows * cellH + (kRows - 1) * gap;
		grid->resize(boxW, totalH);
		grid->setMinimumHeight(totalH);

		for (auto i = 0; i < count; ++i) {
			const auto row = i / kCols;
			const auto col = i % kCols;
			const auto btn = Ui::CreateChild<ReactiveButton>(grid);
			grid->sizeValue() | rpl::on_next([=](QSize size) {
				const auto cw = std::max(
					1,
					(size.width() - padX * 2 - (kCols - 1) * gap) / kCols);
				btn->setGeometry(
					padX + col * (cw + gap),
					padY + row * (cellH + gap),
					cw,
					cellH);
			}, btn->lifetime());
			const auto &preset = presets[i];
			const auto hex = preset.color.name().toUpper();

			btn->paintRequest() | rpl::on_next([=] {
				auto p = QPainter(btn);
				auto hq = PainterHighQualityEnabler(p);
				const auto active = (selected->current() == hex);
				const auto tokens = CurrentSurfaceTokens();
				const auto r = QRectF(btn->rect()).adjusted(0.75, 0.75, -0.75, -0.75);
				const auto tileRadius = float64(style::ConvertScale(14));
				const auto blendedBg = active
					? Mix(tokens.surfaceContainerHigh, preset.color, 0.22)
					: tokens.surfaceContainerHigh;

				p.setBrush(blendedBg);
				p.setPen(active
					? QPen(EnsureWcagAaLarge(preset.color, blendedBg), style::ConvertScaleExact(1.5))
					: Qt::NoPen);
				p.drawRoundedRect(r, tileRadius, tileRadius);
				if (btn->isDown()) {
					PaintStateLayer(p, r, tokens.onSurface, StateLayer::Pressed, tileRadius);
				} else if (btn->isOver()) {
					PaintStateLayer(p, r, tokens.onSurface, StateLayer::Hover, tileRadius);
				}

				const auto circleSize = style::ConvertScale(32);
				const auto circleRect = QRectF(
					(btn->width() - circleSize) * 0.5,
					style::ConvertScale(8),
					circleSize,
					circleSize);
				p.setPen(Qt::NoPen);
				p.setBrush(preset.color);
				p.drawEllipse(circleRect);
				if (active) {
					const auto checkColor = (RelativeLuminance(preset.color) > kWcagLuminanceThreshold)
						? QColor(20, 20, 24)
						: QColor(255, 255, 255);
					PaintCheckmark(
						p,
						circleRect.center(),
						style::ConvertScale(14),
						checkColor,
						2.0);
				}

				const auto &font = active ? st::semiboldFont : st::normalFont;
				p.setFont(font);
				p.setPen(active
					? EnsureWcagAaBody(preset.color, blendedBg)
					: EnsureWcagAaBody(tokens.onSurface, blendedBg));
				const auto textRect = QRect(
					style::ConvertScale(4),
					int(circleRect.bottom()) + style::ConvertScale(4),
					std::max(1, btn->width() - style::ConvertScale(8)),
					std::max(1, btn->height() - int(circleRect.bottom()) - style::ConvertScale(6)));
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
				if (*hexFieldPtr) {
					(*hexFieldPtr)->setText(hex);
				}
				SetMonetColor(hex);
			});
		}

		AddSectionLabel(
			container,
			isRu ? u"Стиль палитры Monet"_q : u"Monet Palette Style"_q);
		const auto palCard = AddCard(container, 8);
		const auto palStyles = MonetPaletteStyles();
		const auto palRow = palCard->add(object_ptr<Ui::RpWidget>(palCard));
		const auto palCols = 2;
		const auto palRows = (int(palStyles.size()) + palCols - 1) / palCols;
		const auto palBtnH = style::ConvertScale(36);
		const auto palGap = style::ConvertScale(6);
		const auto palTotalH = palRows * palBtnH + (palRows - 1) * palGap + style::ConvertScale(2);
		palRow->resize(boxW, palTotalH);
		palRow->setMinimumHeight(palTotalH);
		for (auto i = 0; i != int(palStyles.size()); ++i) {
			const auto styleId = palStyles[i];
			const auto r = i / palCols;
			const auto c = i % palCols;
			const auto chip = Ui::CreateChild<ReactiveButton>(palRow);
			palRow->sizeValue() | rpl::on_next([=](QSize size) {
				const auto pcw = std::max(
					1,
					(size.width() - padX * 2 - (palCols - 1) * palGap) / palCols);
				chip->setGeometry(
					padX + c * (pcw + palGap),
					r * (palBtnH + palGap),
					pcw,
					palBtnH);
			}, chip->lifetime());
			chip->paintRequest() | rpl::on_next([=] {
				auto p = QPainter(chip);
				auto hq = PainterHighQualityEnabler(p);
				const auto active = (paletteVar->current() == styleId);
				const auto tokens = CurrentSurfaceTokens();
				const auto accent = tokens.primary;
				const auto rect = QRectF(chip->rect());
				const auto chipRad = float64(style::ConvertScale(12));
				const auto blendedBg = active
					? tokens.primaryContainer
					: tokens.surfaceContainerHigh;
				p.setBrush(blendedBg);
				p.setPen(Qt::NoPen);
				p.drawRoundedRect(rect, chipRad, chipRad);
				const auto stateFg = active ? tokens.onPrimaryContainer : tokens.onSurface;
				if (chip->isDown()) {
					PaintStateLayer(p, rect, stateFg, StateLayer::Pressed, chipRad);
				} else if (chip->isOver()) {
					PaintStateLayer(p, rect, stateFg, StateLayer::Hover, chipRad);
				}

				const auto dark = (RelativeLuminance(st::windowBg->c) < kWcagLuminanceThreshold);
				const auto seed = selected->current().isEmpty()
					? accent
					: (QColor(selected->current()).isValid()
						? QColor(selected->current())
						: accent);
				const auto previewPal = ComputeMonetPalette(seed, styleId, dark);
				const auto dot = style::ConvertScale(12);
				const auto dy = (chip->height() - dot) / 2.;
				p.setPen(Qt::NoPen);
				p.setBrush(previewPal.primary);
				p.drawEllipse(QRectF(style::ConvertScale(10), dy, dot, dot));
				p.setPen(QPen(blendedBg, style::ConvertScaleExact(1.2)));
				p.setBrush(previewPal.tertiary);
				p.drawEllipse(QRectF(style::ConvertScale(18), dy, dot, dot));

				const auto fgColor = active
					? EnsureWcagAaBody(tokens.onPrimaryContainer, blendedBg)
					: EnsureWcagAaBody(tokens.onSurface, blendedBg);
				const auto checkReserve = active ? style::ConvertScale(22) : style::ConvertScale(8);
				if (active) {
					PaintCheckmark(
						p,
						QPointF(chip->width() - style::ConvertScale(13), chip->height() * 0.5),
						style::ConvertScale(10),
						fgColor,
						1.7);
				}

				const auto &font = active ? st::semiboldFont : st::normalFont;
				p.setPen(fgColor);
				p.setFont(font);
				const auto textLeft = style::ConvertScale(36);
				const auto textW = std::max(1, chip->width() - textLeft - checkReserve);
				p.drawText(
					QRect(textLeft, 0, textW, chip->height()),
					Qt::AlignLeft | Qt::AlignVCenter,
					font->elided(MonetPaletteName(styleId, isRu), textW));
			}, chip->lifetime());
			paletteVar->changes() | rpl::on_next([=] {
				chip->update();
			}, chip->lifetime());
			selected->changes() | rpl::on_next([=] {
				chip->update();
			}, chip->lifetime());
			chip->setClickedCallback([=] {
				*paletteVar = styleId;
				if (!MonetDynamic()) {
					Config::Instance().setBool(u"md3_monet_dynamic"_q, true);
				}
				SetMonetPalette(styleId);
			});
		}

		AddSectionLabel(
			container,
			isRu ? u"Поверхности и контраст"_q : u"Surfaces & Contrast"_q);
		const auto amoledCard = AddCard(container, 0);
		const auto amoledBtn = amoledCard->add(object_ptr<Ui::SettingsButton>(
			amoledCard,
			rpl::single(isRu ? u"True AMOLED (чистый #000000 в тёмной теме)"_q : u"True AMOLED (pure #000000 in dark theme)"_q),
			st::settingsButtonNoIcon));
		amoledBtn->setAllowTextLines();
		amoledBtn->toggleOn(amoledVar->value());
		amoledBtn->toggledChanges(
		) | rpl::filter([=](bool value) {
			return value != MonetTrueAmoled();
		}) | rpl::on_next([=](bool value) {
			*amoledVar = value;
			SetMonetTrueAmoled(value);
		}, amoledBtn->lifetime());

		Ui::AddSkip(container, style::ConvertScale(6));
		const auto surfCard = AddCard(container, 8);
		surfCard->add(
			object_ptr<Ui::FlatLabel>(
				surfCard,
				rpl::single(isRu ? u"Уровень контраста"_q : u"Contrast Level"_q),
				st::boxDividerLabel),
			style::margins(padX + style::ConvertScale(2), style::ConvertScale(6), padX, style::ConvertScale(2)));

		const auto contrastRow = surfCard->add(object_ptr<Ui::RpWidget>(surfCard));
		const auto contrastH = style::ConvertScale(34);
		const auto contrastTotalH = contrastH + style::ConvertScale(8);
		contrastRow->resize(boxW, contrastTotalH);
		contrastRow->setMinimumHeight(contrastTotalH);
		constexpr std::array<int, 4> kContrastLevels = { -1, 0, 1, 2 };
		const auto segGap = style::ConvertScale(3);
		for (auto idx = 0; idx != int(kContrastLevels.size()); ++idx) {
			const auto lvl = kContrastLevels[idx];
			const auto isFirst = (idx == 0);
			const auto isLast = (idx + 1 == int(kContrastLevels.size()));
			const auto chip = Ui::CreateChild<ReactiveButton>(contrastRow);
			contrastRow->sizeValue() | rpl::on_next([=](QSize size) {
				const auto cw = std::max(
					1,
					(size.width() - padX * 2 - 3 * segGap) / 4);
				chip->setGeometry(
					padX + idx * (cw + segGap),
					style::ConvertScale(2),
					cw,
					contrastH);
			}, chip->lifetime());
			chip->paintRequest() | rpl::on_next([=] {
				auto p = QPainter(chip);
				auto hq = PainterHighQualityEnabler(p);
				const auto active = (contrastVar->current() == lvl);
				const auto tokens = CurrentSurfaceTokens();
				const auto rect = QRectF(chip->rect());
				const auto outerR = rect.height() * 0.5;
				const auto innerR = float64(style::ConvertScale(5));
				const auto path = HorizontalSegmentedRectPath(
					rect,
					isFirst ? outerR : innerR,
					isLast ? outerR : innerR);
				const auto blendedBg = active
					? tokens.primaryContainer
					: tokens.surfaceContainerHigh;
				p.setPen(Qt::NoPen);
				p.fillPath(path, blendedBg);
				const auto stateFg = active ? tokens.onPrimaryContainer : tokens.onSurface;
				if (chip->isDown()) {
					p.fillPath(path, StateLayerColor(stateFg, StateLayer::Pressed));
				} else if (chip->isOver()) {
					p.fillPath(path, StateLayerColor(stateFg, StateLayer::Hover));
				}
				const auto &font = active ? st::semiboldFont : st::normalFont;
				p.setFont(font);
				p.setPen(active
					? EnsureWcagAaBody(tokens.onPrimaryContainer, blendedBg)
					: EnsureWcagAaBody(tokens.onSurface, blendedBg));
				const auto label = MonetContrastLevelName(lvl, isRu);
				p.drawText(
					chip->rect().adjusted(4, 0, -4, 0),
					Qt::AlignCenter,
					font->elided(label, std::max(1, chip->width() - 8)));
			}, chip->lifetime());
			contrastVar->changes() | rpl::on_next([=] {
				chip->update();
			}, chip->lifetime());
			chip->setClickedCallback([=] {
				*contrastVar = lvl;
				SetMonetContrastLevel(lvl);
			});
		}

		Ui::AddSkip(container);
		const auto hexCard = AddCard(container, 8);
		const auto hexField = hexCard->add(
			object_ptr<Ui::InputField>(
				hexCard,
				st::defaultInputField,
				rpl::single(isRu ? u"Свой HEX цвет (напр. #5B8FF9)"_q : u"Custom HEX color (e.g. #5B8FF9)"_q),
				currentHex),
			style::margins(padX + style::ConvertScale(2), 0, padX + style::ConvertScale(2), 0));
		hexField->setMaxLength(9);
		*hexFieldPtr = hexField;
		hexField->changes() | rpl::on_next([=] {
			auto raw = hexField->getLastText().trimmed();
			if (raw.isEmpty()) {
				return;
			}
			if (!raw.startsWith(QChar('#'))) {
				raw.prepend(QChar('#'));
			}
			if (raw.size() == 7) {
				const auto c = QColor(raw);
				if (c.isValid()) {
					const auto normalized = c.name().toUpper();
					if (selected->current() != normalized) {
						*selected = normalized;
					}
				}
			}
		}, hexField->lifetime());

		Ui::AddSkip(container);
		Ui::AddDividerText(
			container,
			tr::lng_exd_monet_color_about());

		box->addLeftButton(rpl::single(isRu ? u"Как в теме"_q : u"Follow Theme"_q), [=] {
			*selected = QString();
			*paletteVar = int(MonetPaletteStyle::FollowTheme);
			hexField->setText(QString());
			Config::Instance().setString(u"md3_monet_color"_q, QString());
			Config::Instance().setInt(
				u"md3_monet_palette"_q,
				int(MonetPaletteStyle::FollowTheme));
			Config::Instance().setBool(u"md3_monet_dynamic"_q, true);
			ScheduleMonetReapply();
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
		tr::lng_exd_icon_pack_material(tr::now),
	};
	const auto raw = Config::Instance().valueOf(u"icon_pack"_q).toInt(0);
	// Map legacy values (1..4) safely to Material (1).
	const auto normalized = (raw != 0 || Bool(u"md3_icons"_q)) ? 1 : 0;
	controller->show(Box([=](not_null<Ui::GenericBox*> choice) {
		choice->setWidth(std::max(st::boxWideWidth, style::ConvertScale(480)));
		SingleChoiceBox(choice, {
			.title = tr::lng_exd_icon_packs(),
			.options = options,
			.initialSelection = normalized,
			.callback = [=](int index) {
				const auto material = (index != 0);
				Config::Instance().setInt(u"icon_pack"_q, material ? 1 : 0);
				Config::Instance().setBool(u"md3_icons"_q, material);
				style::SetMd3Icons(Icons());
				SyncUiStylePresetKey();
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
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });
		const auto content = box->verticalLayout();

		AddHeroHeader(
			content,
			u"Liquid Glass"_q,
			isRu
				? u"Размытие фона, преломление, свечение граней и прозрачность"_q
				: u"Frosted backdrop blur, edge refraction, specular sheen & surfaces"_q,
			&st::menuIconPalette);

		// Live interactive preview banner.
		const auto preview = content->add(
			object_ptr<Ui::FixedHeightWidget>(content, style::ConvertScale(136)),
			style::margins(style::ConvertScale(12), 0, style::ConvertScale(12), style::ConvertScale(8)));
		struct GlassPreviewCache {
			QImage rawBackdrop;
			QImage blurredBackdrop;
			int blur = -1;
			int vibrancy = -1;
			int dpr = 0;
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
			const auto dpr = std::max(1, style::DevicePixelRatio());
			const auto pixelSize = QSize(w * dpr, h * dpr);
			if (cache->rawBackdrop.size() != pixelSize || cache->dpr != dpr) {
				cache->rawBackdrop = QImage(pixelSize, QImage::Format_ARGB32_Premultiplied);
				cache->rawBackdrop.setDevicePixelRatio(dpr);
				cache->rawBackdrop.fill(Qt::transparent);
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
				cache->dpr = dpr;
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
			p.save();
			p.setClipPath(bgClip, Qt::IntersectClip);
			p.drawImage(QRectF(0, 0, w, h), cache->rawBackdrop);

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
				p.setPen(Qt::NoPen);
				p.drawRoundedRect(cardRect, style::ConvertScale(20), style::ConvertScale(20));
			}
			p.restore();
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

		const auto resetting = preview->lifetime().make_state<bool>(false);
		const auto repaintPending = preview->lifetime().make_state<bool>(false);
		Config::Instance().changes() | rpl::filter([](const QString &key) {
			return key.startsWith(u"glass_"_q);
		}) | rpl::on_next([=] {
			if (*resetting || *repaintPending) {
				return;
			}
			*repaintPending = true;
			crl::on_main(preview, [=] {
				*repaintPending = false;
				preview->update();
				RepaintAll();
			});
		}, preview->lifetime());

		const auto masterCard = AddCard(content);
		AddOption(
			masterCard,
			rpl::single(isRu ? u"Включить Liquid Glass"_q : u"Enable Liquid Glass"_q),
			u"glass_enabled"_q,
			[=](bool) {
				SyncUiStylePresetKey();
				RepaintAll();
			});

		AddSectionLabel(
			content,
			isRu ? u"Оптические параметры"_q : u"Optical Properties"_q);
		const auto opticsCard = AddCard(content, 8);

		const auto addIntSlider = [&](
				const QString &key,
				const QString &labelText,
				int minVal,
				int maxVal,
				Fn<QString(int)> fmt,
				Fn<void(int)> extraSync = nullptr) {
			const auto row = opticsCard->add(
				object_ptr<Ui::VerticalLayout>(opticsCard));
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
				QMargins(style::ConvertScale(14), style::ConvertScale(6), style::ConvertScale(14), 0));
			titleLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
			row->add(
				std::move(sliderWithLabel.widget),
				QMargins(style::ConvertScale(14), style::ConvertScale(2), style::ConvertScale(14), style::ConvertScale(6)));
			const auto slider = sliderWithLabel.slider;
			const auto valLabel = sliderWithLabel.label;
			slider->setMaterialStyle(Sliders());
			const auto steps = maxVal - minVal + 1;
			const auto cur = ClampedConfigInt(key, minVal, minVal, maxVal);
			valLabel->setText(fmt(cur));
			const auto applyVal = [=](int v) {
				valLabel->setText(fmt(v));
				if (ClampedConfigInt(key, minVal, minVal, maxVal) != v) {
					Config::Instance().setInt(key, v);
				}
				if (extraSync) {
					extraSync(v);
				}
				RepaintAll();
			};
			slider->setPseudoDiscrete(
				steps,
				[=](int idx) { return minVal + idx; },
				cur,
				applyVal,
				applyVal);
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

		AddSectionLabel(
			content,
			isRu ? u"Оттенок стекла (Tint)"_q : u"Glass Tint Color"_q);
		const auto tintCard = AddCard(content, 8);
		const struct TintSwatch { QString label; QString hex; QColor color; } swatches[] = {
			{ isRu ? u"Тема"_q : u"Theme"_q, QString(), st::windowBgActive->c },
			{ isRu ? u"Лёд"_q : u"Ice"_q, u"#38BDF8"_q, QColor(0x38, 0xBD, 0xF8) },
			{ isRu ? u"Фиолет"_q : u"Violet"_q, u"#A78BFA"_q, QColor(0xA7, 0x8B, 0xFA) },
			{ isRu ? u"Мята"_q : u"Mint"_q, u"#34D399"_q, QColor(0x34, 0xD3, 0x99) },
			{ isRu ? u"Персик"_q : u"Peach"_q, u"#FB923C"_q, QColor(0xFB, 0x92, 0x3C) },
			{ isRu ? u"Роза"_q : u"Rose"_q, u"#FB7185"_q, QColor(0xFB, 0x71, 0x85) },
			{ isRu ? u"Белый"_q : u"Frost"_q, u"#FFFFFF"_q, QColor(0xFF, 0xFF, 0xFF) },
		};
		const auto tintRow = tintCard->add(
			object_ptr<Ui::FixedHeightWidget>(tintCard, style::ConvertScale(54)),
			style::margins(style::ConvertScale(12), style::ConvertScale(2), style::ConvertScale(12), style::ConvertScale(2)));
		const auto tintVar = box->lifetime().make_state<rpl::variable<QString>>(
			String(u"glass_tint_color"_q).toUpper());
		const auto sCount = int(std::size(swatches));
		const auto sGap = style::ConvertScale(6);
		const auto sH = style::ConvertScale(52);
		for (auto i = 0; i != sCount; ++i) {
			const auto sw = swatches[i];
			const auto b = Ui::CreateChild<ReactiveButton>(tintRow);
			tintRow->sizeValue() | rpl::on_next([=](QSize size) {
				const auto swW = std::max(
					1,
					(size.width() - (sCount - 1) * sGap) / sCount);
				b->setGeometry(i * (swW + sGap), 0, swW, sH);
			}, b->lifetime());
			b->paintRequest() | rpl::on_next([=] {
				auto p = QPainter(b);
				auto hq = PainterHighQualityEnabler(p);
				const auto active = (tintVar->current() == sw.hex.toUpper());
				const auto tokens = CurrentSurfaceTokens();
				const auto rect = QRectF(b->rect());
				const auto chipRad = float64(style::ConvertScale(12));
				const auto bg = active
					? tokens.primaryContainer
					: tokens.surfaceContainerHigh;
				p.setBrush(bg);
				p.setPen(Qt::NoPen);
				p.drawRoundedRect(rect, chipRad, chipRad);
				const auto stateFg = active ? tokens.onPrimaryContainer : tokens.onSurface;
				if (b->isDown()) {
					PaintStateLayer(p, rect, stateFg, StateLayer::Pressed, chipRad);
				} else if (b->isOver()) {
					PaintStateLayer(p, rect, stateFg, StateLayer::Hover, chipRad);
				}
				const auto d = style::ConvertScale(22);
				const auto circleRect = QRectF((b->width() - d) * 0.5, style::ConvertScale(5), d, d);
				auto ring = tokens.outlineVariant;
				ring.setAlphaF(0.65);
				p.setPen(QPen(ring, style::ConvertScaleExact(1.0)));
				p.setBrush(sw.color);
				p.drawEllipse(circleRect);
				if (active) {
					const auto checkColor = (RelativeLuminance(sw.color) > kWcagLuminanceThreshold)
						? QColor(20, 20, 24)
						: QColor(255, 255, 255);
					PaintCheckmark(
						p,
						circleRect.center(),
						style::ConvertScale(10),
						checkColor,
						1.8);
				}
				const auto &font = active ? st::semiboldFont : st::normalFont;
				p.setPen(active
					? EnsureWcagAaBody(tokens.onPrimaryContainer, bg)
					: EnsureWcagAaBody(tokens.onSurface, bg));
				p.setFont(font);
				const auto labelW = std::max(1, b->width() - 4);
				p.drawText(
					QRect(2, style::ConvertScale(29), labelW, style::ConvertScale(20)),
					Qt::AlignCenter,
					font->elided(sw.label, labelW));
			}, b->lifetime());
			tintVar->changes() | rpl::on_next([=] { b->update(); }, b->lifetime());
			b->setClickedCallback([=] {
				*tintVar = sw.hex.toUpper();
				Config::Instance().setString(u"glass_tint_color"_q, sw.hex);
				RepaintAll();
			});
		}

		AddSectionLabel(
			content,
			isRu ? u"Где применять Liquid Glass"_q : u"Where to Apply Liquid Glass"_q);
		const auto surfacesCard = AddCard(content);
		const auto onSurfaceToggle = [=](bool) {
			SyncUiStylePresetKey();
			RepaintAll();
		};
		AddOption(surfacesCard, rpl::single(isRu ? u"Пузыри сообщений в чатах"_q : u"Chat Message Bubbles"_q), u"glass_messages"_q, onSurfaceToggle);
		AddOption(surfacesCard, rpl::single(isRu ? u"Полноэкранный плеер и панели"_q : u"Full Music Player & Cards"_q), u"glass_player"_q, onSurfaceToggle);
		AddOption(surfacesCard, rpl::single(isRu ? u"Шапки чатов и инфо-панели"_q : u"Chat Headers & Info Bars"_q), u"glass_headers"_q, onSurfaceToggle);
		AddOption(surfacesCard, rpl::single(isRu ? u"Список чатов и панель папок"_q : u"Chat List & Folder Sidebar"_q), u"glass_dialogs"_q, onSurfaceToggle);
		AddOption(surfacesCard, rpl::single(isRu ? u"Чипсы и вкладки папок"_q : u"Folder Chips & Tabs"_q), u"glass_folders"_q, onSurfaceToggle);
		AddOption(surfacesCard, rpl::single(isRu ? u"Поле ввода и элементы MD3"_q : u"Compose Pill & MD3 Controls"_q), u"glass_controls"_q, onSurfaceToggle);
		AddOption(surfacesCard, rpl::single(isRu ? u"Контекстные и всплывающие меню"_q : u"Popup & Context Menus"_q), u"glass_menus"_q, onSurfaceToggle);
		AddOption(surfacesCard, rpl::single(isRu ? u"Плавающая кнопка (FAB)"_q : u"Floating Action Button (FAB)"_q), u"glass_fab"_q, onSurfaceToggle);
		Ui::AddSkip(content);

		box->addLeftButton(rpl::single(isRu ? u"Сбросить"_q : u"Reset"_q), [=] {
			*resetting = true;
			auto &cfg = Config::Instance();
			cfg.setBool(u"glass_enabled"_q, false);
			cfg.setInt(u"glass_opacity"_q, 38);
			cfg.setInt(u"glass_messages_opacity"_q, 48);
			cfg.setInt(u"glass_blur"_q, 18);
			cfg.setInt(u"glass_refraction"_q, 35);
			cfg.setInt(u"glass_index"_q, 14);
			cfg.setInt(u"glass_dispersion"_q, 30);
			cfg.setInt(u"glass_rim"_q, 35);
			cfg.setBool(u"glass_messages_stroke"_q, true);
			cfg.setInt(u"glass_highlight"_q, 35);
			cfg.setInt(u"glass_shadow"_q, 25);
			cfg.setInt(u"glass_vibrancy"_q, 50);
			cfg.setString(u"glass_tint_color"_q, QString());
			cfg.setInt(u"glass_tint_amount"_q, 20);
			cfg.setBool(u"glass_messages"_q, false);
			cfg.setString(u"custom_message_bubble_bg"_q, QString());
			cfg.setInt(u"glass_thickness"_q, 65);
			cfg.setInt(u"glass_preview_look"_q, 0);
			cfg.setInt(u"glass_outline_style"_q, 0);
			cfg.setBool(u"glass_player"_q, true);
			cfg.setBool(u"glass_headers"_q, true);
			cfg.setBool(u"glass_dialogs"_q, true);
			cfg.setBool(u"glass_folders"_q, true);
			cfg.setBool(u"glass_controls"_q, true);
			cfg.setBool(u"glass_menus"_q, true);
			cfg.setBool(u"glass_message_menu"_q, true);
			cfg.setBool(u"glass_fab"_q, true);
			SyncUiStylePresetKey();
			*resetting = false;
			RepaintAll();
			box->closeBox();
			ShowLiquidGlassBox(controller);
		});
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}


void ShowChipFoldersBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
		box->setWidth(BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"\u0427\u0438\u043F\u0441\u044B \u043F\u0430\u043F\u043E\u043A MD3"_q
			: u"MD3 Chip Folders"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });
		const auto content = box->verticalLayout();

		// Live interactive preview of MD3 folder chips.
		const auto preview = content->add(
			object_ptr<Ui::FixedHeightWidget>(content, style::ConvertScale(72)),
			style::margins(style::ConvertScale(12), style::ConvertScale(4), style::ConvertScale(12), style::ConvertScale(8)));
		preview->paintRequest() | rpl::on_next([=] {
			auto p = QPainter(preview);
			auto hq = PainterHighQualityEnabler(p);
			const auto tokens = CurrentSurfaceTokens();
			const auto bgRect = QRectF(preview->rect());
			PaintSquircle(p, bgRect, tokens.surfaceContainer, CardOuterRadius(), 0.65);

			const auto enabled = Bool(u"chip_folders_enabled"_q);
			const auto chipStyle = Int(u"chip_folders_style"_q);
			const auto rawR = Int(u"chip_folders_radius"_q);
			const auto radPx = float64(style::ConvertScale(std::clamp(rawR > 0 ? rawR : 14, 4, 24)));
			const auto useMd3 = Bool(u"chip_folders_md3_colors"_q);
			const auto hideCounter = Bool(u"chip_folders_hide_counter"_q);

			const QStringList labels = isRu
				? QStringList{ u"\u0412\u0441\u0435"_q, u"\u041B\u0438\u0447\u043D\u044B\u0435"_q, u"\u041A\u0430\u043D\u0430\u043B\u044B"_q, u"\u0411\u043E\u0442\u044B"_q }
				: QStringList{ u"All"_q, u"Private"_q, u"Channels"_q, u"Bots"_q };
			const auto padX = style::ConvertScale(12);
			const auto gap = style::ConvertScale(8);
			const auto chipH = style::ConvertScale(36);
			const auto y = (preview->height() - chipH) / 2.;
			auto x = float64(style::ConvertScale(12));
			auto font = st::normalFont;
			p.setFont(font);
			for (int i = 0; i < labels.size(); ++i) {
				const auto active = (i == 0);
				auto text = labels[i];
				if (!hideCounter && i == 1) {
					text += u" 3"_q;
				}
				const auto w = font->width(text) + padX * 2;
				const auto r = QRectF(x, y, w, chipH);
				const auto rad = std::min(radPx, chipH / 2.);
				if (enabled) {
					if (chipStyle == 2) {
						auto glass = CurrentLiquidGlassStyle();
						glass.enabled = true;
						glass.shadow = active ? 16 : 0;
						glass.opacity = active ? 48 : 22;
						PaintLiquidGlass(p, r, rad, glass);
					} else if (chipStyle == 1) {
						auto fill = active
							? (useMd3 ? tokens.primaryContainer : st::windowBgActive->c)
							: QColor(0, 0, 0, 0);
						if (active && !useMd3) fill.setAlpha(45);
						p.setBrush(fill);
						p.setPen(QPen(active ? (useMd3 ? tokens.primary : st::windowBgActive->c) : tokens.outlineVariant, style::ConvertScaleExact(active ? 1.5 : 1.)));
						p.drawRoundedRect(r, rad, rad);
					} else {
						auto fill = active
							? (useMd3 ? tokens.primaryContainer : st::windowBgActive->c)
							: tokens.surfaceContainerHigh;
						if (active && !useMd3) fill.setAlpha(60);
						p.setPen(Qt::NoPen);
						p.setBrush(fill);
						p.drawRoundedRect(r, rad, rad);
					}
				}
				if (!enabled && active) {
					p.setPen(Qt::NoPen);
					p.setBrush(st::windowActiveTextFg->c);
					p.drawRoundedRect(
						QRectF(r.left() + padX * 0.5, r.bottom() - style::ConvertScale(3), r.width() - padX, style::ConvertScale(2.5)),
						1.25,
						1.25);
				}
				p.setFont(active ? st::semiboldFont : st::normalFont);
				p.setPen(active
					? (enabled && useMd3 ? tokens.onPrimaryContainer : st::windowActiveTextFg->c)
					: (enabled ? tokens.onSurface : st::windowFg->c));
				p.drawText(r, Qt::AlignCenter, text);
				x += w + gap;
			}
		}, preview->lifetime());

		const auto refresh = [=] {
			preview->update();
			RepaintAll();
		};

		const auto mainCard = AddCard(content);
		const auto addToggle = [&](const QString &title, const QString &key) {
			const auto btn = mainCard->add(object_ptr<Ui::SettingsButton>(
				mainCard,
				rpl::single(title),
				st::settingsButtonNoIcon));
			btn->toggleOn(rpl::single(Bool(key)));
			btn->toggledChanges() | rpl::on_next([=](bool v) {
				Config::Instance().setBool(key, v);
				refresh();
			}, btn->lifetime());
		};
		addToggle(isRu ? u"\u0412\u043A\u043B\u044E\u0447\u0438\u0442\u044C \u0447\u0438\u043F\u0441\u044B \u043F\u0430\u043F\u043E\u043A MD3"_q : u"Enable MD3 Chip Folders"_q, u"chip_folders_enabled"_q);
		addToggle(isRu ? u"\u0426\u0432\u0435\u0442\u0430 Monet / MD3"_q : u"Use Monet / MD3 Colors"_q, u"chip_folders_md3_colors"_q);
		addToggle(isRu ? u"\u0421\u043A\u0440\u044B\u0442\u044C \u0441\u0447\u0451\u0442\u0447\u0438\u043A\u0438 \u043D\u0430 \u043F\u0430\u043F\u043A\u0430\u0445"_q : u"Hide Folder Unread Counters"_q, u"chip_folders_hide_counter"_q);

		const auto styleOptions = std::vector<QString>{
			isRu ? u"\u0422\u043E\u043D\u0430\u043B\u044C\u043D\u044B\u0435 (MD3 Filled)"_q : u"Filled Tonal (MD3)"_q,
			isRu ? u"\u041A\u043E\u043D\u0442\u0443\u0440\u043D\u044B\u0435 (Outlined)"_q : u"Outlined"_q,
			isRu ? u"\u0421\u0442\u0435\u043A\u043B\u043E (Liquid Glass)"_q : u"Liquid Glass"_q,
		};
		const auto styleLabel = [=](int v) {
			return styleOptions[std::clamp(v, 0, int(styleOptions.size()) - 1)];
		};
		Settings::AddButtonWithLabel(
			mainCard,
			rpl::single(isRu ? u"\u0421\u0442\u0438\u043B\u044C \u0447\u0438\u043F\u0441\u043E\u0432"_q : u"Chip Style"_q),
			Config::Instance().intChanges(u"chip_folders_style"_q) | rpl::map(styleLabel),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			controller->show(Box([=](not_null<Ui::GenericBox*> choice) {
				SingleChoiceBox(choice, {
					.title = rpl::single(isRu ? u"\u0421\u0442\u0438\u043B\u044C \u0447\u0438\u043F\u0441\u043E\u0432"_q : u"Chip Style"_q),
					.options = styleOptions,
					.initialSelection = std::clamp(Int(u"chip_folders_style"_q), 0, 2),
					.callback = [=](int index) {
						Config::Instance().setInt(u"chip_folders_style"_q, index);
						refresh();
					},
				});
			}));
		});

		AddSectionLabel(
			content,
			isRu ? u"Форма чипсов"_q : u"Chip Shape"_q);
		const auto radCard = AddCard(content, 8);
		const auto curRad = std::clamp(Int(u"chip_folders_radius"_q) > 0 ? Int(u"chip_folders_radius"_q) : 14, 4, 24);
		const auto fmtPx = [](int v) { return QString::number(v) + u" px"_q; };
		auto radSliderWithLabel = Settings::MakeSliderWithLabel(
			radCard,
			st::settingsScale,
			st::settingsScaleLabel,
			st::normalFont->spacew * 2,
			st::settingsScaleLabel.style.font->width(fmtPx(24)),
			true);
		const auto radTitle = radCard->add(
			object_ptr<Ui::FlatLabel>(
				radCard,
				rpl::single(isRu ? u"Скругление чипсов"_q : u"Chip Corner Radius"_q),
				st::defaultFlatLabel),
			QMargins(style::ConvertScale(14), style::ConvertScale(4), style::ConvertScale(14), 0));
		radTitle->setAttribute(Qt::WA_TransparentForMouseEvents);
		radCard->add(
			std::move(radSliderWithLabel.widget),
			QMargins(style::ConvertScale(14), style::ConvertScale(2), style::ConvertScale(14), style::ConvertScale(6)));
		const auto radSlider = radSliderWithLabel.slider;
		const auto radValLabel = radSliderWithLabel.label;
		radSlider->setMaterialStyle(Sliders());
		radValLabel->setText(fmtPx(curRad));
		const auto applyRad = [=](int val) {
			radValLabel->setText(fmtPx(val));
			if (Int(u"chip_folders_radius"_q) != val) {
				Config::Instance().setInt(u"chip_folders_radius"_q, val);
			}
			refresh();
		};
		radSlider->setPseudoDiscrete(
			11,
			[](int idx) { return 4 + idx * 2; },
			curRad,
			applyRad,
			applyRad);

		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowControlsStyleBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
		box->setWidth(BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"\u0422\u0443\u043C\u0431\u043B\u0435\u0440\u044B, \u0441\u043B\u0430\u0439\u0434\u0435\u0440\u044B \u0438 \u043A\u0430\u0440\u0442\u043E\u0447\u043A\u0438 MD3"_q
			: u"MD3 Switches, Sliders & Cards"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });
		const auto content = box->verticalLayout();

		AddHeroHeader(
			content,
			isRu ? u"\u042D\u043B\u0435\u043C\u0435\u043D\u0442\u044B MD3 Expressive"_q : u"MD3 Expressive Controls"_q,
			isRu ? u"\u041F\u0435\u0440\u0435\u043A\u043B\u044E\u0447\u0430\u0442\u0435\u043B\u0438, \u0442\u043E\u043B\u0449\u0438\u043D\u0430 \u0441\u043B\u0430\u0439\u0434\u0435\u0440\u043E\u0432 \u0438 \u0441\u043A\u0440\u0443\u0433\u043B\u0435\u043D\u0438\u0435 \u043A\u0430\u0440\u0442\u043E\u0447\u0435\u043A"_q : u"Switches, slider track thickness, and section card corner radius"_q,
			&st::menuIconPalette);

		const auto toggleCard = AddCard(content);
		const auto addToggle = [&](rpl::producer<QString> title, const QString &key, Fn<void(bool)> onToggle) {
			const auto btn = toggleCard->add(object_ptr<Ui::SettingsButton>(
				toggleCard,
				std::move(title),
				st::settingsButtonNoIcon));
			btn->toggleOn(rpl::single(Bool(key)));
			btn->toggledChanges() | rpl::on_next([=](bool v) {
				Config::Instance().setBool(key, v);
				if (onToggle) onToggle(v);
				SyncUiStylePresetKey();
				RepaintAll();
			}, btn->lifetime());
		};
		addToggle(tr::lng_extera_md3_switches(), u"md3_switches"_q, [](bool v) {
			Ui::SetMaterialSwitches(Enabled() && v);
		});
		addToggle(tr::lng_exd_md3_switches_muted(), u"md3_switches_muted"_q, [](bool v) {
			Ui::SetMutedSwitches(Enabled() && v);
		});
		addToggle(tr::lng_extera_md3_sliders(), u"md3_sliders"_q, nullptr);

		AddSectionLabel(
			content,
			isRu ? u"Размеры и скругление"_q : u"Dimensions & Corners"_q);
		const auto slidersCard = AddCard(content, 8);
		const auto fmtPx = [](int v) { return QString::number(v) + u" px"_q; };
		const auto addMetricSlider = [&](
				const QString &title,
				const QString &key,
				int curVal,
				int steps,
				Fn<int(int)> convert,
				int maxVal) {
			auto sliderWithLabel = Settings::MakeSliderWithLabel(
				slidersCard,
				st::settingsScale,
				st::settingsScaleLabel,
				st::normalFont->spacew * 2,
				st::settingsScaleLabel.style.font->width(fmtPx(maxVal)),
				true);
			const auto titleLbl = slidersCard->add(
				object_ptr<Ui::FlatLabel>(
					slidersCard,
					rpl::single(title),
					st::defaultFlatLabel),
				QMargins(style::ConvertScale(14), style::ConvertScale(6), style::ConvertScale(14), 0));
			titleLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
			slidersCard->add(
				std::move(sliderWithLabel.widget),
				QMargins(style::ConvertScale(14), style::ConvertScale(2), style::ConvertScale(14), style::ConvertScale(6)));
			const auto slider = sliderWithLabel.slider;
			const auto valLabel = sliderWithLabel.label;
			slider->setMaterialStyle(Sliders());
			valLabel->setText(fmtPx(curVal));
			const auto applyVal = [=](int val) {
				valLabel->setText(fmtPx(val));
				if (Int(key) != val) {
					Config::Instance().setInt(key, val);
				}
				RepaintAll();
			};
			slider->setPseudoDiscrete(
				steps,
				std::move(convert),
				curVal,
				applyVal,
				applyVal);
		};
		const auto curTh = std::clamp(Int(u"md3_slider_thickness"_q) >= 6 ? Int(u"md3_slider_thickness"_q) : 14, 6, 20);
		addMetricSlider(
			isRu ? u"Толщина слайдеров MD3"_q : u"MD3 Slider Thickness"_q,
			u"md3_slider_thickness"_q,
			curTh,
			8,
			[](int idx) { return 6 + idx * 2; },
			20);
		const auto curRad = std::clamp(Int(u"md3_section_radius"_q) >= 0 ? Int(u"md3_section_radius"_q) : 24, 0, 28);
		addMetricSlider(
			isRu ? u"Радиус карточек и секций"_q : u"Section Card Radius"_q,
			u"md3_section_radius"_q,
			curRad,
			15,
			[](int idx) { return idx * 2; },
			28);

		AddSectionLabel(
			content,
			isRu ? u"Стиль элементов"_q : u"Control Presets"_q);
		const auto presetsCard = AddCard(content);
		const auto addCycleRow = [&](
				const QString &title,
				const QString &key,
				std::vector<QString> labels,
				int defVal) {
			const auto btn = Settings::AddButtonWithLabel(
				presetsCard,
				rpl::single(title),
				Config::Instance().intChanges(key) | rpl::map([=](int v) {
					const auto idx = (v >= 0 && v < int(labels.size())) ? v : defVal;
					return labels[idx];
				}),
				st::settingsButtonNoIcon);
			btn->setClickedCallback([=] {
				const auto cur = Int(key);
				const auto next = (cur + 1) % int(labels.size());
				Config::Instance().setInt(key, next);
				RepaintAll();
			});
		};
		addCycleRow(
			isRu ? u"Стиль тумблеров"_q : u"Switch style"_q,
			u"md3_switch_style"_q,
			{
				u"MD3 Expressive"_q,
				isRu ? u"Классический Telegram"_q : u"Telegram Classic"_q,
				u"iOS"_q,
			},
			0);
		addCycleRow(
			isRu ? u"Размер тумблеров"_q : u"Switch size"_q,
			u"md3_switch_size"_q,
			{
				isRu ? u"Компактный"_q : u"Compact"_q,
				isRu ? u"Обычный"_q : u"Default"_q,
				isRu ? u"Крупный"_q : u"Large"_q,
			},
			1);
		addCycleRow(
			isRu ? u"Стиль разделителей"_q : u"Divider style"_q,
			u"divider_style"_q,
			{
				isRu ? u"Сегменты / по умолчанию"_q : u"Segments / Default"_q,
				isRu ? u"Скрыть"_q : u"Hidden"_q,
				isRu ? u"Тонкая линия"_q : u"Thin Line"_q,
			},
			0);

		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowSettingsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
		box->setTitle(tr::lng_exd_md3_title());
		box->setWidth(std::max(st::boxWideWidth, style::ConvertScale(540)));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });
		const auto content = box->verticalLayout();
		const auto restart = box->lifetime().make_state<bool>(false);
		const auto state = box->lifetime().make_state<PreviewState>(
			ReadState());

		AddHeroHeader(
			content,
			isRu ? u"Оформление Material 3"_q : u"Material 3 Design"_q,
			isRu
				? u"Пресеты стиля, поверхности, контролы, Monet и Liquid Glass"_q
				: u"UI presets, surfaces, controls, Monet colors & Liquid Glass"_q,
			&st::menuIconPalette);

		const auto preview = content->add(
			object_ptr<Ui::FixedHeightWidget>(
				content,
				style::ConvertScale(150)),
			style::margins(
				style::ConvertScale(12),
				0,
				style::ConvertScale(12),
				style::ConvertScale(6)));
		preview->paintRequest(
		) | rpl::on_next([=] {
			auto p = QPainter(preview);
			PaintPreview(p, preview->rect(), *state);
		}, preview->lifetime());
		const auto refresh = [=] {
			*state = ReadState();
			preview->update();
		};

		const auto presetCard = AddCard(content);
		Settings::AddButtonWithLabel(
			presetCard,
			rpl::single(isRu ? u"Пресет оформления"_q : u"UI Style Preset"_q),
			rpl::single(UiStylePresetName(CurrentUiStylePreset(), isRu))
				| rpl::then(Config::Instance().changes() | rpl::map([=](const QString &) {
					return UiStylePresetName(CurrentUiStylePreset(), isRu);
				})),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			ShowUiStylePresetBox(controller);
		});
		AddOption(presetCard, tr::lng_exd_md3_title(), u"md3"_q, [=](bool on) {
			style::SetMd3(on, on ? 1 : 0, false);
			style::SetMd3Grouped(on && Bool(u"md3_grouped"_q));
			style::SetMd3Icons(Icons());
			style::SetMd3Floating(on && Bool(u"md3_floating_field"_q));
			anim::SetExpressive(on && Bool(u"md3_expressive"_q));
			Ui::SetMaterialSwitches(on && Bool(u"md3_switches"_q));
			Ui::SetMutedSwitches(on && Bool(u"md3_switches_muted"_q));
			Ui::SetMaterialSwitchStyle(on ? Int(u"md3_switch_style"_q) : 1);
			Ui::SetMaterialSwitchSize(on ? Int(u"md3_switch_size"_q) : 1);
			Ui::SetDividerStyle(on ? Int(u"divider_style"_q) : 0);
			SyncUiStylePresetKey();
			*restart = true;
			refresh();
			RepaintAll();
		});
		Ui::AddSkip(content);
		Ui::AddDividerText(content, tr::lng_exd_md3_about());

		AddSectionLabel(content, tr::lng_exd_md3_view(tr::now));
		const auto viewCard = AddCard(content);
		const auto fontName = [] {
			return Bool(u"md3_google_sans"_q)
				? QString::fromLatin1(kGoogleSans)
				: tr::lng_exd_md3_font_telegram(tr::now);
		};
		const auto fontLabel = content->lifetime().make_state<
			rpl::variable<QString>>(fontName());
		Settings::AddButtonWithLabel(
			viewCard,
			tr::lng_exd_md3_font(),
			fontLabel->value(),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			const auto options = std::vector<QString>{
				QString::fromLatin1(kGoogleSans),
				tr::lng_exd_md3_font_telegram(tr::now),
			};
			const auto weakBox = base::make_weak(box.get());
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

		AddSectionLabel(content, tr::lng_exd_md3_icons(tr::now));
		const auto iconsCard = AddCard(content, 10);
		const auto cardHeight = st::exdIconsCardHeight;
		const auto labelSkip = style::ConvertScale(8);
		const auto labelHeight = st::semiboldFont->height;
		const auto picker = iconsCard->add(
			object_ptr<Ui::FixedHeightWidget>(
				iconsCard,
				cardHeight + labelSkip + labelHeight + style::ConvertScale(6)),
			style::margins(style::ConvertScale(12), 0, style::ConvertScale(12), 0));
		const auto selected = picker->lifetime().make_state<
			rpl::variable<bool>>(Bool(u"md3_icons"_q));
		for (auto i = 0; i != 2; ++i) {
			const auto md3 = (i == 1);
			const auto button = Ui::CreateChild<ReactiveButton>(picker);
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
				const auto md3On = Enabled();
				const auto tokens = CurrentSurfaceTokens();
				const auto accent = md3On ? tokens.primary : st::windowActiveTextFg->c;
				const auto border = style::ConvertScaleExact(1.6);
				const auto card = QRectF(button->rect().left(), 0, button->width(), cardHeight)
					.marginsRemoved(QMarginsF(border, border, border, border) / 2.);
				const auto radius = card.height() / 2.;
				const auto pillBg = md3On
					? (active ? tokens.primaryContainer : tokens.surfaceContainerHigh)
					: (active ? Mix(st::windowBgOver->c, accent, 0.12) : st::windowBgOver->c);
				p.setPen(active ? QPen(EnsureWcagAaLarge(accent, pillBg), border) : Qt::NoPen);
				p.setBrush(pillBg);
				p.drawRoundedRect(card, radius, radius);
				const auto stateFg = (md3On && active)
					? tokens.onPrimaryContainer
					: tokens.onSurface;
				if (button->isDown()) {
					PaintStateLayer(p, card, stateFg, StateLayer::Pressed, radius);
				} else if (button->isOver()) {
					PaintStateLayer(p, card, stateFg, StateLayer::Hover, radius);
				}
				const auto icons = md3
					? std::array{
						&st::exdIconsNoMd3MgFolder,
						&st::exdIconsNoMd3MgChats,
						&st::exdIconsNoMd3MgSend }
					: std::array{
						&st::exdIconsNoMd3StdFolder,
						&st::exdIconsNoMd3StdChats,
						&st::exdIconsNoMd3StdSend };
				const auto gap = style::ConvertScale(16);
				auto total = gap * 2;
				for (const auto icon : icons) {
					total += icon->width();
				}
				auto x = int(card.center().x()) - total / 2;
				const auto color = active
					? EnsureWcagAaLarge(md3On ? tokens.onPrimaryContainer : accent, pillBg)
					: (md3On ? tokens.onSurfaceVariant : st::windowSubTextFg->c);
				for (const auto icon : icons) {
					icon->paint(
						p,
						x,
						int(card.center().y()) - icon->height() / 2,
						button->width(),
						color);
					x += icon->width() + gap;
				}
				const auto labelBg = md3On
					? tokens.surfaceContainer
					: st::windowBg->c;
				p.setFont(st::semiboldFont);
				p.setPen(active
					? EnsureWcagAaBody(accent, labelBg)
					: st::windowFg->c);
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
				Config::Instance().setInt(u"icon_pack"_q, md3 ? 1 : 0);
				style::SetMd3Icons(Icons());
				SyncUiStylePresetKey();
				*restart = true;
			});
		}
		Ui::AddSkip(content);
		const auto layoutCard = AddCard(content);
		AddOption(
			layoutCard,
			tr::lng_exd_md3_grouped(),
			u"md3_grouped"_q,
			[=](bool value) {
				style::SetMd3Grouped(Enabled() && value);
				SyncUiStylePresetKey();
				refresh();
				RepaintAll();
			});
		AddOption(
			layoutCard,
			tr::lng_exd_md3_rounded_selection(),
			u"md3_rounded_selection"_q,
			[=](bool) {
				SyncUiStylePresetKey();
				refresh();
				RepaintAll();
			});
		AddOption(
			layoutCard,
			tr::lng_exd_md3_floating_field(),
			u"md3_floating_field"_q,
			[=](bool value) {
				style::SetMd3Floating(Enabled() && value);
				SyncUiStylePresetKey();
				refresh();
				RepaintAll();
			});
		AddOption(
			layoutCard,
			tr::lng_exd_md3_drawer_corners(),
			u"md3_drawer_corners"_q,
			[=](bool) {
				SyncUiStylePresetKey();
				refresh();
			});
		AddOption(
			layoutCard,
			tr::lng_exd_md3_expressive(),
			u"md3_expressive"_q,
			[=](bool value) {
				anim::SetExpressive(Enabled() && value);
				SyncUiStylePresetKey();
			});
		AddOption(
			layoutCard,
			rpl::single(isRu ? u"Цветные кружки меню (M3ListItems)"_q : u"Pastel Menu Badges (M3ListItems)"_q),
			u"m3_list_items"_q,
			[=](bool) {
				SyncUiStylePresetKey();
				RepaintAll();
			});
		Ui::AddSkip(content);
		Ui::AddDividerText(content, tr::lng_exd_md3_view_about());

		AddSectionLabel(content, tr::lng_exd_md3_controls(tr::now));
		const auto controlsCard = AddCard(content);
		AddOption(
			controlsCard,
			tr::lng_extera_md3_switches(),
			u"md3_switches"_q,
			[=](bool value) {
				Ui::SetMaterialSwitches(Enabled() && value);
				SyncUiStylePresetKey();
				RepaintAll();
			});
		AddOption(
			controlsCard,
			tr::lng_exd_md3_switches_muted(),
			u"md3_switches_muted"_q,
			[=](bool value) {
				Ui::SetMutedSwitches(Enabled() && value);
				SyncUiStylePresetKey();
				RepaintAll();
			});
		AddOption(
			controlsCard,
			tr::lng_extera_md3_sliders(),
			u"md3_sliders"_q,
			[=](bool) {
				SyncUiStylePresetKey();
				RepaintAll();
			});

		AddSectionLabel(content, tr::lng_exd_monet_dynamic(tr::now));
		const auto monetCard = AddCard(content);
		AddOption(
			monetCard,
			tr::lng_exd_monet_dynamic(),
			u"md3_monet_dynamic"_q,
			[=](bool) { ScheduleMonetReapply(); });
		Settings::AddButtonWithLabel(
			monetCard,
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
			monetCard,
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
			monetCard,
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
			monetCard,
			tr::lng_exd_icon_packs(),
			Config::Instance().intChanges(
				u"icon_pack"_q
			) | rpl::map([](int pack) {
				return (pack != 0)
					? tr::lng_exd_icon_pack_material(tr::now)
					: tr::lng_exd_icon_pack_default(tr::now);
			}),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			ShowIconPacksBox(controller);
		});
		Settings::AddButtonWithLabel(
			monetCard,
			rpl::single(isRu ? u"Плавающая кнопка (FAB)"_q : u"Floating Action Button (FAB)"_q),
			Config::Instance().boolChanges(u"fab_enabled"_q) | rpl::map([=](bool on) {
				return on ? (isRu ? u"Вкл"_q : u"On"_q) : (isRu ? u"Выкл"_q : u"Off"_q);
			}),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			Exd::Fab::ShowSettingsBox(controller);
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
				ApplyUiStylePreset(UiStylePreset::Classic);
				Config::Instance().saveNow();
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

int BoxWidth() {
	return std::max(st::boxWideWidth, style::ConvertScale(500));
}

not_null<Ui::VerticalLayout*> AddCard(
		not_null<Ui::VerticalLayout*> container,
		int verticalPadding) {
	const auto vPad = style::ConvertScale(verticalPadding);
	const auto hMargin = style::ConvertScale(12);
	const auto card = container->add(
		object_ptr<Ui::RpWidget>(container),
		style::margins(hMargin, 0, hMargin, 0));
	const auto inner = Ui::CreateChild<Ui::VerticalLayout>(card);

	const auto syncSize = [=] {
		const auto w = card->width();
		if (w <= 0) {
			return;
		}
		inner->resizeToWidth(w);
		inner->moveToLeft(0, vPad);
		card->resize(w, inner->height() + vPad * 2);
	};
	card->widthValue() | rpl::on_next([=](int) {
		syncSize();
	}, card->lifetime());
	inner->heightValue() | rpl::on_next([=](int) {
		syncSize();
	}, inner->lifetime());

	card->paintRequest() | rpl::on_next([=] {
		if (!Enabled()) {
			return;
		}
		auto allSegRows = true;
		auto allGroupedButtons = style::Md3Grouped();
		auto visibleCount = 0;
		for (auto i = 0; i < inner->count(); ++i) {
			const auto w = inner->widgetAt(i).get();
			if (!w || w->isHidden() || w->height() <= 0) {
				continue;
			}
			++visibleCount;
			if (!w->property("exd_md3_seg_row").toBool()) {
				allSegRows = false;
			}
			if (allGroupedButtons && !dynamic_cast<Ui::SettingsButton*>(w)) {
				allGroupedButtons = false;
			}
		}
		if (visibleCount > 0 && (allSegRows || allGroupedButtons)) {
			// Segmented rows (AddCardRow) and Md3Grouped SettingsButtons paint their
			// own 24px-outer / 4px-inner / 2px-gap tonal segments with transparent gaps.
			return;
		}
		auto p = QPainter(card);
		auto hq = PainterHighQualityEnabler(p);
		const auto tokens = CurrentSurfaceTokens();
		const auto rect = QRectF(card->rect());
		const auto radius = CardOuterRadius();
		PaintSquircle(p, rect, tokens.surfaceContainer, radius, 0.65);
	}, card->lifetime());

	return inner;
}

void AddHeroHeader(
		not_null<Ui::VerticalLayout*> container,
		const QString &title,
		const QString &subtitle,
		const style::icon *icon,
		const QString &badge) {
	const auto hMargin = style::ConvertScale(12);
	const auto padX = style::ConvertScale(14);
	const auto padY = style::ConvertScale(10);
	const auto iconBoxSize = style::ConvertScale(34);
	const auto gap = style::ConvertScale(12);
	const auto titleFont = st::semiboldFont;
	const auto subFont = st::normalFont;
	const auto textGap = style::ConvertScale(2);
	const auto textHeight = titleFont->height
		+ (subtitle.isEmpty() ? 0 : (textGap + subFont->height));
	const auto height = std::max(
		icon ? iconBoxSize : 0,
		textHeight) + padY * 2;

	const auto header = container->add(
		object_ptr<Ui::FixedHeightWidget>(container, height),
		style::margins(hMargin, style::ConvertScale(2), hMargin, style::ConvertScale(6)));

	header->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(header);
		auto hq = PainterHighQualityEnabler(p);
		const auto md3On = Enabled();
		const auto tokens = CurrentSurfaceTokens();
		const auto rect = QRectF(header->rect());
		const auto bg = md3On
			? Mix(tokens.surfaceContainer, tokens.primaryContainer, 0.14)
			: st::windowBg->c;
		if (md3On) {
			PaintSquircle(p, rect, bg, CardOuterRadius(), 0.65);
		} else {
			p.fillRect(rect, bg);
			p.fillRect(
				QRectF(rect.left(), rect.bottom() - 1., rect.width(), 1.),
				st::boxDividerBg->c);
		}

		auto left = padX;
		if (icon) {
			const auto iconRect = QRectF(
				left,
				(header->height() - iconBoxSize) / 2.,
				iconBoxSize,
				iconBoxSize);
			if (md3On) {
				PaintSquircle(p, iconRect, tokens.primaryContainer, ShapeRadius(ShapeScale::Medium), 0.65);
				icon->paintInCenter(p, iconRect.toRect(), tokens.onPrimaryContainer);
			} else {
				icon->paintInCenter(p, iconRect.toRect(), st::windowSubTextFg->c);
			}
			left += iconBoxSize + gap;
		}

		auto right = header->width() - padX;
		if (!badge.isEmpty()) {
			const auto badgeFont = st::normalFont;
			const auto badgePadX = style::ConvertScale(8);
			const auto badgeH = style::ConvertScale(20);
			const auto badgeW = badgeFont->width(badge) + badgePadX * 2;
			const auto badgeRect = QRectF(
				right - badgeW,
				(header->height() - badgeH) / 2.,
				badgeW,
				badgeH);
			const auto badgeBg = md3On ? tokens.secondaryContainer : st::windowBgOver->c;
			const auto badgeFg = md3On ? tokens.onSecondaryContainer : st::windowSubTextFg->c;
			if (md3On) {
				PaintSquircle(p, badgeRect, badgeBg, badgeH / 2., 0.65);
			} else {
				p.setPen(Qt::NoPen);
				p.setBrush(badgeBg);
				p.drawRoundedRect(badgeRect, style::ConvertScale(4), style::ConvertScale(4));
			}
			p.setFont(badgeFont);
			p.setPen(EnsureWcagAaBody(badgeFg, badgeBg));
			p.drawText(badgeRect, Qt::AlignCenter, badge);
			right -= badgeW + style::ConvertScale(10);
		}

		const auto avail = std::max(0, right - left);
		const auto totalTextH = titleFont->height
			+ (subtitle.isEmpty() ? 0 : (textGap + subFont->height));
		auto y = (header->height() - totalTextH) / 2;
		p.setFont(titleFont);
		p.setPen(EnsureWcagAaBody(md3On ? tokens.onSurface : st::windowFg->c, bg));
		p.drawText(
			QRect(left, y, avail, titleFont->height),
			Qt::AlignLeft | Qt::AlignVCenter,
			titleFont->elided(title, avail));
		if (!subtitle.isEmpty()) {
			y += titleFont->height + textGap;
			p.setFont(subFont);
			p.setPen(EnsureWcagAaBody(md3On ? tokens.onSurfaceVariant : st::windowSubTextFg->c, bg));
			p.drawText(
				QRect(left, y, avail, subFont->height),
				Qt::AlignLeft | Qt::AlignVCenter,
				subFont->elided(subtitle, avail));
		}
	}, header->lifetime());
}

void AddSectionLabel(
		not_null<Ui::VerticalLayout*> container,
		const QString &title) {
	container->add(
		object_ptr<Ui::FlatLabel>(
			container,
			rpl::single(title),
			st::defaultSubsectionTitle),
		style::margins(
			style::ConvertScale(18),
			style::ConvertScale(12),
			style::ConvertScale(18),
			style::ConvertScale(4)));
}

not_null<Ui::SettingsButton*> AddCardToggle(
		not_null<Ui::VerticalLayout*> card,
		const QString &title,
		bool checked,
		Fn<void(bool)> onChanged) {
	const auto btn = card->add(
		object_ptr<Ui::SettingsButton>(
			card,
			rpl::single(title),
			st::settingsButtonNoIcon));
	btn->toggleOn(rpl::single(checked));
	btn->toggledChanges(
	) | rpl::on_next([cb = std::move(onChanged)](bool value) {
		if (cb) {
			cb(value);
		}
	}, btn->lifetime());
	return btn;
}

not_null<Ui::AbstractButton*> AddCardRow(
		not_null<Ui::VerticalLayout*> card,
		const QString &title,
		const QString &subtitle,
		Fn<void()> onClick,
		const QString &badgeText,
		QColor badgeBg,
		QColor badgeFg,
		bool active,
		const style::icon *icon) {
	const auto btn = card->add(object_ptr<ReactiveButton>(card));
	btn->setProperty("exd_md3_seg_row", true);
	const auto h = subtitle.isEmpty()
		? style::ConvertScale(46)
		: style::ConvertScale(58);
	btn->resize(btn->width(), h);
	btn->setMinimumHeight(h);
	btn->setMaximumHeight(h);
	btn->setClickedCallback(std::move(onClick));

	btn->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(btn);
		auto hq = PainterHighQualityEnabler(p);
		const auto md3On = Enabled();
		const auto tokens = CurrentSurfaceTokens();
		const auto full = QRectF(btn->rect());

		auto isFirst = true;
		auto isLast = true;
		auto seenSelf = false;
		for (auto i = 0; i < card->count(); ++i) {
			const auto w = card->widgetAt(i).get();
			if (!w || w->isHidden() || w->height() <= 0) {
				continue;
			}
			if (w == btn) {
				seenSelf = true;
			} else if (!seenSelf) {
				isFirst = false;
			} else {
				isLast = false;
				break;
			}
		}

		QColor rowBg;
		if (md3On) {
			const auto gapHalf = style::ConvertScaleExact(1.5);
			const auto segRect = full.adjusted(
				0.,
				isFirst ? 0. : gapHalf,
				0.,
				isLast ? 0. : -gapHalf);
			const auto outerR = CardOuterRadius();
			const auto innerR = SegmentedInnerRadius(outerR);
			const auto segPath = SegmentedRectPath(
				segRect,
				isFirst ? outerR : innerR,
				isLast ? outerR : innerR);
			rowBg = active
				? tokens.primaryContainer
				: tokens.surfaceContainer;
			p.setPen(Qt::NoPen);
			p.fillPath(segPath, rowBg);
			const auto stateFg = active
				? tokens.onPrimaryContainer
				: tokens.onSurface;
			if (btn->isDown()) {
				p.fillPath(segPath, StateLayerColor(stateFg, StateLayer::Pressed));
			} else if (btn->isOver()) {
				p.fillPath(segPath, StateLayerColor(stateFg, StateLayer::Hover));
			}
		} else {
			rowBg = active
				? Mix(st::windowBg->c, st::windowBgActive->c, 0.12)
				: (btn->isDown() || btn->isOver())
				? st::windowBgOver->c
				: st::windowBg->c;
			p.fillRect(full, rowBg);
			if (!isLast) {
				p.fillRect(
					QRectF(full.left(), full.bottom() - 1., full.width(), 1.),
					st::boxDividerBg->c);
			}
		}

		auto left = style::ConvertScale(14);
		if (icon) {
			const auto iconTop = (btn->height() - icon->height()) / 2;
			const auto iconColor = md3On
				? (active ? tokens.onPrimaryContainer : tokens.onSurfaceVariant)
				: (active ? st::windowActiveTextFg->c : st::windowSubTextFg->c);
			icon->paint(
				p,
				left,
				iconTop,
				btn->width(),
				iconColor);
			left += icon->width() + style::ConvertScale(12);
		}

		auto right = btn->width() - style::ConvertScale(14);
		if (!badgeText.isEmpty()) {
			const auto badgeFont = st::normalFont;
			const auto padX = style::ConvertScale(8);
			const auto badgeH = style::ConvertScale(20);
			const auto badgeW = badgeFont->width(badgeText) + padX * 2;
			const auto badgeRect = QRectF(
				right - badgeW,
				(btn->height() - badgeH) / 2.,
				badgeW,
				badgeH);
			const auto bg = badgeBg.isValid()
				? badgeBg
				: (md3On
					? (active ? tokens.primary : tokens.secondaryContainer)
					: (active ? st::windowBgActive->c : st::windowBgOver->c));
			const auto fg = badgeFg.isValid()
				? badgeFg
				: (md3On
					? (active ? tokens.onPrimary : tokens.onSecondaryContainer)
					: (active ? st::windowFgActive->c : st::windowFg->c));
			if (md3On) {
				PaintSquircle(p, badgeRect, bg, badgeH / 2., 0.65);
			} else {
				p.setPen(Qt::NoPen);
				p.setBrush(bg);
				p.drawRoundedRect(badgeRect, style::ConvertScale(4), style::ConvertScale(4));
			}
			p.setFont(badgeFont);
			p.setPen(EnsureWcagAaBody(fg, bg));
			p.drawText(badgeRect, Qt::AlignCenter, badgeText);
			right -= badgeW + style::ConvertScale(10);
		}

		const auto avail = std::max(0, right - left);
		const auto titleFont = active ? st::semiboldFont : st::normalFont;
		const auto subFont = st::normalFont;
		const auto totalH = titleFont->height
			+ (subtitle.isEmpty() ? 0 : (style::ConvertScale(2) + subFont->height));
		auto y = (btn->height() - totalH) / 2;
		p.setFont(titleFont);
		p.setPen(EnsureWcagAaBody(
			md3On
				? (active ? tokens.onPrimaryContainer : tokens.onSurface)
				: (active ? st::windowActiveTextFg->c : st::windowFg->c),
			rowBg));
		p.drawText(
			QRect(left, y, avail, titleFont->height),
			Qt::AlignLeft | Qt::AlignVCenter,
			titleFont->elided(title, avail));
		if (!subtitle.isEmpty()) {
			y += titleFont->height + style::ConvertScale(2);
			p.setFont(subFont);
			const auto subFg = (md3On && active)
				? Mix(tokens.onPrimaryContainer, tokens.primaryContainer, 0.22)
				: (md3On ? tokens.onSurfaceVariant : st::windowSubTextFg->c);
			p.setPen(EnsureWcagAaBody(subFg, rowBg));
			p.drawText(
				QRect(left, y, avail, subFont->height),
				Qt::AlignLeft | Qt::AlignVCenter,
				subFont->elided(subtitle, avail));
		}
	}, btn->lifetime());

	return btn;
}

namespace {

[[nodiscard]] QColor M3Tone(
		QColor top,
		QColor bottom,
		float lightness) {
	const auto b = bottom.isValid() ? bottom : top;
	const auto blended = QColor(
		(top.red() + b.red()) / 2,
		(top.green() + b.green()) / 2,
		(top.blue() + b.blue()) / 2);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	using HslFloat = float;
#else
	using HslFloat = qreal;
#endif
	HslFloat h = 0;
	HslFloat s = 0;
	HslFloat l = 0;
	HslFloat a = 1;
	blended.getHslF(&h, &s, &l, &a);
	if (h < HslFloat(0)) {
		h = HslFloat(0);
	}
	s = std::clamp(s, HslFloat(0.55), HslFloat(1.0));
	return QColor::fromHslF(h, s, HslFloat(lightness), HslFloat(1.0));
}

} // namespace

bool M3ListItemsEnabled() {
	return Enabled() && Exd::Bool(u"m3_list_items"_q);
}

QColor M3TonalBackground(QColor top, QColor bottom) {
	return M3Tone(top, bottom, 0.82f);
}

QColor M3TonalForeground(QColor top, QColor bottom) {
	return M3Tone(top, bottom, 0.32f);
}

void RepaintAll() {
	for (const auto widget : QApplication::topLevelWidgets()) {
		if (!widget) {
			continue;
		}
		widget->update();
		for (const auto child : widget->findChildren<QWidget*>()) {
			if (child && child->isVisible()) {
				child->update();
			}
		}
	}
}

} // namespace Exd::Md3
