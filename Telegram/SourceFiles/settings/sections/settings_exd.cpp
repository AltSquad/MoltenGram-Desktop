#include "settings/sections/settings_exd.h"
#include "settings/sections/settings_exd_common.h"

#include "api/api_common.h"
#include "apiwrap.h"
#include "base/call_delayed.h"
#include "base/event_filter.h"
#include "core/application.h"
#include "core/deep_links/deep_links_settings.h"
#include "core/file_utilities.h"
#include "core/version.h"
#include "data/data_channel.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "data/stickers/data_custom_emoji.h"
#include "exd/exd_badges.h"
#include "exd/exd_changelog.h"
#include "exd/exd_navigation.h"
#include "exd/exd_plugin_trust.h"
#include "exd/exd_plugins.h"
#include "exd/exd_plugins_ui.h"
#include "exd/exd_update.h"
#include "exd/exd_update_box.h"
#include "exd/exd_wide_box.h"
#include "exd/molten_icon_packs.h"
#include "history/history.h"
#include "info/profile/info_profile_emoji_status_panel.h"
#include "lang/lang_instance.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "mainwindow.h"
#include "settings/sections/settings_main.h"
#include "settings/settings_common_session.h"
#include "settings/settings_faq_suggestions.h"
#include "ui/basic_click_handlers.h"
#include "ui/boxes/confirm_box.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/effects/animations.h"
#include "ui/layers/generic_box.h"
#include "ui/new_badges.h"
#include "ui/painter.h"
#include "ui/search_field_controller.h"
#include "ui/text/text_utilities.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/shadow.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/main_window.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_chat.h"
#include "styles/style_chat_style.h"
#include "styles/style_edit_peer_members.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

#include <QtCore/QRegularExpression>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainterPath>

not_null<Ui::RpWidget*> AddInnerToggle(
	not_null<Ui::VerticalLayout*> container,
	const style::SettingsButton &st,
	std::vector<not_null<Ui::AbstractCheckView*>> innerCheckViews,
	not_null<Ui::SlideWrap<>*> wrap,
	rpl::producer<QString> buttonLabel,
	std::optional<QString> locked,
	Settings::IconDescriptor &&icon);

namespace Settings::ExdUi {
namespace {

using namespace Builder;

std::vector<SearchEntry> &RegistryStorage() {
	static auto entries = std::vector<SearchEntry>();
	return entries;
}

class SliderPopup final {
public:
	SliderPopup(
		not_null<QWidget*> slider,
		std::vector<int> values,
		Fn<QSize(int)> size,
		Fn<void(QPainter&, QRect, int)> paint)
	: _slider(slider)
	, _size(std::move(size))
	, _paint(std::move(paint)) {
		for (const auto value : values) {
			_maxSize = _maxSize.expandedTo(_size(value));
		}
	}

	void show(int value) {
		_value = value;
		ensureWidget();
		if (!_shown) {
			reposition();
		}
		_widget->show();
		_widget->raise();
		_widget->update();
		if (!_shown) {
			_shown = true;
			_animation.start(
				[=] { _widget->update(); },
				0.,
				1.,
				st::slideWrapDuration);
		}
	}

	void hide() {
		if (!_shown || !_widget) {
			return;
		}
		_shown = false;
		_animation.start([=] {
			_widget->update();
			if (!_shown && !_animation.animating()) {
				_widget->hide();
			}
		}, 1., 0., st::slideWrapDuration);
	}

private:
	void ensureWidget() {
		if (_widget && _widget->parentWidget() == _slider->window()) {
			return;
		}
		_widget = std::make_unique<Ui::RpWidget>(_slider->window());
		_widget->setAttribute(Qt::WA_TransparentForMouseEvents);
		_widget->paintRequest() | rpl::on_next([=] {
			paintPopup();
		}, _widget->lifetime());
	}

	void reposition() {
		const auto shadow = st::boxRoundShadow.extend;
		const auto pad = style::ConvertScale(12);
		const auto outer = QSize(
			_maxSize.width() + 2 * pad + shadow.left() + shadow.right(),
			_maxSize.height() + 2 * pad + shadow.top() + shadow.bottom());
		const auto window = _widget->parentWidget();
		const auto anchor = _slider->mapTo(
			window,
			QPoint(_slider->width() / 2, 0));
		const auto gap = style::ConvertScale(8);
		const auto left = std::clamp(
			anchor.x() - outer.width() / 2,
			0,
			std::max(window->width() - outer.width(), 0));
		auto top = anchor.y() - outer.height() - gap;
		if (top < 0) {
			top = anchor.y() + _slider->height() + gap;
		}
		top = std::clamp(
			top,
			0,
			std::max(window->height() - outer.height(), 0));
		_widget->setGeometry(left, top, outer.width(), outer.height());
	}

	void paintPopup() {
		auto p = QPainter(_widget.get());
		p.setOpacity(_animation.value(_shown ? 1. : 0.));
		const auto inner = _widget->rect().marginsRemoved(
			st::boxRoundShadow.extend);
		Ui::Shadow::paint(p, inner, _widget->width(), st::boxRoundShadow);
		auto hq = PainterHighQualityEnabler(p);
		p.setPen(Qt::NoPen);
		p.setBrush(st::boxBg);
		p.drawRoundedRect(inner, st::boxRadius, st::boxRadius);
		const auto pad = style::ConvertScale(12);
		const auto area = inner.marginsRemoved({ pad, pad, pad, pad });
		const auto size = _size(_value);
		const auto content = QRect(
			area.x() + (area.width() - size.width()) / 2,
			area.y() + area.height() - size.height(),
			size.width(),
			size.height());
		_paint(p, content, _value);
	}

