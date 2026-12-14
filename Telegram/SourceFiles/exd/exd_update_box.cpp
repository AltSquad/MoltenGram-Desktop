#include "exd/exd_update_box.h"

#include "apiwrap.h"
#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "exd/exd_update.h"
#include "exd/exd_settings_sync.h"
#include "base/unixtime.h"
#include "lang/lang_keys.h"
#include "lang/lang_instance.h"
#include "main/main_session.h"
#include "settings/settings_common.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/main_window.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

namespace Exd {
namespace {

enum class Status {
	Checking,
	Latest,
	Available,
	Failed,
};

struct BoxState {
	Status status = Status::Checking;
	QString translated;
	QString translatedFor;
	bool showOriginal = false;
	bool translating = false;
	bool syncing = false;
	bool updated = false;
	float64 progress = -1.;
	Fn<void()> render;
};

[[nodiscard]] QString LanguageCode() {
	return Lang::LanguageIdOrDefault(Lang::Id()).left(2).toLower();
}

[[nodiscard]] bool SkippedSection(const QString &title) {
	return title.startsWith(u"Installation"_q, Qt::CaseInsensitive)
		|| title.startsWith(
			QString::fromUtf8("\xD0\xA3\xD1\x81\xD1\x82\xD0\xB0\xD0\xBD\xD0\xBE\xD0\xB2\xD0\xBA\xD0\xB0"),
			Qt::CaseInsensitive);
}

[[nodiscard]] QString FormatNotes(const QString &markdown) {
	auto source = markdown;
	source.remove('\r');
	const auto marker = u"<!-- ru -->"_q;
	const auto markerIndex = source.indexOf(marker);
	if (markerIndex >= 0) {
		source = (LanguageCode() == u"ru"_q)
			? source.mid(markerIndex + marker.size())
			: source.mid(0, markerIndex);
	}
	auto lines = QStringList();
	auto skip = false;
	for (auto line : source.split('\n')) {
		line = line.trimmed();
		if (line.startsWith(u"<!--"_q)) {
			continue;
		}
		if (line.startsWith('#')) {
			while (line.startsWith('#')) {
				line = line.mid(1);
			}
			line = line.trimmed();
			skip = SkippedSection(line);
			if (skip) {
				continue;
			}
			lines.push_back(line);
			continue;
		}
		if (skip) {
			continue;
		}
		line.remove('`');
		line.replace(u"**"_q, QString());
		line.replace(u"__"_q, QString());
		if (line.startsWith(u"- "_q) || line.startsWith(u"* "_q)) {
			line = QString::fromUtf8("\xE2\x80\xA2 ") + line.mid(2).trimmed();
		}
		if (line.isEmpty() && (lines.isEmpty() || lines.back().isEmpty())) {
			continue;
		}
		lines.push_back(line);
	}
	while (!lines.isEmpty() && lines.back().isEmpty()) {
		lines.pop_back();
	}
	return lines.join('\n');
}

void Translate(
		not_null<Main::Session*> session,
		const QString &text,
		Fn<void(QString)> done) {
	using Flag = MTPmessages_TranslateText::Flag;
	session->api().request(MTPmessages_TranslateText(
		MTP_flags(Flag::f_text),
		MTP_inputPeerEmpty(),
		MTPVector<MTPint>(),
		MTP_vector<MTPTextWithEntities>(1, MTP_textWithEntities(
			MTP_string(text),
			MTP_vector<MTPMessageEntity>())),
		MTP_string(LanguageCode()),
		MTPstring()
	)).done([=](const MTPmessages_TranslatedText &result) {
		const auto &list = result.data().vresult().v;
		done(list.isEmpty()
			? QString()
			: qs(list.front().data().vtext()));
	}).fail([=] {
		done(QString());
	}).send();
}

} // namespace

void ShowUpdateBox(
		not_null<Window::SessionController*> controller,
		bool updated) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setStyle(st::exdInstallBox);
		box->setWidth(std::max(st::exdInstallWidth, Exd::Md3::BoxWidth()));
		box->setNoContentMargin(true);
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto session = &controller->session();
		const auto state = box->lifetime().make_state<BoxState>();
		state->updated = updated;

