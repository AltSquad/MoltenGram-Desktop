/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "exd/molten_avatar_shapes.h"

#include "data/data_peer.h"
#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "lang/lang_keys.h"
#include "ui/chat/chat_style.h"
#include "ui/chat/chat_style_radius.h"
#include "ui/chat/message_bubble.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/style/style_core.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/padding_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <QtCore/QPointer>
#include <QtGui/QImage>
#include <QtGui/QLinearGradient>
#include <QtGui/QPainter>
#include <QtGui/QPen>
#include <QtGui/QTransform>
#include <QtWidgets/QApplication>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <list>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace Exd::AvatarShapes {
namespace {

constexpr double kPi = 3.14159265358979323846;

struct Vec2 {
	double x = 0.;
	double y = 0.;

	[[nodiscard]] Vec2 operator+(const Vec2 &o) const {
		return { x + o.x, y + o.y };
	}
	[[nodiscard]] Vec2 operator-(const Vec2 &o) const {
		return { x - o.x, y - o.y };
	}
	[[nodiscard]] Vec2 operator*(double s) const {
		return { x * s, y * s };
	}
	[[nodiscard]] double length() const {
		return std::hypot(x, y);
	}
	[[nodiscard]] double angleDegrees() const {
		return std::atan2(y, x) * 180. / kPi;
	}
	[[nodiscard]] Vec2 rotatedDegrees(
			double angleDeg,
			const Vec2 &center) const {
		const auto rad = angleDeg * kPi / 180.;
		const auto c = std::cos(rad);
		const auto s = std::sin(rad);
		const auto d = *this - center;
		return Vec2{ d.x * c - d.y * s, d.x * s + d.y * c } + center;
	}
	[[nodiscard]] Vec2 rotatedDegrees(double angleDeg) const {
		return rotatedDegrees(angleDeg, Vec2{ 0., 0. });
	}
};

struct CornerRounding {
	double radius = 0.;
	double smoothing = 0.;
};

constexpr auto kUnrounded = CornerRounding{ 0., 0. };
constexpr auto kRound15 = CornerRounding{ 0.15, 0. };
constexpr auto kRound20 = CornerRounding{ 0.20, 0. };
constexpr auto kRound30 = CornerRounding{ 0.30, 0. };
constexpr auto kSquircle = CornerRounding{ 0.32, 0.72 };
constexpr auto kRound50 = CornerRounding{ 0.50, 0. };
constexpr auto kRound100 = CornerRounding{ 1.00, 0. };

struct PointNRound {
	Vec2 o;
	CornerRounding r = kUnrounded;
};

struct PolySpec {
	std::vector<PointNRound> points;
	bool isCircle = false;
	double scaleX = 1.;
	double scaleY = 1.;
	double rotateDeg = 0.;
};

[[nodiscard]] std::vector<PointNRound> DoRepeat(
		const std::vector<PointNRound> &points,
		int reps,
		Vec2 center,
		bool mirroring) {
	std::vector<PointNRound> out;
	if (points.empty() || reps <= 0) {
		return out;
	}
	if (mirroring) {
		std::vector<double> angles;
		std::vector<double> distances;
		angles.reserve(points.size());
		distances.reserve(points.size());
		for (const auto &pt : points) {
			const auto rel = pt.o - center;
			angles.push_back(rel.angleDegrees());
			distances.push_back(rel.length());
		}
		const auto actualReps = reps * 2;
		const auto sectionAngle = 360. / actualReps;
		out.reserve(points.size() * actualReps);
		const auto lastIdx = int(points.size()) - 1;
		for (auto rep = 0; rep < actualReps; ++rep) {
			for (auto index = 0; index < int(points.size()); ++index) {
				const auto i = (rep % 2 == 0) ? index : (lastIdx - index);
				if (i > 0 || rep % 2 == 0) {
					const auto deg = sectionAngle * rep
						+ ((rep % 2 == 0)
							? angles[i]
							: (sectionAngle - angles[i] + 2. * angles[0]));
					const auto rad = deg * kPi / 180.;
					const auto finalPt = Vec2{
						std::cos(rad),
						std::sin(rad),
					} * distances[i] + center;
					out.push_back({ finalPt, points[i].r });
				}
			}
		}
	} else {
		const auto np = int(points.size());
		out.reserve(np * reps);
		for (auto it = 0; it < np * reps; ++it) {
			const auto idx = it % np;
			const auto step = (it / np) * (360. / reps);
			const auto pt = points[idx].o.rotatedDegrees(step, center);
			out.push_back({ pt, points[idx].r });
		}
	}
	return out;
}

[[nodiscard]] std::vector<PointNRound> Deduplicate(
		const std::vector<PointNRound> &raw) {
	std::vector<PointNRound> result;
	result.reserve(raw.size());
	for (const auto &pt : raw) {
		if (!result.empty()) {
			const auto dx = pt.o.x - result.back().o.x;
			const auto dy = pt.o.y - result.back().o.y;
			if (dx * dx + dy * dy < 1e-6) {
				continue;
			}
		}
		result.push_back(pt);
	}
	if (result.size() > 2) {
		const auto dx = result.front().o.x - result.back().o.x;
		const auto dy = result.front().o.y - result.back().o.y;
		if (dx * dx + dy * dy < 1e-6) {
			result.pop_back();
		}
	}
	return result;
}

[[nodiscard]] PolySpec CustomPolygon(
		const std::vector<PointNRound> &pnr,
		int reps,
		Vec2 center = { 0.5, 0.5 },
		bool mirroring = false) {
	PolySpec spec;
	spec.points = Deduplicate(DoRepeat(pnr, reps, center, mirroring));
	return spec;
}

[[nodiscard]] PolySpec RegularPolygon(
		int numVertices,
		CornerRounding rounding = kUnrounded,
		const std::vector<CornerRounding> &perVertex = {}) {
	PolySpec spec;
	spec.points.reserve(numVertices);
	for (auto i = 0; i < numVertices; ++i) {
		const auto angle = (2. * kPi * i) / numVertices;
		const auto r = (i < int(perVertex.size())) ? perVertex[i] : rounding;
		spec.points.push_back({ { std::cos(angle), std::sin(angle) }, r });
	}
	return spec;
}

[[nodiscard]] PolySpec RectanglePolygon(
		double width,
		double height,
		CornerRounding rounding = kUnrounded,
		const std::vector<CornerRounding> &perVertex = {}) {
	const auto hw = width * 0.5;
	const auto hh = height * 0.5;
	// AndroidX RoundedPolygon.rectangle vertex order:
	// (right, bottom), (left, bottom), (left, top), (right, top)
	const std::array<Vec2, 4> verts = {
		Vec2{ hw, hh },
		Vec2{ -hw, hh },
		Vec2{ -hw, -hh },
		Vec2{ hw, -hh },
	};
	PolySpec spec;
	spec.points.reserve(4);
	for (auto i = 0; i < 4; ++i) {
		const auto r = (i < int(perVertex.size())) ? perVertex[i] : rounding;
		spec.points.push_back({ verts[i], r });
	}
	return spec;
}

[[nodiscard]] PolySpec StarPolygon(
		int numVerticesPerRadius,
		double innerRadius,
		CornerRounding rounding = kUnrounded,
		CornerRounding innerRounding = kUnrounded) {
	PolySpec spec;
	spec.points.reserve(numVerticesPerRadius * 2);
	const auto step = kPi / numVerticesPerRadius;
	for (auto i = 0; i < numVerticesPerRadius * 2; ++i) {
		const auto angle = step * i;
		const auto isOuter = (i % 2 == 0);
		const auto rad = isOuter ? 1. : innerRadius;
		spec.points.push_back({
			{ rad * std::cos(angle), rad * std::sin(angle) },
			isOuter ? rounding : innerRounding,
		});
	}
	return spec;
}

[[nodiscard]] QPainterPath NormalizePath(const QPainterPath &raw) {
	const auto bounds = raw.boundingRect();
	if (bounds.width() <= 1e-6 || bounds.height() <= 1e-6) {
		QPainterPath fallback;
		fallback.addEllipse(QRectF(0., 0., 1., 1.));
		return fallback;
	}
	const auto scale = 1. / std::max(bounds.width(), bounds.height());
	const auto cx = bounds.center().x();
	const auto cy = bounds.center().y();
	QTransform t;
	t.translate(0.5, 0.5);
	t.scale(scale, scale);
	t.translate(-cx, -cy);
	return t.map(raw);
}

[[nodiscard]] QPainterPath BuildRoundedPolygonPath(const PolySpec &spec) {
	if (spec.isCircle) {
		QPainterPath circle;
		circle.addEllipse(QRectF(-1., -1., 2., 2.));
		QTransform t;
		if (spec.rotateDeg != 0.) {
			t.rotate(spec.rotateDeg);
		}
		if (spec.scaleX != 1. || spec.scaleY != 1.) {
			t.scale(spec.scaleX, spec.scaleY);
		}
		return NormalizePath(t.map(circle));
	}

	const auto n = int(spec.points.size());
	if (n < 3) {
		QPainterPath fallback;
		fallback.addEllipse(QRectF(0., 0., 1., 1.));
		return fallback;
	}

	// Precompute vertex geometry and expected cut distances along each edge.
	struct CornerGeom {
		Vec2 p;
		Vec2 u1; // unit vector toward prev
		Vec2 u2; // unit vector toward next
		double d1 = 0.;
		double d2 = 0.;
		double sinAlpha = 0.;
		double cosAlpha = 0.;
		double expectedCut = 0.;
		double effCut = 0.;
		double smoothing = 0.;
	};

	std::vector<CornerGeom> corners(n);
	for (auto i = 0; i < n; ++i) {
		const auto &prev = spec.points[(i + n - 1) % n].o;
		const auto &curr = spec.points[i].o;
		const auto &next = spec.points[(i + 1) % n].o;
		const auto v1 = prev - curr;
		const auto v2 = next - curr;
		const auto l1 = v1.length();
		const auto l2 = v2.length();
		auto &cg = corners[i];
		cg.p = curr;
		cg.d1 = l1;
		cg.d2 = l2;
		cg.smoothing = std::clamp(spec.points[i].r.smoothing, 0., 1.);
		if (l1 > 1e-6 && l2 > 1e-6) {
			cg.u1 = v1 * (1. / l1);
			cg.u2 = v2 * (1. / l2);
			const auto cos2a = std::clamp(
				cg.u1.x * cg.u2.x + cg.u1.y * cg.u2.y,
				-1.,
				1.);
			cg.sinAlpha = std::sqrt(std::max(0., (1. - cos2a) * 0.5));
			cg.cosAlpha = std::sqrt(std::max(0., (1. + cos2a) * 0.5));
			if (cg.sinAlpha > 1e-4 && spec.points[i].r.radius > 1e-5) {
				cg.expectedCut = spec.points[i].r.radius
					* (cg.cosAlpha / cg.sinAlpha);
			}
		}
	}

	// Clamp cuts per edge so adjacent rounded corners never overlap.
	std::vector<double> maxCut(n, 1e9);
	for (auto i = 0; i < n; ++i) {
		const auto nextIdx = (i + 1) % n;
		const auto edgeLen = corners[i].d2;
		const auto c1 = corners[i].expectedCut;
		const auto c2 = corners[nextIdx].expectedCut;
		const auto sum = c1 + c2;
		if (sum > edgeLen && sum > 1e-6) {
			const auto ratio = edgeLen / sum;
			maxCut[i] = std::min(maxCut[i], c1 * ratio);
			maxCut[nextIdx] = std::min(maxCut[nextIdx], c2 * ratio);
		} else {
			maxCut[i] = std::min(maxCut[i], c1);
			maxCut[nextIdx] = std::min(maxCut[nextIdx], c2);
		}
	}
	for (auto i = 0; i < n; ++i) {
		corners[i].effCut = std::min(
			corners[i].expectedCut,
			std::max(0., maxCut[i]));
	}

	QPainterPath path;
	for (auto i = 0; i < n; ++i) {
		const auto &cg = corners[i];
		if (cg.effCut <= 1e-5 || cg.sinAlpha <= 1e-4) {
			if (i == 0) {
				path.moveTo(cg.p.x, cg.p.y);
			} else {
				path.lineTo(cg.p.x, cg.p.y);
			}
		} else {
			const auto pStart = cg.p + cg.u1 * cg.effCut;
			const auto pEnd = cg.p + cg.u2 * cg.effCut;
			if (i == 0) {
				path.moveTo(pStart.x, pStart.y);
			} else {
				path.lineTo(pStart.x, pStart.y);
			}
			// Circular arc tangent to u1 at pStart and u2 at pEnd.
			// Sweep angle theta = pi - 2 * alpha.
			const auto alpha = std::asin(std::clamp(cg.sinAlpha, 0., 1.));
			const auto theta = kPi - 2. * alpha;
			const auto effRadius = cg.effCut * (cg.sinAlpha / std::max(1e-4, cg.cosAlpha));
			const auto arcHandle = (4. / 3.) * std::tan(theta * 0.25) * effRadius;
			// Smoothing blends the cubic handle slightly further toward vertex.
			const auto handle = std::min(
				cg.effCut,
				arcHandle * (1. + 0.55 * cg.smoothing));
			const auto c1 = pStart - cg.u1 * handle;
			const auto c2 = pEnd - cg.u2 * handle;
			path.cubicTo(c1.x, c1.y, c2.x, c2.y, pEnd.x, pEnd.y);
		}
	}
	path.closeSubpath();

	QTransform t;
	if (spec.rotateDeg != 0.) {
		t.rotate(spec.rotateDeg);
	}
	if (spec.scaleX != 1. || spec.scaleY != 1.) {
		t.scale(spec.scaleX, spec.scaleY);
	}
	return NormalizePath(t.map(path));
}

[[nodiscard]] PolySpec BuildPolySpec(int shapeId) {
	switch (shapeId) {
	case kShapeCircle: {
		PolySpec s;
		s.isCircle = true;
		return s;
	}
	case kShapeSquare:
		return RectanglePolygon(1., 1., kSquircle);
	case kShapeSlanted:
		return CustomPolygon({
			{ { 0.926, 0.970 }, { 0.189, 0.811 } },
			{ { -0.021, 0.967 }, { 0.187, 0.057 } },
		}, 2);
	case kShapeArch: {
		auto s = RegularPolygon(
			4,
			kUnrounded,
			{ kRound100, kRound100, kRound20, kRound20 });
		s.rotateDeg = -135.;
		return s;
	}
	case kShapeSemicircle:
		return RectanglePolygon(
			1.6,
			1.0,
			kUnrounded,
			{ kRound20, kRound20, kRound100, kRound100 });
	case kShapeOval: {
		PolySpec s;
		s.isCircle = true;
		s.scaleX = 1.;
		s.scaleY = 0.64;
		s.rotateDeg = -45.;
		return s;
	}
	case kShapePill:
		return CustomPolygon({
			{ { 0.961, 0.039 }, { 0.426, 0. } },
			{ { 1.001, 0.428 }, kUnrounded },
			{ { 1.000, 0.609 }, { 1.000, 0. } },
		}, 2, { 0.5, 0.5 }, true);
	case kShapeTriangle: {
		auto s = RegularPolygon(3, kRound20);
		s.rotateDeg = -90.;
		return s;
	}
	case kShapeArrow:
		return CustomPolygon({
			{ { 0.500, 0.892 }, { 0.313, 0. } },
			{ { -0.216, 1.050 }, { 0.207, 0. } },
			{ { 0.499, -0.160 }, { 0.215, 1.000 } },
			{ { 1.225, 1.060 }, { 0.211, 0. } },
		}, 1);
	case kShapeFan:
		return CustomPolygon({
			{ { 1.004, 1.000 }, { 0.148, 0.417 } },
			{ { 0.000, 1.000 }, { 0.151, 0. } },
			{ { 0.000, -0.003 }, { 0.148, 0. } },
			{ { 0.978, 0.020 }, { 0.803, 0. } },
		}, 1);
	case kShapeDiamond:
		return CustomPolygon({
			{ { 0.500, 1.096 }, { 0.151, 0.524 } },
			{ { 0.040, 0.500 }, { 0.159, 0. } },
		}, 2);
	case kShapeClamshell:
		return CustomPolygon({
			{ { 0.171, 0.841 }, { 0.159, 0. } },
			{ { -0.020, 0.500 }, { 0.140, 0. } },
			{ { 0.170, 0.159 }, { 0.159, 0. } },
		}, 2);
	case kShapePentagon:
		return CustomPolygon({
			{ { 0.500, -0.009 }, { 0.172, 0. } },
			{ { 1.030, 0.365 }, { 0.164, 0. } },
			{ { 0.828, 0.970 }, { 0.169, 0. } },
		}, 1, { 0.5, 0.5 }, true);
	case kShapeGem:
		return CustomPolygon({
			{ { 0.499, 1.023 }, { 0.241, 0.778 } },
			{ { -0.005, 0.792 }, { 0.208, 0. } },
			{ { 0.073, 0.258 }, { 0.228, 0. } },
			{ { 0.433, 0.000 }, { 0.491, 0. } },
		}, 1, { 0.5, 0.5 }, true);
	case kShapeSunny:
		return StarPolygon(8, 0.8, kRound15, kRound15);
	case kShapeVerySunny:
		return CustomPolygon({
			{ { 0.500, 1.080 }, { 0.085, 0. } },
			{ { 0.358, 0.843 }, { 0.085, 0. } },
		}, 8);
	case kShapeCookie4:
		return CustomPolygon({
			{ { 1.237, 1.236 }, { 0.258, 0. } },
			{ { 0.500, 0.918 }, { 0.233, 0. } },
		}, 4);
	case kShapeCookie6:
		return CustomPolygon({
			{ { 0.723, 0.884 }, { 0.394, 0. } },
			{ { 0.500, 1.099 }, { 0.398, 0. } },
		}, 6);
	case kShapeCookie7: {
		auto s = StarPolygon(7, 0.75, kRound50, kRound50);
		s.rotateDeg = -90.;
		return s;
	}
	case kShapeCookie9: {
		auto s = StarPolygon(9, 0.8, kRound50, kRound50);
		s.rotateDeg = -90.;
		return s;
	}
	case kShapeCookie12: {
		auto s = StarPolygon(12, 0.8, kRound50, kRound50);
		s.rotateDeg = -90.;
		return s;
	}
	case kShapeClover4:
		return CustomPolygon({
			{ { 0.500, 0.074 }, kUnrounded },
			{ { 0.725, -0.099 }, { 0.476, 0. } },
		}, 4, { 0.5, 0.5 }, true);
	case kShapeClover8:
		return CustomPolygon({
			{ { 0.500, 0.036 }, kUnrounded },
			{ { 0.758, -0.101 }, { 0.209, 0. } },
		}, 8);
	case kShapeBurst:
		return CustomPolygon({
			{ { 0.500, -0.006 }, { 0.006, 0. } },
			{ { 0.592, 0.158 }, { 0.006, 0. } },
		}, 12);
	case kShapeSoftBurst:
		return CustomPolygon({
			{ { 0.193, 0.277 }, { 0.053, 0. } },
			{ { 0.176, 0.055 }, { 0.053, 0. } },
		}, 10);
	case kShapeBoom:
		return CustomPolygon({
			{ { 0.457, 0.296 }, { 0.007, 0. } },
			{ { 0.500, -0.051 }, { 0.007, 0. } },
		}, 15);
	case kShapeSoftBoom:
		return CustomPolygon({
			{ { 0.733, 0.454 }, kUnrounded },
			{ { 0.839, 0.437 }, { 0.532, 0. } },
			{ { 0.949, 0.449 }, { 0.439, 1.000 } },
			{ { 0.998, 0.478 }, { 0.174, 0. } },
		}, 16, { 0.5, 0.5 }, true);
	case kShapeFlower:
		return CustomPolygon({
			{ { 0.370, 0.187 }, kUnrounded },
			{ { 0.416, 0.049 }, { 0.381, 0. } },
			{ { 0.479, 0.001 }, { 0.095, 0. } },
		}, 8, { 0.5, 0.5 }, true);
	case kShapePuffy: {
		auto s = CustomPolygon({
			{ { 0.500, 0.053 }, kUnrounded },
			{ { 0.545, -0.040 }, { 0.405, 0. } },
			{ { 0.670, -0.035 }, { 0.426, 0. } },
			{ { 0.717, 0.066 }, { 0.574, 0. } },
			{ { 0.722, 0.128 }, kUnrounded },
			{ { 0.777, 0.002 }, { 0.360, 0. } },
			{ { 0.914, 0.149 }, { 0.660, 0. } },
			{ { 0.926, 0.289 }, { 0.660, 0. } },
			{ { 0.881, 0.346 }, kUnrounded },
			{ { 0.940, 0.344 }, { 0.126, 0. } },
			{ { 1.003, 0.437 }, { 0.255, 0. } },
		}, 2, { 0.5, 0.5 }, true);
		s.scaleY = 0.742;
		return s;
	}
	case kShapePuffyDiamond:
		return CustomPolygon({
			{ { 0.870, 0.130 }, { 0.146, 0. } },
			{ { 0.818, 0.357 }, kUnrounded },
			{ { 1.000, 0.332 }, { 0.853, 0. } },
		}, 4, { 0.5, 0.5 }, true);
	case kShapeGhostish:
		return CustomPolygon({
			{ { 0.500, 0.000 }, { 1.000, 0. } },
			{ { 1.000, 0.000 }, { 1.000, 0. } },
			{ { 1.000, 1.140 }, { 0.254, 0.106 } },
			{ { 0.575, 0.906 }, { 0.253, 0. } },
		}, 1, { 0.5, 0.5 }, true);
	case kShapePixelCircle:
		return CustomPolygon({
			{ { 0.500, 0.000 }, kUnrounded },
			{ { 0.704, 0.000 }, kUnrounded },
			{ { 0.704, 0.065 }, kUnrounded },
			{ { 0.843, 0.065 }, kUnrounded },
			{ { 0.843, 0.148 }, kUnrounded },
			{ { 0.926, 0.148 }, kUnrounded },
			{ { 0.926, 0.296 }, kUnrounded },
			{ { 1.000, 0.296 }, kUnrounded },
		}, 2, { 0.5, 0.5 }, true);
	case kShapePixelTriangle:
		return CustomPolygon({
			{ { 0.110, 0.500 }, kUnrounded },
			{ { 0.113, 0.000 }, kUnrounded },
			{ { 0.287, 0.000 }, kUnrounded },
			{ { 0.287, 0.087 }, kUnrounded },
			{ { 0.421, 0.087 }, kUnrounded },
			{ { 0.421, 0.170 }, kUnrounded },
			{ { 0.560, 0.170 }, kUnrounded },
			{ { 0.560, 0.265 }, kUnrounded },
			{ { 0.674, 0.265 }, kUnrounded },
			{ { 0.675, 0.344 }, kUnrounded },
			{ { 0.789, 0.344 }, kUnrounded },
			{ { 0.789, 0.439 }, kUnrounded },
			{ { 0.888, 0.439 }, kUnrounded },
		}, 1, { 0.5, 0.5 }, true);
	case kShapeBun:
		return CustomPolygon({
			{ { 0.796, 0.500 }, kUnrounded },
			{ { 0.853, 0.518 }, { 1.0, 0. } },
			{ { 0.992, 0.631 }, { 1.0, 0. } },
			{ { 0.968, 1.000 }, { 1.0, 0. } },
		}, 2, { 0.5, 0.5 }, true);
	case kShapeHeart:
		return CustomPolygon({
			{ { 0.500, 0.268 }, { 0.016, 0. } },
			{ { 0.792, -0.066 }, { 0.958, 0. } },
			{ { 1.064, 0.276 }, { 1.000, 0. } },
			{ { 0.501, 0.946 }, { 0.129, 0. } },
		}, 1, { 0.5, 0.5 }, true);
	case kShapeStar4:
		return StarPolygon(4, 0.45, kRound20, kRound15);
	case kShapeStar8:
		return StarPolygon(8, 0.55, kRound15, kRound15);
	case kShapeHexagon: {
		auto s = RegularPolygon(6, kRound20);
		s.rotateDeg = -90.;
		return s;
	}
	case kShapeCloud:
		return CustomPolygon({
			{ { 0.500, 0.100 }, { 0.800, 0. } },
			{ { 0.760, 0.200 }, { 0.700, 0. } },
			{ { 0.960, 0.520 }, { 0.650, 0. } },
			{ { 0.880, 0.850 }, { 0.550, 0. } },
			{ { 0.600, 0.880 }, { 0.450, 0. } },
			{ { 0.500, 0.880 }, { 0.300, 0. } },
		}, 1, { 0.5, 0.5 }, true);
	case kShapeScallop:
		return StarPolygon(12, 0.82, kRound50, kRound20);
	case kShapeOctagon:
		return RegularPolygon(8, kRound20);
	case kShapeShield:
		return CustomPolygon({
			{ { 0.500, 0.050 }, { 0.100, 0. } },
			{ { 0.950, 0.100 }, { 0.250, 0. } },
			{ { 0.920, 0.550 }, { 0.400, 0. } },
			{ { 0.500, 0.980 }, { 0.200, 0. } },
		}, 1, { 0.5, 0.5 }, true);
	case kShapeFlower12:
		return StarPolygon(12, 0.72, kRound50, kRound20);
	case kShapeClover3:
		return CustomPolygon({
			{ { 0.500, 0.120 }, kUnrounded },
			{ { 0.780, -0.080 }, { 0.450, 0. } },
		}, 3, { 0.5, 0.5 }, true);
	default: {
		PolySpec s;
		s.isCircle = true;
		return s;
	}
	}
}

struct ScaledPathCache {
	static constexpr std::size_t kCapacity = 96;
	std::mutex mutex;
	std::list<std::pair<uint64, QPainterPath>> lru;
	std::unordered_map<uint64, decltype(lru)::iterator> map;