	not_null<QWidget*> _slider;
	Fn<QSize(int)> _size;
	Fn<void(QPainter&, QRect, int)> _paint;
	std::unique_ptr<Ui::RpWidget> _widget;
	Ui::Animations::Simple _animation;
	QSize _maxSize;
	int _value = 0;
	bool _shown = false;

};

[[nodiscard]] style::margins PreviewMargin() {
	return style::Md3Grouped()
		? style::margins()
		: st::exdPreviewPadding;
}

[[nodiscard]] QRect PaintPreviewCard(
		QPainter &p,
		not_null<Ui::RpWidget*> widget) {
	if (style::Md3Grouped()) {
		widget->setProperty("md3GroupedRow", true);
		Ui::PaintGroupedRow(p, widget, st::windowBg->c, false);
		const auto inset = style::ConvertScale(10);
		return widget->rect().marginsRemoved({ inset, 0, inset, 0 });
	}
	const auto frame = widget->rect();
	p.setBrush(st::boxDividerBg);
	const auto radius = st::exdCardRadius;
	p.drawRoundedRect(frame, radius, radius);
	return frame;
}

[[nodiscard]] QString NormalizeQuery(QString text) {
	text = text.toLower();
	text.replace(QChar(0x0451), QChar(0x0435));
	return text;
}

[[nodiscard]] QStringList QueryWords(const QString &text) {
	static const auto split = QRegularExpression(u"[^\\p{L}\\p{N}]+"_q);
	return NormalizeQuery(text).split(split, Qt::SkipEmptyParts);
}

[[nodiscard]] const std::vector<QStringList> &SynonymGroups() {
	static const auto result = std::vector<QStringList>{
		{ u"скры"_q, u"спрят"_q, u"убра"_q, u"hide"_q, u"hidden"_q },
		{ u"телефон"_q, u"номер"_q, u"phone"_q, u"number"_q },
		{ u"секунд"_q, u"second"_q, u"время"_q, u"time"_q },
		{ u"перев"_q, u"translat"_q, u"язык"_q, u"language"_q },
		{ u"эмодзи"_q, u"emoji"_q, u"смайл"_q },
		{ u"стикер"_q, u"sticker"_q },
		{ u"прокси"_q, u"proxy"_q, u"сеть"_q, u"network"_q, u"tor"_q, u"тор"_q },
		{ u"загруз"_q, u"скач"_q, u"выгруз"_q, u"download"_q, u"upload"_q },
		{ u"уведом"_q, u"notif"_q, u"звук"_q, u"sound"_q },
		{ u"тем"_q, u"theme"_q, u"цвет"_q, u"color"_q, u"monet"_q, u"amoled"_q },
		{ u"стекл"_q, u"glass"_q, u"liquid"_q, u"размыт"_q, u"blur"_q },
		{ u"иконк"_q, u"значок"_q, u"icon"_q, u"logo"_q },
		{ u"аватар"_q, u"avatar"_q, u"скругл"_q, u"corner"_q, u"shape"_q },
		{ u"папк"_q, u"вкладк"_q, u"folder"_q, u"tab"_q, u"chip"_q },
		{ u"архив"_q, u"archive"_q },
		{ u"стример"_q, u"streamer"_q, u"stream"_q },
		{ u"плагин"_q, u"plugin"_q, u"hook"_q, u"moltenhook"_q },
		{ u"нейросет"_q, u"gpt"_q, u"gemini"_q, u"model"_q, u"ai"_q, u"ии"_q },
		{ u"речь"_q, u"голос"_q, u"voice"_q, u"stt"_q, u"vosk"_q, u"transcrib"_q },
		{ u"обнов"_q, u"update"_q, u"ota"_q, u"beta"_q, u"canary"_q },
		{ u"бейдж"_q, u"галочк"_q, u"badge"_q, u"verif"_q },
		{ u"сообщен"_q, u"message"_q },
		{ u"участник"_q, u"member"_q, u"participant"_q },
		{ u"ответ"_q, u"цитат"_q, u"reply"_q, u"quote"_q },
		{ u"вычисл"_q, u"калькул"_q, u"формул"_q, u"math"_q, u"calc"_q },
		{ u"плеер"_q, u"player"_q, u"музык"_q, u"music"_q, u"lyrics"_q, u"seekbar"_q },
		{ u"приват"_q, u"privacy"_q, u"призрак"_q, u"ghost"_q, u"удален"_q, u"deleted"_q, u"ayu"_q },
		{ u"облак"_q, u"cloud"_q, u"sync"_q, u"синхр"_q },
		{ u"резерв"_q, u"экспорт"_q, u"импорт"_q, u"сброс"_q,
			u"backup"_q, u"export"_q, u"import"_q, u"reset"_q },
		{ u"жест"_q, u"двойн"_q, u"gesture"_q, u"double"_q, u"swipe"_q },
		{ u"реакц"_q, u"reaction"_q },
		{ u"шрифт"_q, u"font"_q, u"ndot"_q },
		{ u"меню"_q, u"кнопк"_q, u"menu"_q, u"button"_q },
		{ u"лент"_q, u"feed"_q },
		{ u"погод"_q, u"weather"_q, u"pill"_q, u"pillstack"_q },
		{ u"qr"_q, u"кьюар"_q },
		{ u"гиф"_q, u"gif"_q },
		{ u"фаб"_q, u"fab"_q },
	};
	return result;
}

[[nodiscard]] QStringList ExpandWord(const QString &word) {
	auto result = QStringList{ word };
	for (const auto &group : SynonymGroups()) {
		const auto hit = ranges::any_of(group, [&](const QString &stem) {
			return word.startsWith(stem)
				|| (word.size() >= 3 && stem.startsWith(word));
		});
		if (hit) {
			for (const auto &stem : group) {
				if (!result.contains(stem)) {
					result.push_back(stem);
				}
			}
		}
	}
	return result;
}

[[nodiscard]] int EditDistance(const QString &a, const QString &b) {
	const auto n = int(a.size());
	const auto m = int(b.size());
	auto prev2 = std::vector<int>(m + 1);
	auto prev = std::vector<int>(m + 1);
	auto cur = std::vector<int>(m + 1);
	for (auto j = 0; j <= m; ++j) {
		prev[j] = j;
	}
	for (auto i = 1; i <= n; ++i) {
		cur[0] = i;
		for (auto j = 1; j <= m; ++j) {
			const auto cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
			cur[j] = std::min({
				prev[j] + 1,
				cur[j - 1] + 1,
				prev[j - 1] + cost,
			});
			if (i > 1
				&& j > 1
				&& a[i - 1] == b[j - 2]
				&& a[i - 2] == b[j - 1]) {
				cur[j] = std::min(cur[j], prev2[j - 2] + 1);
			}
		}
		prev2 = prev;
		prev = cur;
	}
	return prev[m];
}

[[nodiscard]] bool FuzzyPrefix(const QString &word, const QString &term) {
	if (word.size() < 4) {
		return false;
	}
	const auto allowed = (word.size() >= 7) ? 2 : 1;
	for (auto delta = -1; delta <= 1; ++delta) {
		const auto length = int(word.size()) + delta;
		if (length <= 0 || length > term.size()) {
			continue;
		}
		if (EditDistance(word, term.left(length)) <= allowed) {
			return true;
		}
	}
	return false;
}

struct SearchMatch {
	SearchEntry entry;
	int score = 0;
	QStringList matched;
};

[[nodiscard]] std::optional<SearchMatch> MatchEntry(
		const SearchEntry &entry,
		const QStringList &words) {
	auto terms = QueryWords(entry.title);
	terms += QueryWords(entry.subtitle);
	terms += QueryWords(entry.keywords);
	if (!entry.controlId.isEmpty()) {
		terms += QueryWords(
			QString(entry.controlId).replace('_', ' ').replace('/', ' '));
	}
	auto result = SearchMatch{ .entry = entry };
	for (const auto &word : words) {
		auto best = 0;
		auto stem = QString();
		const auto expanded = ExpandWord(word);
		for (const auto &term : terms) {
			if (term.startsWith(word)) {
				best = 3;
				stem = word;
				break;
			}
			for (const auto &synonym : expanded) {
				if (synonym != word && term.startsWith(synonym)) {
					if (best < 2) {
						best = 2;
						stem = synonym;
					}
				}
			}
			if (best < 1 && FuzzyPrefix(word, term)) {
				best = 1;
				stem = term.left(word.size());
			}
		}
		if (!best) {
			return std::nullopt;
		}
		result.score += best;
		result.matched.push_back(stem);
	}
	return result;
}

[[nodiscard]] TextWithEntities HighlightTitle(
		const QString &title,
		const QStringList &stems) {
	auto result = TextWithEntities{ title };
	const auto normalized = NormalizeQuery(title);
	for (const auto &stem : stems) {
		if (stem.isEmpty()) {
			continue;
		}
		auto from = 0;
		while (true) {
			const auto index = normalized.indexOf(stem, from);
			if (index < 0) {
				break;
			}
			const auto boundary = !index
				|| !normalized[index - 1].isLetterOrNumber();
			if (boundary) {
				result.entities.push_back(EntityInText(
					EntityType::Bold,
					index,
					int(stem.size())));
				break;
			}
			from = index + 1;
		}
	}
	return result;
}

[[nodiscard]] QString EntryPath(Type section) {
	const auto &registry = Builder::SearchRegistry::Instance();
	const auto root = tr::lng_exd_title(tr::now);
	auto parts = registry.sectionPath(section).split(u" > "_q);
	const auto index = parts.indexOf(root);
	if (index >= 0) {
		parts = parts.mid(index + 1);
	}
	return parts.join(u" \x203A "_q);
}

void EnsureBaselineSearchEntries() {
	static auto initialized = false;
	if (initialized) {
		return;
	}
	initialized = true;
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
	add(u"General / Основные"_q, u"Basics, updates, speed, storage, badges"_q,
		u"general basics rounding seconds zalgo speed storage badges diagnostics crash"_q, ExdGeneralId());
	add(u"Appearance / Оформление"_q, u"Themes, Monet, glass, fonts, folders, player"_q,
		u"appearance monet amoled theme preset icons list items"_q, ExdAppearanceId());
	add(u"Liquid Glass / Жидкое стекло"_q, u"Optics, tint, blur, surfaces, bubbles"_q,
		u"glass liquid frosted blur refraction bubbles tint"_q, ExdGlassId());
	add(u"Fonts / Шрифты"_q, u"Custom fonts, system fonts, Ndot, preview"_q,
		u"font fonts ttf otf ndot system header body mono snow"_q, ExdFontsId());
	add(u"QR Studio / QR-код"_q, u"MD3 QR card, dot style, logo, colors"_q,
		u"qr code md3 logo dots squircle"_q, ExdQrId());
	add(u"Avatar Shapes / Формы аватаров"_q, u"MD3 expressive avatar shapes"_q,
		u"avatar shape squircle clover circle"_q, ExdAvatarShapesId());
	add(u"Chip Folders / Папки-чипы"_q, u"Folder chips, shapes, animation, spacing"_q,
		u"chip folder tabs shape animation padding"_q, ExdChipFoldersId());
	add(u"Floating Action Button (FAB)"_q, u"MD3 FAB studio, colors, sub-buttons"_q,
		u"fab floating action button speed dial"_q, ExdFabId());
	add(u"PillStack / Пилюли"_q, u"Status badges, telemetry, weather, market"_q,
		u"pill pillstack status badge telemetry market"_q, ExdPillStackId());
	add(u"Weather / Погода"_q, u"PillStack weather location and units"_q,
		u"weather location city coords temperature"_q, ExdWeatherId());
	add(u"Player & Seekbars / Плеер и прогресс"_q, u"Full player, mini player, wavy seekbar, lyrics, SongRec"_q,
		u"player mini seekbar wavy lyrics crossfade songrec playlist"_q, ExdPlayerId());
	add(u"Hide Elements / Скрыть элементы"_q, u"Clean up UI elements across app"_q,
		u"hide elements button bar tab camera trending"_q, ExdHideElementsId());
	add(u"Chats / Чаты"_q, u"Stickers, gestures, messages, links, tools"_q,
		u"chats messages stickers emoji gestures replies radar url cleaner"_q, ExdChatsId());
	add(u"Menus & Buttons / Меню и кнопки"_q, u"Message, chat, action bar and profile menus"_q,
		u"menu menus buttons context action bar delete profile"_q, ExdMenusButtonsId());
	add(u"Channel Feed / Лента каналов"_q, u"Feed menu, unread counter, archive, avatars"_q,
		u"feed channel unread archived subscriptions avatars"_q, ExdFeedId());
	add(u"Media & Camera / Медиа и камера"_q, u"HD photos, seek step, voice & playback"_q,
		u"media photo video hd seek pause original quality"_q, ExdMediaCameraId());
	add(u"Voice Changer / Изменение голоса"_q, u"Real-time voice effects & presets"_q,
		u"voice changer audio pitch effect mic"_q, ExdVoiceChangerId());
	add(u"Inline Math / Вычисления"_q, u"Math formulas and converters in input"_q,
		u"math calc formula converter inline"_q, ExdInlineMathId());
	add(u"Privacy & Security / Приватность"_q, u"Ghost mode, deleted/edit history, TTL, protection"_q,
		u"privacy ghost deleted edits ttl bypass streamer phone capture"_q, ExdPrivacyId());
	add(u"Tor Proxy / Встроенный Tor"_q, u"Tor routing, bridges, diagnostics"_q,
		u"tor onion proxy bridge exit country anonymity"_q, ExdTorId());
	add(u"Device Spoof / Подмена устройства"_q, u"Session and device fingerprint presets"_q,
		u"device spoof session model system preset"_q, ExdDeviceSpoofId());
	add(u"AI & Translate / ИИ и перевод"_q, u"AI assistant, translator, speech-to-text"_q,
		u"ai translate translator speech stt vosk gemini llm catalog"_q, ExdAiHubId());
	add(u"AI Chat / Чат с ИИ"_q, u"AI assistant providers, model, role, temperature"_q,
		u"ai chat gemini openai anthropic ollama model temperature"_q, ExdAiChatId());
	add(u"Translator / Переводчик"_q, u"Translate provider, API keys, target & skip languages"_q,
		u"translate translator deepl google yandex baidu llm target skip"_q, ExdTranslateId());
	add(u"Plugins / Плагины"_q, u"Summary, safe mode, guard level, MoltenHook, manager"_q,
		u"plugins plugin manager safe mode guard moltenhook engine sdk"_q, ExdPluginsId());
	add(u"Profile Styling / Оформление профиля"_q, u"Custom emoji status and bio display"_q,
		u"profile styling emoji status bio"_q, ExdProfileStylingId());
	add(u"Network & Speed / Сеть и скорость"_q, u"Download/upload boost, ws-proxy, DNS"_q,
		u"network speed boost download upload ws proxy dns ipv6"_q, ExdNetworkId());
	add(u"Updates / Обновления"_q, u"Check updates, channel, auto-update, changelog"_q,
		u"updates ota beta canary auto update changelog badges"_q, ExdUpdatesId());
	add(u"Cloud Sync / Облачная синхронизация"_q, u"Upload, restore, clear cloud settings"_q,
		u"cloud sync telegram backup upload restore"_q, ExdCloudId());
	add(u"Other / Другое"_q, u"Cloud sync, backup, experimental, danger zone"_q,
		u"other backup migration presets premium ads default client reset"_q, ExdOtherId());
	add(u"Support / Поддержка"_q, u"Badges, developer, channel, source code"_q,
		u"support badge developer github website channel"_q, ExdSupportId());
}

void FillSearchResults(
		not_null<Ui::VerticalLayout*> container,
		not_null<Window::SessionController*> controller,
		Fn<void(Type)> showOther,
		const std::vector<Type> &sections,
		const QString &query) {
	container->clear();
	const auto words = QueryWords(query);
	if (words.isEmpty()) {
		container->resizeToWidth(container->width());
		return;
	}
	EnsureBaselineSearchEntries();
	auto matches = std::vector<SearchMatch>();
	auto seen = std::vector<QString>();
	const auto tryAdd = [&](const SearchEntry &entry) {
		if (!ranges::contains(sections, entry.sectionId)) {
			return;
		}
		const auto dedup = QString::number(quintptr(entry.sectionId.get()))
			+ '|'
			+ (entry.controlId.isEmpty() ? entry.title.toLower() : entry.controlId);
		if (ranges::contains(seen, dedup)) {
			return;
		}
		if (auto match = MatchEntry(entry, words)) {
			seen.push_back(dedup);
			matches.push_back(std::move(*match));
		}
	};
	const auto &registry = Builder::SearchRegistry::Instance();
	for (const auto &entry : registry.collectAll(&controller->session())) {
		if (entry.id.isEmpty()) {
			continue;
		}
		tryAdd({
			.title = entry.title,
			.subtitle = EntryPath(entry.section),
			.keywords = entry.keywords.join(' '),
			.sectionId = entry.section,
			.controlId = entry.id,
		});
	}
	for (const auto &entry : RegisteredSearchEntries()) {
		tryAdd(entry);
	}
	ranges::stable_sort(matches, ranges::greater(), &SearchMatch::score);
	if (matches.empty()) {
		container->add(
			object_ptr<Ui::FlatLabel>(
				container,
				tr::lng_search_tab_no_results(),
				st::settingsSearchNoResults),
			st::settingsSearchNoResultsPadding);
	}
	const auto &st = st::exdButtonWithSubtitle;
	for (const auto &match : matches | ranges::views::take(40)) {
		const auto entry = match.entry;
		const auto key = entry.controlId.startsWith(u"exd/"_q)
			? entry.controlId.mid(u"exd/"_q.size())
			: QString();
		const auto toggle = !key.isEmpty() && Exd::IsBoolKey(key);
		const auto button = container->add(object_ptr<Ui::SettingsButton>(
			container,
			rpl::single(QString()),
			st));
		const auto title = Ui::CreateChild<Ui::FlatLabel>(
			button,
			st::exdSearchTitle);
		title->setMarkedText(HighlightTitle(entry.title, match.matched));
		title->setAttribute(Qt::WA_TransparentForMouseEvents);
		title->show();
		const auto subText = entry.subtitle.isEmpty()
			? EntryPath(entry.sectionId)
			: entry.subtitle;
		const auto path = Ui::CreateChild<Ui::FlatLabel>(
			button,
			subText,
			st::exdSubtitle);
		path->setAttribute(Qt::WA_TransparentForMouseEvents);
		path->show();
		button->widthValue(
		) | rpl::on_next([=, &st](int width) {
			const auto toggleSpace = toggle
				? (st.toggleSkip + st.toggle.width + st.toggle.border * 2)
				: 0;
			const auto available = std::max(
				width - st.padding.left() - st.padding.right() - toggleSpace,
				st::exdSubtitle.minWidth);
			title->resizeToWidth(available);
			path->resizeToWidth(available);
			title->moveToLeft(st.padding.left(), st.padding.top(), width);
			path->moveToLeft(
				st.padding.left(),
				st.padding.top() + title->height() + st::exdSubtitleSkip,
				width);
			const auto contentHeight = title->height()
				+ st::exdSubtitleSkip
				+ path->height();
			const auto baseHeight = st.height
				+ st::exdSubtitleSkip
				+ st::exdSubtitle.style.font->height;
			const auto extra = std::max(contentHeight - baseHeight, 0);
			auto padding = st.padding;
			padding.setBottom(padding.bottom() + extra);
			if (button->height() != padding.top() + st.height + padding.bottom()) {
				button->setPaddingOverride(padding);
			}
		}, button->lifetime());
		if (toggle) {
			button->toggleOn(rpl::single(Exd::Bool(key)));
			button->toggledChanges(
			) | rpl::on_next([=](bool value) {
				Config().setBool(key, value);
			}, button->lifetime());
		} else {
			button->setClickedCallback([=] {
				crl::on_main(controller, [=] {
					if (!entry.controlId.isEmpty()) {
						controller->setHighlightControlId(entry.controlId);
					}
					showOther(entry.sectionId);
				});
			});
		}
		const auto menu = button->lifetime().make_state<
			base::unique_qptr<Ui::PopupMenu>>();
		base::install_event_filter(button, [=](not_null<QEvent*> e) {
			if (e->type() != QEvent::ContextMenu) {
				return base::EventFilterResult::Continue;
			}
			*menu = base::make_unique_q<Ui::PopupMenu>(
				button,
				st::popupMenuWithIcons);
			(*menu)->addAction(tr::lng_exd_search_go(tr::now), [=] {
				crl::on_main(controller, [=] {
					if (!entry.controlId.isEmpty()) {
						controller->setHighlightControlId(entry.controlId);
					}
					showOther(entry.sectionId);
				});
			}, &st::menuIconSettings);
			if (!entry.controlId.isEmpty()) {
				(*menu)->addAction(tr::lng_context_copy_link(tr::now), [=] {
					const auto link = Core::DeepLinks::SettingsDeepLink(
						entry.sectionId,
						entry.controlId);
					if (!link.isEmpty()) {
						QGuiApplication::clipboard()->setText(link);
						controller->showToast(tr::lng_exd_search_link_copied(
							tr::now));
					}
				}, &st::menuIconLink);
			}
			(*menu)->popup(QCursor::pos());
			return base::EventFilterResult::Cancel;
		});
	}
	container->resizeToWidth(container->width());
}

} // namespace

bool IsRuLocale() {
	return Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
}

QString LocalizedNow(const QString &en, const QString &ru) {
	return IsRuLocale() ? ru : en;
}

rpl::producer<QString> Localized(const QString &en, const QString &ru) {
	return rpl::single(LocalizedNow(en, ru));
}

Exd::Config &Config() {
	return Exd::Config::Instance();
}

IconDescriptor M3Icon(const style::icon *icon, const M3Pair &colors) {
	return IconDescriptor{
		.icon = icon,
		.m3ColorTop = QColor(colors.r1, colors.g1, colors.b1),
		.m3ColorBottom = QColor(colors.r2, colors.g2, colors.b2),
	};
}

void RegisterSearchEntry(SearchEntry entry) {
	if (entry.title.isEmpty() || !entry.sectionId) {
		return;
	}
	auto &storage = RegistryStorage();
	for (auto &existing : storage) {
		if (existing.sectionId == entry.sectionId
			&& existing.controlId == entry.controlId
			&& existing.title == entry.title) {
			existing = std::move(entry);
			return;
		}
	}
	storage.push_back(std::move(entry));
}

void ClearRegisteredSearchEntries() {
	RegistryStorage().clear();
}

std::vector<SearchEntry> RegisteredSearchEntries() {
	return RegistryStorage();
}

void AddAbout(SectionBuilder &builder, rpl::producer<QString> text) {
	builder.addAbout(std::move(text));
}

void AddCardSection(
		SectionBuilder &builder,
		rpl::producer<QString> title,
		FnMut<void()> body,
		rpl::producer<QString> about) {
	builder.addSkip();
	builder.addSubsectionTitle(std::move(title));
	builder.card(std::move(body));
	if (about) {
		AddAbout(builder, std::move(about));
	}
}

void AddToggle(
		SectionBuilder &builder,
		const QString &key,
		rpl::producer<QString> title,
		QStringList keywords,
		rpl::producer<QString> subtitle,
		bool longSubtitle,
		const style::icon *icon,
		std::optional<M3Pair> m3Colors) {
	Q_UNUSED(longSubtitle);
	const auto withSubtitle = bool(subtitle);
	const auto &subtitleSt = icon
		? st::exdButtonWithSubtitleIcon
		: st::exdButtonWithSubtitle;
	auto descriptor = IconDescriptor{ icon };
	if (icon && m3Colors) {
		descriptor = M3Icon(icon, *m3Colors);
	}
	const auto button = builder.addButton({
		.id = u"exd/"_q + key,
		.title = std::move(title),
		.st = (withSubtitle
			? &subtitleSt
			: icon
			? nullptr
			: &st::settingsButtonNoIcon),
		.icon = std::move(descriptor),
		.toggled = rpl::single(Exd::Bool(key)),
		.keywords = std::move(keywords),
	});
	if (button && withSubtitle) {
		const auto label = Ui::CreateChild<Ui::FlatLabel>(
			button,
			std::move(subtitle),
			st::exdSubtitle);
		label->setAttribute(Qt::WA_TransparentForMouseEvents);
		const auto &st = subtitleSt;
		button->widthValue(
		) | rpl::on_next([=, &st](int width) {
			const auto toggleSpace = st.toggleSkip
				+ st.toggle.width
				+ st.toggle.border * 2;
			label->resizeToWidth(std::max(
				width - st.padding.left() - st.padding.right() - toggleSpace,
				st::exdSubtitle.minWidth));
			label->moveToLeft(
				st.padding.left(),
				st.padding.top() + st.height + st::exdSubtitleSkip,
				width);
			const auto extra = std::max(
				label->height() - st::exdSubtitle.style.font->height,
				0);
			auto padding = st.padding;
			padding.setBottom(padding.bottom() + extra);
			if (button->height() != padding.top() + st.height + padding.bottom()) {
				button->setPaddingOverride(padding);
			}
		}, label->lifetime());
	}
	if (button) {
		const auto controller = builder.controller();
		button->toggledValue(
		) | rpl::on_next([=](bool value) {
			const auto changed = (Exd::Bool(key) != value);
			Config().setBool(key, value);
			static const auto restart = QStringList{
				u"hide_stories"_q,
				u"sender_mini_avatars"_q,
				u"local_premium"_q,
			};
			if (changed && controller && restart.contains(key)) {
				controller->show(Ui::MakeConfirmBox({
					.text = tr::lng_exd_restart_required(),
					.confirmed = [] { Core::Restart(); },
					.confirmText = tr::lng_exd_restart(),
				}));
			}
		}, button->lifetime());
	}
}

void AddIconToggle(
		SectionBuilder &builder,
		const QString &key,
		rpl::producer<QString> title,
		const style::icon &icon,
		QStringList keywords,
		std::optional<M3Pair> m3Colors) {
	AddToggle(
		builder,
		key,
		std::move(title),
		std::move(keywords),
		nullptr,
		false,
		&icon,
		m3Colors);
}

void AddReactiveToggle(
		SectionBuilder &builder,
		const QString &id,
		const QString &key,
		rpl::producer<QString> title,
		IconDescriptor icon,
		Fn<void(bool)> onChanged,
		QStringList keywords) {
	const auto button = builder.addButton({
		.id = id,
		.title = std::move(title),
		.icon = std::move(icon),
		.toggled = Config().boolChanges(key),
		.keywords = std::move(keywords),
	});
	if (button) {
		button->toggledChanges(
		) | rpl::on_next([=](bool value) {
			if (Exd::Bool(key) != value) {
				Config().setBool(key, value);
				if (onChanged) {
					onChanged(value);
				}
			}
		}, button->lifetime());
	}
}

void AddCoreToggle(
		SectionBuilder &builder,
		const QString &id,
		rpl::producer<QString> title,
		Fn<bool()> get,
		Fn<void(bool)> set) {
	const auto button = builder.addButton({
		.id = u"exd/"_q + id,
		.title = std::move(title),
		.st = &st::settingsButtonNoIcon,
		.toggled = rpl::single(get()),
	});
	if (button) {
		button->toggledValue(
		) | rpl::filter([=](bool value) {
			return value != get();
		}) | rpl::on_next([=](bool value) {
			set(value);
			Core::App().saveSettingsDelayed();
		}, button->lifetime());
	}
}

void AddChoice(
		SectionBuilder &builder,
		const QString &key,
		const Phrase &title,
		std::vector<const Phrase*> options,
		QStringList keywords,
		Fn<void(QPainter&, QRect, int)> paintOption,
		const style::icon *icon,
		rpl::producer<bool> shown,
		std::optional<M3Pair> m3Colors) {
	const auto controller = builder.controller();
	const auto optionText = [=](int index) {
		return (index >= 0 && index < int(options.size()))
			? (*options[index])(tr::now)
			: QString();
	};
	auto descriptor = IconDescriptor{ icon };
	if (icon && m3Colors) {
		descriptor = M3Icon(icon, *m3Colors);
	}
	builder.addButton({
		.id = u"exd/"_q + key,
		.title = title(),
		.st = icon ? nullptr : &st::settingsButtonNoIcon,
		.icon = std::move(descriptor),
		.label = Config().intChanges(key) | rpl::map(optionText),
		.onClick = [=] {
			auto texts = std::vector<QString>();
			for (auto i = 0; i != int(options.size()); ++i) {
				texts.push_back(optionText(i));
			}
			Exd::Plugins::ShowBoxInPluginsWindow(controller, Box([=](not_null<Ui::GenericBox*> box) {
				SingleChoiceBox(box, {
					.title = title(),
					.options = texts,
					.initialSelection = Exd::Int(key),
					.callback = [=](int index) {
						Config().setInt(key, index);
					},
				});
				if (!paintOption) {
					return;
				}
				const auto layout = box->verticalLayout();
				auto index = 0;
				for (auto i = 0; i != layout->count(); ++i) {
					const auto radio = dynamic_cast<Ui::Radiobutton*>(
						layout->widgetAt(i).get());
					if (!radio) {
						continue;
					}
					const auto value = index++;
					const auto preview = Ui::CreateChild<Ui::RpWidget>(
						layout.get());
					preview->setAttribute(Qt::WA_TransparentForMouseEvents);
					rpl::combine(
						radio->geometryValue(),
						layout->widthValue()
					) | rpl::on_next([=](QRect geometry, int outer) {
						const auto width = style::ConvertScale(120);
						preview->setGeometry(
							outer - st::boxPadding.right() - width,
							geometry.y(),
							width,
							geometry.height());
						preview->raise();
					}, preview->lifetime());
					preview->paintRequest(
					) | rpl::on_next([=] {
						auto p = QPainter(preview);
						paintOption(p, preview->rect(), value);
					}, preview->lifetime());
					preview->show();
				}
			}));
		},
		.keywords = std::move(keywords),
		.shown = std::move(shown),
	});
}

void AddValueChoice(
		SectionBuilder &builder,
		const QString &key,
		const Phrase &title,
		std::vector<int> values,
		Fn<QString(int)> text,
		QStringList keywords) {
	const auto controller = builder.controller();
	builder.addButton({
		.id = u"exd/"_q + key,
		.title = title(),
		.st = &st::settingsButtonNoIcon,
		.label = Config().intChanges(key) | rpl::map(text),
		.onClick = [=] {
			auto texts = std::vector<QString>();
			auto selected = 0;
			const auto current = Exd::Int(key);
			for (auto i = 0; i != int(values.size()); ++i) {
				texts.push_back(text(values[i]));
				if (values[i] == current) {
					selected = i;
				}
			}
			controller->show(Box([=](not_null<Ui::GenericBox*> box) {
				SingleChoiceBox(box, {
					.title = title(),
					.options = texts,
					.initialSelection = selected,
					.callback = [=](int index) {
						Config().setInt(key, values[index]);
					},
				});
			}));
		},
		.keywords = std::move(keywords),
	});
}

void AddLink(
		SectionBuilder &builder,
		const QString &id,
		rpl::producer<QString> title,
		const QString &label,
		const QString &url,
		IconDescriptor icon) {
	builder.addButton({
		.id = u"exd/"_q + id,
		.title = std::move(title),
		.icon = std::move(icon),
		.label = rpl::single(label),
		.onClick = [=] { UrlClickHandler::Open(url); },
	});
}

void AddSlider(
		SectionBuilder &builder,
		const QString &key,
		const Phrase &title,
		std::vector<int> values,
		std::vector<const Phrase*> captions,
		Fn<QString(int)> text,
		bool withTitle,
		Fn<QSize(int)> previewSize,
		Fn<void(QPainter&, QRect, int)> previewPaint) {
	const auto controller = builder.controller();
	if (withTitle) {
		builder.add([=](const WidgetContext &ctx) {
			return SectionBuilder::WidgetToAdd{
				.widget = object_ptr<Ui::FlatLabel>(
					ctx.container,
					title(),
					st::defaultSubsectionTitle),
				.margin = st::defaultSubsectionTitlePadding,
			};
		});
	}
	builder.addControl({
		.factory = [=](not_null<Ui::VerticalLayout*> container) {
			auto result = object_ptr<Ui::VerticalLayout>(container);
			const auto raw = result.data();
			Ui::SetupGroupedRowBackground(raw);
			auto labelWidth = 0;
			for (const auto value : values) {
				labelWidth = std::max(
					labelWidth,
					st::settingsScaleLabel.style.font->width(text(value)));
			}
			const auto skip = st::normalFont->spacew * 2;
			auto sliderWithLabel = MakeSliderWithLabel(
				raw,
				st::settingsScale,
				st::settingsScaleLabel,
				skip,
				labelWidth,
				true);
			raw->add(
				std::move(sliderWithLabel.widget),
				st::settingsBigScalePadding);
			const auto slider = sliderWithLabel.slider;
			const auto label = sliderWithLabel.label;
			slider->setMaterialStyle(Exd::Md3::Sliders());

			const auto current = Exd::Int(key);
			auto index = 0;
			for (auto i = 0; i != int(values.size()); ++i) {
				if (std::abs(values[i] - current)
					< std::abs(values[index] - current)) {
					index = i;
				}
			}
			label->setText(text(values[index]));
			const auto applied = raw->lifetime().make_state<int>(current);
			const auto popup = previewPaint
				? raw->lifetime().make_state<SliderPopup>(
					slider,
					values,
					previewSize,
					previewPaint)
				: nullptr;
			slider->setPseudoDiscrete(
				int(values.size()),
				[=](int i) { return values[i]; },
				values[index],
				[=](int value) {
					label->setText(text(value));
					if (popup) {
						popup->show(value);
					} else {
						Config().setInt(key, value);
					}
				},
				[=](int value) {
					label->setText(text(value));
					Config().setInt(key, value);
					if (popup) {
						popup->hide();
					}
					static const auto restart = QStringList{
						u"bubble_radius"_q,
					};
					if (value != *applied
						&& controller
						&& restart.contains(key)) {
						*applied = value;
						controller->show(Ui::MakeConfirmBox({
							.text = tr::lng_exd_restart_required(),
							.confirmed = [] { Core::Restart(); },
							.confirmText = tr::lng_exd_restart(),
						}));
					}
				});

			const auto padding = st::settingsBigScalePadding;
			const auto row = raw->add(
				object_ptr<Ui::FixedHeightWidget>(
					raw,
					st::slowmodeLabel.font->height),
				QMargins(
					padding.left(),
					0,
					padding.right() + labelWidth + skip,
					padding.bottom()));
			const auto count = int(captions.size());
			for (auto i = 0; i != count; ++i) {
				const auto caption = Ui::CreateChild<Ui::LabelSimple>(
					row,
					st::slowmodeLabel,
					(*captions[i])(tr::now));
				rpl::combine(
					row->widthValue(),
					caption->widthValue()
				) | rpl::on_next([=](int outer, int inner) {
					const auto seek = st::settingsScale.seekSize.width();
					const auto available = outer - seek;
					const auto center = (count > 1)
						? (seek / 2 + available * i / (count - 1))
						: (outer / 2);
					const auto left = (i == 0)
						? 0
						: (i == count - 1)
						? (outer - inner)
						: (center - inner / 2);
					caption->moveToLeft(left, 0, outer);
				}, caption->lifetime());
			}
			return result;
		},
		.id = u"exd/"_q + key,
		.title = title(),
	});
}

void AddSwitchGroup(
		SectionBuilder &builder,
		const QString &id,
		const Phrase &title,
		std::vector<GroupEntry> entries) {
	builder.addControl({
		.factory = [=](not_null<Ui::VerticalLayout*> container) {
			auto result = object_ptr<Ui::VerticalLayout>(container);
			const auto raw = result.data();
			auto wrap = object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
				raw,
				object_ptr<Ui::VerticalLayout>(raw));
			const auto inner = wrap->entity();
			auto checks = std::vector<not_null<Ui::AbstractCheckView*>>();
			for (const auto &entry : entries) {
				const auto checkbox = inner->add(
					object_ptr<Ui::Checkbox>(
						inner,
						(*entry.title)(tr::now),
						Exd::Bool(entry.key),
						st::settingsCheckbox),
					st::settingsButtonNoIcon.padding);
				Ui::SetupGroupedRowBackground(
					checkbox,
					st::settingsButtonNoIcon.padding);
				const auto button = Ui::CreateChild<Ui::RippleButton>(
					inner,
					st::defaultRippleAnimation);
				button->stackUnder(checkbox);
				rpl::combine(
					inner->widthValue(),
					checkbox->geometryValue()
				) | rpl::on_next([=](int w, const QRect &r) {
					button->setGeometry(0, r.y(), w, r.height());
				}, button->lifetime());
				checkbox->setAttribute(Qt::WA_TransparentForMouseEvents);
				const auto view = checkbox->checkView();
				button->setClickedCallback([=] {
					view->setChecked(!view->checked(), anim::type::normal);
				});
				const auto key = entry.key;
				view->checkedChanges(
				) | rpl::on_next([=](bool checked) {
					Config().setBool(key, checked);
				}, checkbox->lifetime());
				checks.push_back(view);
			}
			const auto wrapRaw = wrap.data();
			wrapRaw->hide(anim::type::instant);
			AddInnerToggle(
				raw,
				st::settingsButtonNoIcon,
				std::move(checks),
				wrapRaw,
				title(),
				std::nullopt,
				{});
			raw->add(std::move(wrap));
			return result;
		},
		.id = u"exd/"_q + id,
		.title = title(),
	});
}

