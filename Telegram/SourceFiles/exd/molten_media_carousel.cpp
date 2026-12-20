/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "exd/molten_media_carousel.h"

#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "ui/painter.h"
#include "ui/style/style_core.h"
#include "styles/style_basic.h"

#include <QtGui/QColor>
#include <QtGui/QLinearGradient>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPen>

#include <algorithm>
#include <cmath>
#include <optional>

namespace Exd::MediaCarousel {
namespace {

constexpr float64 kCyclicDecay = 0.569;
constexpr float64 kSpringStiffness = 285.0;
constexpr float64 kSpringDampingRatio = 0.82;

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

[[nodiscard]] int VisibleCardCount(float64 innerW, int itemCount) {
	if (itemCount <= 1 || innerW < float64(style::ConvertScale(160))) {
		return std::min(1, std::max(0, itemCount));
	}
	const auto maxVisible = (innerW < float64(style::ConvertScale(450))) ? 4 : 6;
	return std::min(itemCount, maxVisible);
}

[[nodiscard]] int ResolveWindowStart(
		int activeIndex,
		int itemCount,
		int visibleCount,
		int prevWindowStart) {
	if (visibleCount <= 0 || itemCount <= visibleCount) {
		return 0;
	}
	const auto maxStart = itemCount - visibleCount;
	auto start = std::clamp(prevWindowStart, 0, maxStart);
	if (activeIndex < start) {
		start = activeIndex;
	} else if (activeIndex >= start + visibleCount) {
		start = activeIndex - visibleCount + 1;
	}
	return std::clamp(start, 0, maxStart);
}

struct TargetDistribution {
	int windowStart = 0;
	int visibleCount = 0;
	float64 availWidth = 0.;
	float64 minCardWidth = 0.;
	std::vector<int> indices;
	std::vector<float64> widths;
};

[[nodiscard]] TargetDistribution ComputeTargetDistribution(
		int width,
		int itemCount,
		int activeIndex,
		int prevWindowStart) {
	TargetDistribution out;
	if (width <= 0 || itemCount <= 0) {
		return out;
	}
	const auto pad = float64(OuterPadding());
	const auto gap = float64(CardGap());
	const auto innerW = std::max(1.0, float64(width) - pad * 2.0);
	const auto active = std::clamp(activeIndex, 0, itemCount - 1);

	const auto n = VisibleCardCount(innerW, itemCount);
	out.visibleCount = n;
	out.windowStart = ResolveWindowStart(active, itemCount, n, prevWindowStart);
	out.availWidth = std::max(1.0, innerW - float64(std::max(0, n - 1)) * gap);
	out.minCardWidth = std::min(
		float64(style::ConvertScale(27)),
		out.availWidth / float64(std::max(1, n)));

	out.indices.resize(n);
	out.widths.resize(n);
	if (n == 1) {
		out.indices[0] = active;
		out.widths[0] = out.availWidth;
		return out;
	}

	const auto activeSlot = std::clamp(active - out.windowStart, 0, n - 1);
	float64 weightSum = 0.0;
	for (int j = 0; j < n; ++j) {
		weightSum += std::pow(kCyclicDecay, j);
	}
	const auto distributable = std::max(0.0, out.availWidth - float64(n) * out.minCardWidth);
	for (int slot = 0; slot < n; ++slot) {
		out.indices[slot] = out.windowStart + slot;
		const auto k = (slot - activeSlot + n) % n;
		out.widths[slot] = out.minCardWidth
			+ distributable * (std::pow(kCyclicDecay, k) / std::max(1e-6, weightSum));
	}
	return out;
}

void NormalizeSlotWidths(
		std::vector<float64> &widths,
		float64 availWidth,
		float64 minWidthFloor) {
	if (widths.empty() || availWidth <= 0.0) {
		return;
	}
	const auto n = int(widths.size());
	const auto floorW = std::min(minWidthFloor, availWidth / float64(n));
	float64 sum = 0.0;
	for (auto &w : widths) {
		w = std::max(floorW, w);
		sum += w;
	}
	if (sum > 0.0 && std::abs(sum - availWidth) > 1e-4) {
		const auto scale = availWidth / sum;
		for (auto &w : widths) {
			w *= scale;
		}
	}
}

[[nodiscard]] QString CounterText(int activeIndex, int itemCount) {
	const auto safeCount = std::max(1, itemCount);
	const auto safeActive = std::clamp(activeIndex, 0, safeCount - 1);
	return QString::number(safeActive + 1)
		+ u" / "_q
		+ QString::number(safeCount);
}

[[nodiscard]] Layout BuildLayoutFromSlots(
		int width,
		int height,
		int itemCount,
		int activeIndex,
		const std::vector<int> &slotIndices,
		const std::vector<float64> &slotWidths,
		int cornerRadiusOverride) {
	Layout result;
	result.size = QSize(width, height);
	result.cornerRadius = (cornerRadiusOverride > 0)
		? cornerRadiusOverride
		: style::ConvertScale(24);
	result.itemCount = itemCount;
	result.scale = style::Scale();
	result.rtl = style::RightToLeft();
	if (width <= 0 || height <= 0 || itemCount <= 0 || slotIndices.empty()) {
		return result;
	}

	const auto pad = OuterPadding();
	const auto gap = CardGap();
	const auto innerW = std::max(1, width - pad * 2);
	const auto innerH = std::max(1, height - pad * 2);
	const auto viewport = QRect(pad, pad, innerW, innerH);
	result.viewport = viewport;

	const auto n = int(std::min(slotIndices.size(), slotWidths.size()));
	const auto active = std::clamp(activeIndex, 0, itemCount - 1);
	const auto avail = std::max(1.0, float64(innerW) - float64(std::max(0, n - 1)) * float64(gap));

	// Compute stable steady-state hero width for center-crop aspect-fill (do NOT include
	// overshooting slotWidths so +1..3px spring overshoot never invalidates pixmap caches).
	// Apply the exact same integer-sum reconciliation used for intWidths below so the
	// settled focused card.rect.width() equals result.heroWidth with 0px rounding drift.
	const auto targetIntAvail = std::max(n, innerW - std::max(0, n - 1) * gap);
	const auto steady = ComputeTargetDistribution(width, itemCount, active, 0);
	float64 heroSteadyW = 0.0;
	float64 secondSteadyW = 0.0;
	const auto steadyCount = int(steady.widths.size());
	int steadySumInt = 0;
	int steadyWidestSlot = 0;
	for (int s = 0; s < steadyCount; ++s) {
		const auto w = steady.widths[s];
		steadySumInt += std::max(1, int(std::lround(w)));
		if (w > heroSteadyW) {
			secondSteadyW = heroSteadyW;
			heroSteadyW = w;
			steadyWidestSlot = s;
		} else if (w > secondSteadyW) {
			secondSteadyW = w;
		}
	}
	if (steadyCount > 0) {
		const auto steadyTargetIntAvail = std::max(
			steadyCount,
			innerW - std::max(0, steadyCount - 1) * gap);
		const auto steadyDiff = steadyTargetIntAvail - steadySumInt;
		result.heroWidth = std::max(
			1,
			int(std::lround(steady.widths[steadyWidestSlot])) + steadyDiff);
	}
	const auto heroRatio = heroSteadyW / avail;
	const auto mediumRatio = secondSteadyW / avail;
	const auto fadeStart = std::max(0.24, mediumRatio + 0.01);
	const auto fadeEnd = std::max(fadeStart + 0.06, heroRatio - 0.02);

	// Quantize widths to exact integer pixels while guaranteeing constant strip width
	std::vector<int> intWidths(n, 1);
	int sumInt = 0;
	int widestSlot = 0;
	float64 maxW = -1.0;
	for (int s = 0; s < n; ++s) {
		intWidths[s] = std::max(1, int(std::lround(slotWidths[s])));
		sumInt += intWidths[s];
		if (slotWidths[s] > maxW) {
			maxW = slotWidths[s];
			widestSlot = s;
		}
	}
	const auto diff = targetIntAvail - sumInt;
	if (diff != 0 && widestSlot >= 0 && widestSlot < n) {
		intWidths[widestSlot] = std::max(1, intWidths[widestSlot] + diff);
	}

	const auto maxCardW = std::max(1.0, maxW);
	auto curX = pad;
	for (int s = 0; s < n; ++s) {
		const auto idx = std::clamp(slotIndices[s], 0, itemCount - 1);
		const auto w = intWidths[s];
		const auto ratio = float64(w) / avail;
		const auto focusWeight = std::clamp(float64(w) / maxCardW, 0.0, 1.0);
		// Adaptive width-driven overlay threshold: matches Rec 2 [0.245, 0.376] for N=6
		// while keeping unfocused Medium cards clean for N=2..5.
		const auto overlayOpacity = (n == 1)
			? 1.0
			: std::clamp((ratio - fadeStart) / (fadeEnd - fadeStart), 0.0, 1.0);
		const auto dimOpacity = (idx == active)
			? 0.0
			: std::clamp((1.0 - focusWeight) * 0.22, 0.0, 0.20);
		result.cards.push_back({
			.index = idx,
			.rect = QRect(curX, pad, w, innerH),
			.focused = (idx == active),
			.focusWeight = focusWeight,
			.dimOpacity = dimOpacity,
			.overlayOpacity = overlayOpacity,
		});
		curX += w + gap;
	}

	// Resolve heroRect
	auto heroRect = result.cards.front().rect;
	auto bestW = -1;
	for (const auto &card : result.cards) {
		if (card.focused || card.rect.width() > bestW) {
			bestW = card.rect.width();
			heroRect = card.rect;
			if (card.focused) {
				break;
			}
		}
	}
	const auto anchoredHero = heroRect.intersected(viewport);
	result.heroRect = anchoredHero.isEmpty() ? viewport : anchoredHero;

	if (itemCount < 2) {
		if (result.rtl) {
			for (auto &card : result.cards) {
				card.rect = MirrorRect(card.rect, width);
			}
			result.heroRect = MirrorRect(result.heroRect, width);
		}
		return result;
	}

	// Prev / Next chevron controls anchored cleanly at viewport edges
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
	const auto &chromeBounds = result.heroRect;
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

} // namespace

bool Enabled() {
	return Config::Instance().boolValue(u"md3_media_carousel"_q);
}

ScrollMode CurrentScrollMode() {
	const auto raw = Config::Instance().intValue(u"carousel_scroll_mode"_q);
	return static_cast<ScrollMode>(std::clamp(
		raw,
		int(ScrollMode::Wheel),
		int(ScrollMode::Hover)));
}

int HoverTargetIndex(
		const Layout &layout,
		int x,
		int itemCount) {
	if (itemCount <= 1 || layout.viewport.width() <= 0) {
		return 0;
	}
	const auto stripLeft = float64(layout.viewport.left());
	const auto stripWidth = float64(layout.viewport.width());
	auto ratio = std::clamp((float64(x) - stripLeft) / stripWidth, 0.0, 1.0);
	if (layout.rtl) {
		ratio = 1.0 - ratio;
	}
	return std::clamp(int(ratio * float64(itemCount)), 0, itemCount - 1);
}

int OuterPadding() {
	return style::ConvertScale(4);
}

int CardGap() {
	return style::ConvertScale(7);
}

float64 ClampedCornerRadius(QSize rectSize, int cornerRadius) {
	if (rectSize.width() <= 0 || rectSize.height() <= 0 || cornerRadius <= 0) {
		return 0.;
	}
	// Exact Rec 2 clamping: r = min(24px, w/2) forms smooth vertical pills on narrow cards
	return std::min(
		float64(cornerRadius),
		std::min(rectSize.width(), rectSize.height()) * 0.5);
}

int OptimalHeight(int width, int itemCount) {
	if (width <= 0 || itemCount < 2) {
		return 0;
	}
	// Target 230px scaled card height (responsive range 200-260px respecting bubble width)
	const auto defaultH = style::ConvertScale(230) + OuterPadding() * 2;
	const auto minH = style::ConvertScale(200);
	const auto maxH = style::ConvertScale(260);
	return std::clamp(defaultH, minH, maxH);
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
				ratios.push_back(std::clamp(r, 0.50, 1.65));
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

	const auto dist = ComputeTargetDistribution(width, itemCount, 0, 0);
	const auto approxHeroW = dist.widths.empty()
		? float64(width) * 0.55
		: dist.widths.front();
	const auto aspectDriven = int(std::lround(approxHeroW * medianAspect)) + OuterPadding() * 2;
	const auto rec2Base = style::ConvertScale(230) + OuterPadding() * 2;
	// Blend toward Rec 2's 230px card height while respecting tall/wide photo ratios
	const auto targetH = int(std::lround(rec2Base * 0.65 + float64(aspectDriven) * 0.35));
	const auto minH = style::ConvertScale(200);
	const auto maxH = style::ConvertScale(280);
	return std::clamp(targetH, minH, maxH);
}

void SyncStateImmediate(
		State &state,
		int width,
		int itemCount) {
	if (width <= 0 || itemCount <= 0) {
		state.slotItemIndices.clear();
		state.slotWidths.clear();
		state.slotVelocities.clear();
		state.lastWidth = width;
		state.lastItemCount = itemCount;
		return;
	}
	state.activeIndex = std::clamp(state.activeIndex, 0, itemCount - 1);
	const auto dist = ComputeTargetDistribution(
		width,
		itemCount,
		state.activeIndex,
		state.windowStart);
	state.windowStart = dist.windowStart;
	state.slotItemIndices = dist.indices;
	state.slotWidths = dist.widths;
	state.slotVelocities.assign(dist.widths.size(), 0.0);
	state.lastWidth = width;
	state.lastItemCount = itemCount;
	state.lastTick = 0;
}

bool StepSpring(
		State &state,
		int width,
		int itemCount,
		crl::time now) {
	if (width <= 0 || itemCount <= 0) {
		return false;
	}
	state.activeIndex = std::clamp(state.activeIndex, 0, itemCount - 1);
	const auto dist = ComputeTargetDistribution(
		width,
		itemCount,
		state.activeIndex,
		state.windowStart);
	state.windowStart = dist.windowStart;

	const auto n = dist.visibleCount;
	if (n <= 0) {
		return false;
	}

	const bool resized = (state.lastWidth != width || state.lastItemCount != itemCount);
	const bool slotsChanged = (state.slotItemIndices != dist.indices)
		|| (int(state.slotWidths.size()) != n)
		|| (int(state.slotVelocities.size()) != n);

	if (state.slotWidths.empty() || resized) {
		state.slotItemIndices = dist.indices;
		state.slotWidths = dist.widths;
		state.slotVelocities.assign(n, 0.0);
		state.lastWidth = width;
		state.lastItemCount = itemCount;
		state.lastTick = now;
		return false;
	}

	if (slotsChanged) {
		std::vector<float64> remappedW(n, dist.minCardWidth);
		std::vector<float64> remappedV(n, 0.0);
		for (int s = 0; s < n; ++s) {
			const auto itemIdx = dist.indices[s];
			for (int oldS = 0; oldS < int(state.slotItemIndices.size()); ++oldS) {
				if (state.slotItemIndices[oldS] == itemIdx
					&& oldS < int(state.slotWidths.size())) {
					remappedW[s] = state.slotWidths[oldS];
					if (oldS < int(state.slotVelocities.size())) {
						remappedV[s] = state.slotVelocities[oldS];
					}
					break;
				}
			}
		}
		NormalizeSlotWidths(remappedW, dist.availWidth, dist.minCardWidth * 0.85);
		state.slotItemIndices = dist.indices;
		state.slotWidths = std::move(remappedW);
		state.slotVelocities = std::move(remappedV);
	}

	const auto rawDt = (state.lastTick > 0 && now > state.lastTick)
		? double(now - state.lastTick) / 1000.0
		: (1.0 / 60.0);
	state.lastTick = now;
	const auto dt = std::clamp(rawDt, 0.001, 0.032);
	const auto damping = 2.0 * kSpringDampingRatio * std::sqrt(kSpringStiffness);
	const int subSteps = std::max(1, int(std::ceil(dt / 0.008)));
	const auto h = dt / double(subSteps);

	for (int step = 0; step < subSteps; ++step) {
		for (int s = 0; s < n; ++s) {
			const auto force = -kSpringStiffness * (state.slotWidths[s] - dist.widths[s])
				- damping * state.slotVelocities[s];
			state.slotVelocities[s] += force * h;
			state.slotWidths[s] += state.slotVelocities[s] * h;
		}
		NormalizeSlotWidths(
			state.slotWidths,
			dist.availWidth,
			dist.minCardWidth * 0.82);
	}

	bool stillMoving = false;
	for (int s = 0; s < n; ++s) {
		if (std::abs(state.slotWidths[s] - dist.widths[s]) > 0.25
			|| std::abs(state.slotVelocities[s]) > 1.2) {
			stillMoving = true;
			break;
		}
	}

	if (!stillMoving) {
		state.slotWidths = dist.widths;
		state.slotVelocities.assign(n, 0.0);
		state.lastTick = 0;
	}
	return stillMoving;
}

Layout ComputeLayout(
		int width,
		int height,
		int itemCount,
		const State &state,
		int cornerRadiusOverride) {
	if (width <= 0 || height <= 0 || itemCount <= 0) {
		return {};
	}
	const auto active = std::clamp(state.activeIndex, 0, itemCount - 1);
	if (!state.slotItemIndices.empty()
		&& state.slotItemIndices.size() == state.slotWidths.size()
		&& state.lastWidth == width
		&& state.lastItemCount == itemCount) {
		return BuildLayoutFromSlots(
			width,
			height,
			itemCount,
			active,
			state.slotItemIndices,
			state.slotWidths,
			cornerRadiusOverride);
	}
	const auto dist = ComputeTargetDistribution(
		width,
		itemCount,
		active,
		state.windowStart);
	return BuildLayoutFromSlots(
		width,
		height,
		itemCount,
		active,
		dist.indices,
		dist.widths,
		cornerRadiusOverride);
}

Layout ComputeLayout(
		int width,
		int height,
		int itemCount,
		int activeIndex,
		int cornerRadiusOverride) {
	State temp;
	temp.activeIndex = std::clamp(activeIndex, 0, std::max(0, itemCount - 1));
	SyncStateImmediate(temp, width, itemCount);
	return ComputeLayout(width, height, itemCount, temp, cornerRadiusOverride);
}

Layout ComputeLayout(
		int width,
		int height,
		int itemCount,
		float64 scrollPosition,
		int cornerRadiusOverride) {
	if (width <= 0 || height <= 0 || itemCount <= 0) {
		return {};
	}
	if (!std::isfinite(scrollPosition)) {
		scrollPosition = 0.;
	}
	const auto clampedPos = std::clamp(
		scrollPosition,
		0.,
		float64(itemCount - 1));
	const auto lo = std::clamp(int(std::floor(clampedPos)), 0, itemCount - 1);
	const auto hi = std::clamp(lo + 1, 0, itemCount - 1);
	const auto t = std::clamp(clampedPos - float64(lo), 0., 1.);
	const auto active = std::clamp(int(std::lround(clampedPos)), 0, itemCount - 1);

	const auto distLo = ComputeTargetDistribution(width, itemCount, lo, 0);
	if (hi == lo || t <= 0.001) {
		return BuildLayoutFromSlots(
			width,
			height,
			itemCount,
			active,
			distLo.indices,
			distLo.widths,
			cornerRadiusOverride);
	}
	const auto distHi = ComputeTargetDistribution(width, itemCount, hi, distLo.windowStart);
	if (distLo.indices == distHi.indices && distLo.widths.size() == distHi.widths.size()) {
		std::vector<float64> blended(distLo.widths.size());
		for (size_t i = 0; i < blended.size(); ++i) {
			blended[i] = distLo.widths[i] + (distHi.widths[i] - distLo.widths[i]) * t;
		}
		NormalizeSlotWidths(blended, distLo.availWidth, distLo.minCardWidth * 0.85);
		return BuildLayoutFromSlots(
			width,
			height,
			itemCount,
			active,
			distLo.indices,
			blended,
			cornerRadiusOverride);
	}
	const auto &chosen = (t < 0.5) ? distLo : distHi;
	return BuildLayoutFromSlots(
		width,
		height,
		itemCount,
		active,
		chosen.indices,
		chosen.widths,
		cornerRadiusOverride);
}

void PaintCardOverlay(
		QPainter &p,
		const CardLayout &card,
		int cornerRadius,
		bool dark,
		bool selected,
		const QString &title,
		const QString &subtitle) {
	if (card.rect.isEmpty()) {
		return;
	}
	auto hq = PainterHighQualityEnabler(p);
	const auto radius = ClampedCornerRadius(card.rect.size(), cornerRadius);
	QPainterPath cardPath;
	cardPath.addRoundedRect(QRectF(card.rect), radius, radius);

	// Subtle dim on narrow unfocused cards (reduced when selected so selection tint stays clear)
	const auto effectiveDim = selected
		? (card.dimOpacity * 0.25)
		: card.dimOpacity;
	if (effectiveDim > 0.005) {
		auto dim = QColor(0, 0, 0);
		dim.setAlphaF(std::clamp(effectiveDim, 0., 0.5));
		p.fillPath(cardPath, dim);
	}

	// Bottom linear black scrim (85px scaled, alpha 0.0 -> 0.72) fading smoothly
	// across cardWidth / totalCardWidth in [0.24, 0.37] (hidden on narrow cards).
	const auto overlayAlpha = std::clamp(card.overlayOpacity, 0., 1.);
	const auto hasCaption = !title.isEmpty() || !subtitle.isEmpty();
	if (overlayAlpha > 0.005) {
		const auto scrimH = std::min(
			float64(card.rect.height()) * 0.45,
			float64(style::ConvertScale(85)));
		if (scrimH > 4.0) {
			const auto scrimTop = float64(card.rect.bottom() + 1) - scrimH;
			const auto scrimBottom = float64(card.rect.bottom() + 1);
			// Lighter scrim when no explicit caption text is drawn (keeps photos crisp
			// while still guaranteeing WCAG AA contrast for bottom media badges/timestamps)
			const auto strength = hasCaption ? 1.0 : 0.45;
			QLinearGradient scrim(0., scrimTop, 0., scrimBottom);
			scrim.setColorAt(0.00, QColor(0, 0, 0, 0));
			scrim.setColorAt(0.47, QColor(0, 0, 0, int(std::lround(255.0 * 0.34 * overlayAlpha * strength))));
			scrim.setColorAt(0.75, QColor(0, 0, 0, int(std::lround(255.0 * 0.54 * overlayAlpha * strength))));
			scrim.setColorAt(1.00, QColor(0, 0, 0, int(std::lround(255.0 * 0.72 * overlayAlpha * strength))));
			p.save();
			p.setClipPath(cardPath, Qt::IntersectClip);
			p.fillRect(
				QRectF(card.rect.left(), scrimTop, card.rect.width(), scrimH),
				scrim);

			if (hasCaption) {
				const auto padX = style::ConvertScale(16);
				const auto maxTextW = card.rect.width() - padX * 2;
				if (maxTextW > style::ConvertScale(24)) {
					p.setOpacity(overlayAlpha);
					const auto bottomY = card.rect.bottom() + 1;
					if (!subtitle.isEmpty()) {
						p.setFont(st::normalFont);
						p.setPen(QColor(255, 255, 255, 204));
						const auto subH = st::normalFont->height;
						const auto subRect = QRect(
							card.rect.left() + padX,
							bottomY - style::ConvertScale(12) - subH,
							maxTextW,
							subH);
						p.drawText(
							subRect,
							Qt::AlignLeft | Qt::AlignVCenter,
							st::normalFont->elided(subtitle, maxTextW));
					}
					if (!title.isEmpty()) {
						p.setFont(st::semiboldFont);
						p.setPen(Qt::white);
						const auto titleH = st::semiboldFont->height;
						const auto titleBottomOffset = subtitle.isEmpty()
							? style::ConvertScale(14)
							: (style::ConvertScale(12) + st::normalFont->height + style::ConvertScale(4));
						const auto titleRect = QRect(
							card.rect.left() + padX,
							bottomY - titleBottomOffset - titleH,
							maxTextW,
							titleH);
						p.drawText(
							titleRect,
							Qt::AlignLeft | Qt::AlignVCenter,
							st::semiboldFont->elided(title, maxTextW));
					}
				}
			}
			p.restore();
		}
	}

	// Zero 1px border strokes around individual cards (anti-slop & Rec 2 spec).
	// Subtle tonal selection overlay only when the item is actively selected.
	if (selected) {
		const auto tokens = Exd::Md3::CurrentSurfaceTokens();
		auto selTint = tokens.primary;
		selTint.setAlphaF(dark ? 0.18 : 0.14);
		p.fillPath(cardPath, selTint);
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
	const auto tokens = Exd::Md3::CurrentSurfaceTokens();
	const auto surfaceBase = tokens.surfaceContainerHighest;
	const auto isLightBase = (Exd::Md3::RelativeLuminance(surfaceBase) > 0.35);
	const auto frostedBase = (dark || !isLightBase)
		? QColor(
			int(std::lround(surfaceBase.red() * 0.45 + 16 * 0.55)),
			int(std::lround(surfaceBase.green() * 0.45 + 16 * 0.55)),
			int(std::lround(surfaceBase.blue() * 0.45 + 20 * 0.55)))
		: QColor(
			int(std::lround(surfaceBase.red() * 0.78 + 255 * 0.22)),
			int(std::lround(surfaceBase.green() * 0.78 + 255 * 0.22)),
			int(std::lround(surfaceBase.blue() * 0.78 + 255 * 0.22)));
	const auto frostedFgBase = (Exd::Md3::RelativeLuminance(frostedBase) > 0.35)
		? tokens.onSurface
		: Qt::white;
	const auto frostedColor = [&](int alpha) {
		return QColor(
			frostedBase.red(),
			frostedBase.green(),
			frostedBase.blue(),
			alpha);
	};

	// Counter pill ("1 / 5") at top-right (top-left in RTL) of focused hero card.
	// Fast frosted tonal pill (zero per-frame CPU blur); high-contrast WCAG AA badge.
	if (!layout.counterPillRect.isEmpty()) {
		const auto r = QRectF(layout.counterPillRect);
		const auto pillRadius = r.height() * 0.5;
		const auto pillBg = frostedColor(dark ? 204 : 212);
		const auto pillFg = Exd::Md3::EnsureWcagAaBody(
			frostedFgBase,
			frostedBase);
		p.setPen(Qt::NoPen);
		p.setBrush(pillBg);
		p.drawRoundedRect(r, pillRadius, pillRadius);

		p.setPen(pillFg);
		p.setFont(st::semiboldFont);
		p.drawText(
			layout.counterPillRect,
			Qt::AlignCenter,
			CounterText(clampedActive, itemCount));

		// Compact selected-items badge beside counter pill when items are selected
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
				const auto sr = QRectF(selRect);
				const auto selBg = tokens.primary;
				const auto selFg = Exd::Md3::EnsureWcagAaBody(tokens.onPrimary, selBg);
				p.setPen(Qt::NoPen);
				p.setBrush(selBg);
				p.drawRoundedRect(sr, sr.height() * 0.5, sr.height() * 0.5);

				const auto checkLeft = float64(selRect.left() + padX);
				const auto checkCy = QRectF(selRect).center().y();
				const auto unit = style::ConvertFloatScale(3.2);
				QPainterPath check;
				check.moveTo(checkLeft, checkCy);
				check.lineTo(checkLeft + unit * 0.9, checkCy + unit * 0.9);
				check.lineTo(checkLeft + unit * 2.6, checkCy - unit * 0.9);
				p.setBrush(Qt::NoBrush);
				p.setPen(QPen(
					selFg,
					std::max(1.2, style::ConvertFloatScale(1.6)),
					Qt::SolidLine,
					Qt::RoundCap,
					Qt::RoundJoin));
				p.drawPath(check);

				p.setPen(selFg);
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

	// Prev / Next chevron pills anchored cleanly at viewport edges (fast frosted tonal fill)
	const auto drawChevron = [&](const QRect &rect, bool pointLeft, bool active) {
		if (rect.isEmpty()) {
			return;
		}
		const auto alpha = active ? 232 : (hovered ? 196 : 160);
		const auto ellipseRect = QRectF(rect);
		const auto chevronBg = frostedColor(alpha);
		const auto chevronFg = Exd::Md3::EnsureWcagAaBody(
			frostedFgBase,
			frostedBase);
		p.setPen(Qt::NoPen);
		p.setBrush(chevronBg);
		p.drawEllipse(ellipseRect);

		const auto center = ellipseRect.center();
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
			chevronFg,
			std::max(1.2, style::ConvertFloatScale(1.9)),
			Qt::SolidLine,
			Qt::RoundCap,
			Qt::RoundJoin));
		p.drawPath(chevron);
	};

	drawChevron(layout.prevButtonRect, !layout.rtl, prevHovered);
	drawChevron(layout.nextButtonRect, layout.rtl, nextHovered);
}

} // namespace Exd::MediaCarousel
