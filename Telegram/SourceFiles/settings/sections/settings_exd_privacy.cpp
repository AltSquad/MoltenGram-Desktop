#include "settings/sections/settings_exd_common.h"

#include "core/application.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "exd/exd_streamer.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "mainwindow.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/toast/toast.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_chat.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

#include <QtCore/QDataStream>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QLocale>
#include <QtCore/QTime>
#include <QtGui/QColor>
#include <QtWidgets/QFileDialog>

namespace Settings::ExdUi {
namespace {

constexpr auto kHistoryDbMagic = quint32(0x4D474844); // "MGHD"
constexpr auto kHistoryDbVersion = quint32(1);

// Config keys for Privacy & Local History (new keys documented in
// settings_keys_ui_privacy_ayu.md for settings-integrator).
inline const auto kKeyGhostRead = u"ghost_read"_q;
inline const auto kKeyGhostStories = u"ghost_stories"_q;
inline const auto kKeyGhostOnline = u"ghost_online"_q;
inline const auto kKeyGhostTyping = u"ghost_typing"_q;
inline const auto kKeyGhostOffline = u"ghost_offline"_q;
inline const auto kKeyGhostReadAfter = u"ayu_ghost_read_after"_q;
inline const auto kKeyGhostExcludedPeers = u"ghost_excluded_peers"_q;

inline const auto kKeyKeepDeleted = u"ayu_keep_deleted"_q;
inline const auto kKeyEditHistory = u"ayu_edit_history"_q;
inline const auto kKeySaveBots = u"ayu_save_bots"_q;
inline const auto kKeyBypassProtection = u"ayu_bypass_protection"_q;
inline const auto kKeySaveTtl = u"exd_save_ttl"_q;

inline const auto kKeyDeletedMark = u"deleted_mark"_q;
inline const auto kKeyTranslucentDeleted = u"translucent_deleted"_q;

inline const auto kKeyHidePhone = u"hide_phone"_q;
inline const auto kKeyHidePhoneMode = u"hide_phone_mode"_q;
inline const auto kKeyCaptureProtection = u"capture_protection"_q;

[[nodiscard]] QStringList ExcludedPeerList() {
	return Exd::String(kKeyGhostExcludedPeers).split(
		',',
		Qt::SkipEmptyParts);
}

[[nodiscard]] QString HistoryDbDirectory(
		not_null<Window::SessionController*> controller) {
	return cWorkingDir()
		+ u"tdata/exd_deleted/"_q
		+ QString::number(controller->session().userId().bare);
}

void ShowHistoryDbToast(
		not_null<Window::SessionController*> controller,
		const QString &text) {
	controller->showToast(text);
}

void RegisterPrivacySearch(
		const QString &controlId,
		const QString &enTitle,
		const QString &ruTitle,
		const QString &enSub,
		const QString &ruSub,
		const QString &keywords) {
	RegisterSearchEntry({
		.title = LocalizedNow(enTitle, ruTitle),
		.subtitle = LocalizedNow(enSub, ruSub),
		.keywords = keywords,
		.sectionId = ExdPrivacyId(),
		.controlId = controlId,
	});
}

void ShowExcludedChatsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Localized(
			u"Ghost Mode Exceptions"_q,
			u"Исключения режима невидимки"_q));
		const auto peers = ExcludedPeerList();
		const auto description = peers.isEmpty()
			? LocalizedNow(
				u"No excluded chats configured. You can exclude a chat from its context menu or by adding its numeric peer ID below."_q,
				u"Нет исключённых чатов. Вы можете исключить чат из его контекстного меню или добавить числовой ID ниже."_q)
			: LocalizedNow(
				u"Excluded peer IDs (%1): %2"_q.arg(peers.size()).arg(peers.join(u", "_q)),
				u"Исключённые чаты (%1): %2"_q.arg(peers.size()).arg(peers.join(u", "_q)));
		box->addRow(object_ptr<Ui::FlatLabel>(
			box,
			rpl::single(description),
			st::boxLabel));
		const auto field = box->addRow(object_ptr<Ui::InputField>(
			box,
			st::defaultInputField,
			Localized(u"Peer IDs (comma-separated)"_q, u"ID чатов (через запятую)"_q),
			Exd::String(kKeyGhostExcludedPeers)));
		box->setFocusCallback([=] {
			field->setFocusFast();
		});
		box->addButton(tr::lng_settings_save(), [=] {
			const auto parts = field->getLastText().split(
				',',
				Qt::SkipEmptyParts);
			auto cleaned = QStringList();
			for (const auto &part : parts) {
				bool ok = false;
				const auto id = part.trimmed().toULongLong(&ok);
				if (ok && id > 0) {
					const auto text = QString::number(id);
					if (!cleaned.contains(text)) {
						cleaned.push_back(text);
					}
				}
			}
			Config().setString(kKeyGhostExcludedPeers, cleaned.join(','));
			box->closeBox();
		});
		if (!peers.isEmpty()) {
			box->addLeftButton(
				Localized(u"Clear all"_q, u"Очистить всё"_q),
				[=] {
					Config().setString(kKeyGhostExcludedPeers, QString());
					box->closeBox();
				},
				st::attentionBoxButton);
		}
		box->addButton(tr::lng_cancel(), [=] {
			box->closeBox();
		});
	}));
}

