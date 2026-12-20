/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "settings/sections/settings_exd_common.h"

#include "api/api_authorizations.h"
#include "apiwrap.h"
#include "base/weak_ptr.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "data/stickers/data_custom_emoji.h"
#include "exd/molten_bot_sync.h"
#include "exd/molten_device_spoof.h"
#include "exd/molten_profile_metadata.h"
#include "exd/molten_tor.h"
#include "info/profile/info_profile_emoji_status_panel.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "mtproto/mtp_instance.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "ui/painter.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtGui/QMouseEvent>

#include <algorithm>
#include <memory>

namespace Settings::ExdUi {
namespace {

using Builder::SectionBuilder;
using Builder::WidgetContext;

void RegisterToolsSearchEntries() {
	static auto registered = false;
	if (registered) {
		return;
	}
	registered = true;

	// Tor search entries
	const auto torSection = ExdTorId();
	RegisterSearchEntry({
		.title = LocalizedNow(u"Built-in Tor Proxy"_q, u"\u0412\u0441\u0442\u0440\u043E\u0435\u043D\u043D\u044B\u0439 Tor-\u043F\u0440\u043E\u043A\u0441\u0438"_q),
		.subtitle = LocalizedNow(u"Local SOCKS5 daemon, auto-start, exit country, bridges"_q, u"\u041B\u043E\u043A\u0430\u043B\u044C\u043D\u044B\u0439 SOCKS5-\u0434\u0435\u043C\u043E\u043D, \u0430\u0432\u0442\u043E\u0437\u0430\u043F\u0443\u0441\u043A, \u0441\u0442\u0440\u0430\u043D\u0430 \u0432\u044B\u0445\u043E\u0434\u0430, \u043C\u043E\u0441\u0442\u044B"_q),
		.keywords = u"tor onion socks5 proxy bridge daemon obfs4 snowflake meek"_q,
		.sectionId = torSection,
		.controlId = u"exd/tor_enable"_q,
	});
	RegisterSearchEntry({
		.title = LocalizedNow(u"Tor Exit Country"_q, u"\u0421\u0442\u0440\u0430\u043D\u0430 \u0432\u044B\u0445\u043E\u0434\u0430 Tor"_q),
		.subtitle = LocalizedNow(u"Route Tor traffic through a preferred exit country"_q, u"\u041C\u0430\u0440\u0448\u0440\u0443\u0442\u0438\u0437\u0430\u0446\u0438\u044F \u0442\u0440\u0430\u0444\u0438\u043A\u0430 Tor \u0447\u0435\u0440\u0435\u0437 \u0432\u044B\u0431\u0440\u0430\u043D\u043D\u0443\u044E \u0441\u0442\u0440\u0430\u043D\u0443"_q),
		.keywords = u"tor exit country node us de nl ch se fi"_q,
		.sectionId = torSection,
		.controlId = u"exd/tor_exit_country"_q,
	});
	RegisterSearchEntry({
		.title = LocalizedNow(u"Tor Bridges"_q, u"\u041C\u043E\u0441\u0442\u044B Tor"_q),
		.subtitle = LocalizedNow(u"obfs4, snowflake, meek, or custom bridge lines"_q, u"obfs4, snowflake, meek \u0438\u043B\u0438 \u0441\u0432\u043E\u0438 \u0441\u0442\u0440\u043E\u043A\u0438 \u043C\u043E\u0441\u0442\u043E\u0432"_q),
		.keywords = u"tor bridge obfs4 snowflake meek custom torrc"_q,
		.sectionId = torSection,
		.controlId = u"exd/tor_bridges"_q,
	});
	RegisterSearchEntry({
		.title = LocalizedNow(u"Tor Diagnostics"_q, u"\u0414\u0438\u0430\u0433\u043D\u043E\u0441\u0442\u0438\u043A\u0430 Tor"_q),
		.subtitle = LocalizedNow(u"Binary check, listener port status, live bootstrap log"_q, u"\u041F\u0440\u043E\u0432\u0435\u0440\u043A\u0430 \u0431\u0438\u043D\u0430\u0440\u043D\u0438\u043A\u0430, \u0441\u0442\u0430\u0442\u0443\u0441 \u043F\u043E\u0440\u0442\u0430, \u043B\u043E\u0433 bootstrap"_q),
		.keywords = u"tor diagnostics bootstrap binary port log restart"_q,
		.sectionId = torSection,
		.controlId = u"exd/tor_diagnostics"_q,
	});

	// Device Spoof search entries
	const auto spoofSection = ExdDeviceSpoofId();
	RegisterSearchEntry({
		.title = LocalizedNow(u"Device & Session Spoofing"_q, u"\u041F\u043E\u0434\u043C\u0435\u043D\u0430 \u0443\u0441\u0442\u0440\u043E\u0439\u0441\u0442\u0432\u0430 \u0438 \u0441\u0435\u0441\u0441\u0438\u0438"_q),
		.subtitle = LocalizedNow(u"Spoof device model, OS version, and app version"_q, u"\u041F\u043E\u0434\u043C\u0435\u043D\u0430 \u043C\u043E\u0434\u0435\u043B\u0438, \u0432\u0435\u0440\u0441\u0438\u0438 \u041E\u0421 \u0438 \u0432\u0435\u0440\u0441\u0438\u0438 \u043A\u043B\u0438\u0435\u043D\u0442\u0430"_q),
		.keywords = u"device spoof session fingerprint pixel iphone nothing samsung macos"_q,
		.sectionId = spoofSection,
		.controlId = u"exd/spoof_enable"_q,
	});
	RegisterSearchEntry({
		.title = LocalizedNow(u"Saved Custom Device Presets"_q, u"\u0421\u043E\u0445\u0440\u0430\u043D\u0451\u043D\u043D\u044B\u0435 \u0441\u0432\u043E\u0438 \u043F\u0440\u0435\u0441\u0435\u0442\u044B"_q),
		.subtitle = LocalizedNow(u"Create, apply, and delete multiple custom device profiles"_q, u"\u0421\u043E\u0437\u0434\u0430\u043D\u0438\u0435, \u043F\u0440\u0438\u043C\u0435\u043D\u0435\u043D\u0438\u0435 \u0438 \u0443\u0434\u0430\u043B\u0435\u043D\u0438\u0435 \u043F\u043E\u043B\u044C\u0437\u043E\u0432\u0430\u0442\u0435\u043B\u044C\u0441\u043A\u0438\u0445 \u043F\u0440\u0435\u0441\u0435\u0442\u043E\u0432"_q),
		.keywords = u"device spoof custom preset list json create delete"_q,
		.sectionId = spoofSection,
		.controlId = u"exd/spoof_saved_presets"_q,
	});

	// Profile Styling search entries
	const auto profileSection = ExdProfileStylingId();
	RegisterSearchEntry({
		.title = LocalizedNow(u"Profile Styling & Emoji Status"_q, u"\u0421\u0442\u0438\u043B\u044C \u043F\u0440\u043E\u0444\u0438\u043B\u044F \u0438 \u044D\u043C\u043E\u0434\u0437\u0438-\u0441\u0442\u0430\u0442\u0443\u0441"_q),
		.subtitle = LocalizedNow(u"Free custom emoji status, profile colors, clean bio display"_q, u"\u0411\u0435\u0441\u043F\u043B\u0430\u0442\u043D\u044B\u0439 \u044D\u043C\u043E\u0434\u0437\u0438-\u0441\u0442\u0430\u0442\u0443\u0441, \u0446\u0432\u0435\u0442\u0430 \u043F\u0440\u043E\u0444\u0438\u043B\u044F, \u0441\u043A\u0440\u044B\u0442\u0438\u0435 \u0442\u0435\u0433\u043E\u0432"_q),
		.keywords = u"profile styling emoji status accent color bio sync bot"_q,
		.sectionId = profileSection,
		.controlId = u"exd/profile_styling"_q,
	});
	RegisterSearchEntry({
		.title = LocalizedNow(u"Companion Sync Bot"_q, u"\u0411\u043E\u0442-\u0441\u0438\u043D\u0445\u0440\u043E\u043D\u0438\u0437\u0430\u0446\u0438\u044F"_q),
		.subtitle = LocalizedNow(u"Set up and sync profile appearance via @BotFather"_q, u"\u041D\u0430\u0441\u0442\u0440\u043E\u0439\u043A\u0430 \u0438 \u0441\u0438\u043D\u0445\u0440\u043E\u043D\u0438\u0437\u0430\u0446\u0438\u044F \u0447\u0435\u0440\u0435\u0437 @BotFather"_q),
		.keywords = u"botfather sync bot profile companion"_q,
		.sectionId = profileSection,
		.controlId = u"exd/profile_sync_bot"_q,
	});
}

not_null<Ui::RpWidget*> AddInlineColorSwatchRow(
		not_null<Ui::VerticalLayout*> container,
		int count,
		int initialIndex,
		Fn<void(int)> onSelect) {
	const auto row = container->add(object_ptr<Ui::RpWidget>(container));
	const auto selected = row->lifetime().make_state<int>(initialIndex);
	const auto swatchSize = style::ConvertScale(32);
	const auto gap = style::ConvertScale(8);
	row->resize(container->width(), swatchSize + style::ConvertScale(14));
	row->setCursor(style::cur_pointer);

	row->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(row);
		PainterHighQualityEnabler hq(p);
		const auto tokens = SafeM3Surface();
		const auto totalWidth = (count + 1) * swatchSize + count * gap;
		const auto startX = std::max(
			style::ConvertScale(8),
			(row->width() - totalWidth) / 2);
		const auto y = style::ConvertScale(7);
		for (int i = -1; i < count; ++i) {
			const auto slot = i + 1;
			const auto x = startX + slot * (swatchSize + gap);
			const auto rect = QRect(x, y, swatchSize, swatchSize);
			if (i < 0) {
				p.setPen(QPen(tokens.onSurfaceVariant, 1.8));
				p.setBrush(Qt::NoBrush);
				p.drawEllipse(rect.adjusted(2, 2, -2, -2));
				p.drawLine(
					rect.topLeft() + QPoint(style::ConvertScale(8), style::ConvertScale(8)),
					rect.bottomRight() - QPoint(style::ConvertScale(8), style::ConvertScale(8)));
			} else {
				const auto color = Exd::MoltenBotSync::AccentSwatchColor(i);
				p.setPen(Qt::NoPen);
				p.setBrush(color);
				p.drawEllipse(rect.adjusted(2, 2, -2, -2));
			}
			if (*selected == i) {
				p.setPen(QPen(tokens.primary, 2.5));
				p.setBrush(Qt::NoBrush);
				p.drawEllipse(rect.adjusted(-2, -2, 2, 2));
			}
		}
	}, row->lifetime());

