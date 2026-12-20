#include "exd/exd_badges.h"

#include "apiwrap.h"
#include "base/weak_ptr.h"
#include "core/application.h"
#include "data/data_peer.h"
#include "data/data_user.h"
#include "exd/exd_config.h"
#include "exd/molten_badge_3d.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "settings.h"
#include "ui/painter.h"
#include "ui/text/text_custom_emoji.h"
#include "window/themes/window_theme.h"
#include "styles/style_basic.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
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

#include <limits>
#include <list>

namespace Exd {
namespace {

constexpr auto kLegacyPorterEmoji = DocumentId(5395339798430919126ULL);
constexpr auto kLegacyDeveloperEmoji = DocumentId(5359407509327085568ULL);
constexpr auto kLegacySupporterEmoji = DocumentId(5391059537102927631ULL);
constexpr auto kRefreshIntervalMs = 10 * 60 * 1000;
constexpr auto kDebounceIntervalMs = crl::time(30 * 1000);
constexpr auto kPackRetryCooldownMs = crl::time(60 * 1000);
constexpr auto kHttpTimeoutMs = 15 * 1000;
constexpr auto kMaxPayloadBytes = qint64(2 * 1024 * 1024);
constexpr auto kMaxTintCacheEntries = std::size_t(128);

[[nodiscard]] QString DefaultPackShortName() {
	return u"MoltenGram"_q;
}

struct CustomBadge {
	DocumentId documentId = 0;
	QString text;
};

struct OwnBadge {
	int number = 0;
	QString type; // legacy lowercase type (or lowercase role)
	QString role; // canonical uppercase role (VERIFIED, OFFICIAL, DEVELOPER, ...)
	int packIndex = -1;
	DocumentId documentId = 0;
	QString text;
	int secondPackIndex = -1;
	DocumentId secondDocumentId = 0;
	QString secondText;
	bool canonical = false;
};

struct OwnLists {
	base::flat_map<QString, DocumentId> typeEmoji;
	base::flat_map<QString, QString> typeText;
	base::flat_map<QString, int> rolePackIndex;
	base::flat_map<QString, QString> roleTitle;
	base::flat_map<QString, DocumentId> roleEmoji;
	base::flat_map<uint64, OwnBadge> users;
	base::flat_map<uint64, OwnBadge> bots;
	base::flat_map<uint64, OwnBadge> channels;
	base::flat_map<uint64, OwnBadge> chats;
	std::optional<std::vector<TrustedSource>> trusted;
};

struct LegacyLists {
	base::flat_set<uint64> developers;
	base::flat_set<uint64> officialChannels;
	base::flat_set<uint64> supporters;
	base::flat_set<uint64> supporterChannels;
	base::flat_map<uint64, CustomBadge> customUsers;
	base::flat_map<uint64, CustomBadge> customChannels;
};

struct PackState {
	QString shortName = DefaultPackShortName();
	std::vector<DocumentId> documentIds;
	bool resolved = false;
	base::flat_map<QString, base::weak_ptr<Main::Session>> inFlight;
	base::flat_map<QString, crl::time> lastFail;
};

struct FetchState {
	bool inFlight = false;
	crl::time lastAttempt = 0;
	qint64 lastSyncMs = 0;
	QString etag;
	QString etagUrl;
	std::vector<Fn<void(bool)>> callbacks;
};

struct TintCacheKey {
	DocumentId documentId = 0;
	QRgb colorRgba = 0;
	int size = 0;
	int dpr = 0;