void ExportHistoryDb(not_null<Window::SessionController*> controller) {
	const auto dirPath = HistoryDbDirectory(controller);
	const auto dir = QDir(dirPath);
	const auto files = dir.exists()
		? dir.entryInfoList({ u"*.bin"_q }, QDir::Files, QDir::Name)
		: QFileInfoList();
	if (files.isEmpty()) {
		ShowHistoryDbToast(
			controller,
			LocalizedNow(
				u"No saved local history files found."_q,
				u"Файлы локальной истории не найдены."_q));
		return;
	}
	const auto targetPath = QFileDialog::getSaveFileName(
		controller->widget().get(),
		LocalizedNow(
			u"Export Local History Database"_q,
			u"Экспорт базы локальной истории"_q),
		QDir::homePath() + u"/molten_history_backup.mghd"_q,
		u"MoltenGram History (*.mghd);;All Files (*)"_q);
	if (targetPath.isEmpty()) {
		return;
	}
	QFile out(targetPath);
	if (!out.open(QIODevice::WriteOnly)) {
		ShowHistoryDbToast(
			controller,
			LocalizedNow(
				u"Failed to write export file."_q,
				u"Не удалось записать файл экспорта."_q));
		return;
	}
	QDataStream stream(&out);
	stream.setVersion(QDataStream::Qt_5_15);
	stream << kHistoryDbMagic << kHistoryDbVersion << quint32(files.size());
	auto exported = 0;
	for (const auto &info : files) {
		QFile in(info.absoluteFilePath());
		if (!in.open(QIODevice::ReadOnly)) {
			continue;
		}
		const auto bytes = in.readAll();
		stream << info.fileName() << bytes;
		++exported;
	}
	out.close();
	ShowHistoryDbToast(
		controller,
		LocalizedNow(
			u"Exported %1 chat history file(s)."_q.arg(exported),
			u"Экспортировано файлов истории чатов: %1."_q.arg(exported)));
}

