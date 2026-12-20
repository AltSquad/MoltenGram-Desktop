/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "exd/molten_badge_3d.h"

#include "base/random.h"
#include "core/application.h"
#include "core/click_handler_types.h"
#include "core/core_settings.h"
#include "exd/exd_md3.h"
#include "lang/lang_instance.h"
#include "lang/lang_keys.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include "styles/palette.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

#include <QOpenGLBuffer>
#include <QOpenGLFramebufferObject>
#include <QOpenGLShader>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>

#include <QtCore/QDataStream>
#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtGui/QFont>
#include <QtGui/QFontMetricsF>
#include <QtGui/QLinearGradient>
#include <QtGui/QMatrix4x4>
#include <QtGui/QOffscreenSurface>
#include <QtGui/QOpenGLContext>
#include <QtGui/QOpenGLFunctions>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QSurfaceFormat>
#include <QtGui/QTextCharFormat>
#include <QtGui/QTextLayout>
#include <QtGui/QVector2D>
#include <QtGui/QVector3D>
#include <QtGui/QVector4D>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <list>

namespace Exd::Badge3D {
namespace {

// Geometry & shader resource paths (mirrored from Android assets via telegram.qrc).
constexpr auto kModelPath = ":/gui/models/molten_badge.binobj";
constexpr auto kVertexShaderPath = ":/gui/shaders/molten_badge_vertex.glsl";
constexpr auto kFragmentShaderPath = ":/gui/shaders/molten_badge_fragment.glsl";
constexpr auto kFlecksTexturePath = ":/gui/art/premium/flecks.png";
constexpr auto kBadgeBotUsername = "Altbadgebot";

// Camera & projection parameters matching Android GLIconRenderer.java.
constexpr auto kFovDeg = 53.13f;
constexpr auto kZNear = 1.f;
constexpr auto kZFar = 200.f;
constexpr auto kCameraZ = 100.f;
constexpr auto kDiffuse = 1.0f;
constexpr auto kNormalSpec = 0.04f;
constexpr auto kShimmerSpeed = 0.03; // ~0.0005 per 16ms frame (Icon3D.java).
constexpr auto kEnterAlphaDuration = 0.22; // 220ms fade-in (Icon3D.java).
constexpr auto kEnterScaleDuration = crl::time(420);
constexpr auto kEnterScaleStart = 0.68;

// Engraving mask constants matching Android MoltenBadgeEngraving.java 1:1.
constexpr auto kMaskSize = 1024;
constexpr auto kEngravingCenterX = 0.5974;
constexpr auto kEngravingCenterY = 0.5697;
constexpr auto kEngravingAngleDeg = 8.5;
constexpr auto kEngravingTextSize = 0.058;
constexpr auto kEngravingLetterSpacing = 0.12;
constexpr auto kEngravingBlurFactor = 0.0014;
constexpr auto kMaxEngravingCache = std::size_t(16);

// Animation & interaction constants matching GLIconTextureView.java.
constexpr auto kIdleDelay = crl::time(2000);
constexpr auto kBackDuration = crl::time(600);
constexpr auto kOvershootTension = 2.0;
constexpr auto kMaxPitch = 55.0;
constexpr auto kDragYawScale = 0.5;
constexpr auto kDragPitchScale = 0.25;
constexpr auto kInertiaDamping = 6.0;
constexpr auto kInertiaStopSpeed = 4.0;
constexpr auto kMaxFrameDelta = crl::time(66);
constexpr auto kTapSlopPx = 5.0;
constexpr auto kPi = 3.14159265358979323846;
constexpr auto kDegToRad = kPi / 180.0;

// StarParticlesView constants matching MoltenBadge3DView.java.
constexpr auto kParticleCount = 56;
constexpr auto kParticleLifeMin = crl::time(2000);
constexpr auto kParticleLifeRand = 1000;
constexpr auto kParticleAppearMs = 200.0;
constexpr auto kParticleFadeOutMs = 150.0;
constexpr auto kParticleFatness = 0.98;
constexpr auto kParticleDriftDp = 4.0;
constexpr auto kParticleDriftDivisor = 660.0;
constexpr auto kFlingRampMs = crl::time(600);
constexpr auto kFlingTotalMs = crl::time(2000);
constexpr auto kStarSizesDp = std::array{ 4.0, 12.0, 10.0 };
constexpr auto kStarRotationDegPerSec = std::array{ 9.0, 7.2, 6.0 };

// Software rasterizer maximum internal resolution to keep >60fps on headless/VM CPUs.
constexpr auto kMaxSoftwareSide = 220;

// Texture units matching Icon3D.java & MoltenBadgeEngraving.java.
constexpr auto kTexUnitMain = 0;
constexpr auto kTexUnitNormalMap = 1;
constexpr auto kTexUnitBackground = 2;
constexpr auto kTexUnitEngraving = 3;

struct Vertex {
	float px = 0.f;
	float py = 0.f;
	float pz = 0.f;
	float nx = 0.f;
	float ny = 0.f;
	float nz = 0.f;
	float u = 0.f;
	float v = 0.f;
};
static_assert(sizeof(Vertex) == 8 * sizeof(float));

struct BadgeMesh {
	std::vector<Vertex> vertices; // Unindexed triangles (3 vertices per tri).