	friend inline bool operator==(
		const TintCacheKey &,
		const TintCacheKey &) = default;
};

struct TintCacheEntry {
	TintCacheKey key;
	QImage image;
	bool tinted = false;
};

struct RegistrySource {
	QString url;
	QByteArray accept;
};

void PopulateDefaultRoles(OwnLists &lists) {
	lists.rolePackIndex.clear();
	lists.rolePackIndex.emplace(u"VERIFIED"_q, 0);
	lists.rolePackIndex.emplace(u"OFFICIAL"_q, 1);
	lists.rolePackIndex.emplace(u"DEVELOPER"_q, 2);
	lists.rolePackIndex.emplace(u"DESIGNER"_q, 3);
	lists.rolePackIndex.emplace(u"PLUGIN_DEV"_q, 4);
	lists.rolePackIndex.emplace(u"SUPPORTER"_q, 5);

	lists.roleTitle.clear();
	lists.roleTitle.emplace(u"VERIFIED"_q, u"\u041F\u043E\u0434\u0442\u0432\u0435\u0440\u0436\u0434\u0451\u043D\u043D\u044B\u0439 \u0430\u043A\u043A\u0430\u0443\u043D\u0442 MoltenGram"_q);
	lists.roleTitle.emplace(u"OFFICIAL"_q, u"\u041E\u0444\u0438\u0446\u0438\u0430\u043B\u044C\u043D\u044B\u0439 \u0440\u0435\u0441\u0443\u0440\u0441 MoltenGram"_q);
	lists.roleTitle.emplace(u"DEVELOPER"_q, u"\u0420\u0430\u0437\u0440\u0430\u0431\u043E\u0442\u0447\u0438\u043A MoltenGram"_q);
	lists.roleTitle.emplace(u"DESIGNER"_q, u"\u0414\u0438\u0437\u0430\u0439\u043D\u0435\u0440 MoltenGram"_q);
	lists.roleTitle.emplace(u"PLUGIN_DEV"_q, u"\u0420\u0430\u0437\u0440\u0430\u0431\u043E\u0442\u0447\u0438\u043A \u043F\u043B\u0430\u0433\u0438\u043D\u043E\u0432 MoltenGram"_q);
	lists.roleTitle.emplace(u"SUPPORTER"_q, u"\u041F\u043E\u0434\u0434\u0435\u0440\u0436\u0438\u0432\u0430\u0435\u0442 MoltenGram"_q);
}

[[nodiscard]] OwnLists MakeSeedLists() {
	auto lists = OwnLists();
	PopulateDefaultRoles(lists);
	const auto addUser = [&](
			uint64 id,
			const QString &role,
			int packIndex,
			const QString &text,
			int number) {
		lists.users.emplace(id, OwnBadge{
			.number = number,
			.type = role.toLower(),
			.role = role,
			.packIndex = packIndex,
			.text = text,
			.canonical = true,
		});
	};
	const auto addChannel = [&](
			uint64 id,
			const QString &role,
			int packIndex,
			const QString &text,
			int number) {
		lists.channels.emplace(id, OwnBadge{
			.number = number,
			.type = role.toLower(),
			.role = role,
			.packIndex = packIndex,
			.text = text,
			.canonical = true,
		});
	};
	// Built-in offline fallback seeds matching AltSquad/MoltenGram-Badges & MoltenBadgesController.java.
	addUser(
		8451302032ULL,
		u"DEVELOPER"_q,
		2,
		u"{name} \u2014 \u0440\u0430\u0437\u0440\u0430\u0431\u043E\u0442\u0447\u0438\u043A MoltenGram"_q,
		1);
	addUser(
		8673163423ULL,
		u"DEVELOPER"_q,
		2,
		u"{name} \u2014 \u0440\u0430\u0437\u0440\u0430\u0431\u043E\u0442\u0447\u0438\u043A MoltenGram"_q,
		2);
	addChannel(
		3901438388ULL,
		u"OFFICIAL"_q,
		1,
		u"{name} \u2014 \u043E\u0444\u0438\u0446\u0438\u0430\u043B\u044C\u043D\u044B\u0439 \u043A\u0430\u043D\u0430\u043B MoltenGram"_q,
		0);
	addChannel(
		3874815541ULL,
		u"OFFICIAL"_q,
		1,
		u"{name} \u2014 \u043E\u0444\u0438\u0446\u0438\u0430\u043B\u044C\u043D\u044B\u0439 \u0447\u0430\u0442 MoltenGram"_q,
		0);
	addChannel(
		5774929090ULL,
		u"OFFICIAL"_q,
		1,
		u"{name} \u2014 \u043E\u0444\u0438\u0446\u0438\u0430\u043B\u044C\u043D\u044B\u0439 \u043A\u0430\u043D\u0430\u043B AltSquad"_q,
		0);
	addUser(
		8877945448ULL,
		u"OFFICIAL"_q,
		1,
		u"{name} \u2014 \u043E\u0444\u0438\u0446\u0438\u0430\u043B\u044C\u043D\u044B\u0439 \u0431\u043E\u0442 \u0442\u0435\u0445\u043F\u043E\u0434\u0434\u0435\u0440\u0436\u043A\u0438 MoltenGram"_q,
		0);
	addUser(
		8688424653ULL,
		u"OFFICIAL"_q,
		1,
		u"{name} \u2014 \u043E\u0444\u0438\u0446\u0438\u0430\u043B\u044C\u043D\u044B\u0439 \u0431\u043E\u0442 \u043E\u0431\u043B\u0430\u0447\u043D\u043E\u0433\u043E \u0445\u0440\u0430\u043D\u0438\u043B\u0438\u0449\u0430 MoltenGram"_q,
		0);
	addUser(
		5923660205ULL,
		u"SUPPORTER"_q,
		5,
		u"{name} \u043F\u043E\u0434\u0434\u0435\u0440\u0436\u0438\u0432\u0430\u0435\u0442 MoltenGram"_q,
		1);
	addUser(
		8639261352ULL,
		u"SUPPORTER"_q,
		5,
		u"{name} \u043F\u043E\u0434\u0434\u0435\u0440\u0436\u0438\u0432\u0430\u0435\u0442 MoltenGram"_q,
		2);
	return lists;
}

LegacyLists &Data() {
	static auto result = LegacyLists();
	return result;
}


base::flat_set<QString> &TrustedHashes() {
	static auto result = base::flat_set<QString>();
	return result;
}

[[nodiscard]] QString TrustedHashesCachePath() {
	return cWorkingDir() + u"tdata/exd_trusted_hashes.json"_q;
}

void LoadTrustedHashesCache() {
	auto file = QFile(TrustedHashesCachePath());
	if (!file.open(QIODevice::ReadOnly)) {
		return;
	}
	const auto doc = QJsonDocument::fromJson(file.readAll());
	if (!doc.isObject()) {
		return;
	}
	auto hashes = base::flat_set<QString>();
	const auto list = doc.object().value(u"hashes"_q).toArray();
	for (const auto &entry : list) {
		const auto hash = entry.toObject().value(u"sha256"_q).toString();
		if (hash.size() == 64) {
			hashes.emplace(hash.toLower());
		}
	}
	TrustedHashes() = std::move(hashes);
}

OwnLists &Own() {
	static auto result = MakeSeedLists();
	return result;
}

PackState &Pack() {
	static auto result = PackState();
	return result;
}

FetchState &Fetch() {
	static auto result = FetchState();
	return result;
}

std::list<TintCacheEntry> &TintCache() {
	static auto result = std::list<TintCacheEntry>();
	return result;
}

rpl::lifetime &Lifetime() {
	static auto result = rpl::lifetime();
	return result;
}

[[nodiscard]] QString PrimaryCachePath() {
	return cWorkingDir() + u"tdata/molten_badges.json"_q;
}

[[nodiscard]] QString MetaCachePath() {
	return cWorkingDir() + u"tdata/molten_badges_meta.json"_q;
}

rpl::event_stream<> &ChangesStream() {
	static auto result = rpl::event_stream<>();
	return result;
}

rpl::event_stream<bool> &RefreshedStream() {
	static auto result = rpl::event_stream<bool>();
	return result;
}

[[nodiscard]] QNetworkAccessManager *&Manager() {
	static QNetworkAccessManager *result = nullptr;
	return result;
}

[[nodiscard]] bool WriteFileAtomic(
		const QString &path,
		const QByteArray &bytes) {
	QDir().mkpath(QFileInfo(path).absolutePath());
	auto file = QSaveFile(path);
	if (!file.open(QIODevice::WriteOnly)) {
		return false;
	}
	if (file.write(bytes) != bytes.size()) {
		file.cancelWriting();
		return false;
	}
	return file.commit();
}

[[nodiscard]] QByteArray ReadFileBounded(const QString &path) {
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return {};
	}
	if (file.size() > kMaxPayloadBytes) {
		return {};
	}
	auto bytes = file.read(kMaxPayloadBytes + 1);
	if (bytes.size() > kMaxPayloadBytes) {
		return {};
	}
	return bytes;
}

[[nodiscard]] bool IsBotApiChannelId(qint64 raw) {
	if (raw >= 0) {
		return false;
	}
	const auto absVal = (raw == std::numeric_limits<qint64>::min())
		? (uint64(std::numeric_limits<qint64>::max()) + 1ULL)
		: uint64(-raw);
	const auto s = QString::number(absVal);
	return s.startsWith(u"100"_q) && s.size() > 10;
}

[[nodiscard]] uint64 NormalizeEntityId(qint64 raw) {
	if (raw == 0) {
		return 0;
	}
	if (raw < 0) {
		const auto absVal = (raw == std::numeric_limits<qint64>::min())
			? (uint64(std::numeric_limits<qint64>::max()) + 1ULL)
			: uint64(-raw);
		const auto s = QString::number(absVal);
		if (s.startsWith(u"100"_q) && s.size() > 10) {
			auto ok = false;
			const auto stripped = s.mid(3).toULongLong(&ok);
			if (ok && stripped) {
				return stripped;
			}
		}
		return absVal;
	}
	return uint64(raw);
}

[[nodiscard]] uint64 ReadId(
		const QJsonValue &value,
		bool allowNegativeEntity = false,
		bool *outBotApiChannel = nullptr) {
	if (outBotApiChannel) {
		*outBotApiChannel = false;
	}
	if (value.isString()) {
		const auto s = value.toString().trimmed();
		if (s.isEmpty()) {
			return 0;
		}
		if (s.startsWith('-')) {
			if (!allowNegativeEntity) {
				return 0;
			}
			auto ok = false;
			const auto signedVal = s.toLongLong(&ok);
			if (!ok || signedVal == 0) {
				return 0;
			}
			if (outBotApiChannel) {
				*outBotApiChannel = IsBotApiChannelId(signedVal);
			}
			return NormalizeEntityId(signedVal);
		}
		auto ok = false;
		const auto parsed = s.toULongLong(&ok);
		return ok ? parsed : 0;
	}
	if (value.isDouble()) {
		const auto signedVal = value.toInteger(0);
		if (signedVal == 0) {
			return 0;
		}
		if (signedVal < 0) {
			if (!allowNegativeEntity) {
				return 0;
			}
			if (outBotApiChannel) {
				*outBotApiChannel = IsBotApiChannelId(signedVal);
			}
			return NormalizeEntityId(signedVal);
		}
		return uint64(signedVal);
	}
	return 0;
}

[[nodiscard]] base::flat_set<uint64> ReadIds(const QJsonValue &value) {
	auto result = base::flat_set<uint64>();
	for (const auto &id : value.toArray()) {
		if (const auto parsed = ReadId(id, true)) {
			result.emplace(parsed);
		}
	}
	return result;
}

[[nodiscard]] base::flat_map<uint64, OwnBadge> ReadOwn(
		const QJsonValue &value) {
	auto result = base::flat_map<uint64, OwnBadge>();
	auto number = 0;
	if (value.isArray()) {
		for (const auto &entry : value.toArray()) {
			const auto object = entry.toObject();
			const auto id = ReadId(object.value(u"id"_q), true);
			if (!id) {
				continue;
			}
			const auto emoji = DocumentId(ReadId(
				object.contains(u"emoji"_q)
					? object.value(u"emoji"_q)
					: object.value(u"documentId"_q)));
			const auto text = object.value(u"text"_q).toString();
			const auto existing = result.find(id);
			if (existing != end(result)) {
				if (!existing->second.secondDocumentId && emoji) {
					existing->second.secondDocumentId = emoji;
					existing->second.secondText = text;
				}
				continue;
			}
			++number;
			const auto type = object.value(u"type"_q).toString().trimmed();
			const auto explicitNumber = object.value(u"number"_q).toInt(0);
			auto badge = OwnBadge{
				.number = (explicitNumber > 0) ? explicitNumber : number,
				.type = type.toLower(),
				.role = type.toUpper(),
				.documentId = emoji,
				.text = text,
				.canonical = false,
			};
			const auto second = object.value(u"second"_q).toObject();
			if (!second.isEmpty()) {
				badge.secondDocumentId = DocumentId(ReadId(
					second.contains(u"emoji"_q)
						? second.value(u"emoji"_q)
						: second.value(u"documentId"_q)));
				badge.secondText = second.value(u"text"_q).toString();
			}
			result.emplace(id, std::move(badge));
		}
	} else if (value.isObject()) {
		const auto map = value.toObject();
		for (auto i = map.begin(); i != map.end(); ++i) {
			auto ok = false;
			const auto keyStr = i.key().trimmed();
			const auto id = keyStr.startsWith('-')
				? NormalizeEntityId(keyStr.toLongLong(&ok))
				: keyStr.toULongLong(&ok);
			if (!ok || !id) {
				continue;
			}
			if (result.contains(id)) {
				continue;
			}
			++number;
			const auto object = i.value().toObject();
			const auto type = object.value(u"type"_q).toString().trimmed();
			const auto explicitNumber = object.value(u"number"_q).toInt(0);
			auto badge = OwnBadge{
				.number = (explicitNumber > 0) ? explicitNumber : number,
				.type = type.toLower(),
				.role = type.toUpper(),
				.documentId = DocumentId(ReadId(
					object.contains(u"emoji"_q)
						? object.value(u"emoji"_q)
						: object.value(u"documentId"_q))),
				.text = object.value(u"text"_q).toString(),
				.canonical = false,
			};
			const auto second = object.value(u"second"_q).toObject();
			if (!second.isEmpty()) {
				badge.secondDocumentId = DocumentId(ReadId(
					second.contains(u"emoji"_q)
						? second.value(u"emoji"_q)
						: second.value(u"documentId"_q)));
				badge.secondText = second.value(u"text"_q).toString();
			}
			result.emplace(id, std::move(badge));
		}
	}
	return result;
}

void ParseTrusted(const QJsonObject &object, OwnLists &lists) {
	if (!object.contains(u"trusted"_q)) {
		return;
	}
	auto trusted = std::vector<TrustedSource>();
	for (const auto &entry : object.value(u"trusted"_q).toArray()) {
		const auto source = entry.toObject();
		if (const auto id = ReadId(source.value(u"id"_q), true)) {
			trusted.push_back({
				.id = id,
				.username = source.value(u"username"_q).toString(),
			});
		}
	}
	lists.trusted = std::move(trusted);
}

void SaveMeta() {
	const auto &fetch = Fetch();
	const auto &pack = Pack();
	auto root = QJsonObject();
	if (!fetch.etag.isEmpty()) {
		root.insert(u"etag"_q, fetch.etag);
		root.insert(u"etagUrl"_q, fetch.etagUrl);
	}
	if (fetch.lastSyncMs > 0) {
		root.insert(u"lastSyncMs"_q, fetch.lastSyncMs);
	}
	root.insert(u"pack"_q, pack.shortName);
	if (!pack.documentIds.empty()) {
		auto docs = QJsonArray();
		for (const auto id : pack.documentIds) {
			docs.append(QString::number(id));
		}
		root.insert(u"packDocs"_q, docs);
	}
	WriteFileAtomic(
		MetaCachePath(),
		QJsonDocument(root).toJson(QJsonDocument::Compact));
}

void LoadMeta() {
	const auto bytes = ReadFileBounded(MetaCachePath());
	if (bytes.isEmpty()) {
		return;
	}
	const auto doc = QJsonDocument::fromJson(bytes);
	if (!doc.isObject()) {
		return;
	}
	const auto root = doc.object();
	auto &fetch = Fetch();
	fetch.etag = root.value(u"etag"_q).toString().trimmed();
	fetch.etagUrl = root.value(u"etagUrl"_q).toString().trimmed();
	fetch.lastSyncMs = root.value(u"lastSyncMs"_q).toInteger(0);

	auto &pack = Pack();
	const auto savedPack = root.value(u"pack"_q).toString().trimmed();
	if (!savedPack.isEmpty()) {
		pack.shortName = savedPack;
	}
	const auto docs = root.value(u"packDocs"_q).toArray();
	if (!docs.isEmpty()) {
		auto ids = std::vector<DocumentId>();
		ids.reserve(docs.size());
		for (const auto &entry : docs) {
			ids.push_back(DocumentId(ReadId(entry)));
		}
		pack.documentIds = std::move(ids);
		pack.resolved = true;
	}
}

[[nodiscard]] Main::Session *ActiveSession() {
	if (!Core::IsAppLaunched() || Core::Quitting()) {
		return nullptr;
	}
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (account->sessionExists()) {
			return &account->session();
		}
	}
	return nullptr;
}

