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
inline const auto kKeyAskBeforeStory = u"ask_before_opening_story"_q;
inline const auto kKeyGhostExcludedPeers = u"ghost_excluded_peers"_q;

inline const auto kKeyKeepDeleted = u"ayu_keep_deleted"_q;
inline const auto kKeyEditHistory = u"ayu_edit_history"_q;
inline const auto kKeySaveBots = u"ayu_save_bots"_q;
inline const auto kKeyBypassProtection = u"ayu_bypass_protection"_q;
inline const auto kKeySaveTtl = u"exd_save_ttl"_q;

inline const auto kKeySaveDeletedPrivate = u"ayu_save_deleted_private"_q;
inline const auto kKeySaveDeletedGroups = u"ayu_save_deleted_groups"_q;
inline const auto kKeySaveDeletedChannels = u"ayu_save_deleted_channels"_q;

inline const auto kKeySaveEditsPrivate = u"ayu_save_edits_private"_q;
inline const auto kKeySaveEditsGroups = u"ayu_save_edits_groups"_q;
inline const auto kKeySaveEditsChannels = u"ayu_save_edits_channels"_q;

inline const auto kKeyExceptionsMode = u"ayu_exceptions_mode"_q;
inline const auto kKeySaveInArchived = u"save_in_archived"_q;

inline const auto kKeySaveMedia = u"message_saving_save_media"_q;
inline const auto kKeySaveMediaPrivate = u"message_saving_media_private"_q;
inline const auto kKeySaveMediaGroups = u"message_saving_media_groups"_q;
inline const auto kKeySaveMediaChannels = u"message_saving_media_channels"_q;
inline const auto kKeySaveMediaBots = u"message_saving_media_bots"_q;
inline const auto kKeySaveMediaStories = u"message_saving_media_stories"_q;

inline const auto kKeyDeletedMark = u"deleted_mark"_q;
inline const auto kKeyTranslucentDeleted = u"translucent_deleted"_q;
inline const auto kKeyDeletedMarkColor = u"deleted_mark_color"_q;

inline const auto kKeySaveLocalLastSeen = u"save_local_last_seen"_q;
inline const auto kKeySaveReadDate = u"save_read_date"_q;
inline const auto kKeyHidePhone = u"hide_phone"_q;
inline const auto kKeyHidePhoneMode = u"hide_phone_mode"_q;
inline const auto kKeyCaptureProtection = u"capture_protection"_q;
inline const auto kKeyPasteGuard = u"exd_paste_guard"_q;
inline const auto kKeyKeywordRadar = u"exd_keyword_radar"_q;

inline const auto kKeyBotPrivacyEnabled = u"bot_privacy_enabled"_q;
inline const auto kKeyBotPrivacyAlwaysAsk = u"bot_privacy_always_ask"_q;
inline const auto kKeyBotPrivacyUserId = u"bot_privacy_user_id"_q;

[[nodiscard]] QColor ResolveDeletedMarkColor(const QString &hex) {
	if (!hex.trimmed().isEmpty()) {
		const auto parsed = QColor(hex.trimmed());
		if (parsed.isValid()) {
			return parsed;
		}
	}
	return st::msgInDateFg->c;
}

[[nodiscard]] QString DeletedMarkColorLabel(const QString &hex) {
	const auto trimmed = hex.trimmed();
	if (trimmed.isEmpty()) {
		return LocalizedNow(u"Theme default"_q, u"По умолчанию"_q);
	}
	const auto parsed = QColor(trimmed);
	return parsed.isValid()
		? parsed.name(QColor::HexRgb).toUpper()
		: LocalizedNow(u"Theme default"_q, u"По умолчанию"_q);
}

[[nodiscard]] QString ExceptionModeLabel(int mode) {
	return (mode == 1)
		? LocalizedNow(u"Whitelist"_q, u"Белый список"_q)
		: LocalizedNow(u"Blacklist"_q, u"Чёрный список"_q);
}

[[nodiscard]] QStringList ExcludedPeerList() {
	return Exd::String(kKeyGhostExcludedPeers).split(
		',',
		Qt::SkipEmptyParts);
}

[[nodiscard]] QString BotPrivacyAccountLabel(const QString &rawUserId) {
	const auto trimmed = rawUserId.trimmed();
	if (trimmed.isEmpty() || trimmed == u"0"_q) {
		return LocalizedNow(
			u"Current account"_q,
			u"Текущий аккаунт"_q);
	}
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (!account || !account->sessionExists()) {
			continue;
		}
		const auto user = account->session().user();
		const auto idText = QString::number(user->id.value);
		if (idText == trimmed) {
			const auto name = user->name().trimmed();
			return name.isEmpty()
				? (u"ID "_q + idText)
				: (name + u" ("_q + idText + u")"_q);
		}
	}
	return u"ID "_q + trimmed;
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

void ShowExceptionModeBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Localized(
			u"Exception Mode"_q,
			u"Режим исключений"_q));
		const auto group = std::make_shared<Ui::RadiobuttonGroup>(
			Exd::Int(kKeyExceptionsMode) == 1 ? 1 : 0);
		box->addRow(object_ptr<Ui::Radiobutton>(
			box,
			group,
			0,
			LocalizedNow(
				u"Blacklist (save all except selected)"_q,
				u"Чёрный список (сохранять все, кроме выбранных)"_q),
			st::defaultBoxCheckbox));
		box->addRow(object_ptr<Ui::Radiobutton>(
			box,
			group,
			1,
			LocalizedNow(
				u"Whitelist (save only selected)"_q,
				u"Белый список (сохранять только выбранные)"_q),
			st::defaultBoxCheckbox));
		box->addButton(tr::lng_settings_save(), [=] {
			Config().setInt(kKeyExceptionsMode, group->current());
			box->closeBox();
		});
		box->addButton(tr::lng_cancel(), [=] {
			box->closeBox();
		});
	}));
}

void ShowDeletedMarkColorBox(
		not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Localized(
			u"Deleted Mark Color"_q,
			u"Цвет метки удаления"_q));
		const auto field = box->addRow(object_ptr<Ui::InputField>(
			box,
			st::defaultInputField,
			Localized(
				u"Hex color (e.g. #E53935)"_q,
				u"HEX-цвет (например #E53935)"_q),
			Exd::String(kKeyDeletedMarkColor)));

		struct Swatch {
			const char *nameEn;
			const char *nameRu;
			const char *hex;
		};
		static constexpr Swatch kSwatches[] = {
			{ "Crimson", "Малиновый", "#E53935" },
			{ "Coral", "Коралловый", "#F4511E" },
			{ "Amber", "Янтарный", "#FB8C00" },
			{ "Purple", "Фиолетовый", "#8E24AA" },
			{ "Indigo", "Индиго", "#3949AB" },
			{ "Teal", "Бирюзовый", "#00897B" },
			{ "Slate", "Серый", "#607D8B" },
		};

		const auto container = box->verticalLayout();
		for (const auto &swatch : kSwatches) {
			const auto hex = QString::fromLatin1(swatch.hex);
			const auto color = QColor(hex);
			const auto row = container->add(object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(
					LocalizedNow(
						QString::fromUtf8(swatch.nameEn),
						QString::fromUtf8(swatch.nameRu))
					+ u"  "_q
					+ hex),
				st::settingsButtonNoIcon));
			const auto swatchSize = style::ConvertScale(18);
			row->paintRequest() | rpl::on_next([=] {
				auto p = QPainter(row);
				p.setRenderHint(QPainter::Antialiasing);
				p.setPen(Qt::NoPen);
				p.setBrush(color);
				const auto r = QRect(
					row->width() - style::ConvertScale(20) - swatchSize,
					(row->height() - swatchSize) / 2,
					swatchSize,
					swatchSize);
				p.drawEllipse(r);
			}, row->lifetime());
			row->setClickedCallback([=] {
				field->setText(hex);
			});
		}

		box->addLeftButton(
			Localized(u"Reset"_q, u"Сбросить"_q),
			[=] {
				Config().setString(kKeyDeletedMarkColor, QString());
				box->closeBox();
			});
		box->addButton(tr::lng_settings_save(), [=] {
			const auto raw = field->getLastText().trimmed();
			if (raw.isEmpty()) {
				Config().setString(kKeyDeletedMarkColor, QString());
				box->closeBox();
				return;
			}
			const auto normalized = raw.startsWith('#') ? raw : (u"#"_q + raw);
			const auto parsed = QColor(normalized);
			if (!parsed.isValid()) {
				field->showError();
				return;
			}
			Config().setString(
				kKeyDeletedMarkColor,
				parsed.name(QColor::HexRgb).toUpper());
			box->closeBox();
		});
		box->addButton(tr::lng_cancel(), [=] {
			box->closeBox();
		});
	}));
}

