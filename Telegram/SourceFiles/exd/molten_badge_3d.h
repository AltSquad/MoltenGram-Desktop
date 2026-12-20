/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"
#include "ui/effects/animations.h"
#include "ui/rp_widget.h"

#include <QtCore/QPoint>
#include <QtCore/QPointF>
#include <QtCore/QString>
#include <QtGui/QColor>
#include <QtGui/QImage>

#include <array>
#include <memory>
#include <optional>
#include <vector>

namespace Window {
class SessionController;
} // namespace Window

namespace Exd::Badge3D {

struct SheetInfo {
	QString entityName;
	QString role;
	QString customText;
	int number = 0;
	int holders = 0;
	bool isChat = false;
	bool isSelf = false;
	bool isCustom = false;
	bool second = false;
	Fn<void()> onEditCustom;
};

[[nodiscard]] QColor ShiftColor(
	const QColor &color,
	float hueShift,
	float saturationScale,
	float valueScale);

[[nodiscard]] QImage CreateEngravingMask(const QString &text);

class Widget final : public Ui::RpWidget {
public:
	Widget(
		QWidget *parent,
		const QString &engravingText = QString(),
		QColor accentColor = QColor(),
		QColor backgroundColor = QColor());
	~Widget() override;

	void setEngravingText(const QString &text);
	void setThemeColors(QColor accentColor, QColor backgroundColor);
	void startEnterAnimation(float64 angle = -360., crl::time delay = 100);
	void flipToBack();
	void setPaused(bool paused);
	void setIdleAnimationEnabled(bool enabled);

	[[nodiscard]] QColor color1() const;
	[[nodiscard]] QColor color2() const;
	[[nodiscard]] QColor edgeColor() const;
	[[nodiscard]] bool usingOpenGL() const;

protected:
	void paintEvent(QPaintEvent *e) override;
	void resizeEvent(QResizeEvent *e) override;
	void showEvent(QShowEvent *e) override;
	void hideEvent(QHideEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;
	void mouseDoubleClickEvent(QMouseEvent *e) override;

private:
	enum class Channel {
		Yaw,
		Pitch,
		Bob,
	};

	enum class Easing {
		Linear,
		Default,
		EaseOut,
		EaseOutQuint,
		Overshoot,
	};

	struct Track {
		Channel channel = Channel::Yaw;
		std::vector<float64> values;
		crl::time delay = 0;
		crl::time duration = 0;
		Easing easing = Easing::Linear;
	};

	struct Gesture {
		crl::time start = 0;
		crl::time total = 0;
		std::vector<Track> tracks;
		bool holdBack = false;
	};

	struct Particle {
		crl::time born = 0;
		crl::time lifeTime = 0;
		float64 x = 0.;
		float64 y = 0.;
		float64 vx = 0.;
		float64 vy = 0.;
		float64 alpha = 1.;
		float64 inProgress = 0.;
		float64 twinklePhase = 0.;
		int starIndex = 0;
	};

	struct RendererData;

	void syncThemeColors(bool force = false);
	void tick();
	void stepAnimations(crl::time now, float64 dt);
	void stepParticles(crl::time now, float64 dt);
	void updateParticlesBounds(const QSize &size);
	void rebuildParticleSprites();
	void respawnParticle(Particle &p, crl::time now, bool initial);
	void flingParticles(float64 sum);

	void playGesture(Gesture gesture);
	void cancelGestures();
	void scheduleIdle(crl::time delay);
	void cancelIdle();
	void startIdleGesture();
	void startBackAnimation(float64 targetYaw = 0.);
	void pullAnimation();
	void slowFlipAnimation();
	void flipAnimation();
	void sleepAnimation();
	void tapTiltAnimation(const QPointF &pos);
	void applyChannel(Channel channel, float64 value);
	[[nodiscard]] bool isShowingBack() const;

	void renderFrame(int pixelWidth, int pixelHeight, int dpr);
	void paintParticles(QPainter &p);

	QString _engravingText;
	QImage _engravingMask;
	bool _engravingDirty = true;

	QColor _explicitAccent;
	QColor _explicitBg;
	QColor _accentColor;
	QColor _bgColor;
	QColor _color1;
	QColor _color2;
	QColor _edgeColor;
	bool _night = false;
	bool _edgeColorDirty = true;

	float64 _yaw = 0.;
	float64 _pitch = 0.;
	float64 _bob = 0.;
	float64 _velYaw = 0.;
	float64 _velPitch = 0.;
	bool _coasting = false;
	bool _showingBackHold = false;

	float64 _enterAlpha = 0.;
	float64 _enterScale = 0.68;
	crl::time _enterScaleStart = 0;
	bool _enterPending = false;
	crl::time _enterStartAt = 0;
	float64 _enterAngle = -360.;

	float64 _xOffset = 0.;
	float64 _timeSec = 0.;
	float64 _idlePhase = 0.;
	float64 _idleYaw = 0.;
	float64 _idlePitch = 0.;
	float64 _idleBob = 0.;

	bool _dragging = false;
	bool _dragMoved = false;
	QPointF _pressPos;
	QPointF _lastDragPos;
	crl::time _lastDragTime = 0;

	bool _paused = false;
	bool _idleEnabled = true;
	crl::time _lastFrame = 0;
	crl::time _pausedAt = 0;
	crl::time _idleAt = 0;
	std::optional<Gesture> _gesture;
	std::vector<int> _idleBag;

	std::array<QImage, 3> _starSprites;
	std::array<float64, 3> _starAngles = { { 0., 0., 0. } };
	std::vector<Particle> _particles;
	QSize _particleSize;
	QColor _particleColor;
	int _particleDpr = 0;
	float64 _particleSpeedScale = 1.;
	float64 _particleFlingMax = 1.;
	crl::time _particleFlingStart = 0;

	QImage _cachedFrame;
	std::unique_ptr<RendererData> _renderer;
	Ui::Animations::Basic _animation;
};

void ShowBadgeSheet(
	not_null<Window::SessionController*> controller,
	SheetInfo info);

} // namespace Exd::Badge3D