[[nodiscard]] bool ApplyCanonical(const QJsonObject &object) {
	const auto packName = object.value(u"pack"_q).toString().trimmed();
	if (!packName.isEmpty()) {
		auto &pack = Pack();
		if (pack.shortName != packName) {
			pack.shortName = packName;
			pack.documentIds.clear();
			pack.resolved = false;
			pack.lastFail.remove(packName);
		}
	}

	auto lists = OwnLists();
	PopulateDefaultRoles(lists);

	const auto rolesObj = object.value(u"roles"_q).toObject();
	for (auto i = rolesObj.begin(); i != rolesObj.end(); ++i) {
		const auto roleVal = i.value().toObject();
		if (roleVal.isEmpty()) {
			continue;
		}
		const auto normKey = i.key().trimmed().toUpper();
		if (normKey.isEmpty()) {
			continue;
		}
		if (roleVal.contains(u"packIndex"_q)) {
			lists.rolePackIndex[normKey] = roleVal.value(u"packIndex"_q).toInt(-1);
		}
		const auto title = roleVal.value(u"title"_q).toString().trimmed();
		if (!title.isEmpty()) {
			lists.roleTitle[normKey] = title;
		}
		if (roleVal.contains(u"documentId"_q) || roleVal.contains(u"emoji"_q)) {
			const auto emoji = DocumentId(ReadId(
				roleVal.contains(u"documentId"_q)
					? roleVal.value(u"documentId"_q)
					: roleVal.value(u"emoji"_q)));
			if (emoji) {
				lists.roleEmoji[normKey] = emoji;
			}
		}
	}

	auto count = 0;
	const auto profiles = object.value(u"profiles"_q).toArray();
	for (const auto &entry : profiles) {
		if (!entry.isObject()) {
			continue;
		}
		const auto item = entry.toObject();
		if (item.value(u"deleted"_q).toBool()) {
			continue;
		}
		auto botApiChannel = false;
		const auto id = ReadId(item.value(u"id"_q), true, &botApiChannel);
		if (!id) {
			continue;
		}
		auto entityType = item.value(u"type"_q).toString().trimmed().toUpper();
		if (entityType.isEmpty()) {
			entityType = botApiChannel ? u"CHANNEL"_q : u"USER"_q;
		}
		const auto roleVal = item.contains(u"role"_q)
			? item.value(u"role"_q)
			: item.value(u"status"_q);
		auto role = roleVal.toString().trimmed().toUpper();
		if (role.isEmpty()) {
			role = u"VERIFIED"_q;
		}
		const auto packIdx = item.contains(u"packIndex"_q)
			? item.value(u"packIndex"_q).toInt(-1)
			: -1;
		const auto docId = DocumentId(ReadId(
			item.contains(u"documentId"_q)
				? item.value(u"documentId"_q)
				: item.value(u"emoji"_q)));
		const auto text = item.value(u"text"_q).toString();
		const auto number = std::max(item.value(u"number"_q).toInt(0), 0);

		auto &target = (entityType == u"CHANNEL"_q
				|| entityType == u"SUPERGROUP"_q)
			? lists.channels
			: (entityType == u"CHAT"_q || entityType == u"GROUP"_q)
			? lists.chats
			: (entityType == u"BOT"_q)
			? lists.bots
			: lists.users;

		const auto existing = target.find(id);
		if (existing != end(target)) {
			if (!existing->second.secondDocumentId
				&& existing->second.secondPackIndex < 0
				&& (docId || packIdx >= 0)) {
				existing->second.secondDocumentId = docId;
				existing->second.secondPackIndex = packIdx;
				existing->second.secondText = text;
			}
			continue;
		}

		auto badge = OwnBadge{
			.number = number,
			.type = role.toLower(),
			.role = role,
			.packIndex = packIdx,
			.documentId = docId,
			.text = text,
			.canonical = true,
		};
		const auto second = item.value(u"second"_q).toObject();
		if (!second.isEmpty()) {
			badge.secondDocumentId = DocumentId(ReadId(
				second.contains(u"documentId"_q)
					? second.value(u"documentId"_q)
					: second.value(u"emoji"_q)));
			badge.secondPackIndex = second.contains(u"packIndex"_q)
				? second.value(u"packIndex"_q).toInt(-1)
				: -1;
			badge.secondText = second.value(u"text"_q).toString();
		}
		target.emplace(id, std::move(badge));
		++count;
	}

	ParseTrusted(object, lists);

	if (count > 0) {
		Own() = std::move(lists);
		Data() = LegacyLists();
	} else {
		// Preserve offline/previous profile entries if remote payload omitted profiles,
		// while still applying updated role definitions and trusted sources.
		auto &own = Own();
		own.rolePackIndex = std::move(lists.rolePackIndex);
		own.roleTitle = std::move(lists.roleTitle);
		own.roleEmoji = std::move(lists.roleEmoji);
		if (lists.trusted.has_value()) {
			own.trusted = std::move(lists.trusted);
		}
	}
	return true;
}