	[[nodiscard]] bool empty() const {
		return vertices.empty();
	}
};

struct Vec3f {
	float x = 0.f;
	float y = 0.f;
	float z = 0.f;
};

[[nodiscard]] inline Vec3f operator+(Vec3f a, Vec3f b) {
	return { a.x + b.x, a.y + b.y, a.z + b.z };
}

[[nodiscard]] inline Vec3f operator*(Vec3f a, float s) {
	return { a.x * s, a.y * s, a.z * s };
}

[[nodiscard]] inline float Dot(Vec3f a, Vec3f b) {
	return a.x * b.x + a.y * b.y + a.z * b.z;
}

[[nodiscard]] inline Vec3f Normalize(Vec3f v) {
	const auto len2 = Dot(v, v);
	if (len2 <= 1e-12f) {
		return { 0.f, 0.f, 1.f };
	}
	const auto inv = 1.f / std::sqrt(len2);
	return { v.x * inv, v.y * inv, v.z * inv };
}

[[nodiscard]] inline float Pow128(float x) {
	const auto x2 = x * x;
	const auto x4 = x2 * x2;
	const auto x8 = x4 * x4;
	const auto x16 = x8 * x8;
	const auto x32 = x16 * x16;
	const auto x64 = x32 * x32;
	return x64 * x64;
}

[[nodiscard]] inline float Pow30(float x) {
	const auto x2 = x * x;
	const auto x4 = x2 * x2;
	const auto x8 = x4 * x4;
	const auto x16 = x8 * x8;
	return x16 * x8 * x4 * x2;
}

[[nodiscard]] bool IsRussian() {
	return Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
}

[[nodiscard]] QColor BlendColor(const QColor &a, const QColor &b, float t) {
	t = std::clamp(t, 0.f, 1.f);
	const auto inv = 1.f - t;
	return QColor::fromRgbF(
		a.redF() * inv + b.redF() * t,
		a.greenF() * inv + b.greenF() * t,
		a.blueF() * inv + b.blueF() * t,
		a.alphaF() * inv + b.alphaF() * t);
}

[[nodiscard]] float64 SampleCubicBezier(
		float64 p1x,
		float64 p1y,
		float64 p2x,
		float64 p2y,
		float64 x) {
	x = std::clamp(x, 0., 1.);
	auto lo = 0.;
	auto hi = 1.;
	auto t = x;
	for (auto i = 0; i < 14; ++i) {
		t = (lo + hi) * 0.5;
		const auto inv = 1. - t;
		const auto bx = 3. * inv * inv * t * p1x
			+ 3. * inv * t * t * p2x
			+ t * t * t;
		if (bx < x) {
			lo = t;
		} else {
			hi = t;
		}
	}
	const auto inv = 1. - t;
	return 3. * inv * inv * t * p1y
		+ 3. * inv * t * t * p2y
		+ t * t * t;
}

[[nodiscard]] float64 OvershootEase(float64 t) {
	const auto u = t - 1.;
	return u * u * ((kOvershootTension + 1.) * u + kOvershootTension) + 1.;
}

[[nodiscard]] float64 NormalizeAngle180(float64 deg) {
	auto a = std::fmod(deg, 360.);
	if (a > 180.) {
		a -= 360.;
	} else if (a < -180.) {
		a += 360.;
	}
	return a;
}

// Loads Android ObjLoader.java BINOBJ format (BigEndian IEEE-754 floats & int32 indices).
[[nodiscard]] std::shared_ptr<const BadgeMesh> LoadMoltenBadgeModel() {
	static const auto cached = []() -> std::shared_ptr<const BadgeMesh> {
		auto file = QFile(QString::fromLatin1(kModelPath));
		if (!file.open(QIODevice::ReadOnly)) {
			return std::make_shared<BadgeMesh>();
		}
		auto stream = QDataStream(&file);
		stream.setByteOrder(QDataStream::BigEndian);
		stream.setFloatingPointPrecision(QDataStream::SinglePrecision);

		const auto readInt = [&]() -> int {
			auto value = qint32(0);
			stream >> value;
			return (stream.status() == QDataStream::Ok && value >= 0)
				? int(value)
				: -1;
		};
		const auto readFloats = [&](int count) -> std::vector<float> {
			if (count < 0 || count > 10'000'000) {
				return {};
			}
			auto values = std::vector<float>(std::size_t(count));
			for (auto i = 0; i < count; ++i) {
				stream >> values[std::size_t(i)];
			}
			if (stream.status() != QDataStream::Ok) {
				return {};
			}
			return values;
		};

		const auto posCount = readInt();
		if (posCount <= 0 || (posCount % 3) != 0) {
			return std::make_shared<BadgeMesh>();
		}
		const auto positions = readFloats(posCount);
		if (positions.empty()) {
			return std::make_shared<BadgeMesh>();
		}

		const auto uvCount = readInt();
		if (uvCount < 0) {
			return std::make_shared<BadgeMesh>();
		}
		const auto uvs = (uvCount > 0) ? readFloats(uvCount) : std::vector<float>();
		if (uvCount > 0 && uvs.empty()) {
			return std::make_shared<BadgeMesh>();
		}

		const auto normCount = readInt();
		if (normCount <= 0 || (normCount % 3) != 0) {
			return std::make_shared<BadgeMesh>();
		}
		const auto normals = readFloats(normCount);
		if (normals.empty()) {
			return std::make_shared<BadgeMesh>();
		}

		const auto numFaces = readInt();
		if (numFaces <= 0 || numFaces > 5'000'000) {
			return std::make_shared<BadgeMesh>();
		}

		auto mesh = std::make_shared<BadgeMesh>();
		mesh->vertices.reserve(std::size_t(numFaces));
		for (auto i = 0; i < numFaces; ++i) {
			auto pIdx = qint32(0);
			auto tIdx = qint32(0);
			auto nIdx = qint32(0);
			stream >> pIdx >> tIdx >> nIdx;
			if (stream.status() != QDataStream::Ok) {
				return std::make_shared<BadgeMesh>();
			}
			const auto pBase = qint64(pIdx) * 3;
			const auto nBase = qint64(nIdx) * 3;
			if (pBase < 0
				|| pBase + 2 >= posCount
				|| nBase < 0
				|| nBase + 2 >= normCount) {
				return std::make_shared<BadgeMesh>();
			}
			const auto tBase = qint64(tIdx) * 2;
			const auto validUv = (tBase >= 0) && (tBase + 1 < uvCount);
			mesh->vertices.push_back(Vertex{
				.px = positions[std::size_t(pBase + 0)],
				.py = positions[std::size_t(pBase + 1)],
				.pz = positions[std::size_t(pBase + 2)],
				.nx = normals[std::size_t(nBase + 0)],
				.ny = normals[std::size_t(nBase + 1)],
				.nz = normals[std::size_t(nBase + 2)],
				.u = validUv ? uvs[std::size_t(tBase)] : 0.f,
				.v = validUv ? (1.f - uvs[std::size_t(tBase + 1)]) : 0.f,
			});
		}
		return mesh;
	}();
	return cached;
}

[[nodiscard]] const QImage &LoadFlecksImage() {
	static const auto image = []() -> QImage {
		auto img = QImage(QString::fromLatin1(kFlecksTexturePath));
		if (img.isNull()) {
			auto fallback = QImage(4, 4, QImage::Format_RGBA8888);
			fallback.fill(QColor(128, 128, 255, 255));
			return fallback;
		}
		return img.convertToFormat(QImage::Format_RGBA8888);
	}();
	return image;
}

[[nodiscard]] QByteArray ReadResourceText(const char *path) {
	auto file = QFile(QString::fromLatin1(path));
	if (!file.open(QIODevice::ReadOnly)) {
		return {};
	}
	return file.readAll();
}

// Adapts Android GLSL shaders to ES 2.0/3.0, Desktop GL 2.1, and Desktop GL 3.2/3.3+ Core.
// Preserves Icon3D.preprocessShader's RGB#xxxxxx replacement rule.
[[nodiscard]] QString PreprocessShader(
		const QByteArray &rawSource,
		bool isFragment,
		bool isEs,
		int glMajor,
		int glMinor,
		bool isCoreProfile) {
	auto code = QString::fromUtf8(rawSource);

	static const auto kRgbPattern = QRegularExpression(
		u"RGB#([0-9a-fA-F]{6})"_q);
	auto matchIt = kRgbPattern.globalMatch(code);
	auto replaced = QString();
	auto lastEnd = qsizetype(0);
	while (matchIt.hasNext()) {
		const auto m = matchIt.next();
		replaced += code.mid(lastEnd, m.capturedStart() - lastEnd);
		const auto hex = m.captured(1);
		bool okR = false;
		bool okG = false;
		bool okB = false;
		const auto r = hex.mid(0, 2).toInt(&okR, 16);
		const auto g = hex.mid(2, 2).toInt(&okG, 16);
		const auto b = hex.mid(4, 2).toInt(&okB, 16);
		if (okR && okG && okB) {
			replaced += u"vec3(%1, %2, %3)"_q
				.arg(r / 255.0, 0, 'f', 3)
				.arg(g / 255.0, 0, 'f', 3)
				.arg(b / 255.0, 0, 'f', 3);
		} else {
			replaced += m.captured(0);
		}
		lastEnd = m.capturedEnd();
	}
	replaced += code.mid(lastEnd);
	code = std::move(replaced);

	const auto versionNum = glMajor * 100 + glMinor * 10;
	if (isEs) {
		return code;
	}

	static const auto kPrecisionLine = QRegularExpression(
		u"^\\s*precision\\s+(highp|mediump|lowp)\\s+float\\s*;\\s*$"_q,
		QRegularExpression::MultilineOption);
	code.replace(kPrecisionLine, QString());

	if (isCoreProfile && versionNum >= 320) {
		const auto header = (versionNum >= 330)
			? u"#version 330 core\n"_q
			: u"#version 150\n"_q;
		static const auto kAttr = QRegularExpression(u"\\battribute\\b"_q);
		static const auto kVary = QRegularExpression(u"\\bvarying\\b"_q);
		if (!isFragment) {
			code.replace(kAttr, u"in"_q);
			code.replace(kVary, u"out"_q);
			return header + code;
		}
		static const auto kTex2d = QRegularExpression(u"\\btexture2D\\b"_q);
		static const auto kFragColor = QRegularExpression(u"\\bgl_FragColor\\b"_q);
		code.replace(kVary, u"in"_q);
		code.replace(kTex2d, u"texture"_q);
		code.replace(kFragColor, u"moltenFragColor"_q);
		return header + u"out vec4 moltenFragColor;\n"_q + code;
	}

	// Desktop OpenGL 2.1 / Compatibility profile (GLSL 1.20).
	return u"#version 120\n"_q + code;
}

// Fast separable alpha-only Gaussian approximation over a dirty bounding rect.
void BlurMaskAlphaBox(QImage &image, const QRect &dirty, int radius) {
	if (radius <= 0 || dirty.isEmpty()) {
		return;
	}
	const auto bounds = dirty.intersected(image.rect());
	const auto w = bounds.width();
	const auto h = bounds.height();
	if (w <= 0 || h <= 0) {
		return;
	}
	auto tmp = std::vector<uint8_t>(std::size_t(w) * std::size_t(h), 0);
	const auto span = radius * 2 + 1;

	// Pass 1: horizontal (image -> tmp).
	for (auto y = 0; y < h; ++y) {
		const auto *line = image.constScanLine(bounds.y() + y)
			+ bounds.x() * 4;
		auto sum = 0;
		for (auto k = -radius; k <= radius; ++k) {
			const auto cx = std::clamp(k, 0, w - 1);
			sum += int(line[cx * 4 + 3]);
		}
		auto *dst = tmp.data() + std::size_t(y) * std::size_t(w);
		for (auto x = 0; x < w; ++x) {
			dst[x] = uint8_t(std::clamp(sum / span, 0, 255));
			const auto removeX = std::clamp(x - radius, 0, w - 1);
			const auto addX = std::clamp(x + radius + 1, 0, w - 1);
			sum += int(line[addX * 4 + 3]) - int(line[removeX * 4 + 3]);
		}
	}

	// Pass 2: vertical (tmp -> image), writing white RGB + blurred alpha.
	for (auto x = 0; x < w; ++x) {
		auto sum = 0;
		for (auto k = -radius; k <= radius; ++k) {
			const auto cy = std::clamp(k, 0, h - 1);
			sum += int(tmp[std::size_t(cy) * std::size_t(w) + std::size_t(x)]);
		}
		for (auto y = 0; y < h; ++y) {
			auto *dst = image.scanLine(bounds.y() + y)
				+ (bounds.x() + x) * 4;
			const auto alpha = uint8_t(std::clamp(sum / span, 0, 255));
			dst[0] = 255;
			dst[1] = 255;
			dst[2] = 255;
			dst[3] = alpha;
			const auto removeY = std::clamp(y - radius, 0, h - 1);
			const auto addY = std::clamp(y + radius + 1, 0, h - 1);
			sum += int(tmp[std::size_t(addY) * std::size_t(w) + std::size_t(x)])
				- int(tmp[std::size_t(removeY) * std::size_t(w) + std::size_t(x)]);
		}
	}
}

// Bilinear sampler for RGBA8888 images matching GL_LINEAR.
[[nodiscard]] inline QRgb SampleBilinearRgba(
		const uchar *bits,
		int width,
		int height,
		int bytesPerLine,
		float u,
		float v,
		bool repeat,
		float &outR,
		float &outG,
		float &outB,
		float &outA) {
	if (repeat) {
		u = u - std::floor(u);
		v = v - std::floor(v);
	} else {
		u = std::clamp(u, 0.f, 1.f);
		v = std::clamp(v, 0.f, 1.f);
	}
	const auto fx = u * float(width) - 0.5f;
	const auto fy = v * float(height) - 0.5f;
	auto x0 = int(std::floor(fx));
	auto y0 = int(std::floor(fy));
	const auto tx = fx - float(x0);
	const auto ty = fy - float(y0);
	auto x1 = x0 + 1;
	auto y1 = y0 + 1;
	if (repeat) {
		x0 = ((x0 % width) + width) % width;
		x1 = ((x1 % width) + width) % width;
		y0 = ((y0 % height) + height) % height;
		y1 = ((y1 % height) + height) % height;
	} else {
		x0 = std::clamp(x0, 0, width - 1);
		x1 = std::clamp(x1, 0, width - 1);
		y0 = std::clamp(y0, 0, height - 1);
		y1 = std::clamp(y1, 0, height - 1);
	}
	const auto *p00 = bits + y0 * bytesPerLine + x0 * 4;
	const auto *p10 = bits + y0 * bytesPerLine + x1 * 4;
	const auto *p01 = bits + y1 * bytesPerLine + x0 * 4;
	const auto *p11 = bits + y1 * bytesPerLine + x1 * 4;
	const auto w00 = (1.f - tx) * (1.f - ty) * (1.f / 255.f);
	const auto w10 = tx * (1.f - ty) * (1.f / 255.f);
	const auto w01 = (1.f - tx) * ty * (1.f / 255.f);
	const auto w11 = tx * ty * (1.f / 255.f);
	outR = p00[0] * w00 + p10[0] * w10 + p01[0] * w01 + p11[0] * w11;
	outG = p00[1] * w00 + p10[1] * w10 + p01[1] * w01 + p11[1] * w11;
	outB = p00[2] * w00 + p10[2] * w10 + p01[2] * w01 + p11[2] * w11;
	outA = p00[3] * w00 + p10[3] * w10 + p01[3] * w01 + p11[3] * w11;
	return 0;
}

[[nodiscard]] inline float SampleMaskAlpha(
		const QImage &mask,
		float u,
		float v) {
	if (mask.isNull()) {
		return 0.f;
	}
	float r = 0.f, g = 0.f, b = 0.f, a = 0.f;
	SampleBilinearRgba(
		mask.constBits(),
		mask.width(),
		mask.height(),
		mask.bytesPerLine(),
		u,
		v,
		false,
		r, g, b, a);
	return a;
}

[[nodiscard]] QImage MakeSolidImage(int size, const QColor &color) {
	auto image = QImage(size, size, QImage::Format_RGBA8888);
	image.fill(color);
	return image;
}

[[nodiscard]] QImage RenderStarSprite(int sizePx, const QColor &color) {
	const auto s = std::max(sizePx, 6);
	auto image = QImage(s, s, QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::transparent);
	{
		auto p = QPainter(&image);
		p.setRenderHint(QPainter::Antialiasing, true);
		const auto half = s * 0.5;
		const auto mid = half * kParticleFatness;
		auto path = QPainterPath();
		path.moveTo(0., half);
		path.lineTo(mid, mid);
		path.lineTo(half, 0.);
		path.lineTo(s - mid, mid);
		path.lineTo(s, half);
		path.lineTo(s - mid, s - mid);
		path.lineTo(half, s);
		path.lineTo(mid, s - mid);
		path.closeSubpath();

		auto fillColor = color;
		fillColor.setAlpha(200);
		p.setPen(Qt::NoPen);
		p.setBrush(fillColor);
		p.drawPath(path);
	}
	// Soft glow halo matching Android StarParticlesView useBlur=true.
	auto blurred = image.convertToFormat(QImage::Format_RGBA8888);
	const auto radius = std::clamp(s / 8, 1, 2);
	auto tmp = std::vector<uint8_t>(
		std::size_t(s) * std::size_t(s),
		0);
	const auto span = radius * 2 + 1;
	for (auto y = 0; y < s; ++y) {
		const auto *line = blurred.constScanLine(y);
		auto sum = 0;
		for (auto k = -radius; k <= radius; ++k) {
			sum += int(line[std::clamp(k, 0, s - 1) * 4 + 3]);
		}
		for (auto x = 0; x < s; ++x) {
			tmp[std::size_t(y) * std::size_t(s) + std::size_t(x)]
				= uint8_t(std::clamp(sum / span, 0, 255));
			sum += int(line[std::clamp(x + radius + 1, 0, s - 1) * 4 + 3])
				- int(line[std::clamp(x - radius, 0, s - 1) * 4 + 3]);
		}
	}
	const auto cr = color.red();
	const auto cg = color.green();
	const auto cb = color.blue();
	for (auto x = 0; x < s; ++x) {
		auto sum = 0;
		for (auto k = -radius; k <= radius; ++k) {
			sum += int(tmp[std::size_t(std::clamp(k, 0, s - 1)) * std::size_t(s)
				+ std::size_t(x)]);
		}
		for (auto y = 0; y < s; ++y) {
			const auto a = std::clamp(sum / span, 0, 255);
			auto *dst = blurred.scanLine(y) + x * 4;
			dst[0] = uint8_t(cr);
			dst[1] = uint8_t(cg);
			dst[2] = uint8_t(cb);
			dst[3] = uint8_t(a);
			sum += int(tmp[std::size_t(std::clamp(y + radius + 1, 0, s - 1)) * std::size_t(s)
				+ std::size_t(x)])
				- int(tmp[std::size_t(std::clamp(y - radius, 0, s - 1)) * std::size_t(s)
				+ std::size_t(x)]);
		}
	}
	return blurred.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

[[nodiscard]] QColor ResolveContrastText(const QColor &bg) {
	const auto darkInk = QColor(0, 0, 0);
	const auto lightInk = QColor(255, 255, 255);
	return (Exd::Md3::RelativeLuminance(bg) > 0.45) ? darkInk : lightInk;
}

[[nodiscard]] QString BuildRoleSuffix(
		const QString &role,
		bool isChat,
		bool ru) {
	const auto upper = role.trimmed().toUpper();
	if (upper == u"OFFICIAL"_q || isChat) {
		return ru
			? u" \u2014 \u043E\u0444\u0438\u0446\u0438\u0430\u043B\u044C\u043D\u044B\u0439 \u0440\u0435\u0441\u0443\u0440\u0441 AltSquad"_q
			: u" \u2014 official AltSquad resource"_q;
	}
	if (upper == u"DEVELOPER"_q || upper == u"DEV"_q) {
		return ru
			? u" \u0440\u0430\u0437\u0440\u0430\u0431\u0430\u0442\u044B\u0432\u0430\u0435\u0442 MoltenGram"_q
			: u" develops MoltenGram"_q;
	}
	if (upper == u"DESIGNER"_q) {
		return ru
			? u" \u0441\u043E\u0437\u0434\u0430\u0451\u0442 \u0434\u0438\u0437\u0430\u0439\u043D MoltenGram"_q
			: u" designs MoltenGram"_q;
	}
	if (upper == u"PLUGIN_DEV"_q) {
		return ru
			? u" \u0441\u043E\u0437\u0434\u0430\u0451\u0442 \u043F\u043B\u0430\u0433\u0438\u043D\u044B \u0434\u043B\u044F MoltenGram"_q
			: u" builds plugins for MoltenGram"_q;
	}
	return ru
		? u" \u043F\u043E\u043C\u043E\u0433\u0430\u0435\u0442 \u0440\u0430\u0437\u0432\u0438\u0442\u0438\u044E AltSquad"_q
		: u" supports AltSquad"_q;
}

} // namespace

// Exact HSV shift matching MoltenBadge3DView.shiftColor().
QColor ShiftColor(
		const QColor &color,
		float hueShift,
		float saturationScale,
		float valueScale) {
	float h = 0.f;
	float s = 0.f;
	float v = 0.f;
	float a = 1.f;
	color.getHsvF(&h, &s, &v, &a);
	if (h < 0.f) {
		h = 0.f;
	}
	h = std::fmod(h * 360.f + hueShift + 360.f, 360.f) / 360.f;
	s = std::clamp(s * saturationScale, 0.f, 1.f);
	v = std::clamp(v * valueScale, 0.f, 1.f);
	return QColor::fromHsvF(h, s, v, std::clamp(a, 0.f, 1.f)).toRgb();
}

// Exact dynamic engraving mask matching MoltenBadgeEngraving.createMask().
QImage CreateEngravingMask(const QString &text) {
	const auto trimmed = text.trimmed();
	if (trimmed.isEmpty()) {
		return QImage();
	}

	struct CacheEntry {
		QString text;
		QImage mask;
	};
	static auto cache = std::list<CacheEntry>();
	for (auto it = cache.begin(); it != cache.end(); ++it) {
		if (it->text == trimmed) {
			if (it != cache.begin()) {
				cache.splice(cache.begin(), cache, it);
			}
			return it->mask;
		}
	}

	auto image = QImage(kMaskSize, kMaskSize, QImage::Format_RGBA8888);
	image.fill(Qt::transparent);
	auto dirty = QRect();
	{
		auto p = QPainter(&image);
		p.setRenderHint(QPainter::Antialiasing, true);
		p.setRenderHint(QPainter::TextAntialiasing, true);

		const auto pixelSize = kMaskSize * kEngravingTextSize;
		auto font = QFont();
		font.setBold(true);
		font.setPixelSize(std::max(1, int(std::lround(pixelSize))));
		font.setLetterSpacing(
			QFont::AbsoluteSpacing,
			kEngravingLetterSpacing * pixelSize);
		p.setFont(font);
		p.setPen(QColor(255, 255, 255, 255));

		const auto fm = QFontMetricsF(font);
		const auto textWidth = fm.horizontalAdvance(trimmed);
		const auto baselineOffset = (fm.ascent() - fm.descent()) * 0.5;
		const auto cx = kMaskSize * kEngravingCenterX;
		const auto cy = kMaskSize * kEngravingCenterY;

		p.translate(cx, cy);
		p.rotate(kEngravingAngleDeg);
		p.drawText(QPointF(-textWidth * 0.5, baselineOffset), trimmed);

		const auto pad = 18;
		const auto localRect = QRectF(
			-textWidth * 0.5 - pad,
			-fm.ascent() - pad,
			textWidth + pad * 2,
			fm.height() + pad * 2);
		dirty = p.transform().mapRect(localRect).toAlignedRect();
	}

	const auto blurRadius = std::max(
		1,
		int(std::lround(kMaskSize * kEngravingBlurFactor)));
	BlurMaskAlphaBox(image, dirty, blurRadius);
	BlurMaskAlphaBox(image, dirty, blurRadius);

	cache.push_front(CacheEntry{ .text = trimmed, .mask = image });
	while (cache.size() > kMaxEngravingCache) {
		cache.pop_back();
	}
	return image;
}

struct Widget::RendererData {
	std::shared_ptr<const BadgeMesh> mesh;
	std::unique_ptr<QOpenGLContext> context;
	std::unique_ptr<QOffscreenSurface> surface;
	std::unique_ptr<QOpenGLShaderProgram> program;
	std::unique_ptr<QOpenGLBuffer> vbo;
	std::unique_ptr<QOpenGLVertexArrayObject> vao;
	std::unique_ptr<QOpenGLFramebufferObject> msaaFbo;
	std::unique_ptr<QOpenGLFramebufferObject> resolveFbo;