void ShowBotPrivacyAccountBox(
		not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Localized(
			u"Bot Privacy Account"_q,
			u"Аккаунт для открытия ботов"_q));
		const auto currentRaw = Exd::String(kKeyBotPrivacyUserId).trimmed();
		auto ids = std::vector<QString>();
		ids.push_back(QString());
		auto selectedIndex = 0;

		for (const auto &[index, account] : Core::App().domain().accounts()) {
			if (!account || !account->sessionExists()) {
				continue;
			}
			const auto user = account->session().user();
			const auto idText = QString::number(user->id.value);
			if (idText == currentRaw) {
				selectedIndex = int(ids.size());
			}
			ids.push_back(idText);
		}

		const auto group = std::make_shared<Ui::RadiobuttonGroup>(selectedIndex);
		for (auto i = 0; i < int(ids.size()); ++i) {
			box->addRow(object_ptr<Ui::Radiobutton>(
				box,
				group,
				i,
				BotPrivacyAccountLabel(ids[i]),
				st::defaultBoxCheckbox));
		}

		box->addButton(tr::lng_settings_save(), [=] {
			const auto idx = group->current();
			const auto value = (idx >= 0 && idx < int(ids.size()))
				? ids[idx]
				: QString();
			Config().setString(kKeyBotPrivacyUserId, value);
			box->closeBox();
		});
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
	cfg.setBool(kKeySaveDeletedPrivate, false);
	cfg.setBool(kKeySaveDeletedGroups, false);
	cfg.setBool(kKeySaveDeletedChannels, false);
	cfg.setBool(kKeySaveEditsPrivate, false);
	cfg.setBool(kKeySaveEditsGroups, false);
	cfg.setBool(kKeySaveEditsChannels, false);
	cfg.setBool(kKeySaveInArchived, false);
	cfg.setBool(kKeySaveMedia, false);
	cfg.setBool(kKeySaveMediaPrivate, false);
	cfg.setBool(kKeySaveMediaGroups, false);
	cfg.setBool(kKeySaveMediaChannels, false);
	cfg.setBool(kKeySaveMediaBots, false);
	cfg.setBool(kKeySaveMediaStories, false);
}