bool ApplyPayload(const QByteArray &bytes) {
	if (bytes.isEmpty() || bytes.size() > kMaxPayloadBytes) {
		return false;
	}
	const auto document = QJsonDocument::fromJson(bytes);
	if (!document.isObject()) {
		return false;
	}
	const auto object = document.object();
	auto applied = false;

	const auto hasCanonical = object.value(u"profiles"_q).isArray()
		|| object.value(u"roles"_q).isObject()
		|| object.value(u"pack"_q).isString();
	if (hasCanonical) {
		applied = ApplyCanonical(object);
		if (applied) {
			ChangesStream().fire({});
		}
		return applied;
	}

	const auto hasLegacyOwn = object.value(u"types"_q).isObject()
		|| object.value(u"users"_q).isArray()
		|| object.value(u"users"_q).isObject()
		|| object.value(u"channels"_q).isArray()
		|| object.value(u"channels"_q).isObject()
		|| object.value(u"bots"_q).isArray()
		|| object.value(u"bots"_q).isObject();
	const auto hasLegacyLists = object.value(u"developers"_q).isArray()
		|| object.value(u"officialChannels"_q).isArray()
		|| object.value(u"supporters"_q).isArray()
		|| object.value(u"supporterChannels"_q).isArray()
		|| object.value(u"customBadges"_q).isArray();

	if (hasLegacyOwn) {
		auto lists = OwnLists();
		PopulateDefaultRoles(lists);
		const auto types = object.value(u"types"_q).toObject();
		for (auto i = types.begin(); i != types.end(); ++i) {
			const auto type = i.value().toObject();
			const auto key = i.key().trimmed().toLower();
			lists.typeEmoji.emplace(
				key,
				DocumentId(ReadId(
					type.contains(u"emoji"_q)
						? type.value(u"emoji"_q)
						: type.value(u"documentId"_q))));
			lists.typeText.emplace(key, type.value(u"text"_q).toString());
		}
		lists.users = ReadOwn(object.value(u"users"_q));
		lists.channels = ReadOwn(object.value(u"channels"_q));
		lists.chats = ReadOwn(object.value(u"chats"_q));
		lists.bots = ReadOwn(object.value(u"bots"_q));
		ParseTrusted(object, lists);
		Own() = std::move(lists);
		if (!hasLegacyLists) {
			// Clear stale legacy lists when a partial OwnLists payload applies.
			Data() = LegacyLists();
		}
		applied = true;
	}

	if (hasLegacyLists) {
		auto lists = LegacyLists();
		lists.developers = ReadIds(object.value(u"developers"_q));
		lists.officialChannels = ReadIds(object.value(u"officialChannels"_q));
		lists.supporters = ReadIds(object.value(u"supporters"_q));
		lists.supporterChannels = ReadIds(object.value(u"supporterChannels"_q));
		for (const auto &entry : object.value(u"customBadges"_q).toArray()) {
			const auto badge = entry.toObject();
			const auto info = badge.contains(u"badge"_q)
				? badge.value(u"badge"_q).toObject()
				: badge;
			auto botApiChannel = false;
			if (const auto id = ReadId(badge.value(u"id"_q), true, &botApiChannel)) {
				const auto entityType = badge.value(u"type"_q)
					.toString()
					.trimmed()
					.toUpper();
				const auto isChannel = botApiChannel
					|| badge.value(u"isChannel"_q).toBool()
					|| (entityType == u"CHANNEL"_q)
					|| (entityType == u"SUPERGROUP"_q)
					|| (entityType == u"CHAT"_q)
					|| (entityType == u"GROUP"_q);
				auto &target = isChannel
					? lists.customChannels
					: lists.customUsers;
				target.emplace(id, CustomBadge{
					.documentId = DocumentId(ReadId(
						info.contains(u"documentId"_q)
							? info.value(u"documentId"_q)
							: info.value(u"emoji"_q))),
					.text = info.value(u"text"_q).toString(),
				});
			}
		}
		Data() = std::move(lists);
		applied = true;
	}

	if (applied) {
		ChangesStream().fire({});
	}
	return applied;
}