	row->events() | rpl::on_next([=](not_null<QEvent*> e) {
		if (e->type() != QEvent::MouseButtonRelease) {
			return;
		}
		const auto me = static_cast<QMouseEvent*>(e.get());
		const auto totalWidth = (count + 1) * swatchSize + count * gap;
		const auto startX = std::max(
			style::ConvertScale(8),
			(row->width() - totalWidth) / 2);
		const auto relX = int(me->pos().x()) - startX;
		if (relX >= 0) {
			const auto slot = relX / (swatchSize + gap);
			const auto idx = slot - 1;
			if (idx >= -1 && idx < count) {
				*selected = idx;
				row->update();
				onSelect(idx);
			}
		}
	}, row->lifetime());

	return row;
}

} // namespace

void FillTorPage(SectionBuilder &builder) {
	RegisterToolsSearchEntries();

	const auto isRu = IsRuLocale();
	builder.add([=](const WidgetContext &ctx) -> SectionBuilder::WidgetToAdd {
		const auto controller = ctx.controller;
		const auto weakController = base::make_weak(controller);
		auto root = object_ptr<Ui::VerticalLayout>(ctx.container);
		const auto content = root.data();

		AddSafeMd3Hero(
			content,
			isRu ? u"\u0412\u0441\u0442\u0440\u043E\u0435\u043D\u043D\u044B\u0439 Tor-\u043F\u0440\u043E\u043A\u0441\u0438"_q : u"Built-in Tor Proxy"_q,
			isRu
				? u"\u041B\u043E\u043A\u0430\u043B\u044C\u043D\u044B\u0439 SOCKS5-\u0434\u0435\u043C\u043E\u043D \u0441 \u0432\u044B\u0431\u043E\u0440\u043E\u043C \u0441\u0442\u0440\u0430\u043D\u044B \u0432\u044B\u0445\u043E\u0434\u0430, \u043C\u043E\u0441\u0442\u0430\u043C\u0438 \u0438 \u0436\u0438\u0432\u043E\u0439 \u0434\u0438\u0430\u0433\u043D\u043E\u0441\u0442\u0438\u043A\u043E\u0439."_q
				: u"Local SOCKS5 daemon with exit country routing, bridges, and live diagnostics."_q,
			&st::menuIconNetwork,
			u"TOR"_q);

		// Diagnostics & Live Bootstrap Progress
		AddSafeMd3SectionLabel(
			content,
			isRu ? u"\u041F\u0440\u043E\u0433\u0440\u0435\u0441\u0441 \u0438 \u0434\u0438\u0430\u0433\u043D\u043E\u0441\u0442\u0438\u043A\u0430"_q : u"Bootstrap & Diagnostics"_q);
		const auto diagCard = AddSafeMd3Card(content, 8);

		const auto progressWidget = diagCard->add(
			object_ptr<Ui::RpWidget>(diagCard),
			style::margins(
				style::ConvertScale(16),
				style::ConvertScale(6),
				style::ConvertScale(16),
				style::ConvertScale(2)));
		progressWidget->resize(diagCard->width(), style::ConvertScale(14));
		const auto progressValue = progressWidget->lifetime().make_state<double>(
			std::clamp(Exd::Tor::CurrentStatus().bootstrapPercent, 0, 100) / 100.0);
		progressWidget->paintRequest() | rpl::on_next([=] {
			auto p = QPainter(progressWidget);
			PainterHighQualityEnabler hq(p);
			const auto tokens = SafeM3Surface();
			const auto r = QRectF(
				0,
				(progressWidget->height() - style::ConvertScale(8)) / 2.0,
				progressWidget->width(),
				style::ConvertScale(8));
			Exd::Md3::PaintLinearProgressBar(p, r, *progressValue, true, tokens);
		}, progressWidget->lifetime());

		const auto formatDiagText = [=](const Exd::Tor::Status &cur) {
			QStringList lines;
			if (cur.running) {
				lines << ((isRu ? u"\u0421\u0442\u0430\u0442\u0443\u0441: \u0417\u0430\u043F\u0443\u0449\u0435\u043D (Bootstrap "_q : u"Status: Running (Bootstrap "_q)
					+ QString::number(cur.bootstrapPercent) + u"%)"_q);
			} else {
				lines << (isRu ? u"\u0421\u0442\u0430\u0442\u0443\u0441: \u041E\u0441\u0442\u0430\u043D\u043E\u0432\u043B\u0435\u043D"_q : u"Status: Stopped"_q);
			}
			lines << ((isRu ? u"\u041B\u043E\u043A\u0430\u043B\u044C\u043D\u044B\u0439 \u043F\u043E\u0440\u0442: 127.0.0.1:"_q : u"Listener: 127.0.0.1:"_q)
				+ QString::number(cur.socksPort)
				+ (cur.portListening
					? (isRu ? u" [\u0441\u043B\u0443\u0448\u0430\u0435\u0442]"_q : u" [Listening]"_q)
					: (isRu ? u" [\u0437\u0430\u043A\u0440\u044B\u0442]"_q : u" [Not listening]"_q)));
			lines << ((isRu ? u"\u0411\u0438\u043D\u0430\u0440\u043D\u0438\u043A Tor: "_q : u"Tor Binary: "_q)
				+ cur.binaryPath
				+ (cur.binaryFound
					? (isRu ? u" [\u043D\u0430\u0439\u0434\u0435\u043D]"_q : u" [Found]"_q)
					: (isRu ? u" [\u043D\u0435 \u043D\u0430\u0439\u0434\u0435\u043D]"_q : u" [Missing]"_q)));
			lines << ((isRu ? u"\u0420\u0435\u0436\u0438\u043C: "_q : u"Route: "_q)
				+ Exd::Tor::ExitCountryDisplayName(cur.exitCountry, isRu)
				+ u" | "_q
				+ Exd::Tor::BridgeTypeDisplayName(cur.bridgeType, isRu));
			if (!cur.lastMessage.isEmpty()) {
				lines << ((isRu ? u"\u041B\u043E\u0433: "_q : u"Log: "_q) + cur.lastMessage);
			}
			return lines.join('\n');
		};

		const auto diagLabel = diagCard->add(
			object_ptr<Ui::FlatLabel>(
				diagCard,
				formatDiagText(Exd::Tor::CurrentStatus()),
				st::boxLabel),
			style::margins(
				style::ConvertScale(16),
				style::ConvertScale(6),
				style::ConvertScale(16),
				style::ConvertScale(8)));

		const auto weakDiag = QPointer<Ui::FlatLabel>(diagLabel);
		const auto weakProgress = QPointer<Ui::RpWidget>(progressWidget);
		const auto refreshDiag = [=] {
			const auto cur = Exd::Tor::CurrentStatus();
			if (const auto lbl = weakDiag.data()) {
				lbl->setText(formatDiagText(cur));
			}
			if (const auto pw = weakProgress.data()) {
				*progressValue = std::clamp(cur.bootstrapPercent, 0, 100) / 100.0;
				pw->update();
			}
		};

		const auto timer = new QTimer(content);
		timer->setInterval(1000);
		QObject::connect(timer, &QTimer::timeout, content, refreshDiag);
		timer->start();
		content->lifetime().add([timer] {
			timer->stop();
		});

		Exd::Md3::AddCardRow(
			diagCard,
			isRu ? u"\u0417\u0430\u043F\u0443\u0441\u0442\u0438\u0442\u044C / \u041F\u0435\u0440\u0435\u0437\u0430\u043F\u0443\u0441\u0442\u0438\u0442\u044C Tor"_q : u"Start / Restart Tor"_q,
			isRu ? u"\u041F\u0440\u0438\u043C\u0435\u043D\u0438\u0442\u044C torrc \u0438 \u043E\u0431\u043D\u043E\u0432\u0438\u0442\u044C \u0446\u0435\u043F\u043E\u0447\u043A\u0443"_q : u"Regenerate torrc and obtain a fresh circuit"_q,
			[=] {
				Exd::Tor::Restart();
				refreshDiag();
				if (const auto c = weakController.get()) {
					c->showToast(Exd::Tor::CurrentStatus().lastMessage);
				}
			});
		Exd::Md3::AddCardRow(
			diagCard,
			isRu ? u"\u041E\u0441\u0442\u0430\u043D\u043E\u0432\u0438\u0442\u044C Tor"_q : u"Stop Tor"_q,
			isRu ? u"\u0417\u0430\u0432\u0435\u0440\u0448\u0438\u0442\u044C \u0434\u0435\u043C\u043E\u043D \u0438 \u043E\u0442\u043A\u043B\u044E\u0447\u0438\u0442\u044C \u043F\u0440\u043E\u043A\u0441\u0438"_q : u"Terminate daemon and disable SOCKS5 proxy"_q,
			[=] {
				Exd::Tor::Stop();
				refreshDiag();
				if (const auto c = weakController.get()) {
					c->showToast(isRu ? u"Tor \u043E\u0441\u0442\u0430\u043D\u043E\u0432\u043B\u0435\u043D"_q : u"Tor stopped"_q);
				}
			});

		// Control Toggles
		AddSafeMd3SectionLabel(
			content,
			isRu ? u"\u0423\u043F\u0440\u0430\u0432\u043B\u0435\u043D\u0438\u0435"_q : u"Daemon Control"_q);
		const auto toggleCard = AddSafeMd3Card(content);
		Exd::Md3::AddCardToggle(
			toggleCard,
			isRu ? u"\u0412\u043A\u043B\u044E\u0447\u0438\u0442\u044C \u043B\u043E\u043A\u0430\u043B\u044C\u043D\u044B\u0439 Tor"_q : u"Enable local Tor daemon"_q,
			Exd::Tor::Enabled(),
			[=](bool value) {
				Exd::Tor::SetEnabled(value);
				if (value) {
					if (!Exd::Tor::Start()) {
						if (const auto c = weakController.get()) {
							c->showToast(Exd::Tor::CurrentStatus().lastMessage);
						}
					}
				} else {
					Exd::Tor::Stop();
				}
				refreshDiag();
			});
		Exd::Md3::AddCardToggle(
			toggleCard,
			isRu ? u"\u0410\u0432\u0442\u043E\u0437\u0430\u043F\u0443\u0441\u043A \u043F\u0440\u0438 \u0441\u0442\u0430\u0440\u0442\u0435"_q : u"Auto-start Tor on launch"_q,
			Exd::Tor::AutoStart(),
			[=](bool value) {
				Exd::Tor::SetAutoStart(value);
			});

		// SOCKS5 Port & Binary Path
		AddSafeMd3SectionLabel(
			content,
			isRu ? u"\u041F\u043E\u0440\u0442 \u0438 \u0431\u0438\u043D\u0430\u0440\u043D\u0438\u043A"_q : u"Port & Binary"_q);
		const auto netCard = AddSafeMd3Card(content, 8);
		const auto fieldMargins = style::margins(
			style::ConvertScale(16),
			style::ConvertScale(4),
			style::ConvertScale(16),
			style::ConvertScale(8));
		const auto portField = netCard->add(
			object_ptr<Ui::InputField>(
				netCard,
				st::defaultInputField,
				rpl::single(isRu
					? u"SOCKS5 \u043F\u043E\u0440\u0442 (1024-65000, \u043F\u043E \u0443\u043C\u043E\u043B\u0447\u0430\u043D\u0438\u044E 9055)"_q
					: u"SOCKS5 Port (1024-65000, default 9055)"_q),
				QString::number(Exd::Tor::SocksPort())),
			fieldMargins);
		portField->changes() | rpl::on_next([=] {
			auto ok = false;
			const auto parsed = portField->getLastText().trimmed().toInt(&ok);
			if (ok && parsed >= 1024 && parsed <= 65000) {
				Exd::Tor::SetSocksPort(parsed);
				refreshDiag();
			}
		}, portField->lifetime());

		const auto binField = netCard->add(
			object_ptr<Ui::InputField>(
				netCard,
				st::defaultInputField,
				rpl::single(isRu
					? u"\u041F\u0443\u0442\u044C \u043A \u0431\u0438\u043D\u0430\u0440\u043D\u0438\u043A\u0443 tor (\u043F\u0443\u0441\u0442\u043E = \u0430\u0432\u0442\u043E)"_q
					: u"Path to tor binary (empty = auto)"_q),
				Exd::Tor::BinaryPath()),
			fieldMargins);
		binField->changes() | rpl::on_next([=] {
			Exd::Tor::SetBinaryPath(binField->getLastText().trimmed());
			refreshDiag();
		}, binField->lifetime());

		// Exit Country Selector
		AddSafeMd3SectionLabel(
			content,
			isRu ? u"\u0421\u0442\u0440\u0430\u043D\u0430 \u0432\u044B\u0445\u043E\u0434\u0430 (ExitNodes)"_q : u"Exit Country (ExitNodes)"_q);
		const auto countryCard = AddSafeMd3Card(content, 8);
		const auto countryCodes = Exd::Tor::ExitCountryCodes();
		const auto currentCountry = Exd::Tor::ExitCountry();
		auto initialCountryIdx = 0;
		for (int i = 0; i < int(countryCodes.size()); ++i) {
			if (countryCodes[i] == currentCountry) {
				initialCountryIdx = i;
				break;
			}
		}
		const auto countryGroup = std::make_shared<Ui::RadiobuttonGroup>(initialCountryIdx);
		for (int i = 0; i < int(countryCodes.size()); ++i) {
			countryCard->add(
				object_ptr<Ui::Radiobutton>(
					countryCard,
					countryGroup,
					i,
					Exd::Tor::ExitCountryDisplayName(countryCodes[i], isRu)),
				style::margins(
					style::ConvertScale(16),
					style::ConvertScale(5),
					style::ConvertScale(16),
					style::ConvertScale(5)));
		}
		countryGroup->setChangedCallback([=](int idx) {
			if (idx >= 0 && idx < int(countryCodes.size())) {
				Exd::Tor::SetExitCountry(countryCodes[idx]);
				Exd::Tor::WriteTorrcFile();
				refreshDiag();
			}
		});

		// Bridge Type Selector & Custom Bridges
		AddSafeMd3SectionLabel(
			content,
			isRu ? u"\u041C\u043E\u0441\u0442\u044B (Bridges)"_q : u"Bridges"_q);
		const auto bridgeCard = AddSafeMd3Card(content, 8);
		const auto bridgeGroup = std::make_shared<Ui::RadiobuttonGroup>(
			Exd::Tor::SelectedBridgeType());
		for (int i = 0; i <= int(Exd::Tor::BridgeType::Custom); ++i) {
			bridgeCard->add(
				object_ptr<Ui::Radiobutton>(
					bridgeCard,
					bridgeGroup,
					i,
					Exd::Tor::BridgeTypeDisplayName(i, isRu)),
				style::margins(
					style::ConvertScale(16),
					style::ConvertScale(5),
					style::ConvertScale(16),
					style::ConvertScale(5)));
		}

		const auto bridgesWrap = bridgeCard->add(
			object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
				bridgeCard,
				object_ptr<Ui::VerticalLayout>(bridgeCard)));
		const auto bridgesInner = bridgesWrap->entity();
		const auto bridgesField = bridgesInner->add(
			object_ptr<Ui::InputField>(
				bridgesInner,
				st::defaultMultiSelect.field,
				Ui::InputField::Mode::MultiLine,
				rpl::single(isRu
					? u"\u0421\u0442\u0440\u043E\u043A\u0438 \u043C\u043E\u0441\u0442\u043E\u0432 (\u043F\u043E \u043E\u0434\u043D\u043E\u0439 \u043D\u0430 \u0441\u0442\u0440\u043E\u043A\u0443)"_q
					: u"Bridge lines (one per line)"_q),
				Exd::Tor::CustomBridges()),
			fieldMargins);
		bridgesField->changes() | rpl::on_next([=] {
			Exd::Tor::SetCustomBridges(bridgesField->getLastText());
		}, bridgesField->lifetime());

		const auto updateBridgeVisibility = [=](int idx) {
			bridgesWrap->toggle(idx != 0, anim::type::normal);
		};
		bridgesWrap->toggle(Exd::Tor::SelectedBridgeType() != 0, anim::type::instant);

		bridgeGroup->setChangedCallback([=](int idx) {
			Exd::Tor::SetSelectedBridgeType(idx);
			Exd::Tor::WriteTorrcFile();
			updateBridgeVisibility(idx);
			refreshDiag();
		});

		Exd::Md3::AddCardRow(
			bridgeCard,
			isRu ? u"\u0421\u043E\u0445\u0440\u0430\u043D\u0438\u0442\u044C torrc \u0438 \u043F\u0435\u0440\u0435\u0437\u0430\u043F\u0443\u0441\u0442\u0438\u0442\u044C"_q : u"Save torrc & Restart Tor"_q,
			isRu ? u"\u041F\u0440\u0438\u043C\u0435\u043D\u0438\u0442\u044C \u043D\u043E\u0432\u044B\u0435 \u043C\u043E\u0441\u0442\u044B \u0438 \u0441\u0442\u0440\u0430\u043D\u0443 \u0432\u044B\u0445\u043E\u0434\u0430"_q : u"Apply exit country and bridge settings"_q,
			[=] {
				Exd::Tor::SetCustomBridges(bridgesField->getLastText());
				Exd::Tor::WriteTorrcFile();
				if (Exd::Tor::Enabled() || Exd::Tor::CurrentStatus().running) {
					Exd::Tor::Restart();
				}
				refreshDiag();
				if (const auto c = weakController.get()) {
					c->showToast(isRu
						? u"\u041A\u043E\u043D\u0444\u0438\u0433\u0443\u0440\u0430\u0446\u0438\u044F torrc \u043E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0430"_q
						: u"torrc configuration updated"_q);
				}
			});

		return { .widget = std::move(root) };
	}, [=]() -> Builder::SearchEntry {
		return {
			.id = u"exd/molten_tor"_q,
			.title = LocalizedNow(u"Built-in Tor Proxy"_q, u"\u0412\u0441\u0442\u0440\u043E\u0435\u043D\u043D\u044B\u0439 Tor-\u043F\u0440\u043E\u043A\u0441\u0438"_q),
			.keywords = { u"tor"_q, u"onion"_q, u"bridge"_q, u"obfs4"_q, u"snowflake"_q, u"exit"_q },
			.section = ExdTorId(),
			.icon = M3Icon(&st::menuIconNetwork, kM3Purple),
		};
	});
}