	GLuint texMain = 0;
	GLuint texNormal = 0;
	GLuint texBg = 0;
	GLuint texEngraving = 0;
	bool engravingReady = false;

	int locMvp = -1;
	int locWorld = -1;
	int locTexMain = -1;
	int locTexNormal = -1;
	int locTexBg = -1;
	int locTexEngraving = -1;
	int locEngravingEnabled = -1;
	int locXOffset = -1;
	int locAlpha = -1;
	int locSpec1 = -1;
	int locSpec2 = -1;
	int locDiffuse = -1;
	int locNormalSpec = -1;
	int locGrad1 = -1;
	int locGrad2 = -1;
	int locNormalSpecColor = -1;
	int locSpecColor = -1;
	int locResolution = -1;
	int locGradPos = -1;

	bool glInitAttempted = false;
	bool glAvailable = false;
	QSize fboSize;

	// Scratch buffers for CPU software rasterizer fallback.
	QImage swImage;
	std::vector<float> swZBuffer;

	~RendererData() {
		releaseGl();
	}

	void releaseGl() {
		const auto canMakeCurrent = context
			&& surface
			&& surface->isValid()
			&& context->makeCurrent(surface.get());
		if (canMakeCurrent) {
			if (auto *f = context->functions()) {
				const GLuint ids[] = {
					texMain,
					texNormal,
					texBg,
					texEngraving,
				};
				for (const auto id : ids) {
					if (id) {
						f->glDeleteTextures(1, &id);
					}
				}
			}
			texMain = texNormal = texBg = texEngraving = 0;
			engravingReady = false;
			msaaFbo.reset();
			resolveFbo.reset();
			if (vao && vao->isCreated()) {
				vao->destroy();
			}
			vao.reset();
			if (vbo && vbo->isCreated()) {
				vbo->destroy();
			}
			vbo.reset();
			program.reset();
			context->doneCurrent();
		}
		texMain = texNormal = texBg = texEngraving = 0;
		engravingReady = false;
		msaaFbo.reset();
		resolveFbo.reset();
		vao.reset();
		vbo.reset();
		program.reset();
		surface.reset();
		context.reset();
		glAvailable = false;
		fboSize = QSize();
	}

	void uploadTexture(
			QOpenGLFunctions *f,
			GLuint &texId,
			const QImage &image,
			GLint wrapMode,
			int unit) {
		if (image.isNull()) {
			return;
		}
		const auto rgba = (image.format() == QImage::Format_RGBA8888)
			? image
			: image.convertToFormat(QImage::Format_RGBA8888);
		if (!texId) {
			f->glGenTextures(1, &texId);
		}
		f->glActiveTexture(GL_TEXTURE0 + unit);
		f->glBindTexture(GL_TEXTURE_2D, texId);
		f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrapMode);
		f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrapMode);
		f->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
		f->glTexImage2D(
			GL_TEXTURE_2D,
			0,
			GL_RGBA,
			rgba.width(),
			rgba.height(),
			0,
			GL_RGBA,
			GL_UNSIGNED_BYTE,
			rgba.constBits());
	}

	void bindVertexAttributes(QOpenGLFunctions *f) {
		Q_UNUSED(f);
		vbo->bind();
		const auto stride = int(sizeof(Vertex));
		program->enableAttributeArray("vPosition");
		program->setAttributeBuffer("vPosition", GL_FLOAT, 0, 3, stride);
		program->enableAttributeArray("a_Normal");
		program->setAttributeBuffer(
			"a_Normal",
			GL_FLOAT,
			int(3 * sizeof(float)),
			3,
			stride);
		program->enableAttributeArray("a_TexCoordinate");
		program->setAttributeBuffer(
			"a_TexCoordinate",
			GL_FLOAT,
			int(6 * sizeof(float)),
			2,
			stride);
	}

	bool ensureGlInitialized(const QColor &edgeColor) {
		if (glInitAttempted) {
			return glAvailable;
		}
		glInitAttempted = true;
		if (Core::App().settings().disableOpenGL() || !mesh || mesh->empty()) {
			return false;
		}

		auto fmt = QSurfaceFormat::defaultFormat();
		fmt.setAlphaBufferSize(8);
		fmt.setDepthBufferSize(24);
		fmt.setStencilBufferSize(0);
		fmt.setSamples(0);

		context = std::make_unique<QOpenGLContext>();
		context->setFormat(fmt);
		if (!context->create()) {
			releaseGl();
			return false;
		}

		surface = std::make_unique<QOffscreenSurface>();
		surface->setFormat(context->format());
		surface->create();
		if (!surface->isValid() || !context->makeCurrent(surface.get())) {
			releaseGl();
			return false;
		}

		auto *f = context->functions();
		if (!f) {
			context->doneCurrent();
			releaseGl();
			return false;
		}
		f->initializeOpenGLFunctions();

		const auto actualFmt = context->format();
		const auto isEs = context->isOpenGLES();
		const auto isCore = (actualFmt.profile() == QSurfaceFormat::CoreProfile);
		const auto rawVert = ReadResourceText(kVertexShaderPath);
		const auto rawFrag = ReadResourceText(kFragmentShaderPath);
		if (rawVert.isEmpty() || rawFrag.isEmpty()) {
			context->doneCurrent();
			releaseGl();
			return false;
		}

		const auto vertCode = PreprocessShader(
			rawVert,
			false,
			isEs,
			actualFmt.majorVersion(),
			actualFmt.minorVersion(),
			isCore);
		const auto fragCode = PreprocessShader(
			rawFrag,
			true,
			isEs,
			actualFmt.majorVersion(),
			actualFmt.minorVersion(),
			isCore);

		program = std::make_unique<QOpenGLShaderProgram>();
		if (!program->addShaderFromSourceCode(QOpenGLShader::Vertex, vertCode)
			|| !program->addShaderFromSourceCode(
				QOpenGLShader::Fragment,
				fragCode)
			|| !program->link()) {
			LOG(("MoltenBadge3D: shader failed: %1").arg(program->log()));
			context->doneCurrent();
			releaseGl();
			return false;
		}

		locMvp = program->uniformLocation("uMVPMatrix");
		locWorld = program->uniformLocation("world");
		locTexMain = program->uniformLocation("u_Texture");
		locTexNormal = program->uniformLocation("u_NormalMap");
		locTexBg = program->uniformLocation("u_BackgroundTexture");
		locTexEngraving = program->uniformLocation("u_Engraving");
		locEngravingEnabled = program->uniformLocation("engraving");
		locXOffset = program->uniformLocation("f_xOffset");
		locAlpha = program->uniformLocation("f_alpha");
		locSpec1 = program->uniformLocation("spec1");
		locSpec2 = program->uniformLocation("spec2");
		locDiffuse = program->uniformLocation("u_diffuse");
		locNormalSpec = program->uniformLocation("normalSpec");
		locGrad1 = program->uniformLocation("gradientColor1");
		locGrad2 = program->uniformLocation("gradientColor2");
		locNormalSpecColor = program->uniformLocation("normalSpecColor");
		locSpecColor = program->uniformLocation("specColor");
		locResolution = program->uniformLocation("resolution");
		locGradPos = program->uniformLocation("gradientPosition");

		vbo = std::make_unique<QOpenGLBuffer>(QOpenGLBuffer::VertexBuffer);
		if (!vbo->create() || !vbo->bind()) {
			context->doneCurrent();
			releaseGl();
			return false;
		}
		vbo->setUsagePattern(QOpenGLBuffer::StaticDraw);
		vbo->allocate(
			mesh->vertices.data(),
			int(mesh->vertices.size() * sizeof(Vertex)));

		vao = std::make_unique<QOpenGLVertexArrayObject>();
		if (vao->create()) {
			vao->bind();
			bindVertexAttributes(f);
			vao->release();
		} else {
			vao.reset();
		}
		vbo->release();

		uploadTexture(
			f,
			texMain,
			MakeSolidImage(4, QColor(255, 255, 255, 255)),
			GL_CLAMP_TO_EDGE,
			kTexUnitMain);
		uploadTexture(
			f,
			texNormal,
			LoadFlecksImage(),
			GL_REPEAT,
			kTexUnitNormalMap);
		uploadTexture(
			f,
			texBg,
			MakeSolidImage(50, edgeColor),
			GL_CLAMP_TO_EDGE,
			kTexUnitBackground);

		context->doneCurrent();
		glAvailable = true;
		return true;
	}

	bool ensureFbos(const QSize &size) {
		if (fboSize == size && resolveFbo && resolveFbo->isValid()) {
			return true;
		}
		msaaFbo.reset();
		resolveFbo.reset();
		fboSize = size;

		auto resolveFmt = QOpenGLFramebufferObjectFormat();
		resolveFmt.setAttachment(QOpenGLFramebufferObject::Depth);
		resolveFmt.setSamples(0);
		resolveFbo = std::make_unique<QOpenGLFramebufferObject>(
			size,
			resolveFmt);
		if (!resolveFbo->isValid()) {
			resolveFbo.reset();
			fboSize = QSize();
			return false;
		}

		if (QOpenGLFramebufferObject::hasOpenGLFramebufferBlit()
			&& QOpenGLFramebufferObject::hasOpenGLFramebufferMultisample()) {
			auto msaaFmt = QOpenGLFramebufferObjectFormat();
			msaaFmt.setAttachment(QOpenGLFramebufferObject::Depth);
			msaaFmt.setSamples(4);
			auto candidate = std::make_unique<QOpenGLFramebufferObject>(
				size,
				msaaFmt);
			if (candidate->isValid()) {
				msaaFbo = std::move(candidate);
			}
		}
		return true;
	}

