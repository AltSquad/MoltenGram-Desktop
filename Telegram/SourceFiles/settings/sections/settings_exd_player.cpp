#include "settings/sections/settings_exd_common.h"

#include "exd/exd_full_player.h"
#include "exd/molten_avatar_shapes.h"
#include "exd/molten_playlists.h"
#include "exd/molten_songrec.h"
#include "lang/lang_keys.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <QtCore/QPointer>
#include <QtGui/QPainterPath>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>
#include <vector>

namespace Settings::ExdUi {
namespace {

constexpr auto kDefaultProviderOrder = "lrclib,betterlyrics,netease,kugou,paxsenix,lyricsplus,zemer";

[[nodiscard]] bool ReadBool(const QString &key, bool def) {
	const auto v = Config().valueOf(key);
	return v.isBool() ? v.toBool() : def;
}

[[nodiscard]] int ReadInt(const QString &key, int def, int lo, int hi) {
	const auto v = Config().valueOf(key);
	const auto n = v.isUndefined() ? def : v.toInt(def);
	return std::clamp(n, lo, hi);
}

[[nodiscard]] QString ReadString(const QString &key, const QString &def) {
	const auto v = Config().valueOf(key);
	const auto s = v.isString() ? v.toString().trimmed() : QString();
	return s.isEmpty() ? def : s;
}

void RegisterPlayerEntry(
		const QString &controlId,
		const QString &enTitle,
		const QString &ruTitle,
		const QString &keywords,
		const QString &enSub = QString(),
		const QString &ruSub = QString()) {
	RegisterSearchEntry({
		.title = LocalizedNow(enTitle, ruTitle),
		.subtitle = LocalizedNow(enSub, ruSub),
		.keywords = keywords,
		.sectionId = ExdPlayerId(),
		.controlId = controlId,
	});
}

void AddLocToggle(
		Builder::SectionBuilder &builder,
		const QString &id,
		const QString &key,
		const QString &enTitle,
		const QString &ruTitle,
		const QString &enSub,
		const QString &ruSub,
		bool def,
		const style::icon &icon,
		const M3Pair &colors,
		const QString &keywords,
		Fn<void(bool)> onChanged = nullptr) {
	RegisterPlayerEntry(id, enTitle, ruTitle, keywords, enSub, ruSub);
	const auto cur = ReadBool(key, def);
	builder.addButton({
		.id = id,
		.title = Localized(enTitle, ruTitle),
		.icon = M3Icon(&icon, colors),
		.label = enSub.isEmpty()
			? rpl::producer<QString>(nullptr)
			: Localized(enSub, ruSub),
		.toggled = rpl::single(cur)
			| rpl::then(
				Config().changes()
				| rpl::filter([=](const QString &k) { return k == key; })
				| rpl::map([=] { return ReadBool(key, def); })),
		.onClick = [=] {
			const auto next = !ReadBool(key, def);
			Config().setBool(key, next);
			if (onChanged) {
				onChanged(next);
			}
		},
		.keywords = keywords.split(' ', Qt::SkipEmptyParts),
	});
}

struct ChoiceOpt {
	int value = 0;
	QString en;
	QString ru;
};

void AddLocChoice(
		Builder::SectionBuilder &builder,
		const QString &id,
		const QString &key,
		const QString &enTitle,
		const QString &ruTitle,
		std::vector<ChoiceOpt> options,
		int def,
		const style::icon &icon,
		const M3Pair &colors,
		const QString &keywords,
		Fn<void(int)> onChanged = nullptr) {
	const auto controller = builder.controller();
	RegisterPlayerEntry(id, enTitle, ruTitle, keywords);
	const auto labelFor = [=](int val) {
		for (const auto &opt : options) {
			if (opt.value == val) {
				return LocalizedNow(opt.en, opt.ru);
			}
		}
		return options.empty()
			? QString()
			: LocalizedNow(options.front().en, options.front().ru);
	};
	builder.addButton({
		.id = id,
		.title = Localized(enTitle, ruTitle),
		.icon = M3Icon(&icon, colors),
		.label = rpl::single(labelFor(ReadInt(key, def, -100, 1000)))
			| rpl::then(
				Config().changes()
				| rpl::filter([=](const QString &k) { return k == key; })
				| rpl::map([=] {
					return labelFor(ReadInt(key, def, -100, 1000));
				})),
		.onClick = [=] {
			if (!controller) {
				return;
			}
			controller->show(Box([=](not_null<Ui::GenericBox*> box) {
				box->setWidth(Exd::Md3::BoxWidth());
				auto texts = std::vector<QString>();
				const auto now = ReadInt(
					key,
					def,
					std::numeric_limits<int>::min(),
					std::numeric_limits<int>::max());
				auto sel = 0;
				for (auto i = 0; i != int(options.size()); ++i) {
					texts.push_back(LocalizedNow(options[i].en, options[i].ru));
					if (options[i].value == now) {
						sel = i;
					}
				}
				SingleChoiceBox(box, {
					.title = Localized(enTitle, ruTitle),
					.options = texts,
					.initialSelection = sel,
					.callback = [=](int idx) {
						if (idx >= 0 && idx < int(options.size())) {
							const auto v = options[idx].value;
							Config().setInt(key, v);
							if (onChanged) {
								onChanged(v);
							}
						}
					},
				});
			}));
		},
		.keywords = keywords.split(' ', Qt::SkipEmptyParts),
	});
}

void AddLocSlider(
		Builder::SectionBuilder &builder,
		const QString &id,
		const QString &key,
		const QString &enTitle,
		const QString &ruTitle,
		int def,
		int minVal,
		int maxVal,
		Fn<QString(int)> format,
		const QString &keywords) {
	RegisterPlayerEntry(id, enTitle, ruTitle, keywords);
	builder.addControl({
		.factory = [=](not_null<Ui::VerticalLayout*> container) {
			auto result = object_ptr<Ui::VerticalLayout>(container);
			const auto raw = result.data();
			Ui::SetupGroupedRowBackground(raw);
			raw->add(
				object_ptr<Ui::FlatLabel>(
					raw,
					Localized(enTitle, ruTitle),
					st::defaultFlatLabel),
				QMargins(
					st::settingsButton.padding.left(),
					style::ConvertScale(10),
					st::settingsButton.padding.right(),
					0));
			const auto maxLabelWidth = std::max(
				st::settingsScaleLabel.style.font->width(format(maxVal)),
				st::settingsScaleLabel.style.font->width(format(minVal)));
			auto sw = MakeSliderWithLabel(
				raw,
				st::settingsScale,
				st::settingsScaleLabel,
				st::normalFont->spacew * 2,
				maxLabelWidth,
				true);
			const auto valueLabel = sw.label;
			const auto valueSlider = sw.slider;
			raw->add(
				std::move(sw.widget),
				st::settingsBigScalePadding);
			const auto cur = ReadInt(key, def, minVal, maxVal);
			valueSlider->setMaterialStyle(Exd::Md3::Sliders());
			valueLabel->setText(format(cur));
			valueSlider->setPseudoDiscrete(
				maxVal - minVal + 1,
				[=](int i) { return minVal + i; },
				cur,
				[=](int v) {
					valueLabel->setText(format(v));
					Config().setInt(key, v);
				},
				[=](int v) {
					valueLabel->setText(format(v));
					Config().setInt(key, v);
				});
			Config().changes(
			) | rpl::filter([=](const QString &k) {
				return k == key;
			}) | rpl::on_next([=] {
				const auto v = ReadInt(key, def, minVal, maxVal);
				valueLabel->setText(format(v));
				if (maxVal > minVal) {
					valueSlider->setValue(
						float64(v - minVal) / float64(maxVal - minVal));
				}
			}, raw->lifetime());
			return result;
		},
		.id = id,
		.keywords = keywords.split(' ', Qt::SkipEmptyParts),
	});
}

void PaintSeekbarPreview(
		QPainter &p,
		QRect frame,
		int mode,
		int amplitudePx,
		int thicknessPx,
		int indicator) {
	const auto surface = SafeM3Surface();
	const auto accent = surface.primary;
	const auto trackBg = surface.surfaceContainerHighest;
	const auto h = frame.height();
	const auto yMid = frame.top() + h / 2.0;
	const auto left = frame.left() + style::ConvertScale(18);
	const auto right = frame.right() - style::ConvertScale(18);
	const auto width = std::max(1, right - left);
	const auto progress = 0.54;
	const auto splitX = left + width * progress;
	const auto thick = std::max(1.5, float64(style::ConvertScale(thicknessPx)) * 0.85);
	const auto amp = float64(style::ConvertScale(amplitudePx)) * 0.7;

	p.setRenderHint(QPainter::Antialiasing, true);
	// Inactive track
	QPen inactivePen(trackBg, thick, Qt::SolidLine, Qt::RoundCap);
	p.setPen(inactivePen);
	p.drawLine(QPointF(splitX, yMid), QPointF(right, yMid));

	// Active track
	QPen activePen(accent, thick, Qt::SolidLine, Qt::RoundCap);
	p.setPen(activePen);
	if (mode == 3) {
		QPainterPath wave;
		const auto step = 2.0;
		const auto freq = (2.0 * std::numbers::pi) / style::ConvertScale(26);
		for (auto x = float64(left); x <= splitX; x += step) {
			const auto y = yMid + std::sin((x - left) * freq) * amp;
			if (x == float64(left)) {
				wave.moveTo(x, y);
			} else {
				wave.lineTo(x, y);
			}
		}
		p.setBrush(Qt::NoBrush);
		p.drawPath(wave);
	} else {
		p.drawLine(QPointF(left, yMid), QPointF(splitX, yMid));
	}

	// Indicator
	p.setPen(Qt::NoPen);
	p.setBrush(accent);
	if (indicator == 1) {
		const auto r = std::max(thick * 1.4, float64(style::ConvertScale(5)));
		p.drawEllipse(QPointF(splitX, yMid), r, r);
	} else if (indicator == 2) {
		const auto bw = std::max(3.0, float64(style::ConvertScale(4)));
		const auto bh = std::max(thick * 3.2, float64(style::ConvertScale(16)));
		p.drawRoundedRect(
			QRectF(splitX - bw / 2.0, yMid - bh / 2.0, bw, bh),
			bw / 2.0,
			bw / 2.0);
	}
}

[[nodiscard]] QString ProviderDisplayName(const QString &id) {
	if (id == u"lrclib"_q) return u"LRCLib"_q;
	if (id == u"netease"_q) return u"NetEase"_q;
	if (id == u"betterlyrics"_q) return u"BetterLyrics"_q;
	if (id == u"kugou"_q) return u"KuGou"_q;
	if (id == u"paxsenix"_q) return u"Paxsenix"_q;
	if (id == u"lyricsplus"_q) return u"LyricsPlus"_q;
	if (id == u"zemer"_q) return u"Zemer"_q;
	return id;
}

[[nodiscard]] QStringList NormalizedProviderOrder() {
	const QStringList all = {
		u"lrclib"_q,
		u"betterlyrics"_q,
		u"netease"_q,
		u"kugou"_q,
		u"paxsenix"_q,
		u"lyricsplus"_q,
		u"zemer"_q,
	};
	const auto raw = ReadString(
		u"player_lyrics_provider_order"_q,
		QString::fromLatin1(kDefaultProviderOrder));
	auto result = QStringList();
	for (const auto &part : raw.split(',', Qt::SkipEmptyParts)) {
		const auto id = part.trimmed().toLower();
		if (all.contains(id) && !result.contains(id)) {
			result.push_back(id);
		}
	}
	for (const auto &id : all) {
		if (!result.contains(id)) {
			result.push_back(id);
		}
	}
	return result;
}

void ShowProviderOrderBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(Localized(
			u"Lyrics Provider Priority"_q,
			u"\u041F\u0440\u0438\u043E\u0440\u0438\u0442\u0435\u0442 \u043F\u0440\u043E\u0432\u0430\u0439\u0434\u0435\u0440\u043E\u0432 \u0442\u0435\u043A\u0441\u0442\u043E\u0432"_q));
		const auto content = box->verticalLayout();
		const auto order = box->lifetime().make_state<QStringList>(
			NormalizedProviderOrder());
		const auto listCard = Exd::Md3::AddCard(content);
		const auto weakBox = base::make_weak(box.get());
		const auto weakCard = QPointer<Ui::VerticalLayout>(listCard);
		const auto rebuild = box->lifetime().make_state<Fn<void()>>();
		*rebuild = [=] {
			if (!weakBox || !weakCard) {
				return;
			}
			weakCard->clear();
			for (auto i = 0; i != int(order->size()); ++i) {
				const auto id = order->at(i);
				const auto enabled = ReadBool(
					u"player_lyrics_provider_"_q + id,
					(id == u"lrclib"_q || id == u"netease"_q || id == u"betterlyrics"_q));
				const auto rank = QString::number(i + 1) + u". "_q;
				const auto badge = (i > 0)
					? LocalizedNow(u"Move Up"_q, u"\u0412\u044B\u0448\u0435"_q)
					: LocalizedNow(u"Top"_q, u"\u041F\u0435\u0440\u0432\u044B\u0439"_q);
				Exd::Md3::AddCardRow(
					weakCard,
					rank + ProviderDisplayName(id),
					enabled
						? LocalizedNow(u"Enabled"_q, u"\u0412\u043A\u043B\u044E\u0447\u0451\u043D"_q)
						: LocalizedNow(u"Disabled"_q, u"\u041E\u0442\u043A\u043B\u044E\u0447\u0451\u043D"_q),
					[=] {
						if (i > 0) {
							order->swapItemsAt(i, i - 1);
							Config().setString(
								u"player_lyrics_provider_order"_q,
								order->join(','));
							if (weakBox && *rebuild) {
								(*rebuild)();
							}
						}
					},
					badge,
					QColor(),
					QColor(),
					i == 0);
			}
			weakCard->resizeToWidth(weakBox->width());
		};
		(*rebuild)();
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

[[nodiscard]] QString FormatOrderSummary() {
	const auto order = NormalizedProviderOrder();
	auto names = QStringList();
	for (auto i = 0; i < std::min(3, int(order.size())); ++i) {
		names.push_back(ProviderDisplayName(order[i]));
	}
	return names.join(u" > "_q);
}

} // namespace

void FillPlayerPage(Builder::SectionBuilder &builder) {
	const auto controller = builder.controller();

	// 1. Full Player & Appearance
	AddCardSection(
		builder,
		tr::lng_molten_player_settings(),
		[&] {
			RegisterPlayerEntry(
				u"exd/player_open_now"_q,
				u"Open Full Player"_q,
				u"\u041E\u0442\u043A\u0440\u044B\u0442\u044C \u043F\u043E\u043B\u043D\u043E\u044D\u043A\u0440\u0430\u043D\u043D\u044B\u0439 \u043F\u043B\u0435\u0435\u0440"_q,
				u"player open full music"_q);
			builder.addButton({
				.id = u"exd/player_open_now"_q,
				.title = Localized(
					u"Open Full Player"_q,
					u"\u041E\u0442\u043A\u0440\u044B\u0442\u044C \u043F\u043E\u043B\u043D\u043E\u044D\u043A\u0440\u0430\u043D\u043D\u044B\u0439 \u043F\u043B\u0435\u0435\u0440"_q),
				.icon = M3Icon(&st::menuIconSoundOn, kM3Green),
				.onClick = [=] {
					if (controller) {
						Exd::FullPlayer::Show(controller);
					}
				},
				.keywords = { u"player"_q, u"open"_q, u"music"_q },
			});
			builder.addButton({
				.id = u"exd/player_full_open"_q,
				.title = Localized(
					u"Full Player Layout & Controls"_q,
					u"\u041E\u0444\u043E\u0440\u043C\u043B\u0435\u043D\u0438\u0435 \u0438 \u043A\u043D\u043E\u043F\u043A\u0438 \u043F\u043B\u0435\u0435\u0440\u0430"_q),
				.icon = M3Icon(&st::menuIconPalette, kM3RoyalBlue),
				.onClick = [=] {
					if (controller) {
						Exd::FullPlayer::ShowSettingsBox(controller);
					}
				},
				.keywords = { u"player"_q, u"layout"_q, u"buttons"_q },
			});
			builder.addButton({
				.id = u"exd/molten_playlists"_q,
				.title = tr::lng_molten_player_playlists(),
				.icon = M3Icon(&st::menuIconReorder, kM3Green),
				.onClick = [=] {
					if (controller) {
						Exd::Playlists::ShowPlaylistsBox(controller);
					}
				},
			});
			AddLocToggle(
				builder,
				u"exd/player_disc_spin"_q,
				u"player_disc_spin"_q,
				u"Spinning Vinyl Cover"_q,
				u"\u0412\u0440\u0430\u0449\u0435\u043D\u0438\u0435 \u043E\u0431\u043B\u043E\u0436\u043A\u0438 (\u0432\u0438\u043D\u0438\u043B)"_q,
				u"Rotate album art while playing"_q,
				u"\u041F\u043B\u0430\u0432\u043D\u043E \u0432\u0440\u0430\u0449\u0430\u0442\u044C \u043E\u0431\u043B\u043E\u0436\u043A\u0443 \u0432\u043E \u0432\u0440\u0435\u043C\u044F \u0432\u043E\u0441\u043F\u0440\u043E\u0438\u0437\u0432\u0435\u0434\u0435\u043D\u0438\u044F"_q,
				false,
				st::menuIconRestore,
				kM3Purple,
				u"player disc spin vinyl rotate cover"_q);
			AddLocToggle(
				builder,
				u"exd/player_pause_on_mute"_q,
				u"player_pause_on_mute"_q,
				u"Pause on Mute"_q,
				u"\u041F\u0430\u0443\u0437\u0430 \u043F\u0440\u0438 \u043E\u0442\u043A\u043B\u044E\u0447\u0435\u043D\u0438\u0438 \u0437\u0432\u0443\u043A\u0430"_q,
				u"Pause music when volume drops to zero"_q,
				u"\u0421\u0442\u0430\u0432\u0438\u0442\u044C \u043D\u0430 \u043F\u0430\u0443\u0437\u0443 \u043F\u0440\u0438 \u043D\u0443\u043B\u0435\u0432\u043E\u0439 \u0433\u0440\u043E\u043C\u043A\u043E\u0441\u0442\u0438"_q,
				false,
				st::menuIconMute,
				kM3Coral,
				u"player pause mute volume"_q);
			{
				auto shapes = std::vector<ChoiceOpt>{
					{ -4, u"Follow Avatar Shape"_q, u"\u041A\u0430\u043A \u0430\u0432\u0430\u0442\u0430\u0440\u043A\u0438"_q },
					{ -1, u"Rounded Rect"_q, u"\u0421\u043A\u0440\u0443\u0433\u043B\u0451\u043D\u043D\u044B\u0439 \u043A\u0432\u0430\u0434\u0440\u0430\u0442"_q },
				};
				for (auto i = 0; i < Exd::AvatarShapes::kShapesCount; ++i) {
					const auto name = Exd::AvatarShapes::ShapeName(i);
					shapes.push_back({ i, name, name });
				}
				AddLocChoice(
					builder,
					u"exd/player_cover_shape"_q,
					u"player_cover_shape"_q,
					u"Cover Shape"_q,
					u"\u0424\u043E\u0440\u043C\u0430 \u043E\u0431\u043B\u043E\u0436\u043A\u0438"_q,
					std::move(shapes),
					-1,
					st::menuIconPhoto,
					kM3Orange,
					u"player cover shape avatar art"_q);
			}
			AddLocChoice(
				builder,
				u"exd/player_color_style"_q,
				u"player_color_style"_q,
				u"Dynamic Palette Source"_q,
				u"\u0418\u0441\u0442\u043E\u0447\u043D\u0438\u043A \u0434\u0438\u043D\u0430\u043C\u0438\u0447\u0435\u0441\u043A\u043E\u0439 \u043F\u0430\u043B\u0438\u0442\u0440\u044B"_q,
				{
					{ 0, u"Album Cover"_q, u"\u0426\u0432\u0435\u0442\u0430 \u043E\u0431\u043B\u043E\u0436\u043A\u0438"_q },
					{ 1, u"Theme / Monet"_q, u"\u0410\u043A\u0446\u0435\u043D\u0442 \u0442\u0435\u043C\u044B / Monet"_q },
				},
				0,
				st::menuIconPalette,
				kM3Amber,
				u"player dynamic palette color monet cover"_q);
			AddLocToggle(
				builder,
				u"exd/player_online_cover"_q,
				u"player_online_cover"_q,
				u"Fetch Online Cover Art"_q,
				u"\u0417\u0430\u0433\u0440\u0443\u0436\u0430\u0442\u044C \u043E\u0431\u043B\u043E\u0436\u043A\u0438 \u0438\u0437 \u0441\u0435\u0442\u0438"_q,
				u"Download high-resolution artwork when missing"_q,
				u"\u0421\u043A\u0430\u0447\u0438\u0432\u0430\u0442\u044C \u043E\u0431\u043B\u043E\u0436\u043A\u0438 \u0430\u043B\u044C\u0431\u043E\u043C\u043E\u0432 \u0432 \u0432\u044B\u0441\u043E\u043A\u043E\u043C \u043A\u0430\u0447\u0435\u0441\u0442\u0432\u0435"_q,
				true,
				st::menuIconDownload,
				kM3SkyBlue,
				u"player online cover art deezer high res"_q);
			builder.addSectionButton({
				.title = Localized(
					u"Media Carousel (in Appearance)"_q,
					u"\u041A\u0430\u0440\u0443\u0441\u0435\u043B\u044C \u043C\u0435\u0434\u0438\u0430 (\u0432 \u041E\u0444\u043E\u0440\u043C\u043B\u0435\u043D\u0438\u0438)"_q),
				.targetSection = ExdAppearanceId(),
				.icon = M3Icon(&st::menuIconPhoto, kM3Orange),
			});
		});

	// 2. Audio Player Seekbar (with live preview)
	AddCardSection(
		builder,
		Localized(
			u"Audio Seekbar"_q,
			u"\u041F\u043E\u043B\u043E\u0441\u0430 \u043F\u0435\u0440\u0435\u043C\u043E\u0442\u043A\u0438 \u0430\u0443\u0434\u0438\u043E"_q),
		[&] {
			AddLivePreview(
				builder,
				[] { return style::ConvertScale(54); },
				[](QPainter &p, QRect frame) {
					const auto wavy = ReadBool(u"player_wavy_seekbar"_q, true);
					const auto ind = ReadInt(u"player_seekbar_indicator"_q, 0, 0, 2);
					const auto mappedInd = (ind == 0) ? 1 : (ind == 1) ? 2 : 0;
					PaintSeekbarPreview(
						p,
						frame,
						wavy ? 3 : 2,
						ReadInt(u"player_wave_amplitude"_q, 4, 1, 12),
						ReadInt(u"player_seekbar_thickness"_q, 4, 2, 10),
						mappedInd);
				},
				{
					u"player_wavy_seekbar"_q,
					u"player_wave_amplitude"_q,
					u"player_wave_speed"_q,
					u"player_seekbar_thickness"_q,
					u"player_seekbar_indicator"_q,
				});
			AddLocToggle(
				builder,
				u"exd/player_wavy_seekbar"_q,
				u"player_wavy_seekbar"_q,
				u"Wavy Audio Seekbar"_q,
				u"\u0412\u043E\u043B\u043D\u043E\u043E\u0431\u0440\u0430\u0437\u043D\u0430\u044F \u043F\u043E\u043B\u043E\u0441\u0430 \u0430\u0443\u0434\u0438\u043E"_q,
				u"Animated Material 3 wavy playback bar"_q,
				u"\u0410\u043D\u0438\u043C\u0438\u0440\u043E\u0432\u0430\u043D\u043D\u0430\u044F \u0432\u043E\u043B\u043D\u0430 \u0432\u043E\u0441\u043F\u0440\u043E\u0438\u0437\u0432\u0435\u0434\u0435\u043D\u0438\u044F MD3"_q,
				true,
				st::menuIconSoundOn,
				kM3Green,
				u"player wavy seekbar audio wave"_q,
				[](bool) { Exd::Md3::RepaintAll(); });
			AddLocSlider(
				builder,
				u"exd/player_wave_amplitude"_q,
				u"player_wave_amplitude"_q,
				u"Audio Wave Amplitude"_q,
				u"\u0410\u043C\u043F\u043B\u0438\u0442\u0443\u0434\u0430 \u0432\u043E\u043B\u043D\u044B \u0430\u0443\u0434\u0438\u043E"_q,
				4, 1, 12,
				[](int v) { return QString::number(v) + u" px"_q; },
				u"player wave amplitude seekbar"_q);
			AddLocSlider(
				builder,
				u"exd/player_wave_speed"_q,
				u"player_wave_speed"_q,
				u"Audio Wave Speed"_q,
				u"\u0421\u043A\u043E\u0440\u043E\u0441\u0442\u044C \u0432\u043E\u043B\u043D\u044B \u0430\u0443\u0434\u0438\u043E"_q,
				6, 1, 20,
				[](int v) { return QString::number(v); },
				u"player wave speed seekbar"_q);
			AddLocSlider(
				builder,
				u"exd/player_seekbar_thickness"_q,
				u"player_seekbar_thickness"_q,
				u"Audio Seekbar Thickness"_q,
				u"\u0422\u043E\u043B\u0449\u0438\u043D\u0430 \u043F\u043E\u043B\u043E\u0441\u044B \u0430\u0443\u0434\u0438\u043E"_q,
				4, 2, 10,
				[](int v) { return QString::number(v) + u" px"_q; },
				u"player seekbar thickness height"_q);
			AddLocChoice(
				builder,
				u"exd/player_seekbar_indicator"_q,
				u"player_seekbar_indicator"_q,
				u"Audio Seekbar Indicator"_q,
				u"\u041F\u043E\u043B\u0437\u0443\u043D\u043E\u043A \u0430\u0443\u0434\u0438\u043E"_q,
				{
					{ 0, u"Circle"_q, u"\u041A\u0440\u0443\u0433"_q },
					{ 1, u"Bar (MD3)"_q, u"\u0427\u0435\u0440\u0442\u0430 (MD3)"_q },
					{ 2, u"Hidden"_q, u"\u0421\u043A\u0440\u044B\u0442"_q },
				},
				0,
				st::menuIconEdit,
				kM3Cyan,
				u"player seekbar indicator handle thumb"_q);
		});

	// 3. Video Seekbar (Gaps #22-#26) with live preview
	AddCardSection(
		builder,
		tr::lng_molten_video_seekbar(),
		[&] {
			AddLivePreview(
				builder,
				[] { return style::ConvertScale(54); },
				[](QPainter &p, QRect frame) {
					auto mode = ReadInt(u"video_seekbar_mode"_q, 0, 0, 3);
					if (mode == 0) {
						mode = ReadBool(u"player_wavy_seekbar"_q, true) ? 3 : 2;
					}
					PaintSeekbarPreview(
						p,
						frame,
						mode,
						ReadInt(u"video_wave_amplitude"_q, 4, 1, 12),
						ReadInt(u"video_seekbar_thickness"_q, 4, 2, 10),
						ReadInt(u"video_seekbar_indicator"_q, 1, 0, 2));
				},
				{
					u"video_seekbar_mode"_q,
					u"video_wave_amplitude"_q,
					u"video_wave_speed"_q,
					u"video_seekbar_thickness"_q,
					u"video_seekbar_indicator"_q,
					u"player_wavy_seekbar"_q,
				});
			AddLocChoice(
				builder,
				u"exd/video_seekbar_mode"_q,
				u"video_seekbar_mode"_q,
				u"Video Seekbar Style"_q,
				u"\u0421\u0442\u0438\u043B\u044C \u043F\u043E\u043B\u043E\u0441\u044B \u0432\u0438\u0434\u0435\u043E"_q,
				{
					{ 0, u"Follow Audio Player"_q, u"\u041A\u0430\u043A \u0432 \u0430\u0443\u0434\u0438\u043E\u043F\u043B\u0435\u0435\u0440\u0435"_q },
					{ 1, u"Default"_q, u"\u041F\u043E \u0443\u043C\u043E\u043B\u0447\u0430\u043D\u0438\u044E"_q },
					{ 2, u"Material 3"_q, u"Material 3"_q },
					{ 3, u"Wavy"_q, u"\u0412\u043E\u043B\u043D\u043E\u043E\u0431\u0440\u0430\u0437\u043D\u0430\u044F"_q },
				},
				0,
				st::menuIconVideoChat,
				kM3RoyalBlue,
				u"video seekbar mode wavy md3 default"_q,
				[](int) { Exd::Md3::RepaintAll(); });
			AddLocSlider(
				builder,
				u"exd/video_wave_amplitude"_q,
				u"video_wave_amplitude"_q,
				u"Video Wave Amplitude"_q,
				u"\u0410\u043C\u043F\u043B\u0438\u0442\u0443\u0434\u0430 \u0432\u043E\u043B\u043D\u044B \u0432\u0438\u0434\u0435\u043E"_q,
				4, 1, 12,
				[](int v) { return QString::number(v) + u" px"_q; },
				u"video wave amplitude seekbar"_q);
			AddLocSlider(
				builder,
				u"exd/video_wave_speed"_q,
				u"video_wave_speed"_q,
				u"Video Wave Speed"_q,
				u"\u0421\u043A\u043E\u0440\u043E\u0441\u0442\u044C \u0432\u043E\u043B\u043D\u044B \u0432\u0438\u0434\u0435\u043E"_q,
				6, 1, 20,
				[](int v) { return QString::number(v); },
				u"video wave speed seekbar"_q);
			AddLocSlider(
				builder,
				u"exd/video_seekbar_thickness"_q,
				u"video_seekbar_thickness"_q,
				u"Video Seekbar Thickness"_q,
				u"\u0422\u043E\u043B\u0449\u0438\u043D\u0430 \u043F\u043E\u043B\u043E\u0441\u044B \u0432\u0438\u0434\u0435\u043E"_q,
				4, 2, 10,
				[](int v) { return QString::number(v) + u" px"_q; },
				u"video seekbar thickness"_q);
			AddLocChoice(
				builder,
				u"exd/video_seekbar_indicator"_q,
				u"video_seekbar_indicator"_q,
				u"Video Seekbar Indicator"_q,
				u"\u041F\u043E\u043B\u0437\u0443\u043D\u043E\u043A \u043F\u0435\u0440\u0435\u043C\u043E\u0442\u043A\u0438 \u0432\u0438\u0434\u0435\u043E"_q,
				{
					{ 0, u"Hidden"_q, u"\u0421\u043A\u0440\u044B\u0442"_q },
					{ 1, u"Circle"_q, u"\u041A\u0440\u0443\u0433"_q },
					{ 2, u"Bar"_q, u"\u0427\u0435\u0440\u0442\u0430"_q },
				},
				1,
				st::menuIconEdit,
				kM3SkyBlue,
				u"video seekbar indicator handle thumb"_q,
				[](int) { Exd::Md3::RepaintAll(); });
		});

	// 4. Chat Media & Classic Player Seekbars (Gap #68)
	AddCardSection(
		builder,
		Localized(
			u"Chat Media & Classic Player Seekbars"_q,
			u"\u041F\u043E\u043B\u043E\u0441\u044B \u0432 \u0447\u0430\u0442\u0435 \u0438 \u043A\u043B\u0430\u0441\u0441\u0438\u0447\u0435\u0441\u043A\u043E\u043C \u043F\u043B\u0435\u0435\u0440\u0435"_q),
		[&] {
			AddLivePreview(
				builder,
				[] { return style::ConvertScale(54); },
				[](QPainter &p, QRect frame) {
					const auto styleIdx = ReadInt(u"media_seekbar_style"_q, 1, 0, 2);
					PaintSeekbarPreview(
						p,
						frame,
						styleIdx + 1,
						4,
						4,
						ReadInt(u"media_seekbar_indicator"_q, 1, 0, 2));
				},
				{
					u"chat_media_seekbar_enabled"_q,
					u"classic_player_seekbar_enabled"_q,
					u"media_seekbar_style"_q,
					u"media_seekbar_indicator"_q,
				});
			AddLocToggle(
				builder,
				u"exd/chat_media_seekbar_enabled"_q,
				u"chat_media_seekbar_enabled"_q,
				u"Chat Media Seekbar"_q,
				u"\u041F\u043E\u043B\u043E\u0441\u0430 \u043F\u0435\u0440\u0435\u043C\u043E\u0442\u043A\u0438 \u043C\u0435\u0434\u0438\u0430 \u0432 \u0447\u0430\u0442\u0435"_q,
				u"Enable styled seekbar on chat audio/video messages"_q,
				u"\u0418\u0441\u043F\u043E\u043B\u044C\u0437\u043E\u0432\u0430\u0442\u044C \u0441\u0442\u0438\u043B\u0438\u0437\u043E\u0432\u0430\u043D\u043D\u0443\u044E \u043F\u043E\u043B\u043E\u0441\u0443 \u0432 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F\u0445"_q,
				true,
				st::menuIconSoundOn,
				kM3Cyan,
				u"chat media seekbar enabled"_q,
				[](bool) { Exd::Md3::RepaintAll(); });
			AddLocToggle(
				builder,
				u"exd/classic_player_seekbar_enabled"_q,
				u"classic_player_seekbar_enabled"_q,
				u"Classic Player Seekbar"_q,
				u"\u041F\u043E\u043B\u043E\u0441\u0430 \u043A\u043B\u0430\u0441\u0441\u0438\u0447\u0435\u0441\u043A\u043E\u0433\u043E \u043F\u043B\u0435\u0435\u0440\u0430"_q,
				u"Apply styled seekbar inside the classic audio bar"_q,
				u"\u041F\u0440\u0438\u043C\u0435\u043D\u044F\u0442\u044C \u0441\u0442\u0438\u043B\u044C \u043A \u043A\u043B\u0430\u0441\u0441\u0438\u0447\u0435\u0441\u043A\u043E\u0439 \u043F\u0430\u043D\u0435\u043B\u0438 \u043F\u043B\u0435\u0435\u0440\u0430"_q,
				true,
				st::menuIconSoundOn,
				kM3Slate,
				u"classic player seekbar enabled"_q,
				[](bool) { Exd::Md3::RepaintAll(); });
			AddLocChoice(
				builder,
				u"exd/media_seekbar_style"_q,
				u"media_seekbar_style"_q,
				u"Media Seekbar Style"_q,
				u"\u0421\u0442\u0438\u043B\u044C \u043F\u043E\u043B\u043E\u0441\u044B \u043C\u0435\u0434\u0438\u0430"_q,
				{
					{ 0, u"Default"_q, u"\u041F\u043E \u0443\u043C\u043E\u043B\u0447\u0430\u043D\u0438\u044E"_q },
					{ 1, u"Material 3"_q, u"Material 3"_q },
					{ 2, u"Wavy"_q, u"\u0412\u043E\u043B\u043D\u043E\u043E\u0431\u0440\u0430\u0437\u043D\u0430\u044F"_q },
				},
				1,
				st::menuIconPalette,
				kM3Orange,
				u"media seekbar style wavy md3"_q,
				[](int) { Exd::Md3::RepaintAll(); });
			AddLocChoice(
				builder,
				u"exd/media_seekbar_indicator"_q,
				u"media_seekbar_indicator"_q,
				u"Media Seekbar Indicator"_q,
				u"\u041F\u043E\u043B\u0437\u0443\u043D\u043E\u043A \u043F\u043E\u043B\u043E\u0441\u044B \u043C\u0435\u0434\u0438\u0430"_q,
				{
					{ 0, u"Hidden"_q, u"\u0421\u043A\u0440\u044B\u0442"_q },
					{ 1, u"Circle"_q, u"\u041A\u0440\u0443\u0433"_q },
					{ 2, u"Bar"_q, u"\u0427\u0435\u0440\u0442\u0430"_q },
				},
				1,
				st::menuIconEdit,
				kM3Amber,
				u"media seekbar indicator handle"_q,
				[](int) { Exd::Md3::RepaintAll(); });
		});

	// 5. Crossfade (Gap #63)
	AddCardSection(
		builder,
		Localized(
			u"Crossfade"_q,
			u"\u041F\u043B\u0430\u0432\u043D\u044B\u0439 \u043F\u0435\u0440\u0435\u0445\u043E\u0434 (Crossfade)"_q),
		[&] {
			AddLocToggle(
				builder,
				u"exd/player_crossfade"_q,
				u"player_crossfade"_q,
				u"Enable Crossfade"_q,
				u"\u0412\u043A\u043B\u044E\u0447\u0438\u0442\u044C \u043F\u043B\u0430\u0432\u043D\u044B\u0439 \u043F\u0435\u0440\u0435\u0445\u043E\u0434"_q,
				u"Softly fade volume between tracks in the full player"_q,
				u"\u041F\u043B\u0430\u0432\u043D\u043E \u0441\u043D\u0438\u0436\u0430\u0442\u044C \u0438 \u043F\u043E\u0434\u043D\u0438\u043C\u0430\u0442\u044C \u0433\u0440\u043E\u043C\u043A\u043E\u0441\u0442\u044C \u043C\u0435\u0436\u0434\u0443 \u0442\u0440\u0435\u043A\u0430\u043C\u0438"_q,
				false,
				st::menuIconSoundOn,
				kM3Purple,
				u"player crossfade fade volume transition"_q);
			AddLocSlider(
				builder,
				u"exd/player_crossfade_duration"_q,
				u"player_crossfade_duration"_q,
				u"Total Crossfade Duration"_q,
				u"\u041E\u0431\u0449\u0430\u044F \u0434\u043B\u0438\u0442\u0435\u043B\u044C\u043D\u043E\u0441\u0442\u044C \u043F\u0435\u0440\u0435\u0445\u043E\u0434\u0430"_q,
				4, 0, 12,
				[](int v) { return QString::number(v) + u" s"_q; },
				u"player crossfade total duration"_q);
			AddLocSlider(
				builder,
				u"exd/player_crossfade_fade_out"_q,
				u"player_crossfade_fade_out"_q,
				u"Fade-Out Duration"_q,
				u"\u0414\u043B\u0438\u0442\u0435\u043B\u044C\u043D\u043E\u0441\u0442\u044C \u0437\u0430\u0442\u0443\u0445\u0430\u043D\u0438\u044F"_q,
				4, 0, 12,
				[](int v) { return QString::number(v) + u" s"_q; },
				u"player crossfade fade out"_q);
			AddLocSlider(
				builder,
				u"exd/player_crossfade_fade_in"_q,
				u"player_crossfade_fade_in"_q,
				u"Fade-In Duration"_q,
				u"\u0414\u043B\u0438\u0442\u0435\u043B\u044C\u043D\u043E\u0441\u0442\u044C \u043D\u0430\u0440\u0430\u0441\u0442\u0430\u043D\u0438\u044F"_q,
				3, 0, 12,
				[](int v) { return QString::number(v) + u" s"_q; },
				u"player crossfade fade in"_q);
		});

	// 6. Lyrics & Providers (Gaps #62, #64)
	AddCardSection(
		builder,
		Localized(
			u"Lyrics & Providers"_q,
			u"\u0422\u0435\u043A\u0441\u0442\u044B \u043F\u0435\u0441\u0435\u043D \u0438 \u043F\u0440\u043E\u0432\u0430\u0439\u0434\u0435\u0440\u044B"_q),
		[&] {
			AddLocToggle(
				builder,
				u"exd/player_lrclib_lyrics"_q,
				u"player_lrclib_lyrics"_q,
				u"Show Synced Karaoke Lyrics"_q,
				u"\u041F\u043E\u043A\u0430\u0437\u044B\u0432\u0430\u0442\u044C \u0442\u0435\u043A\u0441\u0442 \u043F\u0435\u0441\u043D\u0438"_q,
				u"Fetch time-synced lyrics inside the full player"_q,
				u"\u0417\u0430\u0433\u0440\u0443\u0436\u0430\u0442\u044C \u0441\u0438\u043D\u0445\u0440\u043E\u043D\u0438\u0437\u0438\u0440\u043E\u0432\u0430\u043D\u043D\u044B\u0439 \u043A\u0430\u0440\u0430\u043E\u043A\u0435-\u0442\u0435\u043A\u0441\u0442"_q,
				true,
				st::menuIconChats,
				kM3Green,
				u"player lyrics karaoke synced lrclib"_q);
			AddLocToggle(
				builder,
				u"exd/player_lyrics_translate"_q,
				u"player_lyrics_translate"_q,
				u"Translate Lyrics"_q,
				u"\u041F\u0435\u0440\u0435\u0432\u043E\u0434 \u0442\u0435\u043A\u0441\u0442\u0430 \u043F\u0435\u0441\u043D\u0438"_q,
				u"Show translated lines below original lyrics"_q,
				u"\u041F\u043E\u043A\u0430\u0437\u044B\u0432\u0430\u0442\u044C \u043F\u0435\u0440\u0435\u0432\u043E\u0434 \u043F\u043E\u0434 \u043E\u0440\u0438\u0433\u0438\u043D\u0430\u043B\u044C\u043D\u044B\u043C\u0438 \u0441\u0442\u0440\u043E\u043A\u0430\u043C\u0438"_q,
				false,
				st::menuIconTranslate,
				kM3RoyalBlue,
				u"player lyrics translate translation"_q);
			AddLocToggle(
				builder,
				u"exd/player_lyrics_romanize"_q,
				u"player_lyrics_romanize"_q,
				u"Romanize Lyrics"_q,
				u"\u0422\u0440\u0430\u043D\u0441\u043B\u0438\u0442\u0435\u0440\u0430\u0446\u0438\u044F \u0442\u0435\u043A\u0441\u0442\u0430"_q,
				u"Show Latin transliteration for Cyrillic lyrics"_q,
				u"\u041F\u043E\u043A\u0430\u0437\u044B\u0432\u0430\u0442\u044C \u0442\u0440\u0430\u043D\u0441\u043B\u0438\u0442\u0435\u0440\u0430\u0446\u0438\u044E \u0434\u043B\u044F \u043A\u0438\u0440\u0438\u043B\u043B\u0438\u0446\u044B"_q,
				false,
				st::menuIconEdit,
				kM3Cyan,
				u"player lyrics romanize transliteration"_q);
			AddLocChoice(
				builder,
				u"exd/player_lyrics_style"_q,
				u"player_lyrics_style"_q,
				u"Lyrics Style"_q,
				u"\u0421\u0442\u0438\u043B\u044C \u043E\u0442\u043E\u0431\u0440\u0430\u0436\u0435\u043D\u0438\u044F \u0442\u0435\u043A\u0441\u0442\u0430"_q,
				{
					{ 0, u"Standard"_q, u"\u0421\u0442\u0430\u043D\u0434\u0430\u0440\u0442\u043D\u044B\u0439"_q },
					{ 1, u"Karaoke Pill"_q, u"\u041F\u043B\u0430\u0448\u043A\u0430 \u043A\u0430\u0440\u0430\u043E\u043A\u0435"_q },
					{ 2, u"Centered Highlight"_q, u"\u041F\u043E \u0446\u0435\u043D\u0442\u0440\u0443 \u0441 \u043F\u043E\u0434\u0441\u0432\u0435\u0442\u043A\u043E\u0439"_q },
					{ 3, u"Minimal"_q, u"\u041C\u0438\u043D\u0438\u043C\u0430\u043B\u0438\u0437\u043C"_q },
				},
				0,
				st::menuIconPalette,
				kM3Purple,
				u"player lyrics style karaoke pill minimal"_q);
			AddLocToggle(
				builder,
				u"exd/player_lyrics_split_roles"_q,
				u"player_lyrics_split_roles"_q,
				u"Split Vocal Roles"_q,
				u"\u0420\u0430\u0437\u0434\u0435\u043B\u044F\u0442\u044C \u043F\u0430\u0440\u0442\u0438\u0438 \u0438 \u0440\u043E\u043B\u0438"_q,
				u"Highlight duet, chorus, and backing vocal markers"_q,
				u"\u0412\u044B\u0434\u0435\u043B\u044F\u0442\u044C \u0434\u0443\u044D\u0442\u044B, \u043F\u0440\u0438\u043F\u0435\u0432\u044B \u0438 \u0431\u044D\u043A-\u0432\u043E\u043A\u0430\u043B"_q,
				false,
				st::menuIconGroups,
				kM3Orange,
				u"player lyrics split roles duet"_q);
			AddLocToggle(
				builder,
				u"exd/player_lyrics_tap_to_seek"_q,
				u"player_lyrics_tap_to_seek"_q,
				u"Tap Line to Seek"_q,
				u"\u041F\u0435\u0440\u0435\u043C\u043E\u0442\u043A\u0430 \u043F\u043E \u043A\u043B\u0438\u043A\u0443 \u043D\u0430 \u0441\u0442\u0440\u043E\u043A\u0443"_q,
				u"Click any synced lyric line to jump playback"_q,
				u"\u041D\u0430\u0436\u0438\u043C\u0430\u0439\u0442\u0435 \u043D\u0430 \u0441\u0442\u0440\u043E\u043A\u0443 \u0434\u043B\u044F \u043F\u0435\u0440\u0435\u0445\u043E\u0434\u0430 \u043A \u043C\u043E\u043C\u0435\u043D\u0442\u0443"_q,
				true,
				st::menuIconForward,
				kM3SkyBlue,
				u"player lyrics tap click seek jump"_q);
			AddLocChoice(
				builder,
				u"exd/player_lyrics_align"_q,
				u"player_lyrics_align"_q,
				u"Lyrics Alignment"_q,
				u"\u0412\u044B\u0440\u0430\u0432\u043D\u0438\u0432\u0430\u043D\u0438\u0435 \u0442\u0435\u043A\u0441\u0442\u0430"_q,
				{
					{ 0, u"Left"_q, u"\u0421\u043B\u0435\u0432\u0430"_q },
					{ 1, u"Center"_q, u"\u041F\u043E \u0446\u0435\u043D\u0442\u0440\u0443"_q },
				},
				1,
				st::menuIconReorder,
				kM3Slate,
				u"player lyrics alignment left center"_q);
			AddLocChoice(
				builder,
				u"exd/player_lyrics_size"_q,
				u"player_lyrics_size"_q,
				u"Lyrics Font Size"_q,
				u"\u0420\u0430\u0437\u043C\u0435\u0440 \u0448\u0440\u0438\u0444\u0442\u0430 \u0442\u0435\u043A\u0441\u0442\u0430"_q,
				{
					{ 0, u"Normal"_q, u"\u041E\u0431\u044B\u0447\u043D\u044B\u0439"_q },
					{ 1, u"Large"_q, u"\u041A\u0440\u0443\u043F\u043D\u044B\u0439"_q },
					{ 2, u"Huge"_q, u"\u041E\u0433\u0440\u043E\u043C\u043D\u044B\u0439"_q },
				},
				1,
				st::menuIconEdit,
				kM3Amber,
				u"player lyrics size font"_q);
			AddLocToggle(
				builder,
				u"exd/player_lyrics_autoscroll"_q,
				u"player_lyrics_autoscroll"_q,
				u"Auto-Scroll Lyrics"_q,
				u"\u0410\u0432\u0442\u043E\u043F\u0440\u043E\u043A\u0440\u0443\u0442\u043A\u0430 \u043A\u0430\u0440\u0430\u043E\u043A\u0435"_q,
				u"Keep active line centered automatically"_q,
				u"\u0410\u0432\u0442\u043E\u043C\u0430\u0442\u0438\u0447\u0435\u0441\u043A\u0438 \u043F\u0440\u043E\u043A\u0440\u0443\u0447\u0438\u0432\u0430\u0442\u044C \u043A \u0442\u0435\u043A\u0443\u0449\u0435\u0439 \u0441\u0442\u0440\u043E\u043A\u0435"_q,
				true,
				st::menuIconDownload,
				kM3Cyan,
				u"player lyrics autoscroll"_q);
			AddLocToggle(
				builder,
				u"exd/player_lyrics_blur"_q,
				u"player_lyrics_blur"_q,
				u"Fade Inactive Lines"_q,
				u"\u041F\u0440\u0438\u0433\u043B\u0443\u0448\u0430\u0442\u044C \u043D\u0435\u0430\u043A\u0442\u0438\u0432\u043D\u044B\u0435 \u0441\u0442\u0440\u043E\u043A\u0438"_q,
				u"Softly dim lines far from current position"_q,
				u"\u0417\u0430\u0442\u0435\u043C\u043D\u044F\u0442\u044C \u0441\u0442\u0440\u043E\u043A\u0438 \u0432\u0434\u0430\u043B\u0438 \u043E\u0442 \u0442\u0435\u043A\u0443\u0449\u0435\u0439"_q,
				false,
				st::menuIconFave,
				kM3Slate,
				u"player lyrics blur fade dim"_q);
			AddLocChoice(
				builder,
				u"exd/player_lyrics_source"_q,
				u"player_lyrics_source"_q,
				u"Primary Lyrics Source"_q,
				u"\u041E\u0441\u043D\u043E\u0432\u043D\u043E\u0439 \u0438\u0441\u0442\u043E\u0447\u043D\u0438\u043A \u0442\u0435\u043A\u0441\u0442\u043E\u0432"_q,
				{
					{ 0, u"Auto (Priority Order)"_q, u"\u0410\u0432\u0442\u043E (\u043F\u043E \u043F\u0440\u0438\u043E\u0440\u0438\u0442\u0435\u0442\u0443)"_q },
					{ 1, u"LRCLib"_q, u"LRCLib"_q },
					{ 2, u"NetEase"_q, u"NetEase"_q },
					{ 3, u"BetterLyrics"_q, u"BetterLyrics"_q },
				},
				0,
				st::menuIconSearch,
				kM3Green,
				u"player lyrics source primary auto lrclib netease betterlyrics"_q);
			builder.addButton({
				.id = u"exd/player_lyrics_provider_order"_q,
				.title = Localized(
					u"Provider Priority Order"_q,
					u"\u041F\u043E\u0440\u044F\u0434\u043E\u043A \u043F\u0440\u043E\u0432\u0430\u0439\u0434\u0435\u0440\u043E\u0432"_q),
				.icon = M3Icon(&st::menuIconReorder, kM3RoyalBlue),
				.label = rpl::single(FormatOrderSummary())
					| rpl::then(
						Config().changes()
						| rpl::filter([](const QString &k) {
							return k == u"player_lyrics_provider_order"_q;
						})
						| rpl::map([] { return FormatOrderSummary(); })),
				.onClick = [=] {
					if (controller) {
						ShowProviderOrderBox(controller);
					}
				},
				.keywords = { u"lyrics"_q, u"provider"_q, u"priority"_q, u"order"_q },
			});
			RegisterPlayerEntry(
				u"exd/player_lyrics_provider_order"_q,
				u"Provider Priority Order"_q,
				u"\u041F\u043E\u0440\u044F\u0434\u043E\u043A \u043F\u0440\u043E\u0432\u0430\u0439\u0434\u0435\u0440\u043E\u0432"_q,
				u"lyrics provider priority order lrclib netease betterlyrics kugou paxsenix lyricsplus zemer"_q);
			struct ProviderDef {
				QString id;
				QString name;
				bool def;
			};
			const std::vector<ProviderDef> providers = {
				{ u"lrclib"_q, u"LRCLib"_q, true },
				{ u"netease"_q, u"NetEase"_q, true },
				{ u"betterlyrics"_q, u"BetterLyrics"_q, true },
				{ u"kugou"_q, u"KuGou"_q, false },
				{ u"paxsenix"_q, u"Paxsenix"_q, false },
				{ u"lyricsplus"_q, u"LyricsPlus"_q, false },
				{ u"zemer"_q, u"Zemer"_q, false },
			};
			for (const auto &prov : providers) {
				AddLocToggle(
					builder,
					u"exd/player_lyrics_provider_"_q + prov.id,
					u"player_lyrics_provider_"_q + prov.id,
					prov.name,
					prov.name,
					QString(),
					QString(),
					prov.def,
					st::menuIconInfo,
					kM3Slate,
					u"lyrics provider "_q + prov.id);
			}
		});

	// 7. Mini Player (Gap #65 — all 11 options)
	AddCardSection(
		builder,
		Localized(
			u"Mini Player"_q,
			u"\u041C\u0438\u043D\u0438-\u043F\u043B\u0435\u0435\u0440"_q),
		[&] {
			AddReactiveToggle(
				builder,
				u"exd/molten_md3_mini_player"_q,
				u"md3_mini_player"_q,
				tr::lng_molten_md3_mini_player(),
				M3Icon(&st::menuIconSoundOn, kM3Cyan),
				[](bool) { Exd::Md3::RepaintAll(); },
				{ u"mini"_q, u"player"_q, u"md3"_q });
			AddLocToggle(
				builder,
				u"exd/player_mini_wavy"_q,
				u"player_mini_wavy"_q,
				u"Wavy Progress Bar"_q,
				u"\u0412\u043E\u043B\u043D\u043E\u043E\u0431\u0440\u0430\u0437\u043D\u044B\u0439 \u043F\u0440\u043E\u0433\u0440\u0435\u0441\u0441"_q,
				u"Use wavy seekbar in the mini player"_q,
				u"\u0412\u043E\u043B\u043D\u043E\u043E\u0431\u0440\u0430\u0437\u043D\u0430\u044F \u043F\u043E\u043B\u043E\u0441\u0430 \u0432 \u043C\u0438\u043D\u0438-\u043F\u043B\u0435\u0435\u0440\u0435"_q,
				true,
				st::menuIconSoundOn,
				kM3Green,
				u"mini player wavy progress"_q,
				[](bool) { Exd::Md3::RepaintAll(); });
			AddLocChoice(
				builder,
				u"exd/player_mini_cover_shape"_q,
				u"player_mini_cover_shape"_q,
				u"Mini Cover Shape"_q,
				u"\u0424\u043E\u0440\u043C\u0430 \u043E\u0431\u043B\u043E\u0436\u043A\u0438 \u043C\u0438\u043D\u0438-\u043F\u043B\u0435\u0435\u0440\u0430"_q,
				{
					{ -1, u"Rounded Rect"_q, u"\u0421\u043A\u0440\u0443\u0433\u043B\u0451\u043D\u043D\u044B\u0439 \u043A\u0432\u0430\u0434\u0440\u0430\u0442"_q },
					{ 0, u"Circle"_q, u"\u041A\u0440\u0443\u0433"_q },
					{ 1, u"Squircle"_q, u"\u0421\u043A\u0432\u0438\u0440\u043A\u043B"_q },
					{ 2, u"Square"_q, u"\u041A\u0432\u0430\u0434\u0440\u0430\u0442"_q },
				},
				-1,
				st::menuIconPhoto,
				kM3Orange,
				u"mini player cover shape"_q,
				[](int) { Exd::Md3::RepaintAll(); });
			AddLocChoice(
				builder,
				u"exd/player_mini_pos"_q,
				u"player_mini_pos"_q,
				u"Mini Player Position"_q,
				u"\u041F\u043E\u043B\u043E\u0436\u0435\u043D\u0438\u0435 \u043C\u0438\u043D\u0438-\u043F\u043B\u0435\u0435\u0440\u0430"_q,
				{
					{ 0, u"Top"_q, u"\u0421\u0432\u0435\u0440\u0445\u0443"_q },
					{ 1, u"Bottom"_q, u"\u0421\u043D\u0438\u0437\u0443"_q },
					{ 2, u"Floating"_q, u"\u041F\u043B\u0430\u0432\u0430\u044E\u0449\u0438\u0439"_q },
				},
				0,
				st::menuIconPin,
				kM3RoyalBlue,
				u"mini player position top bottom floating"_q,
				[](int) { Exd::Md3::RepaintAll(); });
			AddLocToggle(
				builder,
				u"exd/player_mini_show_prev"_q,
				u"player_mini_show_prev"_q,
				u"Show Previous Button"_q,
				u"\u041A\u043D\u043E\u043F\u043A\u0430 \u00AB\u041D\u0430\u0437\u0430\u0434\u00BB"_q,
				QString(),
				QString(),
				true,
				st::menuIconCancel,
				kM3Slate,
				u"mini player previous button"_q,
				[](bool) { Exd::Md3::RepaintAll(); });
			AddLocToggle(
				builder,
				u"exd/player_mini_show_next"_q,
				u"player_mini_show_next"_q,
				u"Show Next Button"_q,
				u"\u041A\u043D\u043E\u043F\u043A\u0430 \u00AB\u0412\u043F\u0435\u0440\u0451\u0434\u00BB"_q,
				QString(),
				QString(),
				true,
				st::menuIconForward,
				kM3Slate,
				u"mini player next button"_q,
				[](bool) { Exd::Md3::RepaintAll(); });
			AddLocToggle(
				builder,
				u"exd/player_mini_show_close"_q,
				u"player_mini_show_close"_q,
				u"Show Close Button"_q,
				u"\u041A\u043D\u043E\u043F\u043A\u0430 \u0437\u0430\u043A\u0440\u044B\u0442\u0438\u044F"_q,
				QString(),
				QString(),
				true,
				st::menuIconDelete,
				kM3Coral,
				u"mini player close button"_q,
				[](bool) { Exd::Md3::RepaintAll(); });
			AddLocToggle(
				builder,
				u"exd/player_mini_show_progress"_q,
				u"player_mini_show_progress"_q,
				u"Show Progress Bar"_q,
				u"\u041F\u043E\u043A\u0430\u0437\u044B\u0432\u0430\u0442\u044C \u043F\u0440\u043E\u0433\u0440\u0435\u0441\u0441-\u0431\u0430\u0440"_q,
				QString(),
				QString(),
				true,
				st::menuIconSoundOn,
				kM3Cyan,
				u"mini player show progress bar"_q,
				[](bool) { Exd::Md3::RepaintAll(); });
			AddLocToggle(
				builder,
				u"exd/player_mini_blur"_q,
				u"player_mini_blur"_q,
				u"Blur Background"_q,
				u"\u0420\u0430\u0437\u043C\u044B\u0442\u044B\u0439 \u0444\u043E\u043D"_q,
				u"Apply translucent blur behind the mini player"_q,
				u"\u041F\u0440\u043E\u0437\u0440\u0430\u0447\u043D\u043E\u0435 \u0440\u0430\u0437\u043C\u044B\u0442\u0438\u0435 \u0444\u043E\u043D\u0430 \u043C\u0438\u043D\u0438-\u043F\u043B\u0435\u0435\u0440\u0430"_q,
				false,
				st::menuIconPalette,
				kM3Purple,
				u"mini player blur glass"_q,
				[](bool) { Exd::Md3::RepaintAll(); });
			AddLocToggle(
				builder,
				u"exd/player_mini_compact"_q,
				u"player_mini_compact"_q,
				u"Compact Mode"_q,
				u"\u041A\u043E\u043C\u043F\u0430\u043A\u0442\u043D\u044B\u0439 \u0440\u0435\u0436\u0438\u043C"_q,
				u"Use a slimmer height for the mini player bar"_q,
				u"\u0423\u043C\u0435\u043D\u044C\u0448\u0435\u043D\u043D\u0430\u044F \u0432\u044B\u0441\u043E\u0442\u0430 \u043C\u0438\u043D\u0438-\u043F\u043B\u0435\u0435\u0440\u0430"_q,
				false,
				st::menuIconManage,
				kM3Amber,
				u"mini player compact height slim"_q,
				[](bool) { Exd::Md3::RepaintAll(); });
			AddLocToggle(
				builder,
				u"exd/player_mini_marquee"_q,
				u"player_mini_marquee"_q,
				u"Marquee Title Scrolling"_q,
				u"\u0411\u0435\u0433\u0443\u0449\u0430\u044F \u0441\u0442\u0440\u043E\u043A\u0430 \u043D\u0430\u0437\u0432\u0430\u043D\u0438\u044F"_q,
				u"Scroll long track titles smoothly"_q,
				u"\u041F\u043B\u0430\u0432\u043D\u043E \u043F\u0440\u043E\u043A\u0440\u0443\u0447\u0438\u0432\u0430\u0442\u044C \u0434\u043B\u0438\u043D\u043D\u044B\u0435 \u043D\u0430\u0437\u0432\u0430\u043D\u0438\u044F"_q,
				true,
				st::menuIconEdit,
				kM3SkyBlue,
				u"mini player marquee scroll title"_q,
				[](bool) { Exd::Md3::RepaintAll(); });
		});

	// 8. SongRec Music Recognition (Gap #66)
	AddCardSection(
		builder,
		tr::lng_molten_songrec_title(),
		[&] {
			AddLocToggle(
				builder,
				u"exd/songrec_enabled"_q,
				u"songrec_enabled"_q,
				u"Enable Music Recognition"_q,
				u"\u0412\u043A\u043B\u044E\u0447\u0438\u0442\u044C \u0440\u0430\u0441\u043F\u043E\u0437\u043D\u0430\u0432\u0430\u043D\u0438\u0435 \u043C\u0443\u0437\u044B\u043A\u0438"_q,
				u"Identify tracks via Shazam acoustic fingerprint or AudD"_q,
				u"\u041E\u043F\u0440\u0435\u0434\u0435\u043B\u0435\u043D\u0438\u0435 \u0442\u0440\u0435\u043A\u043E\u0432 \u0447\u0435\u0440\u0435\u0437 Shazam \u0438 AudD"_q,
				true,
				st::menuIconSearch,
				kM3SkyBlue,
				u"songrec shazam audd recognition music"_q);
			AddLocToggle(
				builder,
				u"exd/songrec_background_recognition"_q,
				u"songrec_background_recognition"_q,
				u"Background Recognition"_q,
				u"\u0424\u043E\u043D\u043E\u0432\u043E\u0435 \u0440\u0430\u0441\u043F\u043E\u0437\u043D\u0430\u0432\u0430\u043D\u0438\u0435"_q,
				u"Continue identifying audio while minimized"_q,
				u"\u041F\u0440\u043E\u0434\u043E\u043B\u0436\u0430\u0442\u044C \u0440\u0430\u0441\u043F\u043E\u0437\u043D\u0430\u0432\u0430\u043D\u0438\u0435 \u0432 \u0444\u043E\u043D\u0435"_q,
				false,
				st::menuIconSoundOn,
				kM3RoyalBlue,
				u"songrec background recognition"_q);
			AddLocToggle(
				builder,
				u"exd/songrec_fetch_cover"_q,
				u"songrec_fetch_cover"_q,
				u"Fetch Cover Art for Results"_q,
				u"\u0417\u0430\u0433\u0440\u0443\u0436\u0430\u0442\u044C \u043E\u0431\u043B\u043E\u0436\u043A\u0438 \u0440\u0435\u0437\u0443\u043B\u044C\u0442\u0430\u0442\u043E\u0432"_q,
				u"Automatically download album covers for recognized tracks"_q,
				u"\u0410\u0432\u0442\u043E\u043C\u0430\u0442\u0438\u0447\u0435\u0441\u043A\u0438 \u0441\u043A\u0430\u0447\u0438\u0432\u0430\u0442\u044C \u043E\u0431\u043B\u043E\u0436\u043A\u0438 \u043D\u0430\u0439\u0434\u0435\u043D\u043D\u044B\u0445 \u0442\u0440\u0435\u043A\u043E\u0432"_q,
				true,
				st::menuIconPhoto,
				kM3Orange,
				u"songrec fetch cover artwork"_q);
			AddLocToggle(
				builder,
				u"exd/songrec_online_artwork"_q,
				u"songrec_online_artwork"_q,
				u"Online Artwork Fallback"_q,
				u"\u0420\u0435\u0437\u0435\u0440\u0432\u043D\u044B\u0439 \u043F\u043E\u0438\u0441\u043A \u043E\u0431\u043B\u043E\u0436\u0435\u043A \u0432 \u0441\u0435\u0442\u0438"_q,
				QString(),
				QString(),
				true,
				st::menuIconDownload,
				kM3Cyan,
				u"songrec online artwork fallback"_q);
			AddLocChoice(
				builder,
				u"exd/songrec_provider"_q,
				u"songrec_provider"_q,
				u"Recognition Provider"_q,
				u"\u041F\u0440\u043E\u0432\u0430\u0439\u0434\u0435\u0440 \u0440\u0430\u0441\u043F\u043E\u0437\u043D\u0430\u0432\u0430\u043D\u0438\u044F"_q,
				{
					{ 0, u"Auto (Shazam + AudD)"_q, u"\u0410\u0432\u0442\u043E (Shazam + AudD)"_q },
					{ 1, u"Shazam"_q, u"Shazam"_q },
					{ 2, u"AudD"_q, u"AudD"_q },
				},
				0,
				st::menuIconSearch,
				kM3Green,
				u"songrec provider shazam audd auto"_q);
			RegisterPlayerEntry(
				u"exd/songrec_audd_token"_q,
				u"AudD API Token"_q,
				u"\u0422\u043E\u043A\u0435\u043D AudD API"_q,
				u"songrec audd api token key"_q);
			const auto maskAuddToken = [] {
				const auto raw = ReadString(u"songrec_audd_token"_q, QString());
				if (raw.isEmpty()) {
					return LocalizedNow(
						u"Not set"_q,
						u"\u041D\u0435 \u0437\u0430\u0434\u0430\u043D"_q);
				}
				return (raw.size() <= 4)
					? LocalizedNow(u"Set"_q, u"\u0417\u0430\u0434\u0430\u043D"_q)
					: (u"****"_q + raw.right(4));
			};
			builder.addButton({
				.id = u"exd/songrec_audd_token"_q,
				.title = Localized(
					u"AudD API Token"_q,
					u"\u0422\u043E\u043A\u0435\u043D AudD API"_q),
				.icon = M3Icon(&st::menuIconLock, kM3Amber),
				.label = rpl::single(maskAuddToken())
					| rpl::then(
						Config().changes()
						| rpl::filter([](const QString &k) {
							return k == u"songrec_audd_token"_q;
						})
						| rpl::map(maskAuddToken)),
				.onClick = [=] {
					if (controller) {
						ShowStringBox(
							controller,
							u"songrec_audd_token"_q,
							Localized(
								u"AudD API Token"_q,
								u"\u0422\u043E\u043A\u0435\u043D AudD API"_q),
							Localized(
								u"Enter token from audd.io"_q,
								u"\u0412\u0432\u0435\u0434\u0438\u0442\u0435 \u0442\u043E\u043A\u0435\u043D audd.io"_q));
					}
				},
				.keywords = { u"songrec"_q, u"audd"_q, u"token"_q, u"key"_q },
			});
			builder.addButton({
				.id = u"exd/songrec_test_mic"_q,
				.title = Localized(
					u"Test Recognition (Microphone)"_q,
					u"\u0422\u0435\u0441\u0442 \u0440\u0430\u0441\u043F\u043E\u0437\u043D\u0430\u0432\u0430\u043D\u0438\u044F (\u043C\u0438\u043A\u0440\u043E\u0444\u043E\u043D)"_q),
				.icon = M3Icon(&st::menuIconSoundSelect, kM3Green),
				.onClick = [=] {
					if (controller) {
						Exd::SongRec::RecognizeFromMic(controller);
					}
				},
				.keywords = { u"songrec"_q, u"test"_q, u"mic"_q, u"microphone"_q },
			});
			builder.addButton({
				.id = u"exd/songrec_test_playback"_q,
				.title = Localized(
					u"Recognize Current Playback"_q,
					u"\u0420\u0430\u0441\u043F\u043E\u0437\u043D\u0430\u0442\u044C \u0442\u0435\u043A\u0443\u0449\u0438\u0439 \u0442\u0440\u0435\u043A"_q),
				.icon = M3Icon(&st::menuIconSoundOn, kM3SkyBlue),
				.onClick = [=] {
					if (controller) {
						Exd::SongRec::RecognizeCurrentPlayback(controller);
					}
				},
				.keywords = { u"songrec"_q, u"test"_q, u"playback"_q },
			});
		});
}

} // namespace Settings::ExdUi
