/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop and exteraGram.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"
#include "base/unique_qptr.h"
#include "base/weak_ptr.h"
#include "ui/effects/animations.h"
#include "ui/rp_widget.h"

#include <QtCore/QRect>
#include <QtCore/QString>
#include <QtGui/QColor>
#include <QtGui/QPainterPath>

#include <vector>

class QContextMenuEvent;
class QKeyEvent;
class QMouseEvent;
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

struct ActionItem {
	QString key;
	QString label;
	QRect rect;
};

[[nodiscard]] bool Enabled();
[[nodiscard]] bool SpeedDialEnabled();
[[nodiscard]] Shape CurrentShape();
[[nodiscard]] Size CurrentSize();
[[nodiscard]] Alignment CurrentAlignment();
[[nodiscard]] ColorStyle CurrentColorStyle();
[[nodiscard]] Shape CurrentActiveShape();
[[nodiscard]] ColorStyle CurrentActiveColorStyle();
[[nodiscard]] int CurrentAnimStyle();
[[nodiscard]] int CurrentAnimSpeedPercent();
[[nodiscard]] bool GlassEnabled();
[[nodiscard]] int ButtonPixelSize(Size size);
[[nodiscard]] QPainterPath BuildShapePath(const QRectF &rect, Shape shape);

class Widget final : public Ui::RpWidget {
public:
	Widget(QWidget *parent, Window::SessionController *controller = nullptr);
	~Widget();

	void updateHostBounds(const QRect &scrollBounds);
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

private:
	void reloadConfig();
	void relayout();
	void setExpanded(bool expanded, bool animated = true);
	void triggerAction(const QString &key);
	[[nodiscard]] int hitTestAction(const QPoint &pos) const;
	void paintActionIcon(
		QPainter &p,
		const QRectF &iconRect,
		const QString &key,
		const QColor &color) const;
	void paintMainIcon(
		QPainter &p,
		const QRectF &btnRect,
		const QColor &color,
		float64 openProgress) const;

	base::weak_ptr<Window::SessionController> _controller;
	QRect _hostBounds;
	QRect _fabRect;
	std::vector<ActionItem> _actions;

	bool _expanded = false;
	bool _fabHovered = false;
	bool _fabPressed = false;
	int _hoveredAction = -1;
	int _pressedAction = -1;

	Ui::Animations::Simple _expandAnimation;
	Ui::Animations::Simple _hoverAnimation;
	base::unique_qptr<Ui::PopupMenu> _menu;
};

void ShowSettingsBox(not_null<Window::SessionController*> controller);

} // namespace Exd::Fab