	QImage renderGl(
			int width,
			int height,
			const QMatrix4x4 &mvp,
			const QMatrix4x4 &world,
			const QColor &c1,
			const QColor &c2,
			const QColor &edge,
			bool edgeDirty,
			const QImage &engravingMask,
			bool engravingDirty,
			float xOffset,
			float alpha,
			bool night) {
		if (!ensureGlInitialized(edge)) {
			return {};
		}
		if (!context->makeCurrent(surface.get())) {
			releaseGl();
			return {};
		}
		auto *f = context->functions();
		const auto size = QSize(width, height);
		if (!ensureFbos(size)) {
			context->doneCurrent();
			releaseGl();
			return {};
		}

		if (edgeDirty) {
			uploadTexture(
				f,
				texBg,
				MakeSolidImage(50, edge),
				GL_CLAMP_TO_EDGE,
				kTexUnitBackground);
		}
		if (engravingDirty) {
			if (!engravingMask.isNull()) {
				uploadTexture(
					f,
					texEngraving,
					engravingMask,
					GL_CLAMP_TO_EDGE,
					kTexUnitEngraving);
				engravingReady = true;
			} else {
				engravingReady = false;
			}
		}

		auto *targetFbo = msaaFbo ? msaaFbo.get() : resolveFbo.get();
		targetFbo->bind();

		f->glViewport(0, 0, width, height);
		f->glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
		f->glClearColor(0.f, 0.f, 0.f, 0.f);
		f->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		f->glEnable(GL_DEPTH_TEST);
		f->glDepthFunc(GL_LESS);
		f->glDepthMask(GL_TRUE);
		f->glDisable(GL_CULL_FACE);
		f->glDisable(GL_BLEND);

		program->bind();
		program->setUniformValue(locMvp, mvp);
		program->setUniformValue(locWorld, world);
		program->setUniformValue(locXOffset, xOffset);
		program->setUniformValue(locAlpha, alpha);
		program->setUniformValue(locSpec1, night ? 1.0f : 2.0f);
		program->setUniformValue(locSpec2, night ? 0.2f : 0.13f);
		program->setUniformValue(locDiffuse, kDiffuse);
		program->setUniformValue(locNormalSpec, kNormalSpec);
		program->setUniformValue(
			locGrad1,
			QVector3D(c1.redF(), c1.greenF(), c1.blueF()));
		program->setUniformValue(
			locGrad2,
			QVector3D(c2.redF(), c2.greenF(), c2.blueF()));
		program->setUniformValue(
			locNormalSpecColor,
			QVector3D(1.f, 1.f, 1.f));
		program->setUniformValue(
			locSpecColor,
			QVector3D(1.f, 1.f, 1.f));
		program->setUniformValue(
			locResolution,
			QVector2D(float(width), float(height)));
		program->setUniformValue(
			locGradPos,
			QVector4D(0.f, 1.f, 0.f, 1.f));

		f->glActiveTexture(GL_TEXTURE0 + kTexUnitMain);
		f->glBindTexture(GL_TEXTURE_2D, texMain);
		program->setUniformValue(locTexMain, kTexUnitMain);

		f->glActiveTexture(GL_TEXTURE0 + kTexUnitNormalMap);
		f->glBindTexture(GL_TEXTURE_2D, texNormal);
		program->setUniformValue(locTexNormal, kTexUnitNormalMap);

		f->glActiveTexture(GL_TEXTURE0 + kTexUnitBackground);
		f->glBindTexture(GL_TEXTURE_2D, texBg);
		program->setUniformValue(locTexBg, kTexUnitBackground);

		if (engravingReady && texEngraving) {
			f->glActiveTexture(GL_TEXTURE0 + kTexUnitEngraving);
			f->glBindTexture(GL_TEXTURE_2D, texEngraving);
			program->setUniformValue(locTexEngraving, kTexUnitEngraving);
			program->setUniformValue(locEngravingEnabled, 1.0f);
		} else {
			program->setUniformValue(locEngravingEnabled, 0.0f);
		}

		if (vao && vao->isCreated()) {
			vao->bind();
		} else {
			bindVertexAttributes(f);
		}
		f->glDrawArrays(GL_TRIANGLES, 0, GLsizei(mesh->vertices.size()));
		if (vao && vao->isCreated()) {
			vao->release();
		} else {
			vbo->release();
		}
		program->release();
		targetFbo->release();

		if (msaaFbo) {
			const auto rect = QRect(0, 0, width, height);
			QOpenGLFramebufferObject::blitFramebuffer(
				resolveFbo.get(),
				rect,
				msaaFbo.get(),
				rect,
				GL_COLOR_BUFFER_BIT,
				GL_NEAREST);
		}

		auto image = resolveFbo->toImage(true);
		context->doneCurrent();
		return image;
	}

	// Real CPU software z-buffer rasterizer over molten_badge.binobj triangles.
	QImage renderSoftware(
			int width,
			int height,
			const QMatrix4x4 &mvp,
			const QMatrix4x4 &world,
			const QColor &c1,
			const QColor &c2,
			const QColor &edge,
			const QImage &engravingMask,
			float xOffset,
			float alpha,
			bool night) {
		if (!mesh || mesh->empty() || width <= 0 || height <= 0) {
			return {};
		}
		const auto scale = std::min(
			1.0,
			double(kMaxSoftwareSide) / double(std::max(width, height)));
		const auto rw = std::max(1, int(std::lround(width * scale)));
		const auto rh = std::max(1, int(std::lround(height * scale)));
		if (swImage.size() != QSize(rw, rh)) {
			swImage = QImage(rw, rh, QImage::Format_ARGB32_Premultiplied);
		}
		swImage.fill(0);
		const auto pixelCount = std::size_t(rw) * std::size_t(rh);
		if (swZBuffer.size() != pixelCount) {
			swZBuffer.resize(pixelCount);
		}
		std::fill(swZBuffer.begin(), swZBuffer.end(), 1.0f);

		const auto &flecks = LoadFlecksImage();
		const auto flecksBits = flecks.constBits();
		const auto flecksW = flecks.width();
		const auto flecksH = flecks.height();
		const auto flecksStride = flecks.bytesPerLine();
		const auto hasEngraving = !engravingMask.isNull();

		const auto spec1 = night ? 1.0f : 2.0f;
		const auto spec2 = night ? 0.2f : 0.13f;
		const auto c1r = float(c1.redF());
		const auto c1g = float(c1.greenF());
		const auto c1b = float(c1.blueF());
		const auto c2r = float(c2.redF());
		const auto c2g = float(c2.greenF());
		const auto c2b = float(c2.blueF());
		const auto egr = float(edge.redF());
		const auto egg = float(edge.greenF());
		const auto egb = float(edge.blueF());

		// Precompute exact GLSL lighting half-vectors once per frame.
		const auto viewDir = Vec3f{ 0.f, 0.f, 1.f };
		const auto angleW2 = Normalize(viewDir + Vec3f{ -400.f, 400.f, 400.f });
		const auto angleW4 = Normalize(viewDir + Vec3f{ 0.f, 0.f, 100.f });
		const auto angleWN = Normalize(viewDir + Vec3f{ 100.f, -200.f, 400.f });

		const auto *wm = world.constData();
		const auto worldVec = [&](Vec3f v) -> Vec3f {
			return Normalize({
				wm[0] * v.x + wm[4] * v.y + wm[8] * v.z,
				wm[1] * v.x + wm[5] * v.y + wm[9] * v.z,
				wm[2] * v.x + wm[6] * v.y + wm[10] * v.z,
			});
		};

		const auto *mm = mvp.constData();
		struct ClipVertex {
			float sx = 0.f;
			float sy = 0.f;
			float sz = 0.f;
			float invW = 0.f;
		};
		const auto project = [&](const Vertex &v, ClipVertex &out) -> bool {
			const auto cx = mm[0] * v.px + mm[4] * v.py + mm[8] * v.pz + mm[12];
			const auto cy = mm[1] * v.px + mm[5] * v.py + mm[9] * v.pz + mm[13];
			const auto cz = mm[2] * v.px + mm[6] * v.py + mm[10] * v.pz + mm[14];
			const auto cw = mm[3] * v.px + mm[7] * v.py + mm[11] * v.pz + mm[15];
			if (cw <= 0.1f) {
				return false;
			}
			const auto invW = 1.f / cw;
			const auto ndcX = cx * invW;
			const auto ndcY = cy * invW;
			const auto ndcZ = cz * invW;
			out.sx = (ndcX * 0.5f + 0.5f) * float(rw);
			out.sy = (0.5f - ndcY * 0.5f) * float(rh);
			out.sz = ndcZ * 0.5f + 0.5f;
			out.invW = invW;
			return true;
		};

		const auto &verts = mesh->vertices;
		const auto triCount = verts.size() / 3;
		const auto dEngrave = 1.5f / float(kMaskSize);
		const auto bumpScale = 0.0099f / (2.f * dEngrave);
		const auto alphaByte = uint8_t(std::clamp(alpha, 0.f, 1.f) * 255.f + 0.5f);
		const auto minDiffuse = 1.f - kDiffuse;

		for (std::size_t t = 0; t < triCount; ++t) {
			const auto &v0 = verts[t * 3 + 0];
			const auto &v1 = verts[t * 3 + 1];
			const auto &v2 = verts[t * 3 + 2];
			ClipVertex s0, s1, s2;
			if (!project(v0, s0) || !project(v1, s1) || !project(v2, s2)) {
				continue;
			}
			const auto area = (s1.sx - s0.sx) * (s2.sy - s0.sy)
				- (s2.sx - s0.sx) * (s1.sy - s0.sy);
			if (std::abs(area) < 1e-4f) {
				continue;
			}
			const auto invArea = 1.f / area;

			const auto minX = std::max(
				0,
				int(std::floor(std::min({ s0.sx, s1.sx, s2.sx }))));
			const auto maxX = std::min(
				rw - 1,
				int(std::ceil(std::max({ s0.sx, s1.sx, s2.sx }))));
			const auto minY = std::max(
				0,
				int(std::floor(std::min({ s0.sy, s1.sy, s2.sy }))));
			const auto maxY = std::min(
				rh - 1,
				int(std::ceil(std::max({ s0.sy, s1.sy, s2.sy }))));
			if (minX > maxX || minY > maxY) {
				continue;
			}

			for (auto py = minY; py <= maxY; ++py) {
				const auto fy = float(py) + 0.5f;
				auto *rowPixels = reinterpret_cast<QRgb*>(swImage.scanLine(py));
				const auto rowOff = std::size_t(py) * std::size_t(rw);
				for (auto px = minX; px <= maxX; ++px) {
					const auto fx = float(px) + 0.5f;
					const auto b0 = ((s1.sx - fx) * (s2.sy - fy)
						- (s2.sx - fx) * (s1.sy - fy)) * invArea;
					const auto b1 = ((s2.sx - fx) * (s0.sy - fy)
						- (s0.sx - fx) * (s2.sy - fy)) * invArea;
					const auto b2 = 1.f - b0 - b1;
					if (b0 < 0.f || b1 < 0.f || b2 < 0.f) {
						continue;
					}
					const auto z = b0 * s0.sz + b1 * s1.sz + b2 * s2.sz;
					if (z < 0.f || z > 1.f || z >= swZBuffer[rowOff + px]) {
						continue;
					}
					swZBuffer[rowOff + px] = z;

					const auto pw0 = b0 * s0.invW;
					const auto pw1 = b1 * s1.invW;
					const auto pw2 = b2 * s2.invW;
					const auto invIw = 1.f / (pw0 + pw1 + pw2);

					auto n = Vec3f{
						(pw0 * v0.nx + pw1 * v1.nx + pw2 * v2.nx) * invIw,
						(pw0 * v0.ny + pw1 * v1.ny + pw2 * v2.ny) * invIw,
						(pw0 * v0.nz + pw1 * v1.nz + pw2 * v2.nz) * invIw,
					};
					const auto uvU = (pw0 * v0.u + pw1 * v1.u + pw2 * v2.u) * invIw;
					const auto uvV = (pw0 * v0.v + pw1 * v1.v + pw2 * v2.v) * invIw;

					auto mask = 0.f;
					if (hasEngraving && n.z < -0.15f) {
						const auto eu = 1.f - uvU;
						const auto ev = uvV;
						mask = SampleMaskAlpha(engravingMask, eu, ev);
						const auto dx = SampleMaskAlpha(engravingMask, eu + dEngrave, ev)
							- SampleMaskAlpha(engravingMask, eu - dEngrave, ev);
						const auto dy = SampleMaskAlpha(engravingMask, eu, ev + dEngrave)
							- SampleMaskAlpha(engravingMask, eu, ev - dEngrave);
						n = Normalize(n + Vec3f{ -dx * bumpScale, -dy * bumpScale, 0.f });
					}

					const auto vNormalW = worldVec(n);
					float nr = 0.f, ng = 0.f, nb = 0.f, na = 0.f;
					SampleBilinearRgba(
						flecksBits,
						flecksW,
						flecksH,
						flecksStride,
						(uvU - xOffset) * 2.f,
						(uvV + xOffset) * 2.f,
						true,
						nr, ng, nb, na);
					const auto texNormal = Normalize({
						nr * 2.f - 1.f,
						ng * 2.f - 1.f,
						nb * 2.f - 1.f,
					});
					const auto finalNormal = Normalize(vNormalW + texNormal);

					const auto sc2 = Pow128(std::max(0.f, Dot(vNormalW, angleW2))) * spec1;
					const auto sc3 = Pow30(std::max(0.f, Dot(vNormalW, angleW4))) * spec2;
					const auto nsc1 = Pow128(std::max(0.f, Dot(finalNormal, angleWN))) * kNormalSpec;
					const auto nsc2 = Pow128(std::max(0.f, Dot(finalNormal, angleW2))) * kNormalSpec;
					const auto specSum = sc2 + sc3 + nsc1 + nsc2;

					const auto du = uvU - 1.f;
					const auto dv = uvV;
					const auto mixVal = std::sqrt(du * du + dv * dv);
					const auto gradR = c1r + (c2r - c1r) * mixVal + specSum;
					const auto gradG = c1g + (c2g - c1g) * mixVal + specSum;
					const auto gradB = c1b + (c2b - c1b) * mixVal + specSum;

					const auto diff = std::max(Dot(vNormalW, viewDir), minDiffuse);
					const auto engraveDark = (1.f - 0.14f * mask) * alpha;
					const auto fr = std::clamp((egr + (gradR - egr) * diff) * engraveDark, 0.f, 1.f);
					const auto fg = std::clamp((egg + (gradG - egg) * diff) * engraveDark, 0.f, 1.f);
					const auto fb = std::clamp((egb + (gradB - egb) * diff) * engraveDark, 0.f, 1.f);

					rowPixels[px] = qRgba(
						int(fr * 255.f + 0.5f),
						int(fg * 255.f + 0.5f),
						int(fb * 255.f + 0.5f),
						alphaByte);
				}
			}
		}
		return swImage;
	}
};

