/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"
#include "base/timer.h"
#include "base/unique_qptr.h"
#include "base/weak_ptr.h"
#include "ui/rp_widget.h"

#include <QtCore/QString>
#include <QtCore/QRect>
#include <QtGui/QColor>
#include <QtGui/QWheelEvent>
#include <vector>

class QHideEvent;
class QShowEvent;

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Main {
class Session;
} // namespace Main

namespace Exd::PillStack {

enum class PillType : int {
	DcPing = 0,
	NetSpeed = 1,
	Ram = 2,
	Ghost = 3,
	Proxy = 4,
	Weather = 5,
	Rates = 6,
	Cpu = 7,
	Cache = 8,
	Btc = 9,
	Eth = 10,
	Usd = 11,
	Eur = 12,
	Custom = 13,
	Gold = 14,
};

enum class NetSpeedDisplayMode : int {
	Dominant = 0,
	Download = 1,
	Upload = 2,
	Combined = 3,
};

enum class RamDisplayMode : int {
	SystemPercent = 0,
	AppRss = 1,
};

enum class WeatherUnit : int {
	Celsius = 0,
	Fahrenheit = 1,
};

struct PillInfo {
	PillType type = PillType::DcPing;
	QString id;
	QString text;
	QString tooltip;
	QColor accentColor;
	bool active = true;
	QRect rect;
};

// Global feature toggles
[[nodiscard]] bool Enabled();
[[nodiscard]] bool PillEnabled(PillType type);
void SetPillEnabled(PillType type, bool enabled);
[[nodiscard]] bool InfiniteScrollingEnabled();
void SetInfiniteScrollingEnabled(bool enabled);
[[nodiscard]] QStringList ResolvedPillOrder();
void SetPillOrder(const QStringList &order);
[[nodiscard]] QString PillOrderDisplayName(const QString &id, bool isRu);
[[nodiscard]] QString PillIdForType(PillType type);

// Formatting helpers
[[nodiscard]] QString FormatSpeed(int64 bytesPerSec);
[[nodiscard]] QString FormatBytes(int64 bytes);

// Live query methods
[[nodiscard]] int CurrentDcPingMs();
[[nodiscard]] QString CurrentNetSpeedText();
[[nodiscard]] QString CurrentRamText();
[[nodiscard]] QString CurrentWeatherText();
[[nodiscard]] QString CurrentRatesText();
[[nodiscard]] QString CurrentCpuText();
[[nodiscard]] QString CurrentCacheText();

// Weather location & unit helpers
[[nodiscard]] WeatherUnit CurrentWeatherUnit();
void SetWeatherUnit(WeatherUnit unit);
void ToggleWeatherUnit();
[[nodiscard]] QString CurrentWeatherCity();
[[nodiscard]] QString WeatherLat();
[[nodiscard]] QString WeatherLon();
[[nodiscard]] int WeatherRefreshMinutes();
void SetWeatherRefreshMinutes(int minutes);
[[nodiscard]] bool HasWeatherData();
[[nodiscard]] double WeatherTemperatureCelsius();
[[nodiscard]] int WeatherCode();
[[nodiscard]] QString WeatherConditionText(bool isRu);
void SetWeatherLocation(const QString &city, const QString &lat, const QString &lon);

// Rates customizable tickers helpers
[[nodiscard]] QString CurrentRatesTickers();
void SetRatesTickers(const QString &tickers);

// Actions & Refreshers
void TriggerDcPingProbe(Window::SessionController *controller = nullptr);
void RefreshWeather(bool force = false);
void RefreshRates(bool force = false);
void CycleRatesPair();
void CycleNetSpeedMode();
void CycleRamMode();

// Standalone paint helper (for custom bars or headers)
void PaintPills(
	QPainter &p,
	const QRect &geometry,
	const std::vector<PillInfo> &pills,
	int hoveredIndex = -1,
	int pressedIndex = -1);

// UI Widget for sidebar header integration
class Widget final : public Ui::RpWidget {
public:
	Widget(QWidget *parent, Window::SessionController *controller = nullptr);
	~Widget();

	[[nodiscard]] int naturalWidth() const;
	void setSuppressedByHeader(bool suppressed);
	[[nodiscard]] bool isSuppressedByHeader() const;
	void updateData();

protected:
	void paintEvent(QPaintEvent *e) override;
	void showEvent(QShowEvent *e) override;
	void hideEvent(QHideEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void leaveEventHook(QEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;
	void wheelEvent(QWheelEvent *e) override;
	void contextMenuEvent(QContextMenuEvent *e) override;

private:
	void syncTimerState();
	void rebuildPills();
	void paintPill(QPainter &p, const PillInfo &pill, bool hovered, bool pressed);
	[[nodiscard]] int pillAt(const QPoint &pos) const;
	void onPillClicked(int index);

	base::weak_ptr<Window::SessionController> _controller;
	std::vector<PillInfo> _pills;
	int _hoveredIndex = -1;
	int _pressedIndex = -1;
	int _scrollX = 0;
	int _maxScrollX = 0;
	bool _dragging = false;
	bool _suppressedByHeader = false;
	QPoint _dragStartPos;
	int _dragStartScrollX = 0;
	base::Timer _refreshTimer;
	base::unique_qptr<Ui::PopupMenu> _menu;
};

// Settings Box
void ShowSettingsBox(not_null<Window::SessionController*> controller);
void ShowDcStatusBox(not_null<Window::SessionController*> controller);
void ShowPillOrderBox(not_null<Window::SessionController*> controller);

struct CustomPillDef {
	QString id;
	QString label;
	QString url;
	QString jsonPath;
	QString formatTemplate; // e.g. "{label}: {v}"
	QString colorHex;
	int refreshSec = 60;
	bool enabled = true;
};
[[nodiscard]] std::vector<CustomPillDef> CustomPills();
void SaveCustomPills(const std::vector<CustomPillDef> &pills);
void RefreshCustomPills(bool force = false);
void ShowCustomPillsBox(not_null<Window::SessionController*> controller);

} // namespace Exd::PillStack