void FillDeviceSpoofPage(SectionBuilder &builder) {
	RegisterToolsSearchEntries();

	const auto isRu = IsRuLocale();
	builder.add([=](const WidgetContext &ctx) -> SectionBuilder::WidgetToAdd {
		const auto controller = ctx.controller;
		const auto weakController = base::make_weak(controller);
		auto root = object_ptr<Ui::VerticalLayout>(ctx.container);
		const auto content = root.data();

		const auto applyAndReconnect = [=] {
			if (const auto c = weakController.get()) {
				c->session().mtp().reInitConnection(c->session().mtp().mainDcId());
				c->session().api().authorizations().reload();
				c->showToast(Exd::DeviceSpoof::Enabled()
					? (isRu
						? u"\u041F\u043E\u0434\u043C\u0435\u043D\u0430 \u0443\u0441\u0442\u0440\u043E\u0439\u0441\u0442\u0432\u0430 \u043F\u0440\u0438\u043C\u0435\u043D\u0435\u043D\u0430."_q
						: u"Device spoofing applied. Connection reinitialized."_q)
					: (isRu
						? u"\u041F\u043E\u0434\u043C\u0435\u043D\u0430 \u0443\u0441\u0442\u0440\u043E\u0439\u0441\u0442\u0432\u0430 \u043E\u0442\u043A\u043B\u044E\u0447\u0435\u043D\u0430."_q
						: u"Device spoofing disabled."_q));
			}
		};

		AddSafeMd3Hero(
			content,
			isRu ? u"\u041F\u043E\u0434\u043C\u0435\u043D\u0430 \u0443\u0441\u0442\u0440\u043E\u0439\u0441\u0442\u0432\u0430 \u0438 \u0441\u0435\u0441\u0441\u0438\u0438"_q : u"Device & Session Spoofing"_q,
			isRu
				? u"\u041F\u043E\u0434\u043C\u0435\u043D\u044F\u0435\u0442 \u043C\u043E\u0434\u0435\u043B\u044C, \u0432\u0435\u0440\u0441\u0438\u044E \u041E\u0421 \u0438 \u043A\u043B\u0438\u0435\u043D\u0442\u0430 \u0432 MTProto initConnection."_q
				: u"Spoofs outgoing device model, OS version, and client version in MTProto initConnection."_q,
			&st::menuIconDevices,
			u"SPOOF"_q);

		// Enable & Active Summary
		const auto activeCard = AddSafeMd3Card(content, 6);
		const auto activeLabel = activeCard->add(
			object_ptr<Ui::FlatLabel>(
				activeCard,
				Exd::DeviceSpoof::Enabled()
					? Exd::DeviceSpoof::ActivePreset().formattedSummary()
					: (isRu ? u"\u041E\u0442\u043A\u043B\u044E\u0447\u0435\u043D\u043E"_q : u"Disabled"_q),
				st::boxDividerLabel),
			style::margins(
				style::ConvertScale(16),
				style::ConvertScale(6),
				style::ConvertScale(16),
				style::ConvertScale(4)));
		const auto weakActive = QPointer<Ui::FlatLabel>(activeLabel);
		const auto refreshActive = [=] {
			if (const auto lbl = weakActive.data()) {
				lbl->setText(Exd::DeviceSpoof::Enabled()
					? Exd::DeviceSpoof::ActivePreset().formattedSummary()
					: (isRu ? u"\u041E\u0442\u043A\u043B\u044E\u0447\u0435\u043D\u043E"_q : u"Disabled"_q));
			}
		};

		Exd::Md3::AddCardToggle(
			activeCard,
			isRu ? u"\u0412\u043A\u043B\u044E\u0447\u0438\u0442\u044C \u043F\u043E\u0434\u043C\u0435\u043D\u0443 \u0443\u0441\u0442\u0440\u043E\u0439\u0441\u0442\u0432\u0430"_q : u"Enable Device Spoofing"_q,
			Exd::DeviceSpoof::Enabled(),
			[=](bool checked) {
				Exd::DeviceSpoof::SetEnabled(checked);
				refreshActive();
			});

		Exd::Md3::AddCardRow(
			activeCard,
			isRu ? u"\u041F\u0440\u0438\u043C\u0435\u043D\u0438\u0442\u044C \u0438 \u043F\u0435\u0440\u0435\u043F\u043E\u0434\u043A\u043B\u044E\u0447\u0438\u0442\u044C\u0441\u044F"_q : u"Apply & Reinitialize Connection"_q,
			isRu ? u"\u041E\u0431\u043D\u043E\u0432\u0438\u0442\u044C \u0442\u0435\u043A\u0443\u0449\u0443\u044E \u0441\u0435\u0441\u0441\u0438\u044E MTProto"_q : u"Refresh active MTProto session"_q,
			[=] {
				refreshActive();
				applyAndReconnect();
			});

		// Saved Custom Presets (multi-preset JSON store)
		AddSafeMd3SectionLabel(
			content,
			isRu ? u"\u0421\u043E\u0445\u0440\u0430\u043D\u0451\u043D\u043D\u044B\u0435 \u043F\u0440\u0435\u0441\u0435\u0442\u044B"_q : u"Saved Custom Presets"_q);
		const auto savedCard = AddSafeMd3Card(content, 6);
		const auto savedListHost = savedCard->add(
			object_ptr<Ui::VerticalLayout>(savedCard));
		const auto weakSavedHost = QPointer<Ui::VerticalLayout>(savedListHost);

		const auto rebuildSavedList = std::make_shared<Fn<void()>>();
		*rebuildSavedList = [=] {
			const auto host = weakSavedHost.data();
			if (!host) {
				return;
			}
			host->clear();
			const auto list = Exd::DeviceSpoof::SavedCustomPresets();
			const auto selectedId = Exd::DeviceSpoof::SelectedPresetId();
			if (list.empty()) {
				host->add(
					object_ptr<Ui::FlatLabel>(
						host,
						isRu
							? u"\u041F\u043E\u043A\u0430 \u043D\u0435\u0442 \u0441\u043E\u0445\u0440\u0430\u043D\u0451\u043D\u043D\u044B\u0445 \u043F\u0440\u0435\u0441\u0435\u0442\u043E\u0432. \u0421\u043E\u0437\u0434\u0430\u0439\u0442\u0435 \u043D\u0438\u0436\u0435."_q
							: u"No saved custom presets yet. Create one below."_q,
						st::boxDividerLabel),
					style::margins(
						style::ConvertScale(16),
						style::ConvertScale(6),
						style::ConvertScale(16),
						style::ConvertScale(6)));
			} else {
				for (const auto &p : list) {
					const auto activeSuffix = (p.id == selectedId)
						? (isRu ? u" [\u0430\u043A\u0442\u0438\u0432\u0435\u043D]"_q : u" [Active]"_q)
						: QString();
					Exd::Md3::AddCardRow(
						host,
						p.title + activeSuffix,
						p.formattedSummary(),
						[=, id = p.id] {
							Exd::DeviceSpoof::ApplyCustomPreset(id);
							refreshActive();
							(*rebuildSavedList)();
							applyAndReconnect();
						});
					Exd::Md3::AddCardRow(
						host,
						(isRu ? u"\u0423\u0434\u0430\u043B\u0438\u0442\u044C: "_q : u"Delete: "_q) + p.title,
						QString(),
						[=, id = p.id] {
							Exd::DeviceSpoof::DeleteCustomPreset(id);
							refreshActive();
							(*rebuildSavedList)();
						});
				}
			}
			host->resizeToWidth(savedCard->width());
		};
		(*rebuildSavedList)();

		// Custom Device Details & Save as New Preset
		AddSafeMd3SectionLabel(
			content,
			isRu ? u"\u0421\u043E\u0437\u0434\u0430\u0442\u044C \u0438\u043B\u0438 \u0438\u0437\u043C\u0435\u043D\u0438\u0442\u044C \u0441\u0432\u043E\u0439 \u043F\u0440\u0435\u0441\u0435\u0442"_q : u"Custom Device Details"_q);
		const auto customCard = AddSafeMd3Card(content, 8);
		const auto fieldMargins = style::margins(
			style::ConvertScale(16),
			style::ConvertScale(4),
			style::ConvertScale(16),
			style::ConvertScale(8));

		const auto titleField = customCard->add(
			object_ptr<Ui::InputField>(
				customCard,
				st::defaultInputField,
				rpl::single(isRu
					? u"\u041D\u0430\u0437\u0432\u0430\u043D\u0438\u0435 \u043F\u0440\u0435\u0441\u0435\u0442\u0430 (\u0434\u043B\u044F \u0441\u043F\u0438\u0441\u043A\u0430)"_q
					: u"Preset Name (for saved list)"_q),
				QString()),
			fieldMargins);

		const auto modelField = customCard->add(
			object_ptr<Ui::InputField>(
				customCard,
				st::defaultInputField,
				rpl::single(isRu
					? u"\u041C\u043E\u0434\u0435\u043B\u044C \u0443\u0441\u0442\u0440\u043E\u0439\u0441\u0442\u0432\u0430"_q
					: u"Device Model (e.g. Pixel 11 / Mac Pro)"_q),
				Exd::DeviceSpoof::CustomDeviceModel()),
			fieldMargins);
		modelField->changes() | rpl::on_next([=] {
			Exd::DeviceSpoof::SetCustomDeviceModel(modelField->getLastText().trimmed());
			refreshActive();
		}, modelField->lifetime());

		const auto sysVerField = customCard->add(
			object_ptr<Ui::InputField>(
				customCard,
				st::defaultInputField,
				rpl::single(isRu
					? u"\u0412\u0435\u0440\u0441\u0438\u044F \u041E\u0421 / \u0441\u0438\u0441\u0442\u0435\u043C\u044B"_q
					: u"OS / System Version (e.g. Android 16)"_q),
				Exd::DeviceSpoof::CustomSystemVersion()),
			fieldMargins);
		sysVerField->changes() | rpl::on_next([=] {
			Exd::DeviceSpoof::SetCustomSystemVersion(sysVerField->getLastText().trimmed());
			refreshActive();
		}, sysVerField->lifetime());

		const auto appVerField = customCard->add(
			object_ptr<Ui::InputField>(
				customCard,
				st::defaultInputField,
				rpl::single(isRu
					? u"\u0412\u0435\u0440\u0441\u0438\u044F \u043F\u0440\u0438\u043B\u043E\u0436\u0435\u043D\u0438\u044F"_q
					: u"App Version (e.g. MoltenGram 7.5.2)"_q),
				Exd::DeviceSpoof::CustomAppVersion()),
			fieldMargins);
		appVerField->changes() | rpl::on_next([=] {
			Exd::DeviceSpoof::SetCustomAppVersion(appVerField->getLastText().trimmed());
			refreshActive();
		}, appVerField->lifetime());

		Exd::Md3::AddCardRow(
			customCard,
			isRu ? u"\u0421\u043E\u0445\u0440\u0430\u043D\u0438\u0442\u044C \u043A\u0430\u043A \u043D\u043E\u0432\u044B\u0439 \u043F\u0440\u0435\u0441\u0435\u0442"_q : u"Save as New Custom Preset"_q,
			isRu ? u"\u0414\u043E\u0431\u0430\u0432\u0438\u0442\u044C \u0432 \u0441\u043F\u0438\u0441\u043E\u043A \u0438 \u0430\u043A\u0442\u0438\u0432\u0438\u0440\u043E\u0432\u0430\u0442\u044C"_q : u"Add to saved list and apply immediately"_q,
			[=] {
				const auto model = modelField->getLastText().trimmed();
				const auto sysVer = sysVerField->getLastText().trimmed();
				const auto appVer = appVerField->getLastText().trimmed();
				const auto title = titleField->getLastText().trimmed();
				if (model.isEmpty() && sysVer.isEmpty() && appVer.isEmpty()) {
					if (const auto c = weakController.get()) {
						c->showToast(isRu
							? u"\u0417\u0430\u043F\u043E\u043B\u043D\u0438\u0442\u0435 \u0445\u043E\u0442\u044F \u0431\u044B \u043E\u0434\u043D\u043E \u043F\u043E\u043B\u0435 \u043F\u0440\u0435\u0441\u0435\u0442\u0430"_q
							: u"Fill in at least one device field"_q);
					}
					return;
				}
				const auto newId = Exd::DeviceSpoof::AddOrUpdateCustomPreset({
					.id = QString(),
					.title = title,
					.deviceModel = model,
					.systemVersion = sysVer,
					.appVersion = appVer,
				});
				Exd::DeviceSpoof::ApplyCustomPreset(newId);
				titleField->setText(QString());
				refreshActive();
				(*rebuildSavedList)();
				applyAndReconnect();
			});

		// Built-in Presets grouped cleanly
		const auto &presets = Exd::DeviceSpoof::AllPresets();
		const auto currentId = Exd::DeviceSpoof::SelectedPresetId();
		auto initialIndex = -1;
		for (int i = 0; i < int(presets.size()); ++i) {
			if (presets[i].id == currentId) {
				initialIndex = i;
				break;
			}
		}
		const auto radioGroup = std::make_shared<Ui::RadiobuttonGroup>(initialIndex);
		QString lastGroup;
		Ui::VerticalLayout *groupCard = nullptr;
		for (int i = 0; i < int(presets.size()); ++i) {
			const auto &preset = presets[i];
			if (!groupCard || (!preset.group.isEmpty() && preset.group != lastGroup)) {
				lastGroup = preset.group;
				const auto groupTitle = (preset.group == u"Custom"_q && isRu)
					? u"\u0421\u0432\u043E\u0439 \u043F\u0440\u0435\u0441\u0435\u0442"_q
					: (preset.group.isEmpty()
						? (isRu ? u"\u0412\u0441\u0442\u0440\u043E\u0435\u043D\u043D\u044B\u0435 \u043F\u0440\u0435\u0441\u0435\u0442\u044B"_q : u"Built-in Presets"_q)
						: preset.group);
				AddSafeMd3SectionLabel(content, groupTitle);
				groupCard = AddSafeMd3Card(content, 6);
			}
			const auto label = (preset.isCustom && isRu)
				? u"\u0421\u0432\u043E\u0451 \u043D\u0430\u0437\u0432\u0430\u043D\u0438\u0435 \u0443\u0441\u0442\u0440\u043E\u0439\u0441\u0442\u0432\u0430"_q
				: preset.title;
			const auto btn = groupCard->add(
				object_ptr<Ui::Radiobutton>(
					groupCard,
					radioGroup,
					i,
					label + u"\n"_q + preset.formattedSummary()),
				style::margins(
					style::ConvertScale(16),
					style::ConvertScale(5),
					style::ConvertScale(16),
					style::ConvertScale(5)));
			btn->setCheckAlignment(style::al_topleft);
		}
		radioGroup->setChangedCallback([=](int idx) {
			const auto &list = Exd::DeviceSpoof::AllPresets();
			if (idx >= 0 && idx < int(list.size())) {
				Exd::DeviceSpoof::SetSelectedPresetId(list[idx].id);
				refreshActive();
				(*rebuildSavedList)();
			}
		});

		return { .widget = std::move(root) };
	}, [=]() -> Builder::SearchEntry {
		return {
			.id = u"exd/molten_device_spoof"_q,
			.title = LocalizedNow(u"Device & Session Spoofing"_q, u"\u041F\u043E\u0434\u043C\u0435\u043D\u0430 \u0443\u0441\u0442\u0440\u043E\u0439\u0441\u0442\u0432\u0430 \u0438 \u0441\u0435\u0441\u0441\u0438\u0438"_q),
			.keywords = { u"device"_q, u"spoof"_q, u"session"_q, u"fingerprint"_q, u"preset"_q },
			.section = ExdDeviceSpoofId(),
			.icon = M3Icon(&st::menuIconDevices, kM3RoyalBlue),
		};
	});
}

