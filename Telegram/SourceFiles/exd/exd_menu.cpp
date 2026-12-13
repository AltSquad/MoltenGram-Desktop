#include <QtWidgets/QApplication>
#include "exd/exd_menu.h"
#include "ayu/features/message_shot/message_shot.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "ui/widgets/labels.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"

#include "api/api_common.h"
#include "apiwrap.h"
#include "base/unixtime.h"
#include "base/event_filter.h"
#include "data/data_chat_participant_status.h"
#include "data/data_document.h"
#include "data/data_media_types.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "exd/molten_ai_extras.h"
#include "exd/molten_chat_extras.h"
#include "ui/widgets/menu/menu_common.h"
#include "ui/widgets/menu/menu_action.h"
#include "ui/widgets/menu/menu_item_base.h"
#include "ui/painter.h"
#include "ui/abstract_button.h"
#include "styles/style_chat.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"
#include <QtCore/QTimer>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include "exd/exd_utils.h"
#include "exd/exd_plugins_ui.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/view/controls/history_view_draft_options.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "ui/boxes/confirm_box.h"
#include "ui/text/format_values.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_session_controller.h"
#include "styles/style_menu_icons.h"

namespace Exd {
namespace {

constexpr auto kMaxQuickActions = 5;


class DetailAction final : public Ui::Menu::ItemBase {
public:
	DetailAction(
		not_null<Ui::Menu::Menu*> parent,
		const style::Menu &st,
		const style::icon *icon,
		const QString &title,
		const QString &value);

	bool isEnabled() const override;

protected:
	int contentHeight() const override;
	void paintEvent(QPaintEvent *e) override;

private:
	const style::Menu &_st;
	const style::icon *_icon = nullptr;
	const QString _title;
	const QString _value;
	int _height = 0;

};

DetailAction::DetailAction(
	not_null<Ui::Menu::Menu*> parent,
	const style::Menu &st,
	const style::icon *icon,
	const QString &title,
	const QString &value)
: ItemBase(parent, st)
, _st(st)
, _icon(icon)
, _title(title)
, _value(value) {
	_height = _st.itemPadding.top()
		+ _st.itemStyle.font->height
		+ st::normalFont->height
		+ _st.itemPadding.bottom();
	setMinWidth(_st.itemPadding.left()
		+ std::max(
			_st.itemStyle.font->width(_title),
			st::normalFont->width(_value))
		+ _st.itemPadding.right());
	fitToMenuWidth();
	enableMouseSelecting();
	setActionTriggered([=] {
		QGuiApplication::clipboard()->setText(_value);
	});
}

bool DetailAction::isEnabled() const {
	return true;
}


int DetailAction::contentHeight() const {
	return _height;
}

void DetailAction::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	const auto selected = isSelected();
	p.fillRect(rect(), selected ? _st.itemBgOver : _st.itemBg);
	RippleButton::paintRipple(p, 0, 0);
	if (_icon) {
		_icon->paint(
			p,
			_st.itemIconPosition.x(),
			(_height - _icon->height()) / 2,
			width());
	}
	const auto left = _st.itemPadding.left();
	const auto available = width() - left - _st.itemPadding.right();
	auto top = _st.itemPadding.top();
	p.setFont(_st.itemStyle.font);
	p.setPen(selected ? _st.itemFgOver : _st.itemFg);
	Ui::DrawTextLeft(
		p,
		left,
		top,
		width(),
		_st.itemStyle.font->elided(_title, available));
	top += _st.itemStyle.font->height;
	p.setFont(st::normalFont);
	p.setPen(selected ? _st.itemFgShortcutOver : _st.itemFgShortcut);
	Ui::DrawTextLeft(
		p,
		left,
		top,
		width(),
		st::normalFont->elided(_value, available));
}

struct QuickEntry {
	QString id;
	std::vector<tr::phrase<>> labels;
	const style::icon *icon = nullptr;
};

[[nodiscard]] const std::vector<QuickEntry> &QuickEntries() {
	static const auto result = std::vector<QuickEntry>{
		{ u"reply"_q, { tr::lng_context_reply_msg }, &st::menuIconReply },
		{ u"delete"_q, { tr::lng_context_delete_msg }, &st::menuIconDelete },
		{
			u"copy"_q,
			{
				tr::lng_context_copy_text,
				tr::lng_context_copy_selected,
				tr::lng_context_copy_image,
			},
			&st::menuIconCopy,
		},
		{ u"edit"_q, { tr::lng_context_edit_msg }, &st::menuIconEdit },
		{
			u"forward"_q,
			{ tr::lng_context_forward_msg },
			&st::menuIconForward,
		},
		{
			u"pin"_q,
			{ tr::lng_context_pin_msg, tr::lng_context_unpin_msg },
			&st::menuIconPin,
		},
		{ u"select"_q, { tr::lng_context_select_msg }, &st::menuIconSelect },
	};
	return result;
}

class QuickRow final : public Ui::Menu::ItemBase {
public:
	QuickRow(
		not_null<Ui::Menu::Menu*> parent,
		const style::Menu &st,
		Fn<void()> hide,
		Fn<void()> hideSubmenus);