void ImportHistoryDb(not_null<Window::SessionController*> controller) {
	const auto sourcePath = QFileDialog::getOpenFileName(
		controller->widget().get(),
		LocalizedNow(
			u"Import Local History Database"_q,
			u"Импорт базы локальной истории"_q),
		QDir::homePath(),
		u"MoltenGram History (*.mghd);;All Files (*)"_q);
	if (sourcePath.isEmpty()) {
		return;
	}
	controller->show(Ui::MakeConfirmBox({
		.text = Localized(
			u"Import local history database? Existing entries with the same chat IDs will be replaced."_q,
			u"Импортировать базу локальной истории? Существующие записи для тех же чатов будут заменены."_q),
		.confirmed = [=](Fn<void()> close) {
			close();
			QFile in(sourcePath);
			if (!in.open(QIODevice::ReadOnly)) {
				ShowHistoryDbToast(
					controller,
					LocalizedNow(
						u"Failed to open backup file."_q,
						u"Не удалось открыть файл резервной копии."_q));
				return;
			}
			QDataStream stream(&in);
			stream.setVersion(QDataStream::Qt_5_15);
			quint32 magic = 0;
			quint32 version = 0;
			quint32 count = 0;
			stream >> magic >> version >> count;
			if (stream.status() != QDataStream::Ok
				|| magic != kHistoryDbMagic
				|| version != kHistoryDbVersion) {
				ShowHistoryDbToast(
					controller,
					LocalizedNow(
						u"Invalid or unsupported history backup file."_q,
						u"Неверный или неподдерживаемый файл истории."_q));
				return;
			}
			const auto dirPath = HistoryDbDirectory(controller);
			QDir().mkpath(dirPath);
			auto imported = 0;
			for (quint32 i = 0; i < count; ++i) {
				QString fileName;
				QByteArray bytes;
				stream >> fileName >> bytes;
				if (stream.status() != QDataStream::Ok) {
					break;
				}
				const auto safeName = QFileInfo(fileName).fileName();
				if (safeName.isEmpty() || !safeName.endsWith(u".bin"_q)) {
					continue;
				}
				QFile out(dirPath + '/' + safeName);
				if (out.open(QIODevice::WriteOnly)) {
					out.write(bytes);
					out.close();
					++imported;
				}
			}
			ShowHistoryDbToast(
				controller,
				LocalizedNow(
					u"Imported %1 chat history file(s). Restart to refresh cached views."_q.arg(imported),
					u"Импортировано файлов истории чатов: %1. Перезапустите клиент для обновления кэша."_q.arg(imported)));
		},
		.confirmText = Localized(u"Import"_q, u"Импортировать"_q),
	}));
}

void DisableAllHistorySaving() {
	auto &cfg = Config();
	cfg.setBool(kKeyKeepDeleted, false);
	cfg.setBool(kKeyEditHistory, false);
	cfg.setBool(kKeySaveBots, false);
	cfg.setBool(kKeySaveTtl, false);
}

void PaintDeletedPreview(QPainter &p, QRect frame) {
	const auto mark = Exd::Int(kKeyDeletedMark);
	const auto translucent = Exd::Bool(kKeyTranslucentDeleted);
	const auto markColor = st::msgInDateFg->c;

	const auto skip = st::exdPreviewSkip;
	const auto &font = st::msgDateFont;
	const auto padding = style::ConvertScale(12);
	const auto gap = style::ConvertScale(4);
	const auto time = QLocale().toString(
		QTime(12, 30),
		QLocale::ShortFormat);
	const auto label = tr::lng_exd_message_deleted(tr::now);
	const auto &icon = (mark == 3)
		? st::exdDeletedCrossIconEmoji.icon
		: (mark == 4)
		? st::exdDeletedEyeIconEmoji.icon
		: st::exdDeletedIconEmoji.icon;
	const auto markWidth = (mark == 1)
		? (font->width(label) + font->spacew)
		: (mark >= 2)
		? (icon.width() + gap)
		: 0;
	const auto meta = markWidth + font->width(time);
	const auto bars = int(frame.width() * 0.3);
	const auto width = std::min(
		frame.width() - skip * 2,
		padding + bars + style::ConvertScale(16) + meta + padding);
	const auto bubble = QRectF(
		frame.x() + skip,
		frame.y() + skip,
		width,
		st::exdPreviewBubble);

	p.save();
	if (translucent) {
		p.setOpacity(0.55);
	}
	p.setPen(Qt::NoPen);
	p.setBrush(st::msgInBg);
	p.drawRoundedRect(
		bubble,
		st::bubbleRadiusLarge,
		st::bubbleRadiusLarge);
	const auto vertical = style::ConvertScale(8);
	PaintTextBars(
		p,
		QRectF(
			bubble.x() + padding,
			bubble.y() + vertical,
			bars,
			bubble.height() - vertical * 2),
		st::msgInDateFg,
		1);
	auto right = int(bubble.right()) - padding;
	const auto baseline = int(bubble.bottom()) - vertical;
	p.setFont(font);
	p.setPen(st::msgInDateFg);
	right -= font->width(time);
	p.drawText(right, baseline, time);
	if (mark == 1) {
		right -= markWidth;
		p.setPen(markColor);
		p.drawText(right, baseline, label);
	} else if (mark >= 2) {
		right -= markWidth;
		icon.paint(
			p,
			right,
			baseline - font->ascent
				+ (font->ascent - icon.height()) / 2
				+ style::ConvertScale(1),
			frame.width(),
			markColor);
	}
	p.restore();
}

} // namespace

