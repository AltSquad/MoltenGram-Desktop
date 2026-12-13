/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"

#include <QtCore/QRect>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtGui/QPixmap>
#include <optional>
#include <vector>

class HistoryItem;
class PeerData;
class QWidget;

namespace HistoryView {
class Element;
} // namespace HistoryView

namespace Window {
class SessionController;
} // namespace Window

namespace Ui {
class VerticalLayout;
} // namespace Ui

struct TextWithEntities;

namespace Exd::ChatExtras {

enum class DoubleTapAction : int {
	None = 0,
	Reaction = 1,
	Reply = 2,
	Translate = 3,
	Copy = 4,
	ForwardToSaved = 5,
	Edit = 6,
	Forward = 7,
};

struct DoubleTapCallbacks {
	Fn<void()> reply;
	Fn<void()> edit;
	Fn<void()> copy;
	Fn<void()> forward;
	Fn<void()> favoriteReaction;
};

enum class DeleteAnimation : int {
	Off = 0,
	Md3Spring = 1,
	Dissolve = 2,
};

struct RetainedQuote {
	FullMsgId fullId;
	QString authorName;
	QString text;
	TimeId date = 0;

	[[nodiscard]] bool empty() const {
		return text.isEmpty() && authorName.isEmpty();
	}
};

// --- Configuration: Double-Tap Action ---
[[nodiscard]] bool DoubleTapEnabled();
void SetDoubleTapEnabled(bool enabled);

[[nodiscard]] DoubleTapAction IncomingAction();
void SetIncomingAction(DoubleTapAction action);

[[nodiscard]] DoubleTapAction OutgoingAction();
void SetOutgoingAction(DoubleTapAction action);

[[nodiscard]] QString DefaultReactionEmoji();
void SetDefaultReactionEmoji(const QString &emoji);

[[nodiscard]] QString ActionName(DoubleTapAction action);
[[nodiscard]] QString ActionId(DoubleTapAction action);
[[nodiscard]] DoubleTapAction ActionFromId(const QString &id);
[[nodiscard]] DoubleTapAction ActionFromInt(int val);
[[nodiscard]] int ActionToInt(DoubleTapAction action);
[[nodiscard]] DoubleTapAction ActionFromLegacyInt(int legacyVal);
[[nodiscard]] int ActionToLegacyInt(DoubleTapAction action);
[[nodiscard]] DoubleTapAction ResolveDoubleTapAction(bool outgoing);
[[nodiscard]] const std::vector<DoubleTapAction> &AllActions();

// Double-Tap Action Dispatcher & Execution
bool HandleDoubleTap(
	not_null<Window::SessionController*> controller,
	not_null<HistoryItem*> item,
	HistoryView::Element *view = nullptr);

bool HandleDoubleTap(
	not_null<Window::SessionController*> controller,
	not_null<HistoryItem*> item,
	HistoryView::Element *view,
	const DoubleTapCallbacks &callbacks);

bool HandleDoubleTapAction(
	DoubleTapAction action,
	not_null<Window::SessionController*> controller,
	not_null<HistoryItem*> item,
	HistoryView::Element *view = nullptr);

bool HandleDoubleTapAction(
	DoubleTapAction action,
	not_null<Window::SessionController*> controller,
	not_null<HistoryItem*> item,
	HistoryView::Element *view,
	const DoubleTapCallbacks &callbacks);

// --- Message Delete Animation (P1-6) ---
// 0 = Off, 1 = MD3 Spring (scale + fade), 2 = Dissolve (opacity + upward drift)
[[nodiscard]] int DeleteAnimationStyle();
void SetDeleteAnimationStyle(int style);
void NoteDeleteBatch(int batchCount);
[[nodiscard]] bool CanShowDeleteAnimation(int batchCount = 1);
void ShowDeleteAnimation(
	QWidget *parent,
	QPixmap snapshot,
	QRect geometry,
	int batchCount = 1);

// --- Configuration: Deleted Reply Quote Retention ---
[[nodiscard]] bool DeletedReplyQuoteEnabled();
void SetDeletedReplyQuoteEnabled(bool enabled);

[[nodiscard]] bool ReplyToDeletedAsQuoteEnabled();
void SetReplyToDeletedAsQuoteEnabled(bool enabled);

// Retention Store API (accountId = 0 uses the active session userId when available)
void RetainMessage(not_null<const HistoryItem*> item);
void RetainReply(not_null<const HistoryItem*> replyingItem);
void RetainQuote(
	FullMsgId id,
	const QString &authorName,
	const QString &text,
	TimeId date = 0,
	uint64 accountId = 0);
void RetainQuote(
	PeerId peerId,
	MsgId msgId,
	const QString &authorName,
	const QString &text,
	TimeId date = 0,
	uint64 accountId = 0);

[[nodiscard]] std::optional<RetainedQuote> FindRetainedQuote(
	FullMsgId id,
	uint64 accountId = 0);
[[nodiscard]] std::optional<RetainedQuote> FindRetainedQuote(
	PeerId peerId,
	MsgId msgId,
	uint64 accountId = 0);
[[nodiscard]] bool HasRetainedQuote(
	PeerId peerId,
	MsgId msgId,
	uint64 accountId = 0);

// Display & Formatting Helpers
[[nodiscard]] QString FormatPreservedSnippet(
	const RetainedQuote &quote,
	int maxLen = 120);

[[nodiscard]] QString PreservedQuoteForDisplay(
	PeerId peerId,
	MsgId msgId,
	const QString &fallback = QString(),
	uint64 accountId = 0);

[[nodiscard]] QString PreservedAuthorForDisplay(
	PeerId peerId,
	MsgId msgId,
	const QString &fallback = QString(),
	uint64 accountId = 0);

bool ResolveDeletedReplyState(
	PeerId peerId,
	MsgId msgId,
	QString &stateTextOut,
	uint64 accountId = 0);

// Quote Rewrite for outgoing replies to deleted messages
[[nodiscard]] bool ShouldRewriteReplyToQuote(
	not_null<const HistoryItem*> targetItem);
[[nodiscard]] TextWithEntities BuildQuotePrefix(
	const RetainedQuote &quote);
[[nodiscard]] TextWithEntities RewriteReplyToQuote(
	const RetainedQuote &quote,
	const TextWithEntities &replyText);

void ClearRetainedQuotes(uint64 accountId = 0);
[[nodiscard]] size_t RetainedQuotesCount(uint64 accountId = 0);


// --- Local Message Bookmarks ---
struct MessageBookmark {
	uint64 peerId = 0;
	int64 msgId = 0;
	QString chatTitle;
	QString authorName;
	QString snippet;
	int64 savedAt = 0;
};

[[nodiscard]] bool IsBookmarked(FullMsgId id, uint64 accountId = 0);
bool ToggleBookmark(not_null<const HistoryItem*> item);
void RemoveBookmark(FullMsgId id, uint64 accountId = 0);
[[nodiscard]] std::vector<MessageBookmark> AllBookmarks(uint64 accountId = 0);
[[nodiscard]] size_t BookmarksCount(uint64 accountId = 0);
void ClearBookmarks(uint64 accountId = 0);
void ShowBookmarksBox(not_null<Window::SessionController*> controller);


// --- Local Names (Per-Peer Aliases) ---
[[nodiscard]] QString LocalNameFor(uint64 peerId, uint64 accountId = 0);
[[nodiscard]] const QString *LocalNamePtr(uint64 peerId, uint64 accountId = 0);
void SetLocalName(uint64 peerId, const QString &alias, uint64 accountId = 0);
void ClearLocalName(uint64 peerId, uint64 accountId = 0);
void ShowLocalNameBox(
	not_null<Window::SessionController*> controller,
	not_null<PeerData*> peer);
void ShowLocalNamesManagerBox(not_null<Window::SessionController*> controller);

// --- Regex Message Filters (Global & Per-Chat) ---
struct RegexFilterRule {
	QString pattern;
	uint64 peerId = 0; // 0 = global
	bool enabled = true;
};
[[nodiscard]] std::vector<RegexFilterRule> AllRegexFilters(uint64 accountId = 0);
bool AddRegexFilter(const QString &pattern, uint64 peerId = 0, uint64 accountId = 0);
void RemoveRegexFilter(int index, uint64 accountId = 0);
[[nodiscard]] bool HasRegexFilters(uint64 accountId = 0);
[[nodiscard]] bool MatchesRegexFilter(
	uint64 peerId,
	const QString &text,
	uint64 accountId = 0);
void ShowRegexFiltersBox(not_null<Window::SessionController*> controller);

// --- Settings UI ---
void ShowSettingsBox(not_null<Window::SessionController*> controller);
void SetupSettings(
	not_null<Ui::VerticalLayout*> container,
	not_null<Window::SessionController*> controller);
void AddDoubleTapSettings(
	not_null<Ui::VerticalLayout*> container,
	not_null<Window::SessionController*> controller);
void AddDeletedReplyQuoteSettings(
	not_null<Ui::VerticalLayout*> container,
	not_null<Window::SessionController*> controller);

} // namespace Exd::ChatExtras