[[nodiscard]] QNetworkRequest MakeRegistryRequest(
		const RegistrySource &source,
		bool fresh) {
	auto request = QNetworkRequest(QUrl(source.url));
	request.setRawHeader("User-Agent", "MoltenGram-Desktop");
	request.setRawHeader("Accept", source.accept);
	if (fresh) {
		request.setRawHeader("Cache-Control", "no-cache");
	} else {
		const auto &fetch = Fetch();
		if (!fetch.etag.isEmpty() && fetch.etagUrl == source.url) {
			request.setRawHeader("If-None-Match", fetch.etag.toUtf8());
		}
	}
	request.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	request.setAttribute(
		QNetworkRequest::CacheLoadControlAttribute,
		QNetworkRequest::AlwaysNetwork);
	request.setTransferTimeout(kHttpTimeoutMs);
	return request;
}

void FinishFetch(bool ok) {
	auto &fetch = Fetch();
	fetch.inFlight = false;
	auto callbacks = base::take(fetch.callbacks);
	if (Core::Quitting()) {
		return;
	}
	for (const auto &callback : callbacks) {
		if (callback) {
			callback(ok);
		}
	}
	RefreshedStream().fire_copy(ok);
}

void FetchFromSources(
		QNetworkAccessManager *manager,
		std::vector<RegistrySource> sources,
		std::size_t index,
		bool fresh) {
	if (!manager || index >= sources.size() || Core::Quitting()) {
		FinishFetch(false);
		return;
	}
	const auto source = sources[index];
	const auto reply = manager->get(MakeRegistryRequest(source, fresh));
	const auto buffer = std::make_shared<QByteArray>();
	const auto overflow = std::make_shared<bool>(false);

	QObject::connect(reply, &QNetworkReply::metaDataChanged, reply, [=] {
		const auto lenVar = reply->header(QNetworkRequest::ContentLengthHeader);
		if (lenVar.isValid() && lenVar.toLongLong() > kMaxPayloadBytes) {
			*overflow = true;
			reply->abort();
		}
	});
	QObject::connect(reply, &QNetworkReply::readyRead, reply, [=] {
		if (*overflow) {
			reply->abort();
			return;
		}
		const auto remaining = kMaxPayloadBytes - qint64(buffer->size());
		if (remaining < 0) {
			*overflow = true;
			reply->abort();
			return;
		}
		const auto chunk = reply->read(remaining + 1);
		if (qint64(buffer->size()) + qint64(chunk.size()) > kMaxPayloadBytes) {
			*overflow = true;
			buffer->clear();
			reply->abort();
			return;
		}
		buffer->append(chunk);
	});
	QObject::connect(reply, &QNetworkReply::finished, reply, [=] {
		reply->deleteLater();
		if (Core::Quitting()) {
			Fetch().inFlight = false;
			Fetch().callbacks.clear();
			return;
		}
		if (!*overflow && reply->bytesAvailable() > 0) {
			const auto remaining = kMaxPayloadBytes - qint64(buffer->size());
			const auto chunk = reply->read(std::max<qint64>(remaining, 0) + 1);
			if (qint64(buffer->size()) + qint64(chunk.size()) > kMaxPayloadBytes) {
				*overflow = true;
				buffer->clear();
			} else {
				buffer->append(chunk);
			}
		}
		const auto status = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		if (status == 304) {
			Fetch().lastSyncMs = QDateTime::currentMSecsSinceEpoch();
			SaveMeta();
			EnsureBadgePackResolved(ActiveSession(), false);
			FinishFetch(true);
			return;
		}
		if (!*overflow
			&& reply->error() == QNetworkReply::NoError
			&& status >= 200
			&& status < 300
			&& ApplyPayload(*buffer)) {
			auto &fetch = Fetch();
			const auto etag = QString::fromUtf8(
				reply->rawHeader("ETag")).trimmed();
			if (!etag.isEmpty()) {
				fetch.etag = etag;
				fetch.etagUrl = source.url;
			} else if (fetch.etagUrl == source.url) {
				fetch.etag.clear();
				fetch.etagUrl.clear();
			}
			fetch.lastSyncMs = QDateTime::currentMSecsSinceEpoch();
			WriteFileAtomic(PrimaryCachePath(), *buffer);
			SaveMeta();
			EnsureBadgePackResolved(ActiveSession(), false);
			FinishFetch(true);
			return;
		}
		FetchFromSources(manager, sources, index + 1, fresh);
	});
}

void RefreshRemote(
		bool fresh,
		Fn<void(bool)> onDone = nullptr) {
	auto &fetch = Fetch();
	if (onDone) {
		fetch.callbacks.push_back(std::move(onDone));
	}
	if (fetch.inFlight) {
		return;
	}
	const auto now = crl::now();
	if (!fresh
		&& fetch.lastAttempt > 0
		&& (now - fetch.lastAttempt) < kDebounceIntervalMs) {
		FinishFetch(true);
		return;
	}
	if (!Manager() && qApp) {
		Manager() = new QNetworkAccessManager(qApp);
	}
	const auto manager = Manager();
	if (!manager) {
		FinishFetch(false);
		return;
	}
	fetch.inFlight = true;
	fetch.lastAttempt = now;
	// Prefer jsDelivr CDN, then raw.githubusercontent.com, then GitHub API (avoid 60/hr limit).
	auto sources = std::vector<RegistrySource>{
		{
			.url = u"https://cdn.jsdelivr.net/gh/AltSquad/MoltenGram-Badges@main/badges.json"_q,
			.accept = "application/json",
		},
		{
			.url = u"https://raw.githubusercontent.com/AltSquad/MoltenGram-Badges/main/badges.json"_q,
			.accept = "application/json",
		},
		{
			.url = u"https://api.github.com/repos/AltSquad/MoltenGram-Badges/contents/badges.json?ref=main"_q,
			.accept = "application/vnd.github.raw",
		},
	};
	FetchFromSources(manager, std::move(sources), 0, fresh);
}

[[nodiscard]] uint64 BareId(not_null<PeerData*> peer) {
	if (peer->isUser()) {
		return uint64(peerToUser(peer->id).bare);
	} else if (peer->isChannel()) {
		return uint64(peerToChannel(peer->id).bare);
	} else if (peer->isChat()) {
		return uint64(peerToChat(peer->id).bare);
	}
	return 0;
}

