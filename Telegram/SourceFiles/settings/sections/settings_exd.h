#pragma once

#include "settings/settings_type.h"
#include "ui/text/text_entity.h"

class PeerData;

namespace Window {
class SessionController;
} // namespace Window

namespace Ui {
class VerticalLayout;
} // namespace Ui

namespace Settings {

// Root & primary 7 categories (+ preserved legacy IDs for deep links)
[[nodiscard]] Type ExdId();
[[nodiscard]] Type ExdGeneralId();
[[nodiscard]] Type ExdAppearanceId();
[[nodiscard]] Type ExdChatsId();
[[nodiscard]] Type ExdPrivacyId();
[[nodiscard]] Type ExdAiHubId();
[[nodiscard]] Type ExdPluginsId();
[[nodiscard]] Type ExdOtherId();

// Existing sub-pages (preserved for callers & deep links)
[[nodiscard]] Type ExdPluginsEngineId();
[[nodiscard]] Type ExdNavigationId();
[[nodiscard]] Type ExdAiChatId();
void ShowExdAiBox(not_null<Window::SessionController*> controller);
[[nodiscard]] Type ExdNetworkId();
[[nodiscard]] Type ExdUpdatesId();
[[nodiscard]] Type ExdSupportId();
[[nodiscard]] Type ExdIconsId();

// Inline sub-pages (replacing modal GenericBox settings screens)
[[nodiscard]] Type ExdGlassId();
[[nodiscard]] Type ExdFontsId();
[[nodiscard]] Type ExdQrId();
[[nodiscard]] Type ExdAvatarShapesId();
[[nodiscard]] Type ExdChipFoldersId();
[[nodiscard]] Type ExdFabId();
[[nodiscard]] Type ExdPillStackId();
[[nodiscard]] Type ExdWeatherId();
[[nodiscard]] Type ExdPlayerId();
[[nodiscard]] Type ExdMenusButtonsId();
[[nodiscard]] Type ExdHideElementsId();
[[nodiscard]] Type ExdFeedId();
[[nodiscard]] Type ExdVoiceChangerId();
[[nodiscard]] Type ExdMediaCameraId();
[[nodiscard]] Type ExdInlineMathId();
[[nodiscard]] Type ExdTorId();
[[nodiscard]] Type ExdDeviceSpoofId();
[[nodiscard]] Type ExdCloudId();
[[nodiscard]] Type ExdTranslateId();
[[nodiscard]] Type ExdProfileStylingId();

void FillExdPluginsEngine(
	not_null<Ui::VerticalLayout*> container,
	not_null<Window::SessionController*> controller);
void ShowExdSupportBox(not_null<Window::SessionController*> controller);
void ShowExdBadgeBox(
	not_null<Window::SessionController*> controller,
	not_null<PeerData*> peer,
	const QString &text,
	bool supporter,
	bool second = false);
void ShowExdAppIconBox(not_null<Window::SessionController*> controller);

// Wide Settings Search
struct ExdFound {
	QString id;
	QString deeplink;
	QString url;
	TextWithEntities title;
	Type section = nullptr;
};
struct ExdFoundGroup {
	QString title;
	std::vector<ExdFound> list;
};
[[nodiscard]] std::vector<ExdFoundGroup> ExdSearchAll(
	not_null<Window::SessionController*> controller,
	const QString &query);
void OpenExdFound(
	not_null<Window::SessionController*> controller,
	const ExdFound &found,
	Fn<void(Type)> show);

} // namespace Settings