void AddPreview(
		SectionBuilder &builder,
		const QString &key,
		int height,
		Fn<void(QPainter&, QRect, int)> paint,
		Fn<int()> heightValue) {
	builder.add([=](const WidgetContext &ctx) {
		auto result = object_ptr<Ui::FixedHeightWidget>(
			ctx.container,
			heightValue ? heightValue() : height);
		const auto raw = result.data();
		if (style::Md3Grouped()) {
			raw->setProperty("md3GroupedRow", true);
		}
		raw->paintRequest(
		) | rpl::on_next([=] {
			auto p = QPainter(raw);
			auto hq = PainterHighQualityEnabler(p);
			p.setPen(Qt::NoPen);
			const auto frame = PaintPreviewCard(p, raw);
			paint(p, frame, Exd::Int(key));
		}, raw->lifetime());
		Config().intChanges(
			key
		) | rpl::on_next([=] {
			if (heightValue) {
				raw->resize(raw->width(), heightValue());
			}
			raw->update();
		}, raw->lifetime());
		return SectionBuilder::WidgetToAdd{
			.widget = std::move(result),
			.margin = PreviewMargin(),
		};
	});
}

void AddLivePreview(
		SectionBuilder &builder,
		Fn<int()> height,
		Fn<void(QPainter&, QRect)> paint,
		std::vector<QString> keys) {
	builder.add([=](const WidgetContext &ctx) {
		auto result = object_ptr<Ui::FixedHeightWidget>(
			ctx.container,
			height());
		const auto raw = result.data();
		if (style::Md3Grouped()) {
			raw->setProperty("md3GroupedRow", true);
		}
		raw->paintRequest(
		) | rpl::on_next([=] {
			auto p = QPainter(raw);
			auto hq = PainterHighQualityEnabler(p);
			p.setPen(Qt::NoPen);
			const auto frame = PaintPreviewCard(p, raw);
			paint(p, frame);
		}, raw->lifetime());
		Config().changes(
		) | rpl::filter([=](const QString &key) {
			return ranges::contains(keys, key);
		}) | rpl::on_next([=] {
			raw->resize(raw->width(), height());
			raw->update();
		}, raw->lifetime());
		return SectionBuilder::WidgetToAdd{
			.widget = std::move(result),
			.margin = PreviewMargin(),
		};
	});
}