void AddStreamerRow(Builder::SectionBuilder &builder) {
	const auto controller = builder.controller();
	const auto &st = st::exdButtonWithSubtitle;
	const auto button = builder.addButton({
		.id = u"exd/streamer_mode"_q,
		.title = tr::lng_exd_streamer_mode(),
		.st = &st,
		.onClick = [=] {
			if (controller) {
				Exd::Streamer::ShowSettings(controller);
			}
		},
		.keywords = { u"streamer"_q, u"privacy"_q },
	});
	if (!button) {
		return;
	}
	const auto label = Ui::CreateChild<Ui::FlatLabel>(
		button,
		tr::lng_exd_streamer_mode_about(),
		st::exdSubtitle);
	label->setAttribute(Qt::WA_TransparentForMouseEvents);
	const auto toggle = Ui::CreateChild<Ui::AbstractButton>(button);
	const auto view = toggle->lifetime().make_state<Ui::ToggleView>(
		st.toggle,
		Exd::Streamer::Active(),
		[=] { toggle->update(); });
	const auto size = view->getSize();
	const auto skip = st::exdStreamerToggleSkip;
	toggle->resize(size.width() + 2 * skip, button->height());
	toggle->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(toggle);
		p.fillRect(
			QRect(
				0,
				(toggle->height() - st::exdStreamerSplit) / 2,
				st::lineWidth,
				st::exdStreamerSplit),
			st::windowBgRipple);
		view->paint(
			p,
			skip,
			(toggle->height() - size.height()) / 2,
			toggle->width());
	}, toggle->lifetime());
	toggle->setClickedCallback([=] {
		Config().setBool(u"streamer_mode"_q, !Exd::Streamer::Active());
	});
	Config().boolChanges(u"streamer_mode"_q) | rpl::on_next([=](bool value) {
		view->setChecked(value, anim::type::normal);
	}, toggle->lifetime());
	button->sizeValue() | rpl::on_next([=](QSize outer) {
		toggle->resize(toggle->width(), outer.height());
		toggle->moveToRight(st.padding.right() - skip, 0, outer.width());
		label->resizeToWidth(outer.width()
			- st.padding.left()
			- st.padding.right()
			- toggle->width());
		label->moveToLeft(
			st.padding.left(),
			st.padding.top() + st.height + st::exdSubtitleSkip);
		const auto extra = std::max(
			label->height() - st::exdSubtitle.style.font->height,
			0);
		auto padding = st.padding;
		padding.setBottom(padding.bottom() + extra);
		if (button->height() != padding.top() + st.height + padding.bottom()) {
			button->setPaddingOverride(padding);
		}
	}, toggle->lifetime());
}

