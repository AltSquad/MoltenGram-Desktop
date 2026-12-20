#pragma once

class PeerData;

namespace Main {
class Session;
} // namespace Main

namespace Ui::Text {
class CustomEmoji;
struct CustomEmojiPaintContext;
} // namespace Ui::Text

namespace Window {
class SessionController;
} // namespace Window

namespace Exd {

enum class BadgeKind {
	None,
	Porter,
	PorterChannel,
	Developer,
	OfficialChannel,
	Supporter,
	Custom,
	Bughunter,
	Helper,
	Donor,
};

enum class BadgeDisplayMode {
	AfterName = 0,
	BeforeName = 1,
	Both = 2,
};

struct TrustedSource {
	uint64 id = 0;
	QString username;
};

void StartBadges();
void RefreshBadges(Fn<void(bool)> onDone = nullptr);
[[nodiscard]] rpl::producer<> BadgesChanges();
[[nodiscard]] rpl::producer<bool> BadgesRefreshed();
[[nodiscard]] bool BadgesEnabled();
void SetBadgesEnabled(bool enabled);
[[nodiscard]] int BadgesDisplayMode();
void SetBadgesDisplayMode(int mode);
[[nodiscard]] int BadgesLoadedCount();
void EnsureBadgePackResolved(Main::Session *session, bool force = false);
void PaintBadgeEmoji(
	QPainter &p,
	not_null<Ui::Text::CustomEmoji*> emoji,
	const Ui::Text::CustomEmojiPaintContext &context);

[[nodiscard]] BadgeKind BadgeKindFor(not_null<PeerData*> peer);
[[nodiscard]] DocumentId BadgeEmoji(not_null<PeerData*> peer);
[[nodiscard]] DocumentId BadgeEmojiAfterName(not_null<PeerData*> peer);
[[nodiscard]] DocumentId BadgeEmojiBeforeName(not_null<PeerData*> peer);
[[nodiscard]] DocumentId BadgeSecondEmoji(not_null<PeerData*> peer);
[[nodiscard]] QString BadgeSecondText(not_null<PeerData*> peer);
[[nodiscard]] int BadgeNumber(not_null<PeerData*> peer);
[[nodiscard]] int BadgeHolders(not_null<PeerData*> peer);
[[nodiscard]] bool BadgeIsCustom(not_null<PeerData*> peer);
[[nodiscard]] QString BadgeCustomText(not_null<PeerData*> peer);
[[nodiscard]] QString BadgeRole(not_null<PeerData*> peer);
[[nodiscard]] DocumentId BadgeTypeEmoji(const QString &type);
[[nodiscard]] bool IsBadgeEmoji(DocumentId id);
[[nodiscard]] std::optional<std::vector<TrustedSource>> TrustedSources();
[[nodiscard]] bool IsTrustedHash(const QString &sha256);

void ShowBadgeSheet(
	not_null<Window::SessionController*> controller,
	not_null<PeerData*> peer,
	bool second = false,
	Fn<void()> onEditCustom = nullptr);

} // namespace Exd