void PaintTextBars(
		QPainter &p,
		QRectF rect,
		const style::color &color,
		int lines) {
	const auto line = st::exdPreviewLine / 2.;
	const auto gap = (rect.height() - lines * line) / (lines + 1);
	p.setBrush(color);
	for (auto i = 0; i != lines; ++i) {
		const auto width = rect.width() * ((i + 1 == lines) ? 0.55 : 0.9);
		p.drawRoundedRect(
			QRectF(rect.x(), rect.y() + gap + i * (line + gap), width, line),
			line / 2.,
			line / 2.);
	}
}

void AddBetaBadge(
		not_null<Ui::RpWidget*> button,
		rpl::producer<QString> text,
		const style::SettingsButton &st) {
	const auto badge = Ui::NewBadge::CreateNewBadge(
		button,
		tr::lng_exd_beta());
	rpl::combine(
		std::move(text),
		button->widthValue()
	) | rpl::on_next([=, &st](const QString &text, int width) {
		const auto left = st.padding.left()
			+ st.style.font->width(text)
			+ st.style.font->spacew;
		badge->setVisible(width - left - st.padding.right() >= badge->width());
		badge->moveToLeft(
			left,
			st.padding.top()
				+ st.style.font->ascent
				- st::settingsPremiumNewBadge.style.font->ascent
				- st::settingsPremiumNewBadgePadding.top(),
			width);
	}, badge->lifetime());
}

void ShowStringBox(
		not_null<Window::SessionController*> controller,
		const QString &key,
		rpl::producer<QString> title,
		rpl::producer<QString> placeholder) {
	Exd::Plugins::ShowBoxInPluginsWindow(controller, Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::duplicate(title));
		const auto field = box->addRow(object_ptr<Ui::InputField>(
			box,
			st::defaultInputField,
			rpl::duplicate(placeholder),
			Exd::String(key)));
		box->setFocusCallback([=] { field->setFocusFast(); });
		const auto save = [=] {
			Config().setString(key, field->getLastText().trimmed());
			box->closeBox();
		};
		field->submits() | rpl::on_next(save, field->lifetime());
		box->addButton(tr::lng_settings_save(), save);
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

Exd::Md3::SurfaceTokens SafeM3Surface() {
	return Exd::Md3::CurrentSurfaceTokens();
}

not_null<Ui::VerticalLayout*> AddSafeMd3Card(
		not_null<Ui::VerticalLayout*> container,
		int verticalPadding) {
	return Exd::Md3::AddCard(container, verticalPadding);
}

void AddSafeMd3Hero(
		not_null<Ui::VerticalLayout*> container,
		const QString &title,
		const QString &subtitle,
		const style::icon *icon,
		const QString &badge) {
	Exd::Md3::AddHeroHeader(container, title, subtitle, icon, badge);
}

void AddSafeMd3SectionLabel(
		not_null<Ui::VerticalLayout*> container,
		const QString &title) {
	Exd::Md3::AddSectionLabel(container, title);
}

std::vector<Type> AllCategorySections() {
	return {
		ExdId(),
		ExdGeneralId(),
		ExdAppearanceId(),
		ExdChatsId(),
		ExdPrivacyId(),
		ExdAiHubId(),
		ExdPluginsId(),
		ExdOtherId(),
		ExdPluginsEngineId(),
		ExdNavigationId(),
		ExdAiChatId(),
		ExdNetworkId(),
		ExdUpdatesId(),
		ExdSupportId(),
		ExdGlassId(),
		ExdFontsId(),
		ExdQrId(),
		ExdAvatarShapesId(),
		ExdChipFoldersId(),
		ExdFabId(),
		ExdPillStackId(),
		ExdWeatherId(),
		ExdPlayerId(),
		ExdMenusButtonsId(),
		ExdHideElementsId(),
		ExdFeedId(),
		ExdVoiceChangerId(),
		ExdMediaCameraId(),
		ExdInlineMathId(),
		ExdTorId(),
		ExdDeviceSpoofId(),
		ExdCloudId(),
		ExdTranslateId(),
		ExdProfileStylingId(),
		ExdIconsId(),
	};
}

std::vector<ExdFoundGroup> SearchAllImpl(
		not_null<Window::SessionController*> controller,
		const QString &query) {
	const auto words = QueryWords(query);
	if (words.isEmpty()) {
		return {};
	}
	EnsureBaselineSearchEntries();
	const auto exdSections = AllCategorySections();
	auto exdMatches = std::vector<SearchMatch>();
	auto tgMatches = std::vector<SearchMatch>();
	auto seen = std::vector<QString>();
	const auto tryAdd = [&](const SearchEntry &entry) {
		const auto dedup = QString::number(quintptr(entry.sectionId.get()))
			+ '|'
			+ (entry.controlId.isEmpty() ? entry.title.toLower() : entry.controlId);
		if (ranges::contains(seen, dedup)) {
			return;
		}
		if (auto match = MatchEntry(entry, words)) {
			seen.push_back(dedup);
			if (ranges::contains(exdSections, entry.sectionId)) {
				exdMatches.push_back(std::move(*match));
			} else {
				tgMatches.push_back(std::move(*match));
			}
		}
	};
	const auto &registry = Builder::SearchRegistry::Instance();
	for (const auto &entry : registry.collectAll(&controller->session())) {
		if (entry.id.isEmpty()) {
			continue;
		}
		tryAdd({
			.title = entry.title,
			.subtitle = EntryPath(entry.section),
			.keywords = entry.keywords.join(' '),
			.sectionId = entry.section,
			.controlId = entry.id,
		});
	}
	for (const auto &entry : RegisteredSearchEntries()) {
		tryAdd(entry);
	}
	ranges::stable_sort(exdMatches, ranges::greater(), &SearchMatch::score);
	ranges::stable_sort(tgMatches, ranges::greater(), &SearchMatch::score);

	auto groups = std::vector<ExdFoundGroup>();
	const auto pushGroup = [&](
			const QString &title,
			const std::vector<SearchMatch> &matches,
			int limit) {
		if (matches.empty()) {
			return;
		}
		auto group = ExdFoundGroup{ .title = title };
		for (const auto &match : matches | ranges::views::take(limit)) {
			group.list.push_back({
				.id = match.entry.controlId,
				.title = HighlightTitle(match.entry.title, match.matched),
				.section = match.entry.sectionId,
			});
		}
		groups.push_back(std::move(group));
	};
	pushGroup(u"MoltenGram"_q, exdMatches, 25);
	pushGroup(u"Telegram"_q, tgMatches, 25);

	auto faqGroup = ExdFoundGroup{ .title = tr::lng_settings_faq(tr::now) };
	const auto &faq = controller->session().faqSuggestions();
	for (const auto &faqEntry : faq.entries()) {
		const auto entry = SearchEntry{
			.title = faqEntry.title,
			.subtitle = faqEntry.section,
		};
		if (const auto match = MatchEntry(entry, words)) {
			faqGroup.list.push_back({
				.url = faqEntry.url,
				.title = HighlightTitle(faqEntry.title, match->matched),
			});
			if (int(faqGroup.list.size()) >= 15) {
				break;
			}
		}
	}
	if (!faqGroup.list.empty()) {
		groups.push_back(std::move(faqGroup));
	}
	return groups;
}

void AddCategorySearch(
		SectionBuilder &builder,
		std::vector<Type> sections,
		FnMut<void()> content) {
	const auto query = std::make_shared<rpl::variable<QString>>();
	if (const auto controller = builder.controller()) {
		const auto showOther = builder.showOther();
		builder.add([=](const WidgetContext &ctx) {
			auto result = object_ptr<Ui::VerticalLayout>(ctx.container);
			const auto container = result.data();
			auto search = CreateSectionSearchRow(container);
			const auto row = search.row;
			container->add(
				object_ptr<Ui::RpWidget>::fromRaw(row.get()),
				st::exdSearchFieldPadding);
			const auto results = container->add(
				object_ptr<Ui::VerticalLayout>(container));
			const auto searchController = container->lifetime().make_state<
				std::unique_ptr<Ui::SearchFieldController>>(
					std::move(search.controller));
			(*searchController)->queryChanges(
			) | rpl::on_next([=](const QString &value) {
				*query = value;
				FillSearchResults(
					results,
					controller,
					showOther,
					sections,
					value);
			}, row->lifetime());
			return SectionBuilder::WidgetToAdd{ .widget = std::move(result) };
		});
	}
	builder.scope(std::move(content), query->value(
	) | rpl::map([](const QString &value) {
		return value.trimmed().isEmpty();
	}));
}

} // namespace Settings::ExdUi

