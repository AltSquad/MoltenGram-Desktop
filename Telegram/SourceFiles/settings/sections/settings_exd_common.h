#pragma once

#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "settings/sections/settings_exd.h"
#include "settings/settings_builder.h"
#include "settings/settings_common.h"

#include <QtCore/QRect>
#include <QtCore/QRectF>
#include <QtCore/QSize>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtGui/QPainter>

#include <optional>
#include <vector>

namespace style {
namespace internal {
class Icon;
} // namespace internal
using icon = internal::Icon;
struct SettingsButton;
} // namespace style

namespace tr {
template <typename ...Tags>
struct phrase;
} // namespace tr

namespace Ui {
class RpWidget;
class VerticalLayout;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Settings::ExdUi {

using Phrase = tr::phrase<>;

// --- Locale Helpers ---
[[nodiscard]] bool IsRuLocale();
[[nodiscard]] QString LocalizedNow(const QString &en, const QString &ru);
[[nodiscard]] rpl::producer<QString> Localized(
	const QString &en,
	const QString &ru);

// --- Config Shortcut ---
[[nodiscard]] Exd::Config &Config();

// --- M3 Tonal Icon Colors ---
struct M3Pair {
	int r1 = 0;
	int g1 = 0;
	int b1 = 0;
	int r2 = 0;
	int g2 = 0;
	int b2 = 0;
};

inline constexpr auto kM3SkyBlue = M3Pair{ 0x1C, 0xA5, 0xED, 0x14, 0x88, 0xE1 };
inline constexpr auto kM3RoyalBlue = M3Pair{ 0x4F, 0x85, 0xF6, 0x35, 0x68, 0xE8 };
inline constexpr auto kM3Cyan = M3Pair{ 0x32, 0xC0, 0xCE, 0x1D, 0x9C, 0xC6 };
inline constexpr auto kM3Green = M3Pair{ 0x55, 0xCA, 0x47, 0x27, 0xB4, 0x34 };
inline constexpr auto kM3Amber = M3Pair{ 0xF0, 0x9F, 0x1B, 0xE1, 0x8A, 0x11 };
inline constexpr auto kM3Orange = M3Pair{ 0xF2, 0x8B, 0x31, 0xE2, 0x63, 0x14 };
inline constexpr auto kM3Coral = M3Pair{ 0xF4, 0x52, 0x55, 0xDF, 0x39, 0x55 };
inline constexpr auto kM3Crimson = M3Pair{ 0x99, 0x3C, 0x38, 0x99, 0x3C, 0x38 };
inline constexpr auto kM3Purple = M3Pair{ 0xC4, 0x6E, 0xF4, 0x9F, 0x55, 0xDF };
inline constexpr auto kM3Slate = M3Pair{ 0x86, 0x99, 0xAA, 0x6E, 0x83, 0x97 };

[[nodiscard]] IconDescriptor M3Icon(
	const style::icon *icon,
	const M3Pair &colors);

// --- Unified Search Registry ---
struct SearchEntry {
	QString title;
	QString subtitle;
	QString keywords;
	Type sectionId;
	QString controlId;
};

void RegisterSearchEntry(SearchEntry entry);
void ClearRegisteredSearchEntries();
[[nodiscard]] std::vector<SearchEntry> RegisteredSearchEntries();

[[nodiscard]] std::vector<Type> AllCategorySections();
void AddCategorySearch(
	Builder::SectionBuilder &builder,
	std::vector<Type> sections,
	FnMut<void()> content);

// --- Shared SectionBuilder Controls ---
void AddAbout(
	Builder::SectionBuilder &builder,
	rpl::producer<QString> text);

void AddCardSection(
	Builder::SectionBuilder &builder,
	rpl::producer<QString> title,
	FnMut<void()> body,
	rpl::producer<QString> about = nullptr);

void AddToggle(
	Builder::SectionBuilder &builder,
	const QString &key,
	rpl::producer<QString> title,
	QStringList keywords = {},
	rpl::producer<QString> subtitle = nullptr,
	bool longSubtitle = false,
	const style::icon *icon = nullptr,
	std::optional<M3Pair> m3Colors = std::nullopt);

void AddIconToggle(
	Builder::SectionBuilder &builder,
	const QString &key,
	rpl::producer<QString> title,
	const style::icon &icon,
	QStringList keywords = {},
	std::optional<M3Pair> m3Colors = std::nullopt);

void AddReactiveToggle(
	Builder::SectionBuilder &builder,
	const QString &id,
	const QString &key,
	rpl::producer<QString> title,
	IconDescriptor icon,
	Fn<void(bool)> onChanged = nullptr,
	QStringList keywords = {});

void AddCoreToggle(
	Builder::SectionBuilder &builder,
	const QString &id,
	rpl::producer<QString> title,
	Fn<bool()> get,
	Fn<void(bool)> set);

void AddChoice(
	Builder::SectionBuilder &builder,
	const QString &key,
	const Phrase &title,
	std::vector<const Phrase*> options,
	QStringList keywords = {},
	Fn<void(QPainter&, QRect, int)> paintOption = nullptr,
	const style::icon *icon = nullptr,
	rpl::producer<bool> shown = nullptr,
	std::optional<M3Pair> m3Colors = std::nullopt);

void AddValueChoice(
	Builder::SectionBuilder &builder,
	const QString &key,
	const Phrase &title,
	std::vector<int> values,
	Fn<QString(int)> text,
	QStringList keywords = {});

void AddLink(
	Builder::SectionBuilder &builder,
	const QString &id,
	rpl::producer<QString> title,
	const QString &label,
	const QString &url,
	IconDescriptor icon);

void AddSlider(
	Builder::SectionBuilder &builder,
	const QString &key,
	const Phrase &title,
	std::vector<int> values,
	std::vector<const Phrase*> captions,
	Fn<QString(int)> text,
	bool withTitle = true,
	Fn<QSize(int)> previewSize = nullptr,
	Fn<void(QPainter&, QRect, int)> previewPaint = nullptr);

struct GroupEntry {
	QString key;
	const Phrase *title = nullptr;
};

void AddSwitchGroup(
	Builder::SectionBuilder &builder,
	const QString &id,
	const Phrase &title,
	std::vector<GroupEntry> entries);

void AddPreview(
	Builder::SectionBuilder &builder,
	const QString &key,
	int height,
	Fn<void(QPainter&, QRect, int)> paint,
	Fn<int()> heightValue = nullptr);

void AddLivePreview(
	Builder::SectionBuilder &builder,
	Fn<int()> height,
	Fn<void(QPainter&, QRect)> paint,
	std::vector<QString> keys);

void PaintTextBars(
	QPainter &p,
	QRectF rect,
	const style::color &color,
	int lines);

void AddBetaBadge(
	not_null<Ui::RpWidget*> button,
	rpl::producer<QString> text,
	const style::SettingsButton &st);

void ShowStringBox(
	not_null<Window::SessionController*> controller,
	const QString &key,
	rpl::producer<QString> title,
	rpl::producer<QString> placeholder);

// --- Safe Exd::Md3 Helpers ---
[[nodiscard]] Exd::Md3::SurfaceTokens SafeM3Surface();
not_null<Ui::VerticalLayout*> AddSafeMd3Card(
	not_null<Ui::VerticalLayout*> container,
	int verticalPadding = 4);
void AddSafeMd3Hero(
	not_null<Ui::VerticalLayout*> container,
	const QString &title,
	const QString &subtitle,
	const style::icon *icon = nullptr,
	const QString &badge = QString());
void AddSafeMd3SectionLabel(
	not_null<Ui::VerticalLayout*> container,
	const QString &title);

// --- Modular Page Builders (11 Wave-1 parallel compilation units) ---

// settings_exd_general.cpp
void FillGeneralPage(Builder::SectionBuilder &builder);
void FillNetworkPage(Builder::SectionBuilder &builder);
void FillUpdatesPage(Builder::SectionBuilder &builder);
void FillSupportPage(Builder::SectionBuilder &builder);
void FillCloudPage(Builder::SectionBuilder &builder);
void FillOtherPage(Builder::SectionBuilder &builder);

// settings_exd_appearance.cpp
void FillAppearancePage(Builder::SectionBuilder &builder);
void ShowAppIconBoxImpl(not_null<Window::SessionController*> controller);

// settings_exd_glass.cpp
void FillGlassPage(Builder::SectionBuilder &builder);

// settings_exd_fonts_qr.cpp
void FillFontsPage(Builder::SectionBuilder &builder);
void FillQrPage(Builder::SectionBuilder &builder);
void FillAvatarShapesPage(Builder::SectionBuilder &builder);

// settings_exd_folders_fab_pills.cpp
void FillChipFoldersPage(Builder::SectionBuilder &builder);
void FillFabPage(Builder::SectionBuilder &builder);
void FillPillStackPage(Builder::SectionBuilder &builder);
void FillWeatherPage(Builder::SectionBuilder &builder);

// settings_exd_player.cpp
void FillPlayerPage(Builder::SectionBuilder &builder);

// settings_exd_chats.cpp
void FillChatsPage(Builder::SectionBuilder &builder);

// settings_exd_menus_hide_feed.cpp
void FillMenusButtonsPage(Builder::SectionBuilder &builder);
void FillHideElementsPage(Builder::SectionBuilder &builder);
void FillFeedPage(Builder::SectionBuilder &builder);

// settings_exd_media_ai.cpp
void FillAiHubPage(Builder::SectionBuilder &builder);
void FillAiChatPage(Builder::SectionBuilder &builder);
void FillTranslatePage(Builder::SectionBuilder &builder);
void FillMediaCameraPage(Builder::SectionBuilder &builder);
void FillInlineMathPage(Builder::SectionBuilder &builder);
void FillVoiceChangerPage(Builder::SectionBuilder &builder);

// settings_exd_privacy.cpp
void FillPrivacyPage(Builder::SectionBuilder &builder);
void AddStreamerRow(Builder::SectionBuilder &builder);

// settings_exd_tools.cpp
void FillTorPage(Builder::SectionBuilder &builder);
void FillDeviceSpoofPage(Builder::SectionBuilder &builder);
void FillProfileStylingPage(Builder::SectionBuilder &builder);

} // namespace Settings::ExdUi
