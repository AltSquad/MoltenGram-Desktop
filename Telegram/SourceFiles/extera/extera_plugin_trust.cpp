#include "extera/extera_plugin_trust.h"

#include "apiwrap.h"
#include "core/application.h"
#include "extera/extera_badges.h"
#include "data/data_channel.h"
#include "data/data_document.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "main/main_session.h"
#include "mtproto/facade.h"
#include "settings.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSaveFile>
#include <QtCore/QTimer>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

namespace Extera::PluginTrust {
namespace {

constexpr auto kChunk = 512 * 1024;
constexpr auto kMaxSize = int64(8 * 1024 * 1024);
constexpr auto kMaxHashesBytes = qint64(8 * 1024 * 1024);
constexpr auto kRefreshInterval = 60 * 60 * 1000;

[[nodiscard]] bool IsHexSha256(const QString &value) {
	if (value.size() != 64) {
		return false;
	}
	for (const auto ch : value) {
		const auto u = ch.unicode();
		const auto isHex = (u >= '0' && u <= '9')
			|| (u >= 'a' && u <= 'f')
			|| (u >= 'A' && u <= 'F');
		if (!isHex) {
			return false;
		}
	}
	return true;
}

base::flat_set<QString> &Hashes() {
	static auto result = base::flat_set<QString>();
	return result;
}

[[nodiscard]] QString HashesCachePath() {
	return cWorkingDir() + u"tdata/exd_trusted_hashes.json"_q;
}

[[nodiscard]] QNetworkAccessManager *&Manager() {
	static QNetworkAccessManager *result = nullptr;
	return result;
}

bool ApplyHashes(const QByteArray &bytes) {
	const auto document = QJsonDocument::fromJson(bytes);
	if (!document.isObject()) {
		return false;
	}
	if (!document.object().value(u"hashes"_q).isArray()) {
		return false;
	}
	auto hashes = base::flat_set<QString>();
	const auto list = document.object().value(u"hashes"_q).toArray();
	for (const auto &entry : list) {
		const auto hash = entry.toObject().value(u"sha256"_q).toString().trimmed();
		if (IsHexSha256(hash)) {
			hashes.emplace(hash.toLower());
		}
	}
	Hashes() = std::move(hashes);
	return true;
}

void RefreshHashes(QNetworkAccessManager *manager, bool fresh = false) {
	auto request = QNetworkRequest(QUrl(fresh
		? u"https://api.github.com/repos/AltSquad/MoltenGram-Desktop/contents/trusted_hashes.json?ref=main"_q
		: u"https://raw.githubusercontent.com/AltSquad/MoltenGram-Desktop/main/trusted_hashes.json"_q));
	request.setRawHeader("User-Agent", "MoltenGram-Desktop");
	if (fresh) {
		request.setRawHeader("Accept", "application/vnd.github.raw");
		request.setRawHeader("Cache-Control", "no-cache");
	}
	request.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	request.setAttribute(
		QNetworkRequest::CacheLoadControlAttribute,
		QNetworkRequest::AlwaysNetwork);
	const auto reply = manager->get(request);
	QObject::connect(reply, &QNetworkReply::readyRead, reply, [=] {
		if (reply->bytesAvailable() > kMaxHashesBytes) {
			reply->abort();
		}
	});
	QObject::connect(reply, &QNetworkReply::finished, reply, [=] {
		reply->deleteLater();
		if (Core::Quitting() || reply->error() != QNetworkReply::NoError) {
			return;
		}
		const auto bytes = reply->read(kMaxHashesBytes + 1);
		if (bytes.size() > kMaxHashesBytes) {
			return;
		}
		if (ApplyHashes(bytes)) {
			const auto cachePath = HashesCachePath();
			QDir().mkpath(QFileInfo(cachePath).absolutePath());
			auto file = QSaveFile(cachePath);
			if (file.open(QIODevice::WriteOnly)) {
				if (file.write(bytes) == bytes.size()) {
					file.commit();
				} else {
					file.cancelWriting();
				}
			}
		}
	});
}

struct Verification {
	QString hash;
	QString name;
	int64 size = 0;
	int pending = 0;
	bool finished = false;
	Fn<void(bool)> done;
	base::flat_set<DocumentId> checked;
};

void Finish(const std::shared_ptr<Verification> &state, bool result) {
	if (state->finished) {
		return;
	}
	if (result || state->pending <= 0) {
		state->finished = true;
		if (const auto done = base::take(state->done)) {
			done(result);
		}
	}
}

void Release(const std::shared_ptr<Verification> &state) {
	--state->pending;
	Finish(state, false);
}

void Download(
		not_null<Main::Session*> session,
		not_null<DocumentData*> document,
		int64 offset,
		QByteArray collected,
		Fn<void(QByteArray)> done) {
	auto location = MTPInputFileLocation();
	document->mtpInput().match([&](const MTPDinputDocument &data) {
		location = MTP_inputDocumentFileLocation(
			data.vid(),
			data.vaccess_hash(),
			data.vfile_reference(),
			MTP_string());
	}, [&](const MTPDinputDocumentEmpty &) {
	});
	if (location.type() != mtpc_inputDocumentFileLocation) {
		done(QByteArray());
		return;
	}
	session->api().request(MTPupload_GetFile(
		MTP_flags(0),
		location,
		MTP_long(offset),
		MTP_int(kChunk)
	)).done(crl::guard(session, [=](const MTPupload_File &result) mutable {
		auto part = QByteArray();
		auto cdnRedirect = false;
		result.match([&](const MTPDupload_file &data) {
			part = qba(data.vbytes());
		}, [&](const MTPDupload_fileCdnRedirect &) {
			cdnRedirect = true;
		});
		if (cdnRedirect) {
			done(QByteArray());
			return;
		}
		collected.append(part);
		if (part.size() == kChunk && collected.size() < kMaxSize) {
			Download(session, document, offset + kChunk, collected, done);
		} else {
			done(collected);
		}
	})).fail(crl::guard(session, [=] {
		done(QByteArray());
	})).toDC(MTP::downloadDcId(document->exdDcId(), 0)).send();
}

void CheckCandidate(
		not_null<Main::Session*> session,
		const std::shared_ptr<Verification> &state,
		not_null<DocumentData*> document) {
	if (state->finished
		|| state->checked.contains(document->id)
		|| document->size != state->size) {
		return;
	}
	state->checked.emplace(document->id);
	++state->pending;
	Download(session, document, 0, QByteArray(), [=](QByteArray bytes) {
		const auto hash = QString::fromLatin1(QCryptographicHash::hash(
			bytes,
			QCryptographicHash::Sha256).toHex());
		if (!bytes.isEmpty() && hash == state->hash) {
			Finish(state, true);
		} else {
			Release(state);
		}
	});
}

void Search(
		not_null<Main::Session*> session,
		const std::shared_ptr<Verification> &state,
		not_null<ChannelData*> channel,
		const QString &query) {
	using Flag = MTPmessages_Search::Flag;
	++state->pending;
	session->api().request(MTPmessages_Search(
		MTP_flags(Flag(0)),
		channel->input(),
		MTP_string(query),
		MTP_inputPeerEmpty(),
		MTPInputPeer(),
		MTPVector<MTPReaction>(),
		MTPint(),
		MTP_inputMessagesFilterDocument(),
		MTP_int(0),
		MTP_int(0),
		MTP_int(0),
		MTP_int(0),
		MTP_int(100),
		MTP_int(0),
		MTP_int(0),
		MTP_long(0)
	)).done(crl::guard(session, [=](const MTPmessages_Messages &result) {
		const auto owner = &session->data();
		result.match([](const MTPDmessages_messagesNotModified &) {
		}, [&](const auto &data) {
			owner->processUsers(data.vusers());
			owner->processChats(data.vchats());
			for (const auto &message : data.vmessages().v) {
				message.match([&](const MTPDmessage &data) {
					const auto media = data.vmedia();
					if (!media) {
						return;
					}
					media->match([&](const MTPDmessageMediaDocument &data) {
						if (const auto document = data.vdocument()) {
							CheckCandidate(
								session,
								state,
								owner->processDocument(*document));
						}
					}, [](const auto &) {
					});
				}, [](const auto &) {
				});
			}
		});
		Release(state);
	})).fail(crl::guard(session, [=] {
		Release(state);
	})).send();
}

} // namespace

void Start() {
	static auto started = false;
	if (started) {
		return;
	}
	started = true;
	auto hashes = QFile(HashesCachePath());
	if (hashes.open(QIODevice::ReadOnly)) {
		ApplyHashes(hashes.readAll());
	}
	const auto manager = new QNetworkAccessManager(qApp);
	Manager() = manager;
	RefreshHashes(manager);
	const auto timer = new QTimer(manager);
	QObject::connect(timer, &QTimer::timeout, [=] {
		RefreshHashes(manager);
	});
	timer->start(kRefreshInterval);
}

void Refresh() {
	if (const auto manager = Manager()) {
		RefreshHashes(manager, true);
	}
}

std::vector<Source> Sources() {
	auto result = std::vector<Source>{
		{ .id = 2189715950ULL, .username = u"exteraPluginsSup"_q },
		{ .id = 3914431400ULL, .username = u"MoltenGramPlugins"_q },
	};
	if (const auto remote = Extera::TrustedSources()) {
		for (const auto &source : *remote) {
			const auto exists = ranges::contains(
				result,
				source.id,
				&Source::id);
			if (!exists) {
				result.push_back({
					.id = source.id,
					.username = source.username,
				});
			}
		}
	}
	return result;
}

std::vector<uint64> TrustedChannels() {
	auto result = std::vector<uint64>();
	for (const auto &source : Sources()) {
		result.push_back(source.id);
	}
	return result;
}

DocumentId TrustedEmoji() {
	return Extera::BadgeTypeEmoji(u"trusted"_q);
}

bool IsTrustedChannel(not_null<PeerData*> peer) {
	if (!peer->isChannel()) {
		return false;
	}
	const auto bare = uint64(peerToChannel(peer->id).bare);
	return ranges::contains(TrustedChannels(), bare);
}

bool IsTrustedHash(const QString &sha256) {
	return Hashes().contains(sha256.toLower());
}

QString Sha256(const QString &path) {
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return QString();
	}
	auto hash = QCryptographicHash(QCryptographicHash::Sha256);
	if (!hash.addData(&file)) {
		return QString();
	}
	return QString::fromLatin1(hash.result().toHex());
}

