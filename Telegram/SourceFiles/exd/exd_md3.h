#pragma once

#include "base/basic_types.h"

#include <QtCore/QRect>
#include <QtCore/QRectF>
#include <QtCore/QString>
#include <QtGui/QBrush>
#include <QtGui/QColor>
#include <QtGui/QImage>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>

#include <vector>

class QWidget;

namespace style {
class palette;
namespace internal {
class Icon;
} // namespace internal
using icon = internal::Icon;
} // namespace style

namespace Window {
class SessionController;
} // namespace Window

namespace Ui {
class AbstractButton;
class SettingsButton;
class VerticalLayout;
} // namespace Ui

namespace Exd::Md3 {

void ApplyBeforeStyles();

[[nodiscard]] bool Enabled();
[[nodiscard]] bool Icons();
[[nodiscard]] bool Sliders();
[[nodiscard]] bool RoundedSelection();
[[nodiscard]] bool FloatingField();
[[nodiscard]] bool PanelsGlass();
[[nodiscard]] bool DrawerCorners();
[[nodiscard]] bool Expressive();
[[nodiscard]] QColor PlaqueBg(QColor base = QColor());
[[nodiscard]] QColor PlaqueOutline(QColor base = QColor());
[[nodiscard]] bool ProgressBars();
[[nodiscard]] bool MonetDynamic();
[[nodiscard]] QString MonetColor();
[[nodiscard]] bool MonetTrueAmoled();
void SetMonetTrueAmoled(bool enabled);
[[nodiscard]] int MonetContrastLevel();
void SetMonetContrastLevel(int level);
[[nodiscard]] QString MonetContrastLevelName(int level, bool isRu = false);

enum class UiStylePreset : int {
	Classic = 0,
	Md3Expressive = 1,
	LiquidGlass = 2,
	Custom = 3,
};

[[nodiscard]] UiStylePreset CurrentUiStylePreset();
[[nodiscard]] QString UiStylePresetName(
	UiStylePreset preset,
	bool isRu = false);
void ApplyUiStylePreset(UiStylePreset preset);
void SyncUiStylePresetKey();
void ShowUiStylePresetBox(not_null<Window::SessionController*> controller);

struct MonetPreset {
	QString name;
	QColor color;
};

[[nodiscard]] const std::vector<MonetPreset> &MonetPresets();
void SetMonetColor(const QString &hex);

void ShowHomeSettingsBox(not_null<Window::SessionController*> controller);
void ShowSettingsBox(not_null<Window::SessionController*> controller);
void SetupBoxLinks(
	not_null<QWidget*> content,
	not_null<Window::SessionController*> controller,
	const char *property,
	Fn<QString(QString key)> link);
void ShowMonetColorBox(not_null<Window::SessionController*> controller);
void ShowIconPacksBox(not_null<Window::SessionController*> controller);
void ShowLiquidGlassBox(not_null<Window::SessionController*> controller);
void ShowChipFoldersBox(not_null<Window::SessionController*> controller);
void ShowControlsStyleBox(not_null<Window::SessionController*> controller);

enum class MonetPaletteStyle {
	FollowTheme = -1,
	TonalSpot = 0,
	Neutral = 1,
	Vibrant = 2,
	Expressive = 3,
	Rainbow = 4,
	FruitSalad = 5,
	Monochrome = 6,
	Fidelity = 7,
	Content = 8,
};

struct MonetPaletteColors {
	QColor primary;
	QColor onPrimary;
	QColor primaryContainer;
	QColor onPrimaryContainer;
	QColor secondary;
	QColor tertiary;
	QColor surface;
	QColor surfaceContainer;
	QColor surfaceContainerHigh;
	QColor outline;
};

[[nodiscard]] int MonetPalette();
void SetMonetPalette(int style);
[[nodiscard]] std::vector<int> MonetPaletteStyles();
[[nodiscard]] QString MonetPaletteName(int style, bool isRu = false);
[[nodiscard]] MonetPaletteColors ComputeMonetPalette(
	QColor seed,
	int style,
	bool dark);
bool ApplyMonetThemeRoles(
	style::palette &palette,
	bool dark,
	const QColor &seed);
void ReapplyMonetTheme();

enum class SeekbarMode : int {
	FollowAudio = 0,
	Default = 1,
	Md3 = 2,
	Wavy = 3,
};

enum class SeekbarIndicator : int {
	Hidden = 0,
	Circle = 1,
	Bar = 2,
};

struct SeekbarStyle {
	SeekbarMode mode = SeekbarMode::Default;
	int waveAmplitude = 4;
	int waveSpeed = 6;
	int thickness = 4;
	SeekbarIndicator indicator = SeekbarIndicator::Circle;
};

[[nodiscard]] SeekbarStyle EffectiveVideoSeekbarStyle();
[[nodiscard]] SeekbarStyle EffectiveMiniPlayerSeekbarStyle();
void PaintCustomSeekbar(
	QPainter &p,
	const QRectF &rect,
	float64 value,
	float64 receivedTill,
	float64 overFactor,
	bool dragging,
	bool disabled,
	float64 waveAmplitudePx,
	float64 wavePhase,
	const SeekbarStyle &style,
	const QColor &activeColor,
	const QColor &bufferedColor,
	const QColor &inactiveColor,
	const QColor &handleColor,
	QPainterPath &scratchPath,
	const std::vector<float64> *dividers = nullptr,
	bool compactMini = false);

struct LiquidGlassStyle {
	bool enabled = false;
	int opacity = 65;
	int blur = 16;
	int refraction = 35;
	int index = 15;
	int dispersion = 25;
	int rim = 45;
	int highlight = 40;
	int shadow = 30;
	int vibrancy = 50;
	QColor tint;
	int tintAmount = 15;
	int thickness = 50;
	int previewLook = 0;
	int outlineStyle = 0;
};

[[nodiscard]] LiquidGlassStyle CurrentLiquidGlassStyle();
[[nodiscard]] QColor LiquidGlassPanelBaseColor(
	const LiquidGlassStyle &style,
	const QColor &baseColor = QColor());
void PaintLiquidGlassDockedBar(
	QPainter &p,
	const QRectF &rect,
	const LiquidGlassStyle &style,
	const QColor &baseColor,
	Qt::Edges dividerEdges = {});
[[nodiscard]] QImage BlurBackdrop(
	const QImage &source,
	int blurRadius,
	int vibrancyPct = 50);
void PaintLiquidGlass(
	QPainter &p,
	const QRectF &rect,
	float64 radius,
	const LiquidGlassStyle &style,
	const QImage *backdrop = nullptr,
	QRect backdropRegion = {});
[[nodiscard]] bool ShowIntroIfNeeded(
	not_null<Window::SessionController*> controller);

// --- Material Design 3 Shape Tokens (Official Corner Radius Scale) ---
enum class ShapeScale {
	None,       // 0dp
	ExtraSmall, // 4dp (Badges, snackbars)
	Small,      // 8dp (Chips, tooltips, tags)
	Medium,     // 12dp (Small cards, dialog list rows, menus)
	Large,      // 16dp (Standard cards, drawers)
	ExtraLarge, // 28dp (Dialog containers, large sheets)
	Full,       // 9999dp / Pill
};

inline constexpr double kShapeRadiusNone = 0.;
inline constexpr double kShapeRadiusExtraSmall = 4.;
inline constexpr double kShapeRadiusSmall = 8.;
inline constexpr double kShapeRadiusMedium = 12.;
inline constexpr double kShapeRadiusLarge = 16.;
inline constexpr double kShapeRadiusExtraLarge = 28.;
inline constexpr double kShapeRadiusFull = 9999.;

[[nodiscard]] double ShapeRadius(ShapeScale scale);

// Continuous-curvature squircle generator (smooth G2 cubic Bezier)
[[nodiscard]] QPainterPath SquirclePath(
	const QRectF &rect,
	double radius,
	double smoothing = 0.65);

void PaintSquircle(
	QPainter &p,
	const QRectF &rect,
	const QBrush &brush,
	double radius,
	double smoothing = 0.65);

// --- WCAG AA Relative Luminance & Contrast Calculation ---
// WCAG AA requirement: >= 4.5:1 for body text, >= 3.0:1 for large/bold text (>= 18pt or >= 14pt bold).
[[nodiscard]] double RelativeLuminance(const QColor &color);
[[nodiscard]] double ContrastRatio(const QColor &c1, const QColor &c2);
[[nodiscard]] bool MeetsWcagAaBody(const QColor &text, const QColor &bg);
[[nodiscard]] bool MeetsWcagAaLarge(const QColor &text, const QColor &bg);
[[nodiscard]] QColor EnsureWcagAaBody(const QColor &text, const QColor &bg);
[[nodiscard]] QColor EnsureWcagAaLarge(const QColor &text, const QColor &bg);
[[nodiscard]] QColor EnsureContrastRatio(
	const QColor &text,
	const QColor &bg,
	double targetRatio);

// --- Material Design 3 Surface Tokens (Tonal Elevation) ---
struct SurfaceTokens {
	QColor surface;
	QColor surfaceDim;
	QColor surfaceBright;
	QColor surfaceContainerLowest;
	QColor surfaceContainerLow;
	QColor surfaceContainer; // Default
	QColor surfaceContainerHigh;
	QColor surfaceContainerHighest;
	QColor onSurface;
	QColor onSurfaceVariant;
	QColor outline;
	QColor outlineVariant;
	QColor primary;
	QColor onPrimary;
	QColor primaryContainer;
	QColor onPrimaryContainer;
	QColor secondaryContainer;
	QColor onSecondaryContainer;
};

[[nodiscard]] SurfaceTokens ComputeSurfaceTokens(
	bool dark,
	const QColor &bg,
	const QColor &fg,
	const QColor &accent);

[[nodiscard]] SurfaceTokens CurrentSurfaceTokens();

[[nodiscard]] QColor SurfaceContainerLowest();
[[nodiscard]] QColor SurfaceContainerLow();
[[nodiscard]] QColor SurfaceContainerDefault();
[[nodiscard]] QColor SurfaceContainerHigh();
[[nodiscard]] QColor SurfaceContainerHighest();

// --- Material Design 3 State Layers (Hover, Focus, Pressed, Dragged) ---
enum class StateLayer {
	Hover,   // 8% opacity
	Focus,   // 10% opacity
	Pressed, // 10% standard, 12% expressive
	Dragged, // 16% opacity
};

[[nodiscard]] double StateLayerOpacity(StateLayer state, bool expressive = true);
[[nodiscard]] QColor StateLayerColor(
	const QColor &contentColor,
	StateLayer state,
	bool expressive = true);

void PaintStateLayer(
	QPainter &p,
	const QRectF &rect,
	const QColor &contentColor,
	StateLayer state,
	double radius = 0.,
	bool expressive = true);

// --- Material Design 3 Component Specifications ---
struct SwitchSpec {
	double trackWidth = 52.;
	double trackHeight = 32.;
	double trackRadius = 16.;
	double thumbUnselectedSize = 16.;
	double thumbSelectedSize = 24.;
	double thumbPressedSize = 28.;
};

[[nodiscard]] SwitchSpec GetSwitchSpec();

struct SliderSpec {
	double trackHeightStandard = 4.;
	double trackHeightExpressive = 16.;
	double thumbRadiusStandard = 10.;
	double thumbWidthExpressive = 4.;
	double thumbHeightExpressive = 44.;
	double stopIndicatorGap = 4.;
};

[[nodiscard]] SliderSpec GetSliderSpec(bool expressive = true);

struct ProgressBarSpec {
	double trackHeightStandard = 4.;
	double trackHeightExpressive = 8.;
	double stopIndicatorSize = 4.;
};

[[nodiscard]] ProgressBarSpec GetProgressBarSpec(bool expressive = true);

void PaintSwitch(
	QPainter &p,
	const QRectF &rect,
	bool checked,
	bool hovered,
	bool pressed,
	const SurfaceTokens &tokens);

void PaintSlider(
	QPainter &p,
	const QRectF &rect,
	double progress,
	bool hovered,
	bool pressed,
	bool expressive,
	const SurfaceTokens &tokens);

void PaintLinearProgressBar(
	QPainter &p,
	const QRectF &rect,
	double progress,
	bool expressive,
	const SurfaceTokens &tokens);

void PaintCircularProgressIndicator(
	QPainter &p,
	const QRectF &rect,
	double progress,
	double penWidth,
	const SurfaceTokens &tokens);

// --- Material Design 3 Box & Card UI Helpers ---
[[nodiscard]] int BoxWidth();

not_null<Ui::VerticalLayout*> AddCard(
	not_null<Ui::VerticalLayout*> container,
	int verticalPadding = 4);

void AddHeroHeader(
	not_null<Ui::VerticalLayout*> container,
	const QString &title,
	const QString &subtitle,
	const style::icon *icon = nullptr,
	const QString &badge = QString());

void AddSectionLabel(
	not_null<Ui::VerticalLayout*> container,
	const QString &title);

not_null<Ui::SettingsButton*> AddCardToggle(
	not_null<Ui::VerticalLayout*> card,
	const QString &title,
	bool checked,
	Fn<void(bool)> onChanged);

not_null<Ui::AbstractButton*> AddCardRow(
	not_null<Ui::VerticalLayout*> card,
	const QString &title,
	const QString &subtitle,
	Fn<void()> onClick,
	const QString &badgeText = QString(),
	QColor badgeBg = QColor(),
	QColor badgeFg = QColor(),
	bool active = false,
	const style::icon *icon = nullptr);

void RepaintAll();

[[nodiscard]] bool M3ListItemsEnabled();
[[nodiscard]] QColor M3TonalBackground(QColor top, QColor bottom);
[[nodiscard]] QColor M3TonalForeground(QColor top, QColor bottom);

} // namespace Exd::Md3