		const auto header = box->addRow(
			object_ptr<Ui::VerticalLayout>(box),
			st::exdUpdateHeaderPadding,
			style::al_justify);
		const auto logoSize = st::exdUpdateLogoSize;
		const auto texts = header->add(
			object_ptr<Ui::VerticalLayout>(header),
			style::margins(
				logoSize + st::exdUpdateLogoSkip,
				st::exdUpdateHeaderTextTop,
				0,
				0),
			style::al_justify);
		const auto spacer = header->add(object_ptr<Ui::RpWidget>(header));
		const auto logo = Ui::CreateChild<Ui::RpWidget>(header);
		logo->setGeometry(0, 0, logoSize, logoSize);
		logo->paintRequest() | rpl::on_next([=] {
			auto p = QPainter(logo);
			auto hq = PainterHighQualityEnabler(p);
			p.drawImage(logo->rect(), Window::Logo());
		}, logo->lifetime());
		texts->heightValue() | rpl::on_next([=](int height) {
			const auto full = height + st::exdUpdateHeaderTextTop;
			spacer->resize(spacer->width(), std::max(logoSize - full, 0));
		}, spacer->lifetime());
		texts->add(
			object_ptr<Ui::FlatLabel>(
				texts,
				rpl::single(u"MoltenGram Desktop"_q),
				st::exdSideTitle),
			style::margins());
		texts->add(
			object_ptr<Ui::FlatLabel>(
				texts,
				tr::lng_exd_update_version(
					lt_version,
					rpl::single(Exd::Update::VersionText())),
				st::exdSideSubtitle),
			style::margins(0, st::exdSideSubtitleSkip, 0, 0));

		const auto body = box->addRow(
			object_ptr<Ui::VerticalLayout>(box),
			style::margins(),
			style::al_justify);
		const auto buttons = box->addRow(
			object_ptr<Ui::RpWidget>(box),
			style::margins(
				style::ConvertScale(12),
				style::ConvertScale(10),
				style::ConvertScale(12),
				style::ConvertScale(16)));
		buttons->resize(buttons->width(), st::exdInstallButton.height);

		const auto check = std::make_shared<Fn<void()>>();
		const auto translateIfNeeded = [=] {
			const auto release = Exd::Update::LatestRelease();
			const auto notes = FormatNotes(release.notes);
			if (notes.isEmpty()
				|| LanguageCode() == u"en"_q
				|| state->translating
				|| state->translatedFor == release.version) {
				return;
			}
			state->translating = true;
			const auto weak = base::make_weak(box.get());
			Translate(session, notes, [=](QString text) {
				if (!weak) {
					return;
				}
				state->translating = false;
				state->translatedFor = release.version;
				state->translated = text;
				state->render();
			});
		};