namespace Settings {
namespace {

using namespace Builder;
using namespace ExdUi;

void AddHeader(SectionBuilder &builder) {
	const auto controller = builder.controller();
	builder.addControl({
		.factory = [=](not_null<Ui::VerticalLayout*> container) {
			auto result = object_ptr<Ui::VerticalLayout>(container);
			const auto raw = result.data();
			if (controller) {
				raw->setCursor(style::cur_pointer);
				raw->events() | rpl::filter([](not_null<QEvent*> e) {
					return (e->type() == QEvent::MouseButtonRelease)
						&& (static_cast<QMouseEvent*>(e.get())->button()
							== Qt::LeftButton);
				}) | rpl::on_next([=] {
					Exd::ShowUpdateBox(controller);
				}, raw->lifetime());
			}
			const auto size = st::exdHeaderLogoSize;
			const auto haloPad = style::ConvertScale(10);
			const auto logo = raw->add(
				object_ptr<Ui::FixedHeightWidget>(raw, size + haloPad * 2),
				st::exdHeaderLogoPadding);
			logo->paintRequest(
			) | rpl::on_next([=] {
				auto p = QPainter(logo);
				auto hq = PainterHighQualityEnabler(p);
				const auto outerSize = size + haloPad * 2;
				const auto outerLeft = (logo->width() - outerSize) / 2;
				if (Exd::Md3::Enabled()) {
					auto halo = st::windowBgActive->c;
					halo.setAlphaF(0.12);
					p.setPen(Qt::NoPen);
					p.setBrush(halo);
					p.drawEllipse(QRectF(outerLeft, 0, outerSize, outerSize));
				}
				const auto left = (logo->width() - size) / 2;
				p.drawImage(
					QRect(left, haloPad, size, size),
					Window::Logo());
			}, logo->lifetime());
			logo->setAttribute(Qt::WA_TransparentForMouseEvents);
			raw->add(
				object_ptr<Ui::FlatLabel>(
					raw,
					rpl::single(AppName.utf16()),
					st::exdHeaderTitle),
				st::exdHeaderTitlePadding,
				style::al_top
			)->setAttribute(Qt::WA_TransparentForMouseEvents);
			const auto versionWrap = raw->add(
				object_ptr<Ui::RpWidget>(raw),
				st::exdHeaderVersionPadding,
				style::al_top);
			versionWrap->setAttribute(Qt::WA_TransparentForMouseEvents);
			const auto versionLabel = Ui::CreateChild<Ui::FlatLabel>(
				versionWrap,
				Exd::Update::AvailableValue() | rpl::map([](bool available) {
					return available
						? (Exd::Update::VersionText()
							+ u" \x2022 "_q
							+ Exd::Update::AvailableVersion())
						: Exd::Update::VersionText();
				}),
				st::exdHeaderVersion);
			versionLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
			const auto pillH = style::ConvertScale(10);
			const auto pillV = style::ConvertScale(3);
			versionLabel->sizeValue(
			) | rpl::on_next([=](QSize s) {
				versionWrap->resize(s.width() + pillH * 2, s.height() + pillV * 2);
				versionLabel->move(pillH, pillV);
			}, versionWrap->lifetime());
			versionWrap->paintRequest(
			) | rpl::on_next([=] {
				if (!Exd::Md3::Enabled()) {
					return;
				}
				auto p = QPainter(versionWrap);
				auto hq = PainterHighQualityEnabler(p);
				auto bg = st::windowBgActive->c;
				bg.setAlphaF(0.12);
				p.setPen(Qt::NoPen);
				p.setBrush(bg);
				const auto r = versionWrap->height() / 2.0;
				p.drawRoundedRect(QRectF(versionWrap->rect()), r, r);
			}, versionWrap->lifetime());
			return result;
		},
	});
}

void AddInlineOtaCard(SectionBuilder &builder) {
	const auto controller = builder.controller();
	if (!controller) {
		return;
	}
	builder.scope([&] {
		builder.addSkip();
		builder.card([&] {
			builder.addButton({
				.id = u"exd/ota_inline_open"_q,
				.title = Exd::Update::AvailableValue() | rpl::map([](bool) {
					const auto ver = Exd::Update::AvailableVersion();
					// TODO(settings-integrator): lng_molten_ota_available
					return LocalizedNow(
						u"Update available: "_q + ver,
						u"\u0414\u043E\u0441\u0442\u0443\u043F\u043D\u043E \u043E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u0435: "_q + ver);
				}),
				.icon = M3Icon(&st::menuIconRestore, kM3RoyalBlue),
				.label = Exd::Update::ProgressValue() | rpl::map([](float64 p) {
					if (p > 0.0 && p < 1.0) {
						return QString::number(int(p * 100)) + '%';
					}
					if (p >= 1.0) {
						// TODO(settings-integrator): lng_molten_ota_ready
						return LocalizedNow(
							u"Ready"_q,
							u"\u0413\u043E\u0442\u043E\u0432\u043E"_q);
					}
					// TODO(settings-integrator): lng_molten_ota_install
					return LocalizedNow(
						u"View"_q,
						u"\u041E\u0442\u043A\u0440\u044B\u0442\u044C"_q);
				}),
				.onClick = [=] { Exd::ShowUpdateBox(controller); },
				.keywords = { u"update"_q, u"ota"_q, u"download"_q },
			});
			builder.add([=](const WidgetContext &ctx) {
				auto bar = object_ptr<Ui::FixedHeightWidget>(
					ctx.container,
					style::ConvertScale(18));
				const auto raw = bar.data();
				const auto progress = raw->lifetime().make_state<float64>(0.0);
				Exd::Update::ProgressValue() | rpl::on_next([=](float64 v) {
					*progress = v;
					raw->update();
				}, raw->lifetime());
				raw->paintRequest() | rpl::on_next([=] {
					auto p = QPainter(raw);
					const auto pad = style::ConvertScale(16);
					const auto rect = QRectF(
						pad,
						(raw->height() - style::ConvertScale(8)) / 2.0,
						std::max(raw->width() - pad * 2, 1),
						style::ConvertScale(8));
					Exd::Md3::PaintLinearProgressBar(
						p,
						rect,
						std::clamp(*progress, 0.0, 1.0),
						Exd::Md3::Expressive(),
						SafeM3Surface());
				}, raw->lifetime());
				return SectionBuilder::WidgetToAdd{ .widget = std::move(bar) };
			});
			builder.addButton({
				.id = u"exd/ota_inline_skip"_q,
				// TODO(settings-integrator): lng_molten_ota_skip
				.title = Localized(
					u"Skip this version"_q,
					u"\u041F\u0440\u043E\u043F\u0443\u0441\u0442\u0438\u0442\u044C \u044D\u0442\u0443 \u0432\u0435\u0440\u0441\u0438\u044E"_q),
				.st = &st::settingsButtonNoIcon,
				.onClick = [] { Exd::Update::Skip(); },
			});
		});
	}, Exd::Update::AvailableValue());
}

void PartPluginsEngineMain(SectionBuilder &builder) {
	const auto controller = builder.controller();
	AddCardSection(builder, tr::lng_exd_plugins_settings(), [&] {
		AddIconToggle(
			builder,
			u"plugins_developer_mode"_q,
			tr::lng_exd_plugins_developer(),
			st::menuIconExperimental,
			{},
			kM3Purple);
		AddIconToggle(
			builder,
			u"plugins_compact_view"_q,
			tr::lng_exd_plugins_compact(),
			st::menuIconCollapse,
			{},
			kM3Cyan);
		const auto unknownStates = std::make_shared<rpl::event_stream<bool>>();
		const auto unknown = builder.addButton({
			.id = u"exd/plugins_unknown_sources"_q,
			.title = tr::lng_exd_plugins_unknown(),
			.icon = M3Icon(&st::menuIconDownload, kM3Amber),
			.toggled = unknownStates->events_starting_with(
				Exd::Bool(u"plugins_unknown_sources"_q)),
		});
		if (unknown) {
			unknown->toggledChanges(
			) | rpl::filter([](bool value) {
				return value != Exd::Bool(u"plugins_unknown_sources"_q);
			}) | rpl::on_next([=](bool value) {
				if (!value) {
					Config().setBool(u"plugins_unknown_sources"_q, false);
					return;
				}
				Exd::Plugins::ShowUnknownSourcesWarning(
					controller,
					[=](bool allowed) {
						if (allowed) {
							Config().setBool(
								u"plugins_unknown_sources"_q,
								true);
						} else {
							unknownStates->fire(false);
						}
					});
			}, unknown->lifetime());
		}
		AddIconToggle(
			builder,
			u"plugins_safe_mode"_q,
			tr::lng_exd_plugins_safe(),
			st::menuIconExdDisable,
			{},
			kM3Coral);
		AddIconToggle(
			builder,
			u"plugins_no_auto_safe"_q,
			tr::lng_exd_no_auto_safe(),
			st::menuIconRestore,
			{},
			kM3RoyalBlue);
		builder.addButton({
			.id = u"exd/plugins_export"_q,
			.title = tr::lng_exd_plugins_export(),
			.icon = M3Icon(&st::menuIconExport, kM3Green),
			.onClick = [=] {
				FileDialog::GetFolder(
					Core::App().getFileDialogParent(),
					tr::lng_exd_plugins_export(tr::now),
					QString(),
					[=](QString &&folder) {
						const auto count = Exd::Plugins::ExportAll(folder);
						controller->showToast(tr::lng_exd_plugins_exported(
							tr::now,
							lt_count,
							count));
					});
			},
		});
	}, tr::lng_exd_plugins_safe_about());
}

void PartPluginsSecurity(SectionBuilder &builder) {
	const auto controller = builder.controller();
	AddCardSection(builder, tr::lng_exd_plugins_security(), [&] {
		builder.addButton({
			.id = u"exd/plugins_guard_level"_q,
			.title = tr::lng_exd_guard_level_title(),
			.icon = M3Icon(&st::menuIconLock, kM3Green),
			.label = Config().intChanges(
				u"plugins_guard_level"_q
			) | rpl::map([](int level) {
				return (level == 2)
					? tr::lng_exd_guard_level_optimal(tr::now)
					: (level == 1)
					? tr::lng_exd_guard_level_standard(tr::now)
					: tr::lng_exd_guard_level_max(tr::now);
			}),
			.onClick = [=] {
				if (controller) {
					Exd::Plugins::ShowGuardLevelBox(controller);
				}
			},
			.keywords = { u"security"_q, u"sandbox"_q, u"protection"_q },
		});
		AddIconToggle(
			builder,
			u"sbx_leak_tokens"_q,
			tr::lng_exd_sbx_leak_tokens(),
			st::menuIconPermissions,
			{ u"token"_q, u"sandbox"_q },
			kM3Amber);
	}, tr::lng_exd_guard_level_about());
}

void PartPluginsSdk(SectionBuilder &builder) {
	AddCardSection(builder, tr::lng_exd_plugins_sdk(), [&] {
		builder.addButton({
			.id = u"exd/plugins_sdk"_q,
			.title = tr::lng_exd_plugins_sdk_version(),
			.icon = M3Icon(&st::menuIconInfo, kM3SkyBlue),
			.label = rpl::single(QString::fromLatin1(Exd::Plugins::kSdkVersion)),
		});
		builder.addButton({
			.id = u"exd/plugins_runtime"_q,
			.title = tr::lng_exd_plugins_engine(),
			.icon = M3Icon(&st::menuIconPowerUsage, kM3Orange),
			.label = rpl::single(Exd::Plugins::Started()
				? tr::lng_exd_plugins_runtime_running(tr::now)
				: tr::lng_exd_plugins_runtime_stopped(tr::now)),
		});
	}, tr::lng_exd_plugins_runtime_about());
}

void PartPluginsGuard(SectionBuilder &builder) {
	const auto controller = builder.controller();
	AddCardSection(builder, tr::lng_exd_guard_title(), [&] {
		AddChoice(
			builder,
			u"plugins_guard"_q,
			tr::lng_exd_guard_mode,
			{
				&tr::lng_exd_guard_mode_auto,
				&tr::lng_exd_guard_mode_manual,
				&tr::lng_exd_guard_mode_off,
			},
			{ u"security"_q, u"guard"_q, u"plugins"_q },
			nullptr,
			&st::menuIconFactcheck,
			nullptr,
			kM3Green);
		AddChoice(
			builder,
			u"guard_llm_provider"_q,
			tr::lng_exd_guard_llm,
			{
				&tr::lng_exd_guard_llm_none,
				&tr::lng_exd_guard_llm_groq,
				&tr::lng_exd_guard_llm_openrouter,
				&tr::lng_exd_guard_llm_deepseek,
				&tr::lng_exd_guard_llm_openai,
				&tr::lng_exd_guard_llm_mistral,
			},
			{ u"ai"_q, u"llm"_q },
			nullptr,
			&st::menuIconBot,
			nullptr,
			kM3Purple);
		builder.addButton({
			.id = u"exd/guard_llm_key"_q,
			.title = tr::lng_exd_guard_llm_key(),
			.icon = M3Icon(&st::menuIcon2SV, kM3Amber),
			.label = Config().stringChanges(
				u"guard_llm_key"_q
			) | rpl::map([](const QString &key) {
				return key.trimmed().isEmpty()
					? tr::lng_exd_streamer_hotkey_none(tr::now)
					: tr::lng_exd_premium_gemini_set(tr::now);
			}),
			.onClick = [=] {
				if (controller) {
					ShowStringBox(
						controller,
						u"guard_llm_key"_q,
						tr::lng_exd_guard_llm_key(),
						tr::lng_exd_guard_llm_key_placeholder());
				}
			},
		});
		builder.addButton({
			.id = u"exd/guard_llm_model"_q,
			.title = tr::lng_exd_guard_llm_model(),
			.icon = M3Icon(&st::menuIconCustomize, kM3Cyan),
			.label = Config().stringChanges(
				u"guard_llm_model"_q
			) | rpl::map([](const QString &model) {
				return model.trimmed().isEmpty()
					? tr::lng_exd_guard_llm_model_default(tr::now)
					: model.trimmed();
			}),
			.onClick = [=] {
				if (controller) {
					ShowStringBox(
						controller,
						u"guard_llm_model"_q,
						tr::lng_exd_guard_llm_model(),
						tr::lng_exd_guard_llm_model_placeholder());
				}
			},
		});
	}, tr::lng_exd_guard_about());
}

void PartPluginsPort(SectionBuilder &builder) {
	const auto controller = builder.controller();
	AddCardSection(builder, tr::lng_exd_port_section(), [&] {
		AddChoice(
			builder,
			u"port_llm_provider"_q,
			tr::lng_exd_port_provider,
			{
				&tr::lng_exd_port_provider_none,
				&tr::lng_exd_port_provider_openai,
				&tr::lng_exd_port_provider_anthropic,
				&tr::lng_exd_port_provider_openrouter,
				&tr::lng_exd_port_provider_groq,
				&tr::lng_exd_port_provider_deepseek,
				&tr::lng_exd_port_provider_ollama,
				&tr::lng_exd_port_provider_lmstudio,
				&tr::lng_exd_port_provider_custom,
				&tr::lng_exd_port_provider_gemini,
			},
			{ u"ai"_q, u"port"_q, u"llm"_q },
			nullptr,
			&st::menuIconBot,
			nullptr,
			kM3Purple);
		builder.addButton({
			.id = u"exd/port_llm_key"_q,
			.title = tr::lng_exd_port_key(),
			.icon = M3Icon(&st::menuIcon2SV, kM3Amber),
			.label = Config().stringChanges(
				u"port_llm_key"_q
			) | rpl::map([](const QString &key) {
				return key.trimmed().isEmpty()
					? tr::lng_exd_streamer_hotkey_none(tr::now)
					: tr::lng_exd_premium_gemini_set(tr::now);
			}),
			.onClick = [=] {
				if (controller) {
					ShowStringBox(
						controller,
						u"port_llm_key"_q,
						tr::lng_exd_port_key(),
						tr::lng_exd_port_key_placeholder());
				}
			},
		});
		builder.addButton({
			.id = u"exd/port_llm_model"_q,
			.title = tr::lng_exd_port_model(),
			.icon = M3Icon(&st::menuIconCustomize, kM3Cyan),
			.label = Config().stringChanges(
				u"port_llm_model"_q
			) | rpl::map([](const QString &model) {
				return model.trimmed().isEmpty()
					? tr::lng_exd_guard_llm_model_default(tr::now)
					: model.trimmed();
			}),
			.onClick = [=] {
				if (controller) {
					ShowStringBox(
						controller,
						u"port_llm_model"_q,
						tr::lng_exd_port_model(),
						tr::lng_exd_guard_llm_model_placeholder());
				}
			},
		});
		builder.addButton({
			.id = u"exd/port_llm_endpoint"_q,
			.title = tr::lng_exd_port_endpoint(),
			.icon = M3Icon(&st::menuIconLink, kM3SkyBlue),
			.label = Config().stringChanges(
				u"port_llm_endpoint"_q
			) | rpl::map([](const QString &endpoint) {
				return endpoint.trimmed().isEmpty()
					? tr::lng_exd_guard_llm_model_default(tr::now)
					: endpoint.trimmed();
			}),
			.onClick = [=] {
				if (controller) {
					ShowStringBox(
						controller,
						u"port_llm_endpoint"_q,
						tr::lng_exd_port_endpoint(),
						tr::lng_exd_port_endpoint_placeholder());
				}
			},
		});
		AddChoice(
			builder,
			u"port_llm_mode"_q,
			tr::lng_exd_port_mode,
			{
				&tr::lng_exd_port_mode_agent,
				&tr::lng_exd_port_mode_single,
			},
			{ u"ai"_q, u"port"_q },
			nullptr,
			&st::menuIconSelect,
			nullptr,
			kM3RoyalBlue);
	}, tr::lng_exd_port_about());
}

void PartPluginsLinks(SectionBuilder &builder) {
	const auto controller = builder.controller();
	AddCardSection(builder, tr::lng_exd_links(), [&] {
		AddLink(
			builder,
			u"plugins_docs"_q,
			tr::lng_exd_plugins_docs(),
			QString(),
			u"https://moltenstar.space"_q,
			M3Icon(&st::menuIconFaq, kM3SkyBlue));
		for (const auto &source : Exd::PluginTrust::Sources()) {
			if (source.id == 2189715950ULL
				|| source.id == 2562664432ULL
				|| source.username.compare(
					u"exteraPlugins"_q,
					Qt::CaseInsensitive) == 0) {
				continue;
			}
			const auto bare = source.id;
			const auto username = source.username;
			const auto channel = controller
				? controller->session().data().channelLoaded(ChannelId(bare))
				: nullptr;
			builder.addButton({
				.id = u"exd/trusted_"_q + QString::number(bare),
				.title = rpl::single(channel
					? channel->name()
					: !username.isEmpty()
					? (u"@"_q + username)
					: tr::lng_exd_trusted_channel(
						tr::now,
						lt_id,
						QString::number(bare))),
				.icon = M3Icon(&st::menuIconChannel, kM3Cyan),
				.onClick = [=] {
					if (channel) {
						controller->showPeerHistory(
							channel,
							Window::SectionShow::Way::Forward);
					} else if (!username.isEmpty()) {
						UrlClickHandler::Open(u"https://t.me/"_q + username);
					}
				},
			});
		}
	});
	builder.addSkip();
}

void BuildPlugins(SectionBuilder &builder) {
	const auto controller = builder.controller();
	AddCategorySearch(builder, { ExdPluginsId(), ExdPluginsEngineId() }, [&] {
		auto total = 0;
		auto enabled = 0;
		if (Exd::Plugins::Started()) {
			const auto list = Exd::Plugins::Call(u"list"_q).toArray();
			total = int(list.size());
			for (const auto &entry : list) {
				if (entry.toObject().value(u"enabled"_q).toBool()
					&& !Exd::Bool(u"plugins_safe_mode"_q)) {
					++enabled;
				}
			}
		}
		const auto hookStats = Exd::Plugins::HookStatsSnapshot();
		AddCardSection(
			builder,
			// TODO(settings-integrator): lng_molten_plugins_overview
			Localized(
				u"Plugins Overview"_q,
				u"\u041E\u0431\u0437\u043E\u0440 \u043F\u043B\u0430\u0433\u0438\u043D\u043E\u0432"_q),
			[&] {
				builder.addButton({
					.id = u"exd/plugins_summary_count"_q,
					// TODO(settings-integrator): lng_molten_plugins_active_count
					.title = Localized(
						u"Active plugins"_q,
						u"\u0410\u043A\u0442\u0438\u0432\u043D\u044B\u0435 \u043F\u043B\u0430\u0433\u0438\u043D\u044B"_q),
					.icon = M3Icon(&st::exdIconPlugins, kM3Green),
					.label = rpl::single(QString(u"%1 / %2"_q)
						.arg(enabled)
						.arg(total)),
				});
				builder.addButton({
					.id = u"exd/plugins_runtime_status"_q,
					.title = tr::lng_exd_plugins_engine(),
					.icon = M3Icon(&st::menuIconPowerUsage, kM3Orange),
					.label = rpl::single(Exd::Plugins::Started()
						? tr::lng_exd_plugins_runtime_running(tr::now)
						: tr::lng_exd_plugins_runtime_stopped(tr::now)),
				});
				builder.addButton({
					.id = u"exd/plugins_moltenhook_status"_q,
					// TODO(settings-integrator): lng_molten_hook_status
					.title = Localized(
						u"MoltenHook status"_q,
						u"\u0421\u0442\u0430\u0442\u0443\u0441 MoltenHook"_q),
					.icon = M3Icon(&st::menuIconFactcheck, kM3Cyan),
					.label = rpl::single(LocalizedNow(
						QString(u"%1 active, %2 tripped"_q)
							.arg(hookStats.activeHooks)
							.arg(hookStats.trippedHooks),
						QString(u"%1 \u0430\u043A\u0442., %2 \u0441\u0431\u0440\u043E\u0441."_q)
							.arg(hookStats.activeHooks)
							.arg(hookStats.trippedHooks))),
					.onClick = [=] {
						if (controller) {
							Exd::Plugins::ShowMoltenHookBox(controller);
						}
					},
					.keywords = { u"moltenhook"_q, u"hook"_q, u"android"_q },
				});
			});
		AddCardSection(
			builder,
			tr::lng_exd_plugins_security(),
			[&] {
				AddIconToggle(
					builder,
					u"plugins_safe_mode"_q,
					tr::lng_exd_plugins_safe(),
					st::menuIconExdDisable,
					{ u"safe"_q, u"plugins"_q },
					kM3Coral);
				builder.addButton({
					.id = u"exd/plugins_summary_guard_level"_q,
					.title = tr::lng_exd_guard_level_title(),
					.icon = M3Icon(&st::menuIconLock, kM3Green),
					.label = Config().intChanges(
						u"plugins_guard_level"_q
					) | rpl::map([](int level) {
						return (level == 2)
							? tr::lng_exd_guard_level_optimal(tr::now)
							: (level == 1)
							? tr::lng_exd_guard_level_standard(tr::now)
							: tr::lng_exd_guard_level_max(tr::now);
					}),
					.onClick = [=] {
						if (controller) {
							Exd::Plugins::ShowGuardLevelBox(controller);
						}
					},
				});
				AddIconToggle(
					builder,
					u"plugins_developer_mode"_q,
					tr::lng_exd_plugins_developer(),
					st::menuIconExperimental,
					{ u"dev"_q, u"developer"_q },
					kM3Purple);
				AddIconToggle(
					builder,
					u"plugins_unknown_sources"_q,
					tr::lng_exd_plugins_unknown(),
					st::menuIconDownload,
					{ u"unknown"_q, u"sources"_q },
					kM3Amber);
			},
			tr::lng_exd_plugins_safe_about());
		builder.addSkip();
		builder.card([&] {
			builder.addButton({
				.id = u"exd/plugins_open_manager"_q,
				// TODO(settings-integrator): lng_molten_open_plugins_manager
				.title = Localized(
					u"Open Plugins Manager"_q,
					u"\u041E\u0442\u043A\u0440\u044B\u0442\u044C \u043C\u0435\u043D\u0435\u0434\u0436\u0435\u0440 \u043F\u043B\u0430\u0433\u0438\u043D\u043E\u0432"_q),
				.icon = M3Icon(&st::exdIconPlugins, kM3RoyalBlue),
				.onClick = [=] {
					if (controller) {
						Exd::Plugins::ShowPluginsWindow(controller);
					}
				},
				.keywords = { u"manager"_q, u"install"_q, u"plugins"_q },
			});
			builder.addSectionButton({
				.title = tr::lng_exd_plugins_engine_title(),
				.targetSection = ExdPluginsEngineId(),
				.icon = M3Icon(&st::menuIconSettings, kM3Slate),
			});
		});
	});
}

void BuildPluginsEngine(SectionBuilder &builder) {
	PartPluginsEngineMain(builder);
	PartPluginsSecurity(builder);
	PartPluginsGuard(builder);
	PartPluginsSdk(builder);
	PartPluginsPort(builder);
	PartPluginsLinks(builder);
}

void BuildNavigation(SectionBuilder &builder) {
	builder.addSkip();
	builder.add([=](const WidgetContext &ctx) {
		auto list = object_ptr<Ui::VerticalLayout>(ctx.container);
		Exd::Navigation::FillSettings(list.data());
		return SectionBuilder::WidgetToAdd{ .widget = std::move(list) };
	});
}

void BuildMain(SectionBuilder &builder) {
	const auto controller = builder.controller();
	AddHeader(builder);
	AddInlineOtaCard(builder);
	AddCategorySearch(builder, AllCategorySections(), [&] {
		AddCardSection(builder, tr::lng_molten_categories_section(), [&] {
			builder.addSectionButton({
				.title = tr::lng_exd_general(),
				.targetSection = ExdGeneralId(),
				.icon = M3Icon(&st::exdIconGeneral, kM3SkyBlue),
			});
			builder.addSectionButton({
				.title = tr::lng_exd_appearance(),
				.targetSection = ExdAppearanceId(),
				.icon = M3Icon(&st::menuIconPalette, kM3Purple),
			});
			builder.addSectionButton({
				.title = tr::lng_exd_chats(),
				.targetSection = ExdChatsId(),
				.icon = M3Icon(&st::exdIconChats, kM3Amber),
			});
			builder.addSectionButton({
				.title = tr::lng_exd_cat_privacy(),
				.targetSection = ExdPrivacyId(),
				.icon = M3Icon(&st::menuIconLock, kM3Coral),
			});
			builder.addSectionButton({
				// TODO(settings-integrator): lng_molten_ai_hub
				.title = Localized(
					u"AI & Translate"_q,
					u"\u0418\u0418 \u0438 \u043F\u0435\u0440\u0435\u0432\u043E\u0434"_q),
				.targetSection = ExdAiHubId(),
				.icon = M3Icon(&st::exdMenuIconAi, kM3Cyan),
			});
			builder.addSectionButton({
				.title = tr::lng_exd_cat_plugins(),
				.targetSection = ExdPluginsId(),
				.icon = M3Icon(&st::exdIconPlugins, kM3Green),
			});
			builder.addSectionButton({
				.title = tr::lng_exd_other(),
				.targetSection = ExdOtherId(),
				.icon = M3Icon(&st::exdIconOther, kM3RoyalBlue),
			});
		});
		AddCardSection(builder, tr::lng_molten_links_updates_section(), [&] {
			if (controller) {
				builder.addButton({
					.id = u"exd/main_whats_new"_q,
					.title = tr::lng_exd_changelog_title(),
					.icon = M3Icon(&st::menuIconInfo, kM3Amber),
					.onClick = [=] { Exd::Changelog::Show(controller); },
					.keywords = { u"changelog"_q, u"whats new"_q, u"release"_q },
				});
			}
			builder.addSectionButton({
				.title = tr::lng_exd_cat_updates(),
				.targetSection = ExdUpdatesId(),
				.icon = M3Icon(&st::menuIconRestore, kM3RoyalBlue),
			});
			builder.addButton({
				.id = u"exd/main_channel"_q,
				.title = tr::lng_molten_channel_link(),
				.icon = M3Icon(&st::exdIconChannel, kM3Crimson),
				.label = rpl::single(u"@MoltenGram"_q),
				.onClick = [] { UrlClickHandler::Open(u"https://t.me/MoltenGram"_q); },
			});
			builder.addButton({
				.id = u"exd/main_source"_q,
				.title = tr::lng_molten_github_source(),
				.icon = M3Icon(&st::exdIconForum, kM3Slate),
				.label = rpl::single(u"GitHub"_q),
				.onClick = [] {
					UrlClickHandler::Open(
						u"https://github.com/AltSquad/MoltenGram-Desktop"_q);
				},
			});
			builder.addSectionButton({
				.title = tr::lng_exd_cat_support(),
				.targetSection = ExdSupportId(),
				.icon = M3Icon(&st::menuIconLike, kM3Coral),
			});
		});
		AddCardSection(
			builder,
			// TODO(settings-integrator): lng_molten_credits
			Localized(
				u"Credits"_q,
				u"\u0411\u043B\u0430\u0433\u043E\u0434\u0430\u0440\u043D\u043E\u0441\u0442\u0438"_q),
			[&] {
				AddLink(
					builder,
					u"credit_exteraless"_q,
					rpl::single(u"@exteraless"_q),
					u"Telegram"_q,
					u"https://t.me/exteraless"_q,
					M3Icon(&st::exdIconChannel, kM3SkyBlue));
				AddLink(
					builder,
					u"credit_nagramx"_q,
					rpl::single(u"@NagramX"_q),
					u"Telegram"_q,
					u"https://t.me/NagramX"_q,
					M3Icon(&st::exdIconChannel, kM3Purple));
				AddLink(
					builder,
					u"credit_moltenst4r"_q,
					rpl::single(u"@moltenst4r"_q),
					u"Developer"_q,
					u"https://t.me/moltenst4r"_q,
					M3Icon(&st::exdIconDeveloper, kM3Coral));
			});
	});
}

void BuildGeneralPage(SectionBuilder &builder) {
	AddCategorySearch(builder, { ExdGeneralId(), ExdNetworkId(), ExdUpdatesId() }, [&] {
		FillGeneralPage(builder);
	});
}
void BuildAppearancePage(SectionBuilder &builder) {
	AddCategorySearch(builder, {
		ExdAppearanceId(), ExdGlassId(), ExdFontsId(), ExdQrId(),
		ExdAvatarShapesId(), ExdChipFoldersId(), ExdFabId(),
		ExdPillStackId(), ExdWeatherId(), ExdPlayerId(),
		ExdNavigationId(), ExdHideElementsId(), ExdIconsId(),
	}, [&] { FillAppearancePage(builder); });
}
void BuildChatsPage(SectionBuilder &builder) {
	AddCategorySearch(builder, {
		ExdChatsId(), ExdMenusButtonsId(), ExdMediaCameraId(),
		ExdFeedId(), ExdVoiceChangerId(), ExdInlineMathId(),
	}, [&] { FillChatsPage(builder); });
}
void BuildPrivacyPage(SectionBuilder &builder) {
	AddCategorySearch(builder, {
		ExdPrivacyId(), ExdTorId(), ExdDeviceSpoofId(),
	}, [&] { FillPrivacyPage(builder); });
}
void BuildAiHubPage(SectionBuilder &builder) {
	AddCategorySearch(builder, {
		ExdAiHubId(), ExdAiChatId(), ExdTranslateId(),
	}, [&] { FillAiHubPage(builder); });
}
void BuildOtherPage(SectionBuilder &builder) {
	AddCategorySearch(builder, { ExdOtherId(), ExdCloudId() }, [&] {
		FillOtherPage(builder);
	});
}

void FillIconsPage(SectionBuilder &builder) {
	const auto controller = builder.controller();
	AddCardSection(builder, tr::lng_molten_icon_packs(), [&] {
		builder.addButton({
			.id = u"exd/icon_pack_style"_q,
			.title = tr::lng_molten_icon_packs(),
			.icon = M3Icon(&st::exdIconAppearance, kM3Green),
			.label = Config().intChanges(
				u"icon_pack"_q
			) | rpl::map([](int value) {
				return (value == 1)
					? tr::lng_exd_icon_pack_material(tr::now)
					: tr::lng_exd_icon_pack_default(tr::now);
			}),
			.onClick = [=] {
				if (controller) {
					Exd::Md3::ShowIconPacksBox(controller);
				}
			},
			.keywords = { u"icons"_q, u"material"_q, u"default"_q, u"style"_q },
		});
		if (controller) {
			builder.addButton({
				.id = u"exd/molten_custom_icon_packs_manage"_q,
				.title = tr::lng_molten_custom_icon_packs(),
				.icon = M3Icon(&st::menuIconDownload, kM3Orange),
				.label = rpl::single(
					QString::number(Exd::IconPacks::InstalledPacks().size())),
				.onClick = [=] {
					Exd::IconPacks::ShowIconPacksBox(controller);
				},
				.keywords = { u"svg"_q, u"icon"_q, u"packs"_q, u"custom"_q },
			});
		}
	});
	if (controller) {
		builder.add([=](const WidgetContext &ctx) {
			auto list = object_ptr<Ui::VerticalLayout>(ctx.container);
			const auto raw = list.data();
			const auto active = raw->lifetime().make_state<rpl::variable<QString>>(
				Exd::IconPacks::ActivePackId());
			const auto isRu = IsRuLocale();
			const auto rebuild = raw->lifetime().make_state<Fn<void()>>();
			*rebuild = [=] {
				raw->clear();
				const auto current = active->current();
				Exd::Md3::AddSectionLabel(
					raw,
					isRu
						? u"\u0423\u0441\u0442\u0430\u043D\u043E\u0432\u043B\u0435\u043D\u043D\u044B\u0435 SVG-\u043D\u0430\u0431\u043E\u0440\u044B"_q
						: u"Installed SVG Packs"_q);
				const auto card = Exd::Md3::AddCard(raw);
				Exd::Md3::AddCardRow(
					card,
					isRu
						? u"\u0421\u0442\u0430\u043D\u0434\u0430\u0440\u0442\u043D\u044B\u0435 \u0438\u043A\u043E\u043D\u043A\u0438"_q
						: u"Default Icons"_q,
					isRu
						? u"\u0412\u0441\u0442\u0440\u043E\u0435\u043D\u043D\u044B\u0439 \u043D\u0430\u0431\u043E\u0440 Telegram"_q
						: u"Built-in Telegram set"_q,
					[=] {
						Exd::IconPacks::SetActivePackId(QString());
						*active = QString();
						Exd::Md3::RepaintAll();
					},
					current.isEmpty()
						? (isRu ? u"\u0410\u043A\u0442\u0438\u0432\u0435\u043D"_q : u"Active"_q)
						: QString(),
					QColor(),
					QColor(),
					current.isEmpty());
				for (const auto &pack : Exd::IconPacks::InstalledPacks()) {
					const auto isActive = (current == pack.id);
					auto metaParts = QStringList();
					if (!pack.author.isEmpty()) {
						metaParts.push_back(pack.author);
					}
					if (!pack.version.isEmpty()) {
						metaParts.push_back(u"v"_q + pack.version);
					}
					metaParts.push_back(QString::number(pack.iconCount) + u" SVG"_q);
					Exd::Md3::AddCardRow(
						card,
						pack.name,
						metaParts.join(u" \u00B7 "_q),
						[=, id = pack.id] {
							Exd::IconPacks::SetActivePackId(id);
							*active = id;
							Exd::Md3::RepaintAll();
						},
						isActive
							? (isRu ? u"\u0410\u043A\u0442\u0438\u0432\u0435\u043D"_q : u"Active"_q)
							: QString(),
						QColor(),
						QColor(),
						isActive);
				}
				raw->resizeToWidth(raw->width());
			};
			active->changes() | rpl::on_next([=] {
				if (*rebuild) {
					(*rebuild)();
				}
			}, raw->lifetime());
			(*rebuild)();
			return SectionBuilder::WidgetToAdd{ .widget = std::move(list) };
		});
	}
}

template <int Index>
class ExdSection : public Section<ExdSection<Index>> {
public:
	ExdSection(
		QWidget *parent,
		not_null<Window::SessionController*> controller);

