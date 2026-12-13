/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "exd/molten_nowplaying.h"

#include "base/weak_ptr.h"
#include "core/application.h"
#include "main/main_domain.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_emoji_statuses.h"
#include "apiwrap.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "lang/lang_instance.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "media/audio/media_audio.h"
#include "media/player/media_player_instance.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/vertical_list.h"
#include "window/window_session_controller.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDateTime>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

namespace Exd::NowPlaying {
namespace {

const auto kConfigNowPlayingEnabled = u"nowplaying_enabled"_q;
const auto kConfigBroadcastToBio = u"nowplaying_to_bio"_q;
const auto kConfigBroadcastToEmoji = u"nowplaying_to_emoji_status"_q;
const auto kConfigZeroWidthHidden = u"nowplaying_zero_width_hidden"_q;
const auto kConfigLastFmUser = u"nowplaying_lastfm_user"_q;
const auto kConfigLastFmSessionKey = u"nowplaying_lastfm_session_key"_q;
const auto kConfigLastFmApiKey = u"nowplaying_lastfm_api_key"_q;
const auto kConfigLastFmApiSecret = u"nowplaying_lastfm_api_secret"_q;

// Default standard animated music note emoji document ID
constexpr auto kDefaultMusicNoteDocId = DocumentId(5334751416972093240ULL);

[[nodiscard]] bool IsRuLocale() {
	return Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
}

[[nodiscard]] QNetworkAccessManager *NetworkManager() {
	if (!QCoreApplication::instance()) {
		return nullptr;
	}
	static auto *const nam = new QNetworkAccessManager(qApp);
	return nam;
}

} // namespace

namespace ZeroWidth {

QString Strip(const QString &text) {
	if (text.isEmpty()) {
		return QString();
	}
	auto result = QString();
	result.reserve(text.size());
	for (const auto &ch : text) {
		if (ch == kMark || ch == kOwnerMark) {
			continue;
		}
		if (ch >= kAlphabet[0] && ch <= kAlphabet[3]) {
			continue;
		}
		result.append(ch);
	}
	return result.trimmed();
}

QString Encode(const QString &text) {
	if (text.isEmpty()) {
		return QString();
	}
	const auto utf8 = text.toUtf8();
	auto encoded = QString();
	encoded.reserve(utf8.size() * 4 + 2);
	encoded.append(kMark);
	for (int i = 0; i < utf8.size(); ++i) {
		const auto byte = static_cast<uint8_t>(utf8[i]);
		encoded.append(kAlphabet[(byte >> 6) & 0x03]);
		encoded.append(kAlphabet[(byte >> 4) & 0x03]);
		encoded.append(kAlphabet[(byte >> 2) & 0x03]);
		encoded.append(kAlphabet[byte & 0x03]);
	}
	encoded.append(kMark);
	return encoded;
}

QString Decode(const QString &text) {
	if (text.isEmpty()) {
		return QString();
	}
	const auto firstMark = text.indexOf(kMark);
	const auto lastMark = text.lastIndexOf(kMark);
	QString payload;
	if (firstMark >= 0 && lastMark > firstMark) {
		payload = text.mid(firstMark + 1, lastMark - firstMark - 1);
	} else {
		payload = text;
	}

	QByteArray bytes;
	bytes.reserve(payload.size() / 4);
	uint8_t currentByte = 0;
	int bitCount = 0;

	for (const auto &ch : payload) {
		int val = -1;
		for (int i = 0; i < 4; ++i) {
			if (ch == kAlphabet[i]) {
				val = i;
				break;
			}
		}
		if (val >= 0) {
			currentByte = (currentByte << 2) | static_cast<uint8_t>(val);
			bitCount += 2;
			if (bitCount == 8) {
				bytes.append(static_cast<char>(currentByte));
				currentByte = 0;
				bitCount = 0;
			}
		}
	}
	return QString::fromUtf8(bytes);
}

QString StampBio(const QString &originalBio, const QString &trackText, bool hidden) {
	const auto cleanBio = Strip(originalBio);
	if (trackText.trimmed().isEmpty()) {
		return cleanBio;
	}
	if (hidden) {
		const auto encoded = Encode(trackText);
		if (cleanBio.isEmpty()) {
			return encoded;
		}
		return cleanBio + u" "_q + encoded;
	} else {
		const auto visibleNote = u"[Playing] "_q + trackText;
		if (cleanBio.isEmpty()) {
			return visibleNote;
		}
		return cleanBio + u"\n"_q + visibleNote;
	}
}

QString ExtractTrackFromBio(const QString &bio) {
	if (bio.isEmpty()) {
		return QString();
	}
	const auto decoded = Decode(bio);
	if (!decoded.isEmpty()) {
		return decoded;
	}
	const auto tag = u"[Playing] "_q;
	const auto tagIndex = bio.indexOf(tag);
	if (tagIndex >= 0) {
		return bio.mid(tagIndex + tag.size()).trimmed();
	}
	const auto legacyNote = QString::fromUtf8("\xF0\x9F\x8E\xB6");
	const auto noteIndex = bio.indexOf(legacyNote);
	if (noteIndex >= 0) {
		return bio.mid(noteIndex + legacyNote.size()).trimmed();
	}
	return QString();
}

} // namespace ZeroWidth

QString TrackInfo::formatted() const {
	if (title.isEmpty()) {
		return QString();
	}
	if (artist.isEmpty()) {
		return title;
	}
	return artist + u" — "_q + title;
}

bool IsEnabled() {
	return Config::Instance().boolValue(kConfigNowPlayingEnabled);
}

void SetEnabled(bool enabled) {
	Config::Instance().setBool(kConfigNowPlayingEnabled, enabled);
	if (!enabled) {
		Service::Instance().clearBroadcast();
	}
}

bool BroadcastToBioEnabled() {
	return Config::Instance().boolValue(kConfigBroadcastToBio);
}

void SetBroadcastToBioEnabled(bool enabled) {
	Config::Instance().setBool(kConfigBroadcastToBio, enabled);
}

bool BroadcastToEmojiStatusEnabled() {
	return Config::Instance().boolValue(kConfigBroadcastToEmoji);
}

void SetBroadcastToEmojiStatusEnabled(bool enabled) {
	Config::Instance().setBool(kConfigBroadcastToEmoji, enabled);
}

bool ZeroWidthHiddenEnabled() {
	return Config::Instance().boolValue(kConfigZeroWidthHidden);
}

void SetZeroWidthHiddenEnabled(bool hidden) {
	Config::Instance().setBool(kConfigZeroWidthHidden, hidden);
}

QString LastFmUsername() {
	return Config::Instance().stringValue(kConfigLastFmUser);
}

void SetLastFmUsername(const QString &user) {
	Config::Instance().setString(kConfigLastFmUser, user);
}

QString LastFmSessionKey() {
	return Config::Instance().stringValue(kConfigLastFmSessionKey);
}

void SetLastFmSessionKey(const QString &key) {
	Config::Instance().setString(kConfigLastFmSessionKey, key);
}

QString LastFmApiKey() {
	return Config::Instance().stringValue(kConfigLastFmApiKey).trimmed();
}

void SetLastFmApiKey(const QString &key) {
	Config::Instance().setString(kConfigLastFmApiKey, key.trimmed());
}

QString LastFmApiSecret() {
	return Config::Instance().stringValue(kConfigLastFmApiSecret).trimmed();
}

void SetLastFmApiSecret(const QString &secret) {
	Config::Instance().setString(kConfigLastFmApiSecret, secret.trimmed());
}

bool HasLastFmApiCredentials() {
	return !LastFmApiKey().isEmpty() && !LastFmApiSecret().isEmpty();
}

// Service Implementation
Service &Service::Instance() {
	static Service instance;
	return instance;
}

Service::Service() {
	Core::App().domain().activeSessionValue(
	) | rpl::on_next([this](Main::Session *session) {
		_session = session;
	}, _lifetime);

	// Hook into player updates
	Media::Player::instance()->updatedNotifier(
	) | rpl::filter([](const Media::Player::TrackState &state) {
		return (state.id.type() == AudioMsgId::Type::Song);
	}) | rpl::on_next([this](const Media::Player::TrackState &state) {
		const auto isPlaying = Media::Player::ShowPauseIcon(state.state);
		if (!isPlaying) {
			stopPlayback();
			return;
		}

		const auto document = state.id.audio();
		if (!document) {
			stopPlayback();
			return;
		}

		TrackInfo info;
		info.isPlaying = true;
		info.duration = (state.frequency > 0 && state.length > 0)
			? int(state.length / state.frequency)
			: document->duration();

		if (const auto song = document->song()) {
			info.title = song->title;
			info.artist = song->performer;
		}
		if (info.title.isEmpty()) {
			info.title = document->filename();
			const auto dot = info.title.lastIndexOf('.');
			if (dot > 0) {
				info.title = info.title.mid(0, dot);
			}
		}
		if (info.artist.isEmpty()) {
			const auto split = info.title.indexOf(u" - "_q);
			if (split > 0) {
				info.artist = info.title.mid(0, split).trimmed();
				info.title = info.title.mid(split + 3).trimmed();
			}
		}

		updatePlayback(info, true);
	}, _lifetime);
}

Service::~Service() {
	if (QCoreApplication::instance() && !Core::Quitting()) {
		clearBroadcast();
	}
}

void Service::init(not_null<Main::Session*> session) {
	_session = session;
}

const TrackInfo &Service::currentTrack() const {
	return _currentTrack;
}

bool Service::isBroadcasting() const {
	return _isBroadcasting;
}

void Service::updatePlayback(const TrackInfo &track, bool isPlaying) {
	if (!IsEnabled()) {
		return;
	}
	if (!isPlaying || track.empty()) {
		stopPlayback();
		return;
	}
	if (_isBroadcasting
		&& _currentTrack.title == track.title
		&& _currentTrack.artist == track.artist) {
		return;
	}

	onTrackStarted(track);
}

void Service::stopPlayback() {
	if (_isBroadcasting) {
		onTrackStopped();
	}
}

void Service::broadcastNow(const TrackInfo &track) {
	if (track.empty()) {
		return;
	}
	onTrackStarted(track);
}

void Service::clearBroadcast() {
	if (_isBroadcasting) {
		onTrackStopped();
	}
}

void Service::onTrackStarted(const TrackInfo &track) {
	_currentTrack = track;
	_isBroadcasting = true;

	if (BroadcastToBioEnabled()) {
		applyToBio(track);
	}
	if (BroadcastToEmojiStatusEnabled()) {
		applyToEmojiStatus(track);
	}

	// Last.fm Now Playing scrobble (requires user-configured API key & secret)
	if (HasLastFmApiCredentials() && !LastFmSessionKey().trimmed().isEmpty()) {
		updateLastFmNowPlaying(track);
	}
}

void Service::onTrackStopped() {
	if (!_isBroadcasting) {
		return;
	}
	_isBroadcasting = false;

	if (BroadcastToBioEnabled()) {
		restoreBio();
	}
	if (BroadcastToEmojiStatusEnabled()) {
		restoreEmojiStatus();
	}

	// Scrobble on finish if session and user API credentials exist
	if (HasLastFmApiCredentials()
		&& !LastFmSessionKey().trimmed().isEmpty()
		&& !_currentTrack.empty()) {
		scrobbleLastFm(_currentTrack);
	}

	_currentTrack = TrackInfo();
}

void Service::applyToBio(const TrackInfo &track) {
	if (!_session) {
		return;
	}
	const auto user = _session->user();
	if (!user) {
		return;
	}

	if (!_bioSaved) {
		_originalBio = user->about();
		_bioSaved = true;
	}

	const auto stamped = ZeroWidth::StampBio(
		_originalBio,
		track.formatted(),
		ZeroWidthHiddenEnabled());

	using Flag = MTPaccount_UpdateProfile::Flag;
	const auto session = _session;
	session->api().request(MTPaccount_UpdateProfile(
		MTP_flags(Flag::f_about),
		MTPstring(),
		MTPstring(),
		MTP_string(stamped)
	)).done(crl::guard(session, [=](const MTPUser &result) {
		session->data().processUser(result);
		session->user()->setAbout(stamped);
	})).send();
}

void Service::restoreBio() {
	if (!_session || !_bioSaved) {
		return;
	}
	_bioSaved = false;

	using Flag = MTPaccount_UpdateProfile::Flag;
	const auto session = _session;
	session->api().request(MTPaccount_UpdateProfile(
		MTP_flags(Flag::f_about),
		MTPstring(),
		MTPstring(),
		MTP_string(_originalBio)
	)).done(crl::guard(session, [=](const MTPUser &result) {
		session->data().processUser(result);
		session->user()->setAbout(_originalBio);
	})).send();
}

void Service::applyToEmojiStatus(const TrackInfo &track) {
	if (!_session) {
		return;
	}
	const auto user = _session->user();
	if (!user) {
		return;
	}

	if (!_emojiStatusSaved) {
		_originalEmojiStatusId = user->emojiStatusId().documentId;
		_emojiStatusSaved = true;
	}

	const auto noteStatus = MTP_emojiStatus(
		MTP_flags(0),
		MTP_long(kDefaultMusicNoteDocId),
		MTP_int(0));

	_session->api().request(MTPaccount_UpdateEmojiStatus(
		noteStatus
	)).send();
}

void Service::restoreEmojiStatus() {
	if (!_session || !_emojiStatusSaved) {
		return;
	}
	_emojiStatusSaved = false;

	const auto restoredStatus = (_originalEmojiStatusId == 0)
		? MTP_emojiStatusEmpty()
		: MTP_emojiStatus(
			MTP_flags(0),
			MTP_long(_originalEmojiStatusId),
			MTP_int(0));

	_session->api().request(MTPaccount_UpdateEmojiStatus(
		restoredStatus
	)).send();
}

void Service::updateLastFmNowPlaying(const TrackInfo &track) {
	const auto key = LastFmApiKey();
	const auto secret = LastFmApiSecret();
	const auto session = LastFmSessionKey().trimmed();
	if (key.isEmpty() || secret.isEmpty() || session.isEmpty() || track.title.isEmpty()) {
		return;
	}

	auto params = std::vector<std::pair<QString, QString>>{
		{ u"api_key"_q, key },
		{ u"artist"_q, track.artist },
		{ u"method"_q, u"track.updateNowPlaying"_q },
		{ u"sk"_q, session },
		{ u"track"_q, track.title },
	};
	if (!track.album.isEmpty()) {
		params.push_back({ u"album"_q, track.album });
	}
	if (track.duration > 0) {
		params.push_back({ u"duration"_q, QString::number(track.duration) });
	}

	std::sort(params.begin(), params.end());
	auto sigSource = QString();
	for (const auto &[k, v] : params) {
		sigSource += k + v;
	}
	sigSource += secret;
	const auto apiSig = QString::fromUtf8(
		QCryptographicHash::hash(sigSource.toUtf8(), QCryptographicHash::Md5).toHex());

	QUrlQuery query;
	for (const auto &[k, v] : params) {
		query.addQueryItem(k, v);
	}
	query.addQueryItem(u"api_sig"_q, apiSig);
	query.addQueryItem(u"format"_q, u"json"_q);

	QNetworkRequest request{ QUrl(u"https://ws.audioscrobbler.com/2.0/"_q) };
	request.setHeader(QNetworkRequest::ContentTypeHeader, u"application/x-www-form-urlencoded"_q);
	if (const auto nam = NetworkManager()) {
		if (auto *reply = nam->post(request, query.query(QUrl::FullyEncoded).toUtf8())) {
			QObject::connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
		}
	}
}

void Service::scrobbleLastFm(const TrackInfo &track) {
	const auto key = LastFmApiKey();
	const auto secret = LastFmApiSecret();
	const auto session = LastFmSessionKey().trimmed();
	if (key.isEmpty() || secret.isEmpty() || session.isEmpty() || track.title.isEmpty()) {
		return;
	}

	const auto timestamp = QString::number(QDateTime::currentSecsSinceEpoch());
	auto params = std::vector<std::pair<QString, QString>>{
		{ u"api_key"_q, key },
		{ u"artist"_q, track.artist },
		{ u"method"_q, u"track.scrobble"_q },
		{ u"sk"_q, session },
		{ u"timestamp"_q, timestamp },
		{ u"track"_q, track.title },
	};
	if (!track.album.isEmpty()) {
		params.push_back({ u"album"_q, track.album });
	}

	std::sort(params.begin(), params.end());
	auto sigSource = QString();
	for (const auto &[k, v] : params) {
		sigSource += k + v;
	}
	sigSource += secret;
	const auto apiSig = QString::fromUtf8(
		QCryptographicHash::hash(sigSource.toUtf8(), QCryptographicHash::Md5).toHex());

	QUrlQuery query;
	for (const auto &[k, v] : params) {
		query.addQueryItem(k, v);
	}
	query.addQueryItem(u"api_sig"_q, apiSig);
	query.addQueryItem(u"format"_q, u"json"_q);

	QNetworkRequest request{ QUrl(u"https://ws.audioscrobbler.com/2.0/"_q) };
	request.setHeader(QNetworkRequest::ContentTypeHeader, u"application/x-www-form-urlencoded"_q);
	if (const auto nam = NetworkManager()) {
		if (auto *reply = nam->post(request, query.query(QUrl::FullyEncoded).toUtf8())) {
			QObject::connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
		}
	}
}

void Service::fetchLastFmRecent(
		const QString &username,
		Fn<void(std::optional<TrackInfo>)> callback) {
	if (username.isEmpty()) {
		if (callback) callback(std::nullopt);
		return;
	}

	const auto url = QUrl(u"https://www.last.fm/user/"_q
		+ QUrl::toPercentEncoding(username)
		+ u"/partial/recenttracks?ajax=1&page=1"_q);

	QNetworkRequest request{ url };
	request.setRawHeader("User-Agent", "Mozilla/5.0 (X11; Linux x86_64; MoltenGram Desktop)");
	const auto nam = NetworkManager();
	if (!nam) {
		if (callback) callback(std::nullopt);
		return;
	}
	auto *reply = nam->get(request);

	QObject::connect(reply, &QNetworkReply::finished, reply, [reply, callback] {
		reply->deleteLater();
		if (Core::Quitting()) {
			return;
		}
		if (reply->error() != QNetworkReply::NoError) {
			if (callback) callback(std::nullopt);
			return;
		}

		const auto html = QString::fromUtf8(reply->readAll());
		const auto rowRegex = QRegularExpression(u"<tr[^>]*\\bchartlist-row\\b[^>]*>(.*?)</tr>"_q, QRegularExpression::DotMatchesEverythingOption);
		const auto match = rowRegex.match(html);
		if (!match.hasMatch()) {
			if (callback) callback(std::nullopt);
			return;
		}

		const auto row = match.captured(1);
		TrackInfo track;
		track.isPlaying = row.contains(u"chartlist-row--now-scrobbling"_q)
			|| row.contains(u"chartlist-now-scrobbling"_q);

		const auto trackRegex = QRegularExpression(u"data-track-name=\"([^\"]*)\""_q);
		const auto artistRegex = QRegularExpression(u"data-artist-name=\"([^\"]*)\""_q);
		const auto urlRegex = QRegularExpression(u"data-track-url=\"([^\"]*)\""_q);
		const auto coverRegex = QRegularExpression(u"src=\"(https://lastfm-img[^\"]*)\""_q);

		const auto tm = trackRegex.match(row);
		const auto am = artistRegex.match(row);
		const auto um = urlRegex.match(row);
		const auto cm = coverRegex.match(row);

		if (tm.hasMatch()) track.title = tm.captured(1);
		if (am.hasMatch()) track.artist = am.captured(1);
		if (um.hasMatch()) track.trackUrl = um.captured(1);
		if (cm.hasMatch()) track.coverUrl = cm.captured(1).replace(u"/64s/"_q, u"/300x300/"_q);

		if (track.title.isEmpty() || track.artist.isEmpty()) {
			if (callback) callback(std::nullopt);
		} else {
			if (callback) callback(track);
		}
	});
}

void SetupSettings(
		not_null<Ui::VerticalLayout*> container,
		not_null<Window::SessionController*> controller) {
	const auto isRu = IsRuLocale();
	Exd::Md3::AddSectionLabel(
		container,
		isRu
			? u"\u0421\u0435\u0439\u0447\u0430\u0441 \u0438\u0433\u0440\u0430\u0435\u0442 \u0438 \u043C\u0443\u0437\u044B\u043A\u0430\u043B\u044C\u043D\u044B\u0439 \u0441\u0442\u0430\u0442\u0443\u0441"_q
			: u"Now Playing & Music Status"_q);
	const auto card = Exd::Md3::AddCard(container);
	Exd::Md3::AddCardRow(
		card,
		isRu
			? u"\u0422\u0440\u0430\u043D\u0441\u043B\u044F\u0446\u0438\u044F \u0442\u0440\u0435\u043A\u0430 \u0438 Last.fm"_q
			: u"Now Playing & Last.fm Broadcast"_q,
		isRu
			? u"\u0421\u0442\u0430\u0442\u0443\u0441 \u0432 \u043F\u0440\u043E\u0444\u0438\u043B\u0435 \u0438 \u0441\u043A\u0440\u043E\u0431\u0431\u043B\u0438\u043D\u0433 Last.fm"_q
			: u"Profile music status and Last.fm scrobbling"_q,
		[=] {
			ShowSettingsBox(controller);
		},
		QString(),
		QColor(),
		QColor(),
		false,
		&st::menuIconSoundOn);
}

void ShowSettingsBox(not_null<Window::SessionController*> controller) {
	Service::Instance().init(&controller->session());

	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"\u0421\u0435\u0439\u0447\u0430\u0441 \u0438\u0433\u0440\u0430\u0435\u0442 \u0438 \u043C\u0443\u0437\u044B\u043A\u0430\u043B\u044C\u043D\u044B\u0439 \u0441\u0442\u0430\u0442\u0443\u0441"_q
			: u"Now Playing & Music Status"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		const auto broadcasting = Service::Instance().isBroadcasting();
		const auto heroSub = broadcasting
			? ((isRu
				? u"\u0421\u0435\u0439\u0447\u0430\u0441 \u0438\u0433\u0440\u0430\u0435\u0442: "_q
				: u"Broadcasting: "_q) + Service::Instance().currentTrack().formatted())
			: (isRu
				? u"\u0410\u0432\u0442\u043E\u043C\u0430\u0442\u0438\u0447\u0435\u0441\u043A\u0438 \u043E\u0442\u043E\u0431\u0440\u0430\u0436\u0430\u0439\u0442\u0435 \u0442\u0435\u043A\u0443\u0449\u0438\u0439 \u0442\u0440\u0435\u043A \u0432 \u043F\u0440\u043E\u0444\u0438\u043B\u0435 \u0438 Last.fm"_q
				: u"Automatically display active playback on your profile and Last.fm"_q);
		Exd::Md3::AddHeroHeader(
			content,
			isRu
				? u"\u0422\u0440\u0430\u043D\u0441\u043B\u044F\u0446\u0438\u044F \u043C\u0443\u0437\u044B\u043A\u0438"_q
				: u"Music Broadcast & Status"_q,
			heroSub,
			&st::menuIconSoundOn,
			broadcasting
				? (isRu ? u"\u0412 \u042D\u0424\u0418\u0420\u0415"_q : u"LIVE"_q)
				: (isRu ? u"\u041E\u0416\u0418\u0414\u0410\u041D\u0418\u0415"_q : u"IDLE"_q));

		const auto enabledState = box->lifetime().make_state<bool>(IsEnabled());
		const auto toBioState = box->lifetime().make_state<bool>(BroadcastToBioEnabled());
		const auto hiddenState = box->lifetime().make_state<bool>(ZeroWidthHiddenEnabled());
		const auto toEmojiState = box->lifetime().make_state<bool>(BroadcastToEmojiStatusEnabled());

		Exd::Md3::AddSectionLabel(
			content,
			isRu ? u"\u0422\u0440\u0430\u043D\u0441\u043B\u044F\u0446\u0438\u044F \u0432 \u043F\u0440\u043E\u0444\u0438\u043B\u044C"_q : u"Profile Broadcast"_q);
		const auto mainCard = Exd::Md3::AddCard(content);
		const auto enabledToggle = Exd::Md3::AddCardToggle(
			mainCard,
			isRu
				? u"\u0422\u0440\u0430\u043D\u0441\u043B\u0438\u0440\u043E\u0432\u0430\u0442\u044C \u0442\u0435\u043A\u0443\u0449\u0438\u0439 \u0442\u0440\u0435\u043A"_q
				: u"Broadcast currently playing music"_q,
			*enabledState,
			[=](bool checked) {
				*enabledState = checked;
			});

		const auto broadcastWrap = content->add(
			object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
				content,
				object_ptr<Ui::VerticalLayout>(content)));
		const auto broadcastOptions = broadcastWrap->entity();

