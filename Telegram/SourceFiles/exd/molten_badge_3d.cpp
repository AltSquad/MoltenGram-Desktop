/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "exd/molten_badge_3d.h"

#include "lang/lang_keys.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "exd/exd_md3.h"
#include "ui/abstract_button.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <QtGui/QLinearGradient>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QRadialGradient>

#include <algorithm>
#include <cmath>

namespace Exd::Badge3D {
namespace {

constexpr auto kPi = 3.14159265358979323846;

[[nodiscard]] bool IsRuLocale() {
	return Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
}

} // namespace

Widget::Widget(QWidget *parent, int badgeNumber, const QColor &accentColor)
: Ui::RpWidget(parent)
, _badgeNumber(badgeNumber)
, _accentColor(accentColor)
, _timer([=] { tick(); }) {
	setMinimumSize(220, 180);
	setCursor(Qt::OpenHandCursor);
	_timer.callEach(16);
}

void Widget::setBadgeNumber(int number) {
	_badgeNumber = number;
	update();
}

void Widget::tick() {
	if (!_dragging) {
		_angleY += _velocityY;
		// Smooth damping toward gentle idle spin
		_velocityY = _velocityY * 0.96 + 0.012 * 0.04;
		_angleX *= 0.92;
		if (_angleY > 2.0 * kPi) {
			_angleY -= 2.0 * kPi;
		} else if (_angleY < 0.0) {
			_angleY += 2.0 * kPi;
		}
		update();
	}
}

void Widget::mousePressEvent(QMouseEvent *e) {
	if (e->button() == Qt::LeftButton) {
		_dragging = true;
		_lastPos = e->pos();
		_velocityY = 0.0;
		setCursor(Qt::ClosedHandCursor);
	}
}

void Widget::mouseMoveEvent(QMouseEvent *e) {
	if (!_dragging) {
		return;
	}
	const auto delta = e->pos() - _lastPos;
	_lastPos = e->pos();
	const auto dy = delta.x() * 0.018;
	_angleY += dy;
	_angleX = std::clamp(_angleX + delta.y() * 0.01, -0.45, 0.45);
	_velocityY = dy;
	update();
}

void Widget::mouseReleaseEvent(QMouseEvent *e) {
	if (e->button() == Qt::LeftButton) {
		_dragging = false;
		setCursor(Qt::OpenHandCursor);
	}
}

void Widget::paintEvent(QPaintEvent *) {
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing, true);
	p.setRenderHint(QPainter::SmoothPixmapTransform, true);

	const auto tokens = Exd::Md3::CurrentSurfaceTokens();
	const auto accent = _accentColor.isValid() ? _accentColor : tokens.primary;
	const auto onAccent = Exd::Md3::EnsureWcagAaBody(tokens.onPrimary, accent);

	const auto cx = width() * 0.5;
	const auto cy = height() * 0.5;
	const auto radius = std::min(width(), height()) * 0.36;

	// Subtle ambient glow
	QRadialGradient glow(cx, cy, radius * 1.45);
	auto glowColor = accent;
	glowColor.setAlpha(60);
	glow.setColorAt(0.0, glowColor);
	glowColor.setAlpha(0);
	glow.setColorAt(1.0, glowColor);
	p.fillRect(rect(), glow);

	const auto cosY = std::cos(_angleY);
	const auto sinY = std::sin(_angleY);
	const auto scaleX = std::max(0.06, std::abs(cosY));
	const auto isBackFace = (cosY < 0.0);
	const auto thickness = radius * 0.16 * std::abs(sinY);
	const auto edgeShift = (sinY >= 0.0 ? -1.0 : 1.0) * thickness;

	auto buildShieldPath = [&](double offsetX, double sx) {
		QPainterPath path;
		const auto rx = radius * sx;
		const auto ry = radius * (1.0 - std::abs(_angleX) * 0.15);
		const auto topY = cy - ry * 0.92;
		const auto botY = cy + ry * 0.98;
		path.moveTo(cx + offsetX, topY);
		path.cubicTo(
			cx + offsetX + rx * 0.95, topY + ry * 0.05,
			cx + offsetX + rx * 0.98, cy + ry * 0.15,
			cx + offsetX, botY);
		path.cubicTo(
			cx + offsetX - rx * 0.98, cy + ry * 0.15,
			cx + offsetX - rx * 0.95, topY + ry * 0.05,
			cx + offsetX, topY);
		path.closeSubpath();
		return path;
	};

	// Metallic 3D extruded rim
	const auto rimPath = buildShieldPath(edgeShift, scaleX);
	p.setPen(Qt::NoPen);
	p.setBrush(accent.darker(165));
	p.drawPath(rimPath);