	[[nodiscard]] rpl::producer<QString> title() override;
};

using ExdMain = ExdSection<0>;
using ExdGeneral = ExdSection<1>;
using ExdAppearance = ExdSection<2>;
using ExdChats = ExdSection<3>;
using ExdPlugins = ExdSection<4>;
using ExdOther = ExdSection<5>;
using ExdPluginsEngine = ExdSection<6>;
using ExdNavigation = ExdSection<7>;
using ExdAiChat = ExdSection<8>;
using ExdPrivacy = ExdSection<9>;
using ExdNetwork = ExdSection<10>;
using ExdUpdates = ExdSection<11>;
using ExdSupport = ExdSection<12>;
using ExdAiHub = ExdSection<13>;
using ExdGlass = ExdSection<14>;
using ExdFonts = ExdSection<15>;
using ExdQr = ExdSection<16>;
using ExdAvatarShapes = ExdSection<17>;
using ExdChipFolders = ExdSection<18>;
using ExdFab = ExdSection<19>;
using ExdPillStack = ExdSection<20>;
using ExdWeather = ExdSection<21>;
using ExdPlayer = ExdSection<22>;
using ExdMenusButtons = ExdSection<23>;
using ExdHideElements = ExdSection<24>;
using ExdFeed = ExdSection<25>;
using ExdVoiceChanger = ExdSection<26>;
using ExdMediaCamera = ExdSection<27>;
using ExdInlineMath = ExdSection<28>;
using ExdTor = ExdSection<29>;
using ExdDeviceSpoof = ExdSection<30>;
using ExdCloud = ExdSection<31>;
using ExdTranslate = ExdSection<32>;
using ExdProfileStyling = ExdSection<33>;
using ExdIcons = ExdSection<34>;

const auto kMainMeta = BuildHelper({ ExdMain::Id(), MainId(), &tr::lng_exd_title, &st::exdIconLogo }, BuildMain);
const auto kGeneralMeta = BuildHelper({ ExdGeneral::Id(), ExdMain::Id(), &tr::lng_exd_general, &st::exdIconGeneral }, BuildGeneralPage);
const auto kAppearanceMeta = BuildHelper({ ExdAppearance::Id(), ExdMain::Id(), &tr::lng_exd_appearance, &st::exdIconAppearance }, BuildAppearancePage);
const auto kChatsMeta = BuildHelper({ ExdChats::Id(), ExdMain::Id(), &tr::lng_exd_chats, &st::exdIconChats }, BuildChatsPage);
const auto kPluginsMeta = BuildHelper({ ExdPlugins::Id(), ExdMain::Id(), &tr::lng_exd_cat_plugins, &st::exdIconPlugins }, BuildPlugins);
const auto kOtherMeta = BuildHelper({ ExdOther::Id(), ExdMain::Id(), &tr::lng_exd_other, &st::exdIconOther }, BuildOtherPage);
const auto kPluginsEngineMeta = BuildHelper({ ExdPluginsEngine::Id(), ExdPlugins::Id(), &tr::lng_exd_plugins_engine_title, &st::menuIconSettings }, BuildPluginsEngine);
const auto kNavigationMeta = BuildHelper({ ExdNavigation::Id(), ExdAppearance::Id(), &tr::lng_exd_nav_title, &st::menuIconReorder }, BuildNavigation);
const auto kAiHubMeta = BuildHelper({ ExdAiHub::Id(), ExdMain::Id(), &tr::lng_exd_ai_chat, &st::exdMenuIconAi }, BuildAiHubPage);
const auto kAiChatMeta = BuildHelper({ ExdAiChat::Id(), ExdAiHub::Id(), &tr::lng_exd_ai_chat, &st::exdMenuIconAi }, FillAiChatPage);
const auto kPrivacyMeta = BuildHelper({ ExdPrivacy::Id(), ExdMain::Id(), &tr::lng_exd_cat_privacy, &st::menuIconLock }, BuildPrivacyPage);
const auto kNetworkMeta = BuildHelper({ ExdNetwork::Id(), ExdGeneral::Id(), &tr::lng_exd_cat_network, &st::menuIconNetwork }, FillNetworkPage);
const auto kUpdatesMeta = BuildHelper({ ExdUpdates::Id(), ExdGeneral::Id(), &tr::lng_exd_cat_updates, &st::menuIconRestore }, FillUpdatesPage);
const auto kSupportMeta = BuildHelper({ ExdSupport::Id(), ExdMain::Id(), &tr::lng_exd_cat_support, &st::menuIconLike }, FillSupportPage);
const auto kGlassMeta = BuildHelper({ ExdGlass::Id(), ExdAppearance::Id(), &tr::lng_molten_liquid_glass, &st::menuIconCustomize }, FillGlassPage);
const auto kFontsMeta = BuildHelper({ ExdFonts::Id(), ExdAppearance::Id(), &tr::lng_molten_custom_font, &st::menuIconEdit }, FillFontsPage);
const auto kQrMeta = BuildHelper({ ExdQr::Id(), ExdAppearance::Id(), &tr::lng_molten_qr_custom, &st::menuIconPhoto }, FillQrPage);
const auto kAvatarShapesMeta = BuildHelper({ ExdAvatarShapes::Id(), ExdAppearance::Id(), &tr::lng_molten_avatar_shapes, &st::menuIconProfile }, FillAvatarShapesPage);
const auto kChipFoldersMeta = BuildHelper({ ExdChipFolders::Id(), ExdAppearance::Id(), &tr::lng_molten_chip_folders, &st::menuIconTagFilter }, FillChipFoldersPage);
const auto kFabMeta = BuildHelper({ ExdFab::Id(), ExdAppearance::Id(), &tr::lng_molten_fab, &st::menuIconEdit }, FillFabPage);
const auto kPillStackMeta = BuildHelper({ ExdPillStack::Id(), ExdAppearance::Id(), &tr::lng_molten_pillstack_setup, &st::menuIconReorder }, FillPillStackPage);
const auto kWeatherMeta = BuildHelper({ ExdWeather::Id(), ExdPillStack::Id(), &tr::lng_molten_pillstack_setup, &st::menuIconReorder }, FillWeatherPage);
const auto kPlayerMeta = BuildHelper({ ExdPlayer::Id(), ExdAppearance::Id(), &tr::lng_molten_player_settings, &st::menuIconSoundOn }, FillPlayerPage);
const auto kMenusButtonsMeta = BuildHelper({ ExdMenusButtons::Id(), ExdChats::Id(), &tr::lng_molten_menus_buttons, &st::menuIconSettings }, FillMenusButtonsPage);
const auto kHideElementsMeta = BuildHelper({ ExdHideElements::Id(), ExdAppearance::Id(), &tr::lng_molten_hide_elements, &st::menuIconStealth }, FillHideElementsPage);
const auto kFeedMeta = BuildHelper({ ExdFeed::Id(), ExdChats::Id(), &tr::lng_molten_feed_settings, &st::menuIconChannel }, FillFeedPage);
const auto kVoiceChangerMeta = BuildHelper({ ExdVoiceChanger::Id(), ExdChats::Id(), &tr::lng_molten_voice_title, &st::menuIconSoundOn }, FillVoiceChangerPage);
const auto kMediaCameraMeta = BuildHelper({ ExdMediaCamera::Id(), ExdChats::Id(), &tr::lng_exd_photos_videos, &st::menuIconPhoto }, FillMediaCameraPage);
const auto kInlineMathMeta = BuildHelper({ ExdInlineMath::Id(), ExdChats::Id(), &tr::lng_molten_inline_math, &st::menuIconCustomize }, FillInlineMathPage);
const auto kTorMeta = BuildHelper({ ExdTor::Id(), ExdPrivacy::Id(), &tr::lng_molten_tor, &st::menuIconNetwork }, FillTorPage);
const auto kDeviceSpoofMeta = BuildHelper({ ExdDeviceSpoof::Id(), ExdPrivacy::Id(), &tr::lng_molten_device_spoof, &st::menuIconDevices }, FillDeviceSpoofPage);
const auto kCloudMeta = BuildHelper({ ExdCloud::Id(), ExdOther::Id(), &tr::lng_exd_sync_title, &st::menuIconRestore }, FillCloudPage);
const auto kTranslateMeta = BuildHelper({ ExdTranslate::Id(), ExdAiHub::Id(), &tr::lng_exd_cat_translate, &st::exdIconTranslate }, FillTranslatePage);
const auto kProfileStylingMeta = BuildHelper({ ExdProfileStyling::Id(), ExdGeneral::Id(), &tr::lng_molten_profile_styling, &st::menuIconProfile }, FillProfileStylingPage);
const auto kIconsMeta = BuildHelper({ ExdIcons::Id(), ExdAppearance::Id(), &tr::lng_molten_icon_packs, &st::exdIconAppearance }, FillIconsPage);

[[nodiscard]] const BuildHelper &Meta(int index) {
	switch (index) {
	case 0: return kMainMeta;
	case 1: return kGeneralMeta;
	case 2: return kAppearanceMeta;
	case 3: return kChatsMeta;
	case 4: return kPluginsMeta;
	case 5: return kOtherMeta;
	case 6: return kPluginsEngineMeta;
	case 7: return kNavigationMeta;
	case 8: return kAiChatMeta;
	case 9: return kPrivacyMeta;
	case 10: return kNetworkMeta;
	case 11: return kUpdatesMeta;
	case 12: return kSupportMeta;
	case 13: return kAiHubMeta;
	case 14: return kGlassMeta;
	case 15: return kFontsMeta;
	case 16: return kQrMeta;
	case 17: return kAvatarShapesMeta;
	case 18: return kChipFoldersMeta;
	case 19: return kFabMeta;
	case 20: return kPillStackMeta;
	case 21: return kWeatherMeta;
	case 22: return kPlayerMeta;
	case 23: return kMenusButtonsMeta;
	case 24: return kHideElementsMeta;
	case 25: return kFeedMeta;
	case 26: return kVoiceChangerMeta;
	case 27: return kMediaCameraMeta;
	case 28: return kInlineMathMeta;
	case 29: return kTorMeta;
	case 30: return kDeviceSpoofMeta;
	case 31: return kCloudMeta;
	case 32: return kTranslateMeta;
	case 33: return kProfileStylingMeta;
	case 34: return kIconsMeta;
	}
	Unexpected("Index in Exd Meta.");
}

[[nodiscard]] rpl::producer<QString> Title(int index) {
	switch (index) {
	case 0: return tr::lng_exd_title();
	case 1: return tr::lng_exd_general();
	case 2: return tr::lng_exd_appearance();
	case 3: return tr::lng_exd_chats();
	case 4: return tr::lng_exd_cat_plugins();
	case 5: return tr::lng_exd_other();
	case 6: return tr::lng_exd_plugins_engine_title();
	case 7: return tr::lng_exd_nav_title();
	case 8: return tr::lng_exd_ai_chat();
	case 9: return tr::lng_exd_cat_privacy();
	case 10: return tr::lng_exd_cat_network();
	case 11: return tr::lng_exd_cat_updates();
	case 12: return tr::lng_exd_cat_support();
	// TODO(settings-integrator): lng_molten_ai_hub
	case 13: return Localized(u"AI & Translate"_q, u"\u0418\u0418 \u0438 \u043F\u0435\u0440\u0435\u0432\u043E\u0434"_q);
	case 14: return tr::lng_molten_liquid_glass();
	case 15: return tr::lng_molten_custom_font();
	case 16: return tr::lng_molten_qr_custom();
	case 17: return tr::lng_molten_avatar_shapes();
	case 18: return tr::lng_molten_chip_folders();
	case 19: return tr::lng_molten_fab();
	case 20: return tr::lng_molten_pillstack_setup();
	// TODO(settings-integrator): lng_molten_weather
	case 21: return Localized(u"Weather"_q, u"\u041F\u043E\u0433\u043E\u0434\u0430"_q);
	case 22: return tr::lng_molten_player_settings();
	// TODO(settings-integrator): lng_molten_menus_buttons_title
	case 23: return Localized(u"Menus & Buttons"_q, u"\u041C\u0435\u043D\u044E \u0438 \u043A\u043D\u043E\u043F\u043A\u0438"_q);
	case 24: return tr::lng_molten_hide_elements();
	case 25: return tr::lng_molten_feed_settings();
	case 26: return tr::lng_molten_voice_title();
	case 27: return tr::lng_exd_photos_videos();
	case 28: return tr::lng_molten_inline_math();
	case 29: return tr::lng_molten_tor();
	case 30: return tr::lng_molten_device_spoof();
	case 31: return tr::lng_exd_sync_title();
	case 32: return tr::lng_exd_cat_translate();
	case 33: return tr::lng_molten_profile_styling();
	case 34: return tr::lng_molten_icon_packs();
	}
	Unexpected("Index in Exd Title.");
}

template <int Index>
ExdSection<Index>::ExdSection(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Section<ExdSection<Index>>(parent, controller) {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
	this->build(content, Meta(Index).build);
	Ui::ResizeFitChild(this, content);
}

template <int Index>
rpl::producer<QString> ExdSection<Index>::title() {
	return Title(Index);
}

void SendBadgeCommand(
		not_null<Main::Session*> session,
		DocumentId emoji,
		const QString &name) {
	auto text = TextWithTags{ u"/set "_q };
	if (emoji) {
		text.text += u"emoji="_q + QString::number(emoji) + ' ';
	}
	text.text += name;
	const auto send = [=](not_null<PeerData*> bot) {
		auto message = Api::MessageToSend(
			Api::SendAction(session->data().history(bot)));
		message.textWithTags = text;
		session->api().sendMessage(std::move(message));
		base::call_delayed(crl::time(90000), session, [] {
			Exd::RefreshBadges();
		});
	};
	const auto username = u"MoltenGramBot"_q;
	if (const auto bot = session->data().peerByUsername(username)) {
		send(bot);
		return;
	}
	session->api().request(MTPcontacts_ResolveUsername(
		MTP_flags(0),
		MTP_string(username),
		MTP_string()
	)).done([=](const MTPcontacts_ResolvedPeer &result) {
		session->data().processUsers(result.data().vusers());
		session->data().processChats(result.data().vchats());
		if (const auto bot = session->data().peerLoaded(
				peerFromMTP(result.data().vpeer()))) {
			send(bot);
		}
	}).send();
}

void ShowBadgeEditBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto session = &controller->session();
		const auto user = session->user();
		box->setTitle(tr::lng_exd_badge_edit_title());
		box->setWidth(st::boxWideWidth);

		struct State {
			DocumentId chosen = 0;
			DocumentId initial = 0;
			std::unique_ptr<Ui::Text::CustomEmoji> emoji;
			Info::Profile::EmojiStatusPanel panel;
		};
		const auto state = box->lifetime().make_state<State>();
		state->initial = state->chosen = Exd::BadgeEmoji(user);

		const auto button = box->addRow(
			object_ptr<Ui::SettingsButton>(
				box,
				tr::lng_exd_badge_edit_emoji(),
				st::settingsButtonNoIcon),
			style::margins());
		const auto preview = Ui::CreateChild<Ui::RpWidget>(button);
		const auto previewSize = Data::FrameSizeFromTag(
			Data::CustomEmojiManager::SizeTag::Large
		) / style::DevicePixelRatio();
		preview->resize(previewSize, previewSize);
		preview->setAttribute(Qt::WA_TransparentForMouseEvents);
		const auto refresh = [=] {
			state->emoji = state->chosen
				? session->data().customEmojiManager().create(
					state->chosen,
					[=] { preview->update(); },
					Data::CustomEmojiManager::SizeTag::Large)
				: nullptr;
			preview->update();
		};
		refresh();
		button->sizeValue() | rpl::on_next([=](QSize outer) {
			preview->moveToRight(
				st::settingsButtonNoIcon.padding.right(),
				(outer.height() - preview->height()) / 2);
		}, preview->lifetime());
		preview->paintRequest() | rpl::on_next([=] {
			if (!state->emoji) {
				return;
			}
			auto p = QPainter(preview);
			state->emoji->paint(p, {
				.textColor = st::windowFg->c,
				.now = crl::now(),
				.position = QPoint(0, 0),
			});
		}, preview->lifetime());
		button->setClickedCallback([=] {
			state->panel.show({
				.controller = controller,
				.button = preview,
				.channelStatusMode = true,
			});
		});
		state->panel.someCustomChosen(
		) | rpl::on_next([=](const Info::Profile::EmojiStatusPanel::CustomChosen &chosen) {
			if (chosen.id.documentId) {
				state->chosen = chosen.id.documentId;
				refresh();
			}
		}, box->lifetime());

		const auto initialName = Exd::BadgeCustomText(user);
		const auto field = box->addRow(
			object_ptr<Ui::InputField>(
				box,
				st::defaultInputField,
				tr::lng_exd_badge_edit_name(),
				initialName),
			st::boxRowPadding + QMargins(0, st::boxLittleSkip, 0, 0));
		field->setMaxLength(40);
		box->addRow(
			object_ptr<Ui::FlatLabel>(
				box,
				tr::lng_exd_badge_edit_about(),
				st::boxDividerLabel),
			st::boxRowPadding + QMargins(0, st::boxLittleSkip, 0, 0));

		const auto save = [=] {
			const auto name = field->getLastText().trimmed();
			const auto emoji = (state->chosen != state->initial)
				? state->chosen
				: DocumentId();
			const auto text = (name != initialName) ? name : QString();
			if (!emoji && text.isEmpty()) {
				box->closeBox();
				return;
			}
			SendBadgeCommand(session, emoji, text);
			controller->showToast(tr::lng_exd_badge_edit_sent(tr::now));
			box->closeBox();
		};
		field->submits() | rpl::on_next(save, field->lifetime());
		box->addButton(tr::lng_settings_save(), save);
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
		box->setFocusCallback([=] { field->setFocusFast(); });
	}));
}

} // namespace