	[[nodiscard]] QPainterPath get(int shapeId, double width, double height) {
		const auto id = std::clamp(shapeId, 0, kShapesCount - 1);
		const auto wInt = std::max(1, int(std::lround(width)));
		const auto hInt = std::max(1, int(std::lround(height)));
		const auto key = (uint64(id) << 32)
			| (uint64(wInt & 0xFFFF) << 16)
			| uint64(hInt & 0xFFFF);

		std::lock_guard lock(mutex);
		if (const auto it = map.find(key); it != map.end()) {
			lru.splice(lru.begin(), lru, it->second);
			return it->second->second;
		}
		QTransform t;
		t.scale(width, height);
		auto scaled = t.map(BasePath(id));
		lru.emplace_front(key, scaled);
		map[key] = lru.begin();
		if (lru.size() > kCapacity) {
			map.erase(lru.back().first);
			lru.pop_back();
		}
		return scaled;
	}
};

[[nodiscard]] ScaledPathCache &PathCache() {
	static ScaledPathCache cache;
	return cache;
}

void RepaintAllTopLevel() {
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

class ReactiveTileButton final : public Ui::AbstractButton {
public:
	using Ui::AbstractButton::AbstractButton;

protected:
	void onStateChanged(State was, StateChangeSource source) override {
		Ui::AbstractButton::onStateChanged(was, source);
		update();
	}
};

[[nodiscard]] float64 PeerCardOuterRadius() {
	const auto customR = Exd::Int(u"md3_section_radius"_q);
	return (customR >= 0 && customR <= 28)
		? float64(style::ConvertScale(customR))
		: float64(style::ConvertScale(24));
}

[[nodiscard]] QPainterPath SegmentedRowPath(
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
	const auto x = rect.x();
	const auto y = rect.y();
	const auto w = rect.width();
	const auto h = rect.height();

	path.moveTo(x + tr, y);
	path.lineTo(x + w - tr, y);
	if (tr > 0.) {
		path.arcTo(x + w - 2. * tr, y, 2. * tr, 2. * tr, 90., -90.);
	}
	path.lineTo(x + w, y + h - br);
	if (br > 0.) {
		path.arcTo(x + w - 2. * br, y + h - 2. * br, 2. * br, 2. * br, 0., -90.);
	}
	path.lineTo(x + br, y + h);
	if (br > 0.) {
		path.arcTo(x, y + h - 2. * br, 2. * br, 2. * br, 270., -90.);
	}
	path.lineTo(x, y + tr);
	if (tr > 0.) {
		path.arcTo(x, y, 2. * tr, 2. * tr, 180., -90.);
	}
	path.closeSubpath();
	return path;
}

[[nodiscard]] QString LocalizedPeerTypeName(PeerType type, bool isRu) {
	if (!isRu) {
		return PeerTypeName(type);
	}
	switch (type) {
	case PeerType::User: return u"\u041F\u043E\u043B\u044C\u0437\u043E\u0432\u0430\u0442\u0435\u043B\u0438"_q;
	case PeerType::Bot: return u"\u0411\u043E\u0442\u044B"_q;
	case PeerType::Group: return u"\u0413\u0440\u0443\u043F\u043F\u044B"_q;
	case PeerType::Channel: return u"\u041A\u0430\u043D\u0430\u043B\u044B"_q;
	case PeerType::Self: return u"\u0412\u0430\u0448 \u043F\u0440\u043E\u0444\u0438\u043B\u044C"_q;
	}
	return PeerTypeName(type);
}

void PaintShapePreview(
		QPainter &p,
		int shapeId,
		const QRectF &rect,
		const QColor &accent) {
	const auto shape = ShapePath(shapeId, rect);
	QLinearGradient grad(rect.topLeft(), rect.bottomRight());
	grad.setColorAt(0., accent.lighter(114));
	grad.setColorAt(1., accent.darker(114));
	p.setPen(Qt::NoPen);
	p.setBrush(grad);
	p.drawPath(shape);

	p.setBrush(Qt::NoBrush);
	p.setPen(QPen(QColor(255, 255, 255, 42), style::ConvertScaleExact(1.0)));
	p.drawPath(shape);
}

} // namespace

QString ShapeName(int shapeId) {
	static const std::array<QString, kShapesCount> kNames = {
		u"Circle"_q,
		u"Square"_q,
		u"Slanted"_q,
		u"Arch"_q,
		u"Semicircle"_q,
		u"Oval"_q,
		u"Pill"_q,
		u"Triangle"_q,
		u"Arrow"_q,
		u"Fan"_q,
		u"Diamond"_q,
		u"Clamshell"_q,
		u"Pentagon"_q,
		u"Gem"_q,
		u"Sunny"_q,
		u"Very sunny"_q,
		u"4-sided cookie"_q,
		u"6-sided cookie"_q,
		u"7-sided cookie"_q,
		u"9-sided cookie"_q,
		u"12-sided cookie"_q,
		u"4-leaf clover"_q,
		u"8-leaf clover"_q,
		u"Burst"_q,
		u"Soft burst"_q,
		u"Boom"_q,
		u"Soft boom"_q,
		u"Flower"_q,
		u"Puffy"_q,
		u"Puffy diamond"_q,
		u"Ghost-ish"_q,
		u"Pixel circle"_q,
		u"Pixel triangle"_q,
		u"Bun"_q,
		u"Heart"_q,
		u"4-point star"_q,
		u"8-point star"_q,
		u"Hexagon"_q,
		u"Cloud"_q,
		u"Scallop"_q,
		u"Octagon"_q,
		u"Shield"_q,
		u"12-petal flower"_q,
		u"3-leaf clover"_q,
	};
	return kNames[std::clamp(shapeId, 0, kShapesCount - 1)];
}

QString PeerTypeName(PeerType type) {
	switch (type) {
	case PeerType::User: return u"Users"_q;
	case PeerType::Bot: return u"Bots"_q;
	case PeerType::Group: return u"Groups"_q;
	case PeerType::Channel: return u"Channels"_q;
	case PeerType::Self: return u"Saved / Self"_q;
	}
	return u"Users"_q;
}

QString ConfigKeyForPeerType(PeerType type) {
	switch (type) {
	case PeerType::User: return u"avatar_shape_users"_q;
	case PeerType::Bot: return u"avatar_shape_bots"_q;
	case PeerType::Group: return u"avatar_shape_groups"_q;
	case PeerType::Channel: return u"avatar_shape_channels"_q;
	case PeerType::Self: return u"avatar_shape_self"_q;
	}
	return u"avatar_shape_users"_q;
}

const QPainterPath &BasePath(int shapeId) {
	static std::mutex mutex;
	static std::array<QPainterPath, kShapesCount> paths;
	static std::array<bool, kShapesCount> ready{};
	const auto id = std::clamp(shapeId, 0, kShapesCount - 1);
	std::lock_guard lock(mutex);
	if (!ready[id]) {
		paths[id] = BuildRoundedPolygonPath(BuildPolySpec(id));
		ready[id] = true;
	}
	return paths[id];
}

QPainterPath ShapePath(int shapeId, QRectF rect) {
	auto path = PathCache().get(shapeId, rect.width(), rect.height());
	if (rect.left() != 0. || rect.top() != 0.) {
		path.translate(rect.topLeft());
	}
	return path;
}

int ShapeForPeerType(PeerType type) {
	const auto val = Config::Instance().valueOf(ConfigKeyForPeerType(type));
	if (val.isUndefined() || val.isNull()) {
		return kShapeCircle;
	}
	return std::clamp(val.toInt(0), 0, kShapesCount - 1);
}

void SetShapeForPeerType(PeerType type, int shapeId) {
	Config::Instance().setInt(
		ConfigKeyForPeerType(type),
		std::clamp(shapeId, 0, kShapesCount - 1));
	RepaintAllTopLevel();
}

bool ShapesByIdEnabled() {
	return Config::Instance().boolValue(u"avatar_shapes_by_id"_q);
}

void SetShapesByIdEnabled(bool enabled) {
	Config::Instance().setBool(u"avatar_shapes_by_id"_q, enabled);
	RepaintAllTopLevel();
}

int ActiveShapeId() {
	return ShapeForPeerType(PeerType::User);
}

int ShapeForPeer(not_null<const PeerData*> peer) {
	if (peer->isSelf()) {
		return ShapeForPeerType(PeerType::Self);
	}
	const auto type = peer->isBot()
		? PeerType::Bot
		: peer->isUser()
		? PeerType::User
		: (peer->isChat() || peer->isMegagroup())
		? PeerType::Group
		: peer->isChannel()
		? PeerType::Channel
		: PeerType::User;
	const auto typeShape = ShapeForPeerType(type);
	if (typeShape != kShapeCircle) {
		return typeShape;
	}
	if (ShapesByIdEnabled() && peer->id.value != 0) {
		return int(peer->id.value % uint64(kShapesCount - 1)) + 1;
	}
	return kShapeCircle;
}

void PaintStoryRing(
		QPainter &p,
		QRectF rect,
		int shapeId,
		const QBrush &brush,
		float64 penWidth) {
	auto hq = PainterHighQualityEnabler(p);
	p.setBrush(Qt::NoBrush);
	p.setPen(QPen(brush, penWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	if (shapeId > 0) {
		p.drawPath(ShapePath(shapeId, rect));
	} else {
		p.drawEllipse(rect);
	}
}

void ShowShapePickerBox(
		not_null<Window::SessionController*> controller,
		PeerType type,
		Fn<void(int)> onPicked) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
		const auto peerTitle = LocalizedPeerTypeName(type, isRu);
		box->setTitle(rpl::single(
			(isRu ? u"\u0424\u043E\u0440\u043C\u0430 \u0430\u0432\u0430\u0442\u0430\u0440\u0430 \u2014 "_q : u"Avatar shape \u2014 "_q)
			+ peerTitle));
		box->setWidth(Exd::Md3::BoxWidth());
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto selected = box->lifetime().make_state<rpl::variable<int>>(
			ShapeForPeerType(type));
		const auto container = box->verticalLayout();

		const auto gridCard = Exd::Md3::AddCard(container, 8);
		constexpr auto kCols = 4;
		constexpr auto kRows = (kShapesCount + kCols - 1) / kCols;
		const auto cellH = style::ConvertScale(102);
		const auto gap = style::ConvertScale(8);
		const auto padX = style::ConvertScale(10);
		const auto padY = style::ConvertScale(6);

		const auto grid = gridCard->add(
			object_ptr<Ui::RpWidget>(gridCard));
		const auto totalH = padY * 2 + kRows * cellH + (kRows - 1) * gap;
		grid->resize(Exd::Md3::BoxWidth() - style::ConvertScale(24), totalH);
		grid->setMinimumHeight(totalH);

		auto buttons = std::make_shared<std::vector<QPointer<ReactiveTileButton>>>();
		buttons->reserve(kShapesCount);

		for (auto i = 0; i < kShapesCount; ++i) {
			const auto btn = Ui::CreateChild<ReactiveTileButton>(grid);
			btn->setCursor(style::cur_pointer);
			btn->setToolTip(ShapeName(i));
			buttons->push_back(btn);

			btn->paintRequest() | rpl::on_next([=] {
				auto p = QPainter(btn);
				auto hq = PainterHighQualityEnabler(p);
				const auto active = (selected->current() == i);
				const auto md3On = Exd::Md3::Enabled();
				const auto tokens = Exd::Md3::CurrentSurfaceTokens();
				const auto r = QRectF(btn->rect()).adjusted(1., 1., -1., -1.);
				const auto accent = md3On ? tokens.primary : st::windowBgActive->c;
				const auto cardRadius = float64(style::ConvertScale(16));

				QColor tileBg;
				if (md3On) {
					tileBg = active
						? tokens.primaryContainer
						: tokens.surfaceContainerHigh;
					const auto tilePath = Exd::Md3::SquirclePath(r, cardRadius, 0.65);
					p.setPen(Qt::NoPen);
					p.fillPath(tilePath, tileBg);
					if (btn->isDown()) {
						p.fillPath(
							tilePath,
							Exd::Md3::StateLayerColor(tokens.onSurface, Exd::Md3::StateLayer::Pressed));
					} else if (btn->isOver()) {
						p.fillPath(
							tilePath,
							Exd::Md3::StateLayerColor(tokens.onSurface, Exd::Md3::StateLayer::Hover));
					}
					if (active) {
						p.setBrush(Qt::NoBrush);
						p.setPen(QPen(accent, style::ConvertScaleExact(2.0)));
						p.drawPath(tilePath);
					}
				} else {
					tileBg = active
						? st::windowBgOver->c
						: (btn->isOver() ? st::windowBgOver->c : st::windowBg->c);
					p.setBrush(tileBg);
					p.setPen(active
						? QPen(accent, style::ConvertScaleExact(2.0))
						: QPen(st::boxDividerBg->c, 1.0));
					p.drawRoundedRect(r, style::ConvertScale(10), style::ConvertScale(10));
				}

				const auto shapeSide = float64(style::ConvertScale(48));
				const auto shapeRect = QRectF(
					(btn->width() - shapeSide) * 0.5,
					style::ConvertScale(11),
					shapeSide,
					shapeSide);
				PaintShapePreview(p, i, shapeRect, accent);

				if (active) {
					const auto badgeSize = float64(style::ConvertScale(18));
					const auto badgeInset = float64(style::ConvertScale(6));
					const auto badgeRect = QRectF(
						r.right() - badgeSize - badgeInset,
						r.top() + badgeInset,
						badgeSize,
						badgeSize);
					p.setPen(Qt::NoPen);
					p.setBrush(accent);
					p.drawEllipse(badgeRect);

					QPainterPath check;
					check.moveTo(badgeRect.left() + badgeSize * 0.27, badgeRect.top() + badgeSize * 0.52);
					check.lineTo(badgeRect.left() + badgeSize * 0.44, badgeRect.top() + badgeSize * 0.69);
					check.lineTo(badgeRect.left() + badgeSize * 0.74, badgeRect.top() + badgeSize * 0.34);
					const auto checkFg = md3On ? tokens.onPrimary : st::windowFgActive->c;
					p.setBrush(Qt::NoBrush);
					p.setPen(QPen(
						Exd::Md3::EnsureWcagAaBody(checkFg, accent),
						style::ConvertScaleExact(1.8),
						Qt::SolidLine,
						Qt::RoundCap,
						Qt::RoundJoin));
					p.drawPath(check);
				}

				p.setFont(active ? st::semiboldFont : st::normalFont);
				const auto textFg = md3On
					? (active ? tokens.onPrimaryContainer : tokens.onSurfaceVariant)
					: (active ? st::windowActiveTextFg->c : st::windowSubTextFg->c);
				p.setPen(Exd::Md3::EnsureWcagAaBody(textFg, tileBg));
				const auto textRect = QRect(
					style::ConvertScale(4),
					int(shapeRect.bottom()) + style::ConvertScale(6),
					btn->width() - style::ConvertScale(8),
					btn->height() - int(shapeRect.bottom()) - style::ConvertScale(8));
				p.drawText(
					textRect,
					Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
					ShapeName(i));
			}, btn->lifetime());

			selected->changes() | rpl::on_next([=] {
				btn->update();
			}, btn->lifetime());

			btn->setClickedCallback([=] {
				*selected = i;
				SetShapeForPeerType(type, i);
				if (onPicked) {
					onPicked(i);
				}
			});
		}

		grid->widthValue() | rpl::on_next([=](int w) {
			if (w <= 0) {
				return;
			}
			const auto avail = std::max(0, w - padX * 2 - gap * (kCols - 1));
			const auto cellW = std::max(style::ConvertScale(72), avail / kCols);
			const auto gridW = cellW * kCols + gap * (kCols - 1);
			const auto startX = std::max(padX, (w - gridW) / 2);
			for (auto i = 0; i < int(buttons->size()); ++i) {
				if (const auto btn = (*buttons)[i]) {
					const auto row = i / kCols;
					const auto col = i % kCols;
					btn->setGeometry(
						startX + col * (cellW + gap),
						padY + row * (cellH + gap),
						cellW,
						cellH);
				}
			}
		}, grid->lifetime());

		Ui::AddSkip(container, style::ConvertScale(8));
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowSettingsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"\u0424\u043E\u0440\u043C\u044B \u0430\u0432\u0430\u0442\u0430\u0440\u043E\u0432"_q
			: u"Avatar Shapes"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });
		const auto container = box->verticalLayout();