[[nodiscard]] const OwnBadge *FindOwn(not_null<PeerData*> peer) {
	const auto bare = BareId(peer);
	if (!bare) {
		return nullptr;
	}
	const auto find = [&](const base::flat_map<uint64, OwnBadge> &map)
			-> const OwnBadge* {
		const auto i = map.find(bare);
		return (i != end(map)) ? &i->second : nullptr;
	};
	const auto &own = Own();
	if (peer->isUser()) {
		if (peer->asUser()->isBot()) {
			if (const auto result = find(own.bots)) {
				return result;
			}
			return find(own.users);
		}
		return find(own.users);
	} else if (peer->isChannel()) {
		return find(own.channels);
	} else if (peer->isChat()) {
		return find(own.chats);
	}
	return nullptr;
}

[[nodiscard]] BadgeKind OwnKind(
		not_null<PeerData*> peer,
		const OwnBadge &badge) {
	const auto role = !badge.role.isEmpty()
		? badge.role
		: badge.type.toUpper();
	if (role == u"DEVELOPER"_q || role == u"PORTER"_q) {
		return peer->isUser() ? BadgeKind::Porter : BadgeKind::PorterChannel;
	} else if (role == u"OFFICIAL"_q || role == u"OFFICIAL_CHANNEL"_q) {
		return BadgeKind::OfficialChannel;
	} else if (role == u"SUPPORTER"_q) {
		return BadgeKind::Supporter;
	} else if (role == u"BUGHUNTER"_q) {
		return BadgeKind::Bughunter;
	} else if (role == u"HELPER"_q) {
		return BadgeKind::Helper;
	} else if (role == u"DONOR"_q) {
		return BadgeKind::Donor;
	}
	return BadgeKind::Custom;
}

[[nodiscard]] DocumentId ResolvePackIndex(
		int packIndex,
		const QString &role,
		Main::Session *session) {
	const auto &own = Own();
	const auto normRole = role.trimmed().toUpper();
	if (!normRole.isEmpty()) {
		const auto it = own.roleEmoji.find(normRole);
		if (it != end(own.roleEmoji) && it->second) {
			return it->second;
		}
	}
	auto idx = packIndex;
	if (idx < 0 && !normRole.isEmpty()) {
		const auto it = own.rolePackIndex.find(normRole);
		if (it != end(own.rolePackIndex)) {
			idx = it->second;
		}
	}
	if (idx < 0) {
		return DocumentId();
	}
	const auto &docs = Pack().documentIds;
	if (std::size_t(idx) < docs.size() && docs[std::size_t(idx)]) {
		return docs[std::size_t(idx)];
	}
	if (docs.empty()) {
		EnsureBadgePackResolved(session ? session : ActiveSession(), false);
	}
	return DocumentId();
}

[[nodiscard]] DocumentId TypeEmojiOr(
		std::initializer_list<QString> types,
		DocumentId fallback) {
	for (const auto &type : types) {
		const auto i = Own().typeEmoji.find(type);
		if (i != end(Own().typeEmoji) && i->second) {
			return i->second;
		}
	}
	return fallback;
}

[[nodiscard]] const CustomBadge *FindLegacyCustom(not_null<PeerData*> peer) {
	const auto bare = BareId(peer);
	if (!bare) {
		return nullptr;
	}
	const auto &map = peer->isUser()
		? Data().customUsers
		: Data().customChannels;
	const auto i = map.find(bare);
	return (i != end(map)) ? &i->second : nullptr;
}

} // namespace

bool BadgesEnabled() {
	const auto val = Config::Instance().valueOf(u"molten_badges_enabled"_q);
	return val.isUndefined() ? true : val.toBool();
}

void SetBadgesEnabled(bool enabled) {
	Config::Instance().setBool(u"molten_badges_enabled"_q, enabled);
}

int BadgesDisplayMode() {
	const auto mode = Int(u"molten_badges_display_mode"_q);
	if (mode < int(BadgeDisplayMode::AfterName)
		|| mode > int(BadgeDisplayMode::Both)) {
		return int(BadgeDisplayMode::AfterName);
	}
	return mode;
}

void SetBadgesDisplayMode(int mode) {
	const auto clamped = std::clamp(
		mode,
		int(BadgeDisplayMode::AfterName),
		int(BadgeDisplayMode::Both));
	Config::Instance().setInt(u"molten_badges_display_mode"_q, clamped);
}

int BadgesLoadedCount() {
	const auto &own = Own();
	return int(own.users.size()
		+ own.bots.size()
		+ own.channels.size()
		+ own.chats.size());
}

void EnsureBadgePackResolved(Main::Session *session, bool force) {
	if (!session || Core::Quitting()) {
		return;
	}
	auto &pack = Pack();
	const auto shortName = pack.shortName.isEmpty()
		? DefaultPackShortName()
		: pack.shortName;
	if (!force && pack.resolved && !pack.documentIds.empty()) {
		return;
	}
	if (const auto it = pack.inFlight.find(shortName); it != end(pack.inFlight)) {
		if (it->second) {
			return;
		}
		pack.inFlight.erase(it);
	}
	if (!force) {
		if (const auto failIt = pack.lastFail.find(shortName);
			failIt != end(pack.lastFail)
			&& (crl::now() - failIt->second) < kPackRetryCooldownMs) {
			return;
		}
	}
	const auto weak = base::make_weak(session);
	pack.inFlight.emplace(shortName, weak);
	session->api().request(MTPmessages_GetStickerSet(
		MTP_inputStickerSetShortName(MTP_string(shortName)),
		MTP_int(0)
	)).done([=](const MTPmessages_StickerSet &result) {
		auto &pack = Pack();
		pack.inFlight.remove(shortName);
		if (Core::Quitting() || !weak) {
			return;
		}
		auto ids = std::vector<DocumentId>();
		result.match([&](const MTPDmessages_stickerSet &data) {
			const auto &docs = data.vdocuments().v;
			ids.reserve(docs.size());
			for (const auto &doc : docs) {
				ids.push_back(doc.match([](const MTPDdocument &d) {
					return DocumentId(d.vid().v);
				}, [](const MTPDdocumentEmpty &) {
					return DocumentId(0);
				}));
			}
		}, [](const MTPDmessages_stickerSetNotModified &) {
		});
		if (!ids.empty() && pack.shortName == shortName) {
			const auto changed = (pack.documentIds != ids);
			pack.documentIds = std::move(ids);
			pack.resolved = true;
			pack.lastFail.remove(shortName);
			SaveMeta();
			if (changed) {
				ChangesStream().fire({});
			}
		}
	}).fail([=] {
		auto &pack = Pack();
		pack.inFlight.remove(shortName);
		pack.lastFail[shortName] = crl::now();
	}).send();
}

