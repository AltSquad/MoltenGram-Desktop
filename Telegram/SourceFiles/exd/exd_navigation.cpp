#include "exd/exd_navigation.h"
#include "ui/wrap/padding_wrap.h"

#include "base/call_delayed.h"

#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "lang/lang_keys.h"
#include "settings/settings_common.h"
#include "ui/painter.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/shadow.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/wrap/vertical_layout_reorder.h"
#include "styles/style_info.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_wallet.h"
#include "styles/style_window.h"
#include "styles/style_window_main_menu.h"

namespace Exd::Navigation {
namespace {

constexpr auto kProperty = "exd_menu_id";
const auto kDivider = u"divider"_q;
const auto kSettings = u"settings"_q;

struct Item {
	QString id;
	tr::phrase<> title;
	const style::icon *icon = nullptr;
	QColor m3ColorTop;
	QColor m3ColorBottom;
};

[[nodiscard]] const std::vector<Item> &Items() {
	static const auto result = std::vector<Item>{
		{ u"profile"_q, tr::lng_menu_my_profile, &st::menuIconProfile, QColor(0x1C, 0xA5, 0xED), QColor(0x14, 0x88, 0xE1) },
		{ u"new_group"_q, tr::lng_create_group_title, &st::menuIconGroups, QColor(0x4F, 0x85, 0xF6), QColor(0x35, 0x68, 0xE8) },
		{ u"new_channel"_q, tr::lng_create_channel_title, &st::menuIconChannel, QColor(0x32, 0xC0, 0xCE), QColor(0x1D, 0x9C, 0xC6) },
		{ u"contacts"_q, tr::lng_menu_contacts, &st::menuIconUserShow, QColor(0xF4, 0x52, 0x55), QColor(0xDF, 0x39, 0x55) },
		{ u"calls"_q, tr::lng_menu_calls, &st::menuIconPhone, QColor(0x55, 0xCA, 0x47), QColor(0x27, 0xB4, 0x34) },
		{ u"saved"_q, tr::lng_saved_messages, &st::menuIconSavedMessages, QColor(0x1C, 0xA5, 0xED), QColor(0x13, 0x87, 0xE1) },
		{ u"feed"_q, tr::lng_exd_feed, &st::exdMenuIconFeed, QColor(0xF2, 0x8B, 0x31), QColor(0xE2, 0x63, 0x14) },
		{ u"plugins"_q, tr::lng_exd_plugins, &st::exdIconPlugins, QColor(0x55, 0xCA, 0x47), QColor(0x27, 0xB4, 0x34) },
		{ u"wallet"_q, tr::lng_wallet_menu, &st::walletMenuIcon, QColor(0x1B, 0xA4, 0xED), QColor(0x14, 0x88, 0xE1) },
		{ u"news"_q, tr::lng_menu_news, &st::menuIconNews, QColor(0x32, 0xC0, 0xCE), QColor(0x1D, 0x9C, 0xC6) },
		{ u"settings"_q, tr::lng_menu_settings, &st::menuIconSettings, QColor(0x86, 0x99, 0xAA), QColor(0x6E, 0x83, 0x97) },
		{ u"streamer"_q, tr::lng_exd_streamer_mode, &st::menuIconUserHide, QColor(0x99, 0x3C, 0x38), QColor(0x99, 0x3C, 0x38) },
		{ u"ghost"_q, tr::lng_exd_ayu_ghost_mode, &st::menuIconStealth, QColor(0xC4, 0x6E, 0xF4), QColor(0x9F, 0x55, 0xDF) },
		{ u"night"_q, tr::lng_menu_night_mode, &st::menuIconNightMode, QColor(0x4F, 0x85, 0xF6), QColor(0x35, 0x68, 0xE8) },
	};
	return result;
}

[[nodiscard]] const Item *FindItem(const QString &id) {
	for (const auto &item : Items()) {
		if (item.id == id) {
			if (id == u"ghost"_q && !Bool(u"ayu_features"_q)) {
				return nullptr;
			}
			return &item;
		}
	}
	return nullptr;
}

[[nodiscard]] QStringList Hidden() {
	return String(u"menu_hidden"_q).split(',', Qt::SkipEmptyParts);
}

[[nodiscard]] QStringList Order() {
	auto result = String(u"menu_order"_q).split(',', Qt::SkipEmptyParts);
	const auto hidden = Hidden();
	result.erase(std::remove_if(result.begin(), result.end(), [&](
			const QString &id) {
		return (id != kDivider) && (!FindItem(id) || hidden.contains(id));
	}), result.end());
	auto previous = QString();
	for (const auto &item : Items()) {
		if (!FindItem(item.id)) {
			continue;
		}
		if (!result.contains(item.id) && !hidden.contains(item.id)) {
			const auto after = previous.isEmpty()
				? -1
				: result.indexOf(previous);
			if (after >= 0) {
				result.insert(after + 1, item.id);
			} else {
				result.push_back(item.id);
			}
		}
		if (result.contains(item.id)) {
			previous = item.id;
		}
	}
	return result;
}

void Save(const QStringList &order, const QStringList &hidden) {
	Config::Instance().setString(u"menu_order"_q, order.join(','));
	Config::Instance().setString(u"menu_hidden"_q, hidden.join(','));
}

[[nodiscard]] object_ptr<Ui::RpWidget> MakeDivider(QWidget *parent) {
	if (style::Md3Grouped()) {
		return object_ptr<Ui::FixedHeightWidget>(parent, 0);
	}
	if (Exd::Md3::Enabled()) {
		auto divider = object_ptr<Ui::FixedHeightWidget>(
			parent,
			std::max(1, st::lineWidth));
		const auto raw = divider.data();
		raw->paintRequest() | rpl::on_next([=] {
			auto p = QPainter(raw);
			auto hq = PainterHighQualityEnabler(p);
			auto color = Exd::Md3::CurrentSurfaceTokens().outlineVariant;
			color.setAlpha(150);
			p.setPen(Qt::NoPen);
			p.setBrush(color);
			const auto r = QRectF(raw->rect());
			const auto rad = r.height() / 2.;
			p.drawRoundedRect(r, rad, rad);
		}, raw->lifetime());
		return divider;
	}
	return object_ptr<Ui::PlainShadow>(parent);
}

void AddDragHandle(not_null<Ui::AbstractButton*> button) {
	const auto handle = Ui::CreateChild<Ui::RpWidget>(button.get());
	const auto &icon = st::usernamesReorderIcon;
	handle->resize(icon.width(), icon.height());
	handle->setAttribute(Qt::WA_TransparentForMouseEvents);
	handle->show();
	handle->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(handle);
		p.setOpacity(button->isOver() ? 1. : 0.65);
		icon.paint(p, 0, 0, handle->width());
	}, handle->lifetime());
	button->sizeValue() | rpl::on_next([=](QSize size) {
		handle->moveToRight(
			st::settingsButtonNoIcon.padding.right(),
			(size.height() - handle->height()) / 2,
			size.width());
	}, handle->lifetime());
}

} // namespace