		const auto targetsCard = Exd::Md3::AddCard(broadcastOptions);
		Exd::Md3::AddCardToggle(
			targetsCard,
			isRu
				? u"\u0414\u043E\u0431\u0430\u0432\u043B\u044F\u0442\u044C \u0442\u0440\u0435\u043A \u0432 \u043E\u043F\u0438\u0441\u0430\u043D\u0438\u0435 \u043F\u0440\u043E\u0444\u0438\u043B\u044F (\u041E \u0441\u0435\u0431\u0435)"_q
				: u"Broadcast track to profile bio"_q,
			*toBioState,
			[=](bool checked) {
				*toBioState = checked;
			});

		Exd::Md3::AddCardToggle(
			targetsCard,
			isRu
				? u"\u0421\u043A\u0440\u044B\u0442\u0430\u044F \u043A\u043E\u0434\u0438\u0440\u043E\u0432\u043A\u0430 Zero-Width (\u0432\u0438\u0434\u043D\u043E \u0432 MoltenGram)"_q
				: u"Hide track in bio with Zero-Width codec (invisible)"_q,
			*hiddenState,
			[=](bool checked) {
				*hiddenState = checked;
			});

		Exd::Md3::AddCardToggle(
			targetsCard,
			isRu
				? u"\u0423\u0441\u0442\u0430\u043D\u0430\u0432\u043B\u0438\u0432\u0430\u0442\u044C \u0430\u043D\u0438\u043C\u0438\u0440\u043E\u0432\u0430\u043D\u043D\u044B\u0439 \u044D\u043C\u043E\u0434\u0437\u0438-\u0441\u0442\u0430\u0442\u0443\u0441"_q
				: u"Broadcast to animated emoji status"_q,
			*toEmojiState,
			[=](bool checked) {
				*toEmojiState = checked;
			});