Widget::Widget(
	QWidget *parent,
	const QString &engravingText,
	QColor accentColor,
	QColor backgroundColor)
: RpWidget(parent)
, _engravingText(engravingText.trimmed())
, _explicitAccent(accentColor)
, _explicitBg(backgroundColor)
, _renderer(std::make_unique<RendererData>())
, _animation([=] { tick(); }) {
	_renderer->mesh = LoadMoltenBadgeModel();
	setAttribute(Qt::WA_TranslucentBackground, true);
	setCursor(Qt::OpenHandCursor);
	syncThemeColors(true);
	if (!_engravingText.isEmpty()) {
		_engravingMask = CreateEngravingMask(_engravingText);
		_engravingDirty = true;
	}
	_particles.resize(kParticleCount);
	style::PaletteChanged() | rpl::on_next([=] {
		syncThemeColors(false);
		update();
	}, lifetime());
}

Widget::~Widget() = default;

void Widget::setEngravingText(const QString &text) {
	const auto trimmed = text.trimmed();
	if (_engravingText == trimmed) {
		return;
	}
	_engravingText = trimmed;
	_engravingMask = trimmed.isEmpty() ? QImage() : CreateEngravingMask(trimmed);
	_engravingDirty = true;
	update();
}

void Widget::setThemeColors(QColor accentColor, QColor backgroundColor) {
	_explicitAccent = accentColor;
	_explicitBg = backgroundColor;
	syncThemeColors(true);
	update();
}

void Widget::syncThemeColors(bool force) {
	const auto accent = _explicitAccent.isValid()
		? _explicitAccent
		: st::windowBgActive->c;
	const auto bg = _explicitBg.isValid()
		? _explicitBg
		: st::boxBg->c;
	if (!force && accent == _accentColor && bg == _bgColor) {
		return;
	}
	_accentColor = accent;
	_bgColor = bg;
	_color1 = ShiftColor(accent, -10.f, 0.75f, 1.15f);
	_color2 = ShiftColor(accent, 18.f, 0.6f, 1.1f);
	_edgeColor = BlendColor(accent, bg, 0.5f);
	_night = Exd::Md3::RelativeLuminance(bg) < 0.5;
	_edgeColorDirty = true;
	if (_particleColor != accent) {
		_particleColor = accent;
		rebuildParticleSprites();
	}
}

void Widget::startEnterAnimation(float64 angle, crl::time delay) {
	cancelGestures();
	cancelIdle();
	_coasting = false;
	_showingBackHold = false;
	_enterAlpha = 0.;
	_enterScale = kEnterScaleStart;
	_enterScaleStart = crl::now();
	_enterAngle = angle;
	_yaw = angle;
	_pitch = 0.;
	_bob = 0.;
	_enterPending = true;
	_enterStartAt = crl::now() + std::max<crl::time>(0, delay);
	if (!isHidden() && !_paused && !_animation.animating()) {
		_lastFrame = crl::now();
		_animation.start();
	}
	update();
}

void Widget::flipToBack() {
	cancelGestures();
	cancelIdle();
	_coasting = false;
	const auto fromYaw = NormalizeAngle180(_yaw);
	const auto showingBack = isShowingBack();
	const auto targetYaw = showingBack ? 0. : 180.;
	_showingBackHold = !showingBack;
	auto g = Gesture();
	g.holdBack = !showingBack;
	g.tracks.push_back({
		.channel = Channel::Yaw,
		.values = { fromYaw, targetYaw },
		.duration = kBackDuration,
		.easing = Easing::Default,
	});
	g.tracks.push_back({
		.channel = Channel::Pitch,
		.values = { _pitch, 0. },
		.duration = kBackDuration,
		.easing = Easing::Overshoot,
	});
	playGesture(std::move(g));
	flingParticles(std::abs(targetYaw - fromYaw));
}

void Widget::setPaused(bool paused) {
	if (_paused == paused) {
		return;
	}
	_paused = paused;
	if (paused) {
		_pausedAt = crl::now();
		_animation.stop();
	} else {
		if (_pausedAt) {
			const auto delta = crl::now() - _pausedAt;
			if (_gesture) {
				_gesture->start += delta;
			}
			if (_idleAt) {
				_idleAt += delta;
			}
			if (_enterPending) {
				_enterStartAt += delta;
			}
			if (_enterScaleStart) {
				_enterScaleStart += delta;
			}
			if (_particleFlingStart) {
				_particleFlingStart += delta;
			}
			for (auto &pt : _particles) {
				pt.born += delta;
				pt.lifeTime += delta;
			}
			_pausedAt = 0;
		}
		if (!isHidden()) {
			_lastFrame = crl::now();
			_animation.start();
		}
	}
}

void Widget::setIdleAnimationEnabled(bool enabled) {
	_idleEnabled = enabled;
	if (enabled) {
		if (!_dragging && !_gesture && !_showingBackHold) {
			scheduleIdle(kIdleDelay);
		}
	} else {
		cancelIdle();
		cancelGestures();
	}
}

QColor Widget::color1() const {
	return _color1;
}

QColor Widget::color2() const {
	return _color2;
}

QColor Widget::edgeColor() const {
	return _edgeColor;
}

bool Widget::usingOpenGL() const {
	return _renderer && _renderer->glAvailable;
}

bool Widget::isShowingBack() const {
	return std::abs(NormalizeAngle180(_yaw)) > 90.;
}

void Widget::applyChannel(Channel channel, float64 value) {
	switch (channel) {
	case Channel::Yaw: _yaw = value; break;
	case Channel::Pitch: _pitch = value; break;
	case Channel::Bob: _bob = value; break;
	}
}

void Widget::playGesture(Gesture gesture) {
	gesture.start = crl::now();
	gesture.total = 0;
	for (const auto &track : gesture.tracks) {
		gesture.total = std::max(gesture.total, track.delay + track.duration);
	}
	cancelIdle();
	_gesture = std::move(gesture);
}

void Widget::cancelGestures() {
	_gesture.reset();
}

void Widget::scheduleIdle(crl::time delay) {
	if (!_idleEnabled || _showingBackHold) {
		_idleAt = 0;
		return;
	}
	_idleAt = crl::now() + delay;
}

void Widget::cancelIdle() {
	_idleAt = 0;
}

void Widget::startIdleGesture() {
	if (!_idleEnabled || _showingBackHold) {
		return;
	}
	if (_idleBag.empty()) {
		_idleBag = { 0, 1, 2, 3, 4 };
		for (auto i = int(_idleBag.size()) - 1; i > 0; --i) {
			std::swap(_idleBag[std::size_t(i)], _idleBag[std::size_t(base::RandomIndex(i + 1))]);
		}
	}
	const auto index = _idleBag.back();
	_idleBag.pop_back();
	switch (index) {
	case 0: pullAnimation(); break;
	case 1: slowFlipAnimation(); break;
	case 2: sleepAnimation(); break;
	default: flipAnimation(); break;
	}
}

void Widget::startBackAnimation(float64 targetYaw) {
	cancelGestures();
	const auto fromYaw = _yaw;
	const auto fromPitch = _pitch;
	const auto fromBob = _bob;
	auto g = Gesture();
	g.holdBack = (std::abs(targetYaw) > 90.);
	g.tracks.push_back({
		.channel = Channel::Yaw,
		.values = { fromYaw, targetYaw },
		.duration = kBackDuration,
		.easing = Easing::Overshoot,
	});
	g.tracks.push_back({
		.channel = Channel::Pitch,
		.values = { fromPitch, 0. },
		.duration = kBackDuration,
		.easing = Easing::Overshoot,
	});
	g.tracks.push_back({
		.channel = Channel::Bob,
		.values = { fromBob, 0. },
		.duration = kBackDuration,
		.easing = Easing::Overshoot,
	});
	playGesture(std::move(g));
	const auto sum = std::abs(fromYaw - targetYaw) + std::abs(fromPitch);
	if (sum > 0.) {
		flingParticles(sum);
	}
	if (!g.holdBack) {
		scheduleIdle(kIdleDelay);
	}
}

void Widget::pullAnimation() {
	const auto variant = base::RandomIndex(4);
	auto g = Gesture();
	if (variant == 0) {
		g.tracks.push_back({
			.channel = Channel::Pitch,
			.values = { 0., 48. },
			.duration = crl::time(2300),
			.easing = Easing::EaseOutQuint,
		});
		g.tracks.push_back({
			.channel = Channel::Pitch,
			.values = { 48., 0. },
			.delay = crl::time(2300),
			.duration = crl::time(500),
			.easing = Easing::Overshoot,
		});
	} else {
		const auto target = (variant == 2) ? -485. : 485.;
		g.tracks.push_back({
			.channel = Channel::Yaw,
			.values = { 0., target },
			.duration = crl::time(3000),
			.easing = Easing::EaseOutQuint,
		});
		g.tracks.push_back({
			.channel = Channel::Yaw,
			.values = { target, 0. },
			.delay = crl::time(3000),
			.duration = crl::time(1000),
			.easing = Easing::Overshoot,
		});
	}
	playGesture(std::move(g));
}

void Widget::slowFlipAnimation() {
	auto g = Gesture();
	g.tracks.push_back({
		.channel = Channel::Yaw,
		.values = { 0., 360. },
		.duration = crl::time(8000),
		.easing = Easing::Default,
	});
	playGesture(std::move(g));
}

void Widget::flipAnimation() {
	auto g = Gesture();
	g.tracks.push_back({
		.channel = Channel::Yaw,
		.values = { 0., 180. },
		.duration = crl::time(600),
		.easing = Easing::Default,
	});
	g.tracks.push_back({
		.channel = Channel::Yaw,
		.values = { 180., 360. },
		.delay = crl::time(2600),
		.duration = crl::time(600),
		.easing = Easing::Default,
	});
	playGesture(std::move(g));
}

void Widget::sleepAnimation() {
	auto g = Gesture();
	g.tracks.push_back({
		.channel = Channel::Yaw,
		.values = { 0., 184. },
		.duration = crl::time(600),
		.easing = Easing::EaseOut,
	});
	g.tracks.push_back({
		.channel = Channel::Pitch,
		.values = { 0., 50. },
		.duration = crl::time(600),
		.easing = Easing::EaseOut,
	});
	g.tracks.push_back({
		.channel = Channel::Yaw,
		.values = { 180., 0. },
		.delay = crl::time(10000),
		.duration = crl::time(800),
		.easing = Easing::Overshoot,
	});
	g.tracks.push_back({
		.channel = Channel::Pitch,
		.values = { 60., 0. },
		.delay = crl::time(10000),
		.duration = crl::time(800),
		.easing = Easing::Overshoot,
	});
	g.tracks.push_back({
		.channel = Channel::Bob,
		.values = { 0., 2., -3., 2., -1., 2., -3., 2., -1., 0. },
		.duration = crl::time(10000),
		.easing = Easing::Linear,
	});
	playGesture(std::move(g));
}

