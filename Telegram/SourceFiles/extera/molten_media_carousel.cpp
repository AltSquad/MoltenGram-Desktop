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

[[nodiscard]] QRect MirrorRect(const QRect &rect, int outerWidth) {
	if (rect.isEmpty()) {
		return rect;
	}
	return style::rtlrect(
		rect.x(),
		rect.y(),
		rect.width(),
		rect.height(),
		outerWidth);
}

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
	const auto pad = float64(OuterPadding());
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
	const auto safeCount = std::max(1, itemCount);
	const auto safeActive = std::clamp(activeIndex, 0, safeCount - 1);
	return QString::number(safeActive + 1)
		+ u" / "_q
		+ QString::number(safeCount);
}

} // namespace

bool Enabled() {
	return Config::Instance().boolValue(u"md3_media_carousel"_q);
}

int OuterPadding() {
	return style::ConvertScale(4);
}

float64 ClampedCornerRadius(QSize rectSize, int cornerRadius) {
	if (rectSize.width() <= 0 || rectSize.height() <= 0 || cornerRadius <= 0) {
		return 0.;
	}
	return std::min(
		float64(cornerRadius),
		std::min(rectSize.width(), rectSize.height()) * 0.48);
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

int OptimalHeight(
		int width,
		int itemCount,
		const std::vector<QSize> &itemSizes) {
	if (width <= 0 || itemCount < 2) {
		return 0;
	}
	std::vector<float64> ratios;
	ratios.reserve(itemSizes.size());
	for (const auto &sz : itemSizes) {
		if (sz.width() > 0 && sz.height() > 0) {
			const auto r = float64(sz.height()) / float64(sz.width());
			if (std::isfinite(r) && r > 0.) {
				ratios.push_back(std::clamp(r, 0.45, 1.85));
			}
		}
	}
	if (ratios.empty()) {
		return OptimalHeight(width, itemCount);
	}
	std::sort(ratios.begin(), ratios.end());
	const auto mid = ratios.size() / 2;
	const auto medianAspect = (ratios.size() % 2 == 1)
		? ratios[mid]
		: (ratios[mid - 1] + ratios[mid]) * 0.5;

	const auto pad = OuterPadding();
	const auto innerW = std::max(1., float64(width) - pad * 2.);
	const auto heroFraction = (itemCount == 2)
		? 0.76
		: (innerW >= style::ConvertScale(520) ? 0.62 : 0.68);
	const auto approxHeroW = innerW * heroFraction;
	const auto targetH = int(std::lround(approxHeroW * medianAspect)) + pad * 2;
	const auto minH = style::ConvertScale(190);
	const auto maxH = style::ConvertScale(420);
	return std::clamp(targetH, minH, maxH);
}

Layout ComputeLayout(
		int width,
		int height,
		int itemCount,
		int activeIndex,
		int cornerRadiusOverride) {
	return ComputeLayout(
		width,
		height,
		itemCount,
		float64(std::clamp(activeIndex, 0, std::max(0, itemCount - 1))),
		cornerRadiusOverride);
}

Layout ComputeLayout(
		int width,
		int height,
		int itemCount,
		float64 scrollPosition,
		int cornerRadiusOverride) {
	Layout result;
	result.size = QSize(width, height);
	result.cornerRadius = (cornerRadiusOverride > 0)
		? cornerRadiusOverride
		: style::ConvertScale(18);
	result.itemCount = itemCount;
	result.scale = style::Scale();
	result.rtl = style::RightToLeft();
	if (width <= 0 || height <= 0 || itemCount <= 0) {
		return result;
	}
	if (!std::isfinite(scrollPosition)) {
		scrollPosition = 0.;
	}

	const auto clampedPos = std::clamp(
		scrollPosition,
		0.,
		float64(itemCount - 1));
	const auto active = std::clamp(
		int(std::lround(clampedPos)),
		0,
		itemCount - 1);
	const auto pad = OuterPadding();
	const auto gap = float64(style::ConvertScale(8));
	const auto innerW = std::max(1, width - pad * 2);
	const auto innerH = std::max(1, height - pad * 2);
	const auto top = pad;
	const auto viewport = QRect(pad, top, innerW, innerH);
	result.viewport = viewport;

	const auto lo = std::clamp(int(std::floor(clampedPos)), 0, itemCount - 1);
	const auto hi = std::clamp(lo + 1, 0, itemCount - 1);
	const auto t = std::clamp(clampedPos - float64(lo), 0., 1.);

	const auto loCards = ComputeAnchorCards(width, height, itemCount, lo);
	const auto hiCards = (hi == lo)
		? loCards
		: ComputeAnchorCards(width, height, itemCount, hi);
	if (loCards.empty() || hiCards.empty()) {
		return result;
	}

	// Keep heroWidth stable across the entire album width class so cards do not
	// re-rasterize on every animation frame between edge and middle anchors.
	const auto sampleEdge = ComputeAnchorCards(width, height, itemCount, 0);
	for (const auto &card : sampleEdge) {
		if (card.focusWeight >= 0.5) {
			result.heroWidth = std::max(
				result.heroWidth,
				int(std::lround(card.width)));
		}
	}
	if (itemCount >= 3) {
		const auto sampleMid = ComputeAnchorCards(width, height, itemCount, 1);
		for (const auto &card : sampleMid) {
			if (card.focusWeight >= 0.5) {
				result.heroWidth = std::max(
					result.heroWidth,
					int(std::lround(card.width)));
			}
		}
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

	if (result.cards.empty()) {
		return result;
	}

	auto heroRect = result.cards.front().rect;
	auto bestWeight = -1.;
	for (const auto &card : result.cards) {
		if (card.focusWeight > bestWeight
			|| (card.focusWeight == bestWeight && card.index == active)) {
			bestWeight = card.focusWeight;
			heroRect = card.rect;
		}
	}

	const auto anchoredHero = heroRect.intersected(viewport);
	const auto chromeBounds = anchoredHero.isEmpty() ? viewport : anchoredHero;
	result.heroRect = chromeBounds;

	if (itemCount < 2) {
		if (result.rtl) {
			for (auto &card : result.cards) {
				card.rect = MirrorRect(card.rect, width);
			}
			result.heroRect = MirrorRect(result.heroRect, width);
		}
		return result;
	}

	// Keep Prev / Next chevron X anchored relative to viewport edges so buttons
	// sit consistently over side peek cards across slides 0..N-1 instead of
	// jumping 41px away between edge and middle anchors on rapid clicks.
	const auto btnSize = style::ConvertScale(30);
	const auto btnMargin = style::ConvertScale(10);
	const auto hitPad = style::ConvertScale(6);
	const auto wantPrev = (active > 0);
	const auto wantNext = (active + 1 < itemCount);
	const auto minArrowW = (wantPrev && wantNext)
		? (btnSize * 2 + btnMargin * 3 + hitPad * 2)
		: (btnSize + btnMargin * 2);
	const auto btnY = viewport.y() + (viewport.height() - btnSize) / 2;
	const auto canPlaceArrows = (viewport.width() >= minArrowW)
		&& (viewport.height() >= btnSize + btnMargin * 2);
	if (canPlaceArrows) {
		const auto fullBounds = QRect(0, 0, width, height);
		if (wantPrev) {
			result.prevButtonRect = QRect(
				viewport.left() + btnMargin,
				btnY,
				btnSize,
				btnSize);
			result.prevHitRect = result.prevButtonRect
				.marginsAdded(QMargins(hitPad, hitPad, hitPad, hitPad))
				.intersected(fullBounds);
		}
		if (wantNext) {
			result.nextButtonRect = QRect(
				viewport.right() + 1 - btnMargin - btnSize,
				btnY,
				btnSize,
				btnSize);
			result.nextHitRect = result.nextButtonRect
				.marginsAdded(QMargins(hitPad, hitPad, hitPad, hitPad))
				.intersected(fullBounds);
		}
		if (!result.prevHitRect.isEmpty()
			&& !result.nextHitRect.isEmpty()
			&& result.prevHitRect.intersects(result.nextHitRect)) {
			const auto midX = (result.prevButtonRect.right()
				+ result.nextButtonRect.left()) / 2;
			result.prevHitRect.setRight(midX);
			result.nextHitRect.setLeft(midX + 1);
		}
	}

	const auto text = CounterText(active, itemCount);
	const auto pillW = std::max(
		style::ConvertScale(40),
		st::semiboldFont->width(text) + style::ConvertScale(16));
	const auto pillH = style::ConvertScale(22);
	if (chromeBounds.width() >= pillW + btnMargin * 2
		&& chromeBounds.height() >= pillH + btnMargin * 2) {
		const auto pillX = chromeBounds.right() + 1 - btnMargin - pillW;
		if (pillX >= viewport.left() && pillX + pillW <= viewport.right() + 1) {
			result.counterPillRect = QRect(
				pillX,
				chromeBounds.top() + btnMargin,
				pillW,
				pillH);
		}
	}

	if (result.rtl) {
		for (auto &card : result.cards) {
			card.rect = MirrorRect(card.rect, width);
		}
		result.heroRect = MirrorRect(result.heroRect, width);
		result.prevButtonRect = MirrorRect(result.prevButtonRect, width);
		result.prevHitRect = MirrorRect(result.prevHitRect, width);
		result.nextButtonRect = MirrorRect(result.nextButtonRect, width);
		result.nextHitRect = MirrorRect(result.nextHitRect, width);
		result.counterPillRect = MirrorRect(result.counterPillRect, width);
	}

	return result;
}

void PaintCardOverlay(
		QPainter &p,
		const CardLayout &card,
		int cornerRadius,
		bool dark,
		bool selected) {
	if (card.rect.isEmpty()) {
		return;
	}
	auto hq = PainterHighQualityEnabler(p);
	const auto radius = ClampedCornerRadius(card.rect.size(), cornerRadius);

	// Reduce dark dim over selected peek cards so selection tint stays legible.
	const auto effectiveDim = selected
		? (card.dimOpacity * 0.25)
		: card.dimOpacity;
	if (effectiveDim > 0.005) {
		QPainterPath fillPath;
		fillPath.addRoundedRect(QRectF(card.rect), radius, radius);
		auto dim = QColor(0, 0, 0);
		dim.setAlphaF(std::clamp(effectiveDim, 0., 0.6));
		p.fillPath(fillPath, dim);
	}

	// Crisp half-pixel inset MD3 card outline.
	const auto strokeW = std::max(1., style::ConvertFloatScale(1.));
	const auto half = strokeW * 0.5;
	const auto strokeRect = QRectF(card.rect).adjusted(half, half, -half, -half);
	if (strokeRect.width() > 0. && strokeRect.height() > 0.) {
		const auto strokeRadius = std::max(0., radius - half);
		QPainterPath strokePath;
		strokePath.addRoundedRect(strokeRect, strokeRadius, strokeRadius);
		p.setBrush(Qt::NoBrush);
		const auto border = selected
			? QColor(255, 255, 255, dark ? 150 : 185)
			: dark
			? QColor(255, 255, 255, card.focused ? 48 : 26)
			: QColor(0, 0, 0, card.focused ? 28 : 16);
		p.setPen(QPen(border, strokeW));
		p.drawPath(strokePath);
	}
}

void PaintChrome(
		QPainter &p,
		const Layout &layout,
		int activeIndex,
		int itemCount,
		bool dark,
		bool hovered,
		bool prevHovered,
		bool nextHovered,
		bool showArrows,
		int selectedCount) {
	if (itemCount < 2) {
		return;
	}
	const auto clampedActive = std::clamp(activeIndex, 0, itemCount - 1);
	auto hq = PainterHighQualityEnabler(p);
	const auto strokeW = std::max(1., style::ConvertFloatScale(1.));
	const auto half = strokeW * 0.5;

	// Counter pill ("1 / 5") at top-right (top-left in RTL) of focused hero card.
	if (!layout.counterPillRect.isEmpty()) {
		const auto r = QRectF(layout.counterPillRect)
			.adjusted(half, half, -half, -half);
		p.setPen(QPen(QColor(255, 255, 255, 36), strokeW));
		p.setBrush(QColor(0, 0, 0, dark ? 160 : 142));
		p.drawRoundedRect(r, r.height() * 0.5, r.height() * 0.5);

		p.setPen(Qt::white);
		p.setFont(st::semiboldFont);
		p.drawText(
			layout.counterPillRect,
			Qt::AlignCenter,
			CounterText(clampedActive, itemCount));

		// Compact selected-items badge beside counter pill when items are selected
		// (surfaces off-screen album selections without needing localized text).
		if (selectedCount > 0) {
			const auto selText = QString::number(
				std::min(selectedCount, itemCount));
			const auto checkSpace = style::ConvertScale(14);
			const auto padX = style::ConvertScale(7);
			const auto selW = checkSpace
				+ st::semiboldFont->width(selText)
				+ padX * 2;
			const auto selH = layout.counterPillRect.height();
			const auto gap = style::ConvertScale(6);
			const auto selX = layout.rtl
				? (layout.counterPillRect.right() + 1 + gap)
				: (layout.counterPillRect.left() - gap - selW);
			const auto selRect = QRect(
				selX,
				layout.counterPillRect.top(),
				selW,
				selH);
			if (layout.heroRect.isEmpty()
				|| (selRect.left() >= layout.heroRect.left() + style::ConvertScale(6)
					&& selRect.right() <= layout.heroRect.right() - style::ConvertScale(6))) {
				const auto sr = QRectF(selRect)
					.adjusted(half, half, -half, -half);
				p.setPen(QPen(QColor(255, 255, 255, 64), strokeW));
				p.setBrush(QColor(38, 132, 255, dark ? 220 : 210));
				p.drawRoundedRect(sr, sr.height() * 0.5, sr.height() * 0.5);

				// Vector checkmark icon (avoids non-ASCII literal encoding issues).
				const auto checkLeft = float64(selRect.left() + padX);
				const auto checkCy = QRectF(selRect).center().y();
				const auto unit = style::ConvertFloatScale(3.2);
				QPainterPath check;
				check.moveTo(checkLeft, checkCy);
				check.lineTo(checkLeft + unit * 0.9, checkCy + unit * 0.9);
				check.lineTo(checkLeft + unit * 2.6, checkCy - unit * 0.9);
				p.setBrush(Qt::NoBrush);
				p.setPen(QPen(
					Qt::white,
					std::max(1.2, style::ConvertFloatScale(1.6)),
					Qt::SolidLine,
					Qt::RoundCap,
					Qt::RoundJoin));
				p.drawPath(check);

				p.setPen(Qt::white);
				p.setFont(st::semiboldFont);
				p.drawText(
					QRect(
						selRect.left() + padX + checkSpace - style::ConvertScale(2),
						selRect.top(),
						selRect.width() - padX * 2 - checkSpace + style::ConvertScale(2),
						selRect.height()),
					Qt::AlignCenter,
					selText);
			}
		}
	}

	if (!showArrows) {
		return;
	}

	// Prev / Next chevron pills anchored consistently at viewport edges.
	const auto drawChevron = [&](const QRect &rect, bool pointLeft, bool active) {
		if (rect.isEmpty()) {
			return;
		}
		const auto alpha = active ? 218 : (hovered ? 168 : 118);
		const auto borderAlpha = active ? 110 : (hovered ? 56 : 32);
		const auto ellipseRect = QRectF(rect)
			.adjusted(half, half, -half, -half);
		p.setPen(QPen(QColor(255, 255, 255, borderAlpha), strokeW));
		p.setBrush(QColor(0, 0, 0, alpha));
		p.drawEllipse(ellipseRect);

		const auto center = QRectF(rect).center();
		const auto cx = center.x() + style::ConvertFloatScale(pointLeft ? -0.4 : 0.4);
		const auto cy = center.y();
		const auto arm = style::ConvertFloatScale(4.5);
		QPainterPath chevron;
		if (pointLeft) {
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
			std::max(1.2, style::ConvertFloatScale(1.9)),
			Qt::SolidLine,
			Qt::RoundCap,
			Qt::RoundJoin));
		p.drawPath(chevron);
	};

	drawChevron(layout.prevButtonRect, !layout.rtl, prevHovered);
	drawChevron(layout.nextButtonRect, layout.rtl, nextHovered);
}

} // namespace Extera::MediaCarousel
