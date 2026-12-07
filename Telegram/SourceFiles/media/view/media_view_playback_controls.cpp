/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "media/view/media_view_playback_controls.h"

#include "extera/exd_md3.h"
#include "extera/extera_config.h"
#include "media/audio/media_audio.h"
#include "media/player/media_player_button.h"
#include "media/player/media_player_dropdown.h"
#include "media/view/media_view_playback_progress.h"
#include "ui/effects/animations.h"
#include "ui/power_saving.h"
#include "ui/style/style_core.h"
#include "ui/widgets/cross_fade_label.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/effects/fade_animation.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/menu/menu_item_base.h"
#include "ui/text/format_values.h"
#include "ui/cached_round_corners.h"
#include "lang/lang_keys.h"
#include "styles/style_media_view.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QTimer>
#include <QtGui/QPainterPath>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace Media {
namespace View {
namespace  {

constexpr auto kEps = 0.005;
constexpr auto kSeekbarWaveTau = 2.0 * std::numbers::pi;

[[nodiscard]] QColor BlendColor(QColor a, QColor b, float64 k) {
	return QColor(
		anim::interpolate(a.red(), b.red(), k),
		anim::interpolate(a.green(), b.green(), k),
		anim::interpolate(a.blue(), b.blue(), k),
		anim::interpolate(a.alpha(), b.alpha(), k));
}

} // namespace

struct PlaybackControls::CustomSeekbarState {
	Extera::Md3::SeekbarStyle style;
	QTimer waveTimer;
	QElapsedTimer waveClock;
	float64 waveAmplitude = 0.;
	float64 wavePhase = 0.;
	bool hovered = false;
	Ui::Animations::Simple overAnimation;
	QPainterPath scratchPath;
};

PlaybackControls::PlaybackControls(
	QWidget *parent,
	not_null<Delegate*> delegate)
: RpWidget(parent)
, _delegate(delegate)
, _speedControllable(Media::Audio::SupportsSpeedControl())
, _qualitiesList(_delegate->playbackControlsQualities())
, _playPauseResume(this, st::mediaviewPlayButton)
, _playbackSlider(this, st::mediaviewPlayback)
, _playbackProgress(std::make_unique<PlaybackProgress>())
, _volumeToggle(this, st::mediaviewVolumeToggle)
, _volumeController(this, st::mediaviewPlayback)
, _speedToggle((_speedControllable || !_qualitiesList.empty())
	? object_ptr<Player::SettingsButton>(this, st::mediaviewSpeedButton)
	: nullptr)
, _fullScreenToggle(this, st::mediaviewFullScreenButton)
, _pictureInPicture(this, st::mediaviewPipButton)
, _playedAlready(this, st::mediaviewPlayProgressLabel)
, _toPlayLeft(this, st::mediaviewPlayProgressLabel)
, _speedController(_speedToggle
	? std::make_unique<Player::SpeedController>(
		_speedToggle.data(),
		_speedToggle->st(),
		parent,
		[=](bool) {},
		(_speedControllable
			? [=](bool lastNonDefault) {
				return speedLookup(lastNonDefault);
			}
			: Fn<float64(bool)>()),
		(_speedControllable
			? [=](float64 speed) { saveSpeed(speed); }
			: Fn<void(float64)>()),
		_qualitiesList,
		[=] { return _delegate->playbackControlsCurrentQuality(); },
		[=](Media::VideoQuality quality) { saveQuality(quality); })
	: nullptr)
, _fadeAnimation(std::make_unique<Ui::FadeAnimation>(this)) {
	_fadeAnimation->show();
	_fadeAnimation->setFinishedCallback([=] {
		fadeFinished();
	});
	_fadeAnimation->setUpdatedCallback([=](float64 opacity) {
		fadeUpdated(opacity);
	});

	_speedToggle->setSpeed(_speedControllable
		? _delegate->playbackControlsCurrentSpeed(false)
		: 1.);
	updateSpeedToggleQuality();

	if (const auto controller = _speedController.get()) {
		controller->menuToggledValue(
		) | rpl::on_next([=](bool toggled) {
			_speedToggle->setActive(toggled);
		}, _speedToggle->lifetime());
	}

	_pictureInPicture->addClickHandler([=] {
		_delegate->playbackControlsToPictureInPicture();
	});

	_volumeController->setValue(_delegate->playbackControlsCurrentVolume());
	_volumeController->setChangeProgressCallback([=](float64 value) {
		_delegate->playbackControlsVolumeChanged(value);
		updateVolumeToggleIcon();
	});
	_volumeController->setChangeFinishedCallback([=](float64) {
		_delegate->playbackControlsVolumeChangeFinished();
	});
	updateVolumeToggleIcon();
	_volumeToggle->setClickedCallback([=] {
		_delegate->playbackControlsVolumeToggled();
		_volumeController->setValue(_delegate->playbackControlsCurrentVolume());
		updateVolumeToggleIcon();
	});

	_playPauseResume->addClickHandler([=] {
		if (_showPause) {
			_delegate->playbackControlsPause();
		} else {
			_delegate->playbackControlsPlay();
		}
	});
	_fullScreenToggle->addClickHandler([=] {
		if (_inFullScreen) {
			_delegate->playbackControlsFromFullScreen();
		} else {
			_delegate->playbackControlsToFullScreen();
		}
	});

	_playbackProgress->setValueChangedCallback([=](
			float64 value,
			float64 receivedTill) {
		_sliderValue = value;
		_receivedTill = receivedTill;
		_playbackSlider->setValue(value, receivedTill);
		if (_seekbarOverlay && _seekbarOverlay->isVisible()) {
			_seekbarOverlay->update();
		}
	});
	_playbackSlider->setChangeProgressCallback([=](float64 value) {
		_sliderValue = value;
		_playbackProgress->setValue(value, false);
		updateCustomSeekbarTimer();
		if (_seekbarOverlay && _seekbarOverlay->isVisible()) {
			_seekbarOverlay->update();
		}

		// This may destroy PlaybackControls.
		handleSeekProgress(value);
	});
	_playbackSlider->setChangeFinishedCallback([=](float64 value) {
		_sliderValue = value;
		_playbackProgress->setValue(value, false);
		updateCustomSeekbarTimer();
		if (_seekbarOverlay && _seekbarOverlay->isVisible()) {
			_seekbarOverlay->update();
		}
		handleSeekFinished(value);
	});

	setupCustomSeekbar();
}

bool PlaybackControls::useCustomSeekbar() const {
	return _seekbarState
		&& (_seekbarState->style.mode != Extera::Md3::SeekbarMode::Default);
}

bool PlaybackControls::seekbarWaveAllowed() const {
	return isVisible()
		&& useCustomSeekbar()
		&& (_seekbarState->style.mode == Extera::Md3::SeekbarMode::Wavy)
		&& !PowerSaving::On(PowerSaving::kAnimations)
		&& !anim::Disabled();
}

void PlaybackControls::setupCustomSeekbar() {
	_seekbarState = std::make_unique<CustomSeekbarState>();
	_seekbarOverlay.create(this);
	_seekbarOverlay->setAttribute(Qt::WA_TransparentForMouseEvents);
	_seekbarOverlay->setAttribute(Qt::WA_NoSystemBackground);

	_seekbarState->waveTimer.setInterval(16);
	connect(&_seekbarState->waveTimer, &QTimer::timeout, this, [=] {
		if (!seekbarWaveAllowed()) {
			_seekbarState->waveTimer.stop();
			_seekbarState->waveClock.invalidate();
			if (_seekbarState->waveAmplitude != 0.) {
				_seekbarState->waveAmplitude = 0.;
				if (_seekbarOverlay && _seekbarOverlay->isVisible()) {
					_seekbarOverlay->update();
				}
			}
			return;
		}
		const auto dt = _seekbarState->waveClock.isValid()
			? std::min(0.05, _seekbarState->waveClock.restart() / 1000.)
			: 0.016;
		const auto scrubbing = _playbackSlider->isChanging()
			|| (_seekPositionMs >= 0);
		const auto maxAmp = float64(
			style::ConvertScale(_seekbarState->style.waveAmplitude));
		const auto targetAmp = (_isPlaying && !scrubbing && !_playbackSlider->isDisabled())
			? maxAmp
			: 0.;
		auto &amp = _seekbarState->waveAmplitude;
		amp += (targetAmp - amp) * (1. - std::pow(0.85, dt / 0.04));
		if (std::abs(amp - targetAmp) < 0.05) {
			amp = targetAmp;
		}
		if (amp > 0.) {
			const auto speed = float64(_seekbarState->style.waveSpeed);
			_seekbarState->wavePhase = std::fmod(
				_seekbarState->wavePhase + speed * dt,
				kSeekbarWaveTau);
		}
		if (_seekbarOverlay && _seekbarOverlay->isVisible()) {
			_seekbarOverlay->update();
		}
		if (amp == 0. && targetAmp == 0.) {
			_seekbarState->waveTimer.stop();
			_seekbarState->waveClock.invalidate();
		}
	});

	_seekbarOverlay->paintRequest(
	) | rpl::on_next([=] {
		if (!useCustomSeekbar() || _seekbarFadeOpacity <= 0.001) {
			return;
		}
		auto p = QPainter(_seekbarOverlay.data());
		p.setOpacity(_seekbarFadeOpacity);
		const auto disabled = _playbackSlider->isDisabled();
		const auto dragging = _playbackSlider->isChanging();
		const auto over = disabled
			? 0.
			: _seekbarState->overAnimation.value(_seekbarState->hovered ? 1. : 0.);
		const auto activeColor = disabled
			? st::mediaviewPlayback.activeFgDisabled->c
			: BlendColor(
				st::mediaviewPlayback.activeFg->c,
				st::mediaviewPlayback.activeFgOver->c,
				dragging ? 1. : over);
		const auto handleColor = st::mediaviewPlayback.activeFgOver->c;
		const auto val = dragging ? _playbackSlider->value() : _sliderValue;
		Extera::Md3::PaintCustomSeekbar(
			p,
			QRectF(_seekbarOverlay->rect()),
			val,
			_receivedTill,
			over,
			dragging,
			disabled,
			_seekbarState->waveAmplitude,
			_seekbarState->wavePhase,
			_seekbarState->style,
			activeColor,
			st::mediaviewPlayback.receivedTillFg->c,
			disabled
				? st::mediaviewPlayback.inactiveFgDisabled->c
				: st::mediaviewPlayback.inactiveFg->c,
			handleColor,
			_seekbarState->scratchPath,
			_timestampPositions.empty() ? nullptr : &_timestampPositions,
			false);
	}, _seekbarOverlay->lifetime());

	_playbackSlider->events(
	) | rpl::on_next([=](not_null<QEvent*> e) {
		const auto type = e->type();
		if (type == QEvent::Enter || type == QEvent::Leave) {
			const auto over = (type == QEvent::Enter);
			if (_seekbarState->hovered != over) {
				_seekbarState->hovered = over;
				_seekbarState->overAnimation.start(
					[=] {
						if (_seekbarOverlay && _seekbarOverlay->isVisible()) {
							_seekbarOverlay->update();
						}
					},
					over ? 0. : 1.,
					over ? 1. : 0.,
					st::mediaviewPlayback.duration);
			}
		} else if (type == QEvent::MouseButtonPress
			|| type == QEvent::MouseButtonRelease) {
			updateCustomSeekbarTimer();
			if (_seekbarOverlay && _seekbarOverlay->isVisible()) {
				_seekbarOverlay->update();
			}
		}
	}, lifetime());

	Extera::Config::Instance().changes(
	) | rpl::filter([](const QString &key) {
		return key.startsWith(u"video_"_q)
			|| key.startsWith(u"player_wave_"_q)
			|| key.startsWith(u"player_seekbar_"_q)
			|| key == u"player_wavy_seekbar"_q
			|| key == u"md3"_q
			|| key == u"ui_style_preset"_q;
	}) | rpl::on_next([=] {
		updateCustomSeekbarStyle();
	}, lifetime());

	PowerSaving::Changes(
	) | rpl::on_next([=] {
		updateCustomSeekbarTimer();
	}, lifetime());

	updateCustomSeekbarStyle();
}

void PlaybackControls::updateCustomSeekbarStyle() {
	if (!_seekbarState) {
		return;
	}
	_seekbarState->style = Extera::Md3::EffectiveVideoSeekbarStyle();
	const auto custom = useCustomSeekbar();
	_playbackSlider->disablePaint(custom);
	if (_seekbarOverlay) {
		_seekbarOverlay->setVisible(custom);
		if (custom) {
			updateCustomSeekbarGeometry();
			_seekbarOverlay->raise();
			_seekbarOverlay->update();
		}
	}
	if (!custom) {
		_seekbarState->waveAmplitude = 0.;
		_seekbarState->waveTimer.stop();
		_seekbarState->waveClock.invalidate();
		_playbackSlider->update();
	} else {
		updateCustomSeekbarTimer();
	}
}

void PlaybackControls::updateCustomSeekbarGeometry() {
	if (!_seekbarOverlay) {
		return;
	}
	const auto base = _playbackSlider->geometry();
	const auto extraPad = style::ConvertScale(5);
	const auto top = std::max(0, base.y() - extraPad);
	const auto bottom = std::min(height(), base.y() + base.height() + extraPad);
	const auto h = std::max(base.height(), bottom - top);
	_seekbarOverlay->setGeometry(base.x(), top, base.width(), h);
}

void PlaybackControls::updateCustomSeekbarTimer() {
	if (!_seekbarState) {
		return;
	}
	if (!seekbarWaveAllowed()) {
		_seekbarState->waveTimer.stop();
		_seekbarState->waveClock.invalidate();
		if (_seekbarState->waveAmplitude != 0.) {
			_seekbarState->waveAmplitude = 0.;
			if (_seekbarOverlay && _seekbarOverlay->isVisible()) {
				_seekbarOverlay->update();
			}
		}
		return;
	}
	const auto scrubbing = _playbackSlider->isChanging()
		|| (_seekPositionMs >= 0);
	if ((_isPlaying && !scrubbing && !_playbackSlider->isDisabled())
		|| _seekbarState->waveAmplitude > 0.) {
		if (!_seekbarState->waveTimer.isActive()) {
			_seekbarState->waveClock.start();
			_seekbarState->waveTimer.start();
		}
	}
}

void PlaybackControls::showEvent(QShowEvent *e) {
	RpWidget::showEvent(e);
	updateCustomSeekbarTimer();
}

void PlaybackControls::hideEvent(QHideEvent *e) {
	if (_seekbarState) {
		_seekbarState->waveTimer.stop();
		_seekbarState->waveClock.invalidate();
	}
	RpWidget::hideEvent(e);
}

void PlaybackControls::handleSeekProgress(float64 progress) {
	if (!_lastDurationMs) return;

	const auto positionMs = std::clamp(
		static_cast<crl::time>(progress * _lastDurationMs),
		crl::time(0),
		_lastDurationMs);
	if (_seekPositionMs != positionMs) {
		_seekPositionMs = positionMs;
		refreshTimeTexts();
		updateTimestampLabel();

		// This may destroy PlaybackControls.
		_delegate->playbackControlsSeekProgress(positionMs);
	}
}

void PlaybackControls::handleSeekFinished(float64 progress) {
	if (!_lastDurationMs) return;

	const auto positionMs = std::clamp(
		static_cast<crl::time>(progress * _lastDurationMs),
		crl::time(0),
		_lastDurationMs);
	_seekPositionMs = -1;
	refreshTimeTexts();

	// This may destroy PlaybackControls.
	_delegate->playbackControlsSeekFinished(positionMs);
}

template <typename Callback>
void PlaybackControls::startFading(Callback start) {
	if (!_fadeAnimation->animating()) {
		showChildren();
		_playbackSlider->disablePaint(true);
		_volumeController->disablePaint(true);
		if (_seekbarOverlay) {
			_seekbarOverlay->hide();
		}
		_childrenHidden = false;
	}
	start();
	if (_fadeAnimation->animating()) {
		for (const auto child : children()) {
			if (child->isWidgetType()
				&& child != _playbackSlider
				&& child != _volumeController
				&& child != _seekbarOverlay) {
				static_cast<QWidget*>(child)->hide();
			}
		}
		_childrenHidden = true;
	} else {
		fadeFinished();
	}
	const auto custom = useCustomSeekbar();
	_playbackSlider->disablePaint(custom);
	_volumeController->disablePaint(false);
	if (_seekbarOverlay) {
		_seekbarOverlay->setVisible(custom);
	}
}

void PlaybackControls::showAnimated() {
	startFading([this]() {
		_fadeAnimation->fadeIn(st::mediaviewShowDuration);
	});
}

void PlaybackControls::hideAnimated() {
	startFading([this]() {
		_fadeAnimation->fadeOut(st::mediaviewHideDuration);
	});
}

void PlaybackControls::fadeFinished() {
	fadeUpdated(_fadeAnimation->visible() ? 1. : 0.);
}

void PlaybackControls::fadeUpdated(float64 opacity) {
	_seekbarFadeOpacity = opacity;
	_playbackSlider->setFadeOpacity(opacity);
	_volumeController->setFadeOpacity(opacity);
	if (_seekbarOverlay && _seekbarOverlay->isVisible()) {
		_seekbarOverlay->update();
	}
}

float64 PlaybackControls::speedLookup(bool lastNonDefault) const {
	return _delegate->playbackControlsCurrentSpeed(lastNonDefault);
}

void PlaybackControls::saveSpeed(float64 speed) {
	_speedToggle->setSpeed(speed);
	_delegate->playbackControlsSpeedChanged(speed);
}

void PlaybackControls::saveQuality(Media::VideoQuality quality) {
	_speedToggle->setQuality(quality);
	_delegate->playbackControlsQualityChanged(quality);
}

void PlaybackControls::updateSpeedToggleQuality() {
	const auto qualities = _delegate->playbackControlsQualities();
	if (_qualitiesList != qualities) {
		_qualitiesList = qualities;
		if (_speedController) {
			_speedController->setQualities(qualities);
		}
	}
	_speedToggle->setQuality(_delegate->playbackControlsCurrentQuality());
}

void PlaybackControls::updatePlaybackSpeed(float64 speed) {
	DEBUG_LOG(("Media playback speed: update to %1.").arg(speed));
	_delegate->playbackControlsSpeedChanged(speed);
	resizeEvent(nullptr);
}

void PlaybackControls::updatePlayback(const Player::TrackState &state) {
	updatePlayPauseResumeState(state);
	_playbackProgress->updateState(state, countDownloadedTillPercent(state));
	updateTimeTexts(state);
	updateTimestampLabel();
}

void PlaybackControls::updateVolumeToggleIcon() {
	const auto volume = _delegate->playbackControlsCurrentVolume();
	_volumeToggle->setIconOverride([&] {
		return (volume <= 0.)
			? nullptr
			: (volume < 1 / 2.)
			? &st::mediaviewVolumeIcon1
			: &st::mediaviewVolumeIcon2;
	}(), [&] {
		return (volume <= 0.)
			? nullptr
			: (volume < 1 / 2.)
			? &st::mediaviewVolumeIcon1Over
			: &st::mediaviewVolumeIcon2Over;
	}());
}

float64 PlaybackControls::countDownloadedTillPercent(
		const Player::TrackState &state) const {
	if (_loadingReady > 0 && _loadingReady == _loadingTotal) {
		return 1.;
	}
	const auto header = state.fileHeaderSize;
	if (!header || _loadingReady <= header || _loadingTotal <= header) {
		return 0.;
	}
	return (_loadingReady - header) / float64(_loadingTotal - header);
}

void PlaybackControls::setTimestamps(std::vector<TimestampData> timestamps) {
	_playbackSlider->clearDividers();
	_playbackSlider->setDividerStyle(
		Ui::MediaSlider::DividerStyle::Gaps);
	_timestamps = std::move(timestamps);
	_timestampPositions.clear();
	_timestampPositions.reserve(_timestamps.size());
	for (const auto &ts : _timestamps) {
		if (ts.position > 0.) {
			_playbackSlider->addDivider(
				ts.position,
				st::mediaviewPlaybackTimestamp);
			if (ts.position < 1.) {
				_timestampPositions.push_back(ts.position);
			}
		}
	}
	const auto hasLabels = ranges::any_of(
		_timestamps,
		[](const auto &ts) { return !ts.label.isEmpty(); });
	if (hasLabels && !_timestampLabel) {
		_timestampLabel.create(
			this,
			st::mediaviewTimestampLabel);
		_timestampLabel->show();
	} else if (!hasLabels) {
		_timestampLabel.destroy();
	}
	_playbackSlider->update();
	if (_seekbarOverlay && _seekbarOverlay->isVisible()) {
		_seekbarOverlay->update();
	}
	_currentTimestampIndex = -1;
	updateTimestampLabel();
}

bool PlaybackControls::hasTimestamps() const {
	return _timestampLabel != nullptr;
}

auto PlaybackControls::nextTimestamp(float64 progress) const
-> std::optional<TimestampData> {
	for (const auto &ts : _timestamps) {
		if (ts.position > progress + kEps) {
			return ts;
		}
	}
	return std::nullopt;
}

auto PlaybackControls::prevTimestamp(float64 progress) const
-> std::optional<TimestampData> {
	for (auto i = int(_timestamps.size()) - 1; i >= 0; --i) {
		if (_timestamps[i].position < progress - kEps) {
			return _timestamps[i];
		}
	}
	return std::nullopt;
}

void PlaybackControls::updateTimestampLabel() {
	if (!_timestampLabel) {
		return;
	}
	const auto progress = _playbackSlider->value();
	auto index = -1;
	for (auto i = int(_timestamps.size()) - 1; i >= 0; --i) {
		if (_timestamps[i].position <= progress) {
			index = i;
			break;
		}
	}
	if (index == _currentTimestampIndex) {
		return;
	}
	const auto previous = _currentTimestampIndex;
	_currentTimestampIndex = index;
	_timestampLabel->setDirection((index > previous) ? 1 : -1);
	auto text = (index >= 0) ? _timestamps[index].label : QString();
	const auto maxWidth = _playbackSlider->width();
	if (maxWidth > 0
		&& st::mediaviewTimestampLabel.font->width(text) > maxWidth) {
		text = st::mediaviewTimestampLabel.font->elided(text, maxWidth);
	}
	_timestampLabel->setText(text);
	resizeEvent(nullptr);
	refreshFadeCache();
}

void PlaybackControls::setLoadingProgress(int64 ready, int64 total) {
	if (_loadingReady == ready && _loadingTotal == total) {
		return;
	}
	_loadingReady = ready;
	_loadingTotal = total;
	if (_loadingReady != 0 && _loadingReady != _loadingTotal) {
		if (!_downloadProgress) {
			_downloadProgress.create(this, st::mediaviewPlayProgressLabel);
			_downloadProgress->setVisible(!_fadeAnimation->animating());
			_loadingPercent = -1;
		}
		const auto progress = total ? (ready / float64(total)) : 0.;
		const auto percent = int(base::SafeRound(progress * 100));
		if (_loadingPercent != percent) {
			_loadingPercent = percent;
			_downloadProgress->setText(QString::number(percent) + '%');
			updateDownloadProgressPosition();
			refreshFadeCache();
		}
	} else {
		_downloadProgress.destroy();
	}
}

void PlaybackControls::refreshFadeCache() {
	if (!_fadeAnimation->animating()) {
		return;
	}
	startFading([&] {
		_fadeAnimation->refreshCache();
	});
}

void PlaybackControls::updatePlayPauseResumeState(const Player::TrackState &state) {
	const auto playing = ShowPauseIcon(state.state);
	if (_isPlaying != playing) {
		_isPlaying = playing;
		updateCustomSeekbarTimer();
	}
	auto showPause = playing || (_seekPositionMs >= 0);
	if (showPause != _showPause) {
		_showPause = showPause;
		_playPauseResume->setIconOverride(_showPause ? &st::mediaviewPauseIcon : nullptr, _showPause ? &st::mediaviewPauseIconOver : nullptr);
	}
}

void PlaybackControls::updateTimeTexts(const Player::TrackState &state) {
	qint64 position = 0;

	if (Player::IsStoppedAtEnd(state.state)) {
		position = state.length;
	} else if (!Player::IsStoppedOrStopping(state.state)) {
		position = state.position;
	} else {
		position = 0;
	}
	auto playFrequency = state.frequency;
	auto playAlready = position / playFrequency;
	auto playLeft = (state.length / playFrequency) - playAlready;

	_lastDurationMs = (state.length * crl::time(1000)) / playFrequency;

	_timeAlready = Ui::FormatDurationText(playAlready);
	auto minus = QChar(8722);
	_timeLeft = minus + Ui::FormatDurationText(playLeft);

	if (_seekPositionMs < 0) {
		refreshTimeTexts();
	}
}

void PlaybackControls::refreshTimeTexts() {
	auto alreadyChanged = false, leftChanged = false;
	auto timeAlready = _timeAlready;
	auto timeLeft = _timeLeft;
	if (_seekPositionMs >= 0) {
		auto playAlready = _seekPositionMs / crl::time(1000);
		auto playLeft = (_lastDurationMs / crl::time(1000)) - playAlready;

		timeAlready = Ui::FormatDurationText(playAlready);
		auto minus = QChar(8722);
		timeLeft = minus + Ui::FormatDurationText(playLeft);
	}

	_playedAlready->setText(timeAlready, &alreadyChanged);
	_toPlayLeft->setText(timeLeft, &leftChanged);
	if (alreadyChanged || leftChanged) {
		resizeEvent(nullptr);
		refreshFadeCache();
	}
}

void PlaybackControls::setInFullScreen(bool inFullScreen) {
	if (_inFullScreen != inFullScreen) {
		_inFullScreen = inFullScreen;
		_fullScreenToggle->setIconOverride(
			_inFullScreen ? &st::mediaviewFullScreenOutIcon : nullptr,
			_inFullScreen ? &st::mediaviewFullScreenOutIconOver : nullptr);
	}
}

void PlaybackControls::resizeEvent(QResizeEvent *e) {
	const auto textSkip = st::mediaviewPlayProgressSkip;
	const auto textLeft = st::mediaviewPlayProgressLeft;
	const auto textTop = st::mediaviewPlayProgressTop;
	_playedAlready->moveToLeft(textLeft + textSkip, textTop);
	_toPlayLeft->moveToRight(textLeft + textSkip, textTop);
	const auto remove = 2 * textLeft + 4 * textSkip + _playedAlready->width() + _toPlayLeft->width();
	auto playbackWidth = width() - remove;
	_playbackSlider->resize(playbackWidth, st::mediaviewPlayback.seekSize.height());
	_playbackSlider->moveToLeft(textLeft + 2 * textSkip + _playedAlready->width(), st::mediaviewPlaybackTop);
	updateCustomSeekbarGeometry();

	if (_timestampLabel) {
		_timestampLabel->resize(
			_playbackSlider->width(),
			_timestampLabel->height());
		_timestampLabel->moveToLeft(
			_playbackSlider->x(),
			st::mediaviewTimestampLabelTop);
	}

	_playPauseResume->moveToLeft(
		(width() - _playPauseResume->width()) / 2,
		st::mediaviewPlayButtonTop);

	auto right = st::mediaviewButtonsRight;
	if (_speedToggle) {
		_speedToggle->moveToRight(right, st::mediaviewButtonsTop);
		right += _speedToggle->width() + st::mediaviewPipButtonSkip;
	}
	_pictureInPicture->moveToRight(right, st::mediaviewButtonsTop);
	right += _pictureInPicture->width() + st::mediaviewFullScreenButtonSkip;
	_fullScreenToggle->moveToRight(right, st::mediaviewButtonsTop);

	updateDownloadProgressPosition();

	auto left = st::mediaviewVolumeToggleLeft;
	_volumeToggle->moveToLeft(left, st::mediaviewVolumeTop);
	left += _volumeToggle->width() + st::mediaviewVolumeSkip;
	_volumeController->resize(
		st::mediaviewVolumeWidth,
		st::mediaviewPlayback.seekSize.height());
	_volumeController->moveToLeft(left, st::mediaviewVolumeTop + (_volumeToggle->height() - _volumeController->height()) / 2);
}

void PlaybackControls::updateDownloadProgressPosition() {
	if (!_downloadProgress) {
		return;
	}
	const auto left = _playPauseResume->x() + _playPauseResume->width();
	const auto right = _fullScreenToggle->x();
	const auto available = right - left;
	const auto x = left + (available - _downloadProgress->width()) / 2;
	const auto y = _playPauseResume->y() + (_playPauseResume->height() - _downloadProgress->height()) / 2;
	_downloadProgress->move(x, y);
}

void PlaybackControls::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);

	if (_fadeAnimation->paint(p)) {
		return;
	}
	if (_childrenHidden) {
		showChildren();
		_seekbarFadeOpacity = 1.;
		_playbackSlider->setFadeOpacity(1.);
		_volumeController->setFadeOpacity(1.);
		if (_seekbarOverlay) {
			_seekbarOverlay->setVisible(useCustomSeekbar());
		}
		_childrenHidden = false;
	}
	Ui::FillRoundRect(p, rect(), st::mediaviewSaveMsgBg, Ui::MediaviewSaveCorners);
}

void PlaybackControls::mousePressEvent(QMouseEvent *e) {
	e->accept(); // Don't pass event to the Media::View::OverlayWidget.
}

bool PlaybackControls::hasMenu() const {
	return _speedController && _speedController->menu();
}

bool PlaybackControls::dragging() const {
	return _volumeController->isChanging()
		|| _playbackSlider->isChanging()
		|| _playPauseResume->isOver()
		|| _volumeToggle->isOver()
		|| (_speedToggle && _speedToggle->isOver())
		|| _fullScreenToggle->isOver()
		|| _pictureInPicture->isOver()
		|| hasMenu();
}

PlaybackControls::~PlaybackControls() = default;

} // namespace View
} // namespace Media
