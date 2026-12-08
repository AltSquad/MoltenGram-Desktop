#include "extera/extera_full_player.h"

#include "api/api_common.h"
#include "apiwrap.h"
#include "base/call_delayed.h"
#include "base/timer.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_file_origin.h"
#include "data/data_saved_music.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "extera/extera_config.h"
#include "extera/exd_md3.h"
#include "extera/extera_plugins.h"
#include "extera/molten_avatar_shapes.h"
#include "extera/molten_playlists.h"
#include "extera/molten_songrec.h"
#include "history/history.h"
#include "history/history_item.h"
#include "lang/lang_instance.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "media/audio/media_audio.h"
#include "media/media_common.h"
#include "media/player/media_player_instance.h"
#include "settings.h"
#include "settings/settings_common.h"
#include "styles/style_layers.h"
#include "styles/style_media_player.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/effects/animations.h"
#include "ui/image/image.h"
#include "ui/layers/box_content.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/power_saving.h"
#include "ui/style/style_core.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QSaveFile>
#include <QtCore/QStandardPaths>
#include <QtCore/QTimer>
#include <QtCore/QUrlQuery>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>

#include <cmath>
#include <numbers>

namespace Extera::FullPlayer {
namespace {

using Type = AudioMsgId::Type;

[[nodiscard]] int S(int value) {
	return style::ConvertScale(value);
}

struct Line {
	crl::time time = 0;
	QString text;
	int top = 0;
	int height = 0;
};

enum class Lyrics {
	Loading,
	Synced,
	Plain,
	None,
};

enum class Button {
	None,
	Previous,
	Play,
	Next,
	Slider,
	Line,
	Shuffle,
	Repeat,
	Playlists,
	ShowMessage,
	CopyLyrics,
	Heart,
	Speed,
	Sleep,
	SongRec,
	Settings,
};

constexpr auto kLongPressMs = crl::time(500);
constexpr auto kWaveTau = 2.0 * std::numbers::pi;
constexpr auto kMaxCoverBytes = qint64(8 * 1024 * 1024);

[[nodiscard]] bool ConfigBoolDefaultTrue(const QString &key) {
	const auto value = Extera::Config::Instance().valueOf(key);
	return value.isBool() ? value.toBool() : true;
}

[[nodiscard]] bool ConfigBoolDefault(const QString &key, bool def) {
	const auto value = Extera::Config::Instance().valueOf(key);
	return value.isBool() ? value.toBool() : def;
}

[[nodiscard]] int ConfigIntClamped(
		const QString &key,
		int def,
		int lo,
		int hi) {
	const auto value = Extera::Config::Instance().valueOf(key);
	const auto n = value.isUndefined() ? def : value.toInt(def);
	return std::clamp(n, lo, hi);
}

[[nodiscard]] bool WavySeekbarEnabled() {
	return ConfigBoolDefaultTrue(u"player_wavy_seekbar"_q);
}

[[nodiscard]] bool OnlineCoverEnabled() {
	return ConfigBoolDefaultTrue(u"player_online_cover"_q);
}

[[nodiscard]] int PlayerBgStyle() {
	return ConfigIntClamped(u"player_bg_style"_q, 2, 0, 2);
}

[[nodiscard]] int PlayerColorStyle() {
	return ConfigIntClamped(u"player_color_style"_q, 0, 0, 1);
}

[[nodiscard]] int PlayerMonetPalette() {
	const auto p = ConfigIntClamped(u"player_monet_palette"_q, -1, -1, 8);
	return (p == -1) ? Extera::Md3::MonetPalette() : p;
}

[[nodiscard]] int PlayerCoverShape() {
	return ConfigIntClamped(
		u"player_cover_shape"_q,
		-1,
		-4,
		Extera::AvatarShapes::kShapesCount - 1);
}

[[nodiscard]] int PlayerCoverRadius() {
	return ConfigIntClamped(u"player_cover_radius"_q, 20, 0, 32);
}

[[nodiscard]] int PlayerCoverScale() {
	return ConfigIntClamped(u"player_cover_scale"_q, 100, 70, 120);
}

[[nodiscard]] bool PlayerCropCover() {
	return ConfigBoolDefault(u"player_crop_cover"_q, true);
}

[[nodiscard]] int PlayerTitleAlign() {
	return ConfigIntClamped(u"player_title_align"_q, 0, 0, 2);
}

[[nodiscard]] bool PlayerAutoCenter() {
	return ConfigBoolDefault(u"player_auto_center"_q, true);
}

[[nodiscard]] int PlayerButtonScale() {
	return ConfigIntClamped(u"player_button_scale"_q, 100, 75, 135);
}

[[nodiscard]] int PlayerWaveAmplitude() {
	return ConfigIntClamped(u"player_wave_amplitude"_q, 4, 1, 12);
}

[[nodiscard]] int PlayerWaveSpeed() {
	return ConfigIntClamped(u"player_wave_speed"_q, 6, 1, 20);
}

[[nodiscard]] int PlayerSeekbarThickness() {
	return ConfigIntClamped(u"player_seekbar_thickness"_q, 4, 2, 10);
}

[[nodiscard]] int PlayerSeekbarIndicator() {
	return ConfigIntClamped(u"player_seekbar_indicator"_q, 0, 0, 2);
}

[[nodiscard]] bool PlayerSwipeTrack() {
	return ConfigBoolDefault(u"player_swipe_track"_q, true);
}

[[nodiscard]] int PlayerLyricsAlign() {
	return ConfigIntClamped(u"player_lyrics_align"_q, 1, 0, 1);
}

[[nodiscard]] int PlayerLyricsSize() {
	return ConfigIntClamped(u"player_lyrics_size"_q, 1, 0, 2);
}

[[nodiscard]] bool PlayerLyricsAutoScroll() {
	return ConfigBoolDefault(u"player_lyrics_autoscroll"_q, true);
}

[[nodiscard]] bool PlayerLyricsBlur() {
	return ConfigBoolDefault(u"player_lyrics_blur"_q, false);
}

[[nodiscard]] int PlayerLyricsSource() {
	return ConfigIntClamped(u"player_lyrics_source"_q, 0, 0, 2);
}

[[nodiscard]] bool PlayerShowLyricsCard() {
	return ConfigBoolDefaultTrue(u"player_lrclib_lyrics"_q);
}

[[nodiscard]] QString CoverCacheDir() {
	const auto base = cWorkingDir().isEmpty()
		? QStandardPaths::writableLocation(
			QStandardPaths::CacheLocation)
		: (cWorkingDir() + u"tdata"_q);
	return base + u"/molten_covers"_q;
}

[[nodiscard]] QString CoverCachePath(const QString &key) {
	const auto hash = QCryptographicHash::hash(
		key.toUtf8(),
		QCryptographicHash::Md5).toHex();
	return CoverCacheDir() + u"/"_q + QString::fromLatin1(hash) + u".jpg"_q;
}

void PaintHeartIcon(
		QPainter &p,
		QPoint center,
		float64 radius,
		const QColor &color,
		bool filled) {
	const auto cx = float64(center.x());
	const auto cy = float64(center.y());
	const auto s = radius;
	auto path = QPainterPath();
	path.moveTo(cx, cy + s * 0.78);
	path.cubicTo(
		cx - s * 1.15, cy + s * 0.05,
		cx - s * 1.05, cy - s * 0.95,
		cx, cy - s * 0.32);
	path.cubicTo(
		cx + s * 1.05, cy - s * 0.95,
		cx + s * 1.15, cy + s * 0.05,
		cx, cy + s * 0.78);
	path.closeSubpath();

	p.save();
	if (filled) {
		p.setPen(Qt::NoPen);
		p.setBrush(color);
		p.drawPath(path);
	} else {
		p.setBrush(Qt::NoBrush);
		p.setPen(QPen(color, std::max(1.5, radius * 0.19), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		p.drawPath(path);
	}
	p.restore();
}

[[nodiscard]] std::vector<Line> ParseSynced(const QString &text) {
	static const auto re = QRegularExpression(
		u"^\\[(\\d+):(\\d+(?:\\.\\d+)?)\\]\\s*(.*)$"_q);
	auto result = std::vector<Line>();
	for (const auto &line : text.split('\n')) {
		const auto match = re.match(line.trimmed());
		if (!match.hasMatch()) {
			continue;
		}
		result.push_back({
			.time = match.captured(1).toInt() * crl::time(60000)
				+ crl::time(match.captured(2).toDouble() * 1000),
			.text = match.captured(3).trimmed(),
		});
	}
	return result;
}

[[nodiscard]] QString CleanTitle(QString text) {
	static const auto brackets = QRegularExpression(
		u"\\s*[\\(\\[\\{][^\\)\\]\\}]*[\\)\\]\\}]"_q);
	static const auto feat = QRegularExpression(
		u"\\s+(feat\\.?|ft\\.?|featuring)\\s+.*$"_q,
		QRegularExpression::CaseInsensitiveOption);
	static const auto extra = QRegularExpression(
		u"\\s*-\\s*(official|lyrics?|audio|video|remaster).*$"_q,
		QRegularExpression::CaseInsensitiveOption);
	text.replace(brackets, QString());
	text.replace(feat, QString());
	text.replace(extra, QString());
	text.replace('_', ' ');
	return text.simplified();
}

[[nodiscard]] QString FirstArtist(const QString &artist) {
	static const auto split = QRegularExpression(
		u"\\s*(,|&|\\bx\\b|\\band\\b|;)\\s*"_q,
		QRegularExpression::CaseInsensitiveOption);
	const auto parts = artist.split(split, Qt::SkipEmptyParts);
	return parts.isEmpty() ? artist : parts.front().trimmed();
}

[[nodiscard]] QString FormatTime(crl::time ms) {
	const auto seconds = std::max(ms, crl::time(0)) / 1000;
	return u"%1:%2"_q
		.arg(seconds / 60)
		.arg(seconds % 60, 2, 10, QChar('0'));
}

[[nodiscard]] QColor Mix(QColor a, QColor b, float64 progress) {
	return QColor(
		anim::interpolate(a.red(), b.red(), progress),
		anim::interpolate(a.green(), b.green(), progress),
		anim::interpolate(a.blue(), b.blue(), progress));
}

struct ExdColors {
	bool md3 = false;
	int bgStyle = 2;
	int colorStyle = 0;
	QColor bg;
	QColor fg;
	QColor sub;
	QColor accent;
	QColor onAccent;
	QColor card;
	QColor raised;
	QColor tonal;
};

[[nodiscard]] ExdColors ExdPalette(const QColor &coverAccent = QColor()) {
	auto result = ExdColors();
	result.md3 = Extera::Md3::Enabled();
	result.bgStyle = PlayerBgStyle();
	result.colorStyle = PlayerColorStyle();
	const auto mix = [](QColor a, QColor b, float64 k) {
		return QColor(
			anim::interpolate(a.red(), b.red(), k),
			anim::interpolate(a.green(), b.green(), k),
			anim::interpolate(a.blue(), b.blue(), k));
	};
	const auto bg = st::windowBg->c;
	const auto fg = st::windowFg->c;
	const auto isDarkBg = (result.bgStyle == 0)
		? (Extera::Md3::RelativeLuminance(bg) < 0.1791)
		: true;

	if (!result.md3) {
		const auto accent = st::windowBgActive->c;
		result.accent = accent;
		result.onAccent = st::windowFgActive->c;
		if (result.bgStyle == 0) {
			result.bg = bg;
			result.fg = fg;
			result.sub = st::windowSubTextFg->c;
			result.card = st::windowBgOver->c;
			result.raised = st::windowBgRipple->c;
			result.tonal = mix(bg, accent, 0.16);
		} else {
			result.bg = QColor(24, 26, 32);
			result.fg = QColor(255, 255, 255);
			result.sub = QColor(228, 232, 240, 185);
			result.card = QColor(20, 22, 28, 175);
			result.raised = QColor(255, 255, 255, 32);
			result.tonal = QColor(accent.red(), accent.green(), accent.blue(), 68);
		}
		return result;
	}

	auto seed = st::windowBgActive->c;
	if (result.colorStyle == 1) {
		const auto hex = Extera::Md3::MonetColor();
		if (Extera::Md3::MonetDynamic() && !hex.isEmpty()) {
			const auto custom = QColor(hex);
			if (custom.isValid()) {
				seed = custom;
			}
		}
	} else if (coverAccent.isValid()) {
		seed = coverAccent;
	}
	const auto pal = Extera::Md3::ComputeMonetPalette(
		seed,
		PlayerMonetPalette(),
		isDarkBg);

	result.accent = pal.primary;
	result.onAccent = pal.onPrimary;
	if (result.bgStyle == 0) {
		const auto amoled = isDarkBg && Extera::Md3::MonetTrueAmoled();
		result.bg = amoled ? QColor(0, 0, 0) : pal.surface;
		result.fg = fg;
		result.sub = st::windowSubTextFg->c;
		result.card = amoled
			? mix(QColor(0, 0, 0), pal.surfaceContainer, 0.65)
			: pal.surfaceContainer;
		result.raised = amoled
			? mix(QColor(0, 0, 0), pal.surfaceContainerHigh, 0.80)
			: pal.surfaceContainerHigh;
		result.tonal = pal.primaryContainer;
	} else {
		result.bg = pal.surface;
		result.fg = QColor(255, 255, 255);
		result.sub = QColor(235, 235, 245, 190);
		result.card = mix(pal.surfaceContainer, QColor(255, 255, 255), 0.06);
		result.card.setAlpha(185);
		result.raised = QColor(255, 255, 255, 36);
		result.tonal = pal.primaryContainer;
		result.tonal.setAlpha(210);
	}
	return result;
}

[[nodiscard]] QColor Darken(QColor color, float64 amount) {
	return QColor(
		int(color.red() * amount),
		int(color.green() * amount),
		int(color.blue() * amount));
}

class View final : public Ui::RpWidget {
public:
	View(
		QWidget *parent,
		not_null<Window::SessionController*> controller);
	~View() override;

protected:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;
	void showEvent(QShowEvent *e) override;
	void hideEvent(QHideEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;
	void wheelEvent(QWheelEvent *e) override;
	void keyPressEvent(QKeyEvent *e) override;
	void leaveEventHook(QEvent *e) override;
	void contextMenuEvent(QContextMenuEvent *e) override;

private:
	void loadTrack();
	void refreshFonts();
	void cyclePlaybackSpeed();
	void cycleSleepTimer();
	[[nodiscard]] std::vector<Button> visibleBottomButtons() const;
	[[nodiscard]] std::vector<Button> visibleTopButtons() const;
	[[nodiscard]] QRect topButtonRect(Button button) const;
	[[nodiscard]] QString topButtonLabel(Button button) const;
	base::unique_qptr<Ui::PopupMenu> _pluginMenu;
	void checkCover();
	void applyCover(QImage image);
	void fetchOnlineCover();
	void fetchDeezerCover(int requestId, const QString &term, const QString &cachePath);
	void downloadOnlineCover(int requestId, const QUrl &url, const QString &cachePath);
	void toggleProfileMusic();
	void saveToSavedMessages();
	void updateWaveTimer();
	[[nodiscard]] bool waveAllowed() const;
	[[nodiscard]] bool isSavedToProfile() const;
	void requestLyrics();
	void tryLyrics(
		int requestId,
		std::vector<std::pair<QUrl, bool>> urls,
		int index,
		int attempt = 0);
	void tryNetEase(int requestId);
	void loadNetEaseLyric(int requestId, qint64 id);
	bool applyLyrics(const QJsonObject &object);
	void layoutLines();
	void updateCurrentLine();
	void seekTo(float64 progress);
	void paintControls(
		QPainter &p,
		const ExdColors &colors,
		const Extera::Md3::LiquidGlassStyle &glass,
		bool useGlass);
	void paintControlsMd3(
		QPainter &p,
		const ExdColors &colors,
		const Extera::Md3::LiquidGlassStyle &glass,
		bool useGlass);
	void paintControlsClassic(
		QPainter &p,
		const ExdColors &colors,
		const Extera::Md3::LiquidGlassStyle &glass,
		bool useGlass);
	void paintTopActions(
		QPainter &p,
		const ExdColors &colors,
		const Extera::Md3::LiquidGlassStyle &glass,
		bool useGlass);
	void paintLyrics(QPainter &p, const ExdColors &colors);
	[[nodiscard]] Button buttonAt(QPoint point, int *line = nullptr) const;
	[[nodiscard]] crl::time position() const;
	[[nodiscard]] crl::time length() const;
	[[nodiscard]] int columnWidth() const;
	[[nodiscard]] int columnLeft() const;
	[[nodiscard]] std::pair<float64, float64> sliderTrackBounds(
		const QRect &rect) const;
	[[nodiscard]] QRect coverRect() const;
	[[nodiscard]] QRect sliderRect() const;
	[[nodiscard]] QPoint buttonCenter(Button button) const;
	[[nodiscard]] QRect lyricsRect() const;
	[[nodiscard]] QRect lyricsCardRect() const;

	const not_null<Window::SessionController*> _controller;
	const int _height = 0;
	style::font _titleFont;
	style::font _subtitleFont;
	style::font _timeFont;
	style::font _lineFont;
	style::font _currentFont;
	style::font _placeholderFont;

	DocumentData *_document = nullptr;
	FullMsgId _context;
	std::shared_ptr<Data::DocumentMedia> _media;
	QString _title;
	QString _performer;
	QImage _cover;
	QImage _backdrop;
	QImage _blurredBackdrop;
	QColor _coverAccent;
	QColor _top;
	QColor _bottom;
	QColor _wasTop;
	QColor _wasBottom;
	Ui::Animations::Simple _colors;

	Media::Player::TrackState _state;
	bool _seeking = false;
	float64 _seekValue = 0.;
	bool _swipingCover = false;
	QPoint _swipeStart;
	Button _over = Button::None;
	Button _pressedButton = Button::None;
	bool _longPressTriggered = false;
	base::Timer _longPressTimer;
	base::Timer _sleepTimer;
	int _sleepMinutes = 0;
	qint64 _sleepDeadlineMs = 0;
	crl::time _lastWheelSwitchMs = 0;

	QTimer _waveTimer;
	QElapsedTimer _waveClock;
	float64 _waveAmplitude = 0.;
	float64 _wavePhase = 0.;

	QNetworkAccessManager *_network = nullptr;
	int _requestId = 0;
	int _coverRequestId = 0;
	bool _onlineCoverRequested = false;
	Lyrics _lyrics = Lyrics::Loading;
	std::vector<Line> _lines;
	int _linesWidth = 0;
	int _linesHeight = 0;
	int _current = -1;
	float64 _scroll = 0.;
	float64 _scrollFrom = 0.;
	float64 _scrollTo = 0.;
	Ui::Animations::Simple _scrollAnimation;

};

View::View(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: RpWidget(parent)
, _controller(controller)
, _height(S(560))
, _titleFont(S(20), style::FontFlag::Bold, 0)
, _subtitleFont(S(15), style::FontFlags(), 0)
, _timeFont(S(12), style::FontFlags(), 0)
, _lineFont(S(17), style::FontFlags(), 0)
, _currentFont(S(21), style::FontFlag::Bold, 0)
, _placeholderFont(S(72), style::FontFlags(), 0)
, _top(QColor(40, 40, 48))
, _bottom(QColor(18, 18, 22))
, _wasTop(_top)
, _wasBottom(_bottom)
, _longPressTimer([=] {
	if (_pressedButton == Button::Heart) {
		_longPressTriggered = true;
		saveToSavedMessages();
	} else if (_pressedButton == Button::Playlists) {
		_longPressTriggered = true;
		Extera::Playlists::ShowPlaylistsBox(_controller);
	}
})
, _sleepTimer([=] {
	_sleepMinutes = 0;
	_sleepDeadlineMs = 0;
	Media::Player::instance()->pause(Type::Song);
	update();
})
, _network(new QNetworkAccessManager(this)) {
	setMouseTracking(true);
	setFocusPolicy(Qt::StrongFocus);
	refreshFonts();

	if (ConfigBoolDefault(u"player_remember_speed"_q, true)) {
		const auto savedPct = ConfigIntClamped(u"player_playback_speed"_q, 100, 50, 250);
		if (savedPct != 100) {
			const auto spd = savedPct / 100.0;
			Core::App().settings().setAudioPlaybackSpeed(spd);
			Media::Player::instance()->updatePlaybackSpeed();
		}
	}

	_waveTimer.setInterval(16);
	connect(&_waveTimer, &QTimer::timeout, this, [=] {
		if (!waveAllowed()) {
			_waveTimer.stop();
			_waveClock.invalidate();
			if (_waveAmplitude != 0.0) {
				_waveAmplitude = 0.0;
				update(sliderRect().marginsAdded(QMargins(S(12), S(20), S(12), S(20))));
			}
			return;
		}
		const auto dt = _waveClock.isValid()
			? std::min(0.05, _waveClock.restart() / 1000.0)
			: 0.016;
		const auto playing = Media::Player::ShowPauseIcon(_state.state);
		const auto isWavy = Extera::Md3::Enabled() && WavySeekbarEnabled();
		const auto maxAmp = float64(S(PlayerWaveAmplitude()));
		const auto speed = float64(PlayerWaveSpeed());
		const auto targetAmp = (playing && isWavy && !_seeking) ? maxAmp : 0.0;
		_waveAmplitude += (targetAmp - _waveAmplitude)
			* (1.0 - std::pow(0.85, dt / 0.04));
		if (std::abs(_waveAmplitude - targetAmp) < 0.05) {
			_waveAmplitude = targetAmp;
		}
		if (_waveAmplitude > 0.0) {
			_wavePhase = std::fmod(_wavePhase + speed * dt, kWaveTau);
		}
		update(sliderRect().marginsAdded(QMargins(S(12), S(20), S(12), S(20))));
		if (_waveAmplitude == 0.0 && targetAmp == 0.0) {
			_waveTimer.stop();
			_waveClock.invalidate();
		}
	});

	PowerSaving::Changes() | rpl::on_next([=] {
		updateWaveTimer();
	}, lifetime());

	Extera::Config::Instance().changes(
	) | rpl::filter([](const QString &key) {
		return key.startsWith(u"player_"_q)
			|| key.startsWith(u"glass_"_q)
			|| key.startsWith(u"md3_monet_"_q)
			|| key.startsWith(u"avatar_shape_"_q)
			|| key == u"md3"_q
			|| key == u"ui_style_preset"_q
			|| key == u"monet_true_amoled"_q
			|| key == u"monet_contrast_level"_q;
	}) | rpl::on_next([=](const QString &key) {
		if (key == u"player_lyrics_size"_q
			|| key == u"md3"_q
			|| key == u"ui_style_preset"_q) {
			refreshFonts();
		} else if (key == u"player_lrclib_lyrics"_q || key == u"player_lyrics_source"_q) {
			requestLyrics();
		} else if (key == u"player_online_cover"_q && OnlineCoverEnabled() && _cover.isNull()) {
			checkCover();
		}
		_linesWidth = 0;
		updateWaveTimer();
		update();
	}, lifetime());

	const auto instance = Media::Player::instance();
	instance->updatedNotifier(
	) | rpl::filter([](const Media::Player::TrackState &state) {
		return state.id.type() == Type::Song;
	}) | rpl::on_next([=](const Media::Player::TrackState &state) {
		_state = state;
		if (state.id.audio() != _document) {
			loadTrack();
		}
		updateWaveTimer();
		updateCurrentLine();
		update();
	}, lifetime());

	instance->trackChanged(
	) | rpl::filter(
		rpl::mappers::_1 == Type::Song
	) | rpl::on_next([=] {
		loadTrack();
	}, lifetime());

	controller->session().downloaderTaskFinished(
	) | rpl::on_next([=] {
		checkCover();
	}, lifetime());

	auto &savedMusic = controller->session().data().savedMusic();
	savedMusic.loadIds();
	savedMusic.changed(
	) | rpl::on_next([=] {
		update();
	}, lifetime());

	_state = instance->getState(Type::Song);
	loadTrack();
	updateWaveTimer();
}

View::~View() {
	if (_seeking) {
		Media::Player::instance()->cancelSeeking(Type::Song);
	}
}

void View::showEvent(QShowEvent *e) {
	RpWidget::showEvent(e);
	updateWaveTimer();
}

void View::hideEvent(QHideEvent *e) {
	_waveTimer.stop();
	_waveClock.invalidate();
	RpWidget::hideEvent(e);
}

int View::resizeGetHeight(int newWidth) {
	_linesWidth = 0;
	return _height;
}

crl::time View::length() const {
	if (_state.length > 0 && _state.frequency > 0) {
		return _state.length * 1000 / _state.frequency;
	}
	return _document ? _document->duration() : 0;
}

crl::time View::position() const {
	if (_seeking) {
		return crl::time(_seekValue * length());
	}
	return (_state.frequency > 0)
		? (_state.position * 1000 / _state.frequency)
		: 0;
}

void View::loadTrack() {
	const auto current = Media::Player::instance()->current(Type::Song);
	const auto document = current.audio();
	if (document == _document && current.contextId() == _context) {
		return;
	}
	_document = document;
	_context = current.contextId();
	_cover = QImage();
	_backdrop = QImage();
	_media = nullptr;
	_title = QString();
	_performer = QString();
	if (const auto song = document ? document->song() : nullptr) {
		_title = song->title;
		_performer = song->performer;
	}
	if (document && _title.isEmpty()) {
		_title = document->filename();
		const auto dot = _title.lastIndexOf('.');
		if (dot > 0) {
			_title = _title.mid(0, dot);
		}
	}
	if (_performer.isEmpty()) {
		const auto split = _title.indexOf(u" - "_q);
		if (split > 0) {
			_performer = _title.mid(0, split).trimmed();
			_title = _title.mid(split + 3).trimmed();
		}
	}
	if (document) {
		_media = document->createMediaView();
		_media->thumbnailWanted(Data::FileOriginMessage(_context));
	}
	++_coverRequestId;
	_onlineCoverRequested = false;
	applyCover(QImage());
	checkCover();
	if (_cover.isNull()
		&& (!document || !document->hasThumbnail())) {
		fetchOnlineCover();
	}
	requestLyrics();
	updateWaveTimer();
	update();
}

void View::checkCover() {
	if (!_media || !_cover.isNull()) {
		return;
	}
	if (const auto image = _media->thumbnail()) {
		applyCover(image->original());
	} else if (_document
		&& !_document->thumbnailLoading()
		&& !_onlineCoverRequested) {
		fetchOnlineCover();
	}
}

void View::fetchOnlineCover() {
	if (_onlineCoverRequested || !OnlineCoverEnabled() || _title.isEmpty()) {
		return;
	}
	_onlineCoverRequested = true;
	const auto artist = CleanTitle(_performer);
	const auto title = CleanTitle(_title);
	const auto term = (artist.isEmpty() ? title : (artist + u" "_q + title)).trimmed();
	if (term.isEmpty()) {
		return;
	}
	const auto cachePath = CoverCachePath(term.toLower());
	if (QFile::exists(cachePath)) {
		if (auto cached = QImage(cachePath); !cached.isNull()) {
			applyCover(std::move(cached));
			return;
		}
	}

	const auto requestId = ++_coverRequestId;
	auto query = QUrlQuery();
	query.addQueryItem(u"term"_q, term);
	query.addQueryItem(u"media"_q, u"music"_q);
	query.addQueryItem(u"entity"_q, u"song"_q);
	query.addQueryItem(u"limit"_q, u"1"_q);
	auto url = QUrl(u"https://itunes.apple.com/search"_q);
	url.setQuery(query);
	auto request = QNetworkRequest(url);
	request.setHeader(QNetworkRequest::UserAgentHeader, u"Mozilla/5.0"_q);
	request.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	const auto reply = _network->get(request);
	connect(reply, &QNetworkReply::finished, this, [=] {
		reply->deleteLater();
		if (requestId != _coverRequestId || !_cover.isNull()) {
			return;
		}
		const auto results = QJsonDocument::fromJson(reply->readAll()).object()
			.value(u"results"_q).toArray();
		if (!results.isEmpty()) {
			auto art = results.first().toObject()
				.value(u"artworkUrl100"_q).toString();
			if (!art.isEmpty()) {
				art.replace(u"100x100bb"_q, u"600x600bb"_q);
				downloadOnlineCover(requestId, QUrl(art), cachePath);
				return;
			}
		}
		fetchDeezerCover(requestId, term, cachePath);
	});
}

void View::fetchDeezerCover(
		int requestId,
		const QString &term,
		const QString &cachePath) {
	auto query = QUrlQuery();
	query.addQueryItem(u"q"_q, term);
	query.addQueryItem(u"limit"_q, u"1"_q);
	auto url = QUrl(u"https://api.deezer.com/search"_q);
	url.setQuery(query);
	auto request = QNetworkRequest(url);
	request.setHeader(QNetworkRequest::UserAgentHeader, u"Mozilla/5.0"_q);
	request.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	const auto reply = _network->get(request);
	connect(reply, &QNetworkReply::finished, this, [=] {
		reply->deleteLater();
		if (requestId != _coverRequestId || !_cover.isNull()) {
			return;
		}
		const auto data = QJsonDocument::fromJson(reply->readAll()).object()
			.value(u"data"_q).toArray();
		if (!data.isEmpty()) {
			const auto art = data.first().toObject()
				.value(u"album"_q).toObject()
				.value(u"cover_xl"_q).toString();
			if (!art.isEmpty()) {
				downloadOnlineCover(requestId, QUrl(art), cachePath);
			}
		}
	});
}

void View::downloadOnlineCover(
		int requestId,
		const QUrl &url,
		const QString &cachePath) {
	if (!url.isValid()
		|| url.scheme().compare(u"https"_q, Qt::CaseInsensitive) != 0) {
		return;
	}
	auto request = QNetworkRequest(url);
	request.setHeader(QNetworkRequest::UserAgentHeader, u"Mozilla/5.0"_q);
	request.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	const auto reply = _network->get(request);
	const auto abortedForSize = std::make_shared<bool>(false);
	connect(reply, &QNetworkReply::downloadProgress, this, [=](qint64 received, qint64 total) {
		if (received > kMaxCoverBytes || total > kMaxCoverBytes) {
			*abortedForSize = true;
			reply->abort();
		}
	});
	connect(reply, &QIODevice::readyRead, this, [=] {
		if (reply->bytesAvailable() > kMaxCoverBytes) {
			*abortedForSize = true;
			reply->abort();
		}
	});
	connect(reply, &QNetworkReply::finished, this, [=] {
		reply->deleteLater();
		if (*abortedForSize
			|| requestId != _coverRequestId
			|| !_cover.isNull()
			|| reply->error() != QNetworkReply::NoError
			|| reply->bytesAvailable() > kMaxCoverBytes) {
			return;
		}
		const auto finalUrl = reply->url();
		if (!finalUrl.isValid()
			|| finalUrl.scheme().compare(u"https"_q, Qt::CaseInsensitive) != 0) {
			return;
		}
		const auto bytes = reply->read(kMaxCoverBytes + 1);
		if (bytes.isEmpty() || bytes.size() > kMaxCoverBytes) {
			return;
		}
		auto image = QImage();
		if (!image.loadFromData(bytes) || image.isNull()) {
			return;
		}
		QDir().mkpath(CoverCacheDir());
		auto save = QSaveFile(cachePath);
		if (save.open(QIODevice::WriteOnly)) {
			save.write(bytes);
			save.commit();
		}
		applyCover(std::move(image));
	});
}

bool View::isSavedToProfile() const {
	return _document
		&& _controller->session().data().savedMusic().has(_document);
}

void View::toggleProfileMusic() {
	if (!_document) {
		return;
	}
	auto &savedMusic = _controller->session().data().savedMusic();
	if (savedMusic.has(_document)) {
		savedMusic.remove(_document);
		_controller->showToast(u"Removed from profile music"_q);
	} else {
		savedMusic.save(_document, Data::FileOriginMessage(_context));
		_controller->showToast(u"Saved to profile music"_q);
	}
	update();
}

void View::saveToSavedMessages() {
	auto &session = _controller->session();
	const auto item = session.data().message(_context);
	if (!item) {
		_controller->showToast(u"Cannot save this track to Saved Messages"_q);
		return;
	}
	if (item->forbidsForward()) {
		_controller->showToast(u"Forwarding is restricted for this track"_q);
		return;
	}
	const auto savedHistory = session.data().history(session.user());
	session.api().forwardMessages(
		Data::ResolvedForwardDraft{
			.items = { item },
			.options = Data::ForwardOptions::PreserveInfo,
		},
		Api::SendAction(savedHistory));
	_controller->showToast(u"Saved to Saved Messages"_q);
}

bool View::waveAllowed() const {
	return isVisible()
		&& !PowerSaving::On(PowerSaving::kAnimations)
		&& !anim::Disabled();
}

void View::updateWaveTimer() {
	if (!waveAllowed()) {
		_waveTimer.stop();
		_waveClock.invalidate();
		if (_waveAmplitude != 0.0) {
			_waveAmplitude = 0.0;
			update(sliderRect().marginsAdded(QMargins(S(12), S(20), S(12), S(20))));
		}
		return;
	}
	const auto playing = Media::Player::ShowPauseIcon(_state.state);
	const auto isWavy = Extera::Md3::Enabled() && WavySeekbarEnabled();
	if ((playing && isWavy && !_seeking) || _waveAmplitude > 0.0) {
		if (!_waveTimer.isActive()) {
			_waveClock.start();
			_waveTimer.start();
		}
	}
}

void View::applyCover(QImage image) {
	_wasTop = _top;
	_wasBottom = _bottom;
	if (image.isNull()) {
		_coverAccent = QColor();
		_blurredBackdrop = QImage();
		_top = QColor(52, 52, 64);
		_bottom = QColor(18, 18, 24);
	} else {
		_cover = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
		const auto tiny = _cover.scaled(
			4,
			4,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation);
		if (!tiny.isNull() && tiny.width() >= 2 && tiny.height() >= 2) {
			_top = Darken(tiny.pixelColor(0, 0), 0.72);
			_bottom = Darken(tiny.pixelColor(tiny.width() - 1, tiny.height() - 1), 0.38);
			auto best = QColor();
			auto bestScore = -1.;
			for (auto y = 0; y < tiny.height(); ++y) {
				for (auto x = 0; x < tiny.width(); ++x) {
					const auto c = tiny.pixelColor(x, y);
					const auto sat = c.hslSaturationF();
					const auto l = c.lightnessF();
					const auto score = sat * (1.0 - std::abs(l - 0.52));
					if (score > bestScore) {
						bestScore = score;
						best = c;
					}
				}
			}
			_coverAccent = best.isValid() ? best : tiny.pixelColor(0, 0);
		} else {
			_coverAccent = QColor();
			_top = QColor(52, 52, 64);
			_bottom = QColor(18, 18, 24);
		}
		_backdrop = _cover.scaled(
			12,
			12,
			Qt::KeepAspectRatioByExpanding,
			Qt::SmoothTransformation);
		_blurredBackdrop = Extera::Md3::BlurBackdrop(_cover, 24, 65);
	}
	_colors.stop();
	_colors.start([=] { update(); }, 0., 1., 450, anim::easeOutCirc);
}

void View::requestLyrics() {
	const auto requestId = ++_requestId;
	_lyrics = Lyrics::Loading;
	_lines.clear();
	_linesWidth = 0;
	_current = -1;
	_scroll = _scrollFrom = _scrollTo = 0.;
	if (!PlayerShowLyricsCard() || _title.isEmpty()) {
		_lyrics = Lyrics::None;
		return;
	}
	const auto source = PlayerLyricsSource();
	if (source == 2) {
		tryNetEase(requestId);
		return;
	}
	const auto title = CleanTitle(_title);
	const auto artist = CleanTitle(_performer);
	const auto firstArtist = FirstArtist(artist);
	const auto duration = int(length() / 1000);
	auto urls = std::vector<std::pair<QUrl, bool>>();
	const auto add = [&](
			const QString &path,
			std::vector<std::pair<QString, QString>> items,
			bool single) {
		auto query = QUrlQuery();
		for (const auto &[key, value] : items) {
			if (!value.isEmpty()) {
				query.addQueryItem(key, value);
			}
		}
		auto url = QUrl(u"https://lrclib.net/api/"_q + path);
		url.setQuery(query);
		urls.emplace_back(url, single);
	};
	if (!artist.isEmpty()) {
		add(u"get"_q, {
			{ u"track_name"_q, title },
			{ u"artist_name"_q, artist },
			{ u"duration"_q, duration ? QString::number(duration) : QString() },
		}, true);
		add(u"search"_q, {
			{ u"track_name"_q, title },
			{ u"artist_name"_q, firstArtist },
		}, false);
		add(u"search"_q, { { u"q"_q, firstArtist + ' ' + title } }, false);
	}
	add(u"search"_q, { { u"track_name"_q, title } }, false);
	add(u"search"_q, { { u"q"_q, _title } }, false);
	tryLyrics(requestId, std::move(urls), 0);
}

void View::tryLyrics(
		int requestId,
		std::vector<std::pair<QUrl, bool>> urls,
		int index,
		int attempt) {
	if (index >= int(urls.size())) {
		if (PlayerLyricsSource() == 1) {
			_lyrics = Lyrics::None;
			update();
		} else {
			tryNetEase(requestId);
		}
		return;
	}
	auto request = QNetworkRequest(urls[index].first);
	request.setHeader(QNetworkRequest::UserAgentHeader, u"MoltenGram-Desktop"_q);
	const auto single = urls[index].second;
	const auto reply = _network->get(request);
	connect(reply, &QNetworkReply::finished, this, [=] {
		reply->deleteLater();
		if (requestId != _requestId) {
			return;
		}
		const auto status = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		const auto failed = (status == 503 || status == 429 || status == 0)
			&& reply->error() != QNetworkReply::NoError;
		if (failed && attempt < 4) {
			base::call_delayed(1500 * (attempt + 1), this, [=] {
				if (requestId == _requestId) {
					tryLyrics(requestId, urls, index, attempt + 1);
				}
			});
			return;
		}
		const auto document = QJsonDocument::fromJson(reply->readAll());
		if (single) {
			if (applyLyrics(document.object())) {
				return;
			}
		} else {
			const auto duration = length() / 1000;
			auto best = QJsonObject();
			auto bestScore = -1;
			for (const auto &entry : document.array()) {
				const auto object = entry.toObject();
				const auto synced = !object.value(
					u"syncedLyrics"_q).toString().isEmpty();
				const auto plain = !object.value(
					u"plainLyrics"_q).toString().isEmpty();
				if (!synced && !plain) {
					continue;
				}
				const auto diff = duration
					? std::abs(object.value(u"duration"_q).toDouble()
						- duration)
					: 0.;
				if (duration && diff > 15.) {
					continue;
				}
				const auto score = (synced ? 100 : 0)
					+ (diff <= 3. ? 50 : diff <= 8. ? 20 : 0);
				if (score > bestScore) {
					bestScore = score;
					best = object;
				}
			}
			if (bestScore >= 0 && applyLyrics(best)) {
				return;
			}
		}
		tryLyrics(requestId, urls, index + 1);
	});
}

void View::tryNetEase(int requestId) {
	auto query = QUrlQuery();
	query.addQueryItem(
		u"s"_q,
		(CleanTitle(_performer) + ' ' + CleanTitle(_title)).trimmed());
	query.addQueryItem(u"type"_q, u"1"_q);
	query.addQueryItem(u"limit"_q, u"8"_q);
	auto url = QUrl(u"https://music.163.com/api/search/get"_q);
	url.setQuery(query);
	auto request = QNetworkRequest(url);
	request.setHeader(QNetworkRequest::UserAgentHeader, u"Mozilla/5.0"_q);
	const auto reply = _network->get(request);
	connect(reply, &QNetworkReply::finished, this, [=] {
		reply->deleteLater();
		if (requestId != _requestId) {
			return;
		}
		const auto songs = QJsonDocument::fromJson(reply->readAll()).object(
		).value(u"result"_q).toObject().value(u"songs"_q).toArray();
		const auto duration = length();
		auto best = qint64(0);
		auto bestDiff = crl::time(-1);
		for (const auto &entry : songs) {
			const auto song = entry.toObject();
			const auto diff = duration
				? std::abs(crl::time(song.value(u"duration"_q).toDouble())
					- duration)
				: crl::time(0);
			if (duration && diff > 15000) {
				continue;
			}
			if (bestDiff < 0 || diff < bestDiff) {
				bestDiff = diff;
				best = qint64(song.value(u"id"_q).toDouble());
			}
		}
		if (best) {
			loadNetEaseLyric(requestId, best);
		} else {
			_lyrics = Lyrics::None;
			update();
		}
	});
}

void View::loadNetEaseLyric(int requestId, qint64 id) {
	auto url = QUrl(u"https://music.163.com/api/song/lyric"_q);
	auto query = QUrlQuery();
	query.addQueryItem(u"id"_q, QString::number(id));
	query.addQueryItem(u"lv"_q, u"1"_q);
	url.setQuery(query);
	auto request = QNetworkRequest(url);
	request.setHeader(QNetworkRequest::UserAgentHeader, u"Mozilla/5.0"_q);
	const auto reply = _network->get(request);
	connect(reply, &QNetworkReply::finished, this, [=] {
		reply->deleteLater();
		if (requestId != _requestId) {
			return;
		}
		const auto lyric = QJsonDocument::fromJson(reply->readAll()).object(
		).value(u"lrc"_q).toObject().value(u"lyric"_q).toString();
		auto object = QJsonObject();
		object.insert(u"syncedLyrics"_q, lyric);
		if (lyric.isEmpty() || !applyLyrics(object)) {
			_lyrics = Lyrics::None;
			update();
		}
	});
}

bool View::applyLyrics(const QJsonObject &object) {
	const auto synced = object.value(u"syncedLyrics"_q).toString();
	const auto plain = object.value(u"plainLyrics"_q).toString();
	if (!synced.isEmpty()) {
		_lines = ParseSynced(synced);
		if (!_lines.empty()) {
			_lyrics = Lyrics::Synced;
		}
	}
	if (_lines.empty() && !plain.isEmpty()) {
		for (const auto &text : plain.split('\n')) {
			_lines.push_back({ .time = -1, .text = text.trimmed() });
		}
		_lyrics = Lyrics::Plain;
	}
	if (_lines.empty()) {
		return false;
	}
	_linesWidth = 0;
	_current = -1;
	updateCurrentLine();
	update();
	return true;
}

void View::refreshFonts() {
	const auto sz = PlayerLyricsSize();
	const auto basePt = (sz == 0) ? 15 : (sz == 2) ? 20 : 17;
	const auto activePt = (sz == 0) ? 18 : (sz == 2) ? 25 : 21;
	_lineFont = style::font(
		S(basePt),
		Extera::Md3::Enabled()
			? style::FontFlags()
			: style::FontFlags(style::FontFlag::Bold),
		0);
	_currentFont = style::font(S(activePt), style::FontFlag::Bold, 0);
	_linesWidth = 0;
}

void View::cyclePlaybackSpeed() {
	const auto &settings = Core::App().settings();
	const auto cur = settings.audioPlaybackSpeed();
	const float64 speeds[] = { 0.75, 1.0, 1.25, 1.5, 2.0 };
	auto next = 1.0;
	for (auto i = 0; i != int(std::size(speeds)); ++i) {
		if (std::abs(cur - speeds[i]) < 0.08) {
			next = speeds[(i + 1) % std::size(speeds)];
			break;
		}
	}
	Core::App().settings().setAudioPlaybackSpeed(next);
	Core::App().saveSettingsDelayed();
	Media::Player::instance()->updatePlaybackSpeed();
	Extera::Config::Instance().setInt(
		u"player_playback_speed"_q,
		int(std::round(next * 100.0)));
	update();
}

void View::cycleSleepTimer() {
	const int mins[] = { 0, 15, 30, 45, 60 };
	auto next = 15;
	for (auto i = 0; i != int(std::size(mins)); ++i) {
		if (_sleepMinutes == mins[i]) {
			next = mins[(i + 1) % std::size(mins)];
			break;
		}
	}
	_sleepMinutes = next;
	_sleepTimer.cancel();
	if (_sleepMinutes > 0) {
		const auto ms = crl::time(_sleepMinutes) * 60 * 1000;
		_sleepDeadlineMs = crl::now() + ms;
		_sleepTimer.callOnce(ms);
	} else {
		_sleepDeadlineMs = 0;
	}
	update();
}

std::vector<Button> View::visibleBottomButtons() const {
	auto list = std::vector<Button>{ Button::Shuffle, Button::Repeat };
	if (ConfigBoolDefault(u"player_show_playlists_btn"_q, true)) {
		list.push_back(Button::Playlists);
	}
	if (ConfigBoolDefault(u"player_show_save_btn"_q, true)) {
		list.push_back(Button::ShowMessage);
	}
	if (ConfigBoolDefault(u"player_show_lyrics_btn"_q, true)
		&& PlayerShowLyricsCard()) {
		list.push_back(Button::CopyLyrics);
	}
	return list;
}

std::vector<Button> View::visibleTopButtons() const {
	auto list = std::vector<Button>();
	if (ConfigBoolDefault(u"player_show_speed_btn"_q, true)) {
		list.push_back(Button::Speed);
	}
	if (ConfigBoolDefault(u"player_show_sleep_btn"_q, true)) {
		list.push_back(Button::Sleep);
	}
	if (ConfigBoolDefault(u"player_show_songrec_btn"_q, true)) {
		list.push_back(Button::SongRec);
	}
	list.push_back(Button::Settings);
	return list;
}

QString View::topButtonLabel(Button button) const {
	const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
	switch (button) {
	case Button::Speed: {
		const auto spd = Core::App().settings().audioPlaybackSpeed();
		return QString::number(spd, 'g', 3) + u"×"_q;
	}
	case Button::Sleep: {
		if (_sleepMinutes <= 0 || _sleepDeadlineMs <= crl::now()) {
			return isRu ? u"Таймер"_q : u"Sleep"_q;
		}
		const auto rem = std::max(
			1,
			int((_sleepDeadlineMs - crl::now() + 59999) / 60000));
		return QString::number(rem) + (isRu ? u"м"_q : u"m"_q);
	}
	case Button::SongRec:
		return u"SongRec"_q;
	case Button::Settings:
		return isRu ? u"Настройки"_q : u"Settings"_q;
	default:
		return QString();
	}
}

QRect View::topButtonRect(Button button) const {
	const auto buttons = visibleTopButtons();
	const auto rightEdge = width() - S(28);
	const auto y = S(10);
	const auto h = S(26);
	const auto gap = S(6);
	auto x = rightEdge;
	for (auto it = buttons.rbegin(); it != buttons.rend(); ++it) {
		const auto label = topButtonLabel(*it);
		const auto w = std::max(
			S(54),
			_timeFont->width(label) + S(20));
		x -= w;
		if (*it == button) {
			return QRect(x, y, w, h);
		}
		x -= gap;
	}
	return QRect();
}

int View::columnWidth() const {
	const auto desired = S(264);
	const auto w = std::max(0, width());
	if (w <= 0) {
		return desired;
	}
	if (PlayerShowLyricsCard() && w >= S(460)) {
		const auto avail = std::max(S(140), (w - S(104)) / 2);
		return std::min(desired, avail);
	}
	return std::min(desired, std::max(S(140), w - S(48)));
}

int View::columnLeft() const {
	const auto baseSize = columnWidth();
	const auto showLyrics = PlayerShowLyricsCard() && (width() >= S(460));
	const auto centeredLayout = !showLyrics && PlayerAutoCenter();
	if (centeredLayout) {
		return std::max(S(16), (width() - baseSize) / 2);
	}
	return std::min(S(40), std::max(S(16), (width() - baseSize) / 2));
}

std::pair<float64, float64> View::sliderTrackBounds(const QRect &rect) const {
	const auto capHalf = Extera::Md3::Enabled()
		? (float64(S(PlayerSeekbarThickness())) * 0.5)
		: float64(S(3));
	const auto inset = std::max(float64(S(2)), capHalf);
	const auto left = float64(rect.x()) + inset;
	const auto right = std::max(left + 1.0, float64(rect.x() + rect.width()) - inset);
	return { left, right };
}

QRect View::coverRect() const {
	const auto baseSize = columnWidth();
	const auto minTop = S(42); // Stay strictly below top action pills (y=10, h=26).
	const auto maxBottom = S(316); // Stay strictly above track title (y=324).
	const auto maxVertical = std::max(S(100), maxBottom - minTop);
	const auto showLyrics = PlayerShowLyricsCard() && (width() >= S(460));
	const auto maxHoriz = showLyrics
		? std::max(S(100), baseSize + S(20))
		: std::max(S(100), width() - S(32));
	const auto maxCover = std::min(maxVertical, maxHoriz);
	const auto minCover = std::min(S(172), maxCover);
	const auto scaled = std::clamp(
		baseSize * PlayerCoverScale() / 100,
		minCover,
		maxCover);
	const auto colCenter = columnLeft() + baseSize / 2;
	const auto topCenter = minTop + maxVertical / 2;
	const auto cx = std::clamp(
		colCenter - scaled / 2,
		S(12),
		std::max(S(12), width() - scaled - S(12)));
	const auto cy = std::clamp(
		topCenter - scaled / 2,
		minTop,
		maxBottom - scaled);
	return QRect(cx, cy, scaled, scaled);
}

QRect View::sliderRect() const {
	const auto baseSize = columnWidth();
	const auto left = columnLeft();
	const auto thick = std::max(S(10), S(PlayerSeekbarThickness() + 4));
	return QRect(left, S(388), baseSize, thick);
}

QPoint View::buttonCenter(Button button) const {
	const auto slider = sliderRect();
	const auto x = slider.x() + slider.width() / 2;
	const auto y = S(456);
	const auto row = y + S(56);
	const auto scaleF = PlayerButtonScale() / 100.0;
	const auto skipDist = int(std::round(S(76) * std::max(0.9, scaleF)));
	switch (button) {
	case Button::Previous: return QPoint(x - skipDist, y);
	case Button::Next: return QPoint(x + skipDist, y);
	case Button::Heart: return QPoint(slider.right() - S(16), S(346));
	case Button::Play: return QPoint(x, y);
	default: break;
	}
	const auto bottom = visibleBottomButtons();
	const auto idxIt = std::find(bottom.begin(), bottom.end(), button);
	if (idxIt != bottom.end()) {
		const auto n = int(bottom.size());
		const auto i = int(std::distance(bottom.begin(), idxIt));
		const auto spacing = int(std::round(S(52) * std::clamp(scaleF, 0.85, 1.15)));
		const auto totalW = (n - 1) * spacing;
		return QPoint(x - totalW / 2 + i * spacing, row);
	}
	return QPoint(x, y);
}

QRect View::lyricsCardRect() const {
	if (!PlayerShowLyricsCard() || width() < S(460)) {
		return QRect();
	}
	const auto left = columnLeft() + columnWidth() + S(36);
	const auto cardW = width() - left - S(28);
	if (cardW < S(80)) {
		return QRect();
	}
	return QRect(left, S(44), cardW, _height - S(68));
}

QRect View::lyricsRect() const {
	const auto card = lyricsCardRect();
	if (card.isEmpty()) {
		return QRect();
	}
	if (Extera::Md3::Enabled()) {
		return card.marginsRemoved(QMargins(S(24), S(20), S(24), S(20)));
	}
	return card.marginsRemoved(QMargins(S(16), S(12), S(16), S(12)));
}

void View::layoutLines() {
	const auto rect = lyricsRect();
	if (rect.isEmpty() || _linesWidth == rect.width()) {
		return;
	}
	_linesWidth = rect.width();
	const auto md3 = Extera::Md3::Enabled();
	const auto synced = (_lyrics == Lyrics::Synced);
	auto top = 0;
	for (auto i = 0; i != int(_lines.size()); ++i) {
		auto &line = _lines[i];
		const auto text = line.text.isEmpty() ? u"..."_q : line.text;
		const auto current = synced && (i == _current);
		const auto &font = current ? _currentFont : _lineFont;
		line.top = top;
		line.height = QFontMetrics(font->f).boundingRect(
			QRect(0, 0, rect.width(), 10000),
			Qt::TextWordWrap,
			text).height();
		top += line.height + (md3 ? S(10) : S(14));
	}
	_linesHeight = top;
}

void View::updateCurrentLine() {
	if (_lyrics != Lyrics::Synced || _lines.empty()) {
		return;
	}
	layoutLines();
	const auto now = position();
	auto current = -1;
	for (auto i = 0; i != int(_lines.size()); ++i) {
		if (_lines[i].time <= now) {
			current = i;
		} else {
			break;
		}
	}
	if (current == _current) {
		return;
	}
	_current = current;
	_linesWidth = 0;
	layoutLines();
	if (!PlayerLyricsAutoScroll()) {
		return;
	}
	const auto rect = lyricsRect();
	if (rect.isEmpty()) {
		return;
	}
	const auto &line = _lines[std::max(current, 0)];
	const auto target = std::clamp(
		float64(line.top + line.height / 2 - rect.height() / 3),
		0.,
		float64(std::max(_linesHeight - rect.height() / 2, 0)));
	_scrollFrom = _scroll;
	_scrollTo = target;
	_scrollAnimation.stop();
	_scrollAnimation.start([=] {
		_scroll = _scrollFrom
			+ (_scrollTo - _scrollFrom) * _scrollAnimation.value(1.);
		update();
	}, 0., 1., 420, anim::easeOutCirc);
}

Button View::buttonAt(QPoint point, int *line) const {
	for (const auto b : visibleTopButtons()) {
		if (topButtonRect(b).contains(point)) {
			return b;
		}
	}
	const auto scaleF = PlayerButtonScale() / 100.0;
	const auto radius = int(std::round(S(26) * scaleF));
	for (const auto button : { Button::Previous, Button::Play, Button::Next }) {
		const auto center = buttonCenter(button);
		if ((point - center).manhattanLength() <= radius * 1.4) {
			return button;
		}
	}
	for (const auto button : visibleBottomButtons()) {
		const auto center = buttonCenter(button);
		if ((point - center).manhattanLength() <= int(std::round(S(22) * scaleF))) {
			return button;
		}
	}
	if ((point - buttonCenter(Button::Heart)).manhattanLength() <= S(22)) {
		return Button::Heart;
	}
	if (sliderRect().marginsAdded({ S(6), S(12), S(6), S(12) }).contains(point)) {
		return Button::Slider;
	}
	const auto rect = lyricsRect();
	if (PlayerShowLyricsCard() && _lyrics == Lyrics::Synced && rect.contains(point)) {
		const auto y = point.y() - rect.y() + int(_scroll);
		for (auto i = 0; i != int(_lines.size()); ++i) {
			const auto &entry = _lines[i];
			if (y >= entry.top && y < entry.top + entry.height) {
				if (line) {
					*line = i;
				}
				return Button::Line;
			}
		}
	}
	return Button::None;
}

void View::seekTo(float64 progress) {
	const auto instance = Media::Player::instance();
	instance->startSeeking(Type::Song);
	instance->finishSeeking(Type::Song, std::clamp(progress, 0., 1.));
}

void View::mouseMoveEvent(QMouseEvent *e) {
	if (_seeking) {
		const auto [left, right] = sliderTrackBounds(sliderRect());
		_seekValue = std::clamp(
			(float64(e->pos().x()) - left) / (right - left),
			0.,
			1.);
		update();
		return;
	}
	if (_swipingCover) {
		const auto dx = e->pos().x() - _swipeStart.x();
		if (std::abs(dx) >= S(56)) {
			_swipingCover = false;
			const auto instance = Media::Player::instance();
			if (dx < 0) {
				if (!Extera::Playlists::HasActiveQueue() || !Extera::Playlists::PlayNext()) {
					instance->next(Type::Song);
				}
			} else {
				if (!Extera::Playlists::HasActiveQueue() || !Extera::Playlists::PlayPrevious()) {
					instance->previous(Type::Song);
				}
			}
		}
		return;
	}
	const auto over = buttonAt(e->pos());
	if (_over != over) {
		_over = over;
		setCursor((over == Button::None)
			? style::cur_default
			: style::cur_pointer);
		update();
	}
}

void View::leaveEventHook(QEvent *e) {
	if (!_seeking && _over != Button::None) {
		_over = Button::None;
		setCursor(style::cur_default);
		update();
	}
}

void View::mousePressEvent(QMouseEvent *e) {
	if (e->button() != Qt::LeftButton) {
		return;
	}
	const auto button = buttonAt(e->pos());
	_pressedButton = button;
	_longPressTriggered = false;
	_longPressTimer.cancel();
	if (button == Button::Heart || button == Button::Playlists) {
		_longPressTimer.callOnce(kLongPressMs);
	}
	if (button == Button::Slider && length() > 0) {
		_seeking = true;
		Media::Player::instance()->startSeeking(Type::Song);
		mouseMoveEvent(e);
	} else if (button == Button::None
		&& PlayerSwipeTrack()
		&& coverRect().contains(e->pos())) {
		_swipingCover = true;
		_swipeStart = e->pos();
	}
}

void View::mouseReleaseEvent(QMouseEvent *e) {
	if (e->button() != Qt::LeftButton) {
		return;
	}
	_longPressTimer.cancel();
	_swipingCover = false;
	const auto wasLongPress = std::exchange(_longPressTriggered, false);
	const auto pressed = std::exchange(_pressedButton, Button::None);
	if (_seeking) {
		_seeking = false;
		Media::Player::instance()->finishSeeking(Type::Song, _seekValue);
		updateWaveTimer();
		update();
		return;
	}
	if (wasLongPress) {
		return;
	}
	auto line = -1;
	const auto released = buttonAt(e->pos(), &line);
	if (released == Button::None || released != pressed) {
		return;
	}
	const auto instance = Media::Player::instance();
	switch (released) {
	case Button::Previous:
		if (!Extera::Playlists::HasActiveQueue() || !Extera::Playlists::PlayPrevious()) {
			instance->previous(Type::Song);
		}
		break;
	case Button::Next:
		if (!Extera::Playlists::HasActiveQueue() || !Extera::Playlists::PlayNext()) {
			instance->next(Type::Song);
		}
		break;
	case Button::Play: instance->playPause(Type::Song); break;
	case Button::Heart: toggleProfileMusic(); break;
	case Button::Speed: cyclePlaybackSpeed(); break;
	case Button::Sleep: cycleSleepTimer(); break;
	case Button::SongRec: Extera::SongRec::RecognizeCurrentPlayback(_controller); break;
	case Button::Settings: ShowSettingsBox(_controller); break;
	case Button::Playlists:
		if (_document) {
			Extera::Playlists::ShowAddToPlaylistBox(_controller, _document, _context);
		} else {
			Extera::Playlists::ShowPlaylistsBox(_controller);
		}
		break;
	case Button::Shuffle: {
		auto &settings = Core::App().settings();
		settings.setPlayerOrderMode(
			(settings.playerOrderMode() == Media::OrderMode::Shuffle)
				? Media::OrderMode::Default
				: Media::OrderMode::Shuffle);
		Core::App().saveSettingsDelayed();
		update();
	} break;
	case Button::Repeat: {
		auto &settings = Core::App().settings();
		const auto mode = settings.playerRepeatMode();
		settings.setPlayerRepeatMode((mode == Media::RepeatMode::None)
			? Media::RepeatMode::All
			: (mode == Media::RepeatMode::All)
			? Media::RepeatMode::One
			: Media::RepeatMode::None);
		Core::App().saveSettingsDelayed();
		update();
	} break;
	case Button::ShowMessage:
		if (const auto item = _controller->session().data().message(
				_context)) {
			const auto weak = QPointer<View>(this);
			_controller->showMessage(item);
			if (!weak) {
				return;
			}
			for (auto w = parentWidget(); w; w = w->parentWidget()) {
				if (const auto box = dynamic_cast<Ui::BoxContent*>(w)) {
					box->closeBox();
					break;
				}
			}
		}
		break;
	case Button::CopyLyrics:
		if (!_lines.empty()) {
			auto text = QStringList();
			for (const auto &entry : _lines) {
				text.push_back(entry.text);
			}
			if (const auto clipboard = QGuiApplication::clipboard()) {
				clipboard->setText(text.join('\n'));
				_controller->showToast(tr::lng_exd_player_lyrics_copied(tr::now));
			}
		}
		break;
	case Button::Line:
		if (line >= 0 && length() > 0) {
			seekTo(float64(_lines[line].time) / length());
		}
		break;
	default: break;
	}
}

void View::wheelEvent(QWheelEvent *e) {
	if (PlayerSwipeTrack()) {
		const auto dx = e->angleDelta().x();
		const auto nowMs = crl::now();
		if (std::abs(dx) >= 60 && (nowMs - _lastWheelSwitchMs) > 350) {
			_lastWheelSwitchMs = nowMs;
			const auto instance = Media::Player::instance();
			if (dx < 0) {
				if (!Extera::Playlists::HasActiveQueue() || !Extera::Playlists::PlayNext()) {
					instance->next(Type::Song);
				}
			} else {
				if (!Extera::Playlists::HasActiveQueue() || !Extera::Playlists::PlayPrevious()) {
					instance->previous(Type::Song);
				}
			}
			return;
		}
	}
	if (!PlayerShowLyricsCard()
		|| (_lyrics != Lyrics::Plain && _lyrics != Lyrics::Synced)) {
		return;
	}
	layoutLines();
	const auto rect = lyricsRect();
	if (rect.isEmpty()) {
		return;
	}
	_scrollAnimation.stop();
	_scroll = std::clamp(
		_scroll - e->angleDelta().y() / 2.,
		0.,
		float64(std::max(_linesHeight - rect.height() / 2, 0)));
	update();
}

void View::keyPressEvent(QKeyEvent *e) {
	if (e->key() == Qt::Key_Space) {
		Media::Player::instance()->playPause(Type::Song);
		e->accept();
		return;
	}
	if (PlayerSwipeTrack() && e->key() == Qt::Key_Left) {
		const auto instance = Media::Player::instance();
		if (!Extera::Playlists::HasActiveQueue() || !Extera::Playlists::PlayPrevious()) {
			instance->previous(Type::Song);
		}
		e->accept();
		return;
	}
	if (PlayerSwipeTrack() && e->key() == Qt::Key_Right) {
		const auto instance = Media::Player::instance();
		if (!Extera::Playlists::HasActiveQueue() || !Extera::Playlists::PlayNext()) {
			instance->next(Type::Song);
		}
		e->accept();
		return;
	}
	Ui::RpWidget::keyPressEvent(e);
}

void View::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	auto hq = PainterHighQualityEnabler(p);

	const auto progress = _colors.value(1.);
	const auto colors = ExdPalette(_coverAccent);
	const auto radius = st::boxRadius;
	auto clip = QPainterPath();
	clip.addRoundedRect(rect(), radius, radius);
	p.setClipPath(clip, Qt::IntersectClip);

	auto glassBackdrop = QImage();
	if (colors.bgStyle == 1 && !_blurredBackdrop.isNull()) {
		const auto scaledSize = _blurredBackdrop.size().scaled(
			size(),
			Qt::KeepAspectRatioByExpanding);
		const auto drawRect = QRect(
			(width() - scaledSize.width()) / 2,
			(height() - scaledSize.height()) / 2,
			scaledSize.width(),
			scaledSize.height());
		p.drawImage(drawRect, _blurredBackdrop);
		auto shade = QLinearGradient(0, 0, 0, height());
		shade.setColorAt(0., QColor(12, 12, 18, 125));
		shade.setColorAt(1., QColor(8, 8, 14, 175));
		p.fillRect(rect(), shade);
		glassBackdrop = _blurredBackdrop;
	} else if (colors.bgStyle == 2) {
		auto topColor = Mix(_wasTop, _top, progress);
		auto bottomColor = Mix(_wasBottom, _bottom, progress);
		if (colors.colorStyle == 1) {
			topColor = Darken(colors.accent, 0.52);
			bottomColor = Darken(colors.bg, 0.65);
		}
		auto gradient = QLinearGradient(0, 0, width() / 3, height());
		gradient.setColorAt(0., topColor);
		gradient.setColorAt(1., bottomColor);
		p.fillRect(rect(), gradient);
		if (!_backdrop.isNull()) {
			p.setOpacity(0.28 * progress);
			p.drawImage(rect(), _backdrop);
			p.setOpacity(1.);
			auto shade = QLinearGradient(0, 0, 0, height());
			shade.setColorAt(0., QColor(0, 0, 0, 35));
			shade.setColorAt(1., QColor(0, 0, 0, 130));
			p.fillRect(rect(), shade);
			glassBackdrop = _blurredBackdrop;
		}
	} else {
		p.fillRect(rect(), colors.bg);
		if (!_blurredBackdrop.isNull()) {
			glassBackdrop = _blurredBackdrop;
		}
	}

	const auto glass = Extera::Md3::CurrentLiquidGlassStyle();
	const auto useGlass = glass.enabled
		&& ConfigBoolDefault(u"glass_player"_q, true);

	const auto lyricsCard = lyricsCardRect();
	if (!lyricsCard.isEmpty()) {
		const auto cardRadius = colors.md3 ? S(20) : S(12);
		if (useGlass) {
			auto src = QRect();
			if (!glassBackdrop.isNull() && !size().isEmpty()) {
				const auto scaledSize = glassBackdrop.size().scaled(
					size(),
					Qt::KeepAspectRatioByExpanding);
				if (scaledSize.width() > 0 && scaledSize.height() > 0) {
					const auto offsetX = (width() - scaledSize.width()) / 2.0;
					const auto offsetY = (height() - scaledSize.height()) / 2.0;
					const auto sx = glassBackdrop.width() / float64(scaledSize.width());
					const auto sy = glassBackdrop.height() / float64(scaledSize.height());
					src = QRectF(
						(lyricsCard.x() - offsetX) * sx,
						(lyricsCard.y() - offsetY) * sy,
						lyricsCard.width() * sx,
						lyricsCard.height() * sy).toAlignedRect()
						.intersected(QRect(QPoint(0, 0), glassBackdrop.size()));
				}
			}
			Extera::Md3::PaintLiquidGlass(
				p,
				QRectF(lyricsCard),
				cardRadius,
				glass,
				src.isEmpty() ? nullptr : &glassBackdrop,
				src);
		} else {
			auto card = QPainterPath();
			card.addRoundedRect(lyricsCard, cardRadius, cardRadius);
			p.fillPath(card, colors.card);
		}
	}

	const auto cover = coverRect();
	const auto rawShape = PlayerCoverShape();
	const auto shapeId = (rawShape == -4)
		? Extera::AvatarShapes::ActiveShapeId()
		: rawShape;
	auto path = QPainterPath();
	if (colors.md3 && shapeId >= 0 && shapeId < Extera::AvatarShapes::kShapesCount) {
		path = Extera::AvatarShapes::ShapePath(shapeId, QRectF(cover));
	} else {
		const auto r = float64(S(colors.md3 ? PlayerCoverRadius() : std::min(PlayerCoverRadius(), 12)));
		path.addRoundedRect(cover, r, r);
	}
	if (!_cover.isNull()) {
		p.save();
		p.setClipPath(path, Qt::IntersectClip);
		const auto aspectMode = PlayerCropCover()
			? Qt::KeepAspectRatioByExpanding
			: Qt::KeepAspectRatio;
		const auto scaled = _cover.size().scaled(cover.size(), aspectMode);
		if (!PlayerCropCover()) {
			p.fillPath(path, colors.bgStyle == 0 ? colors.raised : QColor(0, 0, 0, 80));
		}
		p.drawImage(
			QRect(
				cover.x() + (cover.width() - scaled.width()) / 2,
				cover.y() + (cover.height() - scaled.height()) / 2,
				scaled.width(),
				scaled.height()),
			_cover);
		p.restore();
	} else {
		p.fillPath(path, colors.bgStyle == 0 ? colors.raised : QColor(255, 255, 255, 28));
		p.setPen(colors.bgStyle == 0 ? colors.sub : QColor(255, 255, 255, 150));
		p.setFont(_placeholderFont->f);
		p.drawText(cover, Qt::AlignCenter, QString(QChar(0x266B)));
	}

	paintTopActions(p, colors, glass, useGlass);
	paintControls(p, colors, glass, useGlass);
	paintLyrics(p, colors);
}

void View::paintTopActions(
		QPainter &p,
		const ExdColors &colors,
		const Extera::Md3::LiquidGlassStyle &glass,
		bool useGlass) {
	for (const auto b : visibleTopButtons()) {
		const auto r = topButtonRect(b);
		if (r.isEmpty()) {
			continue;
		}
		const auto active = (b == Button::Sleep && _sleepMinutes > 0)
			|| (b == Button::Speed
				&& !Media::EqualSpeeds(Core::App().settings().audioPlaybackSpeed(), 1.0));
		const auto hovered = (_over == b);
		if (useGlass) {
			Extera::Md3::PaintLiquidGlass(p, QRectF(r), r.height() / 2., glass);
			if (active || hovered) {
				auto hl = colors.accent;
				hl.setAlphaF(active ? 0.25 : 0.14);
				p.setPen(Qt::NoPen);
				p.setBrush(hl);
				p.drawRoundedRect(r, r.height() / 2., r.height() / 2.);
			}
		} else {
			p.setPen(Qt::NoPen);
			p.setBrush(active
				? colors.tonal
				: hovered
				? colors.raised
				: colors.card);
			p.drawRoundedRect(r, r.height() / 2., r.height() / 2.);
		}
		p.setPen(active ? colors.accent : (hovered ? colors.fg : colors.sub));
		p.setFont(_timeFont->f);
		p.drawText(r, Qt::AlignCenter, topButtonLabel(b));
	}
}

void View::paintControlsMd3(
		QPainter &p,
		const ExdColors &colors,
		const Extera::Md3::LiquidGlassStyle &glass,
		bool useGlass) {
	const auto sliderBase = sliderRect();
	const auto rawAlign = PlayerTitleAlign();
	const auto centerTitle = (rawAlign == 2)
		|| (rawAlign == 0 && !PlayerShowLyricsCard() && PlayerAutoCenter());
	const auto textLeft = centerTitle ? sliderBase.x() + S(36) : sliderBase.x();
	const auto textWidth = centerTitle
		? std::max(S(60), sliderBase.width() - S(72))
		: std::max(S(60), sliderBase.width() - S(42));
	const auto titleFlags = (centerTitle ? Qt::AlignHCenter : Qt::AlignLeft)
		| Qt::AlignVCenter;

	p.setPen(colors.fg);
	p.setFont(_titleFont->f);
	p.drawText(
		QRect(textLeft, S(324), textWidth, _titleFont->height),
		titleFlags,
		_titleFont->elided(_title, textWidth));
	p.setPen(colors.sub);
	p.setFont(_subtitleFont->f);
	p.drawText(
		QRect(textLeft, S(350), textWidth, _subtitleFont->height),
		titleFlags,
		_subtitleFont->elided(_performer, textWidth));

	const auto heartCenter = buttonCenter(Button::Heart);
	const auto saved = isSavedToProfile();
	if (saved || _over == Button::Heart) {
		p.setPen(Qt::NoPen);
		p.setBrush(saved ? colors.tonal : colors.raised);
		p.drawEllipse(QPointF(heartCenter), S(18), S(18));
	}
	PaintHeartIcon(
		p,
		heartCenter,
		S(9),
		saved ? colors.accent : (_over == Button::Heart) ? colors.fg : colors.sub,
		saved);

	const auto slider = sliderBase;
	const auto total = length();
	const auto now = position();
	const auto value = (total > 0)
		? std::clamp(float64(now) / total, 0., 1.)
		: 0.;
	const auto cy = slider.y() + slider.height() / 2.0;
	const auto strokeW = float64(S(PlayerSeekbarThickness()));
	const auto indicator = PlayerSeekbarIndicator();
	const auto handleWidth = (indicator == 2)
		? 0.0
		: (indicator == 0)
		? float64((_over == Button::Slider || _seeking) ? S(14) : S(10))
		: float64(_seeking ? S(4) : S(5));
	const auto handleHeight = (indicator == 2)
		? 0.0
		: (indicator == 0)
		? handleWidth
		: float64((_over == Button::Slider || _seeking) ? S(24) : S(20));
	const auto [left, right] = sliderTrackBounds(slider);
	const auto handleCenterX = left + (right - left) * value;
	const auto visualGap = (indicator == 2)
		? 0.0
		: float64(S(4)) + strokeW * 0.35;
	const auto capHalf = strokeW / 2.0;
	const auto waveEnd = handleCenterX - handleWidth / 2.0 - visualGap - capHalf;
	const auto stopX = right;
	const auto restX = std::min(
		stopX,
		handleCenterX + handleWidth / 2.0 + visualGap + capHalf);

	if (restX < stopX) {
		auto trackPen = QPen(colors.tonal, strokeW, Qt::SolidLine, Qt::RoundCap);
		p.setPen(trackPen);
		p.setBrush(Qt::NoBrush);
		p.drawLine(QPointF(restX, cy), QPointF(stopX, cy));
	}
	if (waveEnd > left) {
		auto wavePen = QPen(
			colors.accent,
			strokeW,
			Qt::SolidLine,
			Qt::RoundCap,
			Qt::RoundJoin);
		p.setPen(wavePen);
		p.setBrush(Qt::NoBrush);
		if (_waveAmplitude > 0.0 && WavySeekbarEnabled()) {
			const auto lambda = float64(S(34));
			const auto step = std::max(1.0, float64(S(2)));
			auto wavePath = QPainterPath();
			auto first = true;
			for (auto px = left; ; px += step) {
				const auto last = (px >= waveEnd);
				const auto cx = last ? waveEnd : px;
				const auto y = cy
					+ _waveAmplitude * std::sin(kWaveTau * cx / lambda - _wavePhase);
				if (first) {
					wavePath.moveTo(cx, y);
					first = false;
				} else {
					wavePath.lineTo(cx, y);
				}
				if (last) {
					break;
				}
			}
			p.drawPath(wavePath);
		} else {
			p.drawLine(QPointF(left, cy), QPointF(waveEnd, cy));
		}
	}
	p.setPen(Qt::NoPen);
	p.setBrush(colors.accent);
	if (indicator == 0) {
		p.drawEllipse(QPointF(handleCenterX, cy), handleWidth / 2.0, handleHeight / 2.0);
	} else if (indicator == 1) {
		p.drawRoundedRect(
			QRectF(
				handleCenterX - handleWidth / 2.0,
				cy - handleHeight / 2.0,
				handleWidth,
				handleHeight),
			handleWidth / 2.0,
			handleWidth / 2.0);
	}
	if (stopX > restX + S(1)) {
		p.drawEllipse(QPointF(stopX, cy), float64(S(2)), float64(S(2)));
	}

	p.setFont(_timeFont->f);
	p.setPen(colors.sub);
	const auto timesTop = slider.y() + slider.height() + S(10);
	p.drawText(
		QRect(slider.x(), timesTop, slider.width(), _timeFont->height),
		Qt::AlignLeft,
		FormatTime(now));
	p.drawText(
		QRect(slider.x(), timesTop, slider.width(), _timeFont->height),
		Qt::AlignRight,
		u"-"_q + FormatTime(total - now));

	const auto btnScale = PlayerButtonScale() / 100.0;

	const auto paintSkip = [&](QPoint center, bool forward, bool over) {
		const auto r = int(std::round(S(26) * btnScale));
		if (useGlass) {
			Extera::Md3::PaintLiquidGlass(
				p,
				QRectF(center.x() - r, center.y() - r, r * 2, r * 2),
				r,
				glass);
			if (over) {
				auto ov = colors.accent;
				ov.setAlphaF(0.2);
				p.setPen(Qt::NoPen);
				p.setBrush(ov);
				p.drawEllipse(QPointF(center), r, r);
			}
		} else {
			p.setPen(Qt::NoPen);
			p.setBrush(over ? colors.tonal : colors.raised);
			p.drawEllipse(QPointF(center), r, r);
		}
		p.setPen(Qt::NoPen);
		p.setBrush(colors.fg);
		const auto h = S(7) * btnScale;
		const auto w = S(9) * btnScale;
		const auto dir = forward ? 1 : -1;
		const auto start = center.x() - dir * (w / 2.0 + S(2) * btnScale);
		auto triangle = QPolygonF();
		triangle << QPointF(start, center.y() - h)
			<< QPointF(start + dir * w, center.y())
			<< QPointF(start, center.y() + h);
		p.drawPolygon(triangle);
		const auto barX = forward
			? (start + w)
			: (start - w - S(2) * btnScale);
		p.drawRoundedRect(
			QRectF(barX, center.y() - h, S(2) * btnScale, 2 * h),
			S(1),
			S(1));
	};
	paintSkip(
		buttonCenter(Button::Previous),
		false,
		_over == Button::Previous);
	paintSkip(buttonCenter(Button::Next), true, _over == Button::Next);

	const auto &settings = Core::App().settings();
	const auto shuffle = (settings.playerOrderMode()
		== Media::OrderMode::Shuffle);
	const auto repeat = settings.playerRepeatMode();
	const auto paintIcon = [&](
			Button button,
			const style::icon &icon,
			bool active) {
		const auto center = buttonCenter(button);
		const auto size = int(std::round(S(42) * std::clamp(btnScale, 0.85, 1.2)));
		const auto rect = QRect(
			center.x() - size / 2,
			center.y() - size / 2,
			size,
			size);
		if (active || _over == button) {
			p.setPen(Qt::NoPen);
			p.setBrush(active ? colors.tonal : colors.raised);
			p.drawEllipse(rect);
		}
		icon.paintInCenter(
			p,
			rect,
			active ? colors.accent : (_over == button) ? colors.fg : colors.sub);
	};
	paintIcon(Button::Shuffle, st::mediaPlayerShuffleIcon, shuffle);
	paintIcon(
		Button::Repeat,
		(repeat == Media::RepeatMode::One)
			? st::mediaPlayerRepeatOneIcon
			: st::mediaPlayerRepeatButton.icon,
		repeat != Media::RepeatMode::None);
	if (ConfigBoolDefault(u"player_show_playlists_btn"_q, true)) {
		paintIcon(
			Button::Playlists,
			st::menuIconAddToFolder,
			Extera::Playlists::HasActiveQueue());
	}
	if (ConfigBoolDefault(u"player_show_save_btn"_q, true)) {
		paintIcon(Button::ShowMessage, st::menuIconShowInChat, false);
	}
	if (ConfigBoolDefault(u"player_show_lyrics_btn"_q, true)
		&& PlayerShowLyricsCard()) {
		paintIcon(Button::CopyLyrics, st::menuIconCopy, false);
	}

	const auto play = buttonCenter(Button::Play);
	const auto playRadius = float64(S(32)) * btnScale;
	p.setPen(Qt::NoPen);
	auto playBg = colors.accent;
	if (_over == Button::Play) {
		playBg = QColor(
			anim::interpolate(playBg.red(), colors.fg.red(), 0.12),
			anim::interpolate(playBg.green(), colors.fg.green(), 0.12),
			anim::interpolate(playBg.blue(), colors.fg.blue(), 0.12));
	}
	p.setBrush(playBg);
	p.drawEllipse(QPointF(play), playRadius, playRadius);
	if (useGlass) {
		QLinearGradient gRim(play.x() - playRadius, play.y() - playRadius, play.x() + playRadius, play.y() + playRadius);
		gRim.setColorAt(0., QColor(255, 255, 255, 130));
		gRim.setColorAt(1., QColor(255, 255, 255, 25));
		p.setPen(QPen(QBrush(gRim), 1.4));
		p.setBrush(Qt::NoBrush);
		p.drawEllipse(QPointF(play), playRadius, playRadius);
		p.setPen(Qt::NoPen);
	}
	p.setBrush(colors.onAccent);
	if (Media::Player::ShowPauseIcon(_state.state)) {
		const auto h = S(10) * btnScale;
		p.drawRoundedRect(
			QRectF(play.x() - S(8) * btnScale, play.y() - h, S(5) * btnScale, 2 * h),
			S(2),
			S(2));
		p.drawRoundedRect(
			QRectF(play.x() + S(3) * btnScale, play.y() - h, S(5) * btnScale, 2 * h),
			S(2),
			S(2));
	} else {
		const auto h = S(11) * btnScale;
		auto triangle = QPolygonF();
		triangle << QPointF(play.x() - S(6) * btnScale, play.y() - h)
			<< QPointF(play.x() + S(12) * btnScale, play.y())
			<< QPointF(play.x() - S(6) * btnScale, play.y() + h);
		p.drawPolygon(triangle);
	}
}

void View::paintControlsClassic(
		QPainter &p,
		const ExdColors &colors,
		const Extera::Md3::LiquidGlassStyle &glass,
		bool useGlass) {
	const auto sliderBase = sliderRect();
	const auto showLyrics = PlayerShowLyricsCard() && (width() >= S(460));
	const auto rawAlign = PlayerTitleAlign();
	const auto centerTitle = (rawAlign == 2)
		|| (rawAlign == 0 && !showLyrics && PlayerAutoCenter());
	const auto textLeft = centerTitle ? sliderBase.x() + S(36) : sliderBase.x();
	const auto textWidth = centerTitle
		? std::max(S(60), sliderBase.width() - S(72))
		: std::max(S(60), sliderBase.width() - S(42));
	const auto titleFlags = (centerTitle ? Qt::AlignHCenter : Qt::AlignLeft)
		| Qt::AlignVCenter;

	p.setPen(colors.fg);
	p.setFont(_titleFont->f);
	p.drawText(
		QRect(textLeft, S(324), textWidth, _titleFont->height),
		titleFlags,
		_titleFont->elided(_title, textWidth));
	p.setPen(colors.sub);
	p.setFont(_subtitleFont->f);
	p.drawText(
		QRect(textLeft, S(350), textWidth, _subtitleFont->height),
		titleFlags,
		_subtitleFont->elided(_performer, textWidth));

	const auto heartCenter = buttonCenter(Button::Heart);
	const auto saved = isSavedToProfile();
	if (_over == Button::Heart) {
		p.setPen(Qt::NoPen);
		p.setBrush(colors.raised);
		p.drawEllipse(QPointF(heartCenter), S(16), S(16));
	}
	PaintHeartIcon(
		p,
		heartCenter,
		S(9),
		saved ? colors.accent : (_over == Button::Heart) ? colors.fg : colors.sub,
		saved);

	const auto total = length();
	const auto now = position();
	const auto value = (total > 0)
		? std::clamp(float64(now) / total, 0., 1.)
		: 0.;
	const auto cy = sliderBase.y() + sliderBase.height() / 2.0;
	const auto [left, right] = sliderTrackBounds(sliderBase);
	const auto knobX = left + (right - left) * value;
	const auto trackH = float64(S(3));
	p.setPen(Qt::NoPen);
	auto inactive = colors.sub;
	inactive.setAlphaF(0.32);
	p.setBrush(inactive);
	p.drawRoundedRect(
		QRectF(left, cy - trackH * 0.5, right - left, trackH),
		trackH * 0.5,
		trackH * 0.5);
	if (knobX > left) {
		p.setBrush(colors.accent);
		p.drawRoundedRect(
			QRectF(left, cy - trackH * 0.5, knobX - left, trackH),
			trackH * 0.5,
			trackH * 0.5);
	}
	const auto knobR = float64((_over == Button::Slider || _seeking) ? S(6) : S(4));
	p.setBrush(colors.accent);
	p.drawEllipse(QPointF(knobX, cy), knobR, knobR);

	p.setFont(_timeFont->f);
	p.setPen(colors.sub);
	const auto timesTop = sliderBase.y() + sliderBase.height() + S(10);
	p.drawText(
		QRect(sliderBase.x(), timesTop, sliderBase.width(), _timeFont->height),
		Qt::AlignLeft,
		FormatTime(now));
	p.drawText(
		QRect(sliderBase.x(), timesTop, sliderBase.width(), _timeFont->height),
		Qt::AlignRight,
		u"-"_q + FormatTime(total - now));

	const auto btnScale = PlayerButtonScale() / 100.0;
	const auto paintSkip = [&](QPoint center, bool forward, bool over) {
		const auto r = int(std::round(S(24) * btnScale));
		if (useGlass) {
			Extera::Md3::PaintLiquidGlass(
				p,
				QRectF(center.x() - r, center.y() - r, r * 2, r * 2),
				r,
				glass);
		} else if (over) {
			p.setPen(Qt::NoPen);
			p.setBrush(colors.raised);
			p.drawEllipse(QPointF(center), r, r);
		}
		p.setPen(Qt::NoPen);
		p.setBrush(over ? colors.accent : colors.fg);
		const auto h = S(7) * btnScale;
		const auto w = S(9) * btnScale;
		const auto dir = forward ? 1 : -1;
		const auto start = center.x() - dir * (w / 2.0 + S(2) * btnScale);
		auto triangle = QPolygonF();
		triangle << QPointF(start, center.y() - h)
			<< QPointF(start + dir * w, center.y())
			<< QPointF(start, center.y() + h);
		p.drawPolygon(triangle);
		const auto barX = forward
			? (start + w)
			: (start - w - S(2) * btnScale);
		p.drawRect(QRectF(barX, center.y() - h, S(2) * btnScale, 2 * h));
	};
	paintSkip(buttonCenter(Button::Previous), false, _over == Button::Previous);
	paintSkip(buttonCenter(Button::Next), true, _over == Button::Next);

	const auto &settings = Core::App().settings();
	const auto shuffle = (settings.playerOrderMode()
		== Media::OrderMode::Shuffle);
	const auto repeat = settings.playerRepeatMode();
	const auto paintIcon = [&](
			Button button,
			const style::icon &icon,
			bool active) {
		const auto center = buttonCenter(button);
		const auto size = int(std::round(S(40) * std::clamp(btnScale, 0.85, 1.2)));
		const auto rect = QRect(
			center.x() - size / 2,
			center.y() - size / 2,
			size,
			size);
		if (_over == button) {
			p.setPen(Qt::NoPen);
			p.setBrush(colors.raised);
			p.drawEllipse(rect);
		}
		icon.paintInCenter(
			p,
			rect,
			active ? colors.accent : (_over == button) ? colors.fg : colors.sub);
	};
	paintIcon(Button::Shuffle, st::mediaPlayerShuffleIcon, shuffle);
	paintIcon(
		Button::Repeat,
		(repeat == Media::RepeatMode::One)
			? st::mediaPlayerRepeatOneIcon
			: st::mediaPlayerRepeatButton.icon,
		repeat != Media::RepeatMode::None);
	if (ConfigBoolDefault(u"player_show_playlists_btn"_q, true)) {
		paintIcon(
			Button::Playlists,
			st::menuIconAddToFolder,
			Extera::Playlists::HasActiveQueue());
	}
	if (ConfigBoolDefault(u"player_show_save_btn"_q, true)) {
		paintIcon(Button::ShowMessage, st::menuIconShowInChat, false);
	}
	if (ConfigBoolDefault(u"player_show_lyrics_btn"_q, true)
		&& PlayerShowLyricsCard()) {
		paintIcon(Button::CopyLyrics, st::menuIconCopy, false);
	}

	const auto play = buttonCenter(Button::Play);
	const auto playRadius = float64(S(28)) * btnScale;
	p.setPen(Qt::NoPen);
	p.setBrush(colors.accent);
	p.drawEllipse(QPointF(play), playRadius, playRadius);
	p.setBrush(colors.onAccent);
	if (Media::Player::ShowPauseIcon(_state.state)) {
		const auto h = S(9) * btnScale;
		p.drawRect(QRectF(play.x() - S(7) * btnScale, play.y() - h, S(4) * btnScale, 2 * h));
		p.drawRect(QRectF(play.x() + S(3) * btnScale, play.y() - h, S(4) * btnScale, 2 * h));
	} else {
		const auto h = S(10) * btnScale;
		auto triangle = QPolygonF();
		triangle << QPointF(play.x() - S(5) * btnScale, play.y() - h)
			<< QPointF(play.x() + S(10) * btnScale, play.y())
			<< QPointF(play.x() - S(5) * btnScale, play.y() + h);
		p.drawPolygon(triangle);
	}
}

void View::paintControls(
		QPainter &p,
		const ExdColors &colors,
		const Extera::Md3::LiquidGlassStyle &glass,
		bool useGlass) {
	if (colors.md3) {
		paintControlsMd3(p, colors, glass, useGlass);
	} else {
		paintControlsClassic(p, colors, glass, useGlass);
	}
}

void View::paintLyrics(QPainter &p, const ExdColors &colors) {
	const auto rect = lyricsRect();
	if (rect.isEmpty()) {
		return;
	}
	if (_lyrics == Lyrics::Loading || _lyrics == Lyrics::None) {
		p.setPen(colors.sub);
		p.setFont(_subtitleFont->f);
		p.drawText(
			rect,
			Qt::AlignCenter | Qt::TextWordWrap,
			(_lyrics == Lyrics::Loading)
				? tr::lng_exd_player_lyrics_loading(tr::now)
				: tr::lng_exd_player_lyrics_none(tr::now));
		return;
	}
	layoutLines();
	p.save();
	p.setClipRect(rect, Qt::IntersectClip);
	const auto synced = (_lyrics == Lyrics::Synced);
	const auto alignFlag = (PlayerLyricsAlign() == 1)
		? Qt::AlignHCenter
		: Qt::AlignLeft;
	const auto blurFade = PlayerLyricsBlur();
	for (auto i = 0; i != int(_lines.size()); ++i) {
		const auto &line = _lines[i];
		const auto top = rect.y() + line.top - int(_scroll);
		if (top + line.height < rect.y() || top > rect.bottom()) {
			continue;
		}
		const auto current = synced && (i == _current);
		const auto passed = synced && (i < _current);
		const auto edge = std::min(
			top + line.height - rect.y(),
			rect.bottom() - top);
		const auto edgeFade = std::clamp(edge / float64(S(48)), 0., 1.);
		const auto distFade = (synced && !current && blurFade)
			? std::clamp(1.0 - std::abs(i - _current) * 0.12, 0.25, 0.55)
			: 1.0;
		auto color = (current || !synced) ? colors.fg : colors.sub;
		color.setAlphaF(color.alphaF()
			* (current ? 1. : passed ? 0.55 : 0.85)
			* distFade
			* edgeFade);
		p.setPen(color);
		p.setFont((current ? _currentFont : _lineFont)->f);
		p.drawText(
			QRect(rect.x(), top, rect.width(), line.height),
			alignFlag | Qt::AlignTop | Qt::TextWordWrap,
			line.text.isEmpty() ? QString(QChar(0x266A)) : line.text);
	}
	p.restore();
}

void View::contextMenuEvent(QContextMenuEvent *e) {
	const auto button = buttonAt(e->pos());
	if (button == Button::Heart) {
		saveToSavedMessages();
		return;
	}
	if (button == Button::Playlists) {
		Extera::Playlists::ShowPlaylistsBox(_controller);
		return;
	}
	const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
	_pluginMenu = base::make_unique_q<Ui::PopupMenu>(
		this,
		st::popupMenuWithIcons);
	if (_document) {
		_pluginMenu->addAction(
			isRu ? u"Сохранить в «Избранное»"_q : u"Save to Saved Messages"_q,
			[=] { saveToSavedMessages(); },
			&st::menuIconForward);
		_pluginMenu->addAction(
			isRu ? u"Добавить в плейлист"_q : u"Add to Playlist"_q,
			[=] {
				if (_document) {
					Extera::Playlists::ShowAddToPlaylistBox(
						_controller,
						_document,
						_context);
				}
			},
			&st::menuIconAddToFolder);
	}
	_pluginMenu->addAction(
		isRu ? u"Мои плейлисты"_q : u"My Playlists"_q,
		[=] { Extera::Playlists::ShowPlaylistsBox(_controller); },
		&st::menuIconFave);
	_pluginMenu->addAction(
		isRu ? u"Распознать трек (SongRec)"_q : u"Identify Music (SongRec)"_q,
		[=] { Extera::SongRec::RecognizeCurrentPlayback(_controller); },
		&st::menuIconSoundOn);
	_pluginMenu->addAction(
		isRu ? u"Скорость воспроизведения"_q : u"Cycle Playback Speed"_q,
		[=] { cyclePlaybackSpeed(); },
		&st::playerSpeedNormal);
	_pluginMenu->addAction(
		isRu ? u"Таймер сна"_q : u"Cycle Sleep Timer"_q,
		[=] { cycleSleepTimer(); },
		&st::menuIconSchedule);
	_pluginMenu->addAction(
		isRu ? u"Настройки плеера"_q : u"Player Settings"_q,
		[=] { ShowSettingsBox(_controller); },
		&st::menuIconSettings);

	const auto items = Extera::Plugins::PlayerMenuItems();
	if (!items.empty()) {
		_pluginMenu->addSeparator();
		for (const auto &[id, text] : items) {
			const auto itemId = id;
			_pluginMenu->addAction(text, [=] {
				Extera::Plugins::PlayerMenuClick(itemId);
			});
		}
	}
	_pluginMenu->popup(e->globalPos());
}

} // namespace

void ShowSettingsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
		box->setTitle(rpl::single(isRu ? u"Настройки плеера"_q : u"Music Player Settings"_q));
		const auto boxW = std::max(st::boxWideWidth, style::ConvertScale(540));
		box->setWidth(boxW);
		const auto content = box->verticalLayout();

		const auto addToggle = [&](
				const QString &key,
				const QString &label,
				bool def) {
			const auto b = content->add(object_ptr<Ui::SettingsButton>(
				content,
				rpl::single(label),
				st::settingsButtonNoIcon));
			b->setAllowTextLines();
			b->toggleOn(rpl::single(ConfigBoolDefault(key, def)));
			b->toggledChanges(
			) | rpl::filter([=](bool v) {
				return v != ConfigBoolDefault(key, def);
			}) | rpl::on_next([=](bool v) {
				Extera::Config::Instance().setBool(key, v);
			}, b->lifetime());
		};

		const auto addChoice = [&](
				const QString &key,
				const QString &label,
				std::vector<std::pair<int, QString>> options,
				int def) {
			const auto btn = Settings::AddButtonWithLabel(
				content,
				rpl::single(label),
				Extera::Config::Instance().intChanges(key) | rpl::map([=](int v) {
					for (const auto &[id, txt] : options) {
						if (id == v) return txt;
					}
					for (const auto &[id, txt] : options) {
						if (id == def) return txt;
					}
					return options.empty() ? QString() : options.front().second;
				}),
				st::settingsButtonNoIcon);
			btn->setAllowTextLines();
			btn->setClickedCallback([=] {
				controller->show(Box([=](not_null<Ui::GenericBox*> choice) {
					choice->setWidth(std::max(st::boxWideWidth, style::ConvertScale(460)));
					auto texts = std::vector<QString>();
					const auto cur = Extera::Config::Instance().valueOf(key).toInt(def);
					auto sel = 0;
					for (auto i = 0; i != int(options.size()); ++i) {
						texts.push_back(options[i].second);
						if (options[i].first == cur) sel = i;
					}
					SingleChoiceBox(choice, {
						.title = rpl::single(label),
						.options = texts,
						.initialSelection = sel,
						.callback = [=](int idx) {
							if (idx >= 0 && idx < int(options.size())) {
								Extera::Config::Instance().setInt(key, options[idx].first);
							}
						},
					});
				}));
			});
		};

		const auto addSlider = [&](
				const QString &key,
				const QString &label,
				int def,
				int minVal,
				int maxVal,
				Fn<QString(int)> fmt) {
			const auto row = content->add(object_ptr<Ui::VerticalLayout>(content));
			row->add(
				object_ptr<Ui::FlatLabel>(row, rpl::single(label), st::defaultFlatLabel),
				QMargins(st::boxRowPadding.left(), style::ConvertScale(6), st::boxRowPadding.right(), 0));
			auto sw = Settings::MakeSliderWithLabel(
				row,
				st::settingsScale,
				st::settingsScaleLabel,
				st::normalFont->spacew * 2,
				st::settingsScaleLabel.style.font->width(fmt(maxVal)),
				true);
			const auto valueLabel = sw.label;
			const auto valueSlider = sw.slider;
			row->add(std::move(sw.widget), st::settingsBigScalePadding);
			const auto cur = ConfigIntClamped(key, def, minVal, maxVal);
			valueSlider->setMaterialStyle(Extera::Md3::Sliders());
			valueLabel->setText(fmt(cur));
			valueSlider->setPseudoDiscrete(
				maxVal - minVal + 1,
				[=](int i) { return minVal + i; },
				cur,
				[=](int v) {
					valueLabel->setText(fmt(v));
					Extera::Config::Instance().setInt(key, v);
				},
				[=](int v) {
					valueLabel->setText(fmt(v));
					Extera::Config::Instance().setInt(key, v);
				});
		};

		Ui::AddSubsectionTitle(content, rpl::single(isRu ? u"Внешний вид и палитра"_q : u"Appearance & Palette"_q));
		addChoice(u"player_bg_style"_q, isRu ? u"Стиль фона"_q : u"Background Style"_q, {
			{ 0, isRu ? u"Тема"_q : u"Theme"_q },
			{ 1, isRu ? u"Размытая обложка"_q : u"Blurred Cover"_q },
			{ 2, isRu ? u"Градиент"_q : u"Gradient"_q },
		}, 2);
		addChoice(u"player_color_style"_q, isRu ? u"Цветовая схема"_q : u"Color Palette Source"_q, {
			{ 0, isRu ? u"Цвета обложки"_q : u"Album Cover"_q },
			{ 1, isRu ? u"Акцент темы / Monet"_q : u"Theme / Monet"_q },
		}, 0);
		{
			auto palOpts = std::vector<std::pair<int, QString>>{
				{ -1, isRu ? u"Как в системе (Monet)"_q : u"Follow App Monet"_q },
			};
			for (const auto id : Extera::Md3::MonetPaletteStyles()) {
				if (id >= 0) {
					palOpts.push_back({ id, Extera::Md3::MonetPaletteName(id, isRu) });
				}
			}
			addChoice(u"player_monet_palette"_q, isRu ? u"Стиль палитры Monet"_q : u"Monet Palette Style"_q, std::move(palOpts), -1);
		}

		Ui::AddSkip(content);
		Ui::AddSubsectionTitle(content, rpl::single(isRu ? u"Обложка и компоновка"_q : u"Cover Art & Layout"_q));
		{
			auto shapeOpts = std::vector<std::pair<int, QString>>{
				{ -4, isRu ? u"Как аватарки"_q : u"Follow Avatar Shape"_q },
				{ -1, isRu ? u"Скруглённый квадрат"_q : u"Rounded Rect"_q },
			};
			for (auto i = 0; i < Extera::AvatarShapes::kShapesCount; ++i) {
				shapeOpts.push_back({ i, Extera::AvatarShapes::ShapeName(i) });
			}
			addChoice(u"player_cover_shape"_q, isRu ? u"Форма обложки"_q : u"Cover Shape"_q, std::move(shapeOpts), -1);
		}
		addSlider(u"player_cover_scale"_q, isRu ? u"Размер обложки"_q : u"Cover Scale"_q, 100, 70, 120, [](int v) { return QString::number(v) + u"%"_q; });
		addSlider(u"player_cover_radius"_q, isRu ? u"Скругление обложки"_q : u"Cover Corner Radius"_q, 20, 0, 32, [](int v) { return QString::number(v) + u" px"_q; });
		addToggle(u"player_crop_cover"_q, isRu ? u"Обрезать обложку по квадрату"_q : u"Crop Cover Art to Fill"_q, true);
		addToggle(u"player_online_cover"_q, isRu ? u"Загружать обложки из сети"_q : u"Fetch High-Res Online Covers"_q, true);
		addChoice(u"player_title_align"_q, isRu ? u"Выравнивание названия"_q : u"Title Alignment"_q, {
			{ 0, isRu ? u"Автоцентрирование"_q : u"Auto-Center"_q },
			{ 1, isRu ? u"Слева"_q : u"Left"_q },
			{ 2, isRu ? u"По центру"_q : u"Center"_q },
		}, 0);
		addToggle(u"player_auto_center"_q, isRu ? u"Автоцентрирование без текста песни"_q : u"Auto-Center Layout When Lyrics Hidden"_q, true);
		addSlider(u"player_button_scale"_q, isRu ? u"Масштаб кнопок"_q : u"Controls & Button Scale"_q, 100, 75, 135, [](int v) { return QString::number(v) + u"%"_q; });
		addToggle(u"player_swipe_track"_q, isRu ? u"Переключение треков жестом / стрелками"_q : u"Swipe / Wheel / Keys to Switch Track"_q, true);

		Ui::AddSkip(content);
		Ui::AddSubsectionTitle(content, rpl::single(isRu ? u"Волнообразная полоса перемотки"_q : u"Wavy Seekbar"_q));
		addToggle(u"player_wavy_seekbar"_q, isRu ? u"Волнообразная полоса перемотки"_q : u"Enable Wavy Seekbar"_q, true);
		addSlider(u"player_wave_amplitude"_q, isRu ? u"Амплитуда волны"_q : u"Wave Amplitude"_q, 4, 1, 12, [](int v) { return QString::number(v) + u" px"_q; });
		addSlider(u"player_wave_speed"_q, isRu ? u"Скорость волны"_q : u"Wave Speed"_q, 6, 1, 20, [](int v) { return QString::number(v); });
		addSlider(u"player_seekbar_thickness"_q, isRu ? u"Толщина полосы"_q : u"Seekbar Thickness"_q, 4, 2, 10, [](int v) { return QString::number(v) + u" px"_q; });
		addChoice(u"player_seekbar_indicator"_q, isRu ? u"Ползунок перемотки"_q : u"Seekbar Handle"_q, {
			{ 0, isRu ? u"Точка (Dot)"_q : u"Dot"_q },
			{ 1, isRu ? u"Вертикальная черта (MD3)"_q : u"Bar (MD3)"_q },
			{ 2, isRu ? u"Скрыть"_q : u"Hidden"_q },
		}, 0);

		Ui::AddSkip(content);
		Ui::AddSubsectionTitle(content, rpl::single(isRu ? u"Тексты песен (Lyrics) и SongRec"_q : u"Lyrics & SongRec"_q));
		addToggle(u"player_lrclib_lyrics"_q, isRu ? u"Показывать текст песни и караоке"_q : u"Show Synced Karaoke Lyrics"_q, true);
		addChoice(u"player_lyrics_source"_q, isRu ? u"Источник текстов"_q : u"Lyrics Source"_q, {
			{ 0, isRu ? u"Авто (LrcLib + NetEase)"_q : u"Auto (LrcLib + NetEase)"_q },
			{ 1, u"LrcLib"_q },
			{ 2, u"NetEase"_q },
		}, 0);
		addChoice(u"player_lyrics_align"_q, isRu ? u"Выравнивание текста песни"_q : u"Lyrics Alignment"_q, {
			{ 0, isRu ? u"Слева"_q : u"Left"_q },
			{ 1, isRu ? u"По центру"_q : u"Center"_q },
		}, 1);
		addChoice(u"player_lyrics_size"_q, isRu ? u"Размер шрифта текста"_q : u"Lyrics Text Size"_q, {
			{ 0, isRu ? u"Обычный"_q : u"Normal"_q },
			{ 1, isRu ? u"Крупный"_q : u"Large"_q },
			{ 2, isRu ? u"Огромный"_q : u"Huge"_q },
		}, 1);
		addToggle(u"player_lyrics_autoscroll"_q, isRu ? u"Автопрокрутка караоке"_q : u"Auto-Scroll Synced Lyrics"_q, true);
		addToggle(u"player_lyrics_blur"_q, isRu ? u"Приглушать неактивные строки"_q : u"Fade Inactive Lyric Lines"_q, false);

		Ui::AddSkip(content);
		Ui::AddSubsectionTitle(content, rpl::single(isRu ? u"Кнопки и воспроизведение"_q : u"Action Buttons & Playback"_q));
		addToggle(u"player_remember_speed"_q, isRu ? u"Запоминать скорость воспроизведения"_q : u"Remember Playback Speed"_q, true);
		addToggle(u"player_show_speed_btn"_q, isRu ? u"Кнопка скорости"_q : u"Show Speed Button"_q, true);
		addToggle(u"player_show_sleep_btn"_q, isRu ? u"Кнопка таймера сна"_q : u"Show Sleep Timer Button"_q, true);
		addToggle(u"player_show_songrec_btn"_q, isRu ? u"Кнопка SongRec"_q : u"Show SongRec Button"_q, true);
		addToggle(u"player_show_playlists_btn"_q, isRu ? u"Кнопка плейлистов"_q : u"Show Playlists Button"_q, true);
		addToggle(u"player_show_save_btn"_q, isRu ? u"Кнопка перехода к сообщению"_q : u"Show Go-to-Message Button"_q, true);
		addToggle(u"player_show_lyrics_btn"_q, isRu ? u"Кнопка копирования текста"_q : u"Show Copy Lyrics Button"_q, true);

		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

class PlayerBox final : public Ui::BoxContent {
public:
	PlayerBox(QWidget*, not_null<Window::SessionController*> controller)
	: _controller(controller) {
		Extera::Plugins::NotifyPlayerShown(true);
	}

	~PlayerBox() {
		Extera::Plugins::NotifyPlayerShown(false);
	}

protected:
	void prepare() override {
		const auto view = Ui::CreateChild<View>(this, _controller);
		view->resizeToWidth(S(760));
		view->moveToLeft(0, 0);
		view->show();
		setStyle(st::exteraPlayerBox);
		setNoContentMargin(true);
		setDimensions(S(760), view->height());
	}

private:
	const not_null<Window::SessionController*> _controller;

};

void Show(not_null<Window::SessionController*> controller) {
	controller->show(Box<PlayerBox>(controller));
}

} // namespace Extera::FullPlayer