		broadcastOptions->add(
			object_ptr<Ui::FlatLabel>(
				broadcastOptions,
				rpl::single(isRu
					? u"\u0421\u043A\u0440\u044B\u0442\u0430\u044F \u043A\u043E\u0434\u0438\u0440\u043E\u0432\u043A\u0430 \u0437\u0430\u043F\u0438\u0441\u044B\u0432\u0430\u0435\u0442 \u0442\u0440\u0435\u043A \u043D\u0435\u0432\u0438\u0434\u0438\u043C\u044B\u043C\u0438 \u0441\u0438\u043C\u0432\u043E\u043B\u0430\u043C\u0438 Unicode \u2014 \u0435\u0433\u043E \u043E\u0442\u043E\u0431\u0440\u0430\u0436\u0430\u0435\u0442 \u043A\u0430\u0440\u0442\u043E\u0447\u043A\u0430 MoltenGram."_q
					: u"Zero-Width encoding stores track info invisibly in your bio so MoltenGram renders it as a music card."_q),
				st::boxDividerLabel),
			QMargins(
				style::ConvertScale(18),
				style::ConvertScale(6),
				style::ConvertScale(18),
				style::ConvertScale(4)));

		broadcastWrap->toggle(*enabledState, anim::type::instant);
		enabledToggle->toggledChanges(
		) | rpl::on_next([=](bool checked) {
			*enabledState = checked;
			broadcastWrap->toggle(checked, anim::type::normal);
		}, enabledToggle->lifetime());