void ShowExdAppIconBox(not_null<Window::SessionController*> controller) {
	ShowAppIconBoxImpl(controller);
}

void ShowExdAiBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(tr::lng_exd_ai_chat());
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });
		Exd::WideBox::Fix(box, controller->widget(), true);
		auto builder = Builder::SectionBuilder(Builder::WidgetContext{
			.container = box->verticalLayout(),
			.controller = controller,
			.showOther = [=](Type type) {
				box->closeBox();
				controller->showSettings(type);
			},
			.isPaused = Window::PausedIn(
				controller,
				Window::GifPauseReason::Layer),
		});
		ExdUi::FillAiChatPage(builder);
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowExdSupportBox(not_null<Window::SessionController*> controller) {
	controller->showToast(tr::lng_exd_badge_about(tr::now));
}

void ShowExdBadgeBox(
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer,
		const QString &text,
		bool supporter,
		bool second) {
	Q_UNUSED(text);
	Q_UNUSED(supporter);
	const auto own = peer->isSelf();
	Exd::ShowBadgeSheet(
		controller,
		peer,
		second,
		(own && Exd::BadgeIsCustom(peer))
			? Fn<void()>([=] { ShowBadgeEditBox(controller); })
			: Fn<void()>(nullptr));
}

void FillExdPluginsEngine(
		not_null<Ui::VerticalLayout*> container,
		not_null<Window::SessionController*> controller) {
	const auto row = container->add(object_ptr<Ui::RpWidget>(container));
	const auto left = Ui::CreateChild<Ui::VerticalLayout>(row);
	const auto right = Ui::CreateChild<Ui::VerticalLayout>(row);
	const auto isPaused = Window::PausedIn(
		controller,
		Window::GifPauseReason::Layer);
	const auto make = [&](not_null<Ui::VerticalLayout*> column) {
		return SectionBuilder(WidgetContext{
			.container = column,
			.controller = controller,
			.showOther = [=](Type type) { controller->showSettings(type); },
			.isPaused = isPaused,
		});
	};
	{
		auto builder = make(left);
		PartPluginsEngineMain(builder);
		PartPluginsSecurity(builder);
		PartPluginsLinks(builder);
	}
	{
		auto builder = make(right);
		PartPluginsGuard(builder);
		PartPluginsSdk(builder);
		PartPluginsPort(builder);
	}
	const auto relayout = [=] {
		const auto width = row->width();
		const auto gap = style::ConvertScale(16);
		const auto twoColumns = (width >= style::ConvertScale(720));
		const auto column = twoColumns ? (width - gap) / 2 : width;
		left->resizeToWidth(column);
		right->resizeToWidth(column);
		left->moveToLeft(0, 0);
		if (twoColumns) {
			right->moveToLeft(column + gap, 0);
		} else {
			right->moveToLeft(0, left->height());
		}
		const auto height = twoColumns
			? std::max(left->height(), right->height())
			: (left->height() + right->height());
		if (row->height() != height) {
			row->resize(width, height);
		}
	};
	rpl::merge(
		row->widthValue() | rpl::to_empty,
		left->heightValue() | rpl::skip(1) | rpl::to_empty,
		right->heightValue() | rpl::skip(1) | rpl::to_empty
	) | rpl::on_next(relayout, row->lifetime());
}