		state->render = [=] {
			while (body->count()) {
				delete body->widgetAt(0);
			}
			for (const auto child : buttons->children()) {
				if (child->isWidgetType()) {
					child->deleteLater();
				}
			}
			const auto release = Exd::Update::LatestRelease();

			const auto statusCard = Exd::Md3::AddCard(body, 12);
			const auto statusTitle = [&]() -> QString {
				switch (state->status) {
				case Status::Checking:
					return tr::lng_exd_update_checking(tr::now);
				case Status::Latest:
					return tr::lng_exd_update_latest(tr::now);
				case Status::Available:
					return tr::lng_exd_update_available(
						tr::now,
						lt_version,
						release.version);
				case Status::Failed:
					return tr::lng_exd_update_failed(tr::now);
				}
				return QString();
			}();
			auto statusAbout = QString();
			if (state->status == Status::Failed) {
				statusAbout = tr::lng_exd_update_failed_about(tr::now);
			} else if (state->status != Status::Checking
				&& release.published.isValid()) {
				statusAbout = tr::lng_exd_update_published(
					tr::now,
					lt_date,
					QLocale().toString(
						release.published,
						QLocale::ShortFormat));
				if (release.prerelease) {
					statusAbout += QString::fromUtf8(" \xC2\xB7 ")
						+ tr::lng_exd_update_beta_badge(tr::now);
				}
			}
			const auto cardPadH = style::ConvertScale(16);
			statusCard->add(
				object_ptr<Ui::FlatLabel>(
					statusCard,
					rpl::single(statusTitle),
					st::exdUpdateCardTitle),
				style::margins(
					cardPadH,
					style::ConvertScale(2),
					cardPadH,
					statusAbout.isEmpty()
						? style::ConvertScale(2)
						: style::ConvertScale(4)));
			if (!statusAbout.isEmpty()) {
				statusCard->add(
					object_ptr<Ui::FlatLabel>(
						statusCard,
						rpl::single(statusAbout),
						st::exdUpdateCardText),
					style::margins(cardPadH, 0, cardPadH, style::ConvertScale(2)));
			}

			const auto progressHeight = (Exd::Md3::Enabled() && Exd::Md3::Expressive())
				? style::ConvertScale(6)
				: st::exdUpdateProgressHeight;
			const auto progress = body->add(
				object_ptr<Ui::RpWidget>(body),
				style::margins(
					style::ConvertScale(12),
					style::ConvertScale(8),
					style::ConvertScale(12),
					style::ConvertScale(4)));
			progress->resize(progress->width(), progressHeight);
			progress->paintRequest() | rpl::on_next([=] {
				auto p = QPainter(progress);
				auto hq = PainterHighQualityEnabler(p);
				const auto value = std::clamp(state->progress, 0., 1.);
				if (Exd::Md3::Enabled()) {
					Exd::Md3::PaintLinearProgressBar(
						p,
						QRectF(progress->rect()),
						value,
						Exd::Md3::Expressive(),
						Exd::Md3::CurrentSurfaceTokens());
				} else {
					const auto radius = progress->height() / 2.;
					p.setPen(Qt::NoPen);
					p.setBrush(st::windowBgOver);
					p.drawRoundedRect(progress->rect(), radius, radius);
					if (value > 0.) {
						auto filled = progress->rect();
						filled.setWidth(int(base::SafeRound(
							filled.width() * value)));
						p.setBrush(st::windowActiveTextFg);
						p.drawRoundedRect(filled, radius, radius);
					}
				}
			}, progress->lifetime());
			progress->setVisible(state->progress >= 0. && state->progress < 1.);

			const auto notes = FormatNotes(release.notes);
			if ((state->status == Status::Available
					|| (state->updated && state->status == Status::Latest))
				&& !notes.isEmpty()) {
				Exd::Md3::AddSectionLabel(
					body,
					tr::lng_exd_update_notes(tr::now));
				const auto card = Exd::Md3::AddCard(body, 12);
				const auto translated = !state->translated.isEmpty()
					&& (state->translatedFor == release.version);
				const auto shown = (translated && !state->showOriginal)
					? state->translated
					: notes;
				const auto notesLabel = card->add(
					object_ptr<Ui::FlatLabel>(
						card,
						rpl::single(shown),
						st::exdUpdateNotes),
					style::margins(
						cardPadH,
						style::ConvertScale(2),
						cardPadH,
						style::ConvertScale(2)));
				notesLabel->setSelectable(true);
				if (translated) {
					const auto toggle = card->add(
						object_ptr<Ui::LinkButton>(
							card,
							state->showOriginal
								? tr::lng_exd_update_show_translation(tr::now)
								: tr::lng_exd_update_show_original(tr::now)),
						style::margins(
							cardPadH,
							style::ConvertScale(8),
							cardPadH,
							style::ConvertScale(2)));
					toggle->setClickedCallback([=] {
						state->showOriginal = !state->showOriginal;
						crl::on_main(box, [=] { state->render(); });
					});
				}
			}

			Exd::Md3::AddSectionLabel(
				body,
				tr::lng_exd_sync_title(tr::now));
			const auto syncCard = Exd::Md3::AddCard(body, 0);
			const auto syncDate = Exd::SettingsSync::LocalDate();
			const auto syncStatus = state->syncing
				? tr::lng_exd_sync_running(tr::now)
				: (syncDate > 0)
				? tr::lng_exd_sync_last(
					tr::now,
					lt_date,
					QLocale().toString(
						base::unixtime::parse(syncDate),
						QLocale::ShortFormat))
				: tr::lng_exd_sync_never_done(tr::now);
			Exd::Md3::AddCardRow(
				syncCard,
				tr::lng_exd_sync_now(tr::now),
				syncStatus,
				[=] {
					if (state->syncing) {
						return;
					}
					state->syncing = true;
					crl::on_main(box, [=] { state->render(); });
					const auto weak = base::make_weak(box.get());
					Exd::SettingsSync::Upload(session, [=](QString error) {
						controller->showToast(error.isEmpty()
							? tr::lng_exd_sync_uploaded(tr::now)
							: tr::lng_exd_sync_failed(tr::now, lt_error, error));
						if (weak) {
							state->syncing = false;
							state->render();
						}
					});
				},
				QString(),
				QColor(),
				QColor(),
				false,
				&st::menuIconRestore);

			Ui::AddSkip(body, style::ConvertScale(8));
			const auto betaCard = Exd::Md3::AddCard(body, 0);
			Exd::Md3::AddCardToggle(
				betaCard,
				tr::lng_exd_update_beta(tr::now),
				Exd::Bool(u"exd_update_beta"_q),
				[=](bool value) {
					Exd::Config::Instance().setBool(
						u"exd_update_beta"_q,
						value);
					crl::on_main(box, [=] { (*check)(); });
				});
			body->add(
				object_ptr<Ui::FlatLabel>(
					body,
					tr::lng_exd_update_beta_about(),
					st::exdUpdateCardText),
				style::margins(
					style::ConvertScale(18),
					style::ConvertScale(6),
					style::ConvertScale(18),
					style::ConvertScale(8)));

			auto list = std::vector<not_null<Ui::RoundButton*>>();
			const auto add = [&](
					rpl::producer<QString> text,
					const style::RoundButton &st,
					Fn<void()> callback) {
				const auto button = Ui::CreateChild<Ui::RoundButton>(
					buttons,
					std::move(text),
					st);
				button->setFullRadius(true);
				button->setTextTransform(
					Ui::RoundButtonTextTransform::NoTransform);
				button->setClickedCallback(std::move(callback));
				button->show();
				list.push_back(button);
			};
			if (state->status == Status::Available) {
				add(tr::lng_exd_update_skip(), st::exdInstallCancel, [=] {
					const auto version = release.version;
					Exd::Update::Skip();
					controller->showToast(tr::lng_exd_update_skipped(
						tr::now,
						lt_version,
						version));
					box->closeBox();
				});
			}
			add(tr::lng_exd_update_all(), st::exdInstallCancel, [] {
				Exd::Update::OpenAllReleases();
			});
			if (state->status == Status::Available && release.installable) {
				const auto downloading = (state->progress >= 0.)
					&& (state->progress < 1.);
				add(
					downloading
						? tr::lng_exd_update_downloading(
							lt_percent,
							rpl::single(QString::number(
								int(state->progress * 100))))
						: tr::lng_exd_update_install(),
					st::exdInstallButton,
					[=] {
						if (!downloading) {
							Exd::Update::Install();
						}
					});
			} else if (state->status == Status::Available) {
				add(tr::lng_exd_update_open(), st::exdInstallButton, [] {
					Exd::Update::OpenRelease();
				});
			} else {
				add(
					tr::lng_exd_update_check(),
					st::exdInstallButton,
					[=] {
						if (state->status != Status::Checking) {
							(*check)();
						}
					});
			}
			const auto gap = st::exdInstallCancelMargin.top();
			const auto layout = [=](int width) {
				const auto count = int(list.size());
				if (count <= 0) {
					return;
				}
				const auto usable = std::max(0, width - gap * (count - 1));
				auto left = 0;
				if (count == 1) {
					list[0]->setFullWidth(usable);
					list[0]->moveToLeft(0, 0);
				} else if (count == 2) {
					const auto secondary = (usable * 38) / 100;
					const auto primary = usable - secondary;
					list[0]->setFullWidth(secondary);
					list[0]->moveToLeft(0, 0);
					list[1]->setFullWidth(primary);
					list[1]->moveToLeft(secondary + gap, 0);
				} else {
					const auto secondaryCount = count - 1;
					const auto secondary = (usable * 25) / 100;
					const auto primary = usable - secondary * secondaryCount;
					for (auto i = 0; i < count; ++i) {
						const auto w = (i == count - 1) ? primary : secondary;
						list[i]->setFullWidth(w);
						list[i]->moveToLeft(left, 0);
						left += w + gap;
					}
				}
			};
			layout(buttons->width());
			buttons->widthValue() | rpl::on_next(layout, list.back()->lifetime());
			body->resizeToWidth(body->width());
		};

		*check = [=] {
			state->status = Status::Checking;
			state->render();
			const auto weak = base::make_weak(box.get());
			Exd::Update::CheckNow([=](Exd::Update::CheckResult result) {
				if (!weak) {
					return;
				}
				using Result = Exd::Update::CheckResult;
				state->status = (result == Result::Available)
					? Status::Available
					: (result == Result::Latest)
					? Status::Latest
					: Status::Failed;
				state->render();
				if (state->status == Status::Available
					|| (state->updated && state->status == Status::Latest)) {
					translateIfNeeded();
				}
			});
		};

		Exd::Update::ProgressValue(
		) | rpl::on_next([=](float64 value) {
			const auto was = state->progress;
			state->progress = value;
			const auto changedPercent = (int(was * 100) != int(value * 100));
			if (changedPercent || (was < 0.) != (value < 0.)) {
				crl::on_main(box, [=] { state->render(); });
			}
		}, box->lifetime());

		(*check)();
	}));
}

} // namespace Exd