		Exd::Md3::AddSectionLabel(
			content,
			isRu ? u"\u0418\u043D\u0442\u0435\u0433\u0440\u0430\u0446\u0438\u044F Last.fm"_q : u"Last.fm Scrobbler Integration"_q);
		const auto lastFmCard = Exd::Md3::AddCard(content, style::ConvertScale(10));
		const auto credsNotice = HasLastFmApiCredentials()
			? (isRu
				? u"\u0418\u0441\u043F\u043E\u043B\u044C\u0437\u0443\u044E\u0442\u0441\u044F \u0432\u0430\u0448\u0438 API-\u043A\u043B\u044E\u0447 \u0438 \u0441\u0435\u043A\u0440\u0435\u0442 Last.fm."_q
				: u"Using your configured Last.fm API key and secret for scrobbling."_q)
			: (isRu
				? u"\u0414\u043B\u044F \u0441\u043A\u0440\u043E\u0431\u0431\u043B\u0438\u043D\u0433\u0430 \u0443\u043A\u0430\u0436\u0438\u0442\u0435 \u0441\u043E\u0431\u0441\u0442\u0432\u0435\u043D\u043D\u044B\u0435 API-\u043A\u043B\u044E\u0447 \u0438 \u0441\u0435\u043A\u0440\u0435\u0442 Last.fm (last.fm/api/account/create). \u041F\u043E\u043A\u0430 \u043E\u043D\u0438 \u043D\u0435 \u0437\u0430\u0434\u0430\u043D\u044B, \u0441\u043A\u0440\u043E\u0431\u0431\u043B\u0438\u043D\u0433 \u043E\u0442\u043A\u043B\u044E\u0447\u0451\u043D."_q
				: u"Scrobbling requires your own Last.fm API key and secret (create one at last.fm/api/account/create). Scrobbling is disabled until both are configured."_q);
		const auto fieldMargins = QMargins(
			style::ConvertScale(14),
			style::ConvertScale(4),
			style::ConvertScale(14),
			style::ConvertScale(6));
		lastFmCard->add(
			object_ptr<Ui::FlatLabel>(
				lastFmCard,
				rpl::single(credsNotice),
				st::boxDividerLabel),
			fieldMargins);