void FillProfileStylingPage(SectionBuilder &builder) {
	RegisterToolsSearchEntries();

	const auto isRu = IsRuLocale();

	// 1. Inline localized feature toggles
	AddCardSection(
		builder,
		Localized(
			u"Profile Styling Features"_q,
			u"\u0424\u0443\u043D\u043A\u0446\u0438\u0438 \u0441\u0442\u0438\u043B\u044F \u043F\u0440\u043E\u0444\u0438\u043B\u044F"_q),
		[&] {
			AddToggle(
				builder,
				u"molten_custom_emoji_status"_q,
				tr::lng_molten_custom_emoji_status(),
				{ u"emoji"_q, u"status"_q, u"profile"_q, u"free"_q });
			AddToggle(
				builder,
				u"molten_free_profile_appearance"_q,
				tr::lng_molten_free_profile_appearance(),
				{ u"profile"_q, u"appearance"_q, u"color"_q, u"accent"_q });
			AddToggle(
				builder,
				u"molten_clean_bio_display"_q,
				tr::lng_molten_clean_bio_display(),
				{ u"bio"_q, u"clean"_q, u"tags"_q, u"profile"_q });
		});

	// 2. Companion Sync Bot, Emoji Status, and Profile Accent Actions
	builder.add([=](const WidgetContext &ctx) -> SectionBuilder::WidgetToAdd {
		const auto controller = ctx.controller;
		const auto weakController = base::make_weak(controller);
		const auto session = &controller->session();
		const auto self = session->user();
		const auto ownerId = peerToUser(self->id).bare;

		auto root = object_ptr<Ui::VerticalLayout>(ctx.container);
		const auto content = root.data();

		struct ProfileState {
			Exd::MoltenProfile::Metadata meta;
			std::unique_ptr<Ui::Text::CustomEmoji> statusEmoji;
			Info::Profile::EmojiStatusPanel statusPanel;
		};
		const auto state = content->lifetime().make_state<ProfileState>();
		state->meta = Exd::MoltenProfile::GetSelfMetadataSnapshot(self);

		// Companion Sync Bot card
		AddSafeMd3SectionLabel(
			content,
			isRu ? u"\u0411\u043E\u0442-\u0441\u0438\u043D\u0445\u0440\u043E\u043D\u0438\u0437\u0430\u0446\u0438\u044F"_q : u"Companion Sync Bot"_q);
		const auto botCard = AddSafeMd3Card(content, 6);
		const auto formatBotStatus = [=] {
			const auto botUser = Exd::MoltenBotSync::GetSavedSelfBotUsername(ownerId);
			if (Exd::MoltenProfile::BotProfileSyncEnabled() && !botUser.isEmpty()) {
				return (isRu ? u"\u0411\u043E\u0442: @"_q : u"Companion Bot: @"_q)
					+ botUser
					+ (isRu ? u" (\u0430\u043A\u0442\u0438\u0432\u0435\u043D)"_q : u" (Active & Synced)"_q);
			}
			return isRu
				? u"\u041D\u0435 \u043D\u0430\u0441\u0442\u0440\u043E\u0435\u043D. \u041D\u0430\u0436\u043C\u0438\u0442\u0435 \u043D\u0438\u0436\u0435 \u0434\u043B\u044F \u0441\u043E\u0437\u0434\u0430\u043D\u0438\u044F \u0447\u0435\u0440\u0435\u0437 @BotFather."_q
				: u"Not configured yet. Tap below to set up via @BotFather."_q;
		};
		const auto botStatusLabel = botCard->add(
			object_ptr<Ui::FlatLabel>(
				botCard,
				formatBotStatus(),
				st::boxDividerLabel),
			style::margins(
				style::ConvertScale(16),
				style::ConvertScale(6),
				style::ConvertScale(16),
				style::ConvertScale(4)));
		const auto weakBotLabel = QPointer<Ui::FlatLabel>(botStatusLabel);

		Exd::Md3::AddCardRow(
			botCard,
			isRu ? u"\u041D\u0430\u0441\u0442\u0440\u043E\u0438\u0442\u044C / \u0441\u0438\u043D\u0445\u0440\u043E\u043D\u0438\u0437\u0438\u0440\u043E\u0432\u0430\u0442\u044C \u0431\u043E\u0442\u0430"_q : u"Set Up / Resync Sync Bot"_q,
			isRu ? u"\u0427\u0435\u0440\u0435\u0437 @BotFather"_q : u"Automatic setup via @BotFather"_q,
			[=] {
				if (const auto c = weakController.get()) {
					c->showToast(isRu
						? u"\u041D\u0430\u0441\u0442\u0440\u043E\u0439\u043A\u0430 \u0431\u043E\u0442\u0430 \u0447\u0435\u0440\u0435\u0437 @BotFather..."_q
						: u"Setting up companion sync bot via @BotFather..."_q);
				}
				Exd::MoltenBotSync::EnsureBotReady(
					session,
					true,
					crl::guard(content, [=](Exd::MoltenBotSync::BotSetupResult res) {
						const auto strong = weakController.get();
						if (res.success) {
							Config().setBool(u"molten_bot_profile_sync"_q, true);
							if (const auto lbl = weakBotLabel.data()) {
								lbl->setText(formatBotStatus());
							}
							Exd::MoltenProfile::ResyncSelfMetadata(session, nullptr);
							if (strong) {
								strong->showToast(
									(isRu ? u"\u0411\u043E\u0442 @"_q : u"Companion bot @"_q)
									+ res.botUsername
									+ (isRu ? u" \u0433\u043E\u0442\u043E\u0432!"_q : u" ready!"_q));
							}
						} else if (res.errorType != Exd::MoltenBotSync::ErrorType::AlreadyInProgress && strong) {
							strong->showToast(res.formatUserMessage());
						}
					}));
			});

		// Emoji Status Picker
		AddSafeMd3SectionLabel(
			content,
			isRu ? u"\u042D\u043C\u043E\u0434\u0437\u0438-\u0441\u0442\u0430\u0442\u0443\u0441"_q : u"Custom Emoji Status"_q);
		const auto statusCard = AddSafeMd3Card(content, 4);
		const auto statusButton = statusCard->add(
			object_ptr<Ui::SettingsButton>(
				statusCard,
				rpl::single(isRu
					? u"\u0412\u044B\u0431\u0440\u0430\u0442\u044C \u044D\u043C\u043E\u0434\u0437\u0438-\u0441\u0442\u0430\u0442\u0443\u0441..."_q
					: u"Choose Custom Emoji Status..."_q),
				st::settingsButtonNoIcon));
		const auto preview = Ui::CreateChild<Ui::RpWidget>(statusButton);
		const auto previewSize = Data::FrameSizeFromTag(
			Data::CustomEmojiManager::SizeTag::Large
		) / style::DevicePixelRatio();
		preview->resize(previewSize, previewSize);
		preview->setAttribute(Qt::WA_TransparentForMouseEvents);

		const auto refreshStatusPreview = [=] {
			state->statusEmoji = state->meta.emojiStatusDocId
				? session->data().customEmojiManager().create(
					state->meta.emojiStatusDocId,
					[=] { preview->update(); },
					Data::CustomEmojiManager::SizeTag::Large)
				: nullptr;
			preview->update();
		};
		refreshStatusPreview();

		statusButton->sizeValue() | rpl::on_next([=](QSize outer) {
			preview->moveToRight(
				st::settingsButtonNoIcon.padding.right(),
				(outer.height() - preview->height()) / 2);
		}, preview->lifetime());

		preview->paintRequest() | rpl::on_next([=] {
			if (!state->statusEmoji) {
				return;
			}
			auto p = QPainter(preview);
			state->statusEmoji->paint(p, {
				.textColor = st::windowFg->c,
				.now = crl::now(),
				.position = QPoint(0, 0),
			});
		}, preview->lifetime());

		statusButton->setClickedCallback([=] {
			if (const auto c = weakController.get()) {
				state->statusPanel.show({
					.controller = c,
					.button = preview,
					.channelStatusMode = true,
				});
			}
		});

		state->statusPanel.someCustomChosen(
		) | rpl::on_next([=](const Info::Profile::EmojiStatusPanel::CustomChosen &chosen) {
			state->meta.emojiStatusDocId = chosen.id.documentId;
			state->meta.emojiStatusCollectible = (chosen.id.collectible != nullptr);
			refreshStatusPreview();
		}, content->lifetime());

		Exd::Md3::AddCardRow(
			statusCard,
			isRu ? u"\u0421\u0431\u0440\u043E\u0441\u0438\u0442\u044C \u044D\u043C\u043E\u0434\u0437\u0438-\u0441\u0442\u0430\u0442\u0443\u0441"_q : u"Reset Emoji Status to None"_q,
			QString(),
			[=] {
				state->meta.emojiStatusDocId = 0;
				state->meta.emojiStatusCollectible = false;
				refreshStatusPreview();
			});

		// Name & Reply Accent Color
		AddSafeMd3SectionLabel(
			content,
			isRu ? u"\u0426\u0432\u0435\u0442 \u0438\u043C\u0435\u043D\u0438 \u0438 \u043E\u0442\u0432\u0435\u0442\u043E\u0432"_q : u"Name & Reply Accent Color"_q);
		const auto nameColorCard = AddSafeMd3Card(content, 8);
		AddInlineColorSwatchRow(nameColorCard, 7, state->meta.nameColorId, [=](int idx) {
			state->meta.nameColorId = idx;
		});

		// Profile Backdrop Color
		AddSafeMd3SectionLabel(
			content,
			isRu ? u"\u0426\u0432\u0435\u0442 \u0448\u0430\u043F\u043A\u0438 \u043F\u0440\u043E\u0444\u0438\u043B\u044F"_q : u"Profile Header Backdrop Color"_q);
		const auto profileColorCard = AddSafeMd3Card(content, 8);
		AddInlineColorSwatchRow(
			profileColorCard,
			Exd::MoltenBotSync::AccentSwatchCount(),
			state->meta.profileColorId,
			[=](int idx) {
				state->meta.profileColorId = idx;
			});

		// Save Action
		AddSafeMd3SectionLabel(
			content,
			isRu ? u"\u0421\u043E\u0445\u0440\u0430\u043D\u0435\u043D\u0438\u0435"_q : u"Apply Changes"_q);
		const auto saveCard = AddSafeMd3Card(content, 4);
		Exd::Md3::AddCardRow(
			saveCard,
			isRu ? u"\u0421\u043E\u0445\u0440\u0430\u043D\u0438\u0442\u044C \u0438 \u0441\u0438\u043D\u0445\u0440\u043E\u043D\u0438\u0437\u0438\u0440\u043E\u0432\u0430\u0442\u044C \u043F\u0440\u043E\u0444\u0438\u043B\u044C"_q : u"Save & Sync Profile Styling"_q,
			isRu ? u"\u041F\u0440\u0438\u043C\u0435\u043D\u0438\u0442\u044C \u0441\u0442\u0430\u0442\u0443\u0441 \u0438 \u0430\u043A\u0446\u0435\u043D\u0442\u043D\u044B\u0435 \u0446\u0432\u0435\u0442\u0430"_q : u"Apply emoji status and accent colors"_q,
			[=] {
				Exd::MoltenProfile::UpdateSelfMetadata(
					session,
					state->meta,
					crl::guard(content, [=](bool ok) {
						if (const auto c = weakController.get()) {
							c->showToast(ok
								? (isRu ? u"\u0421\u0442\u0438\u043B\u044C \u043F\u0440\u043E\u0444\u0438\u043B\u044F \u043E\u0431\u043D\u043E\u0432\u043B\u0451\u043D!"_q : u"Profile styling updated!"_q)
								: (isRu ? u"\u0421\u043E\u0445\u0440\u0430\u043D\u0435\u043D\u043E \u043B\u043E\u043A\u0430\u043B\u044C\u043D\u043E (\u0441\u0438\u043D\u0445\u0440\u043E\u043D\u0438\u0437\u0430\u0446\u0438\u044F \u043D\u0435 \u0443\u0434\u0430\u043B\u0430\u0441\u044C)."_q : u"Saved locally (profile sync failed)."_q));
						}
					}));
			});

		return { .widget = std::move(root) };
	}, [=]() -> Builder::SearchEntry {
		return {
			.id = u"exd/molten_profile_styling"_q,
			.title = LocalizedNow(u"Profile Styling & Emoji Status"_q, u"\u0421\u0442\u0438\u043B\u044C \u043F\u0440\u043E\u0444\u0438\u043B\u044F \u0438 \u044D\u043C\u043E\u0434\u0437\u0438-\u0441\u0442\u0430\u0442\u0443\u0441"_q),
			.keywords = { u"profile"_q, u"emoji"_q, u"status"_q, u"bio"_q, u"accent"_q, u"bot"_q },
			.section = ExdProfileStylingId(),
			.icon = M3Icon(&st::menuIconProfile, kM3Purple),
		};
	});
}

} // namespace Settings::ExdUi