		Exd::Md3::AddSectionLabel(
			container,
			isRu ? u"\u0420\u0435\u0436\u0438\u043C \u043F\u043E ID"_q : u"Deterministic Mode"_q);
		const auto byIdCard = Exd::Md3::AddCard(container);
		Exd::Md3::AddCardToggle(
			byIdCard,
			isRu
				? u"\u0424\u043E\u0440\u043C\u0430 \u043F\u043E ID \u043F\u043E\u043B\u044C\u0437\u043E\u0432\u0430\u0442\u0435\u043B\u044F / \u0447\u0430\u0442\u0430"_q
				: u"Unique Shape per Peer ID"_q,
			ShapesByIdEnabled(),
			[](bool value) {
				SetShapesByIdEnabled(value);
			});

		Exd::Md3::AddSectionLabel(
			container,
			isRu ? u"\u0424\u043E\u0440\u043C\u0430 \u043F\u043E \u0442\u0438\u043F\u0443 \u0447\u0430\u0442\u0430"_q : u"Shape per Peer Type"_q);
		const auto card = Exd::Md3::AddCard(container);
		const std::array<PeerType, 5> types = {
			PeerType::User,
			PeerType::Bot,
			PeerType::Group,
			PeerType::Channel,
			PeerType::Self,
		};
		const auto rowHeight = style::ConvertScale(58);
		for (auto idx = 0; idx < int(types.size()); ++idx) {
			const auto type = types[idx];
			const auto isFirst = (idx == 0);
			const auto isLast = (idx + 1 == int(types.size()));
			const auto row = card->add(object_ptr<ReactiveTileButton>(card));
			row->setProperty("exd_md3_seg_row", true);
			row->resize(row->width(), rowHeight);
			row->setMinimumHeight(rowHeight);
			row->setMaximumHeight(rowHeight);

			const auto shapeState = row->lifetime().make_state<int>(
				ShapeForPeerType(type));
			const auto peerText = LocalizedPeerTypeName(type, isRu);

			row->paintRequest() | rpl::on_next([=] {
				auto p = QPainter(row);
				auto hq = PainterHighQualityEnabler(p);
				const auto md3On = Exd::Md3::Enabled();
				const auto tokens = Exd::Md3::CurrentSurfaceTokens();
				const auto full = QRectF(row->rect());

				QColor rowBg;
				if (md3On) {
					const auto gapHalf = style::ConvertScaleExact(1.0);
					const auto segRect = full.adjusted(
						0.,
						isFirst ? 0. : gapHalf,
						0.,
						isLast ? 0. : -gapHalf);
					const auto outerR = PeerCardOuterRadius();
					const auto innerR = float64(style::ConvertScale(4));
					const auto segPath = SegmentedRowPath(
						segRect,
						isFirst ? outerR : innerR,
						isLast ? outerR : innerR);
					rowBg = tokens.surfaceContainerLow;
					p.setPen(Qt::NoPen);
					p.fillPath(segPath, rowBg);
					if (row->isDown()) {
						p.fillPath(
							segPath,
							Exd::Md3::StateLayerColor(tokens.onSurface, Exd::Md3::StateLayer::Pressed));
					} else if (row->isOver()) {
						p.fillPath(
							segPath,
							Exd::Md3::StateLayerColor(tokens.onSurface, Exd::Md3::StateLayer::Hover));
					}
				} else {
					rowBg = (row->isDown() || row->isOver())
						? st::windowBgOver->c
						: st::windowBg->c;
					p.fillRect(full, rowBg);
					if (!isLast) {
						p.fillRect(
							QRectF(full.left(), full.bottom() - 1., full.width(), 1.),
							st::boxDividerBg->c);
					}
				}

				const auto padX = style::ConvertScale(16);
				const auto previewSide = float64(style::ConvertScale(34));
				const auto previewRect = QRectF(
					padX,
					(row->height() - previewSide) * 0.5,
					previewSide,
					previewSide);
				const auto accent = md3On ? tokens.primary : st::windowBgActive->c;
				PaintShapePreview(p, *shapeState, previewRect, accent);

				const auto textLeft = padX + int(previewSide) + style::ConvertScale(14);
				const auto textRight = row->width() - padX;
				const auto avail = std::max(0, textRight - textLeft);
				const auto titleFont = st::normalFont;
				const auto subFont = st::normalFont;
				const auto textGap = style::ConvertScale(2);
				const auto totalTextH = titleFont->height + textGap + subFont->height;
				const auto topY = (row->height() - totalTextH) / 2;

				p.setFont(titleFont);
				p.setPen(Exd::Md3::EnsureWcagAaBody(
					md3On ? tokens.onSurface : st::windowFg->c,
					rowBg));
				p.drawText(
					QRect(textLeft, topY, avail, titleFont->height),
					Qt::AlignLeft | Qt::AlignVCenter,
					titleFont->elided(peerText, avail));

				p.setFont(subFont);
				p.setPen(Exd::Md3::EnsureWcagAaBody(
					md3On ? tokens.onSurfaceVariant : st::windowSubTextFg->c,
					rowBg));
				p.drawText(
					QRect(textLeft, topY + titleFont->height + textGap, avail, subFont->height),
					Qt::AlignLeft | Qt::AlignVCenter,
					subFont->elided(ShapeName(*shapeState), avail));
			}, row->lifetime());

			const auto guardRow = QPointer<ReactiveTileButton>(row);
			row->setClickedCallback([=] {
				ShowShapePickerBox(controller, type, crl::guard(guardRow, [=](int picked) {
					*shapeState = picked;
					guardRow->update();
				}));
			});
		}

