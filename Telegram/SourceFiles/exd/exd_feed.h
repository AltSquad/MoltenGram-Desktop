#pragma once

#include <QtCore/QString>
#include <utility>
#include <vector>

namespace Main {
class Session;
} // namespace Main

namespace Window {
class SessionController;
} // namespace Window

namespace Exd {

struct FeedCategorySummary {
	QString title;
	int count = 0;
};

void ShowChannelFeed(not_null<Window::SessionController*> controller);
void ShowFeedSettings(not_null<Window::SessionController*> controller);
[[nodiscard]] std::vector<FeedCategorySummary> FeedCategoriesSummary();
[[nodiscard]] std::pair<int, int> FeedShownCounts(
	not_null<Main::Session*> session);
void ShowFeedCategoryEditor(
	not_null<Window::SessionController*> controller,
	int index,
	Fn<void()> done = nullptr);
void ShowFeedShownChannelsPicker(
	not_null<Window::SessionController*> controller,
	Fn<void()> done = nullptr);
[[nodiscard]] int FeedUnreadCount(not_null<Main::Session*> session);
[[nodiscard]] bool IsFeedList(const void *delegate);

} // namespace Exd
