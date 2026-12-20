/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"

#include <QtCore/QRect>
#include <QtCore/QSize>
#include <QtCore/QString>

#include <vector>

class QPainter;

namespace Exd::MediaCarousel {

struct CardLayout {
	int index = 0;
	QRect rect;
	bool focused = false;
	float64 focusWeight = 0.;
	float64 dimOpacity = 0.;
	float64 overlayOpacity = 0.;
};

struct Layout {
	QSize size;
	QRect viewport;
	QRect heroRect;
	std::vector<CardLayout> cards;
	QRect prevButtonRect;
	QRect prevHitRect;
	QRect nextButtonRect;
	QRect nextHitRect;
	QRect counterPillRect;
	int cornerRadius = 24;
	int heroWidth = 0;
	int itemCount = 0;
	int scale = 0;
	bool rtl = false;
};

struct State {
	int activeIndex = 0;
	int windowStart = 0;
	int lastWidth = 0;
	int lastItemCount = 0;
	crl::time lastTick = 0;
	std::vector<int> slotItemIndices;
	std::vector<float64> slotWidths;
	std::vector<float64> slotVelocities;
};

enum class ScrollMode {
	Wheel = 0,
	Hover = 1,
};

[[nodiscard]] bool Enabled();

[[nodiscard]] ScrollMode CurrentScrollMode();

// Maps cursor X relative to the invariant carousel viewport [left, right]
// into a target item index in [0, itemCount - 1] (RTL-aware).
// Avoids feedback oscillation caused by cards resizing under the cursor.
[[nodiscard]] int HoverTargetIndex(
	const Layout &layout,
	int x,
	int itemCount);

[[nodiscard]] int OuterPadding();

[[nodiscard]] int CardGap();

[[nodiscard]] float64 ClampedCornerRadius(QSize rectSize, int cornerRadius);

[[nodiscard]] int OptimalHeight(int width, int itemCount);

[[nodiscard]] int OptimalHeight(
	int width,
	int itemCount,
	const std::vector<QSize> &itemSizes);

void SyncStateImmediate(
	State &state,
	int width,
	int itemCount);

// Advances the continuously interruptible per-card damped spring integrator.
// Returns true while any card is still settling toward its cyclic target width.
[[nodiscard]] bool StepSpring(
	State &state,
	int width,
	int itemCount,
	crl::time now);

[[nodiscard]] Layout ComputeLayout(
	int width,
	int height,
	int itemCount,
	const State &state,
	int cornerRadiusOverride = 0);

[[nodiscard]] Layout ComputeLayout(
	int width,
	int height,
	int itemCount,
	int activeIndex,
	int cornerRadiusOverride = 0);

[[nodiscard]] Layout ComputeLayout(
	int width,
	int height,
	int itemCount,
	float64 scrollPosition,
	int cornerRadiusOverride = 0);

void PaintCardOverlay(
	QPainter &p,
	const CardLayout &card,
	int cornerRadius,
	bool dark,
	bool selected = false,
	const QString &title = QString(),
	const QString &subtitle = QString());

void PaintChrome(
	QPainter &p,
	const Layout &layout,
	int activeIndex,
	int itemCount,
	bool dark,
	bool hovered,
	bool prevHovered = false,
	bool nextHovered = false,
	bool showArrows = true,
	int selectedCount = 0);

} // namespace Exd::MediaCarousel