		Ui::AddSkip(container, style::ConvertScale(8));
		Ui::AddDividerText(
			container,
			rpl::single(isRu
				? u"\u041A\u043E\u043B\u044C\u0446\u0430 \u0438\u0441\u0442\u043E\u0440\u0438\u0439 \u0430\u0432\u0442\u043E\u043C\u0430\u0442\u0438\u0447\u0435\u0441\u043A\u0438 \u043F\u043E\u0432\u0442\u043E\u0440\u044F\u044E\u0442 \u0432\u044B\u0431\u0440\u0430\u043D\u043D\u0443\u044E \u0444\u043E\u0440\u043C\u0443 \u0430\u0432\u0430\u0442\u0430\u0440\u043A\u0438."_q
				: u"Choose from 44 Material Design 3 shapes. Story rings automatically match the active shape."_q));

		box->addLeftButton(rpl::single(isRu ? u"\u0421\u0431\u0440\u043E\u0441\u0438\u0442\u044C"_q : u"Reset"_q), [=] {
			SetShapesByIdEnabled(false);
			for (const auto type : types) {
				SetShapeForPeerType(type, kShapeCircle);
			}
			box->closeBox();
		});
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void AddSettingsRows(
		not_null<Ui::VerticalLayout*> container,
		not_null<Window::SessionController*> controller) {
	const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
	Ui::AddSubsectionTitle(
		container,
		rpl::single(isRu
			? u"\u0424\u043E\u0440\u043C\u044B \u0430\u0432\u0430\u0442\u0430\u0440\u043E\u0432 \u0438 \u043F\u0443\u0437\u044B\u0440\u0438"_q
			: u"Avatar Shapes & Bubbles"_q));

	const auto shapesBtn = container->add(
		object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(isRu
				? u"\u0424\u043E\u0440\u043C\u044B \u0430\u0432\u0430\u0442\u0430\u0440\u043E\u0432"_q
				: u"Avatar Shapes"_q),
			st::settingsButtonNoIcon));
	shapesBtn->setClickedCallback([=] {
		ShowSettingsBox(controller);
	});