void Verify(
		not_null<Main::Session*> session,
		const QString &path,
		Fn<void(bool)> done) {
	const auto info = QFileInfo(path);
	const auto state = std::make_shared<Verification>();
	state->hash = Sha256(path);
	state->name = info.fileName();
	state->size = info.size();
	state->done = std::move(done);
	if (state->hash.isEmpty() || state->size <= 0 || state->size > kMaxSize) {
		Finish(state, false);
		return;
	}
	if (IsTrustedHash(state->hash)) {
		Finish(state, true);
		return;
	}
	++state->pending;
	const auto query = info.completeBaseName();
	for (const auto &source : Sources()) {
		const auto id = ChannelId(source.id);
		if (const auto channel = session->data().channelLoaded(id)) {
			Search(session, state, channel, query);
			Search(session, state, channel, QString());
		} else if (!source.username.isEmpty()) {
			++state->pending;
			session->api().request(MTPcontacts_ResolveUsername(
				MTP_flags(0),
				MTP_string(source.username),
				MTP_string()
			)).done(crl::guard(session, [=](const MTPcontacts_ResolvedPeer &result) {
				session->data().processUsers(result.data().vusers());
				session->data().processChats(result.data().vchats());
				if (const auto channel = session->data().channelLoaded(id)) {
					Search(session, state, channel, query);
					Search(session, state, channel, QString());
				}
				Release(state);
			})).fail(crl::guard(session, [=] {
				Release(state);
			})).send();
		}
	}
	Release(state);
}

void VerifyForward(
		not_null<Main::Session*> session,
		not_null<ChannelData*> channel,
		MsgId id,
		DocumentId document,
		Fn<void(bool)> done) {
	session->api().request(MTPchannels_GetMessages(
		channel->inputChannel(),
		MTP_vector<MTPInputMessage>(
			1,
			MTP_inputMessageID(MTP_int(id.bare)))
	)).done(crl::guard(session, [=](const MTPmessages_Messages &result) {
		auto found = false;
		result.match([](const MTPDmessages_messagesNotModified &) {
		}, [&](const auto &data) {
			for (const auto &message : data.vmessages().v) {
				message.match([&](const MTPDmessage &data) {
					const auto media = data.vmedia();
					if (!media) {
						return;
					}
					media->match([&](const MTPDmessageMediaDocument &data) {
						if (const auto original = data.vdocument()) {
							original->match([&](const MTPDdocument &data) {
								found = (DocumentId(data.vid().v) == document);
							}, [](const auto &) {
							});
						}
					}, [](const auto &) {
					});
				}, [](const auto &) {
				});
			}
		});
		done(found);
	})).fail(crl::guard(session, [=] {
		done(false);
	})).send();
}

} // namespace Extera::PluginTrust