	void addButton(
		Fn<void()> handler,
		const style::icon *icon,
		const QString &label);

	bool isEnabled() const override;

protected:
	int contentHeight() const override;
	void paintEvent(QPaintEvent *e) override;

private:
	void layout();
	void updateHovered();
	[[nodiscard]] int dividerHeight() const;

	const style::Menu &_st;
	const Fn<void()> _hide;
	const Fn<void()> _hideSubmenus;
	std::vector<not_null<Ui::AbstractButton*>> _buttons;
	std::vector<Fn<void()>> _actions;
	int _hovered = -1;
	int _pressed = -1;

};

QuickRow::QuickRow(
	not_null<Ui::Menu::Menu*> parent,
	const style::Menu &st,
	Fn<void()> hide,
	Fn<void()> hideSubmenus)
: ItemBase(parent, st)
, _st(st)
, _hide(std::move(hide))
, _hideSubmenus(std::move(hideSubmenus)) {
	fitToMenuWidth();
	widthValue() | rpl::on_next([=] {
		layout();
	}, lifetime());
	base::install_event_filter(this, qApp, [=](not_null<QEvent*> e) {
		const auto type = e->type();
		if (type == QEvent::MouseMove
			|| type == QEvent::Leave
			|| type == QEvent::Enter) {
			updateHovered();
		} else if (type == QEvent::MouseButtonPress) {
			updateHovered();
			if (_hovered >= 0) {
				_pressed = _hovered;
				_buttons[_pressed]->update();
				return base::EventFilterResult::Cancel;
			}
		} else if (type == QEvent::MouseButtonRelease && _pressed >= 0) {
			updateHovered();
			const auto pressed = std::exchange(_pressed, -1);
			_buttons[pressed]->update();
			if (pressed == _hovered) {
				const auto action = _actions[pressed];
				const auto weak = base::make_weak(this);
				if (action) {
					action();
				}
				if (weak) {
					_hide();
				}
			}
			return base::EventFilterResult::Cancel;
		}
		return base::EventFilterResult::Continue;
	});
}

void QuickRow::updateHovered() {
	const auto global = QCursor::pos();
	const auto local = mapFromGlobal(global);
	const auto top = QApplication::widgetAt(global);
	const auto covered = !top || (top != this && !isAncestorOf(top));
	auto hovered = -1;
	if (isVisible() && !covered && rect().contains(local)) {
		for (auto i = 0; i != int(_buttons.size()); ++i) {
			if (_buttons[i]->geometry().contains(local)) {
				hovered = i;
				break;
			}
		}
	}
	if (_hovered != hovered) {
		_hovered = hovered;
		if (hovered >= 0 && _hideSubmenus) {
			_hideSubmenus();
		}
		for (const auto button : _buttons) {
			button->update();
		}
	}
}

void QuickRow::addButton(
		Fn<void()> handler,
		const style::icon *icon,
		const QString &label) {
	const auto button = Ui::CreateChild<Ui::AbstractButton>(this);
	const auto index = int(_buttons.size());
	button->setAccessibleName(label);
	button->setPointerCursor(true);
	button->setAttribute(Qt::WA_TransparentForMouseEvents);
	button->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(button);
		if (_hovered == index || _pressed == index) {
			auto hq = PainterHighQualityEnabler(p);
			p.setPen(Qt::NoPen);
			p.setBrush(_st.itemBgOver);
			const auto radius = st::roundRadiusLarge;
			p.drawRoundedRect(button->rect(), radius, radius);
		}
		icon->paintInCenter(p, button->rect());
	}, button->lifetime());
	_buttons.push_back(button);
	_actions.push_back(std::move(handler));
	setMinWidth(int(_buttons.size()) * st::exdQuickButtonWidth
		+ 2 * st::exdQuickPadding);
	layout();
}

