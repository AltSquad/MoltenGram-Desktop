/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "history/view/media/history_view_media_grouped.h"
#include "ui/painter.h"

#include "exd/exd_config.h"
#include "data/data_peer.h"
#include "history/history.h"
#include "history/history_item_components.h"
#include "history/history_item.h"
#include "history/view/history_view_element.h"
#include "history/view/history_view_cursor_state.h"
#include "history/view/history_view_message.h"
#include "data/data_document.h"
#include "data/data_media_types.h"
#include "data/data_session.h"
#include "main/main_session.h"
#include "storage/storage_shared_media.h"
#include "history/view/history_view_cursor_state.h"
#include "history/view/history_view_element.h"
#include "history/view/history_view_message.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "lang/lang_keys.h"
#include "layout/layout_selection.h"
#include "media/streaming/media_streaming_utility.h"
#include "ui/basic_click_handlers.h"
#include "ui/grouped_layout.h"
#include "storage/storage_shared_media.h"
#include "ui/chat/chat_style.h"
#include "ui/chat/chat_style_radius.h"
#include "ui/chat/message_bubble.h"
#include "ui/text/text_options.h"
#include "ui/grouped_layout.h"
#include "ui/power_saving.h"

#include "styles/style_chat.h"

#include <QtGui/QImage>
#include <QtGui/QPainterPath>
#include <QtGui/QRegion>

#include <algorithm>
#include <cmath>