	// Main lens face
	const auto facePath = buildShieldPath(0.0, scaleX);
	QLinearGradient grad(
		cx - radius * scaleX,
		cy - radius,
		cx + radius * scaleX,
		cy + radius);
	const auto lightBias = 0.5 + 0.5 * std::sin(_angleY + 0.6);
	grad.setColorAt(0.0, accent.lighter(int(120 + 25 * lightBias)));
	grad.setColorAt(0.45, accent);
	grad.setColorAt(1.0, accent.darker(145));
	p.setBrush(grad);
	p.setPen(QPen(accent.lighter(150), 1.5));
	p.drawPath(facePath);

	// Specular sheen stripe
	p.save();
	p.setClipPath(facePath);
	const auto sheenX = cx + sinY * radius * 0.7;
	QLinearGradient sheen(sheenX - 24, cy - radius, sheenX + 24, cy + radius);
	auto sheenZero = onAccent;
	sheenZero.setAlpha(0);
	auto sheenMid = onAccent;
	sheenMid.setAlpha(85);
	sheen.setColorAt(0.0, sheenZero);
	sheen.setColorAt(0.5, sheenMid);
	sheen.setColorAt(1.0, sheenZero);
	p.fillRect(rect(), sheen);
	p.restore();

	// Front emblem or Back-face #N engraving
	if (scaleX > 0.22) {
		p.save();
		p.translate(cx, cy);
		p.scale(scaleX, 1.0);
		if (isBackFace) {
			const auto engraved = (_badgeNumber > 0)
				? (u"#"_q + QString::number(_badgeNumber))
				: u"MOLTEN"_q;
			auto f = font();
			f.setBold(true);
			f.setPixelSize(std::max(13, int(radius * 0.34)));
			p.setFont(f);
			p.setPen(Exd::Md3::EnsureWcagAaBody(accent.darker(220), accent));
			p.drawText(QRectF(-radius, -radius * 0.3, radius * 2, radius * 0.6), Qt::AlignCenter, engraved);
			auto bevel = onAccent;
			bevel.setAlpha(70);
			p.setPen(bevel);
			p.drawText(QRectF(-radius + 1, -radius * 0.3 + 1, radius * 2, radius * 0.6), Qt::AlignCenter, engraved);
		} else {
			auto f = font();
			f.setBold(true);
			f.setPixelSize(std::max(18, int(radius * 0.52)));
			p.setFont(f);
			auto frontPen = onAccent;
			frontPen.setAlpha(235);
			p.setPen(frontPen);
			p.drawText(QRectF(-radius, -radius * 0.38, radius * 2, radius * 0.65), Qt::AlignCenter, u"M"_q);
		}
		p.restore();
	}
}

void ShowBadgeSheet(
		not_null<Window::SessionController*> controller,
		const QString &ownerName,
		int badgeNumber,
		const QString &subtitle) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		const auto pill = (badgeNumber > 0)
			? ((isRu ? u"\u0411\u0435\u0439\u0434\u0436 #"_q : u"Badge #"_q) + QString::number(badgeNumber))
			: (isRu ? u"\u0411\u0435\u0439\u0434\u0436 MoltenGram"_q : u"MoltenGram Badge"_q);
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(pill));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		const auto stageCard = Exd::Md3::AddCard(content, 8);
		stageCard->add(
			object_ptr<Widget>(stageCard, badgeNumber, QColor()),
			style::margins(style::ConvertScale(10), 0, style::ConvertScale(10), 0));

		const auto headline = ownerName.isEmpty()
			? (isRu ? u"\u041F\u043E\u0434\u0434\u0435\u0440\u0436\u043A\u0430 MoltenGram"_q : u"MoltenGram Supporter"_q)
			: (ownerName + (isRu ? u" \u043F\u043E\u0434\u0434\u0435\u0440\u0436\u0438\u0432\u0430\u0435\u0442 MoltenGram"_q : u" supports MoltenGram"_q));
		const auto desc = subtitle.isEmpty()
			? (isRu
				? u"\u041F\u043E\u043A\u0440\u0443\u0442\u0438\u0442\u0435 \u0431\u0435\u0439\u0434\u0436 \u043C\u044B\u0448\u044C\u044E, \u0447\u0442\u043E\u0431\u044B \u0443\u0432\u0438\u0434\u0435\u0442\u044C \u0433\u0440\u0430\u0432\u0438\u0440\u043E\u0432\u043A\u0443 \u043D\u0430 \u043E\u0431\u0440\u0430\u0442\u043D\u043E\u0439 \u0441\u0442\u043E\u0440\u043E\u043D\u0435."_q
				: u"Drag the badge to inspect the back-face engraving."_q)
			: subtitle;
		Exd::Md3::AddHeroHeader(
			content,
			headline,
			desc,
			&st::exdIconOther,
			(badgeNumber > 0) ? (u"#"_q + QString::number(badgeNumber)) : QString());

		Ui::AddSkip(content, style::ConvertScale(8));
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace Exd::Badge3D