void PaintBadgeEmoji(
		QPainter &p,
		not_null<Ui::Text::CustomEmoji*> emoji,
		const Ui::Text::CustomEmojiPaintContext &context) {
	if (Window::Theme::IsNightMode()) {
		emoji->paint(p, context);
		return;
	}
	const auto side = std::max(emoji->width(), st::emojiSize)
		+ style::ConvertScale(4);
	const auto ratio = std::max(style::DevicePixelRatio(), 1);
	if (side <= 0) {
		emoji->paint(p, context);
		return;
	}
	const auto rawColor = QColor(context.textColor);
	const auto tintColor = rawColor.alpha() ? rawColor : st::windowFg->c;
	auto ok = false;
	const auto docId = DocumentId(emoji->entityData().toULongLong(&ok));
	const auto canCache = ok && (docId != 0) && emoji->ready();
	const auto key = TintCacheKey{
		.documentId = docId,
		.colorRgba = tintColor.rgba(),
		.size = side,
		.dpr = ratio,
	};
	auto &cache = TintCache();
	if (canCache) {
		for (auto it = cache.begin(); it != cache.end(); ++it) {
			if (it->key == key) {
				if (it != cache.begin()) {
					cache.splice(cache.begin(), cache, it);
				}
				if (!it->tinted) {
					emoji->paint(p, context);
					return;
				}
				if (!it->image.isNull()) {
					p.drawImage(context.position, it->image);
					return;
				}
				break;
			}
		}
	}

	auto image = QImage(
		QSize(side, side) * ratio,
		QImage::Format_ARGB32_Premultiplied);
	if (image.isNull()) {
		emoji->paint(p, context);
		return;
	}
	image.setDevicePixelRatio(ratio);
	image.fill(Qt::transparent);
	{
		auto q = QPainter(&image);
		auto copy = context;
		copy.position = QPoint();
		emoji->paint(q, copy);
	}
	auto weight = 0.;
	auto light = 0.;
	for (auto y = 0; y < image.height(); y += 2) {
		const auto line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
		for (auto x = 0; x < image.width(); x += 2) {
			const auto pixel = line[x];
			const auto alpha = qAlpha(pixel);
			if (alpha < 32) {
				continue;
			}
			const auto factor = 255. / alpha;
			const auto luma = (0.299 * qRed(pixel)
				+ 0.587 * qGreen(pixel)
				+ 0.114 * qBlue(pixel)) * factor / 255.;
			weight += alpha;
			light += luma * alpha;
		}
	}
	const auto tinted = (weight > 0.) && ((light / weight) > 0.8);
	if (tinted) {
		auto q = QPainter(&image);
		q.setCompositionMode(QPainter::CompositionMode_SourceIn);
		q.fillRect(QRect(0, 0, side, side), tintColor);
	}
	if (canCache && weight > 0.) {
		for (auto it = cache.begin(); it != cache.end(); ++it) {
			if (it->key == key) {
				cache.erase(it);
				break;
			}
		}
		cache.push_front(TintCacheEntry{
			.key = key,
			.image = tinted ? image : QImage(),
			.tinted = tinted,
		});
		while (cache.size() > kMaxTintCacheEntries) {
			cache.pop_back();
		}
	}
	p.drawImage(context.position, image);
}

void StartBadges() {
	LoadTrustedHashesCache();
	static auto started = false;
	if (started) {
		return;
	}
	started = true;
	(void)Own(); // Ensure MoltenGram seed profiles are initialized.
	LoadMeta();
	if (const auto cached = ReadFileBounded(PrimaryCachePath());
		!cached.isEmpty()) {
		ApplyPayload(cached);
	}
	Config::Instance().changes(
	) | rpl::filter([](const QString &key) {
		return key == u"molten_badges_enabled"_q
			|| key == u"molten_badges_display_mode"_q;
	}) | rpl::on_next([](const QString &) {
		ChangesStream().fire({});
	}, Lifetime());
	Core::App().domain().activeSessionValue(
	) | rpl::filter([](Main::Session *session) {
		return session != nullptr;
	}) | rpl::on_next([](Main::Session *session) {
		EnsureBadgePackResolved(session, false);
	}, Lifetime());

	const auto manager = new QNetworkAccessManager(qApp);
	Manager() = manager;
	RefreshRemote(false);
	const auto timer = new QTimer(manager);
	QObject::connect(timer, &QTimer::timeout, [] {
		RefreshRemote(false);
	});
	timer->start(kRefreshIntervalMs);
}

void RefreshBadges(Fn<void(bool)> onDone) {
	EnsureBadgePackResolved(ActiveSession(), true);
	RefreshRemote(true, std::move(onDone));
}

rpl::producer<> BadgesChanges() {
	return ChangesStream().events();
}

rpl::producer<bool> BadgesRefreshed() {
	return RefreshedStream().events();
}

BadgeKind BadgeKindFor(not_null<PeerData*> peer) {
	if (!BadgesEnabled()) {
		return BadgeKind::None;
	}
	const auto bare = BareId(peer);
	if (!bare) {
		return BadgeKind::None;
	}
	if (const auto own = FindOwn(peer)) {
		return OwnKind(peer, *own);
	}
	const auto &data = Data();
	if (peer->isUser()) {
		if (data.customUsers.contains(bare)) {
			return BadgeKind::Custom;
		} else if (data.developers.contains(bare)) {
			return BadgeKind::Developer;
		} else if (data.supporters.contains(bare)) {
			return BadgeKind::Supporter;
		}
	} else {
		if (data.customChannels.contains(bare)) {
			return BadgeKind::Custom;
		} else if (data.officialChannels.contains(bare)) {
			return BadgeKind::OfficialChannel;
		} else if (data.supporterChannels.contains(bare)) {
			return BadgeKind::Supporter;
		}
	}
	return BadgeKind::None;
}

DocumentId BadgeEmoji(not_null<PeerData*> peer) {
	if (!BadgesEnabled()) {
		return DocumentId();
	}
	if (const auto own = FindOwn(peer)) {
		if (own->documentId) {
			return own->documentId;
		}
		if (own->canonical) {
			return ResolvePackIndex(own->packIndex, own->role, &peer->session());
		}
		const auto i = Own().typeEmoji.find(own->type);
		if (i != end(Own().typeEmoji) && i->second) {
			return i->second;
		}
		if (const auto resolved = ResolvePackIndex(
				own->packIndex,
				own->role,
				&peer->session())) {
			return resolved;
		}
		const auto fallback = Own().typeEmoji.find(u"default"_q);
		if (fallback != end(Own().typeEmoji) && fallback->second) {
			return fallback->second;
		}
	}
	switch (BadgeKindFor(peer)) {
	case BadgeKind::Porter:
	case BadgeKind::PorterChannel:
		return TypeEmojiOr({ u"porter"_q, u"developer"_q }, kLegacyPorterEmoji);
	case BadgeKind::Developer:
	case BadgeKind::OfficialChannel:
		return TypeEmojiOr({ u"extera_developer"_q }, kLegacyDeveloperEmoji);
	case BadgeKind::Supporter:
		return TypeEmojiOr(
			{ u"supporter"_q, u"default"_q },
			kLegacySupporterEmoji);
	case BadgeKind::Bughunter:
		return TypeEmojiOr(
			{ u"bughunter"_q, u"default"_q },
			kLegacySupporterEmoji);
	case BadgeKind::Helper:
		return TypeEmojiOr({ u"helper"_q, u"default"_q }, kLegacySupporterEmoji);
	case BadgeKind::Donor:
		return TypeEmojiOr({ u"donor"_q, u"default"_q }, kLegacySupporterEmoji);
	case BadgeKind::Custom: {
		const auto custom = FindLegacyCustom(peer);
		return (custom && custom->documentId)
			? custom->documentId
			: TypeEmojiOr({ u"default"_q }, kLegacySupporterEmoji);
	}
	case BadgeKind::None:
		break;
	}
	return DocumentId();
}