void Widget::tapTiltAnimation(const QPointF &pos) {
	cancelGestures();
	cancelIdle();
	_coasting = false;
	if (std::abs(NormalizeAngle180(_yaw)) > 10.) {
		_showingBackHold = false;
		startBackAnimation(0.);
		return;
	}
	const auto halfW = std::max(1., width() * 0.5);
	const auto halfH = std::max(1., height() * 0.5);
	const auto toYaw = (40. + double(base::RandomIndex(30)))
		* (halfW - pos.x()) / halfW;
	const auto toPitch = (40. + double(base::RandomIndex(30)))
		* (halfH - pos.y()) / halfH;

	auto g = Gesture();
	g.tracks.push_back({
		.channel = Channel::Yaw,
		.values = { _yaw, toYaw },
		.duration = crl::time(220),
		.easing = Easing::EaseOutQuint,
	});
	g.tracks.push_back({
		.channel = Channel::Yaw,
		.values = { toYaw, 0. },
		.delay = crl::time(220),
		.duration = crl::time(600),
		.easing = Easing::Overshoot,
	});
	g.tracks.push_back({
		.channel = Channel::Pitch,
		.values = { _pitch, toPitch },
		.duration = crl::time(220),
		.easing = Easing::EaseOutQuint,
	});
	g.tracks.push_back({
		.channel = Channel::Pitch,
		.values = { toPitch, 0. },
		.delay = crl::time(220),
		.duration = crl::time(600),
		.easing = Easing::Overshoot,
	});
	playGesture(std::move(g));
}

void Widget::rebuildParticleSprites() {
	const auto dpr = std::max(1, devicePixelRatio());
	_particleDpr = dpr;
	for (auto i = 0; i < 3; ++i) {
		const auto px = int(std::lround(style::ConvertScale(kStarSizesDp[i]) * dpr));
		auto sprite = RenderStarSprite(px, _particleColor);
		sprite.setDevicePixelRatio(dpr);
		_starSprites[std::size_t(i)] = std::move(sprite);
	}
}

void Widget::updateParticlesBounds(const QSize &size) {
	if (size.isEmpty() || _particleSize == size) {
		return;
	}
	_particleSize = size;
	const auto now = crl::now();
	for (auto &pt : _particles) {
		respawnParticle(pt, now, true);
	}
}

void Widget::respawnParticle(Particle &pt, crl::time now, bool initial) {
	const auto w = std::max(1., double(_particleSize.width()));
	const auto h = std::max(1., double(_particleSize.height()));
	const auto cx = w * 0.5;
	const auto cy = h * 0.5;
	const auto maxR = std::min(w, h) * 0.44;
	const auto r = (double(base::RandomIndex(1000)) / 1000.0) * maxR;
	const auto angle = double(base::RandomIndex(360)) * kDegToRad;
	pt.x = cx + std::sin(angle) * r;
	pt.y = cy + std::cos(angle) * r;
	const auto outAngle = std::atan2(pt.y - cy, pt.x - cx);
	pt.vx = std::cos(outAngle);
	pt.vy = std::sin(outAngle);
	pt.starIndex = base::RandomIndex(3);
	pt.born = now;
	pt.lifeTime = now + kParticleLifeMin + base::RandomIndex(kParticleLifeRand);
	if (initial) {
		const auto frac = double(base::RandomIndex(1000)) / 1000.0;
		const auto span = pt.lifeTime - pt.born;
		pt.born -= crl::time(span * frac);
		pt.lifeTime = pt.born + span;
		pt.inProgress = 1.0;
	} else {
		pt.inProgress = 0.0;
	}
	pt.alpha = (50 + base::RandomIndex(50)) / 100.0;
	pt.twinklePhase = (double(base::RandomIndex(628)) / 100.0);
}

void Widget::flingParticles(float64 sum) {
	_particleFlingMax = (sum < 60.) ? 5. : (sum < 180.) ? 9. : 15.;
	_particleFlingStart = crl::now();
}

void Widget::stepParticles(crl::time now, float64 dt) {
	if (_particleSize.isEmpty()) {
		return;
	}
	if (_particleFlingStart) {
		const auto elapsed = now - _particleFlingStart;
		if (elapsed >= kFlingTotalMs) {
			_particleSpeedScale = 1.;
			_particleFlingStart = 0;
		} else if (elapsed < kFlingRampMs) {
			const auto t = double(elapsed) / double(kFlingRampMs);
			_particleSpeedScale = 1. + (_particleFlingMax - 1.) * t;
		} else {
			const auto t = double(elapsed - kFlingRampMs)
				/ double(kFlingTotalMs - kFlingRampMs);
			_particleSpeedScale = _particleFlingMax
				+ (1. - _particleFlingMax) * t;
		}
	}

	for (auto i = 0; i < 3; ++i) {
		_starAngles[std::size_t(i)] += kStarRotationDegPerSec[std::size_t(i)] * dt;
		if (_starAngles[std::size_t(i)] >= 360.) {
			_starAngles[std::size_t(i)] -= 360.;
		}
	}

	const auto pad = style::ConvertScale(15.);
	const auto bounds = QRectF(
		-pad,
		-pad,
		_particleSize.width() + pad * 2.,
		_particleSize.height() + pad * 2.);
	const auto speed = style::ConvertScale(kParticleDriftDp)
		* ((dt * 1000.) / kParticleDriftDivisor)
		* _particleSpeedScale;

	for (auto &pt : _particles) {
		pt.x += pt.vx * speed;
		pt.y += pt.vy * speed;
		if (pt.inProgress < 1.) {
			pt.inProgress = std::min(1., pt.inProgress + (dt * 1000.) / kParticleAppearMs);
		}
		if (now > pt.lifeTime || !bounds.contains(pt.x, pt.y)) {
			respawnParticle(pt, now, false);
		}
	}
}

void Widget::stepAnimations(crl::time now, float64 dt) {
	// Continuous specular shimmer sweep.
	_xOffset += dt * kShimmerSpeed;
	_xOffset -= std::floor(_xOffset);
	_timeSec += dt;

	// Entrance fade-in (220ms) + spring scale.
	if (_enterAlpha < 1.) {
		_enterAlpha = std::min(1., _enterAlpha + dt / kEnterAlphaDuration);
	}
	if (_enterScaleStart) {
		const auto elapsed = now - _enterScaleStart;
		if (elapsed >= kEnterScaleDuration) {
			_enterScale = 1.;
			_enterScaleStart = 0;
		} else {
			const auto t = double(elapsed) / double(kEnterScaleDuration);
			_enterScale = kEnterScaleStart + (1. - kEnterScaleStart) * OvershootEase(t);
		}
	} else {
		_enterScale = 1.;
	}

	if (_enterPending && now >= _enterStartAt) {
		_enterPending = false;
		startBackAnimation(0.);
	}

	const auto easeValue = [](Easing easing, float64 t) -> float64 {
		switch (easing) {
		case Easing::Linear:
			return t;
		case Easing::Default:
			return SampleCubicBezier(0.25, 0.1, 0.25, 1.0, t);
		case Easing::EaseOut:
			return SampleCubicBezier(0.0, 0.0, 0.58, 1.0, t);
		case Easing::EaseOutQuint:
			return SampleCubicBezier(0.23, 1.0, 0.32, 1.0, t);
		case Easing::Overshoot:
			return OvershootEase(t);
		}
		return t;
	};
	const auto sampleTrack = [](const Track &track, float64 eased) -> float64 {
		const auto last = int(track.values.size()) - 1;
		if (last <= 0) {
			return track.values.empty() ? 0. : track.values.front();
		}
		if (last == 1) {
			return track.values[0] + eased * (track.values[1] - track.values[0]);
		}
		const auto pos = eased * last;
		const auto seg = std::clamp(int(std::floor(pos)), 0, last - 1);
		const auto local = pos - seg;
		return track.values[std::size_t(seg)]
			+ local * (track.values[std::size_t(seg + 1)] - track.values[std::size_t(seg)]);
	};

	if (_gesture) {
		const auto elapsed = now - _gesture->start;
		for (const auto &track : _gesture->tracks) {
			if (elapsed < track.delay) {
				continue;
			}
			const auto local = std::min(elapsed - track.delay, track.duration);
			const auto fraction = (track.duration > 0)
				? (double(local) / double(track.duration))
				: 1.;
			applyChannel(track.channel, sampleTrack(track, easeValue(track.easing, fraction)));
		}
		if (elapsed >= _gesture->total) {
			const auto holdBack = _gesture->holdBack;
			_gesture.reset();
			_showingBackHold = holdBack;
			_yaw = holdBack ? 180. : 0.;
			_pitch = 0.;
			_bob = 0.;
			if (!holdBack) {
				scheduleIdle(kIdleDelay);
			}
		}
	} else if (_coasting) {
		_yaw += _velYaw * dt;
		_pitch = std::clamp(_pitch + _velPitch * dt, -kMaxPitch, kMaxPitch);
		const auto decay = std::exp(-kInertiaDamping * dt);
		_velYaw *= decay;
		_velPitch *= decay;
		if (std::abs(_velYaw) < kInertiaStopSpeed
			&& std::abs(_velPitch) < kInertiaStopSpeed) {
			_coasting = false;
			_velYaw = _velPitch = 0.;
			const auto nearBack = std::abs(NormalizeAngle180(_yaw)) > 90.;
			_showingBackHold = nearBack;
			startBackAnimation(nearBack ? 180. : 0.);
		}
	} else if (_idleAt && now >= _idleAt && !_dragging && !_showingBackHold) {
		_idleAt = 0;
		startIdleGesture();
	}

	// Subtle continuous sinusoidal bob & tilt when not dragging.
	const auto idleTargetWeight = (_dragging || _coasting || _gesture) ? 0. : 1.;
	_idlePhase += dt;
	const auto blend = std::min(1., dt * 4.);
	const auto targetYaw = idleTargetWeight * std::sin(_idlePhase * 0.7) * 3.5;
	const auto targetPitch = idleTargetWeight * std::cos(_idlePhase * 0.9) * 2.0;
	const auto targetBob = idleTargetWeight * std::sin(_idlePhase * 1.6) * 0.9;
	_idleYaw += (targetYaw - _idleYaw) * blend;
	_idlePitch += (targetPitch - _idlePitch) * blend;
	_idleBob += (targetBob - _idleBob) * blend;
}

void Widget::tick() {
	if (_paused || isHidden()) {
		return;
	}
	const auto now = crl::now();
	const auto deltaMs = std::clamp(
		now - _lastFrame,
		crl::time(1),
		kMaxFrameDelta);
	_lastFrame = now;
	const auto dt = double(deltaMs) / 1000.0;

	stepAnimations(now, dt);
	stepParticles(now, dt);
	update();
}

void Widget::renderFrame(int pixelWidth, int pixelHeight, int dpr) {
	if (pixelWidth <= 0 || pixelHeight <= 0) {
		_cachedFrame = QImage();
		return;
	}
	const auto aspect = float(pixelWidth) / float(pixelHeight);
	auto projection = QMatrix4x4();
	projection.perspective(kFovDeg, aspect, kZNear, kZFar);

	auto view = QMatrix4x4();
	view.lookAt(
		QVector3D(0.f, 0.f, kCameraZ),
		QVector3D(0.f, 0.f, 0.f),
		QVector3D(0.f, 1.f, 0.f));

	auto world = QMatrix4x4();
	world.translate(0.f, float(_bob + _idleBob), 0.f);
	world.scale(float(_enterScale));
	world.rotate(float(-(_pitch + _idlePitch)), 1.f, 0.f, 0.f);
	world.rotate(float(-(_yaw + _idleYaw)), 0.f, 1.f, 0.f);

	const auto mvp = projection * view * world;
	auto frame = _renderer->renderGl(
		pixelWidth,
		pixelHeight,
		mvp,
		world,
		_color1,
		_color2,
		_edgeColor,
		_edgeColorDirty,
		_engravingMask,
		_engravingDirty,
		float(_xOffset),
		float(_enterAlpha),
		_night);
	if (!frame.isNull()) {
		_edgeColorDirty = false;
		_engravingDirty = false;
		frame.setDevicePixelRatio(dpr);
		_cachedFrame = std::move(frame);
		return;
	}

	auto swFrame = _renderer->renderSoftware(
		pixelWidth,
		pixelHeight,
		mvp,
		world,
		_color1,
		_color2,
		_edgeColor,
		_engravingMask,
		float(_xOffset),
		float(_enterAlpha),
		_night);
	_edgeColorDirty = false;
	_engravingDirty = false;
	if (!swFrame.isNull()) {
		swFrame.setDevicePixelRatio(1);
		_cachedFrame = std::move(swFrame);
	}
}