		const auto lastFmUserField = lastFmCard->add(
			object_ptr<Ui::InputField>(
				lastFmCard,
				st::defaultInputField,
				rpl::single(isRu ? u"\u0418\u043C\u044F \u043F\u043E\u043B\u044C\u0437\u043E\u0432\u0430\u0442\u0435\u043B\u044F Last.fm"_q : u"Last.fm username"_q),
				LastFmUsername()),
			fieldMargins);

		const auto lastFmApiKeyField = lastFmCard->add(
			object_ptr<Ui::InputField>(
				lastFmCard,
				st::defaultInputField,
				rpl::single(isRu ? u"API-\u043A\u043B\u044E\u0447 Last.fm"_q : u"Last.fm API key"_q),
				LastFmApiKey()),
			fieldMargins);

		const auto lastFmApiSecretField = lastFmCard->add(
			object_ptr<Ui::InputField>(
				lastFmCard,
				st::defaultInputField,
				rpl::single(isRu ? u"API-\u0441\u0435\u043A\u0440\u0435\u0442 Last.fm"_q : u"Last.fm API secret"_q),
				LastFmApiSecret()),
			fieldMargins);

		const auto lastFmKeyField = lastFmCard->add(
			object_ptr<Ui::InputField>(
				lastFmCard,
				st::defaultInputField,
				rpl::single(isRu ? u"\u041A\u043B\u044E\u0447 \u0441\u0435\u0441\u0441\u0438\u0438 Last.fm (\u043D\u0435\u043E\u0431\u044F\u0437\u0430\u0442\u0435\u043B\u044C\u043D\u043E)"_q : u"Last.fm session key (optional)"_q),
				LastFmSessionKey()),
			fieldMargins);