void QuickRow::layout() {
	if (_buttons.empty()) {
		return;
	}
	const auto padding = st::exdQuickPadding;
	const auto available = width() - 2 * padding;
	const auto count = int(_buttons.size());
	const auto each = available / count;
	for (auto i = 0; i != count; ++i) {
		_buttons[i]->setGeometry(
			padding + i * each,
			dividerHeight() + padding,
			each,
			st::exdQuickHeight - 2 * padding);
	}
}

bool QuickRow::isEnabled() const {
	return false;
}


int QuickRow::dividerHeight() const {
	const auto &divider = st::expandedMenuSeparator;
	return divider.padding.top() + divider.width + divider.padding.bottom();
}

int QuickRow::contentHeight() const {
	return dividerHeight() + st::exdQuickHeight;
}

void QuickRow::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	const auto &divider = st::expandedMenuSeparator;
	p.fillRect(
		divider.padding.left(),
		divider.padding.top(),
		width() - divider.padding.left() - divider.padding.right(),
		divider.width,
		divider.fg);
}

[[nodiscard]] QString FormatFullDate(TimeId date) {
	const auto parsed = base::unixtime::parse(date);
	return tr::lng_mediaview_date_time(
		tr::now,
		lt_date,
		QLocale().toString(parsed.date(), u"dd.MM.yyyy"_q),
		lt_time,
		QLocale().toString(parsed.time(), u"HH:mm:ss"_q));
}

void FillDetails(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item) {
	const auto add = [&](
			const style::icon *icon,
			const QString &title,
			const QString &value) {
		menu->addAction(base::make_unique_q<DetailAction>(
			menu->menu(),
			menu->st().menu,
			icon,
			title,
			value));
	};
	add(
		&st::menuIconInfo,
		tr::lng_exd_details_id(tr::now),
		QString::number(item->id.bare));
	add(
		&st::menuIconChats,
		tr::lng_exd_details_chat(tr::now),
		QString::number(
			item->history()->peer->id.value & PeerId::kChatTypeMask));
	if (const auto from = item->from()) {
		add(
			&st::menuIconProfile,
			tr::lng_exd_details_sender(tr::now),
			QString::number(from->id.value & PeerId::kChatTypeMask));
	}
	add(
		&st::menuIconSchedule,
		tr::lng_exd_details_date(tr::now),
		FormatFullDate(item->date()));
	if (const auto edited = item->Get<HistoryMessageEdited>()) {
		if (edited->date) {
			add(
				&st::menuIconEdit,
				tr::lng_exd_details_edited(tr::now),
				FormatFullDate(edited->date));
		}
	}
	if (const auto forwarded = item->Get<HistoryMessageForwarded>()) {
		if (forwarded->originalDate) {
			add(
				&st::menuIconForward,
				tr::lng_exd_details_forwarded(tr::now),
				FormatFullDate(forwarded->originalDate));
		}
	}
	if (const auto media = item->media()) {
		if (const auto document = media->document()) {
			if (!document->filename().isEmpty()) {
				add(
					&st::menuIconFile,
					tr::lng_exd_details_file(tr::now),
					document->filename());
			}
			add(
				&st::menuIconDownload,
				tr::lng_exd_details_size(tr::now),
				Ui::FormatSizeText(document->size));
		}
	}
}

} // namespace

