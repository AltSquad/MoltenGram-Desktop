#include "settings/sections/settings_exd_common.h"

#include "base/unixtime.h"
#include "boxes/download_path_box.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "core/file_utilities.h"
#include "exd/exd_app_icon.h"
#include "exd/exd_badges.h"
#include "exd/exd_changelog.h"
#include "exd/exd_crash_log.h"
#include "exd/exd_settings_sync.h"
#include "exd/exd_update_box.h"
#include "exd/exd_ws_proxy.h"
#include "exd/molten_backup.h"
#include "exd/molten_nowplaying.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "ui/basic_click_handlers.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QLocale>
#include <QtCore/QTime>
#include <QtCore/QUrl>
#include <QtGui/QDesktopServices>
#include <QtWidgets/QFileDialog>

namespace Settings::ExdUi {
namespace {

using namespace Builder;

void RegisterGeneralSearchEntries() {
	static auto registered = false;
	if (registered) {
		return;
	}
	registered = true;
	const auto add = [](
			const QString &title,
			const QString &subtitle,
			const QString &keywords,
			Type sectionId,
			const QString &controlId = QString()) {
		RegisterSearchEntry({
			.title = title,
			.subtitle = subtitle,
			.keywords = keywords,
			.sectionId = sectionId,
			.controlId = controlId,
		});
	};
	add(
		LocalizedNow(u"MoltenGram Badges"_q, u"\u0417\u043D\u0430\u0447\u043A\u0438 MoltenGram"_q),
		LocalizedNow(u"Show badges & display position"_q, u"\u041F\u043E\u043A\u0430\u0437 \u0438 \u0440\u0430\u0441\u043F\u043E\u043B\u043E\u0436\u0435\u043D\u0438\u0435 \u0437\u043D\u0430\u0447\u043A\u043E\u0432"_q),
		u"badges molten_badges_enabled molten_badges_display_mode position before after both"_q,
		ExdGeneralId(),
		u"exd/molten_badges_enabled"_q);
	add(
		LocalizedNow(u"Default Profile Tab"_q, u"\u0412\u043A\u043B\u0430\u0434\u043A\u0430 \u043F\u0440\u043E\u0444\u0438\u043B\u044F \u043F\u043E \u0443\u043C\u043E\u043B\u0447\u0430\u043D\u0438\u044E"_q),
		LocalizedNow(u"Posts, Media, Files, Links, Music, Voice, GIFs"_q, u"\u041F\u043E\u0441\u0442\u044B, \u041C\u0435\u0434\u0438\u0430, \u0424\u0430\u0439\u043B\u044B, \u0421\u0441\u044B\u043B\u043A\u0438, \u041C\u0443\u0437\u044B\u043A\u0430, \u0413\u043E\u043B\u043E\u0441, GIF"_q),
		u"default_profile_tab profile tab media files links"_q,
		ExdGeneralId(),
		u"exd/default_profile_tab"_q);
	add(
		LocalizedNow(u"Keep Downloads on Chat Leave"_q, u"\u041F\u0440\u043E\u0434\u043E\u043B\u0436\u0430\u0442\u044C \u0437\u0430\u0433\u0440\u0443\u0437\u043A\u0438 \u043F\u0440\u0438 \u0432\u044B\u0445\u043E\u0434\u0435 \u0438\u0437 \u0447\u0430\u0442\u0430"_q),
		LocalizedNow(u"Background file downloads"_q, u"\u0424\u043E\u043D\u043E\u0432\u0430\u044F \u0437\u0430\u0433\u0440\u0443\u0437\u043A\u0430 \u0444\u0430\u0439\u043B\u043E\u0432"_q),
		u"keep_downloads_on_chat_leave download leave chat background"_q,
		ExdGeneralId(),
		u"exd/keep_downloads_on_chat_leave"_q);
	add(
		LocalizedNow(u"Save to Chat Subfolder"_q, u"\u0421\u043E\u0445\u0440\u0430\u043D\u044F\u0442\u044C \u0432 \u043F\u043E\u0434\u043F\u0430\u043F\u043A\u0443 \u0447\u0430\u0442\u0430"_q),
		LocalizedNow(u"Custom download folder & subfolders"_q, u"\u041F\u0443\u0442\u044C \u0441\u043E\u0445\u0440\u0430\u043D\u0435\u043D\u0438\u044F \u0438 \u043F\u043E\u0434\u043F\u0430\u043F\u043A\u0438"_q),
		u"save_to_chat_subfolder custom_save_path storage download folder path"_q,
		ExdGeneralId(),
		u"exd/save_to_chat_subfolder"_q);
	add(
		LocalizedNow(u"Crash Log Viewer"_q, u"\u0416\u0443\u0440\u043D\u0430\u043B \u0441\u0431\u043E\u0435\u0432"_q),
		LocalizedNow(u"Inspect logs & auto-sanitize"_q, u"\u041F\u0440\u043E\u0441\u043C\u043E\u0442\u0440 \u043B\u043E\u0433\u043E\u0432 \u0438 \u0430\u0432\u0442\u043E\u043E\u0447\u0438\u0441\u0442\u043A\u0430"_q),
		u"crash log diagnostics sanitize dump report"_q,
		ExdGeneralId(),
		u"exd/crash_log_viewer"_q);
	add(
		LocalizedNow(u"Update Channel"_q, u"\u041A\u0430\u043D\u0430\u043B \u043E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u0439"_q),
		LocalizedNow(u"Stable, Beta, Canary, auto-check, auto-download"_q, u"Stable, Beta, Canary, \u0430\u0432\u0442\u043E\u043F\u0440\u043E\u0432\u0435\u0440\u043A\u0430, \u0430\u0432\u0442\u043E\u0437\u0430\u0433\u0440\u0443\u0437\u043A\u0430"_q),
		u"update channel stable beta canary exd_update_beta exd_update_canary auto check download"_q,
		ExdUpdatesId(),
		u"exd/update_channel"_q);
	add(
		LocalizedNow(u"DNS & IPv6"_q, u"DNS \u0438 IPv6"_q),
		LocalizedNow(u"System, DoH Cloudflare, Google, AdGuard"_q, u"\u0421\u0438\u0441\u0442\u0435\u043C\u043D\u044B\u0439, DoH Cloudflare, Google, AdGuard"_q),
		u"dns doh cloudflare google adguard ipv6 use_ipv6 dns_type network"_q,
		ExdNetworkId(),
		u"exd/dns_type"_q);
	add(
		LocalizedNow(u"Cloud Sync Options"_q, u"\u041F\u0430\u0440\u0430\u043C\u0435\u0442\u0440\u044B \u043E\u0431\u043B\u0430\u0447\u043D\u043E\u0439 \u0441\u0438\u043D\u0445\u0440\u043E\u043D\u0438\u0437\u0430\u0446\u0438\u0438"_q),
		LocalizedNow(u"Auto-sync & include API keys"_q, u"\u0410\u0432\u0442\u043E\u0441\u0438\u043D\u0445\u0440\u043E\u043D\u0438\u0437\u0430\u0446\u0438\u044F \u0438 \u043A\u043B\u044E\u0447\u0438 API"_q),
		u"sync auto keys api exd_sync_auto exd_sync_keys cloud"_q,
		ExdCloudId(),
		u"exd/exd_sync_auto"_q);
	add(
		LocalizedNow(u"Backup & Migration"_q, u"\u0420\u0435\u0437\u0435\u0440\u0432\u043D\u043E\u0435 \u043A\u043E\u043F\u0438\u0440\u043E\u0432\u0430\u043D\u0438\u0435 \u0438 \u043C\u0438\u0433\u0440\u0430\u0446\u0438\u044F"_q),
		LocalizedNow(u".molten AES-256-GCM, JSON, Local DB"_q, u".molten AES-256-GCM, JSON, \u043B\u043E\u043A\u0430\u043B\u044C\u043D\u0430\u044F \u0411\u0414"_q),
		u"backup restore molten aes json migration database sqlite"_q,
		ExdOtherId(),
		u"exd/backup_export_molten"_q);
	add(
		LocalizedNow(u"Danger Zone"_q, u"\u041E\u043F\u0430\u0441\u043D\u0430\u044F \u0437\u043E\u043D\u0430"_q),
		LocalizedNow(u"Reset all settings"_q, u"\u0421\u0431\u0440\u043E\u0441 \u0432\u0441\u0435\u0445 \u043D\u0430\u0441\u0442\u0440\u043E\u0435\u043A"_q),
		u"reset danger clear factory defaults"_q,
		ExdOtherId(),
		u"exd/reset"_q);
}

void AddLocalizedChoice(
		SectionBuilder &builder,
		const QString &id,
		rpl::producer<QString> title,
		std::vector<QString> options,
		Fn<int()> get,
		Fn<void(int)> set,
		std::vector<QString> keys = {},
		QStringList keywords = {},
		const style::icon *icon = nullptr,
		std::optional<M3Pair> m3Colors = std::nullopt) {
	const auto controller = builder.controller();
	const auto currentText = [=] {
		const auto idx = std::clamp(
			get(),
			0,
			std::max(0, int(options.size()) - 1));
		return options.empty() ? QString() : options[idx];
	};
	const auto labelVar = std::make_shared<rpl::variable<QString>>(
		currentText());
	auto descriptor = IconDescriptor{ icon };
	if (icon && m3Colors) {
		descriptor = M3Icon(icon, *m3Colors);
	}
	const auto button = builder.addButton({
		.id = id,
		.title = std::move(title),
		.st = icon ? nullptr : &st::settingsButtonNoIcon,
		.icon = std::move(descriptor),
		.label = labelVar->value(),
		.onClick = [=] {
			if (!controller || options.empty()) {
				return;
			}
			controller->show(Box([=](not_null<Ui::GenericBox*> box) {
				box->setTitle(rpl::single(currentText()));
				const auto group = std::make_shared<Ui::RadiobuttonGroup>(
					std::clamp(get(), 0, int(options.size()) - 1));
				for (auto i = 0; i < int(options.size()); ++i) {
					box->addRow(object_ptr<Ui::Radiobutton>(
						box,
						group,
						i,
						options[i],
						st::defaultBoxCheckbox));
				}
				box->addButton(tr::lng_settings_save(), [=] {
					set(group->current());
					*labelVar = currentText();
					box->closeBox();
				});
				box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
			}));
		},
		.keywords = std::move(keywords),
	});
	if (button) {
		for (const auto &key : keys) {
			Config().changes(
			) | rpl::filter([=](const QString &changed) {
				return changed == key;
			}) | rpl::on_next([=](const QString &) {
				*labelVar = currentText();
			}, button->lifetime());
		}
	}
}

void ShowCrashLogViewer(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setWidth(st::boxWideWidth);
		box->setTitle(Localized(
			u"Crash Log Viewer"_q,
			u"\u0416\u0443\u0440\u043D\u0430\u043B \u0441\u0431\u043E\u0435\u0432"_q));
		const auto folderPath = Exd::CrashLog::Folder();
		const auto list = box->addRow(
			object_ptr<Ui::VerticalLayout>(box),
			style::margins());
		const auto rebuild = std::make_shared<Fn<void()>>();
		*rebuild = [=] {
			while (list->count()) {
				delete list->widgetAt(0);
			}
			const auto dir = QDir(folderPath);
			const auto entries = dir.entryInfoList(
				{ u"*.log"_q, u"*.txt"_q },
				QDir::Files,
				QDir::Time);
			if (entries.isEmpty()) {
				list->add(
					object_ptr<Ui::FlatLabel>(
						list,
						Localized(
							u"No crash reports found."_q,
							u"\u041E\u0442\u0447\u0451\u0442\u044B \u043E \u0441\u0431\u043E\u044F\u0445 \u043D\u0435 \u043D\u0430\u0439\u0434\u0435\u043D\u044B."_q),
						st::boxLabel),
					st::boxRowPadding);
			}
			for (const auto &info : entries) {
				const auto labelText = info.fileName()
					+ u"  ("_q
					+ QLocale().toString(
						info.lastModified(),
						QLocale::ShortFormat)
					+ u")"_q;
				const auto btn = list->add(object_ptr<Ui::SettingsButton>(
					list,
					rpl::single(labelText),
					st::settingsButtonNoIcon));
				const auto filePath = info.absoluteFilePath();
				btn->setClickedCallback([=] {
					auto file = QFile(filePath);
					const auto text = file.open(QIODevice::ReadOnly)
						? QString::fromUtf8(file.readAll())
						: QString();
					controller->show(Box([=](not_null<Ui::GenericBox*> inner) {
						inner->setWidth(st::boxWideWidth);
						inner->setTitle(rpl::single(info.fileName()));
						inner->addRow(
							object_ptr<Ui::FlatLabel>(
								inner,
								rpl::single(text.isEmpty()
									? LocalizedNow(u"(Empty log file)"_q, u"(\u041F\u0443\u0441\u0442\u043E\u0439 \u0444\u0430\u0439\u043B)"_q)
									: text.left(16000)),
								st::boxLabel),
							st::boxRowPadding);
						inner->addButton(tr::lng_close(), [=] {
							inner->closeBox();
						});
					}));
				});
			}
			list->resizeToWidth(list->width());
		};
		(*rebuild)();
		box->addLeftButton(
			Localized(u"Open Folder"_q, u"\u041E\u0442\u043A\u0440\u044B\u0442\u044C \u043F\u0430\u043F\u043A\u0443"_q),
			[=] {
				QDir().mkpath(folderPath);
				QDesktopServices::openUrl(QUrl::fromLocalFile(folderPath));
			});
		box->addLeftButton(
			Localized(u"Clear"_q, u"\u041E\u0447\u0438\u0441\u0442\u0438\u0442\u044C"_q),
			[=] {
				controller->show(Ui::MakeConfirmBox({
					.text = Localized(
						u"Delete all saved crash logs?"_q,
						u"\u0423\u0434\u0430\u043B\u0438\u0442\u044C \u0432\u0441\u0435 \u0441\u043E\u0445\u0440\u0430\u043D\u0451\u043D\u043D\u044B\u0435 \u043B\u043E\u0433\u0438 \u0441\u0431\u043E\u0435\u0432?"_q),
					.confirmed = [=](Fn<void()> close) {
						const auto dir = QDir(folderPath);
						for (const auto &info : dir.entryInfoList(
								{ u"*.log"_q, u"*.txt"_q },
								QDir::Files)) {
							QFile::remove(info.absoluteFilePath());
						}
						close();
						(*rebuild)();
					},
					.confirmStyle = &st::attentionBoxButton,
				}));
			});
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowMoltenPasswordBox(
		not_null<Window::SessionController*> controller,
		rpl::producer<QString> title,
		rpl::producer<QString> description,
		Fn<void(QString password)> submit) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::duplicate(title));
		box->addRow(
			object_ptr<Ui::FlatLabel>(
				box,
				rpl::duplicate(description),
				st::boxDividerLabel),
			st::boxRowPadding);
		const auto field = box->addRow(object_ptr<Ui::InputField>(
			box,
			st::defaultInputField,
			Localized(
				u"AES-256 password (optional)"_q,
				u"\u041F\u0430\u0440\u043E\u043B\u044C AES-256 (\u043D\u0435\u043E\u0431\u044F\u0437\u0430\u0442\u0435\u043B\u044C\u043D\u043E)"_q)));
		box->setFocusCallback([=] { field->setFocusFast(); });
		const auto done = [=] {
			const auto pass = field->getLastText();
			box->closeBox();
			submit(pass);
		};
		field->submits() | rpl::on_next(done, field->lifetime());
		box->addButton(tr::lng_box_ok(), done);
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

void PaintLastSeenPreview(QPainter &p, QRect frame) {
	const auto skip = st::exdPreviewSkip;
	const auto size = st::exdPreviewAvatar;
	const auto top = frame.y() + (frame.height() - size) / 2;
	p.setPen(Qt::NoPen);
	p.setBrush(st::activeButtonBg);
	p.drawEllipse(QRect(frame.x() + skip, top, size, size));
	const auto left = frame.x() + skip * 2 + size;
	PaintTextBars(
		p,
		QRectF(left, top, frame.width() * 0.3, size / 2.),
		st::windowFg,
		1);
	const auto text = Exd::Bool(u"relative_last_seen"_q)
		? tr::lng_status_lastseen_minutes(tr::now, lt_count, 5)
		: tr::lng_status_lastseen_today(
			tr::now,
			lt_time,
			QLocale().toString(
				QTime::currentTime().addSecs(-300),
				QLocale::ShortFormat));
	p.setPen(st::windowSubTextFg);
	p.setFont(st::normalFont);
	p.drawText(
		QRect(left, top + size / 2, frame.width() - left, size / 2),
		Qt::AlignLeft | Qt::AlignVCenter,
		text);
}

void ShowWsProxySettings(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(tr::lng_exd_ws_settings());
		box->setWidth(st::boxWideWidth);
		const auto field = [&](
				const QString &key,
				rpl::producer<QString> placeholder,
				bool number) {
			const auto value = number
				? QString::number(Exd::Int(key))
				: Exd::String(key);
			const auto result = box->addRow(object_ptr<Ui::InputField>(
				box,
				st::defaultInputField,
				std::move(placeholder),
				value));
			return std::make_pair(key, result);
		};
		const auto check = [&](const QString &key, rpl::producer<QString> text) {
			const auto result = box->addRow(
				object_ptr<Ui::Checkbox>(
					box,
					std::move(text),
					Exd::Bool(key),
					st::defaultBoxCheckbox),
				st::boxRowPadding + QMargins(0, st::boxLittleSkip, 0, 0));
			return std::make_pair(key, result);
		};
		const auto numbers = std::vector{
			field(u"ws_proxy_port"_q, tr::lng_exd_ws_port(), true),
			field(u"ws_proxy_pool"_q, tr::lng_exd_ws_pool(), true),
			field(u"ws_proxy_buf_kb"_q, tr::lng_exd_ws_buffer(), true),
		};
		const auto strings = std::vector{
			field(u"ws_proxy_dc_ip"_q, tr::lng_exd_ws_dc_ip(), false),
			field(u"ws_proxy_cf_domain"_q, tr::lng_exd_ws_cf_domain(), false),
			field(u"ws_proxy_cf_worker"_q, tr::lng_exd_ws_cf_worker(), false),
			field(u"ws_proxy_fake_tls"_q, tr::lng_exd_ws_fake_tls(), false),
		};
		const auto checks = std::vector{
			check(u"ws_proxy_cf"_q, tr::lng_exd_ws_cf()),
			check(u"ws_proxy_h2"_q, tr::lng_exd_ws_h2()),
			check(u"ws_proxy_secure"_q, tr::lng_exd_ws_secure()),
			check(u"ws_proxy_log"_q, tr::lng_exd_ws_log()),
		};
		Ui::AddSkip(box->verticalLayout());
		box->addRow(object_ptr<Ui::FlatLabel>(
			box,
			tr::lng_exd_ws_settings_about(),
			st::boxDividerLabel));
		box->addButton(tr::lng_settings_save(), [=] {
			for (const auto &[key, input] : numbers) {
				auto ok = false;
				const auto value = input->getLastText().trimmed().toInt(&ok);
				if (ok && value >= 0) {
					Config().setInt(key, value);
				}
			}
			for (const auto &[key, input] : strings) {
				Config().setString(key, input->getLastText().trimmed());
			}
			for (const auto &[key, checkbox] : checks) {
				Config().setBool(key, checkbox->checked());
			}
			Exd::WsProxy::Restart();
			box->closeBox();
		});
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

[[nodiscard]] QString ExdSyncDateText(TimeId date) {
	return (date > 0)
		? QLocale().toString(
			base::unixtime::parse(date),
			QLocale::ShortFormat)
		: tr::lng_exd_sync_never(tr::now);
}

[[nodiscard]] QString ExdSyncError(const QString &error) {
	return (error == u"NO_BACKUP"_q)
		? tr::lng_exd_sync_empty(tr::now)
		: tr::lng_exd_sync_failed(tr::now, lt_error, error);
}

void ShowPresetSaveBox(
		not_null<Window::SessionController*> controller,
		Fn<void()> saved) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(tr::lng_exd_presets_save());
		const auto field = box->addRow(object_ptr<Ui::InputField>(
			box,
			st::defaultInputField,
			tr::lng_exd_presets_name()));
		field->setMaxLength(48);
		box->setFocusCallback([=] { field->setFocusFast(); });
		const auto submit = [=] {
			const auto name = field->getLastText().trimmed();
			if (name.isEmpty()) {
				field->showError();
				return;
			}
			Exd::SettingsSync::SavePreset(name);
			controller->showToast(tr::lng_exd_presets_saved(tr::now));
			box->closeBox();
			if (saved) {
				saved();
			}
		};
		field->submits() | rpl::on_next(submit, field->lifetime());
		box->addButton(tr::lng_settings_save(), submit);
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

void ShowPresetsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(tr::lng_exd_presets());
		box->setWidth(st::boxWideWidth);
		const auto list = box->addRow(
			object_ptr<Ui::VerticalLayout>(box),
			style::margins());
		const auto rebuild = std::make_shared<Fn<void()>>();
		*rebuild = [=] {
			while (list->count()) {
				delete list->widgetAt(0);
			}
			const auto presets = Exd::SettingsSync::Presets();
			if (presets.isEmpty()) {
				list->add(
					object_ptr<Ui::FlatLabel>(
						list,
						tr::lng_exd_presets_empty(),
						st::boxLabel),
					st::boxRowPadding);
			}
			for (const auto &name : presets) {
				const auto button = list->add(object_ptr<Ui::SettingsButton>(
					list,
					rpl::single(name),
					st::settingsButtonNoIcon));
				button->setClickedCallback([=] {
					controller->show(Box([=](not_null<Ui::GenericBox*> inner) {
						inner->setTitle(rpl::single(name));
						inner->addRow(
							object_ptr<Ui::FlatLabel>(
								inner,
								tr::lng_exd_presets_apply_about(),
								st::boxLabel),
							st::boxRowPadding);
						inner->addButton(tr::lng_exd_presets_apply(), [=] {
							if (Exd::SettingsSync::ApplyPreset(name)) {
								controller->showToast(
									tr::lng_exd_presets_applied(
										tr::now,
										lt_name,
										name));
							}
							inner->closeBox();
						});
						inner->addLeftButton(tr::lng_exd_presets_delete(), [=] {
							Exd::SettingsSync::DeletePreset(name);
							inner->closeBox();
							(*rebuild)();
						});
						inner->addButton(tr::lng_cancel(), [=] {
							inner->closeBox();
						});
					}));
				});
			}
			list->resizeToWidth(list->width());
		};
		(*rebuild)();
		box->addLeftButton(tr::lng_exd_presets_save(), [=] {
			ShowPresetSaveBox(controller, [=] { (*rebuild)(); });
		});
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace

void FillGeneralPage(SectionBuilder &builder) {
	RegisterGeneralSearchEntries();
	const auto controller = builder.controller();
	const auto session = builder.session();

	AddCardSection(builder, tr::lng_exd_general(), [&] {
		AddToggle(
			builder,
			u"disable_number_rounding"_q,
			tr::lng_exd_number_rounding(),
			{},
			rpl::single(QString::fromUtf8("1.23K \xE2\x86\x92 1,234")));
		AddToggle(
			builder,
			u"time_with_seconds"_q,
			tr::lng_exd_time_seconds(),
			{},
			rpl::single(QString::fromUtf8("12:34 \xE2\x86\x92 12:34:56")));
		AddToggle(
			builder,
			u"filter_zalgo"_q,
			tr::lng_exd_filter_zalgo());
		AddLocalizedChoice(
			builder,
			u"exd/default_profile_tab"_q,
			Localized(
				u"Default profile tab"_q,
				u"\u0412\u043A\u043B\u0430\u0434\u043A\u0430 \u043F\u0440\u043E\u0444\u0438\u043B\u044F \u043F\u043E \u0443\u043C\u043E\u043B\u0447\u0430\u043D\u0438\u044E"_q),
			{
				LocalizedNow(u"Posts"_q, u"\u041F\u043E\u0441\u0442\u044B"_q),
				LocalizedNow(u"Media"_q, u"\u041C\u0435\u0434\u0438\u0430"_q),
				LocalizedNow(u"Files"_q, u"\u0424\u0430\u0439\u043B\u044B"_q),
				LocalizedNow(u"Links"_q, u"\u0421\u0441\u044B\u043B\u043A\u0438"_q),
				LocalizedNow(u"Music"_q, u"\u041C\u0443\u0437\u044B\u043A\u0430"_q),
				LocalizedNow(u"Voice"_q, u"\u0413\u043E\u043B\u043E\u0441"_q),
				LocalizedNow(u"GIFs"_q, u"GIF"_q),
			},
			[] { return Exd::Int(u"default_profile_tab"_q); },
			[](int v) { Config().setInt(u"default_profile_tab"_q, v); },
			{ u"default_profile_tab"_q },
			{ u"profile"_q, u"tab"_q, u"default"_q });
		AddToggle(
			builder,
			u"keep_downloads_on_chat_leave"_q,
			Localized(
				u"Keep downloads on chat leave"_q,
				u"\u041F\u0440\u043E\u0434\u043E\u043B\u0436\u0430\u0442\u044C \u0437\u0430\u0433\u0440\u0443\u0437\u043A\u0438 \u043F\u0440\u0438 \u0432\u044B\u0445\u043E\u0434\u0435 \u0438\u0437 \u0447\u0430\u0442\u0430"_q),
			{ u"download"_q, u"leave"_q, u"chat"_q, u"background"_q },
			Localized(
				u"Do not cancel active downloads when closing a chat"_q,
				u"\u041D\u0435 \u043E\u0442\u043C\u0435\u043D\u044F\u0442\u044C \u0430\u043A\u0442\u0438\u0432\u043D\u044B\u0435 \u0437\u0430\u0433\u0440\u0443\u0437\u043A\u0438 \u043F\u0440\u0438 \u0437\u0430\u043A\u0440\u044B\u0442\u0438\u0438 \u0447\u0430\u0442\u0430"_q));
		const auto hideArchive = builder.addButton({
			.id = u"exd/hide_archive"_q,
			.title = tr::lng_exd_hide_archive(),
			.st = &st::settingsButtonNoIcon,
			.toggled = rpl::single(session->settings().archiveInMainMenu()),
			.keywords = { u"archive"_q },
		});
		if (hideArchive) {
			hideArchive->toggledValue(
			) | rpl::filter([=](bool value) {
				return (value != session->settings().archiveInMainMenu());
			}) | rpl::on_next([=](bool value) {
				session->settings().setArchiveInMainMenu(value);
				session->saveSettingsDelayed();
			}, hideArchive->lifetime());
		}
	}, tr::lng_exd_filter_zalgo_about());

	AddCardSection(builder, tr::lng_exd_updates(), [&] {
		builder.addSectionButton({
			.title = tr::lng_exd_cat_updates(),
			.targetSection = ExdUpdatesId(),
			.icon = M3Icon(&st::menuIconRestore, kM3RoyalBlue),
		});
		builder.addSectionButton({
			.title = tr::lng_exd_cat_network(),
			.targetSection = ExdNetworkId(),
			.icon = M3Icon(&st::menuIconNetwork, kM3Cyan),
		});
	});

	AddCardSection(builder, tr::lng_exd_storage(), [&] {
		builder.addButton({
			.id = u"exd/save_folder"_q,
			.title = tr::lng_exd_save_folder(),
			.st = &st::settingsButtonNoIcon,
			.onClick = [=] {
				if (controller) {
					controller->show(Box<DownloadPathBox>(controller));
				}
			},
		});
		AddToggle(
			builder,
			u"save_to_chat_subfolder"_q,
			Localized(
				u"Save to chat subfolder"_q,
				u"\u0421\u043E\u0445\u0440\u0430\u043D\u044F\u0442\u044C \u0432 \u043F\u043E\u0434\u043F\u0430\u043F\u043A\u0443 \u0447\u0430\u0442\u0430"_q),
			{ u"save"_q, u"subfolder"_q, u"storage"_q, u"folder"_q },
			Localized(
				u"Organize downloaded files into per-chat directories"_q,
				u"\u0420\u0430\u0441\u043A\u043B\u0430\u0434\u044B\u0432\u0430\u0442\u044C \u0437\u0430\u0433\u0440\u0443\u0436\u0435\u043D\u043D\u044B\u0435 \u0444\u0430\u0439\u043B\u044B \u043F\u043E \u043F\u0430\u043F\u043A\u0430\u043C \u0447\u0430\u0442\u043E\u0432"_q));
		const auto customPathVar = std::make_shared<rpl::variable<QString>>(
			Exd::String(u"custom_save_path"_q).isEmpty()
				? LocalizedNow(u"Default"_q, u"\u041F\u043E \u0443\u043C\u043E\u043B\u0447\u0430\u043D\u0438\u044E"_q)
				: QFileInfo(Exd::String(u"custom_save_path"_q)).fileName());
		builder.addButton({
			.id = u"exd/custom_save_path"_q,
			.title = Localized(
				u"Custom save path"_q,
				u"\u041F\u043E\u043B\u044C\u0437\u043E\u0432\u0430\u0442\u0435\u043B\u044C\u0441\u043A\u0438\u0439 \u043F\u0443\u0442\u044C \u0441\u043E\u0445\u0440\u0430\u043D\u0435\u043D\u0438\u044F"_q),
			.st = &st::settingsButtonNoIcon,
			.label = customPathVar->value(),
			.onClick = [=] {
				if (!controller) {
					return;
				}
				const auto current = Exd::String(u"custom_save_path"_q);
				const auto chosen = QFileDialog::getExistingDirectory(
					Core::App().getFileDialogParent(),
					LocalizedNow(
						u"Select custom save folder"_q,
						u"\u0412\u044B\u0431\u0435\u0440\u0438\u0442\u0435 \u043F\u0430\u043F\u043A\u0443 \u0441\u043E\u0445\u0440\u0430\u043D\u0435\u043D\u0438\u044F"_q),
					current);
				if (!chosen.isEmpty()) {
					Config().setString(u"custom_save_path"_q, chosen);
					const auto name = QFileInfo(chosen).fileName();
					*customPathVar = name.isEmpty() ? chosen : name;
					controller->showToast(chosen);
				} else if (!current.isEmpty()) {
					controller->show(Ui::MakeConfirmBox({
						.text = Localized(
							u"Reset custom save path to default?"_q,
							u"\u0421\u0431\u0440\u043E\u0441\u0438\u0442\u044C \u043F\u0443\u0442\u044C \u0441\u043E\u0445\u0440\u0430\u043D\u0435\u043D\u0438\u044F \u043F\u043E \u0443\u043C\u043E\u043B\u0447\u0430\u043D\u0438\u044E?"_q),
						.confirmed = [=](Fn<void()> close) {
							Config().setString(u"custom_save_path"_q, QString());
							*customPathVar = LocalizedNow(
								u"Default"_q,
								u"\u041F\u043E \u0443\u043C\u043E\u043B\u0447\u0430\u043D\u0438\u044E"_q);
							close();
						},
					}));
				}
			},
			.keywords = { u"custom"_q, u"save"_q, u"path"_q, u"folder"_q },
		});
	}, tr::lng_exd_save_folder_about());

	AddCardSection(builder, tr::lng_exd_profile(), [&] {
		AddToggle(
			builder,
			u"relative_last_seen"_q,
			tr::lng_exd_relative_last_seen(),
			{},
			tr::lng_exd_lastseen_days(lt_count, rpl::single(2.)));
		AddLivePreview(
			builder,
			[] { return st::exdPreviewAvatarHeight; },
			PaintLastSeenPreview,
			{ u"relative_last_seen"_q });
		AddChoice(
			builder,
			u"show_id_dc"_q,
			tr::lng_exd_show_id_dc,
			{
				&tr::lng_exd_id_hidden,
				&tr::lng_exd_id_telegram,
				&tr::lng_exd_id_bot,
			});
		AddToggle(
			builder,
			u"show_reg_date"_q,
			tr::lng_molten_show_reg_date(),
			{ u"registration"_q, u"date"_q, u"profile"_q, u"age"_q });
		AddToggle(
			builder,
			u"molten_badges_enabled"_q,
			tr::lng_molten_badges_enabled(),
			{ u"badges"_q, u"badge"_q, u"profile"_q, u"verified"_q });
		AddChoice(
			builder,
			u"molten_badges_display_mode"_q,
			tr::lng_molten_badges_display_mode,
			{
				&tr::lng_molten_badges_pos_after,
				&tr::lng_molten_badges_pos_before,
				&tr::lng_molten_badges_pos_both,
			},
			{ u"badges"_q, u"position"_q, u"display"_q, u"mode"_q });
		builder.addButton({
			.id = u"exd/molten_nowplaying"_q,
			.title = tr::lng_molten_nowplaying(),
			.icon = M3Icon(&st::menuIconSoundOn, kM3Coral),
			.onClick = [=] {
				if (controller) {
					Exd::NowPlaying::ShowSettingsBox(controller);
				}
			},
		});
		builder.addSectionButton({
			.title = tr::lng_molten_profile_styling(),
			.targetSection = ExdProfileStylingId(),
			.icon = M3Icon(&st::menuIconProfile, kM3Purple),
		});
	}, tr::lng_exd_show_id_about());

	AddCardSection(
		builder,
		// TODO(settings-integrator): lng_molten_diagnostics
		Localized(
			u"Diagnostics"_q,
			u"\u0414\u0438\u0430\u0433\u043D\u043E\u0441\u0442\u0438\u043A\u0430"_q),
		[&] {
			builder.addButton({
				.id = u"exd/crash_log_viewer"_q,
				.title = Localized(
					u"Crash log viewer"_q,
					u"\u0416\u0443\u0440\u043D\u0430\u043B \u0441\u0431\u043E\u0435\u0432"_q),
				.icon = M3Icon(&st::menuIconInfo, kM3Amber),
				.onClick = [=] {
					if (controller) {
						ShowCrashLogViewer(controller);
					}
				},
				.keywords = { u"crash"_q, u"log"_q, u"diagnostics"_q, u"report"_q },
			});
			AddToggle(
				builder,
				u"crash_auto_sanitize"_q,
				tr::lng_molten_crash_auto_sanitize());
		},
		tr::lng_molten_crash_auto_sanitize_about());
}

void FillNetworkPage(SectionBuilder &builder) {
	RegisterGeneralSearchEntries();
	const auto controller = builder.controller();

	AddCardSection(builder, tr::lng_exd_speed_boost(), [&] {
		const auto speeds = std::vector<const Phrase*>{
			&tr::lng_exd_speed_off,
			&tr::lng_exd_speed_fast,
			&tr::lng_exd_speed_ultra,
		};
		AddSlider(
			builder,
			u"download_boost"_q,
			tr::lng_exd_speed_boost,
			{ 0, 1, 2 },
			speeds,
			[=](int value) { return (*speeds[value])(tr::now); },
			false);
		AddToggle(
			builder,
			u"upload_boost"_q,
			tr::lng_exd_upload_boost());
	}, tr::lng_exd_speed_about());

	AddCardSection(
		builder,
		Localized(
			u"DNS & Connectivity"_q,
			u"DNS \u0438 \u043F\u043E\u0434\u043A\u043B\u044E\u0447\u0435\u043D\u0438\u0435"_q),
		[&] {
			AddLocalizedChoice(
				builder,
				u"exd/dns_type"_q,
				Localized(u"DNS resolver"_q, u"DNS-\u0440\u0435\u0437\u043E\u043B\u0432\u0435\u0440"_q),
				{
					LocalizedNow(u"System"_q, u"\u0421\u0438\u0441\u0442\u0435\u043C\u043D\u044B\u0439"_q),
					u"DoH Cloudflare"_q,
					u"DoH Google"_q,
					u"DoH AdGuard"_q,
				},
				[] { return Exd::Int(u"dns_type"_q); },
				[](int v) { Config().setInt(u"dns_type"_q, v); },
				{ u"dns_type"_q },
				{ u"dns"_q, u"doh"_q, u"cloudflare"_q, u"google"_q, u"adguard"_q });
			AddToggle(
				builder,
				u"use_ipv6"_q,
				Localized(
					u"Use IPv6"_q,
					u"\u0418\u0441\u043F\u043E\u043B\u044C\u0437\u043E\u0432\u0430\u0442\u044C IPv6"_q),
				{ u"ipv6"_q, u"network"_q, u"connection"_q },
				Localized(
					u"Allow connecting to servers over IPv6"_q,
					u"\u0420\u0430\u0437\u0440\u0435\u0448\u0438\u0442\u044C \u043F\u043E\u0434\u043A\u043B\u044E\u0447\u0435\u043D\u0438\u0435 \u043F\u043E IPv6"_q));
		});

	if (Exd::WsProxy::Available()) {
		AddCardSection(
			builder,
			tr::lng_exd_cat_network(),
			[&] {
				AddCoreToggle(
					builder,
					u"ws_proxy"_q,
					tr::lng_exd_ws_proxy(),
					[] { return Exd::WsProxy::Enabled(); },
					[](bool v) { Exd::WsProxy::SetEnabled(v); });
				builder.addButton({
					.id = u"exd/ws_proxy_settings"_q,
					.title = tr::lng_exd_ws_settings(),
					.st = &st::settingsButtonNoIcon,
					.onClick = [=] {
						if (controller) {
							ShowWsProxySettings(controller);
						}
					},
					.keywords = { u"proxy"_q, u"websocket"_q },
				});
			},
			tr::lng_exd_ws_proxy_about());
	}

	builder.addSkip();
	builder.card([&] {
		builder.addSectionButton({
			.title = tr::lng_molten_tor(),
			.targetSection = ExdTorId(),
			.icon = M3Icon(&st::menuIconNetwork, kM3Purple),
		});
	});
}

void FillUpdatesPage(SectionBuilder &builder) {
	RegisterGeneralSearchEntries();
	const auto controller = builder.controller();

	AddCardSection(builder, tr::lng_exd_updates(), [&] {
		builder.addButton({
			.id = u"exd/check_updates"_q,
			.title = tr::lng_exd_check_updates(),
			.icon = M3Icon(&st::menuIconRestore, kM3RoyalBlue),
			.onClick = [=] {
				if (controller) {
					Exd::ShowUpdateBox(controller);
				}
			},
			.keywords = { u"update"_q, u"version"_q },
		});
		AddLocalizedChoice(
			builder,
			u"exd/update_channel"_q,
			Localized(
				u"Update channel"_q,
				u"\u041A\u0430\u043D\u0430\u043B \u043E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u0439"_q),
			{
				u"Stable"_q,
				u"Beta"_q,
				u"Canary"_q,
			},
			[] {
				if (Exd::Bool(u"exd_update_canary"_q)) {
					return 2;
				}
				return Exd::Bool(u"exd_update_beta"_q) ? 1 : 0;
			},
			[](int channel) {
				if (channel == 2) {
					Config().setBool(u"exd_update_beta"_q, true);
					Config().setBool(u"exd_update_canary"_q, true);
				} else if (channel == 1) {
					Config().setBool(u"exd_update_beta"_q, true);
					Config().setBool(u"exd_update_canary"_q, false);
				} else {
					Config().setBool(u"exd_update_beta"_q, false);
					Config().setBool(u"exd_update_canary"_q, false);
				}
			},
			{ u"exd_update_beta"_q, u"exd_update_canary"_q },
			{ u"channel"_q, u"stable"_q, u"beta"_q, u"canary"_q, u"prerelease"_q });
		AddChoice(
			builder,
			u"auto_update"_q,
			tr::lng_exd_auto_update,
			{
				&tr::lng_exd_auto_update_install,
				&tr::lng_exd_auto_update_download,
				&tr::lng_exd_auto_update_off,
			});
		AddToggle(
			builder,
			u"exd_update_auto_check"_q,
			Localized(
				u"Auto-check for updates"_q,
				u"\u0410\u0432\u0442\u043E\u043F\u0440\u043E\u0432\u0435\u0440\u043A\u0430 \u043E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u0439"_q),
			{ u"auto"_q, u"check"_q, u"update"_q });
		AddToggle(
			builder,
			u"exd_update_auto_download"_q,
			Localized(
				u"Auto-download updates"_q,
				u"\u0410\u0432\u0442\u043E\u0437\u0430\u0433\u0440\u0443\u0437\u043A\u0430 \u043E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u0439"_q),
			{ u"auto"_q, u"download"_q, u"update"_q });
		builder.addButton({
			.id = u"exd/refresh_badges"_q,
			.title = tr::lng_exd_refresh_badges(),
			.icon = M3Icon(&st::menuIconRestore, kM3Cyan),
			.onClick = [=] {
				if (!controller) {
					return;
				}
				Exd::RefreshBadges(crl::guard(controller, [=](bool ok) {
					controller->showToast(ok
						? tr::lng_exd_refresh_badges_done(tr::now)
						: tr::lng_exd_refresh_badges_failed(tr::now));
				}));
			},
			.keywords = { u"badges"_q, u"refresh"_q },
		});
		builder.addButton({
			.id = u"exd/changelog"_q,
			.title = tr::lng_exd_changelog_title(),
			.icon = M3Icon(&st::menuIconInfo, kM3Amber),
			.onClick = [=] {
				if (controller) {
					Exd::Changelog::Show(controller);
				}
			},
			.keywords = { u"changelog"_q, u"release"_q, u"what's new"_q },
		});
	});
}

void FillSupportPage(SectionBuilder &builder) {
	const auto controller = builder.controller();

	AddCardSection(builder, tr::lng_exd_badge_title(), [&] {
		builder.addButton({
			.id = u"exd/badge_buy"_q,
			.title = tr::lng_exd_badge_get(),
			.icon = M3Icon(&st::menuIconPremium, kM3Purple),
			.onClick = [=] {
				if (controller) {
					controller->showToast(tr::lng_exd_badge_about(tr::now));
				}
			},
			.keywords = { u"badge"_q, u"verified"_q },
		});
	}, tr::lng_exd_badge_about());

	AddCardSection(builder, tr::lng_exd_port(), [&] {
		AddLink(
			builder,
			u"developer"_q,
			tr::lng_exd_port_developer(),
			u"@moltenst4r"_q,
			u"https://t.me/moltenst4r"_q,
			M3Icon(&st::exdIconDeveloper, kM3Purple));
		AddLink(
			builder,
			u"channel"_q,
			tr::lng_exd_channel(),
			u"@MoltenGram"_q,
			u"https://t.me/MoltenGram"_q,
			M3Icon(&st::exdIconChannel, kM3Crimson));
		AddLink(
			builder,
			u"github"_q,
			tr::lng_molten_source_code(),
			u"AltSquad/MoltenGram-Desktop"_q,
			u"https://github.com/AltSquad/MoltenGram-Desktop"_q,
			M3Icon(&st::exdIconForum, kM3Slate));
		AddLink(
			builder,
			u"website"_q,
			tr::lng_exd_website(),
			u"moltenstar.space"_q,
			u"https://moltenstar.space"_q,
			M3Icon(&st::exdIconWebsite, kM3SkyBlue));
	});
}

void FillCloudPage(SectionBuilder &builder) {
	RegisterGeneralSearchEntries();
	const auto controller = builder.controller();
	if (!controller) {
		return;
	}
	const auto session = &controller->session();
	const auto local = std::make_shared<rpl::variable<QString>>(
		ExdSyncDateText(Exd::SettingsSync::LocalDate()));
	const auto cloud = std::make_shared<rpl::variable<QString>>(
		tr::lng_exd_sync_checking(tr::now));
	const auto refresh = [=] {
		*local = ExdSyncDateText(Exd::SettingsSync::LocalDate());
		Exd::SettingsSync::FetchCloudDate(session, [=](
				TimeId date,
				QString error) {
			*cloud = error.isEmpty()
				? ExdSyncDateText(date)
				: tr::lng_exd_sync_unavailable(tr::now);
		});
	};
	refresh();

	AddCardSection(builder, tr::lng_exd_sync_title(), [&] {
		builder.addButton({
			.id = u"exd/sync_local"_q,
			.title = tr::lng_exd_sync_local(),
			.st = &st::settingsButtonNoIcon,
			.label = local->value(),
		});
		builder.addButton({
			.id = u"exd/sync_cloud"_q,
			.title = tr::lng_exd_sync_cloud(),
			.st = &st::settingsButtonNoIcon,
			.label = cloud->value(),
			.onClick = refresh,
		});
	});
	AddCardSection(
		builder,
		Localized(
			u"Sync Options"_q,
			u"\u041F\u0430\u0440\u0430\u043C\u0435\u0442\u0440\u044B \u0441\u0438\u043D\u0445\u0440\u043E\u043D\u0438\u0437\u0430\u0446\u0438\u0438"_q),
		[&] {
			AddToggle(
				builder,
				u"exd_sync_auto"_q,
				tr::lng_exd_sync_auto(),
				{ u"sync"_q, u"auto"_q, u"cloud"_q },
				Localized(
					u"Automatically upload settings changes to Telegram Cloud"_q,
					u"\u0410\u0432\u0442\u043E\u043C\u0430\u0442\u0438\u0447\u0435\u0441\u043A\u0438 \u0432\u044B\u0433\u0440\u0443\u0436\u0430\u0442\u044C \u0438\u0437\u043C\u0435\u043D\u0435\u043D\u0438\u044F \u043D\u0430\u0441\u0442\u0440\u043E\u0435\u043A \u0432 \u043E\u0431\u043B\u0430\u043A\u043E"_q));
			AddToggle(
				builder,
				u"exd_sync_keys"_q,
				tr::lng_exd_sync_keys(),
				{ u"sync"_q, u"keys"_q, u"api"_q, u"cloud"_q },
				Localized(
					u"Include API keys and tokens in cloud backups"_q,
					u"\u0412\u043A\u043B\u044E\u0447\u0430\u0442\u044C API-\u043A\u043B\u044E\u0447\u0438 \u0438 \u0442\u043E\u043A\u0435\u043D\u044B \u0432 \u043E\u0431\u043B\u0430\u0447\u043D\u044B\u0435 \u043A\u043E\u043F\u0438\u0438"_q));
		});
	builder.addSkip();
	builder.card([&] {
		builder.addButton({
			.id = u"exd/sync_upload"_q,
			.title = tr::lng_exd_sync_upload(),
			.icon = M3Icon(&st::exdIconExport, kM3Green),
			.onClick = [=] {
				Exd::SettingsSync::Upload(session, [=](QString error) {
					controller->showToast(error.isEmpty()
						? tr::lng_exd_sync_uploaded(tr::now)
						: ExdSyncError(error));
					refresh();
				});
			},
			.keywords = { u"sync"_q, u"cloud"_q, u"backup"_q },
		});
		builder.addButton({
			.id = u"exd/sync_restore"_q,
			.title = tr::lng_exd_sync_restore(),
			.icon = M3Icon(&st::exdIconImport, kM3SkyBlue),
			.onClick = [=] {
				controller->show(Ui::MakeConfirmBox({
					.text = tr::lng_exd_sync_restore_sure(),
					.confirmed = [=](Fn<void()> close) {
						close();
						Exd::SettingsSync::Restore(session, [=](QString error) {
							controller->showToast(error.isEmpty()
								? tr::lng_exd_sync_restored(tr::now)
								: ExdSyncError(error));
							refresh();
						});
					},
					.confirmText = tr::lng_exd_sync_restore(),
				}));
			},
			.keywords = { u"sync"_q, u"cloud"_q, u"restore"_q },
		});
		builder.addButton({
			.id = u"exd/sync_clear"_q,
			.title = tr::lng_exd_sync_clear(),
			.icon = M3Icon(&st::exdIconReset, kM3Coral),
			.onClick = [=] {
				controller->show(Ui::MakeConfirmBox({
					.text = tr::lng_exd_sync_clear_sure(),
					.confirmed = [=](Fn<void()> close) {
						close();
						Exd::SettingsSync::Clear(session, [=](QString error) {
							controller->showToast(error.isEmpty()
								? tr::lng_exd_sync_cleared(tr::now)
								: ExdSyncError(error));
							refresh();
						});
					},
					.confirmText = tr::lng_exd_sync_clear(),
					.confirmStyle = &st::attentionBoxButton,
				}));
			},
			.keywords = { u"sync"_q, u"cloud"_q },
		});
	});
	AddAbout(builder, tr::lng_exd_sync_about());
}

void FillOtherPage(SectionBuilder &builder) {
	RegisterGeneralSearchEntries();
	const auto controller = builder.controller();
	if (!controller) {
		return;
	}

	AddCardSection(builder, tr::lng_exd_sync_title(), [&] {
		builder.addSectionButton({
			.title = tr::lng_exd_sync_title(),
			.targetSection = ExdCloudId(),
			.icon = M3Icon(&st::menuIconRestore, kM3SkyBlue),
		});
	}, tr::lng_exd_sync_about());

	AddCardSection(builder, tr::lng_molten_backup_migration(), [&] {
		builder.addButton({
			.id = u"exd/backup_export_molten"_q,
			.title = Localized(
				u"Export .molten Backup (AES-256-GCM)"_q,
				u"\u042D\u043A\u0441\u043F\u043E\u0440\u0442 \u0431\u044D\u043A\u0430\u043F\u0430 .molten (AES-256-GCM)"_q),
			.icon = M3Icon(&st::exdIconExport, kM3RoyalBlue),
			.onClick = [=] {
				ShowMoltenPasswordBox(
					controller,
					Localized(
						u"Export .molten Backup"_q,
						u"\u042D\u043A\u0441\u043F\u043E\u0440\u0442 .molten"_q),
					Localized(
						u"Enter a password for AES-256-GCM encryption, or leave empty for plain JSON."_q,
						u"\u0412\u0432\u0435\u0434\u0438\u0442\u0435 \u043F\u0430\u0440\u043E\u043B\u044C \u0434\u043B\u044F \u0448\u0438\u0444\u0440\u043E\u0432\u0430\u043D\u0438\u044F AES-256-GCM \u0438\u043B\u0438 \u043E\u0441\u0442\u0430\u0432\u044C\u0442\u0435 \u043F\u0443\u0441\u0442\u044B\u043C \u0434\u043B\u044F JSON."_q),
					[=](QString password) {
						const auto defaultName = password.isEmpty()
							? u"molten_backup.json"_q
							: u"molten_backup.molten"_q;
						const auto path = QFileDialog::getSaveFileName(
							Core::App().getFileDialogParent(),
							LocalizedNow(u"Save Backup"_q, u"\u0421\u043E\u0445\u0440\u0430\u043D\u0438\u0442\u044C \u0431\u044D\u043A\u0430\u043F"_q),
							defaultName,
							u"MoltenBackup (*.molten *.json)"_q);
						if (path.isEmpty()) {
							return;
						}
						const auto res = Exd::MoltenBackup::ExportToFile(path, password);
						controller->showToast(res.ok
							? LocalizedNow(u"Backup exported"_q, u"\u0411\u044D\u043A\u0430\u043F \u0441\u043E\u0445\u0440\u0430\u043D\u0451\u043D"_q)
							: res.error);
					});
			},
			.keywords = { u"backup"_q, u"molten"_q, u"aes"_q, u"encrypt"_q },
		});
		builder.addButton({
			.id = u"exd/backup_restore_molten"_q,
			.title = Localized(
				u"Restore .molten / .json Backup"_q,
				u"\u0412\u043E\u0441\u0441\u0442\u0430\u043D\u043E\u0432\u0438\u0442\u044C \u0431\u044D\u043A\u0430\u043F .molten / .json"_q),
			.icon = M3Icon(&st::exdIconImport, kM3RoyalBlue),
			.onClick = [=] {
				const auto path = QFileDialog::getOpenFileName(
					Core::App().getFileDialogParent(),
					LocalizedNow(u"Select Backup"_q, u"\u0412\u044B\u0431\u0440\u0430\u0442\u044C \u0431\u044D\u043A\u0430\u043F"_q),
					QString(),
					u"MoltenBackup (*.molten *.json)"_q);
				if (path.isEmpty()) {
					return;
				}
				ShowMoltenPasswordBox(
					controller,
					Localized(
						u"Restore Backup"_q,
						u"\u0412\u043E\u0441\u0441\u0442\u0430\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u0435 \u0431\u044D\u043A\u0430\u043F\u0430"_q),
					Localized(
						u"Enter decryption password if the backup is encrypted, otherwise leave empty."_q,
						u"\u0412\u0432\u0435\u0434\u0438\u0442\u0435 \u043F\u0430\u0440\u043E\u043B\u044C \u0440\u0430\u0441\u0448\u0438\u0444\u0440\u043E\u0432\u043A\u0438 \u0434\u043B\u044F \u0437\u0430\u0448\u0438\u0444\u0440\u043E\u0432\u0430\u043D\u043D\u043E\u0433\u043E \u0431\u044D\u043A\u0430\u043F\u0430."_q),
					[=](QString password) {
						const auto res = Exd::MoltenBackup::ImportFromFile(path, password);
						controller->showToast(res.ok
							? (LocalizedNow(u"Restored keys: "_q, u"\u0412\u043E\u0441\u0441\u0442\u0430\u043D\u043E\u0432\u043B\u0435\u043D\u043E \u043A\u043B\u044E\u0447\u0435\u0439: "_q)
								+ QString::number(res.restoredKeys))
							: res.error);
					});
			},
			.keywords = { u"restore"_q, u"molten"_q, u"backup"_q },
		});
		builder.addButton({
			.id = u"exd/export"_q,
			.title = tr::lng_exd_export(),
			.icon = M3Icon(&st::exdIconExport, kM3Green),
			.onClick = [=] {
				FileDialog::GetWritePath(
					Core::App().getFileDialogParent(),
					tr::lng_exd_export(tr::now),
					u"JSON (*.json)"_q,
					u"moltengram-settings.json"_q,
					[=](QString &&path) {
						auto file = QFile(path);
						if (file.open(QIODevice::WriteOnly)) {
							file.write(Config().exportJson());
							controller->showToast(
								tr::lng_exd_exported(tr::now));
						}
					});
			},
		});
		builder.addButton({
			.id = u"exd/import"_q,
			.title = tr::lng_exd_import(),
			.icon = M3Icon(&st::exdIconImport, kM3SkyBlue),
			.onClick = [=] {
				FileDialog::GetOpenPath(
					Core::App().getFileDialogParent(),
					tr::lng_exd_import(tr::now),
					u"JSON (*.json)"_q,
					[=](FileDialog::OpenResult &&result) {
						auto data = result.remoteContent;
						if (data.isEmpty() && !result.paths.isEmpty()) {
							auto file = QFile(result.paths.front());
							if (file.open(QIODevice::ReadOnly)) {
								data = file.readAll();
							}
						}
						controller->showToast(Config().importJson(data)
							? tr::lng_exd_imported(tr::now)
							: tr::lng_exd_import_failed(tr::now));
					});
			},
		});
		builder.addButton({
			.id = u"exd/backup_import_external_json"_q,
			.title = Localized(
				u"Migrate from external JSON backup"_q,
				u"\u041C\u0438\u0433\u0440\u0430\u0446\u0438\u044F \u0438\u0437 \u0432\u043D\u0435\u0448\u043D\u0435\u0433\u043E JSON-\u0431\u044D\u043A\u0430\u043F\u0430"_q),
			.icon = M3Icon(&st::exdIconOther, kM3Cyan),
			.onClick = [=] {
				const auto path = QFileDialog::getOpenFileName(
					Core::App().getFileDialogParent(),
					LocalizedNow(u"External JSON Backup"_q, u"\u0412\u043D\u0435\u0448\u043D\u0438\u0439 JSON-\u0431\u044D\u043A\u0430\u043F"_q),
					QString(),
					u"JSON (*.json)"_q);
				if (path.isEmpty()) {
					return;
				}
				const auto res = Exd::MoltenBackup::ImportExteraBackup(path);
				controller->showToast(res.ok
					? (LocalizedNow(u"Migrated settings: "_q, u"\u041F\u0435\u0440\u0435\u043D\u0435\u0441\u0435\u043D\u043E \u043D\u0430\u0441\u0442\u0440\u043E\u0435\u043A: "_q)
						+ QString::number(res.restoredKeys))
					: res.error);
			},
			.keywords = { u"migrate"_q, u"json"_q, u"external"_q },
		});
		builder.addButton({
			.id = u"exd/backup_import_local_db"_q,
			.title = Localized(
				u"Import Local History DB (.db)"_q,
				u"\u0418\u043C\u043F\u043E\u0440\u0442 \u043B\u043E\u043A\u0430\u043B\u044C\u043D\u043E\u0439 \u0411\u0414 \u0438\u0441\u0442\u043E\u0440\u0438\u0438 (.db)"_q),
			.icon = M3Icon(&st::exdIconOther, kM3Amber),
			.onClick = [=] {
				const auto path = QFileDialog::getOpenFileName(
					Core::App().getFileDialogParent(),
					LocalizedNow(u"Local History Database"_q, u"\u0411\u0430\u0437\u0430 \u0438\u0441\u0442\u043E\u0440\u0438\u0438 SQLite"_q),
					QString(),
					u"SQLite Database (*.db *.sqlite)"_q);
				if (path.isEmpty()) {
					return;
				}
				const auto res = Exd::MoltenBackup::ImportAyuDatabase(path);
				controller->showToast(res.ok
					? LocalizedNow(
						u"Local history database imported. Restart client to apply."_q,
						u"\u0411\u0430\u0437\u0430 \u0438\u0441\u0442\u043E\u0440\u0438\u0438 \u0438\u043C\u043F\u043E\u0440\u0442\u0438\u0440\u043E\u0432\u0430\u043D\u0430. \u041F\u0435\u0440\u0435\u0437\u0430\u043F\u0443\u0441\u0442\u0438\u0442\u0435 \u043A\u043B\u0438\u0435\u043D\u0442."_q)
					: res.error);
			},
			.keywords = { u"database"_q, u"sqlite"_q, u"history"_q, u"import"_q },
		});
	});

	AddCardSection(builder, tr::lng_exd_presets(), [&] {
		builder.addButton({
			.id = u"exd/presets"_q,
			.title = tr::lng_exd_presets(),
			.icon = M3Icon(&st::exdIconAppearance, kM3Purple),
			.onClick = [=] { ShowPresetsBox(controller); },
			.keywords = { u"preset"_q, u"profile"_q },
		});
		builder.addButton({
			.id = u"exd/presets_save"_q,
			.title = tr::lng_exd_presets_save(),
			.icon = M3Icon(&st::exdIconExport, kM3Amber),
			.onClick = [=] { ShowPresetSaveBox(controller, nullptr); },
			.keywords = { u"preset"_q },
		});
	}, tr::lng_exd_presets_about());

	AddCardSection(
		builder,
		Localized(
			u"Experimental"_q,
			u"\u042D\u043A\u0441\u043F\u0435\u0440\u0438\u043C\u0435\u043D\u0442\u0430\u043B\u044C\u043D\u044B\u0435"_q),
		[&] {
			AddToggle(
				builder,
				u"local_premium"_q,
				tr::lng_exd_premium_limits(),
				{ u"premium"_q },
				tr::lng_exd_premium_limits_about(),
				true);
			AddToggle(
				builder,
				u"premium_no_ads"_q,
				tr::lng_exd_premium_no_ads(),
				{ u"premium"_q, u"ads"_q });
			AddToggle(
				builder,
				u"local_premium_emoji"_q,
				tr::lng_exd_premium_emoji(),
				{ u"premium"_q, u"emoji"_q },
				tr::lng_exd_premium_emoji_about(),
				true);
			builder.addButton({
				.id = u"exd/default_client"_q,
				.title = tr::lng_exd_default_client(),
				.icon = M3Icon(&st::menuIconLink, kM3SkyBlue),
				.onClick = [=] {
					Exd::AppIcon::MakeDefaultClient();
					controller->showToast(tr::lng_exd_default_client_done(tr::now));
				},
				.keywords = { u"default"_q, u"tg"_q, u"links"_q },
			});
		},
		tr::lng_exd_premium_about());

	AddCardSection(
		builder,
		// TODO(settings-integrator): lng_molten_danger_zone
		Localized(
			u"Danger Zone"_q,
			u"\u041E\u043F\u0430\u0441\u043D\u0430\u044F \u0437\u043E\u043D\u0430"_q),
		[&] {
			builder.addButton({
				.id = u"exd/reset"_q,
				.title = tr::lng_exd_reset(),
				.icon = M3Icon(&st::exdIconReset, kM3Coral),
				.onClick = [=] {
					controller->show(Ui::MakeConfirmBox({
						.text = tr::lng_exd_reset_sure(),
						.confirmed = [=](Fn<void()> close) {
							Config().reset();
							close();
						},
						.confirmText = tr::lng_exd_reset(),
						.confirmStyle = &st::attentionBoxButton,
					}));
				},
			});
		});
}

} // namespace Settings::ExdUi