Type ExdId() { return ExdMain::Id(); }
Type ExdGeneralId() { return ExdGeneral::Id(); }
Type ExdAppearanceId() { return ExdAppearance::Id(); }
Type ExdChatsId() { return ExdChats::Id(); }
Type ExdPluginsId() { return ExdPlugins::Id(); }
Type ExdOtherId() { return ExdOther::Id(); }
Type ExdPluginsEngineId() { return ExdPluginsEngine::Id(); }
Type ExdNavigationId() { return ExdNavigation::Id(); }
Type ExdAiChatId() { return ExdAiChat::Id(); }
Type ExdPrivacyId() { return ExdPrivacy::Id(); }
Type ExdNetworkId() { return ExdNetwork::Id(); }
Type ExdUpdatesId() { return ExdUpdates::Id(); }
Type ExdSupportId() { return ExdSupport::Id(); }
Type ExdAiHubId() { return ExdAiHub::Id(); }
Type ExdGlassId() { return ExdGlass::Id(); }
Type ExdFontsId() { return ExdFonts::Id(); }
Type ExdQrId() { return ExdQr::Id(); }
Type ExdAvatarShapesId() { return ExdAvatarShapes::Id(); }
Type ExdChipFoldersId() { return ExdChipFolders::Id(); }
Type ExdFabId() { return ExdFab::Id(); }
Type ExdPillStackId() { return ExdPillStack::Id(); }
Type ExdWeatherId() { return ExdWeather::Id(); }
Type ExdPlayerId() { return ExdPlayer::Id(); }
Type ExdMenusButtonsId() { return ExdMenusButtons::Id(); }
Type ExdHideElementsId() { return ExdHideElements::Id(); }
Type ExdFeedId() { return ExdFeed::Id(); }
Type ExdVoiceChangerId() { return ExdVoiceChanger::Id(); }
Type ExdMediaCameraId() { return ExdMediaCamera::Id(); }
Type ExdInlineMathId() { return ExdInlineMath::Id(); }
Type ExdTorId() { return ExdTor::Id(); }
Type ExdDeviceSpoofId() { return ExdDeviceSpoof::Id(); }
Type ExdCloudId() { return ExdCloud::Id(); }
Type ExdTranslateId() { return ExdTranslate::Id(); }
Type ExdProfileStylingId() { return ExdProfileStyling::Id(); }
Type ExdIconsId() { return ExdIcons::Id(); }

std::vector<ExdFoundGroup> ExdSearchAll(
		not_null<Window::SessionController*> controller,
		const QString &query) {
	return ExdUi::SearchAllImpl(controller, query);
}

void OpenExdFound(
		not_null<Window::SessionController*> controller,
		const ExdFound &found,
		Fn<void(Type)> show) {
	if (!found.url.isEmpty()) {
		UrlClickHandler::Open(found.url);
		return;
	}
	if (!found.section) {
		return;
	}
	if (!found.id.isEmpty()) {
		controller->setHighlightControlId(found.id);
	}
	show(found.section);
}

} // namespace Settings