void AddMessageMenuActions(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item,
		not_null<Window::SessionController*> controller,
		MessageIdsList selected) {
	if (!item->isRegular()) {
		return;
	}
	const auto itemId = item->fullId();
	{
		auto ids = selected.empty() ? MessageIdsList{ itemId } : selected;
		menu->addAction(
			(ids.size() > 1)
				? tr::lng_exd_shot_menu_many(tr::now)
				: tr::lng_exd_shot_menu(tr::now),
			[=] { AyuFeatures::MessageShot::Show(controller, ids); },
			&st::menuIconPhoto);
	}
	const auto session = &item->history()->session();
	if (Bool(u"menu_repeat"_q)
		&& item->allowsForward()
		&& Data::CanSendAnything(item->history())) {
		menu->addAction(tr::lng_exd_menu_repeat(tr::now), [=] {
			if (const auto item = session->data().message(itemId)) {
				session->api().forwardMessages(
					Data::ResolvedForwardDraft{
						.items = { item },
						.options = Data::ForwardOptions::NoSenderNames,
					},
					Api::SendAction(item->history()));
			}
		}, &st::menuIconRestore);
	}
	if (item->history()->peer->isForum() && item->allowsForward()) {
		menu->addAction(tr::lng_exd_reply_in_topic(tr::now), [=] {
			HistoryView::Controls::ShowReplyToChatBox(
				controller->uiShow(),
				FullReplyTo{ .messageId = itemId });
		}, &st::menuIconReply);
	}
	if (Bool(u"menu_history"_q) && !session->data().exdEditsFor(itemId).empty()) {
		menu->addAction(tr::lng_exd_edit_history(tr::now), [=] {
			const auto item = session->data().message(itemId);
			if (!item) {
				return;
			}
			const auto list = session->data().exdEditsFor(itemId);
			const auto current = item->originalText().text;
			controller->show(Box([=](not_null<Ui::GenericBox*> box) {
				box->setTitle(tr::lng_exd_edit_history());
				box->setWidth(Exd::Md3::BoxWidth());
				box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });
				const auto content = box->verticalLayout();
				Exd::Md3::AddHeroHeader(
					content,
					tr::lng_exd_edit_history(tr::now),
					tr::lng_exd_edit_history_current(tr::now),
					&st::menuIconEdit,
					QString::number(list.size() + 1));
				const auto add = [&](const QString &title, const QString &text) {
					Exd::Md3::AddSectionLabel(content, title);
					const auto card = Exd::Md3::AddCard(content, 8);
					const auto label = card->add(
						object_ptr<Ui::FlatLabel>(
							card,
							rpl::single(text),
							st::boxLabel),
						style::margins(
							style::ConvertScale(16),
							style::ConvertScale(6),
							style::ConvertScale(16),
							style::ConvertScale(6)));
					label->setSelectable(true);
				};
				for (const auto &[date, text] : list) {
					add(langDateTimeFull(base::unixtime::parse(date)), text);
				}
				add(tr::lng_exd_edit_history_current(tr::now), current);
				Ui::AddSkip(content, style::ConvertScale(8));
				box->addButton(tr::lng_close(), [=] { box->closeBox(); });
			}));
		}, &st::menuIconEdit);
	}
	{
		const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
		const auto accId = session->userId().bare;
		const auto bookmarked = ChatExtras::IsBookmarked(itemId, accId);
		menu->addAction(
			bookmarked
				? (isRu ? u"\u0423\u0431\u0440\u0430\u0442\u044C \u0438\u0437 \u0437\u0430\u043A\u043B\u0430\u0434\u043E\u043A"_q : u"Remove Bookmark"_q)
				: (isRu ? u"\u0412 \u0437\u0430\u043A\u043B\u0430\u0434\u043A\u0438"_q : u"Bookmark Locally"_q),
			[=] {
				if (const auto msg = session->data().message(itemId)) {
					const auto added = ChatExtras::ToggleBookmark(msg);
					controller->showToast(added
						? (isRu ? u"\u0421\u043E\u0445\u0440\u0430\u043D\u0435\u043D\u043E \u0432 \u0437\u0430\u043A\u043B\u0430\u0434\u043A\u0438"_q : u"Saved to local bookmarks"_q)
						: (isRu ? u"\u0423\u0434\u0430\u043B\u0435\u043D\u043E \u0438\u0437 \u0437\u0430\u043A\u043B\u0430\u0434\u043E\u043A"_q : u"Removed from bookmarks"_q));
				}
			},
			&st::menuIconSavedMessages);
		const auto bmCount = ChatExtras::BookmarksCount(accId);
		menu->addAction(
			(bmCount > 0)
				? (isRu
					? u"\u0417\u0430\u043A\u043B\u0430\u0434\u043A\u0438 (%1)"_q.arg(bmCount)
					: u"Bookmarks (%1)"_q.arg(bmCount))
				: (isRu
					? u"\u0417\u0430\u043A\u043B\u0430\u0434\u043A\u0438"_q
					: u"Bookmarks"_q),
			[=] { ChatExtras::ShowBookmarksBox(controller); },
			&st::menuIconSavedMessages);
		const auto msgText = item->originalText().text.trimmed();
		if (!msgText.isEmpty()) {
			const auto aiAction = menu->addAction(
				isRu ? u"\u0418\u0418-\u0434\u0435\u0439\u0441\u0442\u0432\u0438\u044F"_q : u"AI Actions"_q,
				[] {},
				&st::menuIconEdit);
			const auto aiSubmenu = menu->ensureSubmenu(
				aiAction,
				st::popupMenuWithIcons);
			aiSubmenu->addAction(
				isRu ? u"\u041A\u0440\u0430\u0442\u043A\u0438\u0439 \u043F\u0435\u0440\u0435\u0441\u043A\u0430\u0437"_q : u"Summarize with AI"_q,
				[=] {
					const auto instr = isRu
						? u"\u0421\u0434\u0435\u043B\u0430\u0439 \u043A\u0440\u0430\u0442\u043A\u0438\u0439 \u043F\u0435\u0440\u0435\u0441\u043A\u0430\u0437 \u044D\u0442\u043E\u0433\u043E \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F:"_q
						: u"Summarize this message concisely:"_q;
					AiExtras::RunQuickAction(controller, instr, msgText);
				},
				&st::menuIconInfo);
			aiSubmenu->addAction(
				isRu ? u"\u041E\u0431\u044A\u044F\u0441\u043D\u0438\u0442\u044C"_q : u"Explain with AI"_q,
				[=] {
					const auto instr = isRu
						? u"\u041F\u043E\u043D\u044F\u0442\u043D\u043E \u043E\u0431\u044A\u044F\u0441\u043D\u0438 \u0441\u043C\u044B\u0441\u043B \u044D\u0442\u043E\u0433\u043E \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F:"_q
						: u"Explain this message clearly and concisely:"_q;
					AiExtras::RunQuickAction(controller, instr, msgText);
				},
				&st::menuIconSearch);
			aiSubmenu->addAction(
				isRu ? u"\u041F\u0435\u0440\u0435\u043F\u0438\u0441\u0430\u0442\u044C"_q : u"Rewrite with AI"_q,
				[=] {
					const auto instr = isRu
						? u"\u041F\u0435\u0440\u0435\u043F\u0438\u0448\u0438 \u044D\u0442\u043E \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0435 \u0431\u043E\u043B\u0435\u0435 \u044F\u0441\u043D\u043E \u0438 \u0433\u0440\u0430\u043C\u043E\u0442\u043D\u043E:"_q
						: u"Rewrite this message more clearly while keeping the same meaning:"_q;
					AiExtras::RunQuickAction(controller, instr, msgText);
				},
				&st::menuIconEdit);
			aiSubmenu->addAction(
				isRu ? u"\u0421\u0433\u0435\u043D\u0435\u0440\u0438\u0440\u043E\u0432\u0430\u0442\u044C \u043E\u0442\u0432\u0435\u0442"_q : u"Generate AI Reply"_q,
				[=] {
					const auto instr = isRu
						? u"\u0421\u043E\u0441\u0442\u0430\u0432\u044C \u043A\u043E\u0440\u043E\u0442\u043A\u0438\u0439 \u0438 \u0435\u0441\u0442\u0435\u0441\u0442\u0432\u0435\u043D\u043D\u044B\u0439 \u043E\u0442\u0432\u0435\u0442 \u043D\u0430 \u044D\u0442\u043E \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0435:"_q
						: u"Draft a concise, natural reply to this message:"_q;
					AiExtras::RunQuickAction(controller, instr, msgText);
				},
				&st::menuIconReply);
		}
	}
	Plugins::AddMessageMenuItems(menu, item);
	if (Bool(u"menu_details"_q)) {
		const auto action = menu->addAction(
			tr::lng_exd_menu_details(tr::now),
			[] {},
			&st::menuIconInfo);
		FillDetails(
			menu->ensureSubmenu(action, st::popupMenuWithIcons),
			item);
	}
}