void FillPrivacyPage(Builder::SectionBuilder &builder) {
	const auto controller = builder.controller();

	// Gap #69: No hidden master lock. Every Ghost, Local History, TTL,
	// Bypass, and Protection control is immediately visible and interactive.

	// --- Ghost Mode (Gap #70) ---
	AddCardSection(
		builder,
		Localized(u"Ghost Mode"_q, u"Режим невидимки"_q),
		[&] {
			AddToggle(
				builder,
				kKeyGhostRead,
				tr::lng_exd_ayu_ghost_read(),
				{ u"ghost"_q, u"read"_q, u"seen"_q, u"невидимка"_q },
				nullptr,
				false,
				&st::menuIconStealth,
				kM3Purple);
			AddToggle(
				builder,
				kKeyGhostStories,
				tr::lng_exd_ayu_ghost_stories(),
				{ u"ghost"_q, u"stories"_q, u"истории"_q });
			AddToggle(
				builder,
				kKeyGhostOnline,
				tr::lng_exd_ayu_ghost_online(),
				{ u"ghost"_q, u"online"_q, u"онлайн"_q });
			AddToggle(
				builder,
				kKeyGhostTyping,
				tr::lng_exd_ayu_ghost_typing(),
				{ u"ghost"_q, u"typing"_q, u"печать"_q });
			AddToggle(
				builder,
				kKeyGhostOffline,
				tr::lng_exd_ayu_ghost_offline(),
				{ u"ghost"_q, u"offline"_q, u"офлайн"_q });
			AddToggle(
				builder,
				kKeyGhostReadAfter,
				Localized(
					u"Mark as read after action"_q,
					u"Помечать прочитанным после действия"_q),
				{ u"ghost"_q, u"read after"_q, u"reply"_q, u"реакция"_q },
				Localized(
					u"Send read receipt when you reply or react in a chat."_q,
					u"Отправлять статус прочтения при ответе или реакции в чате."_q));
			const auto excludedLabel = Config().stringChanges(
				kKeyGhostExcludedPeers
			) | rpl::map([](const QString &value) {
				const auto count = value.split(',', Qt::SkipEmptyParts).size();
				return (count > 0)
					? QString::number(count)
					: LocalizedNow(u"None"_q, u"Нет"_q);
			});
			builder.addButton({
				.id = u"exd/ghost_excluded_peers"_q,
				.title = Localized(
					u"Excluded chats"_q,
					u"Исключённые чаты"_q),
				.st = &st::settingsButtonNoIcon,
				.label = excludedLabel,
				.onClick = [=] {
					if (controller) {
						ShowExcludedChatsBox(controller);
					}
				},
				.keywords = { u"ghost"_q, u"excluded"_q, u"exceptions"_q, u"исключения"_q },
			});
		},
		tr::lng_exd_ayu_ghost_about());

	// --- Deleted & Edits History (Gap #71) ---
	AddCardSection(
		builder,
		tr::lng_molten_ghost_history_section(),
		[&] {
			AddToggle(
				builder,
				kKeyKeepDeleted,
				Localized(
					u"Save deleted messages"_q,
					u"Сохранять удалённые сообщения"_q),
				{ u"deleted"_q, u"history"_q, u"save"_q, u"удалённые"_q },
				nullptr,
				false,
				&st::menuIconDelete,
				kM3Coral);
			AddToggle(
				builder,
				kKeyEditHistory,
				tr::lng_exd_ayu_edit_history(),
				{ u"edit"_q, u"history"_q, u"правки"_q },
				nullptr,
				false,
				&st::menuIconEdit,
				kM3SkyBlue);
			AddToggle(
				builder,
				kKeySaveBots,
				tr::lng_exd_ayu_save_bots(),
				{ u"bot"_q, u"history"_q, u"боты"_q });
			AddToggle(
				builder,
				kKeyBypassProtection,
				tr::lng_exd_ayu_bypass_protection(),
				{ u"protected"_q, u"copy"_q, u"forward"_q, u"защита"_q });
			AddToggle(
				builder,
				kKeySaveTtl,
				tr::lng_exd_save_ttl(),
				{ u"ttl"_q, u"view once"_q, u"self-destruct"_q, u"таймер"_q },
				tr::lng_exd_save_ttl_about());
		},
		tr::lng_exd_ayu_about());

	// --- Deleted Mark Appearance (Gap #73) ---
	AddCardSection(
		builder,
		Localized(
			u"Deleted Message Mark"_q,
			u"Метка удалённых сообщений"_q),
		[&] {
			AddLivePreview(
				builder,
				[] { return st::exdPreviewBubble + st::exdPreviewSkip * 2; },
				[](QPainter &p, QRect frame) {
					PaintDeletedPreview(p, frame);
				},
				{
					kKeyDeletedMark,
					kKeyTranslucentDeleted,
				});
			AddChoice(
				builder,
				kKeyDeletedMark,
				tr::lng_exd_deleted_mark,
				{
					&tr::lng_exd_deleted_mark_none,
					&tr::lng_exd_deleted_mark_text,
					&tr::lng_exd_deleted_mark_trash,
					&tr::lng_exd_deleted_mark_cross,
					&tr::lng_exd_deleted_mark_eye,
				},
				{ u"deleted"_q, u"mark"_q, u"метка"_q },
				[](QPainter &p, QRect rect, int mark) {
					const auto &font = st::msgDateFont;
					const auto color = st::msgInDateFg->c;
					if (mark == 1) {
						const auto label = tr::lng_exd_message_deleted(tr::now);
						p.setFont(font);
						p.setPen(color);
						p.drawText(
							rect.x() + rect.width() - font->width(label),
							rect.y()
								+ (rect.height() + font->ascent - font->descent) / 2,
							label);
					} else if (mark >= 2) {
						const auto &icon = (mark == 3)
							? st::exdDeletedCrossIconEmoji.icon
							: (mark == 4)
							? st::exdDeletedEyeIconEmoji.icon
							: st::exdDeletedIconEmoji.icon;
						icon.paint(
							p,
							rect.x() + rect.width() - icon.width(),
							rect.y() + (rect.height() - icon.height()) / 2,
							rect.width(),
							color);
					}
				});
			AddToggle(
				builder,
				kKeyTranslucentDeleted,
				tr::lng_exd_translucent_deleted(),
				{ u"translucent"_q, u"opacity"_q, u"прозрачность"_q });
		});

	// --- Activity & Protection (Gap #74) ---
	AddCardSection(
		builder,
		Localized(
			u"Activity & Protection"_q,
			u"Активность и защита"_q),
		[&] {
			AddStreamerRow(builder);
			AddToggle(
				builder,
				kKeyHidePhone,
				tr::lng_exd_hide_phone(),
				{ u"phone"_q, u"number"_q, u"телефон"_q });
			AddChoice(
				builder,
				kKeyHidePhoneMode,
				tr::lng_exd_hide_phone_mode,
				{
					&tr::lng_exd_hide_phone_blur,
					&tr::lng_exd_hide_phone_unknown,
				});
			AddToggle(
				builder,
				kKeyCaptureProtection,
				tr::lng_exd_capture_protection(),
				{ u"screenshot"_q, u"capture"_q, u"скриншот"_q });
		},
		tr::lng_exd_capture_protection_about());

	// --- Anonymity (Gap #76) ---
	AddCardSection(
		builder,
		Localized(u"Anonymity"_q, u"Анонимность"_q),
		[&] {
			builder.addSectionButton({
				.title = tr::lng_molten_tor(),
				.targetSection = ExdTorId(),
				.icon = M3Icon(&st::menuIconNetwork, kM3Purple),
			});
			builder.addSectionButton({
				.title = tr::lng_molten_device_spoof(),
				.targetSection = ExdDeviceSpoofId(),
				.icon = M3Icon(&st::menuIconDevices, kM3RoyalBlue),
			});
		});

	// --- Database Management (Gap #76) ---
	AddCardSection(
		builder,
		Localized(
			u"Local History Database"_q,
			u"База локальной истории"_q),
		[&] {
			builder.addButton({
				.id = u"exd/history_db_export"_q,
				.title = Localized(
					u"Export history database"_q,
					u"Экспортировать базу истории"_q),
				.st = &st::settingsButton,
				.icon = M3Icon(&st::menuIconExport, kM3SkyBlue),
				.onClick = [=] {
					if (controller) {
						ExportHistoryDb(controller);
					}
				},
				.keywords = { u"export"_q, u"database"_q, u"backup"_q, u"экспорт"_q },
			});
			builder.addButton({
				.id = u"exd/history_db_import"_q,
				.title = Localized(
					u"Import history database"_q,
					u"Импортировать базу истории"_q),
				.st = &st::settingsButton,
				.icon = M3Icon(&st::menuIconImportTheme, kM3Green),
				.onClick = [=] {
					if (controller) {
						ImportHistoryDb(controller);
					}
				},
				.keywords = { u"import"_q, u"database"_q, u"restore"_q, u"импорт"_q },
			});
			builder.addButton({
				.id = u"exd/ayu_clear_deleted"_q,
				.title = tr::lng_exd_ayu_clear_deleted(),
				.st = &st::settingsAttentionButton,
				.icon = M3Icon(&st::menuIconDeleteAttention, kM3Crimson),
				.onClick = [=] {
					if (!controller) {
						return;
					}
					controller->show(Ui::MakeConfirmBox({
						.text = tr::lng_exd_ayu_clear_deleted_sure(),
						.confirmed = [=](Fn<void()> close) {
							controller->session().data().exdClearAllDeleted();
							close();
						},
						.confirmText = tr::lng_exd_ayu_clear_deleted_button(),
						.confirmStyle = &st::attentionBoxButton,
					}));
				},
				.keywords = { u"clear"_q, u"deleted"_q, u"очистить"_q },
			});
			builder.addButton({
				.id = u"exd/history_disable_all"_q,
				.title = Localized(
					u"Disable all history saving"_q,
					u"Отключить всё сохранение истории"_q),
				.st = &st::settingsAttentionButton,
				.icon = M3Icon(&st::menuIconBlockAttention, kM3Crimson),
				.onClick = [=] {
					if (!controller) {
						return;
					}
					controller->show(Ui::MakeConfirmBox({
						.text = Localized(
							u"Turn off all deleted message, edit history, TTL, and media saving toggles?"_q,
							u"Отключить все переключатели сохранения удалённых сообщений, правок, TTL и медиа?"_q),
						.confirmed = [=](Fn<void()> close) {
							DisableAllHistorySaving();
							close();
							ShowHistoryDbToast(
								controller,
								LocalizedNow(
									u"All history saving options disabled."_q,
									u"Все параметры сохранения истории отключены."_q));
						},
						.confirmText = Localized(u"Disable"_q, u"Отключить"_q),
						.confirmStyle = &st::attentionBoxButton,
					}));
				},
				.keywords = { u"disable"_q, u"history"_q, u"off"_q, u"отключить"_q },
			});
		});

	// --- Unified Search Registry Entries ---
	RegisterPrivacySearch(
		u"exd/ghost_read"_q,
		u"Ghost Mode"_q,
		u"\u0420\u0435\u0436\u0438\u043C \u043D\u0435\u0432\u0438\u0434\u0438\u043C\u043A\u0438"_q,
		u"Hide read receipts, stories, online and typing status"_q,
		u"\u0421\u043A\u0440\u044B\u0442\u044C \u043F\u0440\u043E\u0447\u0442\u0435\u043D\u0438\u0435, \u043F\u0440\u043E\u0441\u043C\u043E\u0442\u0440 \u0438\u0441\u0442\u043E\u0440\u0438\u0439, \u043E\u043D\u043B\u0430\u0439\u043D \u0438 \u043D\u0430\u0431\u043E\u0440 \u0442\u0435\u043A\u0441\u0442\u0430"_q,
		u"ghost read stories online typing offline"_q);
	RegisterPrivacySearch(
		u"exd/ayu_keep_deleted"_q,
		u"Deleted & Edits History"_q,
		u"\u0418\u0441\u0442\u043E\u0440\u0438\u044F \u0443\u0434\u0430\u043B\u0451\u043D\u043D\u044B\u0445 \u0438 \u043F\u0440\u0430\u0432\u043E\u043A"_q,
		u"Keep deleted messages, edits, bots, bypass protection, and TTL"_q,
		u"\u0421\u043E\u0445\u0440\u0430\u043D\u0435\u043D\u0438\u0435 \u0443\u0434\u0430\u043B\u0451\u043D\u043D\u044B\u0445, \u043F\u0440\u0430\u0432\u043E\u043A, \u0431\u043E\u0442\u043E\u0432, \u043E\u0431\u0445\u043E\u0434 \u0437\u0430\u0449\u0438\u0442\u044B \u0438 TTL"_q,
		u"deleted edits bots protection ttl"_q);
	RegisterPrivacySearch(
		u"exd/deleted_mark"_q,
		u"Deleted Message Mark"_q,
		u"\u041C\u0435\u0442\u043A\u0430 \u0443\u0434\u0430\u043B\u0451\u043D\u043D\u044B\u0445 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0439"_q,
		u"Customize deleted message indicator and opacity"_q,
		u"\u041D\u0430\u0441\u0442\u0440\u043E\u0438\u0442\u044C \u043C\u0435\u0442\u043A\u0443 \u0438 \u043F\u0440\u043E\u0437\u0440\u0430\u0447\u043D\u043E\u0441\u0442\u044C \u0443\u0434\u0430\u043B\u0451\u043D\u043D\u043E\u0433\u043E \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F"_q,
		u"deleted mark translucent opacity"_q);
	RegisterPrivacySearch(
		u"exd/hide_phone"_q,
		u"Streamer Mode & Protection"_q,
		u"\u0420\u0435\u0436\u0438\u043C \u0441\u0442\u0440\u0438\u043C\u0435\u0440\u0430 \u0438 \u0437\u0430\u0449\u0438\u0442\u0430"_q,
		u"Hide phone number, streamer mode, screenshot protection"_q,
		u"\u0421\u043A\u0440\u044B\u0442\u044C \u043D\u043E\u043C\u0435\u0440, \u0440\u0435\u0436\u0438\u043C \u0441\u0442\u0440\u0438\u043C\u0435\u0440\u0430, \u0437\u0430\u0449\u0438\u0442\u0430 \u0441\u043D\u0438\u043C\u043A\u043E\u0432"_q,
		u"hide phone streamer capture screenshot protection"_q);
	RegisterPrivacySearch(
		u"exd/history_db_export"_q,
		u"Local History Database"_q,
		u"\u0411\u0430\u0437\u0430 \u043B\u043E\u043A\u0430\u043B\u044C\u043D\u043E\u0439 \u0438\u0441\u0442\u043E\u0440\u0438\u0438"_q,
		u"Export, import, clear deleted, or disable all history saving"_q,
		u"\u042D\u043A\u0441\u043F\u043E\u0440\u0442, \u0438\u043C\u043F\u043E\u0440\u0442, \u043E\u0447\u0438\u0441\u0442\u043A\u0430 \u0438 \u043E\u0442\u043A\u043B\u044E\u0447\u0435\u043D\u0438\u0435 \u0441\u043E\u0445\u0440\u0430\u043D\u0435\u043D\u0438\u044F \u0438\u0441\u0442\u043E\u0440\u0438\u0438"_q,
		u"export import database clear disable history"_q);
}

} // namespace Settings::ExdUi
