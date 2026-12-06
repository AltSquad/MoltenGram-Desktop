/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop and exteraGram.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "extera/molten_media_carousel.h"

#include "extera/extera_config.h"
#include "ui/painter.h"
#include "ui/style/style_core.h"
#include "styles/style_basic.h"

#include <QtGui/QColor>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPen>

#include <algorithm>
#include <cmath>
#include <optional>

namespace Extera::MediaCarousel {
namespace {

struct FloatCard {
	int index = 0;
	float64 x = 0.;
	float64 width = 0.;
	float64 focusWeight = 0.;
	float64 dimOpacity = 0.;
};

[[nodiscard]] std::vector<FloatCard> ComputeAnchorCards(
		int width,
		int height,
		int itemCount,
		int activeIndex) {
	std::vector<FloatCard> cards;
	if (width <= 0 || height <= 0 || itemCount <= 0) {
		return cards;
	}

	const auto active = std::clamp(activeIndex, 0, itemCount - 1);
	const auto pad = float64(style::ConvertScale(4));
	const auto gap = float64(style::ConvertScale(8));
	const auto innerW = std::max(1., float64(width) - pad * 2.);

	if (itemCount == 1 || innerW < style::ConvertScale(160)) {
		cards.push_back({
			.index = active,
			.x = pad,
			.width = innerW,
			.focusWeight = 1.,
			.dimOpacity = 0.,
		});
		return cards;
	}

	if (itemCount == 2) {
		// TwoPhotoCarouselStrategy: balanced hero + generous peek (~76% / 24%).
		const auto avail = std::max(2., innerW - gap);
		const auto minPeek = float64(style::ConvertScale(56));
		const auto minHero = float64(style::ConvertScale(110));
		const auto peekW = (avail > minPeek + minHero)
			? std::clamp(avail * 0.24, minPeek, avail - minHero)
			: std::max(1., avail * 0.24);
		const auto heroW = std::max(1., avail - peekW);
		if (active == 0) {
			cards.push_back({ 0, pad, heroW, 1., 0. });
			cards.push_back({ 1, pad + heroW + gap, peekW, 0., 0.22 });
		} else {
			cards.push_back({ 0, pad, peekW, 0., 0.22 });
			cards.push_back({ 1, pad + peekW + gap, heroW, 1., 0. });
		}
		return cards;
	}

	// Avoid narrow squished 10% slivers on standard desktop chat widths (~300-480px);
	// show 3 cards on edges only when wide enough (e.g. wide channel posts).
	const auto wideMode = (innerW >= style::ConvertScale(520));
	const auto hasPrev = (active > 0);
	const auto hasNext = (active + 1 < itemCount);

	if (!hasPrev) {
		if (wideMode && (active + 2 < itemCount)) {
			const auto avail = std::max(3., innerW - gap * 2.);
			const auto heroW = avail * 0.62;
			const auto nextW = avail * 0.23;
			const auto next2W = std::max(1., avail - heroW - nextW);
			auto x = pad;
			cards.push_back({ active, x, heroW, 1., 0. });
			x += heroW + gap;
			cards.push_back({ active + 1, x, nextW, 0., 0.18 });
			x += nextW + gap;
			cards.push_back({ active + 2, x, next2W, 0., 0.30 });
		} else {
			const auto avail = std::max(2., innerW - gap);
			const auto minPeek = float64(style::ConvertScale(60));
			const auto minHero = float64(style::ConvertScale(130));
			const auto nextW = (avail > minPeek + minHero)
				? std::clamp(avail * 0.26, minPeek, avail - minHero)
				: std::max(1., avail * 0.26);
			const auto heroW = std::max(1., avail - nextW);
			cards.push_back({ active, pad, heroW, 1., 0. });
			cards.push_back({ active + 1, pad + heroW + gap, nextW, 0., 0.20 });
		}
	} else if (!hasNext) {
		if (wideMode && (active - 2 >= 0)) {
			const auto avail = std::max(3., innerW - gap * 2.);
			const auto heroW = avail * 0.62;
			const auto prevW = avail * 0.23;
			const auto prev2W = std::max(1., avail - heroW - prevW);
			auto x = pad;
			cards.push_back({ active - 2, x, prev2W, 0., 0.30 });
			x += prev2W + gap;
			cards.push_back({ active - 1, x, prevW, 0., 0.18 });
			x += prevW + gap;
			cards.push_back({ active, x, heroW, 1., 0. });
		} else {
			const auto avail = std::max(2., innerW - gap);
			const auto minPeek = float64(style::ConvertScale(60));
			const auto minHero = float64(style::ConvertScale(130));
			const auto prevW = (avail > minPeek + minHero)
				? std::clamp(avail * 0.26, minPeek, avail - minHero)
				: std::max(1., avail * 0.26);
			const auto heroW = std::max(1., avail - prevW);
			cards.push_back({ active - 1, pad, prevW, 0., 0.20 });
			cards.push_back({ active, pad + prevW + gap, heroW, 1., 0. });
		}
	} else {
		const auto avail = std::max(3., innerW - gap * 2.);
		const auto minSide = float64(style::ConvertScale(52));
		const auto minHero = float64(style::ConvertScale(140));
		const auto targetRatio = wideMode ? 0.17 : 0.165;
		const auto sideW = (avail > minSide * 2. + minHero)
			? std::clamp(avail * targetRatio, minSide, (avail - minHero) * 0.5)
			: std::max(1., avail * targetRatio);
		const auto heroW = std::max(1., avail - sideW * 2.);
		auto x = pad;
		cards.push_back({ active - 1, x, sideW, 0., 0.22 });
		x += sideW + gap;
		cards.push_back({ active, x, heroW, 1., 0. });
		x += heroW + gap;
		cards.push_back({ active + 1, x, sideW, 0., 0.22 });
	}
	return cards;
}

[[nodiscard]] std::optional<FloatCard> FindCard(
		const std::vector<FloatCard> &cards,
		int index) {
	for (const auto &card : cards) {
		if (card.index == index) {
			return card;
		}
	}
	return std::nullopt;
}

[[nodiscard]] QString CounterText(int activeIndex, int itemCount) {
	return QString::number(activeIndex + 1)
		+ u" / "_q
		+ QString::number(itemCount);
}

} // namespace

bool Enabled() {
	return Config::Instance().boolValue(u"md3_media_carousel"_q);
}

int OptimalHeight(int width, int itemCount) {
	if (width <= 0 || itemCount < 2) {
		return 0;
	}
	const auto minH = style::ConvertScale(190);
	const auto maxH = (width >= style::ConvertScale(520))
		? style::ConvertScale(340)
		: style::ConvertScale(290);
	const auto ratio = (itemCount == 2) ? 0.72 : 0.66;
	return std::clamp(int(std::lround(width * ratio)), minH, maxH);
}

Layout ComputeLayout(int width, int height, int itemCount, int activeIndex) {
	return ComputeLayout(
		width,
		height,
		itemCount,
		float64(std::clamp(activeIndex, 0, std::max(0, itemCount - 1))));
}

Layout ComputeLayout(
		int width,
		int height,
		int itemCount,
		float64 scrollPosition) {
	Layout result;
	result.size = QSize(width, height);
	result.cornerRadius = style::ConvertScale(20);
	if (width <= 0 || height <= 0 || itemCount <= 0) {
		return result;
	}

	const auto clampedPos = std::clamp(
		scrollPosition,
		0.,
		float64(itemCount - 1));
	const auto active = std::clamp(
		int(std::lround(clampedPos)),
		0,
		itemCount - 1);
	const auto pad = style::ConvertScale(4);
	const auto gap = float64(style::ConvertScale(8));
	const auto innerH = std::max(1, height - pad * 2);
	const auto top = pad;

	const auto lo = std::clamp(int(std::floor(clampedPos)), 0, itemCount - 1);
	const auto hi = std::clamp(lo + 1, 0, itemCount - 1);
	const auto t = clampedPos - float64(lo);

	const auto loCards = ComputeAnchorCards(width, height, itemCount, lo);
	const auto hiCards = (hi == lo)
		? loCards
		: ComputeAnchorCards(width, height, itemCount, hi);
	if (loCards.empty() || hiCards.empty()) {
		return result;
	}

	for (const auto &card : loCards) {
		if (card.focusWeight >= 0.5) {
			result.heroWidth = std::max(
				result.heroWidth,
				int(std::lround(card.width)));
		}
	}
	for (const auto &card : hiCards) {
		if (card.focusWeight >= 0.5) {
			result.heroWidth = std::max(
				result.heroWidth,
				int(std::lround(card.width)));
		}
	}

	const auto minIdx = std::min(loCards.front().index, hiCards.front().index);
	const auto maxIdx = std::max(loCards.back().index, hiCards.back().index);

	for (auto idx = minIdx; idx <= maxIdx; ++idx) {
		const auto loOpt = FindCard(loCards, idx);
		const auto hiOpt = FindCard(hiCards, idx);
		if (!loOpt && !hiOpt) {
			continue;
		}
		FloatCard a;
		FloatCard b;
		if (loOpt && hiOpt) {
			a = *loOpt;
			b = *hiOpt;
		} else if (loOpt) {
			a = *loOpt;
			const auto w = loOpt->width;
			const auto x = (idx < hiCards.front().index)
				? (hiCards.front().x - gap - w)
				: (hiCards.back().x + hiCards.back().width + gap);
			b = { idx, x, w, 0., 0.32 };
		} else {
			b = *hiOpt;
			const auto w = hiOpt->width;
			const auto x = (idx < loCards.front().index)
				? (loCards.front().x - gap - w)
				: (loCards.back().x + loCards.back().width + gap);
			a = { idx, x, w, 0., 0.32 };
		}
		const auto leftF = a.x + (b.x - a.x) * t;
		const auto rightF = (a.x + a.width)
			+ ((b.x + b.width) - (a.x + a.width)) * t;
		const auto x = int(std::lround(leftF));
		const auto right = int(std::lround(rightF));
		const auto w = std::max(1, right - x);
		const auto focusWeight = a.focusWeight + (b.focusWeight - a.focusWeight) * t;
		const auto dimOpacity = a.dimOpacity + (b.dimOpacity - a.dimOpacity) * t;
		result.cards.push_back({
			.index = idx,
			.rect = QRect(x, top, w, innerH),
			.focused = (idx == active),
			.focusWeight = focusWeight,
			.dimOpacity = dimOpacity,
		});
	}

	if (itemCount < 2 || result.cards.empty()) {
		return result;
	}

	// Anchor navigation controls and counter pill inside the focused hero card
	// so they never overlap or get clipped inside narrow adjacent peek strips.
	auto heroRect = result.cards.front().rect;
	auto bestWeight = -1.;
	for (const auto &card : result.cards) {
		if (card.focusWeight > bestWeight
			|| (card.focusWeight == bestWeight && card.index == active)) {
			bestWeight = card.focusWeight;
			heroRect = card.rect;
		}
	}

	const auto viewport = QRect(pad, top, std::max(1, width - pad * 2), innerH);
	const auto anchoredHero = heroRect.intersected(viewport);
	const auto chromeBounds = anchoredHero.isEmpty() ? viewport : anchoredHero;

	const auto btnSize = style::ConvertScale(30);
	const auto btnMargin = style::ConvertScale(10);
	const auto hitPad = style::ConvertScale(6);
	const auto btnY = chromeBounds.y() + (chromeBounds.height() - btnSize) / 2;
	if (active > 0 && chromeBounds.width() >= btnSize + btnMargin * 2) {
		result.prevButtonRect = QRect(
			chromeBounds.left() + btnMargin,
			btnY,
			btnSize,
			btnSize);
		result.prevHitRect = result.prevButtonRect
			.marginsAdded(QMargins(hitPad, hitPad, hitPad, hitPad))
			.intersected(QRect(0, 0, width, height));
	}
	if (active + 1 < itemCount
		&& chromeBounds.width() >= btnSize + btnMargin * 2) {
		result.nextButtonRect = QRect(
			chromeBounds.right() + 1 - btnMargin - btnSize,
			btnY,
			btnSize,
			btnSize);
		result.nextHitRect = result.nextButtonRect
			.marginsAdded(QMargins(hitPad, hitPad, hitPad, hitPad))
			.intersected(QRect(0, 0, width, height));
	}

	const auto text = CounterText(active, itemCount);
	const auto pillW = std::max(
		style::ConvertScale(40),
		st::semiboldFont->width(text) + style::ConvertScale(16));
	const auto pillH = style::ConvertScale(22);
	const auto pillX = std::max(
		chromeBounds.left() + btnMargin,
		chromeBounds.right() + 1 - btnMargin - pillW);
	if (pillX + pillW <= width - pad) {
		result.counterPillRect = QRect(
			pillX,
			chromeBounds.top() + btnMargin,
			std::min(pillW, std::max(1, chromeBounds.width() - btnMargin * 2)),
			pillH);
	}

	return result;
}

void PaintCardOverlay(
		QPainter &p,
		const CardLayout &card,
		int cornerRadius,
		bool dark) {
	if (card.rect.isEmpty()) {
		return;
	}
	auto hq = PainterHighQualityEnabler(p);
	const auto radius = std::min(
		float64(cornerRadius),
		std::min(card.rect.width(), card.rect.height()) * 0.48);
	QPainterPath path;
	path.addRoundedRect(QRectF(card.rect), radius, radius);

	if (card.dimOpacity > 0.005) {
		auto dim = QColor(0, 0, 0);
		dim.setAlphaF(std::clamp(card.dimOpacity, 0., 0.6));
		p.fillPath(path, dim);
	}

	// Subtle MD3 card outline.
	p.setBrush(Qt::NoBrush);
	auto border = dark
		? QColor(255, 255, 255, card.focused ? 48 : 26)
		: QColor(0, 0, 0, card.focused ? 28 : 16);
	p.setPen(QPen(border, style::ConvertScale(1.)));
	p.drawPath(path);
}

void PaintChrome(
		QPainter &p,
		const Layout &layout,
		int activeIndex,
		int itemCount,
		bool dark,
		bool hovered,
		bool prevHovered,
		bool nextHovered) {
	if (itemCount < 2) {
		return;
	}
	auto hq = PainterHighQualityEnabler(p);

	// Counter pill ("1 / 5") at top-right of focused hero card.
	if (!layout.counterPillRect.isEmpty()) {
		const auto r = QRectF(layout.counterPillRect);
		p.setPen(QPen(
			QColor(255, 255, 255, 36),
			style::ConvertScale(1.)));
		p.setBrush(QColor(0, 0, 0, dark ? 160 : 142));
		p.drawRoundedRect(r, r.height() * 0.5, r.height() * 0.5);

		p.setPen(Qt::white);
		p.setFont(st::semiboldFont);
		p.drawText(
			layout.counterPillRect,
			Qt::AlignCenter,
			CounterText(activeIndex, itemCount));
	}

	// Prev / Next chevron pills anchored inside hero card edges.
	const auto drawChevron = [&](const QRect &rect, bool left, bool active) {
		if (rect.isEmpty()) {
			return;
		}
		const auto alpha = active ? 218 : (hovered ? 168 : 118);
		const auto borderAlpha = active ? 110 : (hovered ? 56 : 32);
		p.setPen(QPen(
			QColor(255, 255, 255, borderAlpha),
			style::ConvertScale(1.)));
		p.setBrush(QColor(0, 0, 0, alpha));
		p.drawEllipse(QRectF(rect));

		const auto cx = rect.center().x() + (left ? -0.5 : 0.5);
		const auto cy = float64(rect.center().y());
		const auto arm = style::ConvertScale(4.5);
		QPainterPath chevron;
		if (left) {
			chevron.moveTo(cx + arm * 0.5, cy - arm);
			chevron.lineTo(cx - arm * 0.6, cy);
			chevron.lineTo(cx + arm * 0.5, cy + arm);
		} else {
			chevron.moveTo(cx - arm * 0.5, cy - arm);
			chevron.lineTo(cx + arm * 0.6, cy);
			chevron.lineTo(cx - arm * 0.5, cy + arm);
		}
		p.setBrush(Qt::NoBrush);
		p.setPen(QPen(
			Qt::white,
			style::ConvertScale(1.9),
			Qt::SolidLine,
			Qt::RoundCap,
			Qt::RoundJoin));
		p.drawPath(chevron);
	};

	drawChevron(layout.prevButtonRect, true, prevHovered);
	drawChevron(layout.nextButtonRect, false, nextHovered);
}

} // namespace Extera::MediaCarousel