QStringList QuickActionIds() {
	auto result = QStringList();
	for (const auto &entry : QuickEntries()) {
		result.push_back(entry.id);
	}
	return result;
}

QString QuickActionTitle(const QString &id) {
	for (const auto &entry : QuickEntries()) {
		if (entry.id == id) {
			return entry.labels.front()(tr::now);
		}
	}
	return id;
}

const style::icon *QuickActionIcon(const QString &id) {
	for (const auto &entry : QuickEntries()) {
		if (entry.id == id) {
			return entry.icon;
		}
	}
	return nullptr;
}

void CloseSubmenusOutside(not_null<Ui::PopupMenu*> menu) {
	const auto weak = base::make_weak(menu.get());
	const auto timer = new QTimer(menu.get());
	QObject::connect(timer, &QTimer::timeout, [=] {
		const auto strong = weak.get();
		if (!strong || !strong->isVisible()) {
			timer->stop();
			return;
		}
		const auto cursor = QCursor::pos();
		if (!strong->geometry().contains(cursor)) {
			return;
		}
		const auto inner = strong->menu();
		if (QRect(inner->mapToGlobal(QPoint()), inner->size()).contains(cursor)) {
			return;
		}
		auto submenus = std::vector<Ui::PopupMenu*>();
		for (const auto widget : QApplication::topLevelWidgets()) {
			const auto popup = dynamic_cast<Ui::PopupMenu*>(widget);
			if (!popup || popup == strong || !popup->isVisible()) {
				continue;
			}
			if (popup->geometry().contains(cursor)) {
				return;
			}
			submenus.push_back(popup);
		}
		for (const auto popup : submenus) {
			popup->hideMenu(true);
		}
	});
	base::install_event_filter(menu.get(), [=](not_null<QEvent*> e) {
		const auto type = e->type();
		if (type == QEvent::Hide || type == QEvent::Close) {
			timer->stop();
		} else if (type == QEvent::Show) {
			if (!timer->isActive()) {
				timer->start(100);
			}
		}
		return base::EventFilterResult::Continue;
	});
	if (menu->isVisible()) {
		timer->start(100);
	}
}

