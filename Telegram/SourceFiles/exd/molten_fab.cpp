/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "exd/molten_fab.h"

#include "boxes/contacts_box.h"
#include "core/click_handler_types.h"
#include "data/data_user.h"
#include "exd/exd_ai_chat.h"
#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "exd/molten_avatar_shapes.h"
#include "exd/molten_qr.h"
#include "lang/lang_instance.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "settings/settings_common.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/style/style_core.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_session_controller.h"
#include "styles/style_basic.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <QtCore/QDateTime>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointF>
#include <QtCore/QStringList>
#include <QtGui/QContextMenuEvent>
#include <QtGui/QCursor>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPaintEvent>
#include <QtGui/QLinearGradient>
#include <QtGui/QRadialGradient>
#include <QtWidgets/QApplication>

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>

namespace Exd::Fab {
namespace {

constexpr double kPi = 3.14159265358979323846;

[[nodiscard]] bool IsRu() {
	return Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
}

[[nodiscard]] QString DefaultItemsString() {
	return u"chat,group,channel,saved,contacts,ai,qr"_q;
}

struct ActionMeta {
	const char *key;
	const char *labelRu;
	const char *labelEn;
};

constexpr ActionMeta kAllActions[] = {
	{ "chat", "\u041D\u043E\u0432\u043E\u0435 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0435", "New Message" },
	{ "group", "\u041D\u043E\u0432\u0430\u044F \u0433\u0440\u0443\u043F\u043F\u0430", "New Group" },
	{ "channel", "\u041D\u043E\u0432\u044B\u0439 \u043A\u0430\u043D\u0430\u043B", "New Channel" },
	{ "saved", "\u0418\u0437\u0431\u0440\u0430\u043D\u043D\u043E\u0435", "Saved Messages" },
	{ "contacts", "\u0414\u043E\u0431\u0430\u0432\u0438\u0442\u044C \u043A\u043E\u043D\u0442\u0430\u043A\u0442", "Add Contact" },
	{ "ai", "AI-\u0447\u0430\u0442", "AI Chat" },
	{ "qr", "\u041C\u043E\u0439 QR-\u043A\u043E\u0434", "My QR Code" },
	{ "settings", "\u041D\u0430\u0441\u0442\u0440\u043E\u0439\u043A\u0438", "Settings" },
};

// Map FAB shape IDs so legacy 0..3 keep their exact defaults while exposing
// every single one of the 44 shapes from Exd::AvatarShapes::ShapePath.
// 0 = MD3 Squircle (r=17px), 1 = Circle (r=50%), 2 = Soft Square,
// 3 = Clover 8 (kShapeClover8), 4..45 = all remaining AvatarShapes IDs.
[[nodiscard]] const std::vector<int> &ExtraAvatarShapeIds() {
	static const std::vector<int> ids = [] {
		std::vector<int> out;
		out.reserve(Exd::AvatarShapes::kShapesCount);
		for (int i = 0; i < Exd::AvatarShapes::kShapesCount; ++i) {
			if (i == Exd::AvatarShapes::kShapeCircle
				|| i == Exd::AvatarShapes::kShapeClover8) {
				continue;
			}
			out.push_back(i);
		}
		return out;
	}();
	return ids;
}

[[nodiscard]] int MapFabShapeIdToAvatarShape(int shapeId) {
	if (shapeId == 1) {
		return Exd::AvatarShapes::kShapeCircle;
	}
	if (shapeId == 3) {
		return Exd::AvatarShapes::kShapeClover8;
	}
	const auto &extra = ExtraAvatarShapeIds();
	const auto idx = shapeId - 4;
	if (idx >= 0 && idx < int(extra.size())) {
		return extra[idx];
	}
	return -1;
}

[[nodiscard]] QString ActionLabel(const QString &key, bool isRu) {
	for (const auto &meta : kAllActions) {
		if (key == QLatin1String(meta.key)) {
			return isRu
				? QString::fromUtf8(meta.labelRu)
				: QString::fromUtf8(meta.labelEn);
		}
	}
	return key;
}

[[nodiscard]] QString ActiveItemKeysString() {
	auto raw = Exd::String(u"fab_items"_q).trimmed();
	return raw.isEmpty() ? DefaultItemsString() : raw;
}

[[nodiscard]] QColor ParseOptionalHex(const QString &raw) {
	const auto t = raw.trimmed();
	if (t.isEmpty()) {
		return QColor();
	}
	const auto c = QColor(t.startsWith('#') ? t : (u"#"_q + t));
	return c.isValid() ? c : QColor();
}

[[nodiscard]] QString ConfigStringOpt(const QString &key) {
	const auto v = Exd::Config::Instance().valueOf(key);
	return (v.isString()) ? v.toString().trimmed() : QString();
}

[[nodiscard]] int ConfigIntOpt(const QString &key, int fallback) {
	const auto v = Exd::Config::Instance().valueOf(key);
	if (v.isUndefined() || v.isNull()) {
		return fallback;
	}
	return v.toInt(fallback);
}

[[nodiscard]] QStringList ActiveItemKeysImpl() {
	const auto raw = ActiveItemKeysString();
	QStringList result;
	const auto parts = raw.split(u',', Qt::SkipEmptyParts);
	for (const auto &part : parts) {
		const auto trimmed = part.trimmed();
		if (trimmed.isEmpty() || result.contains(trimmed)) {
			continue;
		}
		for (const auto &meta : kAllActions) {
			if (trimmed == QLatin1String(meta.key)) {
				result.push_back(trimmed);
				break;
			}
		}
	}
	if (result.isEmpty()) {
		result.push_back(u"chat"_q);
	}
	return result;
}

[[nodiscard]] bool IsDarkTheme() {
	return Exd::Md3::RelativeLuminance(st::windowBg->c) < 0.18;
}

[[nodiscard]] QColor BlendColor(const QColor &a, const QColor &b, float64 t) {
	const auto k = std::clamp(t, 0.0, 1.0);
	return QColor::fromRgbF(
		a.redF() + (b.redF() - a.redF()) * k,
		a.greenF() + (b.greenF() - a.greenF()) * k,
		a.blueF() + (b.blueF() - a.blueF()) * k,
		a.alphaF() + (b.alphaF() - a.alphaF()) * k);
}

void PaintElevationShadow(
		QPainter &p,
		const QPainterPath &path,
		float64 elevationScale,
		bool dark) {
	if (elevationScale <= 0.01) {
		return;
	}
	struct Layer {
		float64 yOff;
		float64 spread;
		float64 alphaLight;
		float64 alphaDark;
	};
	const Layer layers[] = {
		{ 3.2 * elevationScale, 5.5 * elevationScale, 0.042, 0.11 },
		{ 1.8 * elevationScale, 2.6 * elevationScale, 0.072, 0.17 },
		{ 0.6 * elevationScale, 1.2 * elevationScale, 0.040, 0.09 },
	};
	p.save();
	p.setBrush(Qt::NoBrush);
	for (const auto &layer : layers) {
		auto shadowColor = QColor(0, 0, 0);
		shadowColor.setAlphaF(dark ? layer.alphaDark : layer.alphaLight);
		const auto penW = style::ConvertScaleExact(layer.spread * 2.0);
		const auto dy = style::ConvertScaleExact(layer.yOff);
		p.save();
		p.translate(0.0, dy);
		p.setPen(QPen(shadowColor, penW, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		p.setBrush(shadowColor);
		p.drawPath(path);
		p.restore();
	}
	p.restore();
}

struct FabColors {
	QColor bg;
	QColor fg;
	QColor pillBg;
	QColor pillFg;
	QColor pillIcon;
};

[[nodiscard]] FabColors ResolveFabColors(
		ColorStyle style,
		ItemStyle itemStyle,
		bool md3Enabled,
		bool useGlassPills = false,
		bool useGlassFab = false,
		bool isActive = false) {
	FabColors out;
	if (!md3Enabled) {
		out.bg = st::windowBgActive->c;
		out.fg = Exd::Md3::EnsureWcagAaBody(st::windowFgActive->c, out.bg);
		out.pillBg = st::windowBg->c;
		out.pillFg = Exd::Md3::EnsureWcagAaBody(st::windowFg->c, out.pillBg);
		out.pillIcon = Exd::Md3::EnsureWcagAaBody(st::windowBgActive->c, out.pillBg);
	} else {
		const auto tokens = Exd::Md3::CurrentSurfaceTokens();
		switch (style) {
		case ColorStyle::PrimaryContainer:
			out.bg = tokens.primaryContainer;
			out.fg = Exd::Md3::EnsureWcagAaBody(tokens.onPrimaryContainer, out.bg);
			break;
		case ColorStyle::SecondaryContainer:
			out.bg = tokens.secondaryContainer;
			out.fg = Exd::Md3::EnsureWcagAaBody(tokens.onSecondaryContainer, out.bg);
			break;
		case ColorStyle::SurfaceHigh:
			out.bg = tokens.surfaceContainerHighest;
			out.fg = Exd::Md3::EnsureWcagAaBody(tokens.primary, out.bg);
			break;
		case ColorStyle::Primary:
		default:
			out.bg = tokens.primary;
			out.fg = Exd::Md3::EnsureWcagAaBody(tokens.onPrimary, out.bg);
			break;
		}

		switch (itemStyle) {
		case ItemStyle::Card:
			out.pillBg = tokens.surfaceContainerHigh;
			out.pillFg = Exd::Md3::EnsureWcagAaBody(tokens.onSurface, out.pillBg);
			out.pillIcon = Exd::Md3::EnsureWcagAaBody(tokens.primary, out.pillBg);
			break;
		case ItemStyle::FilledTonal:
			out.pillBg = tokens.primaryContainer;
			out.pillFg = Exd::Md3::EnsureWcagAaBody(tokens.onPrimaryContainer, out.pillBg);
			out.pillIcon = out.pillFg;
			break;
		case ItemStyle::GlassOutline:
			out.pillBg = tokens.surfaceContainerHighest;
			out.pillFg = Exd::Md3::EnsureWcagAaBody(tokens.onSurface, out.pillBg);
			out.pillIcon = Exd::Md3::EnsureWcagAaBody(tokens.primary, out.pillBg);
			break;
		case ItemStyle::Capsule:
		default:
			out.pillBg = out.bg;
			out.pillFg = out.fg;
			out.pillIcon = out.fg;
			break;
		}
		if (useGlassPills) {
			const auto glassBackdropEstimate = BlendColor(
				st::windowBg->c,
				out.pillBg,
				0.22);
			out.pillFg = Exd::Md3::EnsureWcagAaBody(
				tokens.onSurface,
				glassBackdropEstimate);
			out.pillIcon = out.pillFg;
		}
		if (useGlassFab) {
			const auto fabGlassEstimate = BlendColor(
				st::windowBg->c,
				out.bg,
				0.34);
			if (!Exd::Md3::MeetsWcagAaBody(out.fg, fabGlassEstimate)) {
				out.fg = Exd::Md3::EnsureWcagAaBody(
					tokens.onSurface,
					fabGlassEstimate);
			}
		}
	}

	// Custom color overrides (fab_color / fab_active_color / fab_icon_color / fab_active_icon_color)
	const auto customBg = ParseOptionalHex(ConfigStringOpt(
		isActive ? u"fab_active_color"_q : u"fab_color"_q));
	if (customBg.isValid()) {
		out.bg = customBg;
		out.fg = Exd::Md3::EnsureWcagAaBody(out.fg, out.bg);
		if (itemStyle == ItemStyle::Capsule && !isActive) {
			out.pillBg = out.bg;
			out.pillFg = out.fg;
			out.pillIcon = out.fg;
		}
	}
	const auto customFg = ParseOptionalHex(ConfigStringOpt(
		isActive ? u"fab_active_icon_color"_q : u"fab_icon_color"_q));
	if (customFg.isValid()) {
		out.fg = customFg;
		if (itemStyle == ItemStyle::Capsule && !isActive) {
			out.pillFg = customFg;
			out.pillIcon = customFg;
		}
	}
	return out;
}

[[nodiscard]] QString SizeNameImpl(Size size, bool isRu) {
	switch (size) {
	case Size::Compact:
		return isRu ? u"\u041A\u043E\u043C\u043F\u0430\u043A\u0442\u043D\u044B\u0439 (48px)"_q : u"Compact (48px)"_q;
	case Size::Large:
		return isRu ? u"\u041A\u0440\u0443\u043F\u043D\u044B\u0439 (64px)"_q : u"Large (64px)"_q;
	case Size::Standard:
	default:
		return isRu ? u"\u0421\u0442\u0430\u043D\u0434\u0430\u0440\u0442\u043D\u044B\u0439 (56px)"_q : u"Standard (56px)"_q;
	}
}

[[nodiscard]] QString AlignmentNameImpl(Alignment align, bool isRu) {
	return (align == Alignment::Left)
		? (isRu ? u"\u0421\u043B\u0435\u0432\u0430"_q : u"Left"_q)
		: (isRu ? u"\u0421\u043F\u0440\u0430\u0432\u0430"_q : u"Right"_q);
}

[[nodiscard]] QString ColorStyleNameImpl(ColorStyle style, bool isRu) {
	switch (style) {
	case ColorStyle::PrimaryContainer:
		return isRu ? u"\u0422\u043E\u043D\u0430\u043B\u044C\u043D\u044B\u0439 (Primary Container)"_q : u"Tonal (Primary Container)"_q;
	case ColorStyle::SecondaryContainer:
		return isRu ? u"\u0412\u0442\u043E\u0440\u0438\u0447\u043D\u044B\u0439 (Secondary)"_q : u"Secondary Container"_q;
	case ColorStyle::SurfaceHigh:
		return isRu ? u"\u041F\u043E\u0432\u0435\u0440\u0445\u043D\u043E\u0441\u0442\u044C (Surface)"_q : u"Surface Container"_q;
	case ColorStyle::Primary:
	default:
		return isRu ? u"\u0410\u043A\u0446\u0435\u043D\u0442 (Primary)"_q : u"Accent (Primary)"_q;
	}
}

[[nodiscard]] QString ItemStyleNameImpl(ItemStyle style, bool isRu) {
	switch (style) {
	case ItemStyle::Card:
		return isRu ? u"\u041A\u0430\u0440\u0442\u043E\u0447\u043A\u0430 (Card)"_q : u"Card"_q;
	case ItemStyle::FilledTonal:
		return isRu ? u"\u0422\u043E\u043D\u0430\u043B\u044C\u043D\u0430\u044F (Filled Tonal)"_q : u"Filled Tonal"_q;
	case ItemStyle::GlassOutline:
		return isRu ? u"\u0421\u0442\u0435\u043A\u043B\u043E (Glass)"_q : u"Glass"_q;
	case ItemStyle::Capsule:
	default:
		return isRu ? u"\u041A\u0430\u043F\u0441\u0443\u043B\u0430 (Pill)"_q : u"Capsule (Pill)"_q;
	}
}

[[nodiscard]] QString AnimStyleNameImpl(int style, bool isRu) {
	switch (style) {
	case 1:
		return isRu ? u"\u041F\u043B\u0430\u0432\u043D\u0430\u044F (Cubic)"_q : u"Smooth (Cubic)"_q;
	case 2:
		return isRu ? u"\u0420\u0435\u0437\u043A\u0430\u044F (Snappy)"_q : u"Snappy (Quint)"_q;
	case 0:
	default:
		return isRu ? u"\u041F\u0440\u0443\u0436\u0438\u043D\u043D\u0430\u044F (MD3 Expressive)"_q : u"Spring (MD3 Expressive)"_q;
	}
}

[[nodiscard]] float64 EaseOutCubic(float64 t) {
	const auto x = std::clamp(t, 0.0, 1.0);
	const auto inv = 1.0 - x;
	return 1.0 - inv * inv * inv;
}

[[nodiscard]] float64 EaseOutQuint(float64 t) {
	const auto x = std::clamp(t, 0.0, 1.0);
	const auto inv = 1.0 - x;
	return 1.0 - inv * inv * inv * inv * inv;
}

[[nodiscard]] float64 EaseOutBackSubtle(float64 t) {
	const auto x = std::clamp(t, 0.0, 1.0);
	constexpr float64 c1 = 0.85;
	constexpr float64 c3 = c1 + 1.0;
	const auto m = x - 1.0;
	return 1.0 + c3 * m * m * m + c1 * m * m;
}

[[nodiscard]] float64 ApplyCurve(float64 t, int animStyle) {
	switch (animStyle) {
	case 1: return EaseOutCubic(t);
	case 2: return EaseOutQuint(t);
	case 0:
	default: return EaseOutBackSubtle(t);
	}
}

[[nodiscard]] float64 ScaleMs(float64 baseMs, int speedPct) {
	const auto speed = std::clamp(speedPct, 50, 200);
	return std::max(40.0, baseMs * 100.0 / double(speed));
}

[[nodiscard]] QString NormalizeCustomUrl(QString target) {
	target = target.trimmed();
	if (target.isEmpty()) {
		return QString();
	}
	if (target.startsWith(u'@')) {
		return u"https://t.me/"_q + target.mid(1);
	}
	if (!target.contains(u"://"_q)) {
		if (target.startsWith(u"t.me/"_q, Qt::CaseInsensitive)) {
			return u"https://"_q + target;
		}
		return u"https://t.me/"_q + target;
	}
	return target;
}

// Uniform polar ray-casting cache for smooth, twist-free morphing between any
// pair of the 44+ MD3 shapes (including concave stars, clovers, cookies, hearts).
inline constexpr int kMorphSamples = 96;
using RadialProfile = std::array<float64, kMorphSamples>;

[[nodiscard]] const RadialProfile &GetShapeRadialProfile(int shapeId) {
	static std::unordered_map<int, RadialProfile> cache;
	const auto it = cache.find(shapeId);
	if (it != cache.end()) {
		return it->second;
	}
	RadialProfile profile;
	profile.fill(0.5);

	const QRectF unit(0.0, 0.0, 1.0, 1.0);
	const auto path = BuildShapePathById(unit, shapeId);
	const auto polys = path.toSubpathPolygons();
	const QPointF center(0.5, 0.5);

	// Build segment list from flattened contour(s)
	struct Seg {
		QPointF a;
		QPointF b;
	};
	std::vector<Seg> segs;
	for (const auto &poly : polys) {
		const auto n = poly.size();
		if (n < 2) {
			continue;
		}
		segs.reserve(segs.size() + n);
		for (int i = 0; i < n; ++i) {
			const auto &a = poly.at(i);
			const auto &b = poly.at((i + 1) % n);
			if (std::hypot(b.x() - a.x(), b.y() - a.y()) > 1e-6) {
				segs.push_back({ a, b });
			}
		}
	}

	if (!segs.empty()) {
		for (int i = 0; i < kMorphSamples; ++i) {
			const auto angle = -kPi * 0.5 + (2.0 * kPi * double(i)) / double(kMorphSamples);
			const auto dx = std::cos(angle);
			const auto dy = std::sin(angle);
			float64 bestT = 0.0;
			bool hit = false;
			for (const auto &s : segs) {
				const auto px = s.a.x() - center.x();
				const auto py = s.a.y() - center.y();
				const auto sx = s.b.x() - s.a.x();
				const auto sy = s.b.y() - s.a.y();
				const auto denom = dx * sy - dy * sx;
				if (std::abs(denom) < 1e-9) {
					continue;
				}
				const auto t = (px * sy - py * sx) / denom;
				const auto u = (px * dy - py * dx) / denom;
				if (t > 0.0 && u >= -1e-5 && u <= 1.0 + 1e-5) {
					if (!hit || t > bestT) {
						bestT = t;
						hit = true;
					}
				}
			}
			profile[i] = hit ? std::clamp(bestT, 0.15, 0.72) : 0.5;
		}
	}

	const auto [inserted, _] = cache.emplace(shapeId, profile);
	return inserted->second;
}

[[nodiscard]] RadialProfile BuildRoundedRectRadialProfile(float64 aspectW, float64 aspectH, float64 cornerFrac) {
	RadialProfile profile;
	const auto hx = 0.5;
	const auto hy = 0.5;
	const auto r = std::clamp(cornerFrac, 0.0, 0.5);
	const auto cx = hx - r;
	const auto cy = hy - r;
	const auto minRatio = std::min(aspectW, aspectH);
	const auto rx = r * (minRatio / std::max(0.01, aspectW));
	const auto ry = r * (minRatio / std::max(0.01, aspectH));
	Q_UNUSED(cx);
	Q_UNUSED(cy);
	Q_UNUSED(rx);
	Q_UNUSED(ry);
	const QRectF rect(0.0, 0.0, std::max(0.01, aspectW), std::max(0.01, aspectH));
	const auto rad = std::min(rect.width(), rect.height()) * r;
	QPainterPath p;
	p.addRoundedRect(rect, rad, rad);
	const auto poly = p.toFillPolygon();
	const auto center = rect.center();
	for (int i = 0; i < kMorphSamples; ++i) {
		const auto angle = -kPi * 0.5 + (2.0 * kPi * double(i)) / double(kMorphSamples);
		const auto dx = std::cos(angle);
		const auto dy = std::sin(angle);
		float64 bestT = 0.5;
		bool hit = false;
		const auto n = poly.size();
		for (int k = 0; k < n; ++k) {
			const auto &a = poly.at(k);
			const auto &b = poly.at((k + 1) % n);
			const auto px = a.x() - center.x();
			const auto py = a.y() - center.y();
			const auto sx = b.x() - a.x();
			const auto sy = b.y() - a.y();
			const auto denom = dx * sy - dy * sx;
			if (std::abs(denom) < 1e-9) {
				continue;
			}
			const auto t = (px * sy - py * sx) / denom;
			const auto u = (px * dy - py * dx) / denom;
			if (t > 0.0 && u >= -1e-5 && u <= 1.0 + 1e-5) {
				if (!hit || t > bestT) {
					bestT = t;
					hit = true;
				}
			}
		}
		profile[i] = hit ? bestT : 0.5;
	}
	return profile;
}

[[nodiscard]] QPainterPath PathFromRadialProfile(
		const QRectF &rect,
		const RadialProfile &profile,
		bool normalizedUnit) {
	const auto center = rect.center();
	std::array<QPointF, kMorphSamples> pts;
	for (int i = 0; i < kMorphSamples; ++i) {
		const auto angle = -kPi * 0.5 + (2.0 * kPi * double(i)) / double(kMorphSamples);
		const auto rad = profile[i];
		const auto sx = normalizedUnit ? rect.width() : 1.0;
		const auto sy = normalizedUnit ? rect.height() : 1.0;
		pts[i] = QPointF(
			center.x() + std::cos(angle) * rad * sx,
			center.y() + std::sin(angle) * rad * sy);
	}
	QPainterPath path;
	const auto firstMid = (pts[kMorphSamples - 1] + pts[0]) * 0.5;
	path.moveTo(firstMid);
	for (int i = 0; i < kMorphSamples; ++i) {
		const auto &cur = pts[i];
		const auto &next = pts[(i + 1) % kMorphSamples];
		const auto mid = (cur + next) * 0.5;
		path.quadTo(cur, mid);
	}
	path.closeSubpath();
	return path;
}

[[nodiscard]] float64 ComputeMorphCornerRadius(
		const QRectF &rect,
		int idleShapeId,
		int activeShapeId,
		float64 morphT,
		bool isExtended,
		bool md3Enabled) {
	const auto minSide = std::min(rect.width(), rect.height());
	if (!md3Enabled) {
		return minSide * 0.5;
	}
	const auto effectiveActive = (activeShapeId == idleShapeId)
		? ((idleShapeId == 1) ? 0 : 1)
		: activeShapeId;
	const auto idleRadius = std::min(
		minSide * 0.5,
		(idleShapeId == 2)
			? (minSide * 0.22)
			: std::clamp(float64(style::ConvertScale(17)), minSide * 0.28, minSide * 0.34));
	const auto activeRadius = (effectiveActive == 1)
		? (minSide * 0.5)
		: ((effectiveActive == 2) ? (minSide * 0.22) : idleRadius);
	const auto r0 = (idleShapeId == 1 && !isExtended) ? (minSide * 0.5) : idleRadius;
	const auto r1 = isExtended ? (minSide * 0.5) : activeRadius;
	return r0 + (r1 - r0) * std::clamp(morphT, 0.0, 1.0);
}

[[nodiscard]] QPainterPath BuildMorphFabPath(
		const QRectF &rect,
		int idleShapeId,
		int activeShapeId,
		float64 morphT,
		bool isExtended,
		bool md3Enabled) {
	const auto expandFrac = isExtended
		? std::clamp((rect.width() - rect.height()) / std::max(1.0, rect.height() * 0.8), 0.0, 1.0)
		: 0.0;
	return BuildBlendedShapePath(
		rect,
		idleShapeId,
		activeShapeId,
		morphT,
		expandFrac,
		md3Enabled);
}

void PaintRadialRipple(
		QPainter &p,
		const QPainterPath &clipPath,
		const QRectF &rect,
		const QPointF &origin,
		const QColor &contentColor,
		float64 progress) {
	if (progress <= 0.001 || progress >= 1.0) {
		return;
	}
	const auto eased = EaseOutCubic(std::min(1.0, progress * 1.15));
	const auto fade = (progress < 0.55)
		? 1.0
		: std::clamp(1.0 - (progress - 0.55) / 0.45, 0.0, 1.0);
	const auto maxDist = std::hypot(
		std::max(std::abs(origin.x() - rect.left()), std::abs(rect.right() - origin.x())),
		std::max(std::abs(origin.y() - rect.top()), std::abs(rect.bottom() - origin.y())));
	const auto radius = std::max(4.0, maxDist * eased);

	p.save();
	p.setClipPath(clipPath, Qt::IntersectClip);
	QRadialGradient grad(origin, radius);
	auto inner = contentColor;
	inner.setAlphaF(0.20 * fade);
	auto mid = contentColor;
	mid.setAlphaF(0.12 * fade);
	auto edge = contentColor;
	edge.setAlphaF(0.0);
	grad.setColorAt(0.0, inner);
	grad.setColorAt(0.72, mid);
	grad.setColorAt(1.0, edge);
	p.setPen(Qt::NoPen);
	p.setBrush(grad);
	p.drawEllipse(origin, radius, radius);
	p.restore();
}

void PaintFabButtonSurface(
		QPainter &p,
		const QRectF &rect,
		const QPainterPath &path,
		float64 glassRadius,
		const QColor &bg,
		const QColor &fg,
		bool glass,
		bool md3Enabled,
		float64 hoverAlpha,
		bool pressed,
		bool rippleActive,
		const QPointF &rippleOrigin,
		float64 rippleProgress) {
	const auto dark = IsDarkTheme();
	if (glass && md3Enabled) {
		const auto tokens = Exd::Md3::CurrentSurfaceTokens();
		auto backing = tokens.surfaceContainerHigh;
		backing.setAlphaF(dark ? 0.34 : 0.42);
		p.setPen(Qt::NoPen);
		p.setBrush(backing);
		p.drawPath(path);

		auto glassStyle = Exd::Md3::CurrentLiquidGlassStyle();
		glassStyle.tint = bg;
		glassStyle.tintAmount = std::max(glassStyle.tintAmount, 38);
		glassStyle.shadow = 0; // Avoid double/clipped outer shadow inside clipPath
		const auto radius = std::clamp(
			glassRadius,
			0.0,
			std::min(rect.width(), rect.height()) * 0.5);
		p.save();
		p.setClipPath(path, Qt::IntersectClip);
		Exd::Md3::PaintLiquidGlass(p, rect, radius, glassStyle);

		// Shape-following 45-deg specular rim contour across all 44 shapes (Android FragmentFloatingButton)
		if (!dark) {
			auto lightSep = tokens.onSurface;
			lightSep.setAlphaF(0.14);
			p.setPen(QPen(lightSep, style::ConvertScaleExact(1.8), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			p.setBrush(Qt::NoBrush);
			p.drawPath(path);
		}
		QLinearGradient rimGrad(rect.topLeft(), rect.bottomRight());
		auto rimTop = QColor(255, 255, 255);
		rimTop.setAlphaF(dark ? 0.34 : 0.52);
		auto rimMid = QColor(255, 255, 255);
		rimMid.setAlphaF(dark ? 0.08 : 0.14);
		auto rimBot = QColor(255, 255, 255);
		rimBot.setAlphaF(dark ? 0.22 : 0.32);
		rimGrad.setColorAt(0.0, rimTop);
		rimGrad.setColorAt(0.48, rimMid);
		rimGrad.setColorAt(1.0, rimBot);
		p.setPen(QPen(QBrush(rimGrad), style::ConvertScaleExact(1.5), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		p.setBrush(Qt::NoBrush);
		p.drawPath(path);
		p.restore();
	} else {
		const auto elevScale = pressed
			? 0.76
			: (1.0 + 0.22 * std::clamp(hoverAlpha, 0.0, 1.0));
		PaintElevationShadow(p, path, elevScale, dark);

		p.setPen(Qt::NoPen);
		p.setBrush(bg);
		p.drawPath(path);
		p.save();
		p.setClipPath(path, Qt::IntersectClip);
		auto sep = md3Enabled
			? Exd::Md3::CurrentSurfaceTokens().surface
			: st::dialogsBg->c;
		sep.setAlphaF(0.65);
		p.setPen(QPen(sep, style::ConvertScaleExact(2.5)));
		p.setBrush(Qt::NoBrush);
		p.drawPath(path);
		p.restore();
	}

	// Hover (+8%) / Pressed (+12%) tonal state layer
	if (pressed || hoverAlpha > 0.005) {
		auto state = fg;
		const auto alpha = pressed
			? 0.12
			: (0.08 * std::clamp(hoverAlpha, 0.0, 1.0));
		state.setAlphaF(alpha);
		p.setPen(Qt::NoPen);
		p.setBrush(state);
		p.drawPath(path);
	}

	if (rippleActive) {
		PaintRadialRipple(p, path, rect, rippleOrigin, fg, rippleProgress);
	}
}

void PaintComposeOrPlusIcon(
		QPainter &p,
		const QRectF &iconZone,
		const QColor &color,
		bool speedDial,
		float64 openProgress) {
	p.save();
	const auto center = iconZone.center();
	const auto side = std::min(iconZone.width(), iconZone.height());
	// Crisp 16px span with 2px stroke inside 56x56 FAB zone (MD3 Expressive)
	const auto iconSize = std::max(
		float64(style::ConvertScale(16)),
		side * 0.285);
	const auto strokeW = std::max(
		float64(style::ConvertScale(2)),
		side * 0.036);
	QPen pen(color, strokeW, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);

	if (speedDial) {
		p.translate(center);
		p.rotate(45.0 * std::clamp(openProgress, 0.0, 1.0));
		const auto half = iconSize * 0.5;
		p.drawLine(QPointF(-half, 0.), QPointF(half, 0.));
		p.drawLine(QPointF(0., -half), QPointF(0., half));
	} else {
		const auto s = iconSize * 0.58;
		p.translate(center);
		QPainterPath pencil;
		pencil.moveTo(-s * 0.85, s * 0.85);
		pencil.lineTo(-s * 0.65, s * 0.15);
		pencil.lineTo(s * 0.45, -s * 0.95);
		pencil.lineTo(s * 0.95, -s * 0.45);
		pencil.lineTo(-s * 0.15, s * 0.65);
		pencil.closeSubpath();
		p.drawPath(pencil);
		p.drawLine(QPointF(s * 0.15, -s * 0.65), QPointF(s * 0.65, -s * 0.15));
	}
	p.restore();
}

void ShowFabShapePickerBoxImpl(
		not_null<Window::SessionController*> controller,
		bool activeShape,
		Fn<void(int)> onPicked) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRu();
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(activeShape
			? (isRu ? u"\u0424\u043E\u0440\u043C\u0430 \u0432 \u0440\u0430\u0441\u043A\u0440\u044B\u0442\u043E\u043C \u0432\u0438\u0434\u0435"_q : u"Expanded FAB Shape"_q)
			: (isRu ? u"\u0424\u043E\u0440\u043C\u0430 \u043A\u043D\u043E\u043F\u043A\u0438 FAB"_q : u"FAB Shape"_q)));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		const auto selected = box->lifetime().make_state<rpl::variable<int>>(
			activeShape ? CurrentActiveShapeId() : CurrentShapeId());
		const auto total = ShapesCount();
		constexpr int kCols = 4;
		const auto cellW = (Exd::Md3::BoxWidth() - style::ConvertScale(32)) / kCols;
		const auto cellH = style::ConvertScale(84);

		for (int rowStart = 0; rowStart < total; rowStart += kCols) {
			const auto row = content->add(
				object_ptr<Ui::RpWidget>(content),
				style::margins(style::ConvertScale(16), style::ConvertScale(4), style::ConvertScale(16), style::ConvertScale(4)));
			row->resize(cellW * kCols, cellH);

			for (int c = 0; c < kCols && (rowStart + c) < total; ++c) {
				const auto shapeId = rowStart + c;
				const auto btn = Ui::CreateChild<Ui::AbstractButton>(row);
				btn->setGeometry(c * cellW + style::ConvertScale(3), 0, cellW - style::ConvertScale(6), cellH);
				btn->paintRequest() | rpl::on_next([=] {
					auto p = QPainter(btn);
					PainterHighQualityEnabler hq(p);
					const auto tokens = Exd::Md3::CurrentSurfaceTokens();
					const auto isSel = (selected->current() == shapeId);
					const auto r = QRectF(btn->rect());
					const auto bg = isSel
						? tokens.primaryContainer
						: (btn->isOver() ? tokens.surfaceContainerHighest : tokens.surfaceContainerLow);
					p.setPen(Qt::NoPen);
					p.setBrush(bg);
					p.drawRoundedRect(r, style::ConvertScale(14), style::ConvertScale(14));

					const auto iconSide = style::ConvertScale(40);
					const auto iconRect = QRectF(
						(btn->width() - iconSide) * 0.5,
						style::ConvertScale(10),
						iconSide,
						iconSide);
					p.setBrush(isSel ? tokens.primary : tokens.secondaryContainer);
					p.drawPath(BuildShapePathById(iconRect, shapeId));

					const auto labelFg = Exd::Md3::EnsureWcagAaBody(
						isSel ? tokens.onPrimaryContainer : tokens.onSurface,
						bg);
					p.setPen(labelFg);
					p.setFont(st::normalFont);
					const auto labelRect = QRect(
						style::ConvertScale(4),
						int(iconRect.bottom()) + style::ConvertScale(4),
						btn->width() - style::ConvertScale(8),
						btn->height() - int(iconRect.bottom()) - style::ConvertScale(6));
					p.drawText(
						labelRect,
						Qt::AlignHCenter | Qt::AlignTop,
						st::normalFont->elided(ShapeIdName(shapeId, isRu), labelRect.width()));
				}, btn->lifetime());
				selected->changes() | rpl::on_next([=] {
					btn->update();
				}, btn->lifetime());
				btn->setClickedCallback([=] {
					*selected = shapeId;
					if (onPicked) {
						onPicked(shapeId);
					}
				});
			}
		}

		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowCustomActionsBoxImpl(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRu();
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"\u0421\u0432\u043E\u0438 \u043F\u0443\u043D\u043A\u0442\u044B Speed Dial"_q
			: u"Custom Speed Dial Actions"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });
		const auto layout = box->verticalLayout();

		Exd::Md3::AddSectionLabel(
			layout,
			isRu ? u"\u0414\u043E\u0431\u0430\u0432\u0438\u0442\u044C \u0434\u0435\u0439\u0441\u0442\u0432\u0438\u0435"_q : u"Add Custom Action"_q);
		const auto formCard = Exd::Md3::AddCard(layout, 8);
		const auto fieldPad = style::margins(style::ConvertScale(16), style::ConvertScale(2), style::ConvertScale(16), style::ConvertScale(6));
		const auto labelField = formCard->add(
			object_ptr<Ui::InputField>(
				formCard,
				st::defaultInputField,
				rpl::single(isRu ? u"\u041D\u0430\u0437\u0432\u0430\u043D\u0438\u0435"_q : u"Title"_q)),
			fieldPad);
		const auto targetField = formCard->add(
			object_ptr<Ui::InputField>(
				formCard,
				st::defaultInputField,
				rpl::single(isRu ? u"@username \u0438\u043B\u0438 \u0441\u0441\u044B\u043B\u043A\u0430 (t.me/... / tg://...)"_q : u"@username or link (t.me/... / tg://...)"_q)),
			fieldPad);

		const auto iconChoices = std::vector<QString>{
			u"star"_q, u"link"_q, u"chat"_q, u"bookmark"_q, u"ai"_q, u"qr"_q
		};
		const auto selectedIconIdx = box->lifetime().make_state<int>(0);
		Exd::Md3::AddCardRow(
			formCard,
			isRu ? u"\u0418\u043A\u043E\u043D\u043A\u0430"_q : u"Icon"_q,
			isRu ? u"\u041D\u0430\u0436\u043C\u0438\u0442\u0435 \u0434\u043B\u044F \u0441\u043C\u0435\u043D\u044B (star / link / chat / bookmark / ai / qr)"_q : u"Click to cycle (star / link / chat / bookmark / ai / qr)"_q,
			[=] {
				*selectedIconIdx = (*selectedIconIdx + 1) % int(iconChoices.size());
				controller->showToast((isRu ? u"\u0418\u043A\u043E\u043D\u043A\u0430: "_q : u"Icon: "_q) + iconChoices[*selectedIconIdx]);
			});

		Exd::Md3::AddCardRow(
			formCard,
			isRu ? u"\u0414\u043E\u0431\u0430\u0432\u0438\u0442\u044C \u043F\u0443\u043D\u043A\u0442"_q : u"Add Action"_q,
			isRu ? u"\u0421\u043E\u0445\u0440\u0430\u043D\u0438\u0442\u044C \u0432 \u043C\u0435\u043D\u044E Speed Dial"_q : u"Save to Speed Dial menu"_q,
			[=] {
				const auto target = targetField->getLastText().trimmed();
				auto title = labelField->getLastText().trimmed();
				if (target.isEmpty()) {
					controller->showToast(isRu ? u"\u0423\u043A\u0430\u0436\u0438\u0442\u0435 \u0441\u0441\u044B\u043B\u043A\u0443 \u0438\u043B\u0438 @username"_q : u"Enter a link or @username"_q);
					return;
				}
				if (title.isEmpty()) {
					title = target;
				}
				auto list = CustomActions();
				CustomAction act;
				act.id = u"c_%1"_q.arg(QDateTime::currentMSecsSinceEpoch());
				act.label = title;
				act.target = target;
				act.icon = iconChoices[*selectedIconIdx];
				list.push_back(std::move(act));
				SaveCustomActions(list);
				box->closeBox();
				ShowCustomActionsBoxImpl(controller);
			});

		const auto existing = CustomActions();
		if (!existing.empty()) {
			Exd::Md3::AddSectionLabel(
				layout,
				isRu ? u"\u0421\u043E\u0445\u0440\u0430\u043D\u0451\u043D\u043D\u044B\u0435 \u0434\u0435\u0439\u0441\u0442\u0432\u0438\u044F"_q : u"Saved Custom Actions"_q);
			const auto listCard = Exd::Md3::AddCard(layout);
			for (int i = 0; i < int(existing.size()); ++i) {
				const auto &item = existing[i];
				Exd::Md3::AddCardRow(
					listCard,
					item.label,
					item.target,
					[=] {
						auto list = CustomActions();
						if (i >= 0 && i < int(list.size())) {
							list.erase(list.begin() + i);
							SaveCustomActions(list);
						}
						box->closeBox();
						ShowCustomActionsBoxImpl(controller);
					},
					isRu ? u"\u0423\u0434\u0430\u043B\u0438\u0442\u044C"_q : u"Remove"_q);
				if (i > 0) {
					Exd::Md3::AddCardRow(
						listCard,
						(isRu ? u"\u041F\u043E\u0434\u043D\u044F\u0442\u044C \u0432\u044B\u0448\u0435: "_q : u"Move Up: "_q) + item.label,
						QString(),
						[=] {
							auto list = CustomActions();
							if (i > 0 && i < int(list.size())) {
								std::swap(list[i - 1], list[i]);
								SaveCustomActions(list);
							}
							box->closeBox();
							ShowCustomActionsBoxImpl(controller);
						});
				}
			}
		}

		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace

bool Enabled() {
	return Exd::Bool(u"fab_enabled"_q);
}

bool SpeedDialEnabled() {
	return Exd::Bool(u"fab_speed_dial"_q);
}

int ShapesCount() {
	return 4 + int(ExtraAvatarShapeIds().size());
}

Shape CurrentShape() {
	const auto v = Exd::Int(u"fab_shape"_q);
	return static_cast<Shape>(std::clamp(v, 0, 3));
}

int CurrentShapeId() {
	return std::clamp(Exd::Int(u"fab_shape"_q), 0, ShapesCount() - 1);
}

Size CurrentSize() {
	const auto v = Exd::Int(u"fab_size"_q);
	return static_cast<Size>(std::clamp(v, 0, 2));
}

Alignment CurrentAlignment() {
	const auto v = Exd::Int(u"fab_alignment"_q);
	return (v == 0) ? Alignment::Left : Alignment::Right;
}

ColorStyle CurrentColorStyle() {
	const auto v = Exd::Int(u"fab_color_style"_q);
	return static_cast<ColorStyle>(std::clamp(v, 0, 3));
}

Shape CurrentActiveShape() {
	const auto v = Exd::Int(u"fab_active_shape"_q);
	return static_cast<Shape>(std::clamp(v, 0, 3));
}

int CurrentActiveShapeId() {
	return std::clamp(Exd::Int(u"fab_active_shape"_q), 0, ShapesCount() - 1);
}

ColorStyle CurrentActiveColorStyle() {
	const auto v = Exd::Int(u"fab_active_color_style"_q);
	return static_cast<ColorStyle>(std::clamp(v, 0, 3));
}

ItemStyle CurrentItemStyle() {
	const auto val = Exd::Config::Instance().valueOf(u"fab_item_style"_q);
	const auto v = (val.isUndefined() || val.isNull()) ? 0 : val.toInt(0);
	return static_cast<ItemStyle>(std::clamp(v, 0, 3));
}

int CurrentAnimStyle() {
	return std::clamp(Exd::Int(u"fab_anim_style"_q), 0, 2);
}

int CurrentAnimSpeedPercent() {
	const auto v = Exd::Int(u"fab_anim_speed"_q);
	return (v <= 0) ? 100 : std::clamp(v, 50, 200);
}

bool GlassEnabled() {
	return Exd::Md3::Enabled()
		&& Exd::Bool(u"glass_enabled"_q)
		&& Exd::Bool(u"glass_fab"_q);
}

QString ShapeIdName(int shapeId, bool isRu) {
	if (shapeId == 0) {
		return isRu ? u"\u0421\u043A\u0432\u0438\u0440\u043A\u043B (MD3)"_q : u"Squircle (MD3)"_q;
	}
	if (shapeId == 1) {
		return isRu ? u"\u041A\u0440\u0443\u0433"_q : u"Circle"_q;
	}
	if (shapeId == 2) {
		return isRu ? u"\u041C\u044F\u0433\u043A\u0438\u0439 \u043A\u0432\u0430\u0434\u0440\u0430\u0442"_q : u"Soft Square"_q;
	}
	if (shapeId == 3) {
		return isRu ? u"\u041A\u043B\u0435\u0432\u0435\u0440 8 (MD3)"_q : u"Clover 8 (MD3)"_q;
	}
	const auto avId = MapFabShapeIdToAvatarShape(shapeId);
	if (avId >= 0) {
		return Exd::AvatarShapes::ShapeName(avId);
	}
	return isRu ? u"\u0421\u043A\u0432\u0438\u0440\u043A\u043B (MD3)"_q : u"Squircle (MD3)"_q;
}

int ButtonPixelSize(Size size) {
	switch (size) {
	case Size::Compact: return style::ConvertScale(48);
	case Size::Large: return style::ConvertScale(64);
	case Size::Standard:
	default: return style::ConvertScale(56);
	}
}

int ActiveButtonPixelSize() {
	const auto raw = ConfigIntOpt(u"fab_active_size"_q, 0);
	if (raw <= 0) {
		return ButtonPixelSize(CurrentSize());
	}
	return style::ConvertScale(std::clamp(raw, 40, 76));
}

QPainterPath BuildShapePath(const QRectF &rect, Shape shape) {
	return BuildShapePathById(rect, static_cast<int>(shape));
}

QPainterPath BuildShapePathById(const QRectF &rect, int shapeId) {
	QPainterPath path;
	if (shapeId == 0) {
		const auto minSide = std::min(rect.width(), rect.height());
		const auto r = std::clamp(
			float64(style::ConvertScale(17)),
			minSide * 0.28,
			minSide * 0.34);
		path.addRoundedRect(rect, r, r);
		return path;
	}
	if (shapeId == 1) {
		path.addEllipse(rect);
		return path;
	}
	if (shapeId == 2) {
		const auto r = std::min(rect.width(), rect.height()) * 0.22;
		path.addRoundedRect(rect, r, r);
		return path;
	}
	const auto avId = MapFabShapeIdToAvatarShape(shapeId);
	if (avId >= 0) {
		return Exd::AvatarShapes::ShapePath(avId, rect);
	}
	const auto r = std::min(rect.width(), rect.height()) * 0.30;
	path.addRoundedRect(rect, r, r);
	return path;
}

QPainterPath BuildBlendedShapePath(
		const QRectF &rect,
		int idleShapeId,
		int activeShapeId,
		float64 morphT,
		float64 expandFrac,
		bool md3Enabled) {
	if (!md3Enabled) {
		QPainterPath circle;
		circle.addEllipse(rect);
		return circle;
	}
	const auto t = std::clamp(morphT, 0.0, 1.0);
	const auto e = std::clamp(expandFrac, 0.0, 1.0);
	// When idle and active shapes are identical, morph toward a complementary
	// organic shape on hover/active so hover shape morph is ALWAYS visible.
	const auto effectiveActive = (activeShapeId == idleShapeId)
		? ((idleShapeId == 1) ? 0 : 1)
		: activeShapeId;

	if (e <= 0.002) {
		if (t <= 0.002) {
			return BuildShapePathById(rect, idleShapeId);
		}
		if (t >= 0.998) {
			return BuildShapePathById(rect, effectiveActive);
		}
		// Fast exact path for pure rounded-rect <-> circle transitions
		const auto simpleIdle = (idleShapeId == 0 || idleShapeId == 1 || idleShapeId == 2);
		const auto simpleActive = (effectiveActive == 0 || effectiveActive == 1 || effectiveActive == 2);
		if (simpleIdle && simpleActive) {
			const auto minSide = std::min(rect.width(), rect.height());
			const auto rIdle = (idleShapeId == 1)
				? (minSide * 0.5)
				: ((idleShapeId == 2) ? (minSide * 0.22) : (minSide * 0.30));
			const auto rAct = (effectiveActive == 1)
				? (minSide * 0.5)
				: ((effectiveActive == 2) ? (minSide * 0.22) : (minSide * 0.30));
			const auto r = rIdle + (rAct - rIdle) * t;
			QPainterPath path;
			if (r >= minSide * 0.495 && std::abs(rect.width() - rect.height()) < 1.0) {
				path.addEllipse(rect);
			} else {
				path.addRoundedRect(rect, r, r);
			}
			return path;
		}
		const auto &p0 = GetShapeRadialProfile(idleShapeId);
		const auto &p1 = GetShapeRadialProfile(effectiveActive);
		RadialProfile blended;
		for (int i = 0; i < kMorphSamples; ++i) {
			blended[i] = p0[i] + (p1[i] - p0[i]) * t;
		}
		return PathFromRadialProfile(rect, blended, true);
	}

	// Horizontally extending pill morph: smoothly relax from polygon/squircle
	// into a clean pill capsule as expandFrac goes 0 -> 1.
	const auto minSide = std::min(rect.width(), rect.height());
	if (e >= 0.85) {
		const auto pillR = minSide * 0.5;
		QPainterPath path;
		path.addRoundedRect(rect, pillR, pillR);
		return path;
	}
	const auto simpleIdle = (idleShapeId == 0 || idleShapeId == 1 || idleShapeId == 2);
	const auto simpleActive = (effectiveActive == 0 || effectiveActive == 1 || effectiveActive == 2);
	if (simpleIdle && simpleActive) {
		const auto r = ComputeMorphCornerRadius(rect, idleShapeId, effectiveActive, std::max(t, e), true, true);
		QPainterPath path;
		path.addRoundedRect(rect, r, r);
		return path;
	}
	const auto &p0 = GetShapeRadialProfile(idleShapeId);
	const auto &p1 = GetShapeRadialProfile(effectiveActive);
	const auto targetPill = BuildRoundedRectRadialProfile(rect.width(), rect.height(), 0.5);
	const auto w0 = std::max(1.0, rect.width());
	const auto h0 = std::max(1.0, rect.height());
	const auto relax = EaseOutCubic(e / 0.85);
	RadialProfile blended;
	for (int i = 0; i < kMorphSamples; ++i) {
		const auto angle = -kPi * 0.5 + (2.0 * kPi * double(i)) / double(kMorphSamples);
		const auto baseR = p0[i] + (p1[i] - p0[i]) * t;
		const auto sx = std::cos(angle) * baseR * w0;
		const auto sy = std::sin(angle) * baseR * h0;
		const auto shapeDist = std::hypot(sx, sy);
		blended[i] = shapeDist + (targetPill[i] - shapeDist) * relax;
	}
	return PathFromRadialProfile(rect, blended, false);
}

void PaintFabPreviewButton(
		QPainter &p,
		const QRectF &rect,
		float64 morphT,
		float64 expandFrac,
		bool expanded,
		bool pressed) {
	const auto md3Enabled = Exd::Md3::Enabled();
	const auto t = std::clamp(morphT, 0.0, 1.0);
	const auto e = std::clamp(expandFrac, 0.0, 1.0);
	const auto glassOn = GlassEnabled();
	const auto idleColors = ResolveFabColors(
		CurrentColorStyle(), CurrentItemStyle(), md3Enabled, false, glassOn, false);
	const auto activeColors = ResolveFabColors(
		CurrentActiveColorStyle(), CurrentItemStyle(), md3Enabled, false, glassOn, true);
	auto bg = BlendColor(idleColors.bg, activeColors.bg, t);
	auto fg = Exd::Md3::EnsureWcagAaBody(
		BlendColor(idleColors.fg, activeColors.fg, t),
		bg);

	const auto path = BuildBlendedShapePath(
		rect,
		CurrentShapeId(),
		CurrentActiveShapeId(),
		t,
		e,
		md3Enabled);
	const auto minSide = std::min(rect.width(), rect.height());
	const auto glassRadius = std::min(
		minSide * 0.5,
		ComputeMorphCornerRadius(
			rect,
			CurrentShapeId(),
			CurrentActiveShapeId(),
			t,
			e > 0.02,
			md3Enabled));

	p.save();
	if (pressed) {
		const auto c = rect.center();
		p.translate(c);
		p.scale(0.95, 0.95);
		p.translate(-c);
	}
	PaintFabButtonSurface(
		p,
		rect,
		path,
		glassRadius,
		bg,
		fg,
		glassOn,
		md3Enabled,
		expanded ? 0.0 : t,
		pressed,
		false,
		QPointF(),
		0.0);

	const auto btnSide = std::min(rect.width(), rect.height());
	const auto alignLeft = (CurrentAlignment() == Alignment::Left);
	if (md3Enabled && e > 0.12 && !expanded) {
		const auto alpha = std::clamp((e - 0.12) / 0.55, 0.0, 1.0);
		p.save();
		p.setClipPath(path, Qt::IntersectClip);
		p.setOpacity(alpha);
		p.setPen(fg);
		p.setFont(st::semiboldFont);
		const auto lbl = IsRu()
			? QString::fromUtf8("\u041D\u043E\u0432\u043E\u0435")
			: QStringLiteral("New");
		const auto pad = style::ConvertScale(18);
		const auto lblRect = alignLeft
			? QRectF(rect.left() + btnSide, rect.top(), std::max(1.0, rect.width() - btnSide - pad), rect.height())
			: QRectF(rect.left() + pad, rect.top(), std::max(1.0, rect.width() - btnSide - pad), rect.height());
		p.drawText(lblRect, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextDontClip, lbl);
		p.restore();
	}
	const auto iconZone = alignLeft
		? QRectF(rect.left(), rect.top(), btnSide, btnSide)
		: QRectF(rect.right() - btnSide, rect.top(), btnSide, btnSide);
	PaintComposeOrPlusIcon(p, iconZone, fg, SpeedDialEnabled(), expanded ? 1.0 : 0.0);
	p.restore();
}

QString SizeName(Size size, bool isRu) {
	return SizeNameImpl(size, isRu);
}

QString AlignmentName(Alignment align, bool isRu) {
	return AlignmentNameImpl(align, isRu);
}

QString ColorStyleName(ColorStyle style, bool isRu) {
	return ColorStyleNameImpl(style, isRu);
}

QString ItemStyleName(ItemStyle style, bool isRu) {
	return ItemStyleNameImpl(style, isRu);
}

QString AnimStyleName(int style, bool isRu) {
	return AnimStyleNameImpl(style, isRu);
}

QStringList BuiltinActionKeys() {
	QStringList out;
	out.reserve(std::size(kAllActions));
	for (const auto &meta : kAllActions) {
		out.push_back(QString::fromLatin1(meta.key));
	}
	return out;
}

QString BuiltinActionLabel(const QString &key, bool isRu) {
	return ActionLabel(key, isRu);
}

QStringList ActiveItemKeys() {
	return ActiveItemKeysImpl();
}

void SetActiveItemKeys(const QStringList &keys) {
	QStringList cleaned;
	for (const auto &k : keys) {
		const auto t = k.trimmed();
		if (!t.isEmpty() && !cleaned.contains(t)) {
			cleaned.push_back(t);
		}
	}
	if (cleaned.isEmpty()) {
		cleaned.push_back(u"chat"_q);
	}
	Exd::Config::Instance().setString(u"fab_items"_q, cleaned.join(u','));
}

void ResetSettings() {
	auto &cfg = Exd::Config::Instance();
	cfg.setBool(u"fab_enabled"_q, true);
	cfg.setBool(u"fab_speed_dial"_q, true);
	cfg.setInt(u"fab_shape"_q, 0);
	cfg.setInt(u"fab_size"_q, 1);
	cfg.setInt(u"fab_active_size"_q, 0);
	cfg.setInt(u"fab_alignment"_q, 1);
	cfg.setInt(u"fab_color_style"_q, 0);
	cfg.setInt(u"fab_item_style"_q, 0);
	cfg.setString(u"fab_items"_q, DefaultItemsString());
	cfg.setBool(u"glass_fab"_q, true);
	cfg.setInt(u"fab_active_shape"_q, 1);
	cfg.setInt(u"fab_active_color_style"_q, 1);
	cfg.setString(u"fab_color"_q, QString());
	cfg.setString(u"fab_active_color"_q, QString());
	cfg.setString(u"fab_icon_color"_q, QString());
	cfg.setString(u"fab_active_icon_color"_q, QString());
	cfg.setInt(u"fab_anim_style"_q, 0);
	cfg.setInt(u"fab_anim_speed"_q, 100);
	cfg.setString(u"fab_custom_label"_q, QString());
	cfg.setString(u"fab_custom_target"_q, QString());
	cfg.setString(u"fab_custom_items"_q, u"[]"_q);
	cfg.setBool(u"sub_fab_enabled"_q, false);
	cfg.setString(u"sub_fab_action"_q, u"saved"_q);
	cfg.setInt(u"sub_fab_shape"_q, 1);
	cfg.setInt(u"sub_fab_size"_q, 0);
}

void ShowShapePickerBox(
		not_null<Window::SessionController*> controller,
		bool activeShape,
		Fn<void(int)> onPicked) {
	ShowFabShapePickerBoxImpl(controller, activeShape, std::move(onPicked));
}

void ShowCustomActionsBox(not_null<Window::SessionController*> controller) {
	ShowCustomActionsBoxImpl(controller);
}

std::vector<CustomAction> CustomActions() {
	std::vector<CustomAction> out;
	const auto val = Exd::Config::Instance().valueOf(u"fab_custom_items"_q);
	const auto raw = (val.isString() ? val.toString() : QString()).trimmed();
	if (!raw.isEmpty() && raw != u"[]"_q) {
		const auto doc = QJsonDocument::fromJson(raw.toUtf8());
		if (doc.isArray()) {
			for (const auto &entry : doc.array()) {
				const auto o = entry.toObject();
				CustomAction a;
				a.id = o.value(u"id"_q).toString();
				a.label = o.value(u"label"_q).toString().trimmed();
				a.target = o.value(u"target"_q).toString().trimmed();
				a.icon = o.value(u"icon"_q).toString(u"star"_q).trimmed();
				if (!a.target.isEmpty()) {
					if (a.label.isEmpty()) {
						a.label = a.target;
					}
					if (a.id.isEmpty()) {
						a.id = u"custom_%1"_q.arg(out.size());
					}
					out.push_back(std::move(a));
				}
			}
		}
	}
	// Backwards-compatible fallback for legacy single custom item
	const auto legacyTarget = Exd::String(u"fab_custom_target"_q).trimmed();
	if (out.empty() && !legacyTarget.isEmpty()) {
		auto legacyLabel = Exd::String(u"fab_custom_label"_q).trimmed();
		if (legacyLabel.isEmpty()) {
			legacyLabel = legacyTarget;
		}
		out.push_back({ u"legacy_custom"_q, legacyLabel, legacyTarget, u"star"_q });
	}
	return out;
}

void SaveCustomActions(const std::vector<CustomAction> &actions) {
	QJsonArray arr;
	for (const auto &a : actions) {
		if (a.target.trimmed().isEmpty()) {
			continue;
		}
		QJsonObject o;
		o.insert(u"id"_q, a.id);
		o.insert(u"label"_q, a.label.trimmed().isEmpty() ? a.target.trimmed() : a.label.trimmed());
		o.insert(u"target"_q, a.target.trimmed());
		o.insert(u"icon"_q, a.icon.trimmed().isEmpty() ? u"star"_q : a.icon.trimmed());
		arr.push_back(o);
	}
	auto &cfg = Exd::Config::Instance();
	cfg.setString(
		u"fab_custom_items"_q,
		QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
	// Clear legacy single-item keys once multi-item JSON is explicitly saved
	cfg.setString(u"fab_custom_label"_q, QString());
	cfg.setString(u"fab_custom_target"_q, QString());
}

Widget::Widget(QWidget *parent, Window::SessionController *controller)
: Ui::RpWidget(parent)
, _controller(controller ? base::make_weak(controller) : base::weak_ptr<Window::SessionController>()) {
	setMouseTracking(true);
	setFocusPolicy(Qt::StrongFocus);
	setCursor(style::cur_pointer);

	const auto initialSize = float64(ButtonPixelSize(CurrentSize()));
	_widthCurrent = initialSize;
	_widthTarget = initialSize;
	_sizeCurrent = initialSize;
	_sizeTarget = initialSize;

	_motionAnim.init([=](crl::time now) {
		stepMotion(now);
	});

	reloadConfig();

	Exd::Config::Instance().changes() | rpl::filter([](const QString &key) {
		return key.startsWith(u"fab_"_q)
			|| key.startsWith(u"sub_fab_"_q)
			|| key == u"md3"_q
			|| key == u"ui_style_preset"_q
			|| key == u"glass_enabled"_q
			|| key == u"glass_fab"_q
			|| key == u"glass_opacity"_q
			|| key == u"glass_blur"_q
			|| key == u"glass_rim"_q
			|| key == u"md3_monet_palette"_q
			|| key == u"md3_monet_color"_q
			|| key == u"md3_monet_dynamic"_q
			|| key == u"monet_true_amoled"_q
			|| key == u"monet_contrast_level"_q;
	}) | rpl::on_next([=](const QString &) {
		reloadConfig();
		relayout();
		update();
	}, lifetime());
}

Widget::~Widget() {
	_motionAnim.stop();
	removeOutsideFilter();
}

void Widget::installOutsideFilter() {
	if (!_outsideFilterInstalled && qApp) {
		qApp->installEventFilter(this);
		_outsideFilterInstalled = true;
	}
}

void Widget::removeOutsideFilter() {
	if (_outsideFilterInstalled && qApp) {
		qApp->removeEventFilter(this);
		_outsideFilterInstalled = false;
	}
}

bool Widget::eventFilter(QObject *watched, QEvent *e) {
	if (_expanded && e->type() == QEvent::MouseButtonPress) {
		const auto me = static_cast<QMouseEvent*>(e);
		const auto localPos = mapFromGlobal(me->globalPosition().toPoint());
		const auto insideFab = _fabRect.contains(localPos);
		const auto insideAction = (hitTestAction(localPos) >= 0);
		if (!insideFab && !insideAction) {
			setExpanded(false, true, false);
		}
	}
	return Ui::RpWidget::eventFilter(watched, e);
}

bool Widget::supportsHoverExpand() const {
	return Exd::Md3::Enabled() && SpeedDialEnabled();
}

QString Widget::extendedFabLabel() const {
	return IsRu() ? u"\u041D\u043E\u0432\u043E\u0435"_q : u"New"_q;
}

int Widget::extendedFabWidth(int collapsedSize) const {
	// Exact Rec 1 spec: 20px leading pad + label + 12px gap + right 56px icon zone
	// For "New" (~29px) at 1x scale: 20 + 29 + 56 = 105px!
	const auto labelW = st::semiboldFont->width(extendedFabLabel());
	const auto desired = collapsedSize + labelW + style::ConvertScale(20);
	const auto maxAllowed = std::max(
		collapsedSize,
		_hostBounds.width() - style::ConvertScale(40) - _rightScrollbarInset);
	return std::clamp(desired, collapsedSize, maxAllowed);
}

void Widget::reloadConfig() {
	const auto isRu = IsRu();
	const auto keys = ActiveItemKeys();
	_actions.clear();
	_actions.reserve(keys.size() + 4);
	for (const auto &k : keys) {
		_actions.push_back({ k, ActionLabel(k, isRu), QString(), k, QRect() });
	}
	for (const auto &c : CustomActions()) {
		_actions.push_back({ u"custom"_q, c.label, c.target, c.icon, QRect() });
	}
	_pillProgress.assign(_actions.size(), _expanded ? 1.0 : 0.0);

	const auto btnSize = float64(ButtonPixelSize(CurrentSize()));
	const auto activeBtnSize = float64(ActiveButtonPixelSize());
	if (!SpeedDialEnabled() && _expanded) {
		_expanded = false;
		_morphProgress = 0.0;
		_morphTarget = 0.0;
		_pillsAnimating = false;
		removeOutsideFilter();
	}
	_sizeTarget = (_fabHovered || _expanded) ? activeBtnSize : btnSize;
	if (!_motionAnim.animating()) {
		_sizeCurrent = _sizeTarget;
		_sizeVelocity = 0.0;
	}
	if (!supportsHoverExpand() || _expanded) {
		_widthTarget = (_expanded || _fabHovered) ? activeBtnSize : btnSize;
		if (!_motionAnim.animating()) {
			_widthCurrent = _widthTarget;
			_widthVelocity = 0.0;
		}
	} else {
		_widthTarget = _fabHovered ? float64(extendedFabWidth(int(btnSize))) : btnSize;
		if (!_motionAnim.animating()) {
			_widthCurrent = _widthTarget;
			_widthVelocity = 0.0;
		}
	}
}

void Widget::updateHostBounds(const QRect &scrollBounds, int rightScrollbarInset) {
	_hostBounds = scrollBounds;
	_rightScrollbarInset = std::max(0, rightScrollbarInset);
	relayout();
}

void Widget::closeSpeedDial(bool animated) {
	if (_expanded) {
		setExpanded(false, animated, false);
	}
}

bool Widget::isSpeedDialOpen() const {
	return _expanded;
}

void Widget::ensureMotionRunning() {
	if (!_motionAnim.animating()) {
		_lastMotionTick = crl::now();
		_motionAnim.start();
	}
}

void Widget::startRipple(const QPointF &origin, bool onFab, int actionIdx) {
	_rippleActive = true;
	_rippleOnFab = onFab;
	_rippleActionIdx = actionIdx;
	if (onFab) {
		const auto alignLeft = (CurrentAlignment() == Alignment::Left);
		const auto anchor = alignLeft
			? QPointF(_fabRect.bottomLeft())
			: QPointF(_fabRect.bottomRight());
		_rippleOrigin = origin - anchor;
	} else if (actionIdx >= 0 && actionIdx < int(_actions.size())) {
		_rippleOrigin = origin - QPointF(_actions[actionIdx].rect.topLeft());
	} else {
		_rippleOrigin = QPointF();
	}
	_rippleStartedAt = crl::now();
	_rippleProgress = 0.01;
	ensureMotionRunning();
}

void Widget::updateHoverTarget(bool hovered) {
	const auto btnSize = ButtonPixelSize(CurrentSize());
	const auto activeBtnSize = ActiveButtonPixelSize();
	const auto targetW = (hovered && !_expanded && supportsHoverExpand())
		? float64(extendedFabWidth(btnSize))
		: float64(btnSize);
	_widthTarget = targetW;
	_hoverMorphTarget = (hovered && !_expanded) ? 1.0 : 0.0;
	_sizeTarget = (hovered || _expanded) ? float64(activeBtnSize) : float64(btnSize);
	ensureMotionRunning();
}

void Widget::setExpanded(bool expanded, bool animated, bool fromFabClick) {
	if (_expanded == expanded) {
		return;
	}
	_expanded = expanded;
	const auto now = crl::now();
	const auto btnSize = float64(ButtonPixelSize(CurrentSize()));

	if (_expanded) {
		_focusedAction = -1;
		_hoveredAction = -1;
		_pressedAction = -1;
		installOutsideFilter();
		setFocus();
	} else {
		_hoveredAction = -1;
		_pressedAction = -1;
		_focusedAction = -1;
		removeOutsideFilter();
		// Hover-aware post-close: keep hover state if cursor is still over FAB after clicking x
		if (fromFabClick) {
			const auto localCursor = mapFromGlobal(QCursor::pos());
			_fabHovered = _fabRect.contains(localCursor);
		} else {
			_fabHovered = false;
		}
	}

	_morphStart = _morphProgress;
	_morphTarget = _expanded ? 1.0 : 0.0;
	_morphStartedAt = now;
	_pillsStartedAt = now;
	_pillsOpening = _expanded;
	_pillsAnimating = animated;
	_hoverMorphTarget = (_fabHovered && !_expanded) ? 1.0 : 0.0;
	const auto activeBtnSize = float64(ActiveButtonPixelSize());
	_sizeTarget = (_expanded || _fabHovered) ? activeBtnSize : btnSize;

	if (_expanded) {
		_widthTarget = activeBtnSize;
	} else {
		_widthTarget = (_fabHovered && supportsHoverExpand())
			? float64(extendedFabWidth(int(btnSize)))
			: (_fabHovered ? activeBtnSize : btnSize);
	}

	if (!animated) {
		_morphProgress = _morphTarget;
		_hoverMorphCurrent = _hoverMorphTarget;
		_hoverMorphVelocity = 0.0;
		_sizeCurrent = _sizeTarget;
		_sizeVelocity = 0.0;
		_widthCurrent = _widthTarget;
		_widthVelocity = 0.0;
		_hoverAlpha = (_fabHovered && !_expanded) ? 1.0 : 0.0;
		_pillProgress.assign(_actions.size(), _expanded ? 1.0 : 0.0);
		_pillsAnimating = false;
		relayout();
		update();
		return;
	}

	ensureMotionRunning();
	relayout();
	update();
}

void Widget::stepMotion(crl::time now) {
	const auto rawDt = (_lastMotionTick > 0)
		? double(now - _lastMotionTick) / 1000.0
		: (1.0 / 60.0);
	_lastMotionTick = now;
	const auto dt = std::clamp(rawDt, 0.001, 0.032);
	const auto speedPct = CurrentAnimSpeedPercent();
	const auto animStyle = CurrentAnimStyle();

	bool needsMore = false;

	// 1. Width spring (Fast Spatial Spring: subtle overshoot on expand, crisp damped on collapse)
	const auto expandingWidth = (_widthTarget > _widthCurrent + 0.5);
	const auto speedScale = double(speedPct) / 100.0;
	const auto stiffness = (expandingWidth ? 800.0 : 680.0) * speedScale * speedScale;
	const auto damping = (expandingWidth ? 44.5 : 53.0) * speedScale;
	const int subSteps = std::max(1, int(std::ceil(dt / 0.008)));
	const auto h = dt / double(subSteps);
	const auto minW = float64(ButtonPixelSize(CurrentSize()));
	for (int s = 0; s < subSteps; ++s) {
		const auto force = -stiffness * (_widthCurrent - _widthTarget) - damping * _widthVelocity;
		_widthVelocity += force * h;
		_widthCurrent += _widthVelocity * h;
		if (_widthCurrent < minW) {
			_widthCurrent = minW;
			if (_widthVelocity < 0.0) {
				_widthVelocity = 0.0;
			}
		}
	}
	if (std::abs(_widthCurrent - _widthTarget) > 0.25 || std::abs(_widthVelocity) > 1.5) {
		needsMore = true;
	} else {
		_widthCurrent = _widthTarget;
		_widthVelocity = 0.0;
	}

	// 2. Hover state layer fade (120ms)
	const auto targetHover = (_fabHovered && !_expanded) ? 1.0 : 0.0;
	const auto hoverStep = dt / (0.12 / speedScale);
	if (std::abs(_hoverAlpha - targetHover) > 0.005) {
		if (_hoverAlpha < targetHover) {
			_hoverAlpha = std::min(targetHover, _hoverAlpha + hoverStep);
		} else {
			_hoverAlpha = std::max(targetHover, _hoverAlpha - hoverStep);
		}
		needsMore = true;
	} else {
		_hoverAlpha = targetHover;
	}

	// 2b. Spring-interpolated hover shape morph (MD3 Expressive polygon/corner morph!)
	{
		const auto mStiffness = ((animStyle == 2) ? 920.0 : (animStyle == 1 ? 460.0 : 620.0)) * speedScale * speedScale;
		const auto mDamping = ((animStyle == 2) ? 56.0 : (animStyle == 1 ? 43.0 : 34.0)) * speedScale;
		for (int s = 0; s < subSteps; ++s) {
			const auto force = -mStiffness * (_hoverMorphCurrent - _hoverMorphTarget) - mDamping * _hoverMorphVelocity;
			_hoverMorphVelocity += force * h;
			_hoverMorphCurrent += _hoverMorphVelocity * h;
		}
		_hoverMorphCurrent = std::clamp(_hoverMorphCurrent, -0.06, 1.08);
		if (std::abs(_hoverMorphCurrent - _hoverMorphTarget) > 0.002 || std::abs(_hoverMorphVelocity) > 0.015) {
			needsMore = true;
		} else {
			_hoverMorphCurrent = _hoverMorphTarget;
			_hoverMorphVelocity = 0.0;
		}
	}

	// 2c. Spring-interpolated button size (idle fab_size <-> fab_active_size)
	{
		const auto sStiffness = 620.0 * speedScale * speedScale;
		const auto sDamping = 42.0 * speedScale;
		for (int s = 0; s < subSteps; ++s) {
			const auto force = -sStiffness * (_sizeCurrent - _sizeTarget) - sDamping * _sizeVelocity;
			_sizeVelocity += force * h;
			_sizeCurrent += _sizeVelocity * h;
		}
		if (std::abs(_sizeCurrent - _sizeTarget) > 0.2 || std::abs(_sizeVelocity) > 1.0) {
			needsMore = true;
		} else {
			_sizeCurrent = _sizeTarget;
			_sizeVelocity = 0.0;
		}
	}

	// 3. Close FAB morph (180ms: circle radius, tonal inversion, + -> x rotation)
	if (std::abs(_morphProgress - _morphTarget) > 0.001) {
		const auto morphDur = ScaleMs(180.0, speedPct);
		const auto rawT = std::clamp(double(now - _morphStartedAt) / morphDur, 0.0, 1.0);
		const auto eased = EaseOutCubic(rawT);
		_morphProgress = _morphStart + (_morphTarget - _morphStart) * eased;
		if (rawT < 1.0) {
			needsMore = true;
		} else {
			_morphProgress = _morphTarget;
		}
	}

	// 4. Staggered Speed-Dial pills (bottom-to-top 32ms stagger, 140ms per item; 100ms fast dismiss)
	if (_pillProgress.size() != _actions.size()) {
		_pillProgress.assign(_actions.size(), _expanded ? 1.0 : 0.0);
	}
	if (_pillsAnimating) {
		const auto elapsed = double(now - _pillsStartedAt);
		bool anyPillRunning = false;
		const auto staggerMs = ScaleMs(32.0, speedPct);
		const auto itemOpenDur = ScaleMs(140.0, speedPct);
		const auto itemCloseDur = ScaleMs(100.0, speedPct);
		const auto count = int(_pillProgress.size());
		for (int i = 0; i < count; ++i) {
			if (_pillsOpening) {
				const auto localElapsed = elapsed - double(i) * staggerMs;
				if (localElapsed <= 0.0) {
					_pillProgress[i] = 0.0;
					anyPillRunning = true;
				} else if (localElapsed < itemOpenDur) {
					_pillProgress[i] = std::clamp(
						ApplyCurve(localElapsed / itemOpenDur, animStyle),
						0.0,
						1.04);
					anyPillRunning = true;
				} else {
					_pillProgress[i] = 1.0;
				}
			} else {
				// Rapid dismiss (slight reverse cascade over 100ms)
				const auto revDelay = double(std::max(0, count - 1 - i)) * ScaleMs(10.0, speedPct);
				const auto localElapsed = elapsed - revDelay;
				if (localElapsed <= 0.0) {
					anyPillRunning = true;
				} else if (localElapsed < itemCloseDur) {
					const auto t = EaseOutCubic(localElapsed / itemCloseDur);
					_pillProgress[i] = std::max(0.0, 1.0 - t);
					anyPillRunning = true;
				} else {
					_pillProgress[i] = 0.0;
				}
			}
		}
		if (anyPillRunning) {
			needsMore = true;
		} else {
			_pillsAnimating = false;
		}
	}

	// 5. Radial press ripple (~180ms total: 100ms expand + 80ms fade)
	if (_rippleActive) {
		const auto rippleDur = ScaleMs(180.0, speedPct);
		const auto rawT = double(now - _rippleStartedAt) / rippleDur;
		if (rawT < 1.0) {
			_rippleProgress = std::clamp(rawT, 0.0, 1.0);
			needsMore = true;
		} else {
			_rippleActive = false;
			_rippleProgress = 0.0;
		}
	}

	relayout();
	update();

	if (!needsMore) {
		_motionAnim.stop();
	}
}

void Widget::relayout() {
	const auto canShow = Enabled()
		&& _hostBounds.width() >= style::ConvertScale(140)
		&& _hostBounds.height() >= style::ConvertScale(96);
	if (!canShow) {
		if (!isHidden()) {
			hide();
		}
		return;
	}

	const auto baseBtnSize = ButtonPixelSize(CurrentSize());
	const auto activeBtnSize = ActiveButtonPixelSize();
	const auto btnSize = std::max(
		style::ConvertScale(40),
		int(std::round((_sizeCurrent > 1.0) ? _sizeCurrent : float64(baseBtnSize))));
	// Exact Rec 1 spec: 20px scaled inset from host pane inner edges
	const auto margin = style::ConvertScale(20);
	const auto alignLeft = (CurrentAlignment() == Alignment::Left);
	const auto rightInset = alignLeft ? margin : (margin + _rightScrollbarInset);
	Q_UNUSED(activeBtnSize);

	// Check whether any pill is visible
	bool anyPillVisible = _expanded;
	for (const auto p : _pillProgress) {
		if (p > 0.005) {
			anyPillVisible = true;
			break;
		}
	}
	const auto showPills = SpeedDialEnabled() && anyPillVisible;

	// MD3 Expressive pill geometry: 48px height, 8px vertical gaps, 12px above Close FAB
	auto pillH = style::ConvertScale(48);
	auto pillGap = style::ConvertScale(8);
	auto pillBottomGap = style::ConvertScale(12);
	const auto leadPad = style::ConvertScale(18);
	const auto iconBox = style::ConvertScale(20);
	const auto iconGap = style::ConvertScale(12);
	const auto trailPad = style::ConvertScale(20);
	const auto minPillW = style::ConvertScale(104);

	// Constrain vertically so stack stays >= 12px below host top edge
	const auto topPad = style::ConvertScale(12);
	const auto availAboveFab = std::max(
		0,
		_hostBounds.height() - margin - btnSize - pillBottomGap - topPad);

	int visibleCount = showPills ? int(_actions.size()) : 0;
	if (visibleCount > 0 && availAboveFab > 0) {
		auto needed = visibleCount * pillH + (visibleCount - 1) * pillGap;
		if (needed > availAboveFab) {
			// Try slightly tighter vertical spacing before capping count
			pillH = style::ConvertScale(40);
			pillGap = style::ConvertScale(6);
			pillBottomGap = style::ConvertScale(8);
			needed = visibleCount * pillH + (visibleCount - 1) * pillGap;
		}
		while (visibleCount > 0 && (visibleCount * pillH + (visibleCount - 1) * pillGap) > availAboveFab) {
			--visibleCount;
		}
	} else if (showPills) {
		visibleCount = 0;
	}
	_visibleActionCount = visibleCount;

	const auto maxHostPillW = std::max(
		btnSize,
		_hostBounds.width() - margin - rightInset);

	const auto curFabW = std::clamp(
		int(std::ceil(std::max(float64(btnSize), _widthCurrent))),
		btnSize,
		maxHostPillW);

	auto maxContentW = curFabW;
	std::vector<int> pillWidths;
	if (visibleCount > 0) {
		pillWidths.reserve(visibleCount);
		for (int i = 0; i < visibleCount; ++i) {
			const auto textW = st::semiboldFont->width(_actions[i].label);
			const auto desiredW = leadPad + iconBox + iconGap + textW + trailPad;
			const auto w = std::clamp(desiredW, minPillW, maxHostPillW);
			pillWidths.push_back(w);
			maxContentW = std::max(maxContentW, w);
		}
	}

	const auto pillsStackH = (visibleCount > 0)
		? (visibleCount * pillH + (visibleCount - 1) * pillGap + pillBottomGap)
		: 0;
	const auto topSlideAllowance = (visibleCount > 0) ? style::ConvertScale(12) : 0;

	const auto shadowPadX = style::ConvertScale(8);
	const auto shadowPadTop = style::ConvertScale(6);
	const auto shadowPadBottom = style::ConvertScale(10);

	const auto contentW = maxContentW;
	const auto contentH = btnSize + pillsStackH + topSlideAllowance;

	// Visual edges pinned identically across ALL states; clamp shadow padding
	// so the widget stays inside _hostBounds without clipping flat at tight widths/margins.
	const auto maxSidePad = std::min(
		shadowPadX,
		std::max(0, (_hostBounds.width() - contentW) / 2));
	const auto desiredLeft = alignLeft
		? (_hostBounds.left() + margin)
		: (_hostBounds.right() + 1 - rightInset - contentW);
	const auto minContentLeft = _hostBounds.left() + maxSidePad;
	const auto maxContentLeft = std::max(
		minContentLeft,
		_hostBounds.right() + 1 - contentW - maxSidePad);
	const auto contentLeft = std::clamp(desiredLeft, minContentLeft, maxContentLeft);
	const auto padLeft = std::min(shadowPadX, std::max(0, contentLeft - _hostBounds.left()));
	const auto padRight = std::min(
		shadowPadX,
		std::max(0, (_hostBounds.right() + 1) - (contentLeft + contentW)));
	const auto totalW = contentW + padLeft + padRight;
	const auto x = contentLeft - padLeft;

	const auto maxPadY = std::max(0, _hostBounds.height() - contentH);
	const auto effPadBottom = std::min(shadowPadBottom, maxPadY);
	const auto effPadTop = std::min(shadowPadTop, std::max(0, maxPadY - effPadBottom));
	const auto totalH = contentH + effPadTop + effPadBottom;
	const auto desiredTop = _hostBounds.bottom() + 1 - margin - contentH;
	const auto minContentTop = _hostBounds.top() + effPadTop;
	const auto maxContentTop = std::max(
		minContentTop,
		_hostBounds.bottom() + 1 - contentH - effPadBottom);
	const auto contentTop = std::clamp(desiredTop, minContentTop, maxContentTop);
	const auto y = contentTop - effPadTop;

	if (geometry() != QRect(x, y, totalW, totalH)) {
		setGeometry(x, y, totalW, totalH);
	}

	const auto fabX = alignLeft ? padLeft : (padLeft + contentW - curFabW);
	const auto fabY = effPadTop + contentH - btnSize;
	_fabRect = QRect(fabX, fabY, curFabW, btnSize);

	for (int i = 0; i < int(_actions.size()); ++i) {
		if (i < visibleCount) {
			const auto w = pillWidths[i];
			const auto px = alignLeft ? padLeft : (padLeft + contentW - w);
			const auto py = fabY - pillBottomGap - (i + 1) * pillH - i * pillGap;
			_actions[i].rect = QRect(px, py, w, pillH);
		} else {
			_actions[i].rect = QRect();
		}
	}

	if (isHidden()) {
		show();
	}
	raise();
}

int Widget::hitTestAction(const QPoint &pos) const {
	if (!_expanded || !SpeedDialEnabled()) {
		return -1;
	}
	for (int i = 0; i < _visibleActionCount && i < int(_actions.size()); ++i) {
		if (_actions[i].rect.contains(pos)) {
			return i;
		}
	}
	return -1;
}

void Widget::paintActionIcon(
		QPainter &p,
		const QRectF &r,
		const ActionItem &item,
		const QColor &color) const {
	p.save();
	const auto cx = r.center().x();
	const auto cy = r.center().y();
	const auto s = std::min(r.width(), r.height()) * 0.42;
	QPen pen(color, std::max(1.6, style::ConvertFloatScale(1.75)), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);

	const auto &icon = item.icon.isEmpty() ? item.key : item.icon;
	if (icon == u"chat"_q) {
		p.drawRoundedRect(QRectF(cx - s, cy - s * 0.78, s * 2.0, s * 1.38), s * 0.35, s * 0.35);
		p.drawLine(QPointF(cx - s * 0.42, cy + s * 0.60), QPointF(cx - s * 0.72, cy + s * 0.92));
	} else if (icon == u"group"_q) {
		p.drawEllipse(QPointF(cx - s * 0.35, cy - s * 0.35), s * 0.36, s * 0.36);
		p.drawEllipse(QPointF(cx + s * 0.42, cy - s * 0.25), s * 0.28, s * 0.28);
		p.drawArc(QRectF(cx - s * 0.95, cy + s * 0.15, s * 1.2, s * 0.95), 0, 180 * 16);
		p.drawArc(QRectF(cx - s * 0.05, cy + s * 0.25, s * 0.95, s * 0.8), 0, 180 * 16);
	} else if (icon == u"channel"_q) {
		QPainterPath mega;
		mega.moveTo(cx - s * 0.85, cy - s * 0.22);
		mega.lineTo(cx - s * 0.25, cy - s * 0.22);
		mega.lineTo(cx + s * 0.72, cy - s * 0.70);
		mega.lineTo(cx + s * 0.72, cy + s * 0.70);
		mega.lineTo(cx - s * 0.25, cy + s * 0.22);
		mega.lineTo(cx - s * 0.85, cy + s * 0.22);
		mega.closeSubpath();
		p.drawPath(mega);
	} else if (icon == u"saved"_q || icon == u"bookmark"_q) {
		QPainterPath bm;
		bm.moveTo(cx - s * 0.65, cy - s * 0.85);
		bm.lineTo(cx + s * 0.65, cy - s * 0.85);
		bm.lineTo(cx + s * 0.65, cy + s * 0.85);
		bm.lineTo(cx, cy + s * 0.35);
		bm.lineTo(cx - s * 0.65, cy + s * 0.85);
		bm.closeSubpath();
		p.drawPath(bm);
	} else if (icon == u"contacts"_q) {
		p.drawEllipse(QPointF(cx - s * 0.15, cy - s * 0.35), s * 0.38, s * 0.38);
		p.drawArc(QRectF(cx - s * 0.85, cy + s * 0.2, s * 1.4, s * 0.9), 0, 180 * 16);
		p.drawLine(QPointF(cx + s * 0.6, cy - s * 0.15), QPointF(cx + s * 0.6, cy + s * 0.35));
		p.drawLine(QPointF(cx + s * 0.35, cy + s * 0.1), QPointF(cx + s * 0.85, cy + s * 0.1));
	} else if (icon == u"ai"_q) {
		// 4-point sparkle icon for AI Chat
		QPainterPath sp;
		sp.moveTo(cx, cy - s * 0.95);
		sp.quadTo(cx, cy, cx + s * 0.95, cy);
		sp.quadTo(cx, cy, cx, cy + s * 0.95);
		sp.quadTo(cx, cy, cx - s * 0.95, cy);
		sp.quadTo(cx, cy, cx, cy - s * 0.95);
		sp.closeSubpath();
		p.setBrush(color);
		p.drawPath(sp);
	} else if (icon == u"qr"_q) {
		// Clean 3-finder QR glyph
		const auto box = s * 0.65;
		const auto qrRad = s * 0.14;
		p.drawRoundedRect(QRectF(cx - s * 0.9, cy - s * 0.9, box, box), qrRad, qrRad);
		p.drawRoundedRect(QRectF(cx + s * 0.25, cy - s * 0.9, box, box), qrRad, qrRad);
		p.drawRoundedRect(QRectF(cx - s * 0.9, cy + s * 0.25, box, box), qrRad, qrRad);
		p.setPen(Qt::NoPen);
		p.setBrush(color);
		p.drawRoundedRect(QRectF(cx + s * 0.25, cy + s * 0.25, s * 0.32, s * 0.32), qrRad * 0.5, qrRad * 0.5);
		p.drawRoundedRect(QRectF(cx + s * 0.62, cy + s * 0.62, s * 0.32, s * 0.32), qrRad * 0.5, qrRad * 0.5);
	} else if (icon == u"link"_q) {
		p.drawRoundedRect(QRectF(cx - s * 0.9, cy - s * 0.35, s * 1.05, s * 0.7), s * 0.35, s * 0.35);
		p.drawRoundedRect(QRectF(cx - s * 0.15, cy - s * 0.35, s * 1.05, s * 0.7), s * 0.35, s * 0.35);
	} else if (icon == u"custom"_q || icon == u"star"_q) {
		QPainterPath star;
		for (int i = 0; i < 10; ++i) {
			const auto rad = (i % 2 == 0) ? (s * 0.85) : (s * 0.38);
			const auto ang = -kPi / 2.0 + i * (kPi / 5.0);
			const auto pt = QPointF(cx + rad * std::cos(ang), cy + rad * std::sin(ang));
			if (i == 0) {
				star.moveTo(pt);
			} else {
				star.lineTo(pt);
			}
		}
		star.closeSubpath();
		p.drawPath(star);
	} else {
		// Gear icon for Settings
		p.drawEllipse(QPointF(cx, cy), s * 0.30, s * 0.30);
		p.drawEllipse(QPointF(cx, cy), s * 0.64, s * 0.64);
		for (int i = 0; i < 6; ++i) {
			const auto ang = i * (kPi / 3.0);
			p.drawLine(
				QPointF(cx + std::cos(ang) * s * 0.68, cy + std::sin(ang) * s * 0.68),
				QPointF(cx + std::cos(ang) * s * 0.94, cy + std::sin(ang) * s * 0.94));
		}
	}
	p.restore();
}

void Widget::paintMainIcon(
		QPainter &p,
		const QRectF &iconZone,
		const QColor &color,
		float64 openProgress) const {
	PaintComposeOrPlusIcon(p, iconZone, color, SpeedDialEnabled(), openProgress);
}

void Widget::paintEvent(QPaintEvent *e) {
	QPainter p(this);
	PainterHighQualityEnabler hq(p);

	const auto md3Enabled = Exd::Md3::Enabled();
	const auto glass = GlassEnabled();
	const auto itemStyle = CurrentItemStyle();
	const auto alignLeft = (CurrentAlignment() == Alignment::Left);
	const auto btnSize = ButtonPixelSize(CurrentSize());

	const auto dark = IsDarkTheme();
	const auto glassMasterEnabled = Exd::Bool(u"glass_enabled"_q);
	const auto useGlassPills = md3Enabled
		&& glassMasterEnabled
		&& (glass || itemStyle == ItemStyle::GlassOutline);
	const auto morphT = SpeedDialEnabled() ? std::clamp(_morphProgress, 0.0, 1.0) : 0.0;
	const auto hoverMorphT = std::clamp(_hoverMorphCurrent, 0.0, 1.0);
	const auto pressMorphBoost = _fabPressed ? 0.55 : 0.0;
	const auto shapeMorphT = std::clamp(std::max({ morphT, hoverMorphT, pressMorphBoost }), 0.0, 1.0);
	const auto idleColors = ResolveFabColors(CurrentColorStyle(), itemStyle, md3Enabled, useGlassPills, glass, false);
	const auto activeColors = ResolveFabColors(CurrentActiveColorStyle(), itemStyle, md3Enabled, useGlassPills, glass, true);

	auto fabBg = idleColors.bg;
	auto fabFg = idleColors.fg;
	const auto colorMorphT = std::clamp(std::max(morphT, hoverMorphT * 0.45), 0.0, 1.0);
	if (colorMorphT > 0.001) {
		fabBg = BlendColor(idleColors.bg, activeColors.bg, colorMorphT);
		fabFg = Exd::Md3::EnsureWcagAaBody(
			BlendColor(idleColors.fg, activeColors.fg, colorMorphT),
			fabBg);
	}

	// 1. Speed-Dial Menu Pills (staggered bottom-to-top)
	if (SpeedDialEnabled() && _visibleActionCount > 0) {
		const auto leadPad = style::ConvertScale(18);
		const auto iconBox = style::ConvertScale(20);
		const auto iconGap = style::ConvertScale(12);
		const auto trailPad = style::ConvertScale(20);
		const auto slideMax = float64(style::ConvertScale(10));

		for (int i = 0; i < _visibleActionCount && i < int(_actions.size()); ++i) {
			const auto &action = _actions[i];
			if (action.rect.isEmpty()) {
				continue;
			}
			const auto rawProg = (i < int(_pillProgress.size())) ? _pillProgress[i] : 0.0;
			if (rawProg <= 0.005) {
				continue;
			}
			const auto isHovered = (_hoveredAction == i);
			const auto isFocused = (_focusedAction == i);
			const auto isPressed = (_pressedAction == i);
			const auto opacity = std::clamp(rawProg, 0.0, 1.0);
			const auto slideOffset = (1.0 - opacity) * slideMax;
			const auto scale = (0.94 + 0.06 * std::clamp(rawProg, 0.0, 1.02))
				* (isPressed ? 0.97 : 1.0);

			const auto baseRect = QRectF(action.rect).translated(0., slideOffset);
			const auto radius = (itemStyle == ItemStyle::Card && md3Enabled)
				? float64(style::ConvertScale(14))
				: (baseRect.height() * 0.5);

			p.save();
			p.setOpacity(opacity);

			// Anchor subtle scale to right-bottom (or left-bottom if left-aligned)
			const auto pivot = alignLeft
				? QPointF(baseRect.left(), baseRect.bottom())
				: QPointF(baseRect.right(), baseRect.bottom());
			p.translate(pivot);
			p.scale(scale, scale);
			p.translate(-pivot);

			QPainterPath pillPath;
			pillPath.addRoundedRect(baseRect, radius, radius);

			if (useGlassPills) {
				auto glassStyle = Exd::Md3::CurrentLiquidGlassStyle();
				glassStyle.tint = idleColors.pillBg;
				glassStyle.tintAmount = std::max(glassStyle.tintAmount, 30);
				glassStyle.shadow = 0;
				p.save();
				p.setClipPath(pillPath, Qt::IntersectClip);
				Exd::Md3::PaintLiquidGlass(p, baseRect, radius, glassStyle);
				p.restore();
			} else {
				const auto pillElev = isPressed ? 0.52 : (isHovered ? 0.90 : 0.70);
				PaintElevationShadow(p, pillPath, pillElev, dark);
				p.setPen(Qt::NoPen);
				p.setBrush(idleColors.pillBg);
				p.drawPath(pillPath);
				if (md3Enabled && (itemStyle == ItemStyle::Card || CurrentColorStyle() == ColorStyle::SurfaceHigh)) {
					p.save();
					p.setClipPath(pillPath, Qt::IntersectClip);
					auto hairline = Exd::Md3::CurrentSurfaceTokens().outlineVariant;
					hairline.setAlphaF(dark ? 0.30 : 0.42);
					p.setPen(QPen(hairline, style::ConvertScaleExact(1.5)));
					p.setBrush(Qt::NoBrush);
					p.drawPath(pillPath);
					p.restore();
				}
			}

			if (isPressed || isHovered || isFocused) {
				auto state = idleColors.pillFg;
				state.setAlphaF(isPressed ? 0.12 : (isFocused ? 0.10 : 0.08));
				p.setPen(Qt::NoPen);
				p.setBrush(state);
				p.drawPath(pillPath);
			}
			if (isFocused) {
				p.save();
				p.setClipPath(pillPath, Qt::IntersectClip);
				auto focusRing = idleColors.pillFg;
				focusRing.setAlphaF(0.40);
				p.setPen(QPen(focusRing, style::ConvertScaleExact(2.0)));
				p.setBrush(Qt::NoBrush);
				p.drawPath(pillPath);
				p.restore();
			}

			if (_rippleActive && !_rippleOnFab && _rippleActionIdx == i) {
				PaintRadialRipple(
					p,
					pillPath,
					baseRect,
					baseRect.topLeft() + _rippleOrigin,
					idleColors.pillFg,
					_rippleProgress);
			}

			const auto iconRect = QRectF(
				baseRect.left() + leadPad,
				baseRect.center().y() - iconBox * 0.5,
				iconBox,
				iconBox);
			paintActionIcon(p, iconRect, action, idleColors.pillIcon);

			const auto textLeft = iconRect.right() + iconGap;
			const auto textRect = QRectF(
				textLeft,
				baseRect.top(),
				std::max(1.0, baseRect.right() - trailPad - textLeft),
				baseRect.height());
			p.setPen(idleColors.pillFg);
			p.setFont(st::semiboldFont);
			p.drawText(
				textRect,
				Qt::AlignVCenter | Qt::AlignLeft,
				st::semiboldFont->elided(action.label, int(textRect.width())));

			p.restore();
		}
	}

	// 2. Primary / Morphing FAB (smooth spring shape morph on hover, press & expand!)
	const auto fabRectF = QRectF(_fabRect);
	const auto extW = extendedFabWidth(btnSize);
	const auto extSpan = std::max(1.0, float64(extW - btnSize));
	const auto expandFrac = std::clamp((fabRectF.width() - float64(btnSize)) / extSpan, 0.0, 1.0);
	const auto isExtended = (expandFrac > 0.02);

	const auto fabPath = BuildBlendedShapePath(
		fabRectF,
		CurrentShapeId(),
		CurrentActiveShapeId(),
		shapeMorphT,
		expandFrac,
		md3Enabled);
	const auto glassRadius = ComputeMorphCornerRadius(
		fabRectF,
		CurrentShapeId(),
		CurrentActiveShapeId(),
		shapeMorphT,
		isExtended,
		md3Enabled);
	const auto fabRippleOrigin = (alignLeft
		? fabRectF.bottomLeft()
		: fabRectF.bottomRight()) + _rippleOrigin;

	p.save();
	if (_fabPressed || hoverMorphT > 0.005) {
		const auto scale = _fabPressed
			? 0.95
			: (1.0 + 0.035 * hoverMorphT * (1.0 - morphT));
		const auto fabCenter = fabRectF.center();
		p.translate(fabCenter);
		p.scale(scale, scale);
		p.translate(-fabCenter);
	}

	PaintFabButtonSurface(
		p,
		fabRectF,
		fabPath,
		glassRadius,
		fabBg,
		fabFg,
		glass,
		md3Enabled,
		_hoverAlpha,
		_fabPressed,
		_rippleActive && _rippleOnFab,
		fabRippleOrigin,
		_rippleProgress);

	// 3. Hover-Extended Leading Label ("New" / "Новое"), clipped strictly to expanding rect
	// Fades out cleanly in first 60ms of open morph and first half of hover collapse.
	if (md3Enabled && isExtended && morphT < 0.35) {
		const auto openFade = std::clamp(1.0 - (morphT / 0.35), 0.0, 1.0);
		const auto widthFade = std::clamp((expandFrac - 0.18) / 0.62, 0.0, 1.0);
		const auto labelAlpha = openFade * widthFade;
		if (labelAlpha > 0.01) {
			p.save();
			p.setClipPath(fabPath, Qt::IntersectClip);
			p.setOpacity(labelAlpha);
			p.setPen(fabFg);
			p.setFont(st::semiboldFont);
			const auto labelText = extendedFabLabel();
			const auto labelPad = style::ConvertScale(20);
			const auto labelRect = alignLeft
				? QRectF(
					fabRectF.left() + btnSize,
					fabRectF.top(),
					std::max(1.0, fabRectF.width() - btnSize - labelPad),
					fabRectF.height())
				: QRectF(
					fabRectF.left() + labelPad,
					fabRectF.top(),
					std::max(1.0, fabRectF.width() - btnSize - labelPad),
					fabRectF.height());
			p.drawText(labelRect, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextDontClip, labelText);
			p.restore();
		}
	}

	// 4. Spatially pinned '+' / 'x' icon zone in the rightmost 56px (or leftmost if Left-aligned)
	const auto iconZone = alignLeft
		? QRectF(fabRectF.left(), fabRectF.top(), btnSize, btnSize)
		: QRectF(fabRectF.right() - btnSize, fabRectF.top(), btnSize, btnSize);
	paintMainIcon(p, iconZone, fabFg, morphT);
	p.restore();
}

void Widget::mouseMoveEvent(QMouseEvent *e) {
	const auto pos = e->pos();
	const auto overFab = _fabRect.contains(pos);
	const auto overAction = hitTestAction(pos);
	if (overFab != _fabHovered) {
		_fabHovered = overFab;
		updateHoverTarget(_fabHovered);
	}
	if (overAction != _hoveredAction) {
		_hoveredAction = overAction;
		update();
	}
	setCursor((overFab || overAction >= 0) ? style::cur_pointer : style::cur_default);
}

void Widget::leaveEventHook(QEvent *e) {
	if (_fabHovered) {
		_fabHovered = false;
		updateHoverTarget(false);
	}
	if (_hoveredAction != -1) {
		_hoveredAction = -1;
		update();
	}
	Ui::RpWidget::leaveEventHook(e);
}

void Widget::mousePressEvent(QMouseEvent *e) {
	if (e->button() != Qt::LeftButton) {
		return;
	}
	const auto pos = e->pos();
	if (_fabRect.contains(pos)) {
		_fabPressed = true;
		startRipple(QPointF(pos), true, -1);
		update();
		return;
	}
	const auto actionIdx = hitTestAction(pos);
	if (actionIdx >= 0) {
		_pressedAction = actionIdx;
		startRipple(QPointF(pos), false, actionIdx);
		update();
		return;
	}
	if (_expanded) {
		setExpanded(false, true, false);
	}
}

void Widget::mouseReleaseEvent(QMouseEvent *e) {
	if (e->button() != Qt::LeftButton) {
		return;
	}
	const auto pos = e->pos();
	const auto wasFabPressed = _fabPressed;
	const auto wasActionPressed = _pressedAction;
	_fabPressed = false;
	_pressedAction = -1;
	update();

	if (wasFabPressed && _fabRect.contains(pos)) {
		if (SpeedDialEnabled()) {
			setExpanded(!_expanded, true, true);
		} else {
			ActionItem chatItem;
			chatItem.key = u"chat"_q;
			triggerAction(chatItem);
		}
		return;
	}
	if (wasActionPressed >= 0
		&& hitTestAction(pos) == wasActionPressed
		&& wasActionPressed < int(_actions.size())) {
		const auto item = _actions[wasActionPressed];
		setExpanded(false, true, false);
		triggerAction(item);
	}
}

void Widget::contextMenuEvent(QContextMenuEvent *e) {
	const auto controller = _controller.get();
	if (!controller) {
		return;
	}
	const auto isRu = IsRu();
	_menu = base::make_unique_q<Ui::PopupMenu>(this, st::popupMenuWithIcons);
	_menu->addAction(
		isRu ? u"\u041D\u0430\u0441\u0442\u0440\u043E\u0439\u043A\u0438 FAB"_q : u"FAB Settings"_q,
		[=] {
			if (const auto strong = _controller.get()) {
				ShowSettingsBox(strong);
			}
		},
		&st::menuIconSettings);
	_menu->addAction(
		isRu ? u"\u0421\u043A\u0440\u044B\u0442\u044C FAB"_q : u"Hide FAB"_q,
		[=] {
			Exd::Config::Instance().setBool(u"fab_enabled"_q, false);
		},
		&st::menuIconCancel);
	_menu->popup(e->globalPos());
}

void Widget::keyPressEvent(QKeyEvent *e) {
	if (!_expanded) {
		Ui::RpWidget::keyPressEvent(e);
		return;
	}
	const auto key = e->key();
	if (key == Qt::Key_Escape) {
		setExpanded(false, true, false);
		e->accept();
		return;
	}
	if (_visibleActionCount > 0) {
		if (key == Qt::Key_Up || key == Qt::Key_Backtab) {
			_focusedAction = (_focusedAction < 0)
				? 0
				: ((_focusedAction + 1) % _visibleActionCount);
			update();
			e->accept();
			return;
		}
		if (key == Qt::Key_Down || key == Qt::Key_Tab) {
			_focusedAction = (_focusedAction < 0)
				? (_visibleActionCount - 1)
				: ((_focusedAction - 1 + _visibleActionCount) % _visibleActionCount);
			update();
			e->accept();
			return;
		}
		if ((key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Space)
			&& _focusedAction >= 0
			&& _focusedAction < _visibleActionCount
			&& _focusedAction < int(_actions.size())) {
			const auto item = _actions[_focusedAction];
			setExpanded(false, true, false);
			triggerAction(item);
			e->accept();
			return;
		}
	}
	Ui::RpWidget::keyPressEvent(e);
}

void Widget::triggerAction(const ActionItem &item) {
	const auto controller = _controller.get();
	if (!controller) {
		return;
	}
	const auto &key = item.key;
	if (key == u"chat"_q) {
		controller->show(PrepareContactsBox(controller));
	} else if (key == u"group"_q) {
		controller->showNewGroup();
	} else if (key == u"channel"_q) {
		controller->showNewChannel();
	} else if (key == u"saved"_q) {
		controller->showPeerHistory(controller->session().user());
	} else if (key == u"contacts"_q) {
		controller->showAddContact();
	} else if (key == u"ai"_q) {
		Exd::ShowAiChat(controller);
	} else if (key == u"qr"_q) {
		const auto self = controller->session().user();
		const auto uname = self->username();
		const auto link = !uname.isEmpty()
			? self->session().createInternalLinkFull(uname)
			: (u"tg://user?id="_q + QString::number(peerToUser(self->id).bare));
		Exd::QrGenerator::ShowQrShareBox(controller, link, self->name());
	} else if (key == u"settings"_q) {
		controller->showSettings();
	} else if (key == u"custom"_q) {
		const auto url = NormalizeCustomUrl(item.target);
		if (!url.isEmpty()) {
			UrlClickHandler::Open(url);
		}
	}
}

void ShowSettingsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRu();
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(
			isRu ? u"\u041F\u043B\u0430\u0432\u0430\u044E\u0449\u0430\u044F \u043A\u043D\u043E\u043F\u043A\u0430 (FAB)"_q : u"Floating Action Button (FAB)"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();

		// Interactive live preview card (zero 1px border; click to cycle Idle -> Extended -> Expanded)
		const auto previewState = box->lifetime().make_state<int>(0);
		const auto preview = content->add(
			object_ptr<Ui::AbstractButton>(content),
			style::margins(style::ConvertScale(16), style::ConvertScale(8), style::ConvertScale(16), style::ConvertScale(8)));
		preview->resize(preview->width(), style::ConvertScale(124));
		preview->setClickedCallback([=] {
			*previewState = (*previewState + 1) % 3;
			preview->update();
		});
		preview->paintRequest() | rpl::on_next([=] {
			auto p = QPainter(preview);
			PainterHighQualityEnabler hq(p);
			const auto tokens = Exd::Md3::CurrentSurfaceTokens();
			const auto md3Enabled = Exd::Md3::Enabled();
			const auto r = QRectF(preview->rect());
			p.setPen(Qt::NoPen);
			p.setBrush(md3Enabled ? tokens.surfaceContainerLow : st::windowBgOver->c);
			p.drawRoundedRect(r, style::ConvertScale(20), style::ConvertScale(20));

			// Subtle mock dialog rows
			auto lineColor = tokens.onSurface;
			lineColor.setAlphaF(0.08);
			p.setBrush(lineColor);
			for (int row = 0; row < 3; ++row) {
				const auto ry = r.top() + style::ConvertScale(16 + row * 30);
				p.drawEllipse(QRectF(r.left() + style::ConvertScale(16), ry, style::ConvertScale(20), style::ConvertScale(20)));
				p.drawRoundedRect(QRectF(r.left() + style::ConvertScale(46), ry + style::ConvertScale(4), style::ConvertScale(110 + (row % 2) * 40), style::ConvertScale(10)), 5.0, 5.0);
			}

			const auto enabled = Enabled();
			const auto state = *previewState;
			const auto extended = (state == 1) && md3Enabled && SpeedDialEnabled();
			const auto expanded = (state == 2) && SpeedDialEnabled();
			const auto btnSize = ButtonPixelSize(CurrentSize());
			const auto labelText = isRu ? u"\u041D\u043E\u0432\u043E\u0435"_q : u"New"_q;
			const auto drawW = extended
				? (btnSize + st::semiboldFont->width(labelText) + style::ConvertScale(20))
				: btnSize;
			const auto margin = style::ConvertScale(18);
			const auto alignLeft = (CurrentAlignment() == Alignment::Left);
			const auto bx = alignLeft ? (r.left() + margin) : (r.right() - margin - drawW);
			const auto by = r.bottom() - margin - btnSize;
			const auto btnRect = QRectF(bx, by, drawW, btnSize);

			p.save();
			if (!enabled) {
				p.setOpacity(0.32);
			}
			const auto glassOn = GlassEnabled();
			const auto colors = ResolveFabColors(
				expanded ? CurrentActiveColorStyle() : CurrentColorStyle(),
				CurrentItemStyle(),
				md3Enabled,
				false,
				glassOn);
			const auto fabPath = BuildMorphFabPath(
				btnRect,
				CurrentShapeId(),
				CurrentActiveShapeId(),
				expanded ? 1.0 : 0.0,
				extended,
				md3Enabled);
			const auto previewGlassRadius = ComputeMorphCornerRadius(
				btnRect,
				CurrentShapeId(),
				CurrentActiveShapeId(),
				expanded ? 1.0 : 0.0,
				extended,
				md3Enabled);
			PaintFabButtonSurface(
				p,
				btnRect,
				fabPath,
				previewGlassRadius,
				colors.bg,
				colors.fg,
				GlassEnabled(),
				md3Enabled,
				extended ? 1.0 : 0.0,
				false,
				false,
				QPointF(),
				0.0);

			if (extended) {
				const auto pad = style::ConvertScale(20);
				const auto lblRect = alignLeft
					? QRectF(btnRect.left() + btnSize, btnRect.top(), std::max(1.0, btnRect.width() - btnSize - pad), btnRect.height())
					: QRectF(btnRect.left() + pad, btnRect.top(), std::max(1.0, btnRect.width() - btnSize - pad), btnRect.height());
				p.setPen(colors.fg);
				p.setFont(st::semiboldFont);
				p.drawText(lblRect, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextDontClip, labelText);
			}

			const auto iconZone = alignLeft
				? QRectF(btnRect.left(), btnRect.top(), btnSize, btnSize)
				: QRectF(btnRect.right() - btnSize, btnRect.top(), btnSize, btnSize);
			PaintComposeOrPlusIcon(p, iconZone, colors.fg, SpeedDialEnabled(), expanded ? 1.0 : 0.0);
			p.restore();

			p.setPen(Exd::Md3::EnsureWcagAaBody(tokens.onSurfaceVariant, md3Enabled ? tokens.surfaceContainerLow : st::windowBgOver->c));
			p.setFont(st::normalFont);
			const auto hint = expanded
				? (isRu ? u"\u0420\u0430\u0441\u043A\u0440\u044B\u0442\u043E (\u043D\u0430\u0436\u043C\u0438\u0442\u0435 \u0434\u043B\u044F \u0441\u043C\u0435\u043D\u044B)"_q : u"Expanded (click to cycle)"_q)
				: extended
				? (isRu ? u"\u041D\u0430\u0432\u0435\u0434\u0435\u043D\u0438\u0435 (\u043D\u0430\u0436\u043C\u0438\u0442\u0435 \u0434\u043B\u044F \u0441\u043C\u0435\u043D\u044B)"_q : u"Hover extended (click to cycle)"_q)
				: (isRu ? u"\u041E\u0431\u044B\u0447\u043D\u044B\u0439 \u0432\u0438\u0434 (\u043D\u0430\u0436\u043C\u0438\u0442\u0435 \u0434\u043B\u044F \u0441\u043C\u0435\u043D\u044B)"_q : u"Idle state (click to cycle)"_q);
			p.drawText(
				QRectF(r.left() + style::ConvertScale(16), r.bottom() - style::ConvertScale(24), r.width() - style::ConvertScale(32), style::ConvertScale(18)),
				alignLeft ? (Qt::AlignRight | Qt::AlignVCenter) : (Qt::AlignLeft | Qt::AlignVCenter),
				hint);
		}, preview->lifetime());

		Exd::Config::Instance().changes() | rpl::filter([](const QString &key) {
			return key.startsWith(u"fab_"_q)
				|| key == u"md3"_q
				|| key == u"ui_style_preset"_q
				|| key == u"glass_enabled"_q
				|| key == u"glass_fab"_q;
		}) | rpl::on_next([=](const QString &) {
			preview->update();
		}, preview->lifetime());

		Exd::Md3::AddSectionLabel(
			content,
			isRu ? u"\u041E\u0441\u043D\u043E\u0432\u043D\u043E\u0435"_q : u"General"_q);
		const auto mainCard = Exd::Md3::AddCard(content);
		Exd::Md3::AddCardToggle(
			mainCard,
			isRu ? u"\u041F\u043E\u043A\u0430\u0437\u044B\u0432\u0430\u0442\u044C FAB \u0432 \u0441\u043F\u0438\u0441\u043A\u0435 \u0447\u0430\u0442\u043E\u0432"_q : u"Show FAB in Chat List"_q,
			Enabled(),
			[](bool on) { Exd::Config::Instance().setBool(u"fab_enabled"_q, on); });
		Exd::Md3::AddCardToggle(
			mainCard,
			isRu ? u"\u041C\u0435\u043D\u044E \u0431\u044B\u0441\u0442\u0440\u044B\u0445 \u0434\u0435\u0439\u0441\u0442\u0432\u0438\u0439 (Speed Dial)"_q : u"Speed Dial Quick Menu"_q,
			SpeedDialEnabled(),
			[](bool on) { Exd::Config::Instance().setBool(u"fab_speed_dial"_q, on); });
		Exd::Md3::AddCardToggle(
			mainCard,
			isRu ? u"Liquid Glass \u0434\u043B\u044F FAB"_q : u"Liquid Glass for FAB"_q,
			Exd::Bool(u"glass_fab"_q),
			[](bool on) { Exd::Config::Instance().setBool(u"glass_fab"_q, on); });

		Exd::Md3::AddSectionLabel(
			content,
			isRu ? u"\u0412\u043D\u0435\u0448\u043D\u0438\u0439 \u0432\u0438\u0434"_q : u"Appearance"_q);
		const auto styleCard = Exd::Md3::AddCard(content);

		Settings::AddButtonWithLabel(
			styleCard,
			rpl::single(isRu ? u"\u0424\u043E\u0440\u043C\u0430 \u043A\u043D\u043E\u043F\u043A\u0438 (44+ MD3)"_q : u"Button Shape (44+ MD3)"_q),
			Exd::Config::Instance().intChanges(u"fab_shape"_q) | rpl::map([=](int v) {
				return ShapeIdName(std::clamp(v, 0, ShapesCount() - 1), isRu);
			}),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			ShowShapePickerBox(controller, false, [](int id) {
				Exd::Config::Instance().setInt(u"fab_shape"_q, id);
			});
		});

		Settings::AddButtonWithLabel(
			styleCard,
			rpl::single(isRu ? u"\u0424\u043E\u0440\u043C\u0430 \u0432 \u0440\u0430\u0441\u043A\u0440\u044B\u0442\u043E\u043C \u0432\u0438\u0434\u0435"_q : u"Expanded Shape"_q),
			Exd::Config::Instance().intChanges(u"fab_active_shape"_q) | rpl::map([=](int v) {
				return ShapeIdName(std::clamp(v, 0, ShapesCount() - 1), isRu);
			}),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			ShowShapePickerBox(controller, true, [](int id) {
				Exd::Config::Instance().setInt(u"fab_active_shape"_q, id);
			});
		});

		Settings::AddButtonWithLabel(
			styleCard,
			rpl::single(isRu ? u"\u0421\u0442\u0438\u043B\u044C \u043F\u0443\u043D\u043A\u0442\u043E\u0432 \u043C\u0435\u043D\u044E"_q : u"Speed Dial Item Style"_q),
			Exd::Config::Instance().intChanges(u"fab_item_style"_q) | rpl::map([=](int v) {
				return ItemStyleName(static_cast<ItemStyle>(std::clamp(v, 0, 3)), isRu);
			}),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			const auto next = (static_cast<int>(CurrentItemStyle()) + 1) % 4;
			Exd::Config::Instance().setInt(u"fab_item_style"_q, next);
		});

		Settings::AddButtonWithLabel(
			styleCard,
			rpl::single(isRu ? u"\u0420\u0430\u0437\u043C\u0435\u0440 \u043A\u043D\u043E\u043F\u043A\u0438"_q : u"Button Size"_q),
			Exd::Config::Instance().intChanges(u"fab_size"_q) | rpl::map([=](int v) {
				return SizeName(static_cast<Size>(std::clamp(v, 0, 2)), isRu);
			}),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			const auto next = (static_cast<int>(CurrentSize()) + 1) % 3;
			Exd::Config::Instance().setInt(u"fab_size"_q, next);
		});

		Settings::AddButtonWithLabel(
			styleCard,
			rpl::single(isRu ? u"\u0420\u0430\u0441\u043F\u043E\u043B\u043E\u0436\u0435\u043D\u0438\u0435"_q : u"Alignment"_q),
			Exd::Config::Instance().intChanges(u"fab_alignment"_q) | rpl::map([=](int v) {
				return AlignmentName((v == 0) ? Alignment::Left : Alignment::Right, isRu);
			}),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			const auto next = (CurrentAlignment() == Alignment::Left) ? 1 : 0;
			Exd::Config::Instance().setInt(u"fab_alignment"_q, next);
		});

		Settings::AddButtonWithLabel(
			styleCard,
			rpl::single(isRu ? u"\u0426\u0432\u0435\u0442\u043E\u0432\u043E\u0439 \u0441\u0442\u0438\u043B\u044C"_q : u"Color Role"_q),
			Exd::Config::Instance().intChanges(u"fab_color_style"_q) | rpl::map([=](int v) {
				return ColorStyleName(static_cast<ColorStyle>(std::clamp(v, 0, 3)), isRu);
			}),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			const auto next = (static_cast<int>(CurrentColorStyle()) + 1) % 4;
			Exd::Config::Instance().setInt(u"fab_color_style"_q, next);
		});