DocumentId BadgeEmojiAfterName(not_null<PeerData*> peer) {
	if (!BadgesEnabled()) {
		return DocumentId();
	}
	const auto mode = BadgesDisplayMode();
	if (mode != int(BadgeDisplayMode::AfterName)
		&& mode != int(BadgeDisplayMode::Both)) {
		return DocumentId();
	}
	return BadgeEmoji(peer);
}

DocumentId BadgeEmojiBeforeName(not_null<PeerData*> peer) {
	if (!BadgesEnabled()) {
		return DocumentId();
	}
	const auto mode = BadgesDisplayMode();
	if (mode != int(BadgeDisplayMode::BeforeName)
		&& mode != int(BadgeDisplayMode::Both)) {
		return DocumentId();
	}
	return BadgeEmoji(peer);
}

DocumentId BadgeSecondEmoji(not_null<PeerData*> peer) {
	if (!BadgesEnabled()) {
		return DocumentId();
	}
	if (const auto own = FindOwn(peer)) {
		const auto second = own->secondDocumentId
			? own->secondDocumentId
			: ((own->secondPackIndex >= 0)
				? ResolvePackIndex(
					own->secondPackIndex,
					QString(),
					&peer->session())
				: DocumentId());
		return (second && second != BadgeEmoji(peer))
			? second
			: DocumentId();
	}
	return DocumentId();
}

QString BadgeSecondText(not_null<PeerData*> peer) {
	if (!BadgesEnabled()) {
		return QString();
	}
	if (const auto own = FindOwn(peer)) {
		auto text = own->secondText;
		if (text.contains(u"{name}"_q)) {
			text.replace(u"{name}"_q, peer->name());
		}
		return text;
	}
	return QString();
}

bool BadgeIsCustom(not_null<PeerData*> peer) {
	if (!BadgesEnabled()) {
		return false;
	}
	if (const auto own = FindOwn(peer)) {
		return (own->type == u"custom"_q)
			|| (own->role == u"CUSTOM"_q)
			|| (own->documentId != 0);
	}
	return FindLegacyCustom(peer) != nullptr;
}

int BadgeHolders(not_null<PeerData*> peer) {
	if (!BadgesEnabled()) {
		return 0;
	}
	const auto own = FindOwn(peer);
	if (!own) {
		return 0;
	}
	const auto key = !own->role.isEmpty() ? own->role : own->type.toUpper();
	if (key.isEmpty()) {
		return 0;
	}
	auto result = 0;
	const auto &all = Own();
	for (const auto map : {
			&all.users,
			&all.bots,
			&all.channels,
			&all.chats }) {
		for (const auto &[id, badge] : *map) {
			const auto cur = !badge.role.isEmpty()
				? badge.role
				: badge.type.toUpper();
			if (cur == key) {
				++result;
			}
		}
	}
	return result;
}

int BadgeNumber(not_null<PeerData*> peer) {
	if (!BadgesEnabled()) {
		return 0;
	}
	if (const auto own = FindOwn(peer)) {
		return own->number;
	}
	return 0;
}

QString BadgeCustomText(not_null<PeerData*> peer) {
	if (!BadgesEnabled()) {
		return QString();
	}
	if (const auto own = FindOwn(peer)) {
		if (!own->text.isEmpty()) {
			auto text = own->text;
			if (text.contains(u"{name}"_q)) {
				text.replace(u"{name}"_q, peer->name());
			}
			return text;
		}
		if (!own->role.isEmpty()) {
			const auto roleIt = Own().roleTitle.find(own->role);
			if (roleIt != end(Own().roleTitle) && !roleIt->second.isEmpty()) {
				return peer->name() + u" \u2014 "_q + roleIt->second;
			}
		}
		const auto i = Own().typeText.find(own->type);
		return (i != end(Own().typeText)) ? i->second : QString();
	}
	const auto custom = FindLegacyCustom(peer);
	if (!custom) {
		return QString();
	}
	auto text = custom->text;
	if (text.contains(u"{name}"_q)) {
		text.replace(u"{name}"_q, peer->name());
	}
	return text.replace(u"**"_q, QString());
}

QString BadgeRole(not_null<PeerData*> peer) {
	if (!BadgesEnabled()) {
		return QString();
	}
	if (const auto own = FindOwn(peer)) {
		return !own->role.isEmpty() ? own->role : own->type.toUpper();
	}
	return QString();
}

bool IsTrustedHash(const QString &sha256) {
	return TrustedHashes().contains(sha256.toLower());
}

std::optional<std::vector<TrustedSource>> TrustedSources() {
	return Own().trusted;
}

bool IsBadgeEmoji(DocumentId id) {
	if (!id) {
		return false;
	} else if (id == kLegacyPorterEmoji
		|| id == kLegacyDeveloperEmoji
		|| id == kLegacySupporterEmoji) {
		return true;
	}
	for (const auto docId : Pack().documentIds) {
		if (docId == id) {
			return true;
		}
	}
	const auto &own = Own();
	for (const auto &[type, emoji] : own.typeEmoji) {
		if (emoji == id) {
			return true;
		}
	}
	for (const auto &[role, emoji] : own.roleEmoji) {
		if (emoji == id) {
			return true;
		}
	}
	for (const auto map : {
			&own.users,
			&own.bots,
			&own.channels,
			&own.chats }) {
		for (const auto &[bare, badge] : *map) {
			if (badge.documentId == id || badge.secondDocumentId == id) {
				return true;
			}
		}
	}
	for (const auto &[bare, custom] : Data().customUsers) {
		if (custom.documentId == id) {
			return true;
		}
	}
	for (const auto &[bare, custom] : Data().customChannels) {
		if (custom.documentId == id) {
			return true;
		}
	}
	return false;
}

DocumentId BadgeTypeEmoji(const QString &type) {
	const auto lower = type.trimmed().toLower();
	const auto i = Own().typeEmoji.find(lower);
	if (i != end(Own().typeEmoji) && i->second) {
		return i->second;
	}
	const auto mappedRole = (lower == u"donor"_q || lower == u"supporter"_q)
		? u"SUPPORTER"_q
		: (lower == u"default"_q || lower == u"verified"_q)
		? u"VERIFIED"_q
		: (lower == u"porter"_q || lower == u"developer"_q)
		? u"DEVELOPER"_q
		: (lower == u"official"_q)
		? u"OFFICIAL"_q
		: type.trimmed().toUpper();
	return ResolvePackIndex(-1, mappedRole, ActiveSession());
}

void ShowBadgeSheet(
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer,
		bool second,
		Fn<void()> onEditCustom) {
	const auto isBot = peer->isUser() && peer->asUser()->isBot();
	auto info = Badge3D::SheetInfo{
		.entityName = peer->name(),
		.role = BadgeRole(peer),
		.customText = second ? BadgeSecondText(peer) : BadgeCustomText(peer),
		.number = isBot ? 0 : BadgeNumber(peer),
		.holders = isBot ? 0 : BadgeHolders(peer),
		.isChat = !peer->isUser(),
		.isSelf = peer->isSelf(),
		.isCustom = BadgeIsCustom(peer),
		.second = second,
		.onEditCustom = std::move(onEditCustom),
	};
	Badge3D::ShowBadgeSheet(controller, std::move(info));
}

} // namespace Exd