void PaintDeletedPreview(QPainter &p, QRect frame) {
	const auto mark = Exd::Int(kKeyDeletedMark);
	const auto translucent = Exd::Bool(kKeyTranslucentDeleted);
	const auto markColor = ResolveDeletedMarkColor(
		Exd::String(kKeyDeletedMarkColor));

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
			AddToggle(
				builder,
				kKeyAskBeforeStory,
				Localized(
					u"Ask before opening story"_q,
					u"Спрашивать перед открытием истории"_q),
				{ u"story"_q, u"confirm"_q, u"ask"_q, u"история"_q, u"подтверждение"_q },
				Localized(
					u"Show a confirmation prompt before viewing stories to avoid accidental views."_q,
					u"Показывать подтверждение перед просмотром историй, чтобы избежать случайного открытия."_q));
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
				kKeySaveInArchived,
				Localized(
					u"Save in archived chats"_q,
					u"Сохранять в архивных чатах"_q),
				{ u"archive"_q, u"history"_q, u"архив"_q });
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
			builder.addButton({
				.id = u"exd/ayu_exceptions_mode"_q,
				.title = Localized(
					u"Exception mode"_q,
					u"Режим исключений"_q),
				.st = &st::settingsButtonNoIcon,
				.label = Config().intChanges(kKeyExceptionsMode)
					| rpl::map([](int mode) { return ExceptionModeLabel(mode); }),
				.onClick = [=] {
					if (controller) {
						ShowExceptionModeBox(controller);
					}
				},
				.keywords = { u"whitelist"_q, u"blacklist"_q, u"exceptions"_q, u"список"_q },
			});
		},
		tr::lng_exd_ayu_about());

	// --- Per-Chat-Type History Rules (Gap #71) ---
	AddCardSection(
		builder,
		Localized(
			u"Deleted Messages by Chat Type"_q,
			u"Удалённые по типам чатов"_q),
		[&] {
			AddToggle(
				builder,
				kKeySaveDeletedPrivate,
				Localized(u"Private chats"_q, u"Личные чаты"_q),
				{ u"deleted"_q, u"private"_q, u"личные"_q });
			AddToggle(
				builder,
				kKeySaveDeletedGroups,
				Localized(u"Groups"_q, u"Группы"_q),
				{ u"deleted"_q, u"groups"_q, u"группы"_q });
			AddToggle(
				builder,
				kKeySaveDeletedChannels,
				Localized(u"Channels"_q, u"Каналы"_q),
				{ u"deleted"_q, u"channels"_q, u"каналы"_q });
		});

	AddCardSection(
		builder,
		Localized(
			u"Edit History by Chat Type"_q,
			u"История правок по типам чатов"_q),
		[&] {
			AddToggle(
				builder,
				kKeySaveEditsPrivate,
				Localized(u"Private chats"_q, u"Личные чаты"_q),
				{ u"edit"_q, u"private"_q, u"личные"_q });
			AddToggle(
				builder,
				kKeySaveEditsGroups,
				Localized(u"Groups"_q, u"Группы"_q),
				{ u"edit"_q, u"groups"_q, u"группы"_q });
			AddToggle(
				builder,
				kKeySaveEditsChannels,
				Localized(u"Channels"_q, u"Каналы"_q),
				{ u"edit"_q, u"channels"_q, u"каналы"_q });
		});

	// --- Save Media Matrix (Gap #72) ---
	AddCardSection(
		builder,
		Localized(
			u"Save Media Matrix"_q,
			u"Сохранение медиа"_q),
		[&] {
			AddToggle(
				builder,
				kKeySaveMedia,
				Localized(
					u"Save deleted media locally"_q,
					u"Сохранять удалённые медиа локально"_q),
				{ u"media"_q, u"save"_q, u"медиа"_q },
				Localized(
					u"Keep attachments from deleted and expiring messages on disk."_q,
					u"Сохранять вложения из удалённых и исчезающих сообщений на диске."_q),
				false,
				&st::menuIconPhoto,
				kM3Cyan);
			AddToggle(
				builder,
				kKeySaveMediaPrivate,
				Localized(u"Private chats"_q, u"Личные чаты"_q),
				{ u"media"_q, u"private"_q });
			AddToggle(
				builder,
				kKeySaveMediaGroups,
				Localized(u"Groups"_q, u"Группы"_q),
				{ u"media"_q, u"groups"_q });
			AddToggle(
				builder,
				kKeySaveMediaChannels,
				Localized(u"Channels"_q, u"Каналы"_q),
				{ u"media"_q, u"channels"_q });
			AddToggle(
				builder,
				kKeySaveMediaBots,
				Localized(u"Bots"_q, u"Боты"_q),
				{ u"media"_q, u"bots"_q });
			AddToggle(
				builder,
				kKeySaveMediaStories,
				Localized(u"Stories & TTL"_q, u"Истории и таймер"_q),
				{ u"media"_q, u"stories"_q, u"ttl"_q });
		});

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
					kKeyDeletedMarkColor,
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
					const auto color = ResolveDeletedMarkColor(
						Exd::String(kKeyDeletedMarkColor));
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
			builder.addButton({
				.id = u"exd/deleted_mark_color"_q,
				.title = Localized(
					u"Deleted mark color"_q,
					u"Цвет метки удаления"_q),
				.st = &st::settingsButtonNoIcon,
				.label = Config().stringChanges(kKeyDeletedMarkColor)
					| rpl::map([](const QString &hex) {
						return DeletedMarkColorLabel(hex);
					}),
				.onClick = [=] {
					if (controller) {
						ShowDeletedMarkColorBox(controller);
					}
				},
				.keywords = { u"color"_q, u"deleted"_q, u"mark"_q, u"hex"_q, u"цвет"_q },
			});
		});

	// --- Activity & Protection (Gap #74) ---
	AddCardSection(
		builder,
		Localized(
			u"Activity & Protection"_q,
			u"Активность и защита"_q),
		[&] {
			AddToggle(
				builder,
				kKeySaveLocalLastSeen,
				Localized(
					u"Save local last seen"_q,
					u"Сохранять локальное время визита"_q),
				{ u"last seen"_q, u"activity"_q, u"онлайн"_q, u"визит"_q },
				Localized(
					u"Cache users' last seen timestamps locally when hidden later."_q,
					u"Сохранять время последнего визита локально."_q));
			AddToggle(
				builder,
				kKeySaveReadDate,
				Localized(
					u"Save message read dates"_q,
					u"Сохранять даты прочтения сообщений"_q),
				{ u"read date"_q, u"seen"_q, u"прочтение"_q },
				Localized(
					u"Keep known read timestamps for outgoing messages locally."_q,
					u"Сохранять время прочтения исходящих сообщений локально."_q));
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
			AddToggle(
				builder,
				kKeyPasteGuard,
				Localized(
					u"Paste guard"_q,
					u"Защита вставки"_q),
				{ u"paste"_q, u"clipboard"_q, u"guard"_q, u"буфер"_q },
				Localized(
					u"Warn before pasting sensitive content such as tokens or keys."_q,
					u"Предупреждать перед вставкой конфиденциальных данных."_q));
			AddToggle(
				builder,
				kKeyKeywordRadar,
				Localized(
					u"Keyword radar"_q,
					u"Радар ключевых слов"_q),
				{ u"radar"_q, u"keyword"_q, u"alert"_q, u"радар"_q },
				Localized(
					u"Highlight or alert on configured watched keywords in chats."_q,
					u"Отслеживать указанные ключевые слова в чатах."_q));
		},
		tr::lng_exd_capture_protection_about());

	// --- Bot Privacy Router (Gap #75) ---
	AddCardSection(
		builder,
		Localized(
			u"Bot Privacy Router"_q,
			u"Маршрутизация ботов"_q),
		[&] {
			AddToggle(
				builder,
				kKeyBotPrivacyEnabled,
				Localized(
					u"Enable bot privacy routing"_q,
					u"Включить маршрутизацию ботов"_q),
				{ u"bot"_q, u"privacy"_q, u"router"_q, u"боты"_q },
				Localized(
					u"Route bot links and mini apps through a dedicated account."_q,
					u"Открывать ссылки на ботов и мини-приложения через отдельный аккаунт."_q),
				false,
				&st::menuIconBot,
				kM3RoyalBlue);
			AddToggle(
				builder,
				kKeyBotPrivacyAlwaysAsk,
				Localized(
					u"Always ask which account to use"_q,
					u"Всегда спрашивать выбор аккаунта"_q),
				{ u"bot"_q, u"ask"_q, u"account"_q, u"аккаунт"_q });
			builder.addButton({
				.id = u"exd/bot_privacy_user_id"_q,
				.title = Localized(
					u"Target account"_q,
					u"Целевой аккаунт"_q),
				.st = &st::settingsButtonNoIcon,
				.label = Config().stringChanges(kKeyBotPrivacyUserId)
					| rpl::map([](const QString &userId) {
						return BotPrivacyAccountLabel(userId);
					}),
				.onClick = [=] {
					if (controller) {
						ShowBotPrivacyAccountBox(controller);
					}
				},
				.keywords = { u"bot"_q, u"account"_q, u"user id"_q, u"аккаунт"_q },
			});
		});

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
		u"Режим невидимки"_q,
		u"Hide read receipts, stories, online and typing status"_q,
		u"Скрыть прочтение, просмотр историй, онлайн и набор текста"_q,
		u"ghost read stories online typing offline невидимка"_q);
	RegisterPrivacySearch(
		u"exd/ask_before_opening_story"_q,
		u"Ask before opening story"_q,
		u"Спрашивать перед открытием истории"_q,
		u"Confirm prompt before opening stories"_q,
		u"Подтверждение перед открытием историй"_q,
		u"story confirm ask история"_q);
	RegisterPrivacySearch(
		u"exd/ayu_keep_deleted"_q,
		u"Deleted & Edits History"_q,
		u"История удалённых и правок"_q,
		u"Per-chat-type rules, exceptions, archive and TTL saving"_q,
		u"Правила по типам чатов, исключения, архив и TTL"_q,
		u"deleted edits private groups channels archived ttl whitelist blacklist"_q);
	RegisterPrivacySearch(
		u"exd/message_saving_save_media"_q,
		u"Save Media Matrix"_q,
		u"Сохранение медиа"_q,
		u"Keep media from private, groups, channels, bots, stories"_q,
		u"Сохранять медиа из личных, групп, каналов, ботов и историй"_q,
		u"media save matrix private groups channels bots stories ttl"_q);
	RegisterPrivacySearch(
		u"exd/deleted_mark_color"_q,
		u"Deleted Mark Color"_q,
		u"Цвет метки удаления"_q,
		u"Customize deleted message mark style and color"_q,
		u"Настроить стиль и цвет метки удалённого сообщения"_q,
		u"deleted mark color hex swatch translucent"_q);
	RegisterPrivacySearch(
		u"exd/save_local_last_seen"_q,
		u"Save local last seen & read dates"_q,
		u"Сохранять локальное время визита и прочтения"_q,
		u"Activity caching, streamer mode, paste guard, keyword radar"_q,
		u"Кэширование активности, режим стримера, защита вставки, радар"_q,
		u"last seen read date streamer capture paste guard radar"_q);
	RegisterPrivacySearch(
		u"exd/bot_privacy_enabled"_q,
		u"Bot Privacy Router"_q,
		u"Маршрутизация ботов"_q,
		u"Route bot links through another account"_q,
		u"Открывать ботов через другой аккаунт"_q,
		u"bot privacy router account user id"_q);
	RegisterPrivacySearch(
		u"exd/history_db_export"_q,
		u"Local History Database"_q,
		u"База локальной истории"_q,
		u"Export, import, clear deleted, or disable all history saving"_q,
		u"Экспорт, импорт, очистка и отключение сохранения истории"_q,
		u"export import database clear disable history"_q);
}

} // namespace Settings::ExdUi