		Exd::Md3::AddSectionLabel(
			content,
			isRu ? u"\u0422\u0435\u043A\u0443\u0449\u0438\u0439 \u0441\u0442\u0430\u0442\u0443\u0441"_q : u"Current Playback Status"_q);
		const auto statusCard = Exd::Md3::AddCard(content, style::ConvertScale(10));
		const auto statusText = broadcasting
			? ((isRu
				? u"\u0422\u0440\u0430\u043D\u0441\u043B\u044F\u0446\u0438\u044F: "_q
				: u"Broadcasting: "_q) + Service::Instance().currentTrack().formatted())
			: (isRu
				? u"\u041F\u043B\u0435\u0435\u0440 \u043D\u0435 \u0432\u043E\u0441\u043F\u0440\u043E\u0438\u0437\u0432\u043E\u0434\u0438\u0442 \u043C\u0443\u0437\u044B\u043A\u0443"_q
				: u"Player is currently idle (no active playback)"_q);
		statusCard->add(
			object_ptr<Ui::FlatLabel>(
				statusCard,
				rpl::single(statusText),
				st::defaultFlatLabel),
			QMargins(
				style::ConvertScale(16),
				style::ConvertScale(8),
				style::ConvertScale(16),
				style::ConvertScale(8)));

		Ui::AddSkip(content, style::ConvertScale(8));
		const auto weakController = base::make_weak(controller);
		box->addButton(tr::lng_settings_save(), [=] {
			SetEnabled(*enabledState);
			SetBroadcastToBioEnabled(*toBioState);
			SetZeroWidthHiddenEnabled(*hiddenState);
			SetBroadcastToEmojiStatusEnabled(*toEmojiState);
			SetLastFmUsername(lastFmUserField->getLastText().trimmed());
			const auto apiKey = lastFmApiKeyField->getLastText().trimmed();
			const auto apiSecret = lastFmApiSecretField->getLastText().trimmed();
			const auto sessionKey = lastFmKeyField->getLastText().trimmed();
			SetLastFmApiKey(apiKey);
			SetLastFmApiSecret(apiSecret);
			SetLastFmSessionKey(sessionKey);
			if (!sessionKey.isEmpty() && (apiKey.isEmpty() || apiSecret.isEmpty())) {
				if (const auto strong = weakController.get()) {
					strong->showToast(isRu
						? u"\u0423\u043A\u0430\u0436\u0438\u0442\u0435 API-\u043A\u043B\u044E\u0447 \u0438 \u0441\u0435\u043A\u0440\u0435\u0442 Last.fm \u0434\u043B\u044F \u0440\u0430\u0431\u043E\u0442\u044B \u0441\u043A\u0440\u043E\u0431\u0431\u043B\u0438\u043D\u0433\u0430."_q
						: u"Last.fm scrobbling requires both an API key and API secret."_q);
				}
			}
			box->closeBox();
		});

		box->addButton(tr::lng_cancel(), [=] {
			box->closeBox();
		});
	}));
}

} // namespace Exd::NowPlaying
