/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop and exteraGram.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"
#include "base/timer.h"
#include "ui/rp_widget.h"

#include <QtCore/QPoint>
#include <QtCore/QString>
#include <QtGui/QColor>

namespace Window {
class SessionController;
} // namespace Window

namespace Exd::Badge3D {

class Widget final : public Ui::RpWidget {
public:
	Widget(QWidget *parent, int badgeNumber, const QColor &accentColor);

	void setBadgeNumber(int number);

protected:
	void paintEvent(QPaintEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;

private:
	void tick();

	int _badgeNumber = 0;
	QColor _accentColor;
	double _angleY = 0.0;
	double _angleX = 0.0;
	double _velocityY = 0.018;
	bool _dragging = false;
	QPoint _lastPos;
	base::Timer _timer;
};

void ShowBadgeSheet(
	not_null<Window::SessionController*> controller,
	const QString &ownerName,
	int badgeNumber,
	const QString &subtitle = QString());

} // namespace Exd::Badge3D
