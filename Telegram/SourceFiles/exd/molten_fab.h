/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"
#include "base/unique_qptr.h"
#include "base/weak_ptr.h"
#include "ui/effects/animations.h"
#include "ui/rp_widget.h"

#include <QtCore/QPointF>
#include <QtCore/QRect>
#include <QtCore/QString>
#include <QtGui/QColor>
#include <QtGui/QPainterPath>

#include <vector>

class QContextMenuEvent;
class QEvent;
class QKeyEvent;
class QMouseEvent;
class QObject;
class QPaintEvent;

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Exd::Fab {

enum class Shape : int {
	Squircle = 0,
	Circle = 1,
	SoftSquare = 2,
	Clover = 3,
};

enum class Size : int {
	Compact = 0,
	Standard = 1,
	Large = 2,
};

enum class Alignment : int {
	Left = 0,
	Right = 1,
};

enum class ColorStyle : int {
	Primary = 0,
	PrimaryContainer = 1,
	SecondaryContainer = 2,
	SurfaceHigh = 3,
};

enum class ItemStyle : int {
	Capsule = 0,
	Card = 1,
	FilledTonal = 2,
	GlassOutline = 3,
};

struct CustomAction {
	QString id;
	QString label;
	QString target;
	QString icon;
};

struct ActionItem {
	QString key;
	QString label;
	QString target;
	QString icon;
	QRect rect;
};

[[nodiscard]] bool Enabled();
[[nodiscard]] bool SpeedDialEnabled();
[[nodiscard]] Shape CurrentShape();
[[nodiscard]] int CurrentShapeId();
[[nodiscard]] Size CurrentSize();
[[nodiscard]] Alignment CurrentAlignment();
[[nodiscard]] ColorStyle CurrentColorStyle();
[[nodiscard]] Shape CurrentActiveShape();
[[nodiscard]] int CurrentActiveShapeId();
[[nodiscard]] ColorStyle CurrentActiveColorStyle();
[[nodiscard]] ItemStyle CurrentItemStyle();
[[nodiscard]] int CurrentAnimStyle();
[[nodiscard]] int CurrentAnimSpeedPercent();
[[nodiscard]] bool GlassEnabled();
[[nodiscard]] int ShapesCount();
[[nodiscard]] QString ShapeIdName(int shapeId, bool isRu = false);
[[nodiscard]] int ButtonPixelSize(Size size);
[[nodiscard]] int ActiveButtonPixelSize();
[[nodiscard]] QPainterPath BuildShapePath(const QRectF &rect, Shape shape);
[[nodiscard]] QPainterPath BuildShapePathById(const QRectF &rect, int shapeId);
[[nodiscard]] QPainterPath BuildBlendedShapePath(
	const QRectF &rect,
	int idleShapeId,
	int activeShapeId,
	float64 morphT,
	float64 expandFrac = 0.0,
	bool md3Enabled = true);
void PaintFabPreviewButton(
	QPainter &p,
	const QRectF &rect,
	float64 morphT,
	float64 expandFrac,
	bool expanded,
	bool pressed = false);
[[nodiscard]] QString SizeName(Size size, bool isRu);
[[nodiscard]] QString AlignmentName(Alignment align, bool isRu);
[[nodiscard]] QString ColorStyleName(ColorStyle style, bool isRu);
[[nodiscard]] QString ItemStyleName(ItemStyle style, bool isRu);
[[nodiscard]] QString AnimStyleName(int style, bool isRu);
[[nodiscard]] QStringList BuiltinActionKeys();
[[nodiscard]] QString BuiltinActionLabel(const QString &key, bool isRu);
[[nodiscard]] QStringList ActiveItemKeys();
void SetActiveItemKeys(const QStringList &keys);
void ResetSettings();
void ShowShapePickerBox(
	not_null<Window::SessionController*> controller,
	bool activeShape,
	Fn<void(int)> onPicked);
void ShowCustomActionsBox(not_null<Window::SessionController*> controller);
[[nodiscard]] std::vector<CustomAction> CustomActions();
void SaveCustomActions(const std::vector<CustomAction> &actions);

class Widget final : public Ui::RpWidget {
public:
	Widget(QWidget *parent, Window::SessionController *controller = nullptr);
	~Widget();

	void updateHostBounds(
		const QRect &scrollBounds,
		int rightScrollbarInset = 0);
	void closeSpeedDial(bool animated = true);
	[[nodiscard]] bool isSpeedDialOpen() const;

protected:
	void paintEvent(QPaintEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void leaveEventHook(QEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;
	void contextMenuEvent(QContextMenuEvent *e) override;
	void keyPressEvent(QKeyEvent *e) override;
	bool eventFilter(QObject *watched, QEvent *e) override;

private:
	void reloadConfig();
	void relayout();
	void setExpanded(bool expanded, bool animated = true, bool fromFabClick = false);
	void ensureMotionRunning();
	void stepMotion(crl::time now);
	void updateHoverTarget(bool hovered);
	void startRipple(const QPointF &origin, bool onFab, int actionIdx);
	void installOutsideFilter();
	void removeOutsideFilter();
	[[nodiscard]] bool supportsHoverExpand() const;
	[[nodiscard]] int extendedFabWidth(int collapsedSize) const;
	[[nodiscard]] QString extendedFabLabel() const;
	void triggerAction(const ActionItem &item);
	[[nodiscard]] int hitTestAction(const QPoint &pos) const;
	void paintActionIcon(
		QPainter &p,
		const QRectF &iconRect,
		const ActionItem &item,
		const QColor &color) const;
	void paintMainIcon(
		QPainter &p,
		const QRectF &iconZone,
		const QColor &color,
		float64 openProgress) const;

	base::weak_ptr<Window::SessionController> _controller;
	QRect _hostBounds;
	int _rightScrollbarInset = 0;
	QRect _fabRect;
	std::vector<ActionItem> _actions;
	std::vector<float64> _pillProgress;
	int _visibleActionCount = 0;

	bool _expanded = false;
	bool _fabHovered = false;
	bool _fabPressed = false;
	bool _outsideFilterInstalled = false;
	int _hoveredAction = -1;
	int _pressedAction = -1;
	int _focusedAction = -1;

	// Spring-driven width & morph state
	float64 _widthCurrent = 0.;
	float64 _widthVelocity = 0.;
	float64 _widthTarget = 0.;
	float64 _sizeCurrent = 0.;
	float64 _sizeVelocity = 0.;
	float64 _sizeTarget = 0.;
	float64 _hoverAlpha = 0.;
	float64 _hoverMorphCurrent = 0.;
	float64 _hoverMorphVelocity = 0.;
	float64 _hoverMorphTarget = 0.;
	float64 _morphProgress = 0.;
	float64 _morphStart = 0.;
	float64 _morphTarget = 0.;
	crl::time _morphStartedAt = 0;
	crl::time _pillsStartedAt = 0;
	bool _pillsOpening = false;
	bool _pillsAnimating = false;
	crl::time _lastMotionTick = 0;

	// Radial press ripple state
	bool _rippleActive = false;
	bool _rippleOnFab = true;
	int _rippleActionIdx = -1;
	QPointF _rippleOrigin;
	crl::time _rippleStartedAt = 0;
	float64 _rippleProgress = 0.;

	Ui::Animations::Basic _motionAnim;
	base::unique_qptr<Ui::PopupMenu> _menu;
};

void ShowSettingsBox(not_null<Window::SessionController*> controller);

} // namespace Exd::Fab