void ApplyQuickActions(not_null<Ui::PopupMenu*> menu) {
	CloseSubmenusOutside(menu);
	auto hidden = QStringList();
	if (!Bool(u"menu_copy_photo"_q)) {
		hidden.push_back(tr::lng_context_copy_image(tr::now));
	}
	if (!Bool(u"menu_save"_q)) {
		hidden.push_back(tr::lng_context_save_image(tr::now));
		hidden.push_back(tr::lng_context_save_video(tr::now));
		hidden.push_back(tr::lng_context_save_audio(tr::now));
		hidden.push_back(tr::lng_context_save_audio_file(tr::now));
		hidden.push_back(tr::lng_context_save_file(tr::now));
	}
	if (!hidden.isEmpty()) {
		const auto &actions = menu->items();
		for (auto i = int(actions.size()); i != 0;) {
			const auto action = actions[--i].get();
			if (!action->isSeparator()
				&& !action->hasSubmenu()
				&& hidden.contains(action->text())) {
				menu->removeAction(i);
			}
		}
	}
	if (!Bool(u"menu_quick_row"_q)) {
		return;
	}
	const auto ids = String(u"menu_quick_items"_q).split(
		',',
		Qt::SkipEmptyParts);
	struct Found {
		Ui::Menu::ItemBase *item = nullptr;
		Fn<void()> handler;
		const style::icon *icon = nullptr;
		QString label;
	};
	auto found = std::vector<Found>();
	for (const auto &id : ids) {
		if (found.size() >= kMaxQuickActions) {
			break;
		}
		const auto entry = ranges::find(QuickEntries(), id, &QuickEntry::id);
		if (entry == end(QuickEntries())) {
			continue;
		}
		for (const auto &action : menu->items()) {
			if (action->isSeparator() || action->hasSubmenu()) {
				continue;
			}
			const auto text = action->text();
			const auto matches = ranges::any_of(entry->labels, [&](
					const tr::phrase<> &label) {
				return text == label(tr::now);
			});
			if (matches) {
				const auto icon = (text == tr::lng_context_unpin_msg(tr::now))
					? &st::menuIconUnpin
					: entry->icon;
				found.push_back({
					action.get(),
					action->exdHandler(),
					icon,
					text,
				});
				break;
			}
		}
	}
	if (found.empty()) {
		return;
	}
	const auto weak = base::make_weak(menu.get());
	auto row = base::make_unique_q<QuickRow>(
		menu->menu(),
		menu->st().menu,
		[=] {
			if (const auto strong = weak.get()) {
				strong->hideMenu();
			}
		},
		[=] {
			const auto strong = weak.get();
			if (!strong) {
				return;
			}
			for (const auto widget : QApplication::topLevelWidgets()) {
				const auto popup = dynamic_cast<Ui::PopupMenu*>(widget);
				if (popup && popup != strong && popup->isVisible()) {
					popup->hideMenu(true);
				}
			}
		});
	for (const auto &entry : found) {
		row->addButton(entry.handler, entry.icon, entry.label);
	}
	for (const auto &entry : found) {
		const auto &items = menu->items();
		const auto i = ranges::find_if(items, [&](const auto &a) {
			return a.get() == entry.item;
		});
		if (i != items.end()) {
			menu->removeAction(int(i - items.begin()));
		}
	}
	auto previousSeparator = true;
	for (auto i = 0; i < int(menu->items().size());) {
		const auto separator = menu->items()[i]->isSeparator();
		if (separator && previousSeparator) {
			menu->removeAction(i);
			continue;
		}
		previousSeparator = separator;
		++i;
	}
	while (!menu->empty() && menu->items().back()->isSeparator()) {
		menu->removeAction(int(menu->items().size()) - 1);
	}
	auto lastSeparator = -1;
	for (auto i = 0; i != int(menu->items().size()); ++i) {
		if (menu->items()[i]->isSeparator()) {
			lastSeparator = i;
		}
	}
	if (lastSeparator > 0) {
		menu->insertAction(lastSeparator, std::move(row));
	} else {
		menu->addAction(std::move(row));
	}
}

} // namespace Exd