	const auto glassBtn = container->add(
		object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(isRu
				? u"\u0421\u0442\u0435\u043A\u043B\u044F\u043D\u043D\u044B\u0435 \u043F\u0443\u0437\u044B\u0440\u0438 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0439"_q
				: u"Glass Message Bubbles"_q),
			st::settingsButtonNoIcon));
	glassBtn->setClickedCallback([=] {
		GlassBubbles::ShowSettingsBox(controller);
	});
}

} // namespace Exd::AvatarShapes

namespace Exd::GlassBubbles {
namespace {

[[nodiscard]] QPainterPath BuildBubblePath(
		const QRect &rect,
		Ui::BubbleRounding rounding) {
	using Corner = Ui::BubbleCornerRounding;
	const auto smallR = float64(Ui::BubbleRadiusSmall());
	const auto largeR = float64(Ui::BubbleRadiusLarge());
	const auto cornerRadius = [&](Corner c) -> float64 {
		switch (c) {
		case Corner::Large: return largeR;
		case Corner::Small: return smallR;
		case Corner::Tail: return smallR * 0.5;
		case Corner::None: return 0.;
		}
		return 0.;
	};
	const auto maxR = std::min(rect.width(), rect.height()) * 0.5;
	const auto tl = std::min(maxR, cornerRadius(rounding.topLeft));
	const auto tr = std::min(maxR, cornerRadius(rounding.topRight));
	const auto br = std::min(maxR, cornerRadius(rounding.bottomRight));
	const auto bl = std::min(maxR, cornerRadius(rounding.bottomLeft));

	const auto x = float64(rect.x());
	const auto y = float64(rect.y());
	const auto w = float64(rect.width());
	const auto h = float64(rect.height());

	QPainterPath path;
	path.moveTo(x + tl, y);
	path.lineTo(x + w - tr, y);
	if (tr > 0.) {
		path.arcTo(x + w - 2. * tr, y, 2. * tr, 2. * tr, 90., -90.);
	}
	path.lineTo(x + w, y + h - br);
	if (br > 0.) {
		path.arcTo(x + w - 2. * br, y + h - 2. * br, 2. * br, 2. * br, 0., -90.);
	}
	path.lineTo(x + bl, y + h);
	if (bl > 0.) {
		path.arcTo(x, y + h - 2. * bl, 2. * bl, 2. * bl, 270., -90.);
	}
	path.lineTo(x, y + tl);
	if (tl > 0.) {
		path.arcTo(x, y, 2. * tl, 2. * tl, 180., -90.);
	}
	path.closeSubpath();
	return path;
}

void BubbleBoxBlurPass(QImage &img, int boxRadius) {
	const auto w = img.width();
	const auto h = img.height();
	if (w < 2 || h < 2 || boxRadius < 1) {
		return;
	}
	const auto r = std::clamp(boxRadius, 1, 16);
	const auto div = 2 * r + 1;
	const auto half = div >> 1;
	std::vector<QRgb> buf(std::size_t(w) * std::size_t(h));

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

[[nodiscard]] QImage BlurBackdropPixmap(const QPixmap &source) {
	if (source.isNull() || source.width() <= 0 || source.height() <= 0) {
		return {};
	}
	const auto img = source.toImage().convertToFormat(
		QImage::Format_ARGB32_Premultiplied);
	const auto smallW = std::max(12, img.width() / 3);
	const auto smallH = std::max(12, img.height() / 3);
	auto down = img.scaled(
		smallW,
		smallH,
		Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation);
	BubbleBoxBlurPass(down, 3);
	BubbleBoxBlurPass(down, 3);
	return down.scaled(
		img.size(),
		Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation);
}

struct BlurredPatternCache {
	qint64 cacheKey = 0;
	QImage blurred;
};

[[nodiscard]] const QImage &CachedBlurredPattern(const QPixmap &pixmap) {
	static BlurredPatternCache cache;
	if (cache.cacheKey != pixmap.cacheKey()) {
		cache.cacheKey = pixmap.cacheKey();
		cache.blurred = BlurBackdropPixmap(pixmap);
	}
	return cache.blurred;
}

} // namespace

bool Enabled() {
	return Config::Instance().boolValue(u"glass_enabled"_q)
		&& Config::Instance().boolValue(u"glass_messages"_q);
}

int Opacity() {
	const auto val = Config::Instance().valueOf(u"glass_messages_opacity"_q);
	if (val.isUndefined() || val.isNull()) {
		return 65;
	}
	return std::clamp(val.toInt(65), 10, 95);
}

bool StrokeEnabled() {
	const auto val = Config::Instance().valueOf(u"glass_messages_stroke"_q);
	if (val.isUndefined() || val.isNull()) {
		return true;
	}
	return val.toBool(true);
}

void PaintGlassBubble(
		QPainter &p,
		const Ui::SimpleBubble &simple,
		const std::optional<QColor> &backgroundAverage) {
	const auto &g = simple.geometry;
	if (g.isEmpty()) {
		return;
	}

	const auto path = BuildBubblePath(g, simple.rounding);
	const auto &stm = simple.st->messageStyle(simple.outbg, simple.selected);
	const auto baseColor = stm.msgBg->c;
	const auto isDark = simple.st->dark();
	const auto opacityNorm = Opacity() / 100.;

	p.save();
	auto hq = PainterHighQualityEnabler(p);

	// Soft ambient drop shadow beneath glass bubble.
	if (simple.shadowed) {
		p.setPen(Qt::NoPen);
		auto shadowColor = QColor(0, 0, 0, isDark ? 42 : 24);
		p.setBrush(shadowColor);
		p.drawPath(path.translated(0., style::ConvertScaleExact(1.5)));
	}

	p.setClipPath(path, Qt::IntersectClip);

	// 1. Blurred wallpaper / pattern backdrop when available.
	if (simple.pattern
		&& !simple.pattern->pixmap.isNull()
		&& !simple.patternViewport.isEmpty()) {
		const auto &blurred = CachedBlurredPattern(simple.pattern->pixmap);
		if (!blurred.isNull()) {
			const auto vp = simple.patternViewport;
			p.drawImage(vp, blurred);
		}
	} else if (backgroundAverage.has_value()) {
		auto bgTint = *backgroundAverage;
		bgTint.setAlphaF(isDark ? 0.14 : 0.10);
		p.fillPath(path, bgTint);
	}

	// 2. Translucent frosted bubble fill using theme message tint.
	auto fillColor = baseColor;
	const auto minAlpha = isDark ? 0.18 : 0.26;
	const auto effectiveAlpha = simple.selected
		? std::clamp(opacityNorm * 0.75, 0.48, 0.72)
		: std::clamp(opacityNorm * (isDark ? 0.44 : 0.50), minAlpha, 0.62);
	fillColor.setAlphaF(effectiveAlpha);
	p.fillPath(path, fillColor);

	// 3. Liquid glass specular sheen gradient (top highlight + subtle bottom depth).
	QLinearGradient sheen(g.topLeft(), g.bottomLeft());
	if (isDark) {
		sheen.setColorAt(0.00, QColor(255, 255, 255, 38));
		sheen.setColorAt(0.32, QColor(255, 255, 255, 10));
		sheen.setColorAt(0.75, QColor(255, 255, 255, 0));
		sheen.setColorAt(1.00, QColor(255, 255, 255, 14));
	} else {
		sheen.setColorAt(0.00, QColor(255, 255, 255, 95));
		sheen.setColorAt(0.35, QColor(255, 255, 255, 28));
		sheen.setColorAt(0.80, QColor(255, 255, 255, 0));
		sheen.setColorAt(1.00, QColor(255, 255, 255, 36));
	}
	p.fillPath(path, sheen);

	p.restore();

	// 4. Crisp diagonal luminous rim stroke.
	if (StrokeEnabled()) {
		p.save();
		auto hqStroke = PainterHighQualityEnabler(p);
		QLinearGradient rimGrad(g.topLeft(), g.bottomRight());
		if (isDark) {
			rimGrad.setColorAt(0.0, QColor(255, 255, 255, 115));
			rimGrad.setColorAt(0.45, QColor(255, 255, 255, 28));
			rimGrad.setColorAt(1.0, QColor(255, 255, 255, 56));
		} else {
			auto edgeMid = st::windowFg->c;
			edgeMid.setAlpha(22);
			auto edgeSubtle = st::windowFg->c;
			edgeSubtle.setAlpha(36);
			rimGrad.setColorAt(0.0, QColor(255, 255, 255, 195));
			rimGrad.setColorAt(0.45, edgeMid);
			rimGrad.setColorAt(1.0, edgeSubtle);
		}
		p.setBrush(Qt::NoBrush);
		p.setPen(QPen(rimGrad, style::ConvertScaleExact(1.15)));
		p.drawPath(path);
		p.restore();
	}
}

void ShowSettingsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"\u0421\u0442\u0435\u043A\u043B\u044F\u043D\u043D\u044B\u0435 \u043F\u0443\u0437\u044B\u0440\u0438 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0439"_q
			: u"Glass Message Bubbles"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });
		const auto container = box->verticalLayout();

		Exd::Md3::AddSectionLabel(
			container,
			isRu ? u"\u041E\u0441\u043D\u043E\u0432\u043D\u044B\u0435"_q : u"General"_q);
		const auto toggleCard = Exd::Md3::AddCard(container);
		Exd::Md3::AddCardToggle(
			toggleCard,
			isRu
				? u"\u0412\u043A\u043B\u044E\u0447\u0438\u0442\u044C \u0441\u0442\u0435\u043A\u043B\u044F\u043D\u043D\u044B\u0435 \u043F\u0443\u0437\u044B\u0440\u0438"_q
				: u"Enable Glass Message Bubbles"_q,
			Enabled(),
			[](bool value) {
				if (value) {
					Config::Instance().setBool(u"glass_enabled"_q, true);
				}
				Config::Instance().setBool(u"glass_messages"_q, value);
				Exd::Md3::RepaintAll();
			});

		Exd::Md3::AddCardToggle(
			toggleCard,
			isRu
				? u"\u041F\u043E\u0434\u0441\u0432\u0435\u0442\u043A\u0430 \u043A\u0440\u043E\u043C\u043A\u0438 \u0441\u0442\u0435\u043A\u043B\u0430"_q
				: u"Glass Rim Highlight Stroke"_q,
			StrokeEnabled(),
			[](bool value) {
				Config::Instance().setBool(u"glass_messages_stroke"_q, value);
				Exd::Md3::RepaintAll();
			});

		Exd::Md3::AddSectionLabel(
			container,
			isRu ? u"\u041D\u0435\u043F\u0440\u043E\u0437\u0440\u0430\u0447\u043D\u043E\u0441\u0442\u044C"_q : u"Opacity"_q);
		const auto sliderCard = Exd::Md3::AddCard(container, 10);
		const auto opacityPrefix = isRu
			? u"\u041D\u0435\u043F\u0440\u043E\u0437\u0440\u0430\u0447\u043D\u043E\u0441\u0442\u044C \u043F\u0443\u0437\u044B\u0440\u0435\u0439: "_q
			: u"Bubble opacity: "_q;
		const auto opacityLabel = sliderCard->add(
			object_ptr<Ui::FlatLabel>(
				sliderCard,
				opacityPrefix + QString::number(Opacity()) + u"%"_q,
				st::defaultSubsectionTitle),
			style::margins(
				style::ConvertScale(16),
				style::ConvertScale(2),
				style::ConvertScale(16),
				style::ConvertScale(6)));
		const auto slider = sliderCard->add(
			object_ptr<Ui::MediaSlider>(sliderCard, st::settingsScale),
			style::margins(
				style::ConvertScale(16),
				style::ConvertScale(2),
				style::ConvertScale(16),
				style::ConvertScale(6)));
		slider->resize(st::settingsScale.seekSize);
		slider->setPseudoDiscrete(
			18, // 10%..95% in 5% steps
			[](int index) { return 10 + index * 5; },
			Opacity(),
			[=](int value) {
				opacityLabel->setText(
					opacityPrefix + QString::number(value) + u"%"_q);
				Config::Instance().setInt(u"glass_messages_opacity"_q, value);
				Exd::Md3::RepaintAll();
			});

		Ui::AddSkip(container, style::ConvertScale(8));
		Ui::AddDividerText(
			container,
			rpl::single(isRu
				? u"\u041E\u0442\u0440\u0438\u0441\u043E\u0432\u044B\u0432\u0430\u0435\u0442 \u043F\u0443\u0437\u044B\u0440\u0438 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0439 \u043A\u0430\u043A \u043C\u0430\u0442\u043E\u0432\u043E\u0435 \u0441\u0442\u0435\u043A\u043B\u043E \u0441 \u0431\u043B\u0438\u043A\u043E\u043C \u0438 \u043A\u043E\u043D\u0442\u0443\u0440\u043E\u043C."_q
				: u"Renders chat message bubbles with translucent frosted glass, specular sheen, and luminous rim highlights."_q));

		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace Exd::GlassBubbles