void Widget::paintParticles(QPainter &p) {
	if (_particleSize.isEmpty()) {
		return;
	}
	const auto dpr = std::max(1, devicePixelRatio());
	if (_particleDpr != dpr || _starSprites[0].isNull()) {
		rebuildParticleSprites();
	}
	const auto now = crl::now();
	const auto cx = width() * 0.5;
	const auto cy = height() * 0.5;

	p.save();
	for (const auto &pt : _particles) {
		const auto idx = std::clamp(pt.starIndex, 0, 2);
		const auto &sprite = _starSprites[std::size_t(idx)];
		if (sprite.isNull()) {
			continue;
		}
		const auto rotRad = _starAngles[std::size_t(idx)] * kDegToRad;
		const auto dx = pt.x - cx;
		const auto dy = pt.y - cy;
		const auto rx = cx + dx * std::cos(rotRad) - dy * std::sin(rotRad);
		const auto ry = cy + dx * std::sin(rotRad) + dy * std::cos(rotRad);

		auto outProgress = 0.;
		if (pt.lifeTime - now < 200) {
			outProgress = std::clamp(
				1. - double(pt.lifeTime - now) / kParticleFadeOutMs,
				0.,
				1.);
		}
		const auto twinkle = 0.72 + 0.28 * std::sin(_timeSec * 8.0 + pt.twinklePhase);
		const auto a = pt.alpha * (1. - outProgress) * twinkle * _enterAlpha;
		if (a <= 0.01) {
			continue;
		}
		const auto s = OvershootEase(pt.inProgress);
		const auto sw = double(sprite.width()) / double(sprite.devicePixelRatio());
		const auto sh = double(sprite.height()) / double(sprite.devicePixelRatio());
		p.save();
		p.translate(rx, ry);
		p.scale(s, s);
		p.setOpacity(std::clamp(a, 0., 1.));
		p.drawImage(QRectF(-sw * 0.5, -sh * 0.5, sw, sh), sprite);
		p.restore();
	}
	p.restore();
}

void Widget::paintEvent(QPaintEvent *e) {
	Q_UNUSED(e);
	if (width() <= 0 || height() <= 0) {
		return;
	}
	syncThemeColors(false);
	updateParticlesBounds(size());

	auto p = QPainter(this);
	p.setRenderHint(QPainter::Antialiasing, true);
	p.setRenderHint(QPainter::SmoothPixmapTransform, true);

	paintParticles(p);

	const auto badgeSide = std::min(
		width(),
		std::min(height(), style::ConvertScale(176)));
	const auto dpr = std::max(1, devicePixelRatio());
	const auto pixelSide = std::max(1, badgeSide * dpr);
	renderFrame(pixelSide, pixelSide, dpr);
	if (!_cachedFrame.isNull()) {
		const auto target = QRect(
			(width() - badgeSide) / 2,
			(height() - badgeSide) / 2,
			badgeSide,
			badgeSide);
		p.drawImage(target, _cachedFrame);
	}
}

void Widget::resizeEvent(QResizeEvent *e) {
	RpWidget::resizeEvent(e);
	updateParticlesBounds(size());
}

void Widget::showEvent(QShowEvent *e) {
	RpWidget::showEvent(e);
	if (!_paused) {
		_lastFrame = crl::now();
		if (!_enterPending && !_gesture && !_idleAt && _idleEnabled) {
			scheduleIdle(kIdleDelay);
		}
		if (!_animation.animating()) {
			_animation.start();
		}
	}
}

void Widget::hideEvent(QHideEvent *e) {
	_animation.stop();
	RpWidget::hideEvent(e);
}

void Widget::mousePressEvent(QMouseEvent *e) {
	if (e->button() != Qt::LeftButton) {
		RpWidget::mousePressEvent(e);
		return;
	}
	cancelGestures();
	cancelIdle();
	_coasting = false;
	_dragging = true;
	_dragMoved = false;
	_pressPos = e->position();
	_lastDragPos = e->position();
	_lastDragTime = crl::now();
	_velYaw = 0.;
	_velPitch = 0.;
	setCursor(Qt::ClosedHandCursor);
}

void Widget::mouseMoveEvent(QMouseEvent *e) {
	if (!_dragging) {
		RpWidget::mouseMoveEvent(e);
		return;
	}
	const auto pos = e->position();
	const auto delta = pos - _pressPos;
	if (!_dragMoved && std::hypot(delta.x(), delta.y()) >= kTapSlopPx) {
		_dragMoved = true;
	}
	const auto shift = pos - _lastDragPos;
	const auto now = crl::now();
	const auto dt = std::max(0.004, double(now - _lastDragTime) / 1000.0);
	const auto dYaw = -shift.x() * kDragYawScale;
	const auto dPitch = -shift.y() * kDragPitchScale;
	_yaw += dYaw;
	_pitch = std::clamp(_pitch + dPitch, -kMaxPitch, kMaxPitch);
	_velYaw = _velYaw * 0.4 + (dYaw / dt) * 0.6;
	_velPitch = _velPitch * 0.4 + (dPitch / dt) * 0.6;
	_lastDragPos = pos;
	_lastDragTime = now;
	update();
}

void Widget::mouseReleaseEvent(QMouseEvent *e) {
	if (!_dragging) {
		RpWidget::mouseReleaseEvent(e);
		return;
	}
	_dragging = false;
	setCursor(Qt::OpenHandCursor);
	if (!_dragMoved) {
		tapTiltAnimation(e->position());
		return;
	}
	const auto age = crl::now() - _lastDragTime;
	if (age < 120
		&& (std::abs(_velYaw) > kInertiaStopSpeed
			|| std::abs(_velPitch) > kInertiaStopSpeed)) {
		_velYaw = std::clamp(_velYaw, -540., 540.);
		_velPitch = std::clamp(_velPitch, -180., 180.);
		_coasting = true;
		flingParticles(std::abs(_velYaw) * 0.4 + std::abs(_velPitch) * 0.4);
	} else {
		const auto nearBack = std::abs(NormalizeAngle180(_yaw)) > 90.;
		_showingBackHold = nearBack;
		startBackAnimation(nearBack ? 180. : 0.);
	}
}

void Widget::mouseDoubleClickEvent(QMouseEvent *e) {
	if (e->button() == Qt::LeftButton) {
		flipToBack();
		return;
	}
	RpWidget::mouseDoubleClickEvent(e);
}

