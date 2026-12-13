/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/timer.h"
#include "exd/molten_media_carousel.h"
#include "history/view/media/history_view_media.h"
#include "data/data_document.h"
#include "data/data_photo.h"
#include "ui/effects/animations.h"
#include "history/view/media/history_view_media.h"

class QPainter;

namespace Data {
class Media;
} // namespace Data

namespace HistoryView {

class GroupedMedia : public Media {
public:
	static constexpr auto kMaxSize = 10;

	GroupedMedia(
		not_null<Element*> parent,
		const std::vector<std::unique_ptr<Data::Media>> &medias);
	GroupedMedia(
		not_null<Element*> parent,
		const std::vector<not_null<HistoryItem*>> &items);
	~GroupedMedia();

	void refreshParentId(not_null<HistoryItem*> realParent) override;

	HistoryItem *itemForText() const override;
	bool hideMessageText() const override;

	void drawHighlight(
		QPainter &p,
		const PaintContext &context,
		int top) const override;
	void draw(QPainter &p, const PaintContext &context) const override;
	PointState pointState(QPoint point) const override;
	TextState textState(
		QPoint point,
		StateRequest request) const override;

	bool toggleSelectionByHandlerClick(
		const ClickHandlerPtr &p) const override;
	bool dragItemByHandler(const ClickHandlerPtr &p) const override;

	[[nodiscard]] TextSelection adjustSelection(
		TextSelection selection,
		TextSelectType type) const override;
	uint16 fullSelectionLength() const override;
	bool hasTextForCopy() const override;

	PhotoData *getPhoto() const override;
	DocumentData *getDocument() const override;

	TextForMimeData selectedText(TextSelection selection) const override;
	SelectedQuote selectedQuote(TextSelection selection) const override;
	TextSelection selectionFromQuote(
		const SelectedQuote &quote) const override;

	std::vector<Ui::BubbleSelectionInterval> getBubbleSelectionIntervals(
		TextSelection selection) const override;

	void clickHandlerActiveChanged(
		const ClickHandlerPtr &p,
		bool active) override;
	void clickHandlerPressedChanged(
		const ClickHandlerPtr &p,
		bool pressed) override;

	void hideSpoilers() override;
	Storage::SharedMediaTypesMask sharedMediaTypes() const override;

	bool overrideEditedDate() const override {
		return true;
	}
	HistoryMessageEdited *displayedEditBadge() const override;

	bool skipBubbleTail() const override {
		return (_mode == Mode::Grid) && isRoundedInBubbleBottom();
	}
	void updateNeedBubbleState() override;
	bool needsBubble() const override;
	bool customInfoLayout() const override {
		return (_mode != Mode::Column);
	}
	QPoint resolveCustomInfoRightBottom() const override;

	bool allowsFastShare() const override {
		return true;
	}
	std::optional<PaidInformation> paidInformation() const override;
	bool customHighlight() const override {
		return true;
	}
	QRect groupItemRect(int index) const override;
	bool enforceBubbleWidth() const override;
	int contributedMaxMonospaceWidth() const override;

	void stopAnimation() override;
	void checkAnimation() override;
	bool hasHeavyPart() const override;
	void unloadHeavyPart() override;

	void parentTextUpdated() override;

	bool consumeHorizontalScrollPhase(
		QPoint position,
		int delta,
		Qt::ScrollPhase phase) override;
	bool canConsumeHorizontalScroll(
		QPoint position,
		int delta) const override;

private:
	enum class Mode : char {
		Grid,
		Column,
	};
	struct Part {
		Part(
			not_null<Element*> parent,
			not_null<Data::Media*> media,
			int groupIndex);

		not_null<HistoryItem*> item;
		std::unique_ptr<Media> content;

		RectParts sides = RectPart::None;
		int groupIndex = 0;
		QRect initialGeometry;
		QRect geometry;
		mutable uint64 cacheKey = 0;
		mutable QPixmap cache;
		mutable ClickHandlerPtr carouselFocusLink;

	};

	[[nodiscard]] static Mode DetectMode(not_null<Data::Media*> media);

	void appendPart(not_null<Data::Media*> media, int groupIndex);

	QSize countOptimalSize() override;
	QSize countCurrentSize(int newWidth) override;

	bool needInfoDisplay() const;
	bool computeNeedBubble() const;
	not_null<Media*> main() const;
	TextState getPartState(
		QPoint point,
		StateRequest request) const;

	[[nodiscard]] Ui::BubbleRounding applyRoundingSides(
		Ui::BubbleRounding already,
		RectParts sides) const;
	[[nodiscard]] QMargins groupedPadding() const;

	[[nodiscard]] Media *lookupSpoilerTagMedia() const;
	[[nodiscard]] QImage generateSpoilerTagBackground(QRect full) const;
	[[nodiscard]] bool computeUseCarousel() const;
	[[nodiscard]] bool useCarousel() const;
	[[nodiscard]] int carouselCornerRadius() const;
	[[nodiscard]] float64 carouselScrollPosition() const;
	void ensureCarouselLayout() const;
	void ensureGridInitialLayout();
	void restoreSavedCarouselIndex();
	void stopUnfocusedCarouselAnimations() const;
	void startCarouselSpring() const;
	void setCarouselActiveIndex(int targetIndex, bool animate) const;
	void snapCarouselScroll() const;
	[[nodiscard]] ClickHandlerPtr carouselPrevHandler() const;
	[[nodiscard]] ClickHandlerPtr carouselNextHandler() const;
	[[nodiscard]] ClickHandlerPtr carouselCardHandler(int index) const;
	[[nodiscard]] QPoint carouselInfoAnchor() const;
	[[nodiscard]] bool hasUnrevealedCarouselSpoilerTag(Media *tagged) const;

	mutable std::optional<HistoryItem*> _captionItem;
	mutable Exd::MediaCarousel::State _carouselState;
	mutable Exd::MediaCarousel::Layout _carouselLayout;
	mutable Ui::Animations::Basic _carouselSpringAnim;
	mutable std::unique_ptr<base::Timer> _carouselSnapTimer;
	mutable ClickHandlerPtr _carouselPrevLink;
	mutable ClickHandlerPtr _carouselNextLink;
	mutable float64 _carouselScrollPos = 0.;
	mutable int _carouselDragStartIndex = 0;
	mutable int _lastFocusedHighlightIndex = -1;
	mutable int _carouselLastHoveredCard = -1;
	mutable QPoint _carouselLastHoverPoint = QPoint(-10000, -10000);
	std::vector<QSize> _carouselItemSizes;
	std::vector<Part> _parts;
	Mode _mode = Mode::Grid;
	mutable bool _carouselLayoutDirty : 1 = true;
	mutable bool _carouselGestureActive : 1 = false;
	mutable bool _carouselSpringInited : 1 = false;
	bool _carouselMode : 1 = false;
	bool _carouselIndexRestored : 1 = false;
	bool _needBubble : 1 = false;
	bool _purchasedPriceTag : 1 = false;

};

} // namespace HistoryView