#include <QtGui/QPainter>
namespace HistoryView {
namespace {

[[nodiscard]] bool IsHostedInstantViewMedia(not_null<const Element*> parent) {
	return parent->Get<InstantViewMediaRuntime>() != nullptr;
}

constexpr auto kCarouselSnapIdleMs = crl::time(140);
constexpr auto kCarouselDiscreteWheelThreshold = 60;
constexpr auto kCarouselSwipeBiasThreshold = 0.22;
constexpr auto kCarouselMaxSavedIndices = size_t(256);

struct SavedCarouselEntry {
	uint64 sessionId = 0;
	FullMsgId itemId;
	int activeIndex = 0;
};

[[nodiscard]] std::vector<SavedCarouselEntry> &SavedCarouselIndices() {
	static auto entries = std::vector<SavedCarouselEntry>();
	return entries;
}

[[nodiscard]] int LoadSavedCarouselIndex(uint64 sessionId, FullMsgId itemId) {
	if (!sessionId || !itemId) {
		return 0;
	}
	auto &entries = SavedCarouselIndices();
	for (auto i = entries.begin(); i != entries.end(); ++i) {
		if (i->sessionId == sessionId && i->itemId == itemId) {
			const auto found = *i;
			if (i + 1 != entries.end()) {
				entries.erase(i);
				entries.push_back(found);
			}
			return found.activeIndex;
		}
	}
	return 0;
}

void SaveCarouselIndex(uint64 sessionId, FullMsgId itemId, int activeIndex) {
	if (!sessionId || !itemId) {
		return;
	}
	auto &entries = SavedCarouselIndices();
	for (auto i = entries.begin(); i != entries.end(); ++i) {
		if (i->sessionId == sessionId && i->itemId == itemId) {
			entries.erase(i);
			break;
		}
	}
	if (activeIndex <= 0) {
		return;
	}
	if (entries.size() >= kCarouselMaxSavedIndices) {
		entries.erase(entries.begin());
	}
	entries.push_back({ sessionId, itemId, activeIndex });
}

std::vector<Ui::GroupMediaLayout> LayoutPlaylist(
		const std::vector<QSize> &sizes) {
	Expects(!sizes.empty());

	auto result = std::vector<Ui::GroupMediaLayout>();
	result.reserve(sizes.size());
	const auto width = ranges::max_element(
		sizes,
		std::less<>(),
		&QSize::width)->width();
	auto top = 0;
	for (const auto &size : sizes) {
		result.push_back({
			.geometry = QRect(0, top, width, size.height()),
			.sides = RectPart::Left | RectPart::Right
		});
		top += size.height();
	}
	result.front().sides |= RectPart::Top;
	result.back().sides |= RectPart::Bottom;
	return result;
}

} // namespace

GroupedMedia::Part::Part(
	not_null<Element*> parent,
	not_null<Data::Media*> media,
	int groupIndex)
: item(media->parent())
, content(media->createView(parent, item))
, groupIndex(groupIndex) {
	Assert(media->canBeGrouped());
}

GroupedMedia::GroupedMedia(
	not_null<Element*> parent,
	const std::vector<std::unique_ptr<Data::Media>> &medias)
: Media(parent) {
	for (const auto &media : medias | ranges::views::take(kMaxSize)) {
		appendPart(media.get(), int(_parts.size()));
	}

	Ensures(!_parts.empty());
	subscribeCarouselConfig();
}

GroupedMedia::GroupedMedia(
	not_null<Element*> parent,
	const std::vector<not_null<HistoryItem*>> &items)
: Media(parent) {
	const auto count = std::min(int(items.size()), kMaxSize);
	for (auto i = 0; i != count; ++i) {
		const auto item = items[i];
		if (item->computeUnavailableReason().isEmpty()) {
			appendPart(item->media(), i);
		}
	}

	Ensures(!_parts.empty());
	subscribeCarouselConfig();
}

GroupedMedia::~GroupedMedia() {
	_lifetime.destroy();
	_carouselSpringAnim.stop();
	if (_carouselSnapTimer) {
		_carouselSnapTimer->cancel();
		_carouselSnapTimer = nullptr;
	}
	// Destroy all parts while the media object is still not destroyed.
	base::take(_parts);
}

HistoryItem *GroupedMedia::itemForText() const {
	if (_mode == Mode::Column) {
		return Media::itemForText();
	} else if (!_captionItem) {
		_captionItem = [&]() -> HistoryItem* {
			auto result = (HistoryItem*)nullptr;
			for (const auto &part : _parts) {
				if (!part.item->emptyText()) {
					if (result == part.item) {
						// All parts are from the same message, that means
						// this is an album with a single item, single text.
						return result;
					} else if (result) {
						return nullptr;
					} else {
						result = part.item;
					}
				}
			}
			return result;
		}();
	}
	return *_captionItem;
}

bool GroupedMedia::hideMessageText() const {
	return (_mode == Mode::Column);
}

GroupedMedia::Mode GroupedMedia::DetectMode(not_null<Data::Media*> media) {
	const auto document = media->document();
	return (document
		&& !document->isVideoFile()
		&& !document->isAnimation())
		? Mode::Column
		: Mode::Grid;
}

bool GroupedMedia::computeUseCarousel() const {
	return (_mode == Mode::Grid)
		&& (_parts.size() >= 2)
		&& (_parent->media() == this)
		&& !IsHostedInstantViewMedia(_parent)
		&& (_parent->context() != Context::MediaEditor)
		&& Exd::MediaCarousel::Enabled();
}

bool GroupedMedia::useCarousel() const {
	return _carouselMode
		&& (_mode == Mode::Grid)
		&& (_parts.size() >= 2);
}

int GroupedMedia::carouselCornerRadius() const {
	if (_parent->hasBubble()) {
		const auto pad = Exd::MediaCarousel::OuterPadding();
		return std::clamp(
			Ui::BubbleRadiusLarge() - pad / 2,
			style::ConvertScale(16),
			style::ConvertScale(24));
	}
	return style::ConvertScale(24);
}

float64 GroupedMedia::carouselScrollPosition() const {
	const auto count = int(_parts.size());
	if (count <= 1) {
		return 0.;
	}
	const auto target = float64(std::clamp(_carouselState.activeIndex, 0, count - 1));
	const auto raw = _carouselGestureActive ? _carouselScrollPos : target;
	return std::isfinite(raw)
		? std::clamp(raw, 0., float64(count - 1))
		: target;
}

void GroupedMedia::ensureCarouselLayout() const {
	const auto count = int(_parts.size());
	const auto w = width();
	const auto h = height();
	const auto radius = carouselCornerRadius();
	const auto scale = style::Scale();
	const auto rtl = style::RightToLeft();
	if (!_carouselLayoutDirty
		&& !_carouselSpringAnim.animating()
		&& _carouselLayout.size == QSize(w, h)
		&& _carouselLayout.itemCount == count
		&& _carouselLayout.cornerRadius == radius
		&& _carouselLayout.scale == scale
		&& _carouselLayout.rtl == rtl
		&& (!_carouselLayout.cards.empty() || w <= 0 || h <= 0 || count <= 0)) {
		return;
	}
	_carouselState.activeIndex = (count > 0)
		? std::clamp(_carouselState.activeIndex, 0, count - 1)
		: 0;
	if (_carouselGestureActive) {
		_carouselLayout = Exd::MediaCarousel::ComputeLayout(
			w,
			h,
			count,
			carouselScrollPosition(),
			radius);
	} else {
		if (_carouselState.slotWidths.empty()
			|| _carouselState.lastWidth != w
			|| _carouselState.lastItemCount != count) {
			Exd::MediaCarousel::SyncStateImmediate(_carouselState, w, count);
		}
		_carouselLayout = Exd::MediaCarousel::ComputeLayout(
			w,
			h,
			count,
			_carouselState,
			radius);
	}
	_carouselLayoutDirty = false;
}

void GroupedMedia::ensureGridInitialLayout() {
	if (_mode != Mode::Grid || _parts.empty()) {
		return;
	}
	auto hasGeometry = false;
	for (const auto &part : _parts) {
		if (!part.initialGeometry.isEmpty()) {
			hasGeometry = true;
			break;
		}
	}
	if (hasGeometry) {
		return;
	}
	std::vector<QSize> sizes;
	sizes.reserve(_parts.size());
	auto index = 0;
	for (const auto &part : _parts) {
		const auto last = (++index == _parts.size());
		sizes.push_back(part.content->sizeForGroupingOptimal(0, last));
	}
	const auto layout = Ui::LayoutMediaGroup(
		sizes,
		st::historyGroupWidthMax,
		st::historyGroupWidthMin,
		st::historyGroupSkip);
	Assert(layout.size() == _parts.size());
	for (auto i = 0, count = int(layout.size()); i != count; ++i) {
		_parts[i].initialGeometry = layout[i].geometry;
		_parts[i].sides = layout[i].sides;
	}
}

void GroupedMedia::restoreSavedCarouselIndex() {
	if (_carouselIndexRestored || _parts.empty()) {
		return;
	}
	_carouselIndexRestored = true;
	const auto saved = LoadSavedCarouselIndex(
		history()->session().uniqueId(),
		_parent->data()->fullId());
	const auto clamped = std::clamp(saved, 0, int(_parts.size()) - 1);
	_carouselState.activeIndex = clamped;
	_carouselScrollPos = float64(clamped);
	_carouselLayoutDirty = true;
}

void GroupedMedia::subscribeCarouselConfig() {
	if (_mode != Mode::Grid || _parts.size() < 2) {
		return;
	}
	Exd::Config::Instance().changes(
	) | rpl::filter([](const QString &key) {
		return (key == u"md3_media_carousel"_q)
			|| (key == u"md3"_q)
			|| (key == u"carousel_scroll_mode"_q);
	}) | rpl::on_next([=](const QString &key) {
		if (key == u"carousel_scroll_mode"_q) {
			const auto mode = Exd::MediaCarousel::CurrentScrollMode();
			if (mode != Exd::MediaCarousel::ScrollMode::Wheel
				&& _carouselGestureActive) {
				_carouselGestureActive = false;
				if (_carouselSnapTimer) {
					_carouselSnapTimer->cancel();
				}
				setCarouselActiveIndex(_carouselState.activeIndex, true);
			}
			if (useCarousel()) {
				repaint();
			}
			return;
		}
		const auto nextMode = computeUseCarousel();
		if (nextMode == _carouselMode) {
			return;
		}
		_carouselMode = nextMode;
		_carouselLayoutDirty = true;
		if (!_carouselMode) {
			_carouselSpringAnim.stop();
			_carouselGestureActive = false;
			if (_carouselSnapTimer) {
				_carouselSnapTimer->cancel();
			}
		}
		history()->owner().requestItemResize(_parent->data());
		repaint();
	}, _lifetime);
}

void GroupedMedia::stopUnfocusedCarouselAnimations() const {
	const auto count = int(_parts.size());
	const auto active = std::clamp(_carouselState.activeIndex, 0, std::max(0, count - 1));
	for (auto i = 0; i != count; ++i) {
		if (i != active) {
			_parts[i].content->stopAnimation();
		}
	}
}

void GroupedMedia::startCarouselSpring() const {
	if (!_carouselSpringInited) {
		_carouselSpringInited = true;
		const auto weak = base::make_weak(const_cast<GroupedMedia*>(this));
		_carouselSpringAnim.init([weak](crl::time now) {
			if (const auto that = weak.get()) {
				const auto count = int(that->_parts.size());
				const auto moving = Exd::MediaCarousel::StepSpring(
					that->_carouselState,
					that->width(),
					count,
					now);
				that->_carouselLayoutDirty = true;
				that->repaint();
				if (!moving) {
					that->_carouselSpringAnim.stop();
				}
			}
		});
	}
	if (!_carouselSpringAnim.animating()) {
		_carouselState.lastTick = crl::now();
		_carouselSpringAnim.start();
	}
}

void GroupedMedia::setCarouselActiveIndex(int targetIndex, bool animate) const {
	const auto count = int(_parts.size());
	if (count <= 0) {
		return;
	}
	const auto clamped = std::clamp(targetIndex, 0, count - 1);
	const auto wasActive = _carouselState.activeIndex;
	const auto wasGesture = _carouselGestureActive;
	_carouselState.activeIndex = clamped;
	_carouselScrollPos = float64(clamped);
	_carouselGestureActive = false;
	if (_carouselSnapTimer) {
		_carouselSnapTimer->cancel();
	}
	SaveCarouselIndex(
		history()->session().uniqueId(),
		_parent->data()->fullId(),
		clamped);
	stopUnfocusedCarouselAnimations();
	if (animate && width() > 0 && (clamped != wasActive || wasGesture || _carouselSpringAnim.animating())) {
		if (_carouselState.slotWidths.empty()
			|| _carouselState.lastWidth != width()
			|| _carouselState.lastItemCount != count) {
			_carouselState.activeIndex = std::clamp(wasActive, 0, count - 1);
			Exd::MediaCarousel::SyncStateImmediate(_carouselState, width(), count);
			_carouselState.activeIndex = clamped;
		}
		startCarouselSpring();
	} else {
		_carouselSpringAnim.stop();
		Exd::MediaCarousel::SyncStateImmediate(_carouselState, width(), count);
	}
	_carouselLayoutDirty = true;
	ensureCarouselLayout();
	repaint();
}

void GroupedMedia::snapCarouselScroll() const {
	const auto count = int(_parts.size());
	if (count <= 0) {
		_carouselGestureActive = false;
		return;
	}
	const auto pos = carouselScrollPosition();
	const auto delta = pos - float64(_carouselDragStartIndex);
	auto target = int(std::lround(pos));
	if (std::abs(delta) >= kCarouselSwipeBiasThreshold
		&& std::abs(delta) < 0.5) {
		target = _carouselDragStartIndex + ((delta > 0.) ? 1 : -1);
	}
	setCarouselActiveIndex(target, true);
}

ClickHandlerPtr GroupedMedia::carouselPrevHandler() const {
	if (!_carouselPrevLink) {
		const auto weak = base::make_weak(const_cast<GroupedMedia*>(this));
		_carouselPrevLink = std::make_shared<LambdaClickHandler>([weak] {
			if (const auto that = weak.get(); that && that->useCarousel()) {
				that->setCarouselActiveIndex(
					that->_carouselState.activeIndex - 1,
					true);
			}
		});
	}
	return _carouselPrevLink;
}

ClickHandlerPtr GroupedMedia::carouselNextHandler() const {
	if (!_carouselNextLink) {
		const auto weak = base::make_weak(const_cast<GroupedMedia*>(this));
		_carouselNextLink = std::make_shared<LambdaClickHandler>([weak] {
			if (const auto that = weak.get(); that && that->useCarousel()) {
				that->setCarouselActiveIndex(
					that->_carouselState.activeIndex + 1,
					true);
			}
		});
	}
	return _carouselNextLink;
}

ClickHandlerPtr GroupedMedia::carouselCardHandler(int index) const {
	if (index < 0 || index >= int(_parts.size())) {
		return nullptr;
	}
	auto &cached = _parts[index].carouselFocusLink;
	if (!cached) {
		const auto weak = base::make_weak(const_cast<GroupedMedia*>(this));
		cached = std::make_shared<LambdaClickHandler>([weak, index] {
			if (const auto that = weak.get(); that && that->useCarousel()) {
				that->setCarouselActiveIndex(index, true);
			}
		});
	}
	return cached;
}

QPoint GroupedMedia::carouselInfoAnchor() const {
	const auto hero = _carouselLayout.heroRect.isEmpty()
		? QRect(0, 0, width(), height())
		: _carouselLayout.heroRect;
	const auto cornerInset = std::max(
		0,
		(_carouselLayout.cornerRadius / 3) - st::msgDateImgDelta);
	const auto right = std::max(
		hero.left() + 1,
		hero.right() + 1 - cornerInset);
	const auto bottom = std::max(
		hero.top() + 1,
		hero.bottom() + 1 - cornerInset);
	return QPoint(right, bottom);
}

bool GroupedMedia::hasUnrevealedCarouselSpoilerTag(Media *tagged) const {
	return tagged
		&& (_parent->context() != Context::MediaEditor)
		&& (tagged->spoilerTagLink() != nullptr);
}

QSize GroupedMedia::countOptimalSize() {
	_purchasedPriceTag = hasPurchasedTag();
	_carouselMode = computeUseCarousel();

	if (useCarousel()) {
		restoreSavedCarouselIndex();
		_carouselItemSizes.clear();
		_carouselItemSizes.reserve(_parts.size());
		auto index = 0;
		for (const auto &part : _parts) {
			const auto last = (++index == _parts.size());
			_carouselItemSizes.push_back(
				part.content->sizeForGroupingOptimal(0, last));
		}
		const auto w = st::historyGroupWidthMax;
		const auto h = Exd::MediaCarousel::OptimalHeight(
			w,
			int(_parts.size()),
			_carouselItemSizes);
		Exd::MediaCarousel::SyncStateImmediate(
			_carouselState,
			w,
			int(_parts.size()));
		_carouselLayout = Exd::MediaCarousel::ComputeLayout(
			w,
			h,
			int(_parts.size()),
			_carouselState,
			carouselCornerRadius());
		_carouselLayoutDirty = false;
		return { w, h };
	}
	_carouselItemSizes.clear();

	std::vector<QSize> sizes;
	const auto partsCount = _parts.size();
	sizes.reserve(partsCount);
	auto maxWidth = 0;
	if (_mode == Mode::Column) {
		for (const auto &part : _parts) {
			const auto &media = part.content;
			media->setBubbleRounding(bubbleRounding());
			media->initDimensions();
			accumulate_max(maxWidth, media->maxWidth());
		}
		auto index = 0;
		for (const auto &part : _parts) {
			const auto last = (++index == _parts.size());
			accumulate_max(
				maxWidth,
				part.content->widenGroupingMaxWidth(maxWidth, last));
		}
	}
	auto index = 0;
	for (const auto &part : _parts) {
		const auto last = (++index == _parts.size());
		sizes.push_back(
			part.content->sizeForGroupingOptimal(maxWidth, last));
	}

	const auto layout = (_mode == Mode::Grid)
		? Ui::LayoutMediaGroup(
			sizes,
			st::historyGroupWidthMax,
			st::historyGroupWidthMin,
			st::historyGroupSkip)
		: LayoutPlaylist(sizes);
	Assert(layout.size() == _parts.size());

	auto minHeight = 0;
	for (auto i = 0, count = int(layout.size()); i != count; ++i) {
		const auto &item = layout[i];
		accumulate_max(maxWidth, item.geometry.x() + item.geometry.width());
		accumulate_max(minHeight, item.geometry.y() + item.geometry.height());
		_parts[i].initialGeometry = item.geometry;
		_parts[i].sides = item.sides;
	}

	if (_mode == Mode::Column
		&& isBubbleBottom()
		&& _parts.back().item->emptyText()) {
		const auto item = _parent->data();
		const auto msgsigned = item->Get<HistoryMessageSigned>();
		const auto views = item->Get<HistoryMessageViews>();
		if ((msgsigned && !msgsigned->isAnonymousRank)
			|| (views
				&& (views->views.count >= 0 || views->replies.count > 0))
			|| displayedEditBadge()) {
			minHeight += st::msgDateFont->height - st::msgDateDelta.y();
		}
	}

	const auto groupPadding = groupedPadding();
	minHeight += groupPadding.top() + groupPadding.bottom();

	return { maxWidth, minHeight };
}

QSize GroupedMedia::countCurrentSize(int newWidth) {
	const auto item = _parent->data();
	const auto widePost = Exd::Bool((_parent->context() == Context::Pinned) ? u"feed_wide_posts"_q : u"wide_posts"_q)
		&& item->isPost()
		&& item->history()->peer->isBroadcast()
		&& !_parent->hasOutLayout();
	const auto hostedInstantView = (_mode == Mode::Grid)
		&& (IsHostedInstantViewMedia(_parent) || widePost);
	if (!hostedInstantView) {
		accumulate_min(newWidth, maxWidth());
	}
	if (useCarousel()) {
		if (newWidth < st::historyGroupWidthMin) {
			_carouselLayout = {};
			_carouselLayoutDirty = true;
			return { newWidth, 0 };
		}
		const auto h = Exd::MediaCarousel::OptimalHeight(
			newWidth,
			int(_parts.size()),
			_carouselItemSizes);
		if (!_carouselSpringAnim.animating()
			|| _carouselState.lastWidth != newWidth
			|| _carouselState.lastItemCount != int(_parts.size())) {
			Exd::MediaCarousel::SyncStateImmediate(
				_carouselState,
				newWidth,
				int(_parts.size()));
		}
		_carouselLayout = Exd::MediaCarousel::ComputeLayout(
			newWidth,
			h,
			int(_parts.size()),
			_carouselState,
			carouselCornerRadius());
		_carouselLayoutDirty = false;
		return { newWidth, h };
	}
	auto newHeight = 0;
	if (_mode == Mode::Grid && newWidth < st::historyGroupWidthMin) {
		return { newWidth, newHeight };
	} else if (_mode == Mode::Column) {
		auto top = 0;
		for (auto &part : _parts) {
			const auto size = part.content->sizeForGrouping(newWidth);
			part.geometry = QRect(0, top, newWidth, size.height());
			top += size.height();
		}
		newHeight = top;
	} else {
		ensureGridInitialLayout();
		const auto factor = newWidth / float64(std::max(1, maxWidth()));
		for (auto &part : _parts) {
			part.geometry = Ui::ScaleGroupMediaGeometry(
				{ part.initialGeometry, part.sides },
				factor,
				st::historyGroupSkip);
			accumulate_max(newHeight, part.geometry.bottom() + 1);
		}
	}
	if (_mode == Mode::Column
		&& isBubbleBottom()
		&& _parts.back().item->emptyText()) {
		const auto item = _parent->data();
		const auto msgsigned = item->Get<HistoryMessageSigned>();
		const auto views = item->Get<HistoryMessageViews>();
		if ((msgsigned && !msgsigned->isAnonymousRank)
			|| (views
				&& (views->views.count >= 0 || views->replies.count > 0))
			|| displayedEditBadge()) {
			newHeight += st::msgDateFont->height - st::msgDateDelta.y();
		}
	}

	const auto groupPadding = groupedPadding();
	newHeight += groupPadding.top() + groupPadding.bottom();

	return { newWidth, newHeight };
}

void GroupedMedia::refreshParentId(
		not_null<HistoryItem*> realParent) {
	for (const auto &part : _parts) {
		part.content->refreshParentId(part.item);
	}
}

Ui::BubbleRounding GroupedMedia::applyRoundingSides(
		Ui::BubbleRounding already,
		RectParts sides) const {
	auto result = Ui::GetCornersFromSides(sides);
	if (!(result & RectPart::TopLeft)) {
		already.topLeft = Ui::BubbleCornerRounding::None;
	}
	if (!(result & RectPart::TopRight)) {
		already.topRight = Ui::BubbleCornerRounding::None;
	}
	if (!(result & RectPart::BottomLeft)) {
		already.bottomLeft = Ui::BubbleCornerRounding::None;
	}
	if (!(result & RectPart::BottomRight)) {
		already.bottomRight = Ui::BubbleCornerRounding::None;
	}
	return already;
}

QMargins GroupedMedia::groupedPadding() const {
	if (_mode != Mode::Column) {
		return QMargins();
	}
	const auto normal = st::msgFileLayout.padding;
	const auto grouped = st::msgFileLayoutGrouped.padding;
	const auto topMinus = isBubbleTop() ? 0 : st::msgFileTopMinus;
	const auto lastHasCaption = isBubbleBottom()
		&& !_parts.back().item->emptyText();
	const auto addToBottom = lastHasCaption ? st::msgPadding.bottom() : 0;
	return QMargins(
		0,
		(normal.top() - grouped.top()) - topMinus,
		0,
		(normal.bottom() - grouped.bottom()) + addToBottom);
}

QRect GroupedMedia::groupItemRect(int index) const {
	if (useCarousel()) {
		ensureCarouselLayout();
		for (const auto &card : _carouselLayout.cards) {
			if (card.index == index) {
				const auto visible = _carouselLayout.viewport.isEmpty()
					? card.rect
					: card.rect.intersected(_carouselLayout.viewport);
				if (!visible.isEmpty()) {
					return visible;
				}
			}
		}
		return QRect(0, 0, width(), height());
	}
	const auto i = ranges::find(_parts, index, &Part::groupIndex);
	if (i != end(_parts)) {
		return i->geometry.translated(
			0,
			groupedPadding().top());
	}
	return {};
}

Media *GroupedMedia::lookupSpoilerTagMedia() const {
	// Only Photo and Gif parts implement the spoiler tag methods, and they
	// are the only kinds a Mode::Grid group holds. A Mode::Column group is
	// built from Document parts, which would hit the base class Unexpected().
	if (_parts.empty() || _mode == Mode::Column) {
		return nullptr;
	}
	const auto media = _parts.front().content.get();
	if (media && _parts.front().item->isMediaSensitive()) {
		return media;
	}
	const auto photo = media ? media->getPhoto() : nullptr;
	return (photo && photo->extendedMediaPreview()) ? media : nullptr;
}

QImage GroupedMedia::generateSpoilerTagBackground(QRect full) const {
	if (full.isEmpty()) {
		return {};
	}
	const auto ratio = style::DevicePixelRatio();
	auto result = QImage(
		full.size() * ratio,
		QImage::Format_ARGB32_Premultiplied);
	if (result.isNull()) {
		return {};
	}
	result.setDevicePixelRatio(ratio);
	result.fill(Qt::black);
	auto p = QPainter(&result);
	const auto shift = -full.topLeft();
	if (useCarousel()) {
		ensureCarouselLayout();
		const auto count = int(_parts.size());
		for (const auto &card : _carouselLayout.cards) {
			if (card.index < 0 || card.index >= count || card.rect.isEmpty()) {
				continue;
			}
			const auto background = _parts[card.index].content->spoilerTagBackground();
			const auto target = card.rect.translated(shift);
			if (background.isNull()) {
				p.fillRect(target, Qt::black);
			} else {
				p.drawImage(target, background);
			}
		}
	} else {
		const auto skip1 = st::historyGroupSkip / 2;
		const auto skip2 = st::historyGroupSkip - skip1;
		for (const auto &part : _parts) {
			if (part.geometry.isEmpty()) {
				continue;
			}
			auto background = part.content->spoilerTagBackground();
			const auto extended = part.geometry.translated(shift).marginsAdded(
				{ skip1, skip1, skip2, skip2 });
			if (background.isNull()) {
				p.fillRect(extended, Qt::black);
			} else {
				p.drawImage(extended, background);
			}
		}
	}
	p.end();

	return ::Media::Streaming::PrepareBlurredBackground(
		full.size(),
		std::move(result));
}

void GroupedMedia::drawHighlight(
		QPainter &p,
		const PaintContext &context,
		int top) const {
	if (context.highlight.opacity == 0.) {
		return;
	}
	auto selection = context.highlight.range;
	if (_mode != Mode::Column) {
		if (!selection.empty() && !IsSubGroupSelection(selection)) {
			_parent->paintCustomHighlight(
				p,
				context,
				top,
				height(),
				_parent->data().get());
		}
		return;
	}
	const auto empty = selection.empty();
	const auto subpart = IsSubGroupSelection(selection);
	const auto skip = top + groupedPadding().top();
	for (auto i = 0, count = int(_parts.size()); i != count; ++i) {
		const auto &part = _parts[i];
		const auto rect = part.geometry.translated(0, skip);
		const auto full = (!i && empty)
			|| (subpart && IsGroupItemSelection(selection, part.groupIndex))
			|| (!subpart
				&& !selection.empty()
				&& (selection.from < part.content->fullSelectionLength()));
		if (!subpart) {
			selection = part.content->skipSelection(selection);
		}
		if (full) {
			auto copy = context;
			copy.highlight.range = {};
			_parent->paintCustomHighlight(
				p,
				copy,
				rect.y(),
				rect.height(),
				part.item);
		}
	}
}

void GroupedMedia::draw(QPainter &p, const PaintContext &context) const {
	if (useCarousel()) {
		const auto count = int(_parts.size());
		const auto highlight = context.highlight.range;
		if (context.highlight.opacity > 0. && IsSubGroupSelection(highlight)) {
			const auto target = FirstGroupItemIndex(highlight);
			if (target >= 0
				&& target < count
				&& target != _lastFocusedHighlightIndex) {
				_lastFocusedHighlightIndex = target;
				if (target != _carouselState.activeIndex) {
					setCarouselActiveIndex(target, true);
				}
			}
		} else if (context.highlight.opacity == 0.) {
			_lastFocusedHighlightIndex = -1;
		}
		ensureCarouselLayout();
		if (width() <= 0 || height() <= 0 || _carouselLayout.cards.empty()) {
			return;
		}
		auto wasCache = false;
		auto nowCache = false;
		const auto fullSelection = context.selected();
		const auto selection = context.selection;
		auto selectedCount = 0;
		if (fullSelection) {
			selectedCount = (int(_carouselLayout.cards.size()) < count)
				? count
				: 0;
		} else if (IsSubGroupSelection(selection)) {
			for (auto i = 0; i != count; ++i) {
				if (IsGroupItemSelection(selection, i)) {
					++selectedCount;
				}
			}
		}
		const auto tagged = lookupSpoilerTagMedia();
		const auto hideArrowsForSpoiler = hasUnrevealedCarouselSpoilerTag(tagged);
		const auto fullRect = QRect(0, 0, width(), height());
		const auto isAnimating = _carouselSpringAnim.animating()
			|| _carouselGestureActive;
		constexpr auto kNone = Ui::BubbleCornerRounding::None;
		const auto flatRounding = Ui::BubbleRounding{ kNone, kNone, kNone, kNone };
		const auto viewport = _carouselLayout.viewport.isEmpty()
			? fullRect
			: _carouselLayout.viewport;
		p.save();
		p.setClipRect(viewport, Qt::IntersectClip);
		for (const auto &card : _carouselLayout.cards) {
			if (card.index < 0
				|| card.index >= count
				|| card.rect.isEmpty()
				|| !card.rect.intersects(viewport)) {
				continue;
			}
			const auto &part = _parts[card.index];
			const auto partSelected = fullSelection
				|| IsGroupItemSelection(selection, card.index);
			auto partContext = context.withSelection(partSelected
				? FullSelection
				: TextSelection());
			const auto highlighted = (highlight.empty() && !card.index)
				|| IsGroupItemSelection(highlight, card.index);
			const auto highlightOpacity = highlighted
				? context.highlight.opacity
				: 0.;
			partContext.highlight.range = highlighted
				? TextSelection()
				: highlight;
			if (!part.cache.isNull()) {
				wasCache = true;
			}
			const auto cardRadius = Exd::MediaCarousel::ClampedCornerRadius(
				card.rect.size(),
				_carouselLayout.cornerRadius);
			const auto settledHero = card.focused && !isAnimating;
			const auto stableW = std::max(
				card.rect.width(),
				_carouselLayout.heroWidth);
			const auto useCardWidth = settledHero
				&& (std::abs(card.rect.width() - _carouselLayout.heroWidth) <= 1);
			const auto drawRect = useCardWidth
				? card.rect
				: QRect(
					card.rect.x() + (card.rect.width() - stableW) / 2,
					card.rect.y(),
					stableW,
					card.rect.height());
			const auto cardSides = settledHero
				? (RectPart::Left | RectPart::Right)
				: RectPart::None;
			const auto minOverlayW = std::max(
				style::ConvertScale(112),
				st::historyGroupRadialSize * 2);
			const auto isNarrowCard = !settledHero
				&& (card.focusWeight < 0.65 || card.rect.width() < minOverlayW);
			const auto partMedia = part.item->media();
			const auto hasSpoilerOrTtl = (partMedia
				&& (partMedia->hasSpoiler() || partMedia->ttlSeconds() > 0))
				|| part.item->isMediaSensitive();
			p.save();
			{
				PainterHighQualityEnabler hq(p);
				QPainterPath clipPath;
				clipPath.addRoundedRect(
					QRectF(card.rect),
					cardRadius,
					cardRadius);
				p.setClipPath(clipPath, Qt::IntersectClip);
				if (!isNarrowCard) {
					part.content->drawGrouped(
						p,
						partContext,
						drawRect,
						cardSides,
						flatRounding,
						highlightOpacity,
						&part.cacheKey,
						&part.cache);
				} else if (hasSpoilerOrTtl) {
					if (part.cache.isNull()
						&& card.rect.width() < st::historyGroupRadialSize + style::ConvertScale(8)) {
						const auto bg = part.content->spoilerTagBackground();
						if (!bg.isNull()) {
							p.drawImage(drawRect, bg);
						} else {
							p.fillRect(card.rect, context.st->msgDateImgBg());
						}
					} else {
						part.content->drawGrouped(
							p,
							partContext,
							card.rect,
							RectPart::None,
							flatRounding,
							highlightOpacity,
							&part.cacheKey,
							&part.cache);
					}
				} else {
					// Keep aspect-fill crop cleanly at stableW without letting
					// wide-rect overlays (play/spinner/duration/TTL) get sliced.
					QImage scratch(1, 1, QImage::Format_ARGB32_Premultiplied);
					QPainter sp(&scratch);
					sp.setClipRegion(QRegion());
					part.content->drawGrouped(
						sp,
						partContext,
						drawRect,
						RectPart::None,
						flatRounding,
						highlightOpacity,
						&part.cacheKey,
						&part.cache);
					sp.end();
					if (!part.cache.isNull()) {
						p.drawPixmap(drawRect, part.cache);
						const auto doc = part.content->getDocument();
						if (doc
							&& doc->isVideoFile()
							&& card.rect.width() >= style::ConvertScale(40)) {
							const auto playD = float64(std::clamp(
								card.rect.width() - style::ConvertScale(18),
								style::ConvertScale(20),
								style::ConvertScale(32)));
							const auto center = QRectF(card.rect).center();
							p.setPen(Qt::NoPen);
							p.setBrush(context.st->msgDateImgBg());
							p.drawEllipse(center, playD * 0.5, playD * 0.5);
							const auto tri = playD * 0.22;
							QPainterPath playPath;
							playPath.moveTo(center.x() - tri * 0.65, center.y() - tri);
							playPath.lineTo(center.x() + tri * 1.05, center.y());
							playPath.lineTo(center.x() - tri * 0.65, center.y() + tri);
							playPath.closeSubpath();
							p.setBrush(context.st->msgDateImgFg());
							p.drawPath(playPath);
						}
					} else {
						part.content->drawGrouped(
							p,
							partContext,
							card.rect,
							RectPart::None,
							flatRounding,
							highlightOpacity,
							&part.cacheKey,
							&part.cache);
					}
				}
			}
			p.restore();
			if (!part.cache.isNull()) {
				nowCache = true;
			}
			Exd::MediaCarousel::PaintCardOverlay(
				p,
				card,
				_carouselLayout.cornerRadius,
				context.st->dark(),
				partSelected);
		}
		p.restore();
		if (nowCache && !wasCache) {
			history()->owner().registerHeavyViewPart(_parent);
		}
		if (tagged && (_parent->context() != Context::MediaEditor)) {
			tagged->drawSpoilerTag(p, fullRect, context, [&] {
				return generateSpoilerTagBackground(fullRect);
			});
		} else if (_purchasedPriceTag) {
			auto tagOuter = _carouselLayout.heroRect.isEmpty()
				? fullRect
				: _carouselLayout.heroRect;
			if (!_carouselLayout.counterPillRect.isEmpty()) {
				if (!_carouselLayout.rtl) {
					const auto shiftedRight = _carouselLayout.counterPillRect.left()
						- style::ConvertScale(2)
						- 1;
					if (shiftedRight > tagOuter.left() + style::ConvertScale(40)) {
						tagOuter.setRight(shiftedRight);
					}
				}
				const auto insetY = std::max(
					0,
					_carouselLayout.counterPillRect.top()
						- tagOuter.top()
						- st::msgDateImgDelta);
				tagOuter.adjust(0, insetY, 0, 0);
			}
			drawPurchasedTag(p, tagOuter, context);
		}
		Exd::MediaCarousel::PaintChrome(
			p,
			_carouselLayout,
			_carouselState.activeIndex,
			count,
			context.st->dark(),
			_parent->isUnderCursor(),
			ClickHandler::showAsActive(_carouselPrevLink),
			ClickHandler::showAsActive(_carouselNextLink),
			!hideArrowsForSpoiler,
			selectedCount);
		if (_parent->media() == this && (!_parent->hasBubble() || isBubbleBottom())) {
			const auto infoAnchor = carouselInfoAnchor();
			if (needInfoDisplay()) {
				_parent->drawInfo(
					p,
					context,
					infoAnchor.x(),
					infoAnchor.y(),
					width(),
					InfoDisplayType::Image);
			}
			if (const auto size = _parent->hasBubble() ? std::nullopt : _parent->rightActionSize()) {
				const auto fullRight = width();
				const auto fullBottom = height();
				auto fastShareLeft = _parent->hasRightLayout()
					? (-size->width() - st::historyFastShareLeft)
					: (fullRight + st::historyFastShareLeft);
				auto fastShareTop = (fullBottom - st::historyFastShareBottom - size->height());
				_parent->drawRightAction(p, context, fastShareLeft, fastShareTop, width());
			}
		}
		return;
	}
	auto wasCache = false;
	auto nowCache = false;
	const auto groupPadding = groupedPadding();
	auto selection = context.selection;
	const auto fullSelection = context.selected();
	const auto textSelection = (_mode == Mode::Column)
		&& !fullSelection
		&& !IsSubGroupSelection(selection);
	const auto inWebPage = (_parent->media() != this);
	constexpr auto kSmall = Ui::BubbleCornerRounding::Small;
	const auto rounding = (inWebPage && !IsHostedInstantViewMedia(_parent))
		? Ui::BubbleRounding{ kSmall, kSmall, kSmall, kSmall }
		: adjustedBubbleRounding();
	auto highlight = context.highlight.range;
	const auto tagged = lookupSpoilerTagMedia();
	auto fullRect = QRect();
	const auto subpartHighlight = IsSubGroupSelection(highlight);
	for (auto i = 0, count = int(_parts.size()); i != count; ++i) {
		const auto &part = _parts[i];
		auto partContext = context.withSelection(fullSelection
			? FullSelection
			: textSelection
			? selection
			: IsGroupItemSelection(selection, part.groupIndex)
			? FullSelection
			: TextSelection());
		const auto highlighted = (highlight.empty() && !i)
			|| IsGroupItemSelection(highlight, part.groupIndex);
		const auto highlightOpacity = highlighted
			? context.highlight.opacity
			: 0.;
		partContext.highlight.range = highlighted
			? TextSelection()
			: highlight;
		if (textSelection) {
			selection = part.content->skipSelection(selection);
		}
		if (!subpartHighlight) {
			highlight = part.content->skipSelection(highlight);
		}
		if (!part.cache.isNull()) {
			wasCache = true;
		}
		if (part.geometry.isEmpty()) {
			continue;
		}
		part.content->drawGrouped(
			p,
			partContext,
			part.geometry.translated(0, groupPadding.top()),
			part.sides,
			applyRoundingSides(rounding, part.sides),
			highlightOpacity,
			&part.cacheKey,
			&part.cache);
		if (!part.cache.isNull()) {
			nowCache = true;
		}
		if (tagged || _purchasedPriceTag) {
			fullRect = fullRect.united(part.geometry);
		}
	}
	if (nowCache && !wasCache) {
		history()->owner().registerHeavyViewPart(_parent);
	}

	if (tagged && (_parent->context() != Context::MediaEditor)) {
		tagged->drawSpoilerTag(p, fullRect, context, [&] {
			return generateSpoilerTagBackground(fullRect);
		});
	} else if (_purchasedPriceTag) {
		drawPurchasedTag(p, fullRect, context);
	}

	// date
	if (_parent->media() == this && (!_parent->hasBubble() || isBubbleBottom())) {
		auto fullRight = width();
		auto fullBottom = height();
		if (needInfoDisplay()) {
			_parent->drawInfo(
				p,
				context,
				fullRight,
				fullBottom,
				width(),
				InfoDisplayType::Image);
		}
		if (const auto size = _parent->hasBubble() ? std::nullopt : _parent->rightActionSize()) {
			auto fastShareLeft = _parent->hasRightLayout()
				? (-size->width() - st::historyFastShareLeft)
				: (fullRight + st::historyFastShareLeft);
			auto fastShareTop = (fullBottom - st::historyFastShareBottom - size->height());
			_parent->drawRightAction(p, context, fastShareLeft, fastShareTop, width());
		}
	}
}

TextState GroupedMedia::getPartState(
		QPoint point,
		StateRequest request) const {
	if (useCarousel()) {
		const auto count = int(_parts.size());
		ensureCarouselLayout();
		const auto scrollMode = Exd::MediaCarousel::CurrentScrollMode();
		const auto wheelEnabled = (scrollMode == Exd::MediaCarousel::ScrollMode::Wheel);
		const auto hoverEnabled = (scrollMode == Exd::MediaCarousel::ScrollMode::Hover);
		const auto inBounds = QRect(0, 0, width(), height()).contains(point);
		const auto activeIdx = std::clamp(
			_carouselState.activeIndex,
			0,
			std::max(0, count - 1));
		const auto activeItem = (count > 0)
			? _parts[activeIdx].item
			: _parent->data();
		const auto hideArrows = hasUnrevealedCarouselSpoilerTag(
			lookupSpoilerTagMedia());
		if (!hideArrows) {
			const auto prevRect = _carouselLayout.prevHitRect.isEmpty()
				? _carouselLayout.prevButtonRect
				: _carouselLayout.prevHitRect;
			if (!prevRect.isEmpty() && prevRect.contains(point)) {
				auto result = TextState(activeItem);
				result.link = carouselPrevHandler();
				result.horizontalScroll = wheelEnabled;
				return result;
			}
			const auto nextRect = _carouselLayout.nextHitRect.isEmpty()
				? _carouselLayout.nextButtonRect
				: _carouselLayout.nextHitRect;
			if (!nextRect.isEmpty() && nextRect.contains(point)) {
				auto result = TextState(activeItem);
				result.link = carouselNextHandler();
				result.horizontalScroll = wheelEnabled;
				return result;
			}
		}
		if (hoverEnabled
			&& inBounds
			&& !hideArrows
			&& !request.onlyMessageText
			&& count >= 2) {
			const auto target = Exd::MediaCarousel::HoverTargetIndex(
				_carouselLayout,
				point.x(),
				count);
			if (target != _carouselState.activeIndex) {
				setCarouselActiveIndex(target, true);
			}
		}
		const auto viewport = _carouselLayout.viewport.isEmpty()
			? QRect(0, 0, width(), height())
			: _carouselLayout.viewport;
		const auto isAnimating = _carouselSpringAnim.animating()
			|| _carouselGestureActive;
		int hitIndex = -1;
		QRect hitRect;
		bool hitFocused = false;
		for (const auto &card : _carouselLayout.cards) {
			if (card.index < 0 || card.index >= count) {
				continue;
			}
			if (card.rect.intersected(viewport).contains(point)) {
				hitIndex = card.index;
				hitRect = card.rect;
				hitFocused = card.focused;
				break;
			}
		}
		if (hitIndex >= 0 && hitIndex < count) {
			const auto &part = _parts[hitIndex];
			if (!hitFocused && hitIndex != _carouselState.activeIndex) {
				auto result = TextState(part.item);
				result.link = carouselCardHandler(hitIndex);
				result.horizontalScroll = wheelEnabled;
				return result;
			}
			const auto cardSides = isAnimating
				? RectPart::None
				: (RectPart::Left | RectPart::Right);
			auto result = part.content->getStateGrouped(
				hitRect,
				cardSides,
				point,
				request);
			result.itemId = part.item->fullId();
			result.horizontalScroll = wheelEnabled;
			return result;
		}
		auto result = TextState(_parent->data());
		result.horizontalScroll = wheelEnabled && inBounds;
		return result;
	}
	auto shift = 0;
	for (const auto &part : _parts) {
		if (part.geometry.contains(point)) {
			auto result = part.content->getStateGrouped(
				part.geometry,
				part.sides,
				point,
				request);
			AddTextStateOffset(&result, uint16(shift));
			result.itemId = part.item->fullId();
			return result;
		}
		shift += part.content->fullSelectionLength();
	}
	return TextState(_parent->data());
}

PointState GroupedMedia::pointState(QPoint point) const {
	if (!QRect(0, 0, width(), height()).contains(point)) {
		return PointState::Outside;
	}
	if (useCarousel()) {
		ensureCarouselLayout();
		const auto viewport = _carouselLayout.viewport.isEmpty()
			? QRect(0, 0, width(), height())
			: _carouselLayout.viewport;
		for (const auto &card : _carouselLayout.cards) {
			if (card.rect.intersected(viewport).contains(point)) {
				return PointState::GroupPart;
			}
		}
		return PointState::Inside;
	}
	const auto groupPadding = groupedPadding();
	point -= QPoint(0, groupPadding.top());
	for (const auto &part : _parts) {
		if (part.geometry.contains(point)) {
			return PointState::GroupPart;
		}
	}
	return PointState::Inside;
}

TextState GroupedMedia::textState(QPoint point, StateRequest request) const {
	const auto partPoint = useCarousel()
		? point
		: (point - QPoint(0, groupedPadding().top()));
	auto result = getPartState(partPoint, request);
	if (const auto tagged = lookupSpoilerTagMedia()) {
		if (QRect(0, 0, width(), height()).contains(point)) {
			if (auto link = tagged->spoilerTagLink()) {
				result.link = std::move(link);
			}
		}
	}
	if (_parent->media() == this && (!_parent->hasBubble() || isBubbleBottom())) {
		auto fullRight = width();
		auto fullBottom = height();
		const auto infoAnchor = useCarousel()
			? (ensureCarouselLayout(), carouselInfoAnchor())
			: QPoint(fullRight, fullBottom);
		const auto bottomInfoResult = _parent->bottomInfoTextState(
			infoAnchor.x(),
			infoAnchor.y(),
			point,
			InfoDisplayType::Image);
		if (bottomInfoResult.link
			|| bottomInfoResult.cursor != CursorState::None
			|| bottomInfoResult.customTooltip) {
			return bottomInfoResult;
		}
		if (const auto size = _parent->hasBubble() ? std::nullopt : _parent->rightActionSize()) {
			auto fastShareLeft = _parent->hasRightLayout()
				? (-size->width() - st::historyFastShareLeft)
				: (fullRight + st::historyFastShareLeft);
			auto fastShareTop = (fullBottom - st::historyFastShareBottom - size->height());
			if (QRect(fastShareLeft, fastShareTop, size->width(), size->height()).contains(point)) {
				result.link = _parent->rightActionLink(point
					- QPoint(fastShareLeft, fastShareTop));
			}
		}
	}
	return result;
}

bool GroupedMedia::toggleSelectionByHandlerClick(
		const ClickHandlerPtr &p) const {
	for (const auto &part : _parts) {
		if (part.content->toggleSelectionByHandlerClick(p)) {
			return true;
		}
	}
	return false;
}

bool GroupedMedia::dragItemByHandler(const ClickHandlerPtr &p) const {
	for (const auto &part : _parts) {
		if (part.content->dragItemByHandler(p)) {
			return true;
		}
	}
	return false;
}

TextSelection GroupedMedia::adjustSelection(
		TextSelection selection,
		TextSelectType type) const {
	if (_mode != Mode::Column) {
		return {};
	}
	auto checked = 0;
	for (const auto &part : _parts) {
		const auto modified = ShiftItemSelection(
			part.content->adjustSelection(
				UnshiftItemSelection(selection, checked),
				type),
			checked);
		const auto till = checked + part.content->fullSelectionLength();
		if (selection.from >= checked && selection.from < till) {
			selection.from = modified.from;
		}
		if (selection.to <= till) {
			selection.to = modified.to;
			return selection;
		}
		checked = till;
	}
	return selection;
}

uint16 GroupedMedia::fullSelectionLength() const {
	if (_mode != Mode::Column) {
		return {};
	}
	auto result = 0;
	for (const auto &part : _parts) {
		result += part.content->fullSelectionLength();
	}
	return result;
}

bool GroupedMedia::hasTextForCopy() const {
	if (_mode != Mode::Column) {
		return {};
	}
	for (const auto &part : _parts) {
		if (part.content->hasTextForCopy()) {
			return true;
		}
	}
	return false;
}

TextForMimeData GroupedMedia::selectedText(
		TextSelection selection) const {
	if (_mode != Mode::Column) {
		return {};
	}
	auto result = TextForMimeData();
	for (const auto &part : _parts) {
		auto text = part.content->selectedText(selection);
		if (!text.empty()) {
			if (result.empty()) {
				result = std::move(text);
			} else {
				result.append(u"\n\n"_q).append(std::move(text));
			}
		}
		selection = part.content->skipSelection(selection);
	}
	return result;
}

SelectedQuote GroupedMedia::selectedQuote(TextSelection selection) const {
	if (_mode != Mode::Column) {
		return {};
	}
	for (const auto &part : _parts) {
		const auto next = part.content->skipSelection(selection);
		if (next.to - next.from != selection.to - selection.from) {
			if (!next.empty()) {
				return SelectedQuote();
			}
			auto result = part.content->selectedQuote(selection);
			result.item = part.item;
			return result;
		}
		selection = next;
	}
	return {};
}

TextSelection GroupedMedia::selectionFromQuote(
		const SelectedQuote &quote) const {
	Expects(quote.item != nullptr);

	if (_mode != Mode::Column) {
		return {};
	}
	const auto i = ranges::find(_parts, not_null(quote.item), &Part::item);
	if (i == end(_parts)) {
		return {};
	}
	auto result = i->content->selectionFromQuote(quote);
	if (result.empty()) {
		return AddGroupItemSelection({}, i->groupIndex);
	}
	for (auto j = i; j != begin(_parts);) {
		result = (--j)->content->unskipSelection(result);
	}
	return result;
}

auto GroupedMedia::getBubbleSelectionIntervals(
	TextSelection selection) const
-> std::vector<Ui::BubbleSelectionInterval> {
	if (_mode != Mode::Column) {
		return {};
	}
	auto result = std::vector<Ui::BubbleSelectionInterval>();
	for (const auto &part : _parts) {
		if (!IsGroupItemSelection(selection, part.groupIndex)) {
			continue;
		}
		const auto &geometry = part.geometry;
		if (result.empty()
			|| (result.back().top + result.back().height
				< geometry.top())
			|| (result.back().top > geometry.top() + geometry.height())) {
			result.push_back({ geometry.top(), geometry.height() });
		} else {
			auto &last = result.back();
			const auto newTop = std::min(last.top, geometry.top());
			const auto newHeight = std::max(
				last.top + last.height - newTop,
				geometry.top() + geometry.height() - newTop);
			last = Ui::BubbleSelectionInterval{ newTop, newHeight };
		}
	}
	const auto groupPadding = groupedPadding();
	for (auto &part : result) {
		part.top += groupPadding.top();
	}
	if (IsGroupItemSelection(selection, _parts.front().groupIndex)) {
		result.front().top -= groupPadding.top();
		result.front().height += groupPadding.top();
	}
	if (IsGroupItemSelection(selection, _parts.back().groupIndex)) {
		result.back().height = height() - result.back().top;
	}
	return result;
}

void GroupedMedia::clickHandlerActiveChanged(
		const ClickHandlerPtr &p,
		bool active) {
	if (p && (p == _carouselPrevLink || p == _carouselNextLink)) {
		repaint();
	}
	for (const auto &part : _parts) {
		part.content->clickHandlerActiveChanged(p, active);
	}
}

void GroupedMedia::clickHandlerPressedChanged(
		const ClickHandlerPtr &p,
		bool pressed) {
	for (const auto &part : _parts) {
		part.content->clickHandlerPressedChanged(p, pressed);
		if (pressed && part.content->dragItemByHandler(p)) {
			// #TODO drag by item from album
			// App::pressedLinkItem(part.view);
		}
	}
}

void GroupedMedia::appendPart(
		not_null<Data::Media*> media,
		int groupIndex) {
	const auto mode = DetectMode(media);
	if (_parts.empty()) {
		_mode = mode;
	} else if (mode != _mode) {
		return;
	}
	_parts.emplace_back(_parent, media, groupIndex);
}

not_null<Media*> GroupedMedia::main() const {
	Expects(!_parts.empty());

	return _parts.back().content.get();
}

void GroupedMedia::hideSpoilers() {
	for (const auto &part : _parts) {
		part.content->hideSpoilers();
	}
}

Storage::SharedMediaTypesMask GroupedMedia::sharedMediaTypes() const {
	return main()->sharedMediaTypes();
}

PhotoData *GroupedMedia::getPhoto() const {
	return main()->getPhoto();
}

DocumentData *GroupedMedia::getDocument() const {
	return main()->getDocument();
}

HistoryMessageEdited *GroupedMedia::displayedEditBadge() const {
	for (const auto &part : _parts) {
		if (!part.item->hideEditedBadge()) {
			if (const auto edited = part.item->Get<HistoryMessageEdited>()) {
				return edited;
			}
		}
	}
	return nullptr;
}

void GroupedMedia::updateNeedBubbleState() {
	_needBubble = computeNeedBubble();
}

void GroupedMedia::stopAnimation() {
	if (_carouselSpringAnim.animating() || _carouselGestureActive) {
		_carouselSpringAnim.stop();
		_carouselGestureActive = false;
		if (_carouselSnapTimer) {
			_carouselSnapTimer->cancel();
		}
		_carouselScrollPos = float64(std::clamp(
			_carouselState.activeIndex,
			0,
			std::max(0, int(_parts.size()) - 1)));
		Exd::MediaCarousel::SyncStateImmediate(
			_carouselState,
			width(),
			int(_parts.size()));
		_carouselLayoutDirty = true;
	}
	for (const auto &part : _parts) {
		part.content->stopAnimation();
	}
}

void GroupedMedia::checkAnimation() {
	for (const auto &part : _parts) {
		part.content->checkAnimation();
	}
}

bool GroupedMedia::hasHeavyPart() const {
	for (const auto &part : _parts) {
		if (!part.cache.isNull() || part.content->hasHeavyPart()) {
			return true;
		}
	}
	return false;
}

void GroupedMedia::unloadHeavyPart() {
	for (const auto &part : _parts) {
		part.content->unloadHeavyPart();
		part.cacheKey = 0;
		part.cache = QPixmap();
	}
}

void GroupedMedia::parentTextUpdated() {
	if (_parent->media() == this) {
		if (_mode == Mode::Column) {
			for (const auto &part : _parts) {
				part.content->parentTextUpdated();
			}
		} else {
			_captionItem = std::nullopt;
		}
	}
}

bool GroupedMedia::needsBubble() const {
	return _needBubble;
}

bool GroupedMedia::canConsumeHorizontalScroll(
		QPoint position,
		int delta) const {
	if (!useCarousel()
		|| (Exd::MediaCarousel::CurrentScrollMode()
			!= Exd::MediaCarousel::ScrollMode::Wheel)
		|| !QRect(0, 0, width(), height()).contains(position)) {
		return false;
	}
	if (_carouselGestureActive || _carouselSpringAnim.animating()) {
		return true;
	}
	if (delta == 0) {
		return false;
	}
	const auto count = int(_parts.size());
	const auto logicalDelta = style::RightToLeft() ? delta : -delta;
	return (logicalDelta > 0)
		? (_carouselState.activeIndex + 1 < count)
		: (_carouselState.activeIndex > 0);
}

bool GroupedMedia::consumeHorizontalScrollPhase(
		QPoint position,
		int delta,
		Qt::ScrollPhase phase) {
	if (!useCarousel()) {
		return false;
	}
	if (Exd::MediaCarousel::CurrentScrollMode()
		!= Exd::MediaCarousel::ScrollMode::Wheel) {
		if (_carouselGestureActive) {
			_carouselGestureActive = false;
			if (_carouselSnapTimer) {
				_carouselSnapTimer->cancel();
			}
			setCarouselActiveIndex(_carouselState.activeIndex, true);
		}
		return false;
	}
	const auto count = int(_parts.size());
	if (count < 2) {
		return false;
	}
	ensureCarouselLayout();
	if (phase == Qt::ScrollEnd) {
		if (_carouselGestureActive) {
			_carouselGestureActive = false;
			if (_carouselSnapTimer) {
				_carouselSnapTimer->cancel();
			}
			snapCarouselScroll();
			return true;
		}
		return false;
	}
	if (phase == Qt::ScrollMomentum) {
		return _carouselGestureActive || _carouselSpringAnim.animating();
	}
	if (delta == 0) {
		return _carouselGestureActive && (phase != Qt::NoScrollPhase);
	}
	if (!QRect(0, 0, width(), height()).contains(position)
		&& !_carouselGestureActive) {
		return false;
	}
	const auto logicalDelta = _carouselLayout.rtl ? delta : -delta;
	if (phase == Qt::NoScrollPhase
		&& std::abs(delta) >= kCarouselDiscreteWheelThreshold) {
		const auto step = (logicalDelta > 0) ? 1 : -1;
		const auto next = std::clamp(
			_carouselState.activeIndex + step,
			0,
			count - 1);
		if (next == _carouselState.activeIndex) {
			return false;
		}
		setCarouselActiveIndex(next, true);
		return true;
	}

	const auto maxPos = float64(count - 1);
	if (!_carouselGestureActive) {
		const auto startPos = carouselScrollPosition();
		if ((startPos <= 0. && logicalDelta < 0)
			|| (startPos >= maxPos && logicalDelta > 0)) {
			return false;
		}
		_carouselGestureActive = true;
		_carouselDragStartIndex = _carouselState.activeIndex;
		_carouselScrollPos = startPos;
		_carouselSpringAnim.stop();
	}
	const auto baseW = (_carouselLayout.heroWidth > 0)
		? _carouselLayout.heroWidth
		: std::max(1, width());
	const auto stepPx = std::max(
		float64(style::ConvertScale(140)),
		float64(baseW) * 0.72);
	_carouselScrollPos = std::clamp(
		_carouselScrollPos + float64(logicalDelta) / stepPx,
		0.,
		maxPos);
	const auto nextActive = std::clamp(
		int(std::lround(_carouselScrollPos)),
		0,
		count - 1);
	if (nextActive != _carouselState.activeIndex) {
		_carouselState.activeIndex = nextActive;
		stopUnfocusedCarouselAnimations();
	}
	if (!_carouselSnapTimer) {
		const auto weak = base::make_weak(this);
		_carouselSnapTimer = std::make_unique<base::Timer>([weak] {
			if (const auto that = weak.get()) {
				that->snapCarouselScroll();
			}
		});
	}
	_carouselSnapTimer->callOnce(kCarouselSnapIdleMs);
	_carouselLayoutDirty = true;
	repaint();
	return true;
}

QPoint GroupedMedia::resolveCustomInfoRightBottom() const {
	const auto skipx = (st::msgDateImgDelta + st::msgDateImgPadding.x());
	const auto skipy = (st::msgDateImgDelta + st::msgDateImgPadding.y());
	if (useCarousel()) {
		ensureCarouselLayout();
		const auto anchor = carouselInfoAnchor();
		return QPoint(anchor.x() - skipx, anchor.y() - skipy);
	}
	return QPoint(width() - skipx, height() - skipy);
}

std::optional<PaidInformation> GroupedMedia::paidInformation() const {
	auto result = PaidInformation();
	for (const auto &part : _parts) {
		++result.messages;
		result.stars += part.item->starsPaid();
	}
	return result;
}

bool GroupedMedia::enforceBubbleWidth() const {
	return _mode == Mode::Grid;
}

int GroupedMedia::contributedMaxMonospaceWidth() const {
	if (_mode != Mode::Column) {
		return 0;
	}
	auto result = 0;
	for (const auto &part : _parts) {
		accumulate_max(
			result,
			part.content->contributedMaxMonospaceWidth());
	}
	return result;
}

bool GroupedMedia::computeNeedBubble() const {
	Expects(_mode == Mode::Column || _captionItem.has_value());

	if (_mode == Mode::Column || *_captionItem) {
		return true;
	}
	if (const auto item = _parent->data()) {
		if (_parent->hasCommentsButton()
			|| item->viaBot()
			|| _parent->displayReply()
			|| _parent->displayForwardedFrom()
			|| _parent->displayFromName()
			|| _parent->displayedTopicButton()
			) {
			return true;
		}
	}
	return false;
}

bool GroupedMedia::needInfoDisplay() const {
	const auto item = _parent->data();
	return (_mode != Mode::Column)
		&& (item->isSending()
			|| item->awaitingVideoProcessing()
			|| item->hasFailed()
			|| _parent->isUnderCursor()
			|| (_parent->delegate()->elementContext() == Context::ChatPreview)
			|| _parent->isLastAndSelfMessage());
}

} // namespace HistoryView