void ShowBadgeSheet(
		not_null<Window::SessionController*> controller,
		SheetInfo info) {
	const auto ru = IsRussian();
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setStyle(st::exdInstallBox);
		box->setWidth(std::max(style::ConvertScale(396), Exd::Md3::BoxWidth()));
		box->setNoContentMargin(true);
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		const auto tokens = Exd::Md3::CurrentSurfaceTokens();
		const auto accent = st::windowBgActive->c;
		const auto bg = st::boxBg->c;
		const auto c1 = ShiftColor(accent, -10.f, 0.75f, 1.15f);
		const auto c2 = ShiftColor(accent, 18.f, 0.6f, 1.1f);
		const auto midColor = BlendColor(c1, c2, 0.5f);

		const auto engravingText = (info.number > 0)
			? u"#%1"_q.arg(info.number)
			: u"ALTSQUAD"_q;

		// 1. 3D Badge Hero Header (real molten_badge.binobj + engraving + star particles).
		const auto heroWrap = content->add(
			object_ptr<Ui::RpWidget>(content),
			style::margins(0, style::ConvertScale(10), 0, 0));
		const auto badgeHeight = style::ConvertScale(196);
		heroWrap->setFixedHeight(badgeHeight);
		const auto badge = Ui::CreateChild<Widget>(
			heroWrap,
			engravingText,
			accent,
			bg);
		heroWrap->sizeValue() | rpl::on_next([=](QSize sz) {
			badge->setGeometry(0, 0, sz.width(), sz.height());
		}, badge->lifetime());

		// Subtle interaction hint under the 3D viewport.
		const auto hintText = ru
			? u"\u041F\u0435\u0440\u0435\u0442\u0430\u0441\u043A\u0438\u0432\u0430\u0439\u0442\u0435 \u0438\u043B\u0438 \u0434\u0432\u0430\u0436\u0434\u044B \u043D\u0430\u0436\u043C\u0438\u0442\u0435, \u0447\u0442\u043E\u0431\u044B \u043F\u0435\u0440\u0435\u0432\u0435\u0440\u043D\u0443\u0442\u044C"_q
			: u"Drag to rotate or double-click to flip"_q;
		const auto hintRow = content->add(
			object_ptr<Ui::RpWidget>(content),
			style::margins(style::ConvertScale(22), 0, style::ConvertScale(22), style::ConvertScale(8)));
		hintRow->setFixedHeight(style::ConvertScale(18));
		hintRow->paintRequest() | rpl::on_next([=] {
			auto p = QPainter(hintRow);
			p.setPen(tokens.onSurfaceVariant);
			p.setFont(st::normalFont);
			p.drawText(
				hintRow->rect(),
				Qt::AlignCenter,
				st::normalFont->elided(hintText, hintRow->width()));
		}, hintRow->lifetime());

		// 2. Gradient Number Pill matching MoltenBadgeSheet.createNumberPill().
		const auto pillText = (info.number > 0)
			? (ru
				? u"\u0411\u0435\u0439\u0434\u0436 #%1"_q.arg(info.number)
				: u"Badge #%1"_q.arg(info.number))
			: (ru
				? u"\u0411\u0435\u0439\u0434\u0436 AltSquad"_q
				: u"AltSquad Badge"_q);
		const auto pillWrap = content->add(
			object_ptr<Ui::RpWidget>(content),
			style::margins(0, 0, 0, style::ConvertScale(10)));
		const auto pillHeight = style::ConvertScale(26);
		pillWrap->setFixedHeight(pillHeight);
		pillWrap->paintRequest() | rpl::on_next([=] {
			auto p = QPainter(pillWrap);
			auto hq = PainterHighQualityEnabler(p);
			auto font = st::semiboldFont->f;
			font.setPixelSize(style::ConvertScale(13));
			p.setFont(font);
			const auto fm = QFontMetricsF(font);
			const auto padX = style::ConvertScale(12);
			const auto pw = fm.horizontalAdvance(pillText) + padX * 2.;
			const auto pr = QRectF(
				(pillWrap->width() - pw) * 0.5,
				0.,
				pw,
				double(pillHeight));
			auto grad = QLinearGradient(pr.topLeft(), pr.topRight());
			grad.setColorAt(0., c1);
			grad.setColorAt(1., c2);
			p.setPen(Qt::NoPen);
			p.setBrush(grad);
			p.drawRoundedRect(pr, pillHeight * 0.5, pillHeight * 0.5);
			p.setPen(ResolveContrastText(midColor));
			p.drawText(pr, Qt::AlignCenter, pillText);
		}, pillWrap->lifetime());

		// 3. Entity Title (accent bold name + role suffix), centered with wrapping.
		const auto safeName = info.entityName.trimmed().isEmpty()
			? (info.isChat
				? (ru ? u"\u0420\u0435\u0441\u0443\u0440\u0441"_q : u"Resource"_q)
				: (ru ? u"\u041F\u043E\u043B\u044C\u0437\u043E\u0432\u0430\u0442\u0435\u043B\u044C"_q : u"User"_q))
			: info.entityName.trimmed();
		const auto roleSuffix = BuildRoleSuffix(info.role, info.isChat, ru);
		const auto fullTitle = safeName + roleSuffix;
		const auto nameLen = int(safeName.size());
		const auto titlePadX = style::ConvertScale(22);

		auto titleFont = st::semiboldFont->f;
		titleFont.setPixelSize(style::ConvertScale(18));
		auto boldTitleFont = titleFont;
		boldTitleFont.setBold(true);

		const auto titleWidget = content->add(
			object_ptr<Ui::RpWidget>(content),
			style::margins(titlePadX, 0, titlePadX, style::ConvertScale(4)));
		const auto buildTitleLayout = [=](int availW, QTextLayout &layout) -> qreal {
			layout.setText(fullTitle);
			layout.setFont(titleFont);
			auto opt = QTextOption(Qt::AlignHCenter);
			opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
			layout.setTextOption(opt);
			auto nameFmt = QTextCharFormat();
			nameFmt.setFont(boldTitleFont);
			nameFmt.setForeground(tokens.primary);
			auto suffixFmt = QTextCharFormat();
			suffixFmt.setFont(titleFont);
			suffixFmt.setForeground(tokens.onSurface);
			layout.setFormats({
				QTextLayout::FormatRange{ 0, nameLen, nameFmt },
				QTextLayout::FormatRange{
					nameLen,
					int(fullTitle.size()) - nameLen,
					suffixFmt,
				},
			});
			auto y = 0.;
			layout.beginLayout();
			while (true) {
				auto line = layout.createLine();
				if (!line.isValid()) {
					break;
				}
				line.setLineWidth(std::max(1, availW));
				line.setPosition(QPointF(0., y));
				y += line.height();
			}
			layout.endLayout();
			return y;
		};
		titleWidget->widthValue() | rpl::on_next([=](int w) {
			if (w <= 0) {
				return;
			}
			auto layout = QTextLayout();
			const auto h = buildTitleLayout(w, layout);
			titleWidget->setFixedHeight(std::max(1, int(std::ceil(h))));
		}, titleWidget->lifetime());
		titleWidget->paintRequest() | rpl::on_next([=] {
			auto p = QPainter(titleWidget);
			auto layout = QTextLayout();
			buildTitleLayout(titleWidget->width(), layout);
			layout.draw(&p, QPointF(0., 0.));
		}, titleWidget->lifetime());

		const auto addCenteredLabel = [&](
				const QString &text,
				const QFont &font,
				const QColor &color,
				const style::margins &margins) {
			const auto widget = content->add(
				object_ptr<Ui::RpWidget>(content),
				margins);
			widget->widthValue() | rpl::on_next([=](int w) {
				if (w <= 0) {
					return;
				}
				const auto fm = QFontMetrics(font);
				const auto rect = fm.boundingRect(
					QRect(0, 0, w, 10000),
					Qt::AlignHCenter | Qt::TextWordWrap,
					text);
				widget->setFixedHeight(std::max(fm.height(), rect.height()));
			}, widget->lifetime());
			widget->paintRequest() | rpl::on_next([=] {
				auto p = QPainter(widget);
				p.setFont(font);
				p.setPen(color);
				p.drawText(
					widget->rect(),
					Qt::AlignHCenter | Qt::TextWordWrap,
					text);
			}, widget->lifetime());
		};

		if (!info.customText.trimmed().isEmpty()
			&& info.customText.trimmed() != fullTitle) {
			addCenteredLabel(
				info.customText.trimmed(),
				st::normalFont->f,
				tokens.onSurfaceVariant,
				style::margins(titlePadX, 0, titlePadX, style::ConvertScale(4)));
		}

		addCenteredLabel(
			ru
				? u"\u041F\u043E\u0434\u0434\u0435\u0440\u0436\u0430\u0432\u0448\u0438\u0435 \u043F\u043E\u043B\u0443\u0447\u0430\u044E\u0442:"_q
				: u"Supporters receive:"_q,
			st::normalFont->f,
			tokens.onSurfaceVariant,
			style::margins(titlePadX, style::ConvertScale(2), titlePadX, style::ConvertScale(12)));

		// Helper to create an MD3 Expressive rounded card container that renders
		// consistently even when the global MD3 preset is toggled off.
		const auto makeCard = [&]() -> not_null<Ui::VerticalLayout*> {
			const auto hMargin = style::ConvertScale(16);
			const auto vPad = style::ConvertScale(4);
			const auto card = content->add(
				object_ptr<Ui::RpWidget>(content),
				style::margins(hMargin, 0, hMargin, style::ConvertScale(10)));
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
			card->widthValue() | rpl::on_next([=](int) { syncSize(); }, card->lifetime());
			inner->heightValue() | rpl::on_next([=](int) { syncSize(); }, card->lifetime());
			card->paintRequest() | rpl::on_next([=] {
				auto p = QPainter(card);
				auto hq = PainterHighQualityEnabler(p);
				const auto r = QRectF(card->rect()).marginsRemoved({ 0.5, 0.5, 0.5, 0.5 });
				const auto radius = style::ConvertScale(16.);
				p.setPen(QPen(tokens.outlineVariant, 1.));
				p.setBrush(tokens.surfaceContainer);
				p.drawPath(Exd::Md3::SquirclePath(r, radius));
			}, card->lifetime());
			return inner;
		};

		const auto addFeatureRow = [&](
				not_null<Ui::VerticalLayout*> card,
				const style::icon &icon,
				const QString &title,
				const QString &desc,
				bool showDivider,
				Fn<void()> onClick = nullptr) {
			const auto row = card->add(object_ptr<Ui::RpWidget>(card));
			const auto titleView = Ui::CreateChild<Ui::FlatLabel>(
				row,
				rpl::single(title),
				st::boxLabel);
			titleView->setTextColorOverride(tokens.onSurface);
			const auto descView = Ui::CreateChild<Ui::FlatLabel>(
				row,
				rpl::single(desc),
				st::defaultFlatLabel);
			descView->setTextColorOverride(tokens.onSurfaceVariant);

			const auto padL = style::ConvertScale(54);
			const auto padR = style::ConvertScale(16);
			const auto padV = style::ConvertScale(11);
			row->widthValue() | rpl::on_next([=](int w) {
				const auto textW = std::max(1, w - padL - padR);
				titleView->resizeToWidth(textW);
				descView->resizeToWidth(textW);
				titleView->moveToLeft(padL, padV);
				descView->moveToLeft(padL, padV + titleView->height() + style::ConvertScale(2));
				row->resize(w, padV * 2 + titleView->height() + style::ConvertScale(2) + descView->height());
			}, row->lifetime());
			const auto iconPtr = &icon;
			row->paintRequest() | rpl::on_next([=] {
				auto p = QPainter(row);
				iconPtr->paint(
					p,
					style::ConvertScale(16),
					style::ConvertScale(12),
					row->width(),
					tokens.primary);
				if (showDivider) {
					p.setPen(tokens.outlineVariant);
					p.drawLine(
						QPointF(padL, row->height() - 0.5),
						QPointF(row->width() - padR, row->height() - 0.5));
				}
			}, row->lifetime());
			if (onClick) {
				const auto btn = Ui::CreateChild<Ui::AbstractButton>(row);
				btn->setCursor(Qt::PointingHandCursor);
				row->sizeValue() | rpl::on_next([=](QSize sz) {
					btn->setGeometry(0, 0, sz.width(), sz.height());
					btn->raise();
				}, btn->lifetime());
				btn->setClickedCallback(std::move(onClick));
			}
		};

		const auto openBadgeBot = [=] {
			box->closeBox();
			UrlClickHandler::Open(
				u"tg://resolve?domain="_q + QString::fromLatin1(kBadgeBotUsername));
		};

		// 4. Perks MD3 Card.
		const auto perksCard = makeCard();
		addFeatureRow(
			perksCard,
			st::menuIconStar,
			ru
				? u"\u041D\u043E\u043C\u0435\u0440\u043D\u043E\u0439 \u0437\u043D\u0430\u0447\u043E\u043A"_q
				: u"Numbered badge"_q,
			ru
				? u"\u0417\u043D\u0430\u0447\u043E\u043A \u0441 \u0432\u0430\u0448\u0438\u043C \u043D\u043E\u043C\u0435\u0440\u043E\u043C \u0440\u044F\u0434\u043E\u043C \u0441 \u0438\u043C\u0435\u043D\u0435\u043C, \u0435\u0433\u043E \u0432\u0438\u0434\u044F\u0442 \u0432\u0441\u0435 \u0432 MoltenGram. \u0417\u043D\u0430\u0447\u043E\u043A \u0431\u0435\u0441\u043F\u043B\u0430\u0442\u043D\u044B\u0439 \u2014 \u0435\u0433\u043E \u043C\u043E\u0436\u043D\u043E \u0437\u0430\u0441\u043B\u0443\u0436\u0438\u0442\u044C \u0437\u0430 \u043F\u043E\u043C\u043E\u0449\u044C \u0432 \u0440\u0430\u0437\u0440\u0430\u0431\u043E\u0442\u043A\u0435 \u0438 \u0440\u0430\u0437\u0432\u0438\u0442\u0438\u0438 AltSquad."_q
				: u"A badge with your number next to your name, visible to everyone in MoltenGram. It is free and earned by contributing to AltSquad."_q,
			true);
		addFeatureRow(
			perksCard,
			st::menuIconLike,
			ru
				? u"\u0420\u0435\u0441\u043F\u0435\u043A\u0442 \u0438 \u0443\u0432\u0430\u0436\u0435\u043D\u0438\u0435"_q
				: u"Respect and recognition"_q,
			ru
				? u"\u0412\u0441\u0435 \u0444\u0443\u043D\u043A\u0446\u0438\u0438 \u043A\u043B\u0438\u0435\u043D\u0442\u0430 \u0431\u0435\u0441\u043F\u043B\u0430\u0442\u043D\u044B. \u0417\u043D\u0430\u0447\u043E\u043A \u043F\u0440\u043E\u0441\u0442\u043E \u043F\u043E\u043A\u0430\u0437\u044B\u0432\u0430\u0435\u0442 \u0432\u0430\u0448 \u0432\u043A\u043B\u0430\u0434 \u0432 \u0440\u0430\u0437\u0432\u0438\u0442\u0438\u0435 \u043F\u0440\u043E\u0435\u043A\u0442\u0430."_q
				: u"All client features are completely free. The badge simply highlights your contribution to the project."_q,
			false);

		// 5. Section Header & How To Get MD3 Card.
		auto sectionFont = st::semiboldFont->f;
		sectionFont.setPixelSize(style::ConvertScale(16));
		addCenteredLabel(
			ru
				? u"\u041A\u0430\u043A \u043F\u043E\u043B\u0443\u0447\u0438\u0442\u044C"_q
				: u"How to get"_q,
			sectionFont,
			tokens.onSurface,
			style::margins(
				titlePadX,
				style::ConvertScale(6),
				titlePadX,
				style::ConvertScale(8)));

		const auto howCard = makeCard();
		addFeatureRow(
			howCard,
			st::menuIconGroups,
			ru
				? u"\u041F\u043E\u043C\u043E\u0447\u044C AltSquad"_q
				: u"Help AltSquad"_q,
			ru
				? u"\u0423\u0447\u0430\u0441\u0442\u0432\u0443\u0439\u0442\u0435 \u0432 \u0440\u0430\u0437\u0440\u0430\u0431\u043E\u0442\u043A\u0435, \u0442\u0435\u0441\u0442\u0438\u0440\u043E\u0432\u0430\u043D\u0438\u0438, \u043F\u043E\u0438\u0441\u043A\u0435 \u0431\u0430\u0433\u043E\u0432, \u043F\u0435\u0440\u0435\u0432\u043E\u0434\u0430\u0445, \u0434\u0438\u0437\u0430\u0439\u043D\u0435 \u0438\u043B\u0438 \u0440\u0430\u0437\u0432\u0438\u0442\u0438\u0438 \u0441\u043E\u043E\u0431\u0449\u0435\u0441\u0442\u0432\u0430 AltSquad."_q
				: u"Contribute to development, testing, bug reports, translations, design, or the AltSquad community."_q,
			true);
		const auto botHandle = u"@"_q + QString::fromLatin1(kBadgeBotUsername);
		addFeatureRow(
			howCard,
			st::menuIconBotCommands,
			ru
				? (u"\u041D\u0430\u043F\u0438\u0441\u0430\u0442\u044C \u0432 "_q + botHandle)
				: (u"Message "_q + botHandle),
			ru
				? (u"\u041E\u0442\u043F\u0440\u0430\u0432\u044C\u0442\u0435 \u0437\u0430\u044F\u0432\u043A\u0443 \u0431\u043E\u0442\u0443 "_q + botHandle + u" \u0438 \u0440\u0430\u0441\u0441\u043A\u0430\u0436\u0438\u0442\u0435 \u043E \u0441\u0432\u043E\u0451\u043C \u0432\u043A\u043B\u0430\u0434\u0435 \u2014 \u0437\u043D\u0430\u0447\u043E\u043A \u0432\u044B\u0434\u0430\u0451\u0442\u0441\u044F \u0431\u0435\u0441\u043F\u043B\u0430\u0442\u043D\u043E \u043F\u043E\u0441\u043B\u0435 \u043F\u0440\u043E\u0432\u0435\u0440\u043A\u0438."_q)
				: (u"Send an application to "_q + botHandle + u" describing your contribution \u2014 the badge is granted for free after review."_q),
			false,
			openBadgeBot);

		// 6. Pinned Pill Action Buttons.
		const auto buttons = content->add(
			object_ptr<Ui::RpWidget>(content),
			style::margins(
				style::ConvertScale(16),
				style::ConvertScale(6),
				style::ConvertScale(16),
				style::ConvertScale(16)));
		const auto primaryTitle = (info.isSelf && info.isCustom && info.onEditCustom)
			? (ru
				? u"\u0418\u0437\u043C\u0435\u043D\u0438\u0442\u044C \u0437\u043D\u0430\u0447\u043E\u043A"_q
				: u"Edit badge"_q)
			: (ru
				? (u"\u041D\u0430\u043F\u0438\u0441\u0430\u0442\u044C \u0432 "_q + botHandle)
				: (u"Message "_q + botHandle));
		const auto primaryBtn = Ui::CreateChild<Ui::RoundButton>(
			buttons,
			rpl::single(primaryTitle),
			st::exdInstallButton);
		primaryBtn->setFullRadius(true);
		primaryBtn->setTextTransform(Ui::RoundButtonTextTransform::NoTransform);
		if (info.isSelf && info.isCustom && info.onEditCustom) {
			const auto onEdit = info.onEditCustom;
			primaryBtn->setClickedCallback([=] {
				box->closeBox();
				onEdit();
			});
		} else {
			primaryBtn->setClickedCallback(openBadgeBot);
		}

		const auto closeBtn = Ui::CreateChild<Ui::RoundButton>(
			buttons,
			rpl::single(ru ? u"\u0417\u0430\u043A\u0440\u044B\u0442\u044C"_q : u"Close"_q),
			st::exdInstallCancel);
		closeBtn->setFullRadius(true);
		closeBtn->setTextTransform(Ui::RoundButtonTextTransform::NoTransform);
		closeBtn->setClickedCallback([=] { box->closeBox(); });

		const auto gap = style::ConvertScale(8);
		const auto btnH = st::exdInstallButton.height;
		buttons->setFixedHeight(btnH * 2 + gap);
		buttons->widthValue() | rpl::on_next([=](int w) {
			primaryBtn->setFullWidth(w);
			primaryBtn->moveToLeft(0, 0);
			closeBtn->setFullWidth(w);
			closeBtn->moveToLeft(0, btnH + gap);
		}, buttons->lifetime());

		// Trigger Android-exact entrance spin burst (-360 deg after 100ms).
		badge->startEnterAnimation(-360., 100);
	}));
}

} // namespace Exd::Badge3D