void ApplyMenuLayout(
		not_null<Ui::VerticalLayout*> menu,
		not_null<QWidget*> holder) {
	auto tagged = base::flat_map<QString, Ui::RpWidget*>();
	auto first = -1;
	for (auto i = 0; i != menu->count(); ++i) {
		const auto widget = menu->widgetAt(i);
		const auto id = widget->property(kProperty).toString();
		if (!id.isEmpty()) {
			tagged.emplace(id, widget.get());
			if (first < 0) {
				first = i;
			}
		}
	}
	if (first < 0) {
		return;
	}
	for (const auto &id : Hidden()) {
		if (id == kSettings) {
			continue;
		}
		const auto i = tagged.find(id);
		if (i != end(tagged)) {
			i->second->hide();
			i->second->setParent(holder);
			tagged.erase(i);
		}
	}
	const auto indexOf = [&](not_null<Ui::RpWidget*> widget) {
		for (auto i = 0; i != menu->count(); ++i) {
			if (menu->widgetAt(i) == widget) {
				return i;
			}
		}
		return -1;
	};
	auto position = first;
	auto pendingDivider = false;
	auto placed = 0;
	for (const auto &id : Order()) {
		if (id == kDivider) {
			pendingDivider = (placed > 0);
			continue;
		}
		const auto i = tagged.find(id);
		if (i == end(tagged)) {
			continue;
		}
		if (pendingDivider) {
			menu->insert(
				position++,
				MakeDivider(menu),
				{ st::mainMenuDividerInset, st::mainMenuSkip, st::mainMenuDividerInset, st::mainMenuSkip });
			pendingDivider = false;
		}
		const auto index = indexOf(i->second);
		if (index >= 0) {
			menu->reorderRows(index, position++);
			++placed;
		}
		tagged.erase(i);
	}
	for (auto i = position; i < menu->count(); ++i) {
		if (menu->widgetAt(i)->property("exd_plugin_item").toBool()) {
			menu->reorderRows(i, position++);
		}
	}
}

