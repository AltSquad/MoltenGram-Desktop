/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop and exteraGram.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"

#include <QtCore/QRect>
#include <QtCore/QSize>

#include <vector>

class QPainter;

namespace Extera::MediaCarousel {

struct CardLayout {
	int index = 0;
	QRect rect;
	bool focused = false;
	float64 focusWeight = 0.;
	float64 dimOpacity = 0.;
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
	int cornerRadius = 18;
	int heroWidth = 0;
	int itemCount = 0;
	int scale = 0;
	bool rtl = false;
};

struct State {
	int activeIndex = 0;
};

[[nodiscard]] bool Enabled();

[[nodiscard]] int OuterPadding();

[[nodiscard]] float64 ClampedCornerRadius(QSize rectSize, int cornerRadius);

[[nodiscard]] int OptimalHeight(int width, int itemCount);

[[nodiscard]] int OptimalHeight(
	int width,
	int itemCount,
	const std::vector<QSize> &itemSizes);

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
	bool selected = false);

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

} // namespace Extera::MediaCarousel