		Settings::AddButtonWithLabel(
			styleCard,
			rpl::single(isRu ? u"\u0426\u0432\u0435\u0442 \u0432 \u0440\u0430\u0441\u043A\u0440\u044B\u0442\u043E\u043C \u0432\u0438\u0434\u0435"_q : u"Expanded Color Role"_q),
			Exd::Config::Instance().intChanges(u"fab_active_color_style"_q) | rpl::map([=](int v) {
				return ColorStyleName(static_cast<ColorStyle>(std::clamp(v, 0, 3)), isRu);
			}),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			const auto next = (static_cast<int>(CurrentActiveColorStyle()) + 1) % 4;
			Exd::Config::Instance().setInt(u"fab_active_color_style"_q, next);
		});

		Settings::AddButtonWithLabel(
			styleCard,
			rpl::single(isRu ? u"\u0421\u0442\u0438\u043B\u044C \u0430\u043D\u0438\u043C\u0430\u0446\u0438\u0438"_q : u"Animation Curve"_q),
			Exd::Config::Instance().intChanges(u"fab_anim_style"_q) | rpl::map([=](int v) {
				return AnimStyleName(std::clamp(v, 0, 2), isRu);
			}),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			const auto next = (CurrentAnimStyle() + 1) % 3;
			Exd::Config::Instance().setInt(u"fab_anim_style"_q, next);
		});

		Settings::AddButtonWithLabel(
			styleCard,
			rpl::single(isRu ? u"\u0421\u043A\u043E\u0440\u043E\u0441\u0442\u044C \u0430\u043D\u0438\u043C\u0430\u0446\u0438\u0438"_q : u"Animation Speed"_q),
			Exd::Config::Instance().intChanges(u"fab_anim_speed"_q) | rpl::map([](int v) {
				const auto pct = (v <= 0) ? 100 : std::clamp(v, 50, 200);
				return QString::number(pct) + u"%"_q;
			}),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			constexpr int kSteps[] = { 50, 75, 100, 125, 150, 200 };
			const auto cur = CurrentAnimSpeedPercent();
			int next = kSteps[0];
			for (const auto s : kSteps) {
				if (s > cur) {
					next = s;
					break;
				}
			}
			Exd::Config::Instance().setInt(u"fab_anim_speed"_q, next);
		});

		Exd::Md3::AddSectionLabel(
			content,
			isRu ? u"\u041F\u0443\u043D\u043A\u0442\u044B Speed Dial"_q : u"Speed Dial Actions"_q);
		const auto itemsCard = Exd::Md3::AddCard(content);
		const auto currentKeys = ActiveItemKeys();
		for (const auto &meta : kAllActions) {
			const auto keyStr = QString::fromLatin1(meta.key);
			const auto label = isRu
				? QString::fromUtf8(meta.labelRu)
				: QString::fromUtf8(meta.labelEn);
			Exd::Md3::AddCardToggle(
				itemsCard,
				label,
				currentKeys.contains(keyStr),
				[=](bool checked) {
					auto keys = ActiveItemKeys();
					if (checked) {
						if (!keys.contains(keyStr)) {
							keys.push_back(keyStr);
						}
					} else if (keys.size() > 1) {
						keys.removeAll(keyStr);
					}
					Exd::Config::Instance().setString(u"fab_items"_q, keys.join(u','));
				});
		}

		Settings::AddButtonWithLabel(
			itemsCard,
			rpl::single(isRu ? u"\u0421\u0432\u043E\u0438 \u043F\u0443\u043D\u043A\u0442\u044B (\u0441\u0441\u044B\u043B\u043A\u0438 / @username)"_q : u"Custom Actions (Links / @username)"_q),
			Exd::Config::Instance().stringChanges(u"fab_custom_items"_q) | rpl::map([=](const QString &) {
				const auto count = int(CustomActions().size());
				return (count > 0)
					? QString::number(count)
					: (isRu ? u"\u041D\u0435\u0442"_q : u"None"_q);
			}),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			ShowCustomActionsBox(controller);
		});

		Ui::AddSkip(content);
		box->addLeftButton(rpl::single(isRu ? u"\u0421\u0431\u0440\u043E\u0441\u0438\u0442\u044C"_q : u"Reset"_q), [=] {
			ResetSettings();
			box->closeBox();
			ShowSettingsBox(controller);
		});
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace Exd::Fab
