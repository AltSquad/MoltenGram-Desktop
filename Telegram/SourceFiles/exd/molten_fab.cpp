/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop and exteraGram.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "exd/molten_fab.h"

#include "boxes/contacts_box.h"
#include "core/click_handler_types.h"
#include "ui/widgets/fields/input_field.h"
#include "data/data_user.h"
#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "lang/lang_instance.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "settings/settings_common.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/style/style_core.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_session_controller.h"
#include "styles/style_basic.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <QtCore/QPointF>
#include <QtCore/QStringList>
#include <QtGui/QContextMenuEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPaintEvent>

#include <algorithm>
#include <cmath>

namespace Exd::Fab {
namespace {

constexpr double kPi = 3.14159265358979323846;

[[nodiscard]] bool IsRu() {
	return Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
}

[[nodiscard]] QString DefaultItemsString() {
	return u"chat,group,channel,saved,contacts"_q;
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
	{ "settings", "\u041D\u0430\u0441\u0442\u0440\u043E\u0439\u043A\u0438", "Settings" },
};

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

[[nodiscard]] QStringList ActiveItemKeys() {
	auto raw = Exd::String(u"fab_items"_q).trimmed();
	if (raw.isEmpty()) {
		raw = DefaultItemsString();
	}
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

struct FabColors {
	QColor bg;
	QColor fg;
	QColor pillBg;
	QColor pillFg;
	QColor outline;
};

[[nodiscard]] FabColors ResolveFabColors(ColorStyle style) {
	const auto tokens = Exd::Md3::CurrentSurfaceTokens();
	FabColors out;
	out.pillBg = tokens.surfaceContainerHigh;
	out.pillFg = tokens.onSurface;
	out.outline = tokens.outlineVariant;
	switch (style) {
	case ColorStyle::PrimaryContainer:
		out.bg = tokens.primaryContainer;
		out.fg = tokens.onPrimaryContainer;
		break;
	case ColorStyle::SecondaryContainer:
		out.bg = tokens.secondaryContainer;
		out.fg = tokens.onSecondaryContainer;
		break;
	case ColorStyle::SurfaceHigh:
		out.bg = tokens.surfaceContainerHighest;
		out.fg = tokens.primary;
		break;
	case ColorStyle::Primary:
	default:
		out.bg = tokens.primary;
		out.fg = tokens.onPrimary;
		break;
	}
	return out;
}

[[nodiscard]] QString ShapeName(Shape shape, bool isRu) {
	switch (shape) {
	case Shape::Circle:
		return isRu ? u"\u041A\u0440\u0443\u0433"_q : u"Circle"_q;
	case Shape::SoftSquare:
		return isRu ? u"\u041C\u044F\u0433\u043A\u0438\u0439 \u043A\u0432\u0430\u0434\u0440\u0430\u0442"_q : u"Soft Square"_q;
	case Shape::Clover:
		return isRu ? u"\u041A\u043B\u0435\u0432\u0435\u0440 MD3 Expressive"_q : u"MD3 Expressive Clover"_q;
	case Shape::Squircle:
	default:
		return isRu ? u"\u0421\u043A\u0432\u0438\u0440\u043A\u043B (MD3)"_q : u"Squircle (MD3)"_q;
	}
}

[[nodiscard]] QString SizeName(Size size, bool isRu) {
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

[[nodiscard]] QString AlignmentName(Alignment align, bool isRu) {
	return (align == Alignment::Left)
		? (isRu ? u"\u0421\u043B\u0435\u0432\u0430"_q : u"Left"_q)
		: (isRu ? u"\u0421\u043F\u0440\u0430\u0432\u0430"_q : u"Right"_q);
}

[[nodiscard]] QString ColorStyleName(ColorStyle style, bool isRu) {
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

[[nodiscard]] QString AnimStyleName(int style, bool isRu) {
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

[[nodiscard]] QColor BlendColor(const QColor &a, const QColor &b, float64 t) {
	const auto k = std::clamp(t, 0.0, 1.0);
	return QColor::fromRgbF(
		a.redF() + (b.redF() - a.redF()) * k,
		a.greenF() + (b.greenF() - a.greenF()) * k,
		a.blueF() + (b.blueF() - a.blueF()) * k,
		a.alphaF() + (b.alphaF() - a.alphaF()) * k);
}

[[nodiscard]] anim::transition ResolveAnimTransition(int style) {
	switch (style) {
	case 1: return anim::easeOutCubic;
	case 2: return anim::easeOutQuint;
	case 0:
	default: return anim::easeOutBack;
	}
}

[[nodiscard]] crl::time ResolveAnimDurationMs(int style, int speedPct) {
	const auto base = (style == 2) ? 150.0 : ((style == 1) ? 210.0 : 250.0);
	const auto speed = std::clamp(speedPct, 50, 200);
	return static_cast<crl::time>(std::max(80.0, std::round(base * 100.0 / speed)));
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

void PaintFabButtonSurface(
		QPainter &p,
		const QRectF &rect,
		Shape shape,
		const FabColors &colors,
		bool glass,
		float64 hoverFactor,
		bool pressed) {
	// Soft MD3 elevation shadow
	const auto shadowOffsetY = pressed ? 1.5 : (3.0 + hoverFactor * 1.5);
	const auto shadowExpand = pressed ? 0.5 : (1.5 + hoverFactor * 1.0);
	const auto shadowRect = rect.adjusted(
		-shadowExpand,
		shadowOffsetY - shadowExpand * 0.5,
		shadowExpand,
		shadowOffsetY + shadowExpand * 0.5);
	const auto shadowPath = BuildShapePath(shadowRect, shape);
	p.setPen(Qt::NoPen);
	p.setBrush(QColor(0, 0, 0, pressed ? 28 : 42));
	p.drawPath(shadowPath);

	const auto path = BuildShapePath(rect, shape);
	if (glass) {
		const auto glassStyle = Exd::Md3::CurrentLiquidGlassStyle();
		p.save();
		p.setClipPath(path);
		const auto radius = (shape == Shape::Circle)
			? (rect.width() * 0.5)
			: (rect.width() * 0.28);
		Exd::Md3::PaintLiquidGlass(p, rect, radius, glassStyle);
		auto tint = colors.bg;
		tint.setAlphaF(0.32);
		p.fillRect(rect, tint);
		p.restore();
		QLinearGradient rim(rect.topLeft(), rect.bottomRight());
		rim.setColorAt(0., QColor(255, 255, 255, 130));
		rim.setColorAt(0.5, QColor(255, 255, 255, 30));
		rim.setColorAt(1., QColor(255, 255, 255, 80));
		p.setPen(QPen(rim, 1.2));
		p.setBrush(Qt::NoBrush);
		p.drawPath(path);
	} else {
		p.setPen(Qt::NoPen);
		p.setBrush(colors.bg);
		p.drawPath(path);
	}

	if (pressed || hoverFactor > 0.01) {
		auto state = colors.fg;
		state.setAlphaF(pressed ? 0.14 : (0.08 * hoverFactor));
		p.setPen(Qt::NoPen);
		p.setBrush(state);
		p.drawPath(path);
	}
}

void PaintComposeOrPlusIcon(
		QPainter &p,
		const QRectF &btnRect,
		const QColor &color,
		bool speedDial,
		float64 openProgress) {
	p.save();
	const auto center = btnRect.center();
	const auto iconSize = btnRect.width() * 0.36;
	const auto strokeW = std::max(2.0, btnRect.width() * 0.042);
	QPen pen(color, strokeW, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);

	if (speedDial) {
		p.translate(center);
		p.rotate(45.0 * openProgress);
		const auto half = iconSize * 0.5;
		p.drawLine(QPointF(-half, 0.), QPointF(half, 0.));
		p.drawLine(QPointF(0., -half), QPointF(0., half));
	} else {
		// Clean vector pencil / compose icon
		const auto s = iconSize * 0.52;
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

} // namespace

bool Enabled() {
	return Exd::Bool(u"fab_enabled"_q);
}

bool SpeedDialEnabled() {
	return Exd::Bool(u"fab_speed_dial"_q);
}

Shape CurrentShape() {
	const auto v = Exd::Int(u"fab_shape"_q);
	return static_cast<Shape>(std::clamp(v, 0, 3));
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

ColorStyle CurrentActiveColorStyle() {
	const auto v = Exd::Int(u"fab_active_color_style"_q);
	return static_cast<ColorStyle>(std::clamp(v, 0, 3));
}

int CurrentAnimStyle() {
	return std::clamp(Exd::Int(u"fab_anim_style"_q), 0, 2);
}

int CurrentAnimSpeedPercent() {
	const auto v = Exd::Int(u"fab_anim_speed"_q);
	return (v <= 0) ? 100 : std::clamp(v, 50, 200);
}

bool GlassEnabled() {
	return Exd::Bool(u"glass_enabled"_q)
		&& Exd::Bool(u"glass_fab"_q);
}

int ButtonPixelSize(Size size) {
	switch (size) {
	case Size::Compact: return style::ConvertScale(48);
	case Size::Large: return style::ConvertScale(64);
	case Size::Standard:
	default: return style::ConvertScale(56);
	}
}

QPainterPath BuildShapePath(const QRectF &rect, Shape shape) {
	QPainterPath path;
	switch (shape) {
	case Shape::Circle:
		path.addEllipse(rect);
		return path;
	case Shape::SoftSquare: {
		const auto r = std::min(rect.width(), rect.height()) * 0.22;
		path.addRoundedRect(rect, r, r);
		return path;
	}
	case Shape::Clover: {
		// Smooth 8-lobe Material 3 Expressive cookie/clover contour
		const auto cx = rect.center().x();
		const auto cy = rect.center().y();
		const auto baseR = std::min(rect.width(), rect.height()) * 0.465;
		const auto amp = baseR * 0.075;
		constexpr int kSteps = 96;
		for (int i = 0; i <= kSteps; ++i) {
			const auto theta = (2.0 * kPi * i) / kSteps;
			const auto r = baseR + amp * std::cos(8.0 * theta);
			const auto x = cx + r * std::cos(theta);
			const auto y = cy + r * std::sin(theta);
			if (i == 0) {
				path.moveTo(x, y);
			} else {
				path.lineTo(x, y);
			}
		}
		path.closeSubpath();
		return path;
	}
	case Shape::Squircle:
	default: {
		const auto r = std::min(rect.width(), rect.height()) * 0.30;
		return Exd::Md3::SquirclePath(rect, r, 0.65);
	}
	}
}

Widget::Widget(QWidget *parent, Window::SessionController *controller)
: Ui::RpWidget(parent)
, _controller(controller ? base::make_weak(controller) : base::weak_ptr<Window::SessionController>()) {
	setMouseTracking(true);
	setCursor(style::cur_pointer);
	reloadConfig();

	Exd::Config::Instance().changes() | rpl::filter([](const QString &key) {
		return key.startsWith(u"fab_"_q)
			|| key == u"glass_enabled"_q
			|| key == u"glass_fab"_q
			|| key == u"glass_opacity"_q
			|| key == u"md3_monet_palette"_q
			|| key == u"md3_monet_color"_q;
	}) | rpl::on_next([=](const QString &) {
		reloadConfig();
		relayout();
		update();
	}, lifetime());
}

Widget::~Widget() = default;

void Widget::reloadConfig() {
	const auto isRu = IsRu();
	const auto keys = ActiveItemKeys();
	_actions.clear();
	_actions.reserve(keys.size());
	for (const auto &k : keys) {
		_actions.push_back({ k, ActionLabel(k, isRu), QRect() });
	}
	const auto customTarget = Exd::String(u"fab_custom_target"_q).trimmed();
	if (!customTarget.isEmpty()) {
		auto customLabel = Exd::String(u"fab_custom_label"_q).trimmed();
		if (customLabel.isEmpty()) {
			customLabel = customTarget;
		}
		_actions.push_back({ u"custom"_q, customLabel, QRect() });
	}
	if (!SpeedDialEnabled() && _expanded) {
		_expanded = false;
		_expandAnimation.stop();
	}
}

void Widget::updateHostBounds(const QRect &scrollBounds) {
	_hostBounds = scrollBounds;
	relayout();
}

void Widget::closeSpeedDial(bool animated) {
	if (_expanded) {
		setExpanded(false, animated);
	}
}

bool Widget::isSpeedDialOpen() const {
	return _expanded;
}

void Widget::setExpanded(bool expanded, bool animated) {
	if (_expanded == expanded) {
		return;
	}
	_expanded = expanded;
	if (!_expanded) {
		_hoveredAction = -1;
		_pressedAction = -1;
	}
	if (animated) {
		const auto style = CurrentAnimStyle();
		const auto dur = ResolveAnimDurationMs(style, CurrentAnimSpeedPercent());
		_expandAnimation.start(
			[=] {
				relayout();
				update();
			},
			_expanded ? 0.0 : 1.0,
			_expanded ? 1.0 : 0.0,
			dur,
			ResolveAnimTransition(style));
	} else {
		_expandAnimation.stop();
	}
	relayout();
	update();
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

	const auto btnSize = ButtonPixelSize(CurrentSize());
	const auto margin = style::ConvertScale(16);
	const auto shadowPad = style::ConvertScale(6);
	const auto alignLeft = (CurrentAlignment() == Alignment::Left);

	const auto progress = _expandAnimation.value(_expanded ? 1.0 : 0.0);
	const auto showPills = SpeedDialEnabled() && (progress > 0.001 || _expanded);

	const auto pillH = style::ConvertScale(38);
	const auto pillGap = style::ConvertScale(8);
	const auto pillBottomGap = style::ConvertScale(12);
	const auto pillPadH = style::ConvertScale(14);
	const auto iconSlot = style::ConvertScale(20);
	const auto iconGap = style::ConvertScale(8);

	auto maxPillW = btnSize;
	std::vector<int> pillWidths;
	if (showPills) {
		pillWidths.reserve(_actions.size());
		for (const auto &action : _actions) {
			const auto textW = st::semiboldFont->width(action.label);
			const auto w = std::min(
				std::max(btnSize, pillPadH * 2 + iconSlot + iconGap + textW),
				std::max(btnSize, _hostBounds.width() - margin * 2));
			pillWidths.push_back(w);
			maxPillW = std::max(maxPillW, w);
		}
	}

	const auto pillsCount = showPills ? int(_actions.size()) : 0;
	const auto pillsStackH = (pillsCount > 0)
		? (pillsCount * pillH + (pillsCount - 1) * pillGap + pillBottomGap)
		: 0;

	const auto totalW = maxPillW + shadowPad * 2;
	const auto totalH = btnSize + pillsStackH + shadowPad * 2;

	const auto x = alignLeft
		? (_hostBounds.left() + margin - shadowPad)
		: (_hostBounds.right() - margin - totalW + shadowPad + 1);
	const auto y = _hostBounds.bottom() - margin - totalH + shadowPad + 1;

	setGeometry(x, y, totalW, totalH);

	const auto fabX = alignLeft
		? shadowPad
		: (totalW - shadowPad - btnSize);
	const auto fabY = totalH - shadowPad - btnSize;
	_fabRect = QRect(fabX, fabY, btnSize, btnSize);

	if (showPills) {
		for (int i = 0; i < pillsCount; ++i) {
			const auto w = pillWidths[i];
			const auto px = alignLeft
				? shadowPad
				: (totalW - shadowPad - w);
			const auto py = fabY - pillBottomGap - (i + 1) * pillH - i * pillGap;
			_actions[i].rect = QRect(px, py, w, pillH);
		}
	} else {
		for (auto &action : _actions) {
			action.rect = QRect();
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
	for (int i = 0; i < int(_actions.size()); ++i) {
		if (_actions[i].rect.contains(pos)) {
			return i;
		}
	}
	return -1;
}

void Widget::paintActionIcon(
		QPainter &p,
		const QRectF &r,
		const QString &key,
		const QColor &color) const {
	p.save();
	const auto cx = r.center().x();
	const auto cy = r.center().y();
	const auto s = std::min(r.width(), r.height()) * 0.42;
	QPen pen(color, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);

	if (key == u"chat"_q) {
		p.drawRoundedRect(QRectF(cx - s, cy - s * 0.85, s * 2.0, s * 1.45), 3.0, 3.0);
		p.drawLine(QPointF(cx - s * 0.45, cy + s * 0.6), QPointF(cx - s * 0.75, cy + s * 1.0));
	} else if (key == u"group"_q) {
		p.drawEllipse(QPointF(cx - s * 0.35, cy - s * 0.35), s * 0.36, s * 0.36);
		p.drawEllipse(QPointF(cx + s * 0.42, cy - s * 0.25), s * 0.28, s * 0.28);
		p.drawArc(QRectF(cx - s * 0.95, cy + s * 0.15, s * 1.2, s * 0.95), 0, 180 * 16);
		p.drawArc(QRectF(cx - s * 0.05, cy + s * 0.25, s * 0.95, s * 0.8), 0, 180 * 16);
	} else if (key == u"channel"_q) {
		QPainterPath mega;
		mega.moveTo(cx - s * 0.85, cy - s * 0.25);
		mega.lineTo(cx - s * 0.25, cy - s * 0.25);
		mega.lineTo(cx + s * 0.7, cy - s * 0.75);
		mega.lineTo(cx + s * 0.7, cy + s * 0.65);
		mega.lineTo(cx - s * 0.25, cy + s * 0.15);
		mega.lineTo(cx - s * 0.85, cy + s * 0.15);
		mega.closeSubpath();
		p.drawPath(mega);
	} else if (key == u"saved"_q) {
		QPainterPath bm;
		bm.moveTo(cx - s * 0.65, cy - s * 0.85);
		bm.lineTo(cx + s * 0.65, cy - s * 0.85);
		bm.lineTo(cx + s * 0.65, cy + s * 0.85);
		bm.lineTo(cx, cy + s * 0.35);
		bm.lineTo(cx - s * 0.65, cy + s * 0.85);
		bm.closeSubpath();
		p.drawPath(bm);
	} else if (key == u"contacts"_q) {
		p.drawEllipse(QPointF(cx - s * 0.15, cy - s * 0.35), s * 0.38, s * 0.38);
		p.drawArc(QRectF(cx - s * 0.85, cy + s * 0.2, s * 1.4, s * 0.9), 0, 180 * 16);
		p.drawLine(QPointF(cx + s * 0.6, cy - s * 0.15), QPointF(cx + s * 0.6, cy + s * 0.35));
		p.drawLine(QPointF(cx + s * 0.35, cy + s * 0.1), QPointF(cx + s * 0.85, cy + s * 0.1));
	} else if (key == u"custom"_q) {
		// Star / shortcut icon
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
		// Settings gear circle
		p.drawEllipse(QPointF(cx, cy), s * 0.35, s * 0.35);
		p.drawEllipse(QPointF(cx, cy), s * 0.78, s * 0.78);
	}
	p.restore();
}

void Widget::paintMainIcon(
		QPainter &p,
		const QRectF &btnRect,
		const QColor &color,
		float64 openProgress) const {
	PaintComposeOrPlusIcon(p, btnRect, color, SpeedDialEnabled(), openProgress);
}

void Widget::paintEvent(QPaintEvent *e) {
	QPainter p(this);
	PainterHighQualityEnabler hq(p);

	const auto openProgress = _expandAnimation.value(_expanded ? 1.0 : 0.0);
	const auto morphT = SpeedDialEnabled() ? std::clamp(openProgress, 0.0, 1.0) : 0.0;
	const auto shape = (morphT >= 0.5) ? CurrentActiveShape() : CurrentShape();
	const auto idleColors = ResolveFabColors(CurrentColorStyle());
	const auto activeColors = ResolveFabColors(CurrentActiveColorStyle());
	auto colors = idleColors;
	if (morphT > 0.001) {
		colors.bg = BlendColor(idleColors.bg, activeColors.bg, morphT);
		colors.fg = BlendColor(idleColors.fg, activeColors.fg, morphT);
	}
	const auto glass = GlassEnabled();
	const auto hoverFactor = _hoverAnimation.value(_fabHovered ? 1.0 : 0.0);

	if (SpeedDialEnabled() && openProgress > 0.005) {
		const auto count = int(_actions.size());
		const auto glassStyle = Exd::Md3::CurrentLiquidGlassStyle();
		for (int i = 0; i < count; ++i) {
			const auto &action = _actions[i];
			if (action.rect.isEmpty()) {
				continue;
			}
			const auto slideOffset = (1.0 - openProgress) * style::ConvertScale(14 + i * 6);
			const auto rect = QRectF(action.rect).translated(0., slideOffset);
			const auto radius = rect.height() * 0.5;

			p.save();
			p.setOpacity(std::clamp(openProgress * 1.15, 0.0, 1.0));

			// Subtle shadow under pill
			p.setPen(Qt::NoPen);
			p.setBrush(QColor(0, 0, 0, 34));
			p.drawRoundedRect(rect.translated(0., 2.0), radius, radius);

			if (glass) {
				Exd::Md3::PaintLiquidGlass(p, rect, radius, glassStyle);
				auto rim = QColor(255, 255, 255, 95);
				p.setPen(QPen(rim, 1.0));
				p.setBrush(Qt::NoBrush);
				p.drawRoundedRect(rect.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
			} else {
				p.setPen(QPen(colors.outline, 0.8));
				p.setBrush(colors.pillBg);
				p.drawRoundedRect(rect, radius, radius);
			}

			if (_pressedAction == i || _hoveredAction == i) {
				auto state = colors.pillFg;
				state.setAlphaF((_pressedAction == i) ? 0.14 : 0.08);
				p.setPen(Qt::NoPen);
				p.setBrush(state);
				p.drawRoundedRect(rect, radius, radius);
			}

			const auto padH = style::ConvertScale(13);
			const auto iconSize = style::ConvertScale(18);
			const auto iconRect = QRectF(
				rect.left() + padH,
				rect.center().y() - iconSize * 0.5,
				iconSize,
				iconSize);
			paintActionIcon(p, iconRect, action.key, colors.bg);

			const auto textLeft = iconRect.right() + style::ConvertScale(8);
			const auto textRect = QRectF(
				textLeft,
				rect.top(),
				std::max(1.0, rect.right() - padH - textLeft),
				rect.height());
			p.setPen(colors.pillFg);
			p.setFont(st::semiboldFont);
			p.drawText(
				textRect,
				Qt::AlignVCenter | Qt::AlignLeft,
				st::semiboldFont->elided(action.label, int(textRect.width())));

			p.restore();
		}
	}

	PaintFabButtonSurface(
		p,
		QRectF(_fabRect),
		shape,
		colors,
		glass,
		hoverFactor,
		_fabPressed);
	paintMainIcon(p, QRectF(_fabRect), colors.fg, openProgress);
}

void Widget::mouseMoveEvent(QMouseEvent *e) {
	const auto pos = e->pos();
	const auto overFab = _fabRect.contains(pos);
	const auto overAction = hitTestAction(pos);
	if (overFab != _fabHovered) {
		_fabHovered = overFab;
		_hoverAnimation.start(
			[=] { update(); },
			_fabHovered ? 0.0 : 1.0,
			_fabHovered ? 1.0 : 0.0,
			140,
			anim::easeOutCubic);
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
		_hoverAnimation.start(
			[=] { update(); },
			1.0,
			0.0,
			140,
			anim::easeOutCubic);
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
		update();
		return;
	}
	const auto actionIdx = hitTestAction(pos);
	if (actionIdx >= 0) {
		_pressedAction = actionIdx;
		update();
		return;
	}
	if (_expanded) {
		setExpanded(false, true);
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
			setExpanded(!_expanded, true);
		} else {
			triggerAction(u"chat"_q);
		}
		return;
	}
	if (wasActionPressed >= 0 && hitTestAction(pos) == wasActionPressed) {
		const auto key = _actions[wasActionPressed].key;
		setExpanded(false, true);
		triggerAction(key);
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
	if (e->key() == Qt::Key_Escape && _expanded) {
		setExpanded(false, true);
		e->accept();
		return;
	}
	Ui::RpWidget::keyPressEvent(e);
}

void Widget::triggerAction(const QString &key) {
	const auto controller = _controller.get();
	if (!controller) {
		return;
	}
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
	} else if (key == u"settings"_q) {
		controller->showSettings();
	} else if (key == u"custom"_q) {
		const auto url = NormalizeCustomUrl(Exd::String(u"fab_custom_target"_q));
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

		const auto content = box->verticalLayout();

		// Interactive live preview card (click to toggle idle/expanded state)
		const auto previewOpen = box->lifetime().make_state<bool>(false);
		const auto preview = content->add(
			object_ptr<Ui::AbstractButton>(content),
			style::margins(style::ConvertScale(16), style::ConvertScale(8), style::ConvertScale(16), style::ConvertScale(8)));
		preview->resize(preview->width(), style::ConvertScale(116));
		preview->setClickedCallback([=] {
			*previewOpen = !(*previewOpen);
			preview->update();
		});
		preview->paintRequest() | rpl::on_next([=] {
			auto p = QPainter(preview);
			PainterHighQualityEnabler hq(p);
			const auto tokens = Exd::Md3::CurrentSurfaceTokens();
			const auto r = QRectF(preview->rect()).adjusted(0.5, 0.5, -0.5, -0.5);
			p.setPen(QPen(tokens.outlineVariant, 1.0));
			p.setBrush(tokens.surfaceContainerLow);
			p.drawRoundedRect(r, 16.0, 16.0);

			// Mock chat list lines
			p.setPen(Qt::NoPen);
			auto lineColor = tokens.onSurface;
			lineColor.setAlphaF(0.08);
			p.setBrush(lineColor);
			for (int row = 0; row < 3; ++row) {
				const auto ry = r.top() + style::ConvertScale(16 + row * 30);
				p.drawEllipse(QRectF(r.left() + style::ConvertScale(16), ry, style::ConvertScale(20), style::ConvertScale(20)));
				p.drawRoundedRect(QRectF(r.left() + style::ConvertScale(46), ry + style::ConvertScale(4), style::ConvertScale(110 + (row % 2) * 40), style::ConvertScale(10)), 5.0, 5.0);
			}

			const auto enabled = Enabled();
			const auto expanded = *previewOpen && SpeedDialEnabled();
			const auto btnSize = ButtonPixelSize(CurrentSize());
			const auto margin = style::ConvertScale(16);
			const auto alignLeft = (CurrentAlignment() == Alignment::Left);
			const auto bx = alignLeft ? (r.left() + margin) : (r.right() - margin - btnSize);
			const auto by = r.bottom() - margin - btnSize;
			const auto btnRect = QRectF(bx, by, btnSize, btnSize);

			p.save();
			if (!enabled) {
				p.setOpacity(0.32);
			}
			const auto curShape = expanded ? CurrentActiveShape() : CurrentShape();
			const auto colors = ResolveFabColors(expanded ? CurrentActiveColorStyle() : CurrentColorStyle());
			PaintFabButtonSurface(p, btnRect, curShape, colors, GlassEnabled(), 0.0, false);
			PaintComposeOrPlusIcon(p, btnRect, colors.fg, SpeedDialEnabled(), expanded ? 1.0 : 0.0);
			p.restore();

			// State hint label
			p.setPen(tokens.onSurfaceVariant);
			p.setFont(st::normalFont);
			const auto hint = expanded
				? (isRu ? u"\u0420\u0430\u0441\u043A\u0440\u044B\u0442\u043E (\u043D\u0430\u0436\u043C\u0438\u0442\u0435 \u0434\u043B\u044F \u0441\u043C\u0435\u043D\u044B)"_q : u"Expanded (click to toggle)"_q)
				: (isRu ? u"\u041E\u0431\u044B\u0447\u043D\u044B\u0439 \u0432\u0438\u0434 (\u043D\u0430\u0436\u043C\u0438\u0442\u0435 \u0434\u043B\u044F \u0441\u043C\u0435\u043D\u044B)"_q : u"Idle state (click to toggle)"_q);
			p.drawText(
				QRectF(r.left() + style::ConvertScale(16), r.bottom() - style::ConvertScale(24), r.width() - style::ConvertScale(32), style::ConvertScale(18)),
				alignLeft ? (Qt::AlignRight | Qt::AlignVCenter) : (Qt::AlignLeft | Qt::AlignVCenter),
				hint);
		}, preview->lifetime());

		Exd::Config::Instance().changes() | rpl::filter([](const QString &key) {
			return key.startsWith(u"fab_"_q)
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
			rpl::single(isRu ? u"\u0424\u043E\u0440\u043C\u0430 \u043A\u043D\u043E\u043F\u043A\u0438"_q : u"Button Shape"_q),
			Exd::Config::Instance().intChanges(u"fab_shape"_q) | rpl::map([=](int v) {
				return ShapeName(static_cast<Shape>(std::clamp(v, 0, 3)), isRu);
			}),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			const auto next = (static_cast<int>(CurrentShape()) + 1) % 4;
			Exd::Config::Instance().setInt(u"fab_shape"_q, next);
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
			rpl::single(isRu ? u"\u0424\u043E\u0440\u043C\u0430 \u0432 \u0440\u0430\u0441\u043A\u0440\u044B\u0442\u043E\u043C \u0432\u0438\u0434\u0435"_q : u"Expanded Shape"_q),
			Exd::Config::Instance().intChanges(u"fab_active_shape"_q) | rpl::map([=](int v) {
				return ShapeName(static_cast<Shape>(std::clamp(v, 0, 3)), isRu);
			}),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			const auto next = (static_cast<int>(CurrentActiveShape()) + 1) % 4;
			Exd::Config::Instance().setInt(u"fab_active_shape"_q, next);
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
			rpl::single(isRu ? u"\u0421\u0432\u043E\u0439 \u043F\u0443\u043D\u043A\u0442 (\u0441\u0441\u044B\u043B\u043A\u0430 / @username)"_q : u"Custom Action (Link / @username)"_q),
			Exd::Config::Instance().stringChanges(u"fab_custom_target"_q) | rpl::map([=](const QString &val) {
				const auto trimmed = val.trimmed();
				return trimmed.isEmpty()
					? (isRu ? u"\u041D\u0435 \u0437\u0430\u0434\u0430\u043D"_q : u"Not set"_q)
					: trimmed;
			}),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			controller->show(Box([=](not_null<Ui::GenericBox*> editBox) {
				editBox->setTitle(rpl::single(
					isRu ? u"\u0421\u0432\u043E\u0439 \u043F\u0443\u043D\u043A\u0442 Speed Dial"_q : u"Custom Speed Dial Action"_q));
				const auto layout = editBox->verticalLayout();
				const auto labelField = layout->add(
					object_ptr<Ui::InputField>(
						layout,
						st::defaultInputField,
						rpl::single(isRu ? u"\u041D\u0430\u0437\u0432\u0430\u043D\u0438\u0435"_q : u"Title"_q),
						Exd::String(u"fab_custom_label"_q)),
					st::boxRowPadding);
				const auto targetField = layout->add(
					object_ptr<Ui::InputField>(
						layout,
						st::defaultInputField,
						rpl::single(isRu ? u"@username \u0438\u043B\u0438 \u0441\u0441\u044B\u043B\u043A\u0430 (t.me/... / tg://...)"_q : u"@username or link (t.me/... / tg://...)"_q),
						Exd::String(u"fab_custom_target"_q)),
					st::boxRowPadding);
				editBox->addLeftButton(rpl::single(isRu ? u"\u041E\u0447\u0438\u0441\u0442\u0438\u0442\u044C"_q : u"Clear"_q), [=] {
					Exd::Config::Instance().setString(u"fab_custom_label"_q, QString());
					Exd::Config::Instance().setString(u"fab_custom_target"_q, QString());
					editBox->closeBox();
				});
				editBox->addButton(tr::lng_settings_save(), [=] {
					Exd::Config::Instance().setString(u"fab_custom_label"_q, labelField->getLastText().trimmed());
					Exd::Config::Instance().setString(u"fab_custom_target"_q, targetField->getLastText().trimmed());
					editBox->closeBox();
				});
				editBox->addButton(tr::lng_cancel(), [=] { editBox->closeBox(); });
			}));
		});

		Ui::AddSkip(content);
		box->addLeftButton(rpl::single(isRu ? u"\u0421\u0431\u0440\u043E\u0441\u0438\u0442\u044C"_q : u"Reset"_q), [=] {
			auto &cfg = Exd::Config::Instance();
			cfg.setBool(u"fab_enabled"_q, true);
			cfg.setBool(u"fab_speed_dial"_q, true);
			cfg.setInt(u"fab_shape"_q, 0);
			cfg.setInt(u"fab_size"_q, 1);
			cfg.setInt(u"fab_alignment"_q, 1);
			cfg.setInt(u"fab_color_style"_q, 0);
			cfg.setString(u"fab_items"_q, DefaultItemsString());
			cfg.setBool(u"glass_fab"_q, true);
			cfg.setInt(u"fab_active_shape"_q, 1);
			cfg.setInt(u"fab_active_color_style"_q, 1);
			cfg.setInt(u"fab_anim_style"_q, 0);
			cfg.setInt(u"fab_anim_speed"_q, 100);
			cfg.setString(u"fab_custom_label"_q, QString());
			cfg.setString(u"fab_custom_target"_q, QString());
			box->closeBox();
			ShowSettingsBox(controller);
		});
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace Exd::Fab