void FillSettings(not_null<Ui::VerticalLayout*> container) {
	const auto rebuild = std::make_shared<Fn<void()>>();
	*rebuild = [=] {
		container->clear();
		auto order = Order();
		auto hidden = Hidden();

		const auto useCard = Exd::Md3::Enabled() && !style::Md3Grouped();
		Ui::AddSubsectionTitle(container, tr::lng_exd_nav_items());
		const auto activeHost = useCard
			? Exd::Md3::AddCard(container)
			: container;
		const auto list = activeHost->add(
			object_ptr<Ui::VerticalLayout>(activeHost));
		const auto dragging = list->lifetime().make_state<bool>(false);
		for (const auto &id : order) {
			const auto item = FindItem(id);
			const auto button = list->add(item
				? Settings::CreateButtonWithIcon(
					list,
					item->title(),
					st::settingsButton,
					{
						.icon = item->icon,
						.m3ColorTop = item->m3ColorTop,
						.m3ColorBottom = item->m3ColorBottom,
					})
				: Settings::CreateButtonWithIcon(
					list,
					tr::lng_exd_nav_divider(),
					st::settingsButton,
					{
						.icon = &st::menuIconRemove,
						.m3ColorTop = QColor(0x86, 0x99, 0xAA),
						.m3ColorBottom = QColor(0x6E, 0x83, 0x97),
					}));
			button->setProperty(kProperty, id);
			AddDragHandle(button);
			button->setClickedCallback([=] {
				if (*dragging) {
					return;
				}
				auto order = Order();
				auto hidden = Hidden();
				const auto index = [&] {
					for (auto i = 0; i != list->count(); ++i) {
						if (list->widgetAt(i) == button) {
							return i;
						}
					}
					return -1;
				}();
				if (index >= 0 && index < order.size()) {
					if (id == kSettings) {
						return;
					}
					order.removeAt(index);
					if (id != kDivider) {
						hidden.push_back(id);
					}
					Save(order, hidden);
					crl::on_main(container, [=] { (*rebuild)(); });
				}
			});
		}
		const auto reorder = list->lifetime().make_state<
			Ui::VerticalLayoutReorder>(list);
		reorder->updates(
		) | rpl::on_next([=](Ui::VerticalLayoutReorder::Single data) {
			using State = Ui::VerticalLayoutReorder::State;
			if (data.state == State::Started) {
				*dragging = true;
				return;
			}
			base::call_delayed(crl::time(300), list, [=] {
				*dragging = false;
			});
			if (data.state != State::Applied) {
				return;
			}
			auto order = QStringList();
			for (auto i = 0; i != list->count(); ++i) {
				order.push_back(
					list->widgetAt(i)->property(kProperty).toString());
			}
			Save(order, Hidden());
			crl::on_main(container, [=] { (*rebuild)(); });
		}, list->lifetime());
		reorder->start();

		activeHost->add(Settings::CreateButtonWithIcon(
			activeHost,
			tr::lng_exd_nav_add_divider(),
			st::settingsButtonActive,
			{
				&st::settingsIconAdd,
				Settings::IconType::Round,
				&st::windowBgActive,
			}
		))->setClickedCallback([=] {
			auto order = Order();
			order.push_back(kDivider);
			Save(order, Hidden());
			crl::on_main(container, [=] { (*rebuild)(); });
		});
		Ui::AddDividerText(container, tr::lng_exd_nav_items_about());

		if (!hidden.isEmpty()) {
			Ui::AddSubsectionTitle(container, tr::lng_exd_nav_hidden());
			const auto hiddenHost = useCard
				? Exd::Md3::AddCard(container)
				: container;
			for (const auto &id : hidden) {
				const auto item = FindItem(id);
				if (!item) {
					continue;
				}
				hiddenHost->add(Settings::CreateButtonWithIcon(
					hiddenHost,
					item->title(),
					st::settingsButton,
					{
						.icon = item->icon,
						.m3ColorTop = item->m3ColorTop,
						.m3ColorBottom = item->m3ColorBottom,
					}
				))->setClickedCallback([=] {
					auto order = Order();
					auto hidden = Hidden();
					hidden.removeAll(id);
					order.push_back(id);
					Save(order, hidden);
					crl::on_main(container, [=] { (*rebuild)(); });
				});
			}
			Ui::AddDividerText(container, tr::lng_exd_nav_hidden_about());
		}
		container->resizeToWidth(container->width());
	};
	(*rebuild)();
}

} // namespace Exd::Navigation
