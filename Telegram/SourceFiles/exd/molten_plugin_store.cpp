/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "exd/molten_plugin_store.h"

#include "base/weak_ptr.h"
#include "core/click_handler_types.h"
#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "exd/exd_plugin_guard.h"
#include "exd/exd_plugin_trust.h"
#include "exd/exd_plugins_ui.h"
#include "lang/lang_keys.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "ui/abstract_button.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QStandardPaths>
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

#include <algorithm>
#include <cmath>
#include <memory>

namespace Exd::PluginStore {
namespace {

struct DefaultChannelDef {
	const char *id;
	const char *username;
	const char *title;
};

constexpr DefaultChannelDef kDefaultChannels[] = {
	{ "2349438816", "mishabotov", "mishabotov" },
	{ "3490813925", "anivPlugins", "aniv Plugins" },
	{ "2329949330", "ytilities", "Ytilities" },
	{ "2443058177", "PESSDES_Plugins", "PESSDES Plugins" },
	{ "2467705421", "CactusPlugins", "CactusPlugins" },
	{ "2475313399", "shikaatuxplugins", "shikaatuxplugins" },
	{ "2521243181", "zwyPlugins", "zwyPlugins" },
	{ "2554450010", "TheDotted", "Dotted" },
	{ "2618027830", "bleizixPlugins", "bleizix's plugins" },
	{ "2672610568", "meeownnews", "meeownnews" },
	{ "2782987927", "swagnonher", "SWAGA" },
	{ "2813564336", "RnPlugins", "RnDev" },
};

constexpr auto kDefaultKpmStoreUrl =
	"https://git.kangel.xyz/KangelPlugins/Plugins-Store/raw/branch/main/store.json";

[[nodiscard]] QStringList KpmStoreMirrors() {
	return {
		u"https://git.kangel.xyz/KangelPlugins/Plugins-Store/raw/branch/main/"_q,
		u"https://raw.githubusercontent.com/Kangel-Plugins/Plugins-Store/main/"_q,
		u"https://codeberg.org/Kangel/Plugins-Store/raw/branch/main/"_q,
		u"https://gitverse.ru/api/repos/bigfishtheory/Plugins-Store/raw/branch/main/"_q,
	};
}

[[nodiscard]] QStringList ExpandMirrorUrls(const QString &url) {
	QStringList list;
	for (const auto &base : KpmStoreMirrors()) {
		if (url.startsWith(base)) {
			const auto tail = url.mid(base.size());
			for (const auto &mirror : KpmStoreMirrors()) {
				list.push_back(mirror + tail);
			}
			return list;
		}
	}
	list.push_back(url);
	return list;
}

[[nodiscard]] QNetworkAccessManager *StoreNetManager();

void FetchUrlWithMirrors(
		QStringList urls,
		Fn<void(QByteArray data, QString error)> done) {
	if (urls.isEmpty()) {
		if (done) {
			done({}, u"No mirror reachable"_q);
		}
		return;
	}
	const auto url = urls.takeFirst();
	QNetworkRequest req{ QUrl(url) };
	req.setHeader(QNetworkRequest::UserAgentHeader, u"MoltenGram-Desktop/1.0"_q);
	req.setTransferTimeout(15000);
	req.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	const auto reply = StoreNetManager()->get(req);
	QObject::connect(reply, &QNetworkReply::finished, reply, [=, urls = std::move(urls), done = std::move(done)]() mutable {
		reply->deleteLater();
		const auto status = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		if (reply->error() == QNetworkReply::NoError
			&& (status == 0 || status == 200)) {
			if (done) {
				done(reply->readAll(), QString());
			}
		} else if (!urls.isEmpty()) {
			FetchUrlWithMirrors(std::move(urls), std::move(done));
		} else if (done) {
			done({}, reply->errorString());
		}
	});
}

[[nodiscard]] bool LooksLikeHtmlErrorPage(const QByteArray &bytes) {
	const auto head = QString::fromUtf8(bytes.left(256)).trimmed().toLower();
	return head.startsWith(u"<!doctype html"_q)
		|| head.startsWith(u"<html"_q)
		|| head.startsWith(u"<head"_q);
}

[[nodiscard]] bool HasAndroidOnlyImports(const QByteArray &bytes) {
	if (bytes.startsWith("PK\x03\x04")) {
		return false;
	}
	const auto text = QString::fromUtf8(bytes);
	return text.contains(u"from android_utils"_q)
		|| text.contains(u"import android_utils"_q)
		|| text.contains(u"from hook_utils"_q)
		|| text.contains(u"import hook_utils"_q)
		|| text.contains(u"from org.telegram."_q)
		|| text.contains(u"from android."_q)
		|| text.contains(u"from java."_q);
}

struct StoreState {
	bool loaded = false;
	std::vector<RepoSource> customSources;
	QStringList disabledIds;
	QStringList removedIds;
};

[[nodiscard]] StoreState &State() {
	static auto state = StoreState();
	return state;
}

[[nodiscard]] bool IsRuLocale() {
	return Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
}

[[nodiscard]] QString StoragePath() {
	return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
		+ u"/molten_plugin_store.json"_q;
}

[[nodiscard]] QNetworkAccessManager *StoreNetManager() {
	static const auto manager = new QNetworkAccessManager(QCoreApplication::instance());
	return manager;
}

[[nodiscard]] bool IsHttpUrl(const QString &input) {
	return input.startsWith(u"https://"_q, Qt::CaseInsensitive)
		|| input.startsWith(u"http://"_q, Qt::CaseInsensitive);
}

[[nodiscard]] bool IsTelegramRepoUrl(const QString &input) {
	const auto lower = input.toLower();
	return lower.contains(u"t.me/"_q)
		|| lower.contains(u"telegram.me/"_q)
		|| lower.contains(u"telegram.dog/"_q)
		|| lower.startsWith(u"tg://"_q);
}

void SaveState() {
	const auto &st = State();
	QJsonArray customArr;
	for (const auto &src : st.customSources) {
		QJsonObject obj;
		obj.insert(u"id"_q, src.id);
		obj.insert(u"title"_q, src.title);
		obj.insert(u"username"_q, src.username);
		obj.insert(u"is_json"_q, src.isJsonRepo);
		customArr.append(obj);
	}
	QJsonArray disabledArr;
	for (const auto &id : st.disabledIds) {
		disabledArr.append(id);
	}
	QJsonArray removedArr;
	for (const auto &id : st.removedIds) {
		removedArr.append(id);
	}
	QJsonObject root;
	root.insert(u"custom_sources"_q, customArr);
	root.insert(u"disabled_ids"_q, disabledArr);
	root.insert(u"removed_ids"_q, removedArr);

	const auto path = StoragePath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	QFile f(path);
	if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		f.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
	}
}

void EnsureLoaded() {
	auto &st = State();
	if (st.loaded) {
		return;
	}
	st.loaded = true;
	QFile f(StoragePath());
	if (!f.open(QIODevice::ReadOnly)) {
		return;
	}
	const auto doc = QJsonDocument::fromJson(f.readAll());
	if (!doc.isObject()) {
		return;
	}
	const auto root = doc.object();
	for (const auto &entry : root.value(u"custom_sources"_q).toArray()) {
		const auto obj = entry.toObject();
		const auto id = obj.value(u"id"_q).toString().trimmed();
		if (id.isEmpty()) {
			continue;
		}
		st.customSources.push_back({
			.id = id,
			.title = obj.value(u"title"_q).toString().trimmed(),
			.username = obj.value(u"username"_q).toString().trimmed(),
			.isJsonRepo = obj.value(u"is_json"_q).toBool(false),
			.isCustom = true,
			.enabled = true,
		});
	}
	for (const auto &v : root.value(u"disabled_ids"_q).toArray()) {
		const auto s = v.toString().trimmed();
		if (!s.isEmpty()) {
			st.disabledIds.push_back(s);
		}
	}
	for (const auto &v : root.value(u"removed_ids"_q).toArray()) {
		const auto s = v.toString().trimmed();
		if (!s.isEmpty()) {
			st.removedIds.push_back(s);
		}
	}
}

[[nodiscard]] QString RiskBadgeLabel(const QString &level, int score, bool isRu) {
	const auto upper = level.toUpper();
	if (upper == u"CRITICAL"_q || score < 35) {
		return isRu ? u"[\u041A\u0440\u0438\u0442\u0438\u0447\u0435\u0441\u043A\u0438\u0439 \u0440\u0438\u0441\u043A]"_q : u"[Critical risk]"_q;
	}
	if (upper == u"HIGH"_q || score < 55) {
		return isRu ? u"[\u0412\u044B\u0441\u043E\u043A\u0438\u0439 \u0440\u0438\u0441\u043A]"_q : u"[High risk]"_q;
	}
	if (upper == u"MEDIUM"_q || score < 75) {
		return isRu ? u"[\u0421\u0440\u0435\u0434\u043D\u0438\u0439 \u0440\u0438\u0441\u043A]"_q : u"[Medium risk]"_q;
	}
	if (upper == u"LOW"_q || score < 90) {
		return isRu ? u"[\u041D\u0438\u0437\u043A\u0438\u0439 \u0440\u0438\u0441\u043A]"_q : u"[Low risk]"_q;
	}
	return isRu ? u"[\u0411\u0435\u0437\u043E\u043F\u0430\u0441\u043D\u043E]"_q : u"[Safe]"_q;
}

[[nodiscard]] std::vector<CatalogPlugin> ParseCatalogJson(
		const QByteArray &data,
		const RepoSource &source) {
	std::vector<CatalogPlugin> out;
	const auto doc = QJsonDocument::fromJson(data);
	const auto langPrefix = Lang::LanguageIdOrDefault(Lang::Id()).left(2).toLower();
	QJsonArray arr;
	bool isKpmDict = false;
	if (doc.isArray()) {
		arr = doc.array();
	} else if (doc.isObject()) {
		const auto root = doc.object();
		if (root.value(u"plugins"_q).isArray()) {
			arr = root.value(u"plugins"_q).toArray();
		} else if (root.value(u"items"_q).isArray()) {
			arr = root.value(u"items"_q).toArray();
		} else {
			isKpmDict = true;
			Exd::PluginTrust::KpmRemember(data);
			for (auto it = root.begin(); it != root.end(); ++it) {
				if (!it.value().isObject()) {
					continue;
				}
				const auto obj = it.value().toObject();
				const auto url = obj.value(u"url"_q).toString().trimmed();
				if (url.isEmpty()) {
					continue;
				}
				CatalogPlugin item;
				item.id = it.key();
				item.name = obj.value(u"name"_q).toString(item.id).trimmed();
				item.version = obj.value(u"version"_q).toString().trimmed();
				item.author = obj.value(u"author"_q).toString().trimmed();
				const auto locDesc = obj.value(u"description_"_q + langPrefix).toString().trimmed();
				item.description = locDesc.isEmpty()
					? obj.value(u"description"_q).toString().trimmed()
					: locDesc;
				item.downloadUrl = url;
				item.repoId = source.id;
				item.repoTitle = source.title.isEmpty() ? source.id : source.title;
				item.sha256 = obj.value(u"hash"_q).toString().trimmed().toLower();
				item.signature = obj.value(u"signature"_q).toString().trimmed();
				item.kpmSigned = !item.sha256.isEmpty()
					&& !item.signature.isEmpty()
					&& Exd::PluginTrust::KpmValid(item.id, item.version, item.sha256, item.signature);
				item.status = obj.value(u"status"_q).toString(u"plugin"_q).trimmed().toLower();
				item.openSource = true;
				item.riskLevel = item.kpmSigned ? u"SAFE"_q : u"LOW"_q;
				item.riskScore = item.kpmSigned ? 100 : 85;
				out.push_back(std::move(item));
			}
		}
	}
	if (!isKpmDict) {
		for (const auto &entry : arr) {
			if (!entry.isObject()) {
				continue;
			}
			const auto obj = entry.toObject();
			const auto name = obj.value(u"name"_q).toString().trimmed();
			const auto id = obj.value(u"id"_q).toString().trimmed();
			if (name.isEmpty() && id.isEmpty()) {
				continue;
			}
			CatalogPlugin item;
			item.id = id.isEmpty() ? name : id;
			item.name = name.isEmpty() ? id : name;
			item.version = obj.value(u"version"_q).toString().trimmed();
			item.author = obj.value(u"author"_q).toString().trimmed();
			const auto locDesc = obj.value(u"description_"_q + langPrefix).toString().trimmed();
			item.description = locDesc.isEmpty()
				? obj.value(u"description"_q).toString().trimmed()
				: locDesc;
			item.downloadUrl = obj.value(u"download_url"_q).toString().trimmed();
			if (item.downloadUrl.isEmpty()) {
				item.downloadUrl = obj.value(u"url"_q).toString().trimmed();
			}
			item.channelPost = obj.value(u"channel_post"_q).toString().trimmed();
			item.repoId = source.id;
			item.repoTitle = source.title.isEmpty() ? source.id : source.title;
			item.sha256 = obj.value(u"sha256"_q).toString(obj.value(u"hash"_q).toString()).trimmed().toLower();
			item.signature = obj.value(u"signature"_q).toString().trimmed();
			item.kpmSigned = !item.sha256.isEmpty()
				&& !item.signature.isEmpty()
				&& Exd::PluginTrust::KpmValid(item.id, item.version, item.sha256, item.signature);
			item.status = obj.value(u"status"_q).toString(u"plugin"_q).trimmed().toLower();
			item.openSource = obj.value(u"is_open_source"_q).toBool(true);
			item.riskLevel = obj.value(u"risk_level"_q).toString(item.kpmSigned ? u"SAFE"_q : u"LOW"_q).toUpper();
			item.riskScore = obj.value(u"risk_score"_q).toInt(item.kpmSigned ? 100 : 85);
			item.publishedAt = obj.value(u"published_at"_q).toInteger(0);
			for (const auto &cat : obj.value(u"categories"_q).toArray()) {
				const auto c = cat.toString().trimmed();
				if (!c.isEmpty()) {
					item.categories.push_back(c);
				}
			}
			out.push_back(std::move(item));
		}
	}
	return out;
}

void DownloadAndInstallPlugin(
		not_null<Window::SessionController*> controller,
		const CatalogPlugin &plugin) {
	const auto isRu = IsRuLocale();
	if (plugin.downloadUrl.isEmpty()) {
		if (!plugin.channelPost.isEmpty()) {
			UrlClickHandler::Open(plugin.channelPost);
		}
		return;
	}
	controller->showToast(isRu
		? u"\u0417\u0430\u0433\u0440\u0443\u0437\u043A\u0430 \u0438 \u043F\u0440\u043E\u0432\u0435\u0440\u043A\u0430 \u043F\u043B\u0430\u0433\u0438\u043D\u0430..."_q
		: u"Downloading and verifying plugin..."_q);
	const auto weakController = base::make_weak(controller);
	FetchUrlWithMirrors(ExpandMirrorUrls(plugin.downloadUrl), [=](QByteArray bytes, QString error) {
		const auto strong = weakController.get();
		if (!strong) {
			return;
		}
		if (!error.isEmpty()) {
			strong->showToast((isRu ? u"\u041E\u0448\u0438\u0431\u043A\u0430 \u0437\u0430\u0433\u0440\u0443\u0437\u043A\u0438: "_q : u"Download failed: "_q) + error);
			return;
		}
		constexpr qsizetype kMaxPluginBytes = 25 * 1024 * 1024;
		if (bytes.isEmpty() || bytes.size() > kMaxPluginBytes) {
			strong->showToast(isRu
				? u"\u041D\u0435\u043A\u043E\u0440\u0440\u0435\u043A\u0442\u043D\u044B\u0439 \u0440\u0430\u0437\u043C\u0435\u0440 \u0444\u0430\u0439\u043B\u0430 \u043F\u043B\u0430\u0433\u0438\u043D\u0430"_q
				: u"Invalid plugin file size"_q);
			return;
		}
		if (LooksLikeHtmlErrorPage(bytes)) {
			strong->showToast(isRu
				? u"\u0421\u0435\u0440\u0432\u0435\u0440 \u0432\u0435\u0440\u043D\u0443\u043B HTML-\u0441\u0442\u0440\u0430\u043D\u0438\u0446\u0443 \u0432\u043C\u0435\u0441\u0442\u043E \u0444\u0430\u0439\u043B\u0430 \u043F\u043B\u0430\u0433\u0438\u043D\u0430"_q
				: u"Server returned an HTML error page instead of a plugin file"_q);
			return;
		}
		const auto dirPath = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
			+ u"/molten_store_downloads"_q;
		QDir().mkpath(dirPath);
		auto safeName = plugin.id;
		safeName.replace(QRegularExpression(u"[^a-zA-Z0-9_.-]"_q), u"_"_q);
		if (!safeName.endsWith(u".plugin"_q) && !safeName.endsWith(u".py"_q)) {
			safeName += u".plugin"_q;
		}
		const auto filePath = dirPath + u"/"_q + safeName;
		QFile out(filePath);
		if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
			strong->showToast(isRu
				? u"\u041D\u0435 \u0443\u0434\u0430\u043B\u043E\u0441\u044C \u0441\u043E\u0445\u0440\u0430\u043D\u0438\u0442\u044C \u0432\u0440\u0435\u043C\u0435\u043D\u043D\u044B\u0439 \u0444\u0430\u0439\u043B \u043F\u043B\u0430\u0433\u0438\u043D\u0430"_q
				: u"Failed to save temporary plugin file"_q);
			return;
		}
		out.write(bytes);
		out.close();

		const auto actualHash = Exd::PluginGuard::FileHash(filePath).toLower();
		if (!plugin.sha256.isEmpty() && actualHash != plugin.sha256.toLower()) {
			QFile::remove(filePath);
			strong->showToast(isRu
				? u"\u041E\u0448\u0438\u0431\u043A\u0430 \u0446\u0435\u043B\u043E\u0441\u0442\u043D\u043E\u0441\u0442\u0438 SHA-256: \u0443\u0441\u0442\u0430\u043D\u043E\u0432\u043A\u0430 \u043E\u0442\u043C\u0435\u043D\u0435\u043D\u0430"_q
				: u"SHA-256 integrity mismatch: installation blocked"_q);
			return;
		}
		if (!actualHash.isEmpty() && Exd::PluginGuard::IsBlocked(actualHash)) {
			QFile::remove(filePath);
			strong->showToast(isRu
				? u"\u041F\u043B\u0430\u0433\u0438\u043D \u0437\u0430\u0431\u043B\u043E\u043A\u0438\u0440\u043E\u0432\u0430\u043D PluginGuard (\u0432\u044B\u0441\u043E\u043A\u0438\u0439 \u0440\u0438\u0441\u043A)"_q
				: u"Plugin is blocked by PluginGuard (high risk)"_q);
			return;
		}
		if (HasAndroidOnlyImports(bytes)) {
			strong->showToast(isRu
				? u"\u041E\u0431\u043D\u0430\u0440\u0443\u0436\u0435\u043D\u044B Android-API: \u0432 \u043E\u043A\u043D\u0435 \u0443\u0441\u0442\u0430\u043D\u043E\u0432\u043A\u0438 \u0434\u043E\u0441\u0442\u0443\u043F\u0435\u043D AI-\u043F\u043E\u0440\u0442\u0435\u0440"_q
				: u"Android-only APIs detected: AI Porter is available in the install dialog"_q);
		}
		const auto trusted = plugin.kpmSigned
			&& !plugin.sha256.isEmpty()
			&& (actualHash == plugin.sha256.toLower());
		Exd::Plugins::ShowInstallBox(strong, filePath, trusted);
	});
}

} // namespace

QString ParseChannelInput(const QString &rawInput) {
	auto clean = rawInput.trimmed();
	if (clean.isEmpty()) {
		return {};
	}
	if (clean.contains(u"://"_q) || clean.startsWith(u"t.me/"_q, Qt::CaseInsensitive)) {
		const auto normalized = clean.startsWith(u"t.me/"_q, Qt::CaseInsensitive)
			? (u"https://"_q + clean)
			: clean;
		const auto url = QUrl(normalized);
		if (url.isValid()) {
			const auto host = url.host().toLower();
			const auto scheme = url.scheme().toLower();
			const auto query = QUrlQuery(url);
			if (host == u"t.me"_q || host == u"telegram.me"_q || host == u"telegram.dog"_q) {
				auto seg = url.path();
				while (seg.startsWith('/')) seg.remove(0, 1);
				while (seg.endsWith('/')) seg.chop(1);
				if (seg.compare(u"MoltenPluginRepo"_q, Qt::CaseInsensitive) == 0
					|| seg.compare(u"exteraPluginRepo"_q, Qt::CaseInsensitive) == 0) {
					const auto cParam = query.queryItemValue(u"c"_q).trimmed();
					if (!cParam.isEmpty()) {
						clean = cParam;
					}
				} else if (!seg.isEmpty() && !seg.contains('/')) {
					clean = seg;
				}
			} else if (scheme == u"tg"_q && host == u"resolve"_q) {
				const auto domain = query.queryItemValue(u"domain"_q).trimmed();
				const auto cParam = query.queryItemValue(u"c"_q).trimmed();
				if ((domain.compare(u"MoltenPluginRepo"_q, Qt::CaseInsensitive) == 0
					|| domain.compare(u"exteraPluginRepo"_q, Qt::CaseInsensitive) == 0)
					&& !cParam.isEmpty()) {
					clean = cParam;
				} else if (!domain.isEmpty()) {
					clean = domain;
				}
			}
		}
	}
	if (clean.startsWith('@')) {
		clean.remove(0, 1);
	}
	const auto qIdx = clean.indexOf('?');
	if (qIdx >= 0) {
		clean = clean.left(qIdx);
	}
	const auto sIdx = clean.indexOf('/');
	if (sIdx >= 0) {
		clean = clean.left(sIdx);
	}
	return clean.trimmed();
}

QString BuildRepoShareLink(const QString &channelOrId) {
	const auto clean = ParseChannelInput(channelOrId);
	if (clean.isEmpty()) {
		return {};
	}
	return u"https://t.me/MoltenPluginRepo?c="_q + clean;
}

std::vector<RepoSource> Sources() {
	EnsureLoaded();
	const auto &st = State();
	std::vector<RepoSource> result;
	const auto kpmId = QString::fromLatin1(kDefaultKpmStoreUrl);
	if (!st.removedIds.contains(kpmId, Qt::CaseInsensitive)) {
		result.push_back({
			.id = kpmId,
			.title = u"KPM Verified Store"_q,
			.username = QString(),
			.isJsonRepo = true,
			.isCustom = false,
			.enabled = !st.disabledIds.contains(kpmId, Qt::CaseInsensitive),
		});
	}
	for (const auto &def : kDefaultChannels) {
		const auto id = QString::fromLatin1(def.id);
		if (st.removedIds.contains(id, Qt::CaseInsensitive)) {
			continue;
		}
		result.push_back({
			.id = id,
			.title = QString::fromUtf8(def.title),
			.username = QString::fromLatin1(def.username),
			.isJsonRepo = false,
			.isCustom = false,
			.enabled = !st.disabledIds.contains(id, Qt::CaseInsensitive),
		});
	}
	for (const auto &custom : st.customSources) {
		if (st.removedIds.contains(custom.id, Qt::CaseInsensitive)) {
			continue;
		}
		auto copy = custom;
		copy.enabled = !st.disabledIds.contains(copy.id, Qt::CaseInsensitive);
		result.push_back(std::move(copy));
	}
	return result;
}

bool AddSource(const QString &rawInput, const QString &customTitle) {
	EnsureLoaded();
	const auto trimmed = rawInput.trimmed();
	if (trimmed.isEmpty()) {
		return false;
	}
	auto &st = State();

	const auto isJson = IsHttpUrl(trimmed) && !IsTelegramRepoUrl(trimmed);
	const auto id = isJson ? trimmed : ParseChannelInput(trimmed);
	if (id.isEmpty()) {
		return false;
	}

	st.removedIds.removeAll(id);
	st.disabledIds.removeAll(id);

	// Check if already in defaults
	for (const auto &def : kDefaultChannels) {
		if (id.compare(QString::fromLatin1(def.id), Qt::CaseInsensitive) == 0
			|| id.compare(QString::fromLatin1(def.username), Qt::CaseInsensitive) == 0) {
			st.removedIds.removeAll(QString::fromLatin1(def.id));
			st.disabledIds.removeAll(QString::fromLatin1(def.id));
			SaveState();
			return true;
		}
	}

	for (const auto &existing : st.customSources) {
		if (existing.id.compare(id, Qt::CaseInsensitive) == 0) {
			SaveState();
			return true;
		}
	}

	st.customSources.push_back({
		.id = id,
		.title = customTitle.trimmed().isEmpty() ? id : customTitle.trimmed(),
		.username = isJson ? QString() : id,
		.isJsonRepo = isJson,
		.isCustom = true,
		.enabled = true,
	});
	SaveState();
	return true;
}

void RemoveSource(const QString &id) {
	EnsureLoaded();
	auto &st = State();
	st.customSources.erase(
		std::remove_if(st.customSources.begin(), st.customSources.end(), [&](const RepoSource &s) {
			return s.id.compare(id, Qt::CaseInsensitive) == 0;
		}),
		st.customSources.end());
	if (!st.removedIds.contains(id, Qt::CaseInsensitive)) {
		st.removedIds.push_back(id);
	}
	SaveState();
}

void SetSourceEnabled(const QString &id, bool enabled) {
	EnsureLoaded();
	auto &st = State();
	if (enabled) {
		st.disabledIds.removeAll(id);
	} else if (!st.disabledIds.contains(id, Qt::CaseInsensitive)) {
		st.disabledIds.push_back(id);
	}
	SaveState();
}

void ResetDefaultSources() {
	EnsureLoaded();
	auto &st = State();
	st.removedIds.clear();
	st.disabledIds.clear();
	SaveState();
}

void FetchJsonCatalogs(Fn<void(std::vector<CatalogPlugin>)> done) {
	const auto sources = Sources();
	std::vector<RepoSource> jsonSources;
	for (const auto &s : sources) {
		if (s.enabled && s.isJsonRepo) {
			jsonSources.push_back(s);
		}
	}
	if (jsonSources.empty()) {
		if (done) {
			done({});
		}
		return;
	}
	struct Batch {
		int remaining = 0;
		std::vector<CatalogPlugin> plugins;
		Fn<void(std::vector<CatalogPlugin>)> done;
	};
	const auto batch = std::make_shared<Batch>();
	batch->remaining = int(jsonSources.size());
	batch->done = std::move(done);

	for (const auto &src : jsonSources) {
		FetchUrlWithMirrors(ExpandMirrorUrls(src.id), [=](QByteArray data, QString error) {
			if (error.isEmpty() && !data.isEmpty()) {
				auto parsed = ParseCatalogJson(data, src);
				for (auto &item : parsed) {
					batch->plugins.push_back(std::move(item));
				}
			}
			if (--batch->remaining <= 0 && batch->done) {
				std::sort(batch->plugins.begin(), batch->plugins.end(), [](
						const CatalogPlugin &a,
						const CatalogPlugin &b) {
					if (a.kpmSigned != b.kpmSigned) {
						return a.kpmSigned > b.kpmSigned;
					}
					if (a.publishedAt != b.publishedAt) {
						return a.publishedAt > b.publishedAt;
					}
					return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
				});
				batch->done(std::move(batch->plugins));
			}
		});
	}
}

void ShowReposBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"\u0420\u0435\u043F\u043E\u0437\u0438\u0442\u043E\u0440\u0438\u0438 \u043F\u043B\u0430\u0433\u0438\u043D\u043E\u0432"_q
			: u"Plugin Repositories"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		Exd::Md3::AddHeroHeader(
			content,
			isRu ? u"\u0418\u0441\u0442\u043E\u0447\u043D\u0438\u043A\u0438 \u043F\u043B\u0430\u0433\u0438\u043D\u043E\u0432"_q : u"Plugin Sources"_q,
			isRu ? u"\u041A\u0430\u043D\u0430\u043B\u044B Telegram \u0438 JSON-\u0440\u0435\u043F\u043E\u0437\u0438\u0442\u043E\u0440\u0438\u0438"_q : u"Telegram channels & custom JSON repositories"_q,
			&st::exdIconOther);

		const auto inputCard = Exd::Md3::AddCard(content, 6);
		const auto addField = inputCard->add(
			object_ptr<Ui::InputField>(
				inputCard,
				st::defaultInputField,
				rpl::single(isRu
					? u"@channel, t.me/MoltenPluginRepo?c=... \u0438\u043B\u0438 URL JSON"_q
					: u"@channel, t.me/MoltenPluginRepo?c=..., or JSON URL"_q)),
			style::margins(style::ConvertScale(14), style::ConvertScale(4), style::ConvertScale(14), style::ConvertScale(6)));

		Exd::Md3::AddSectionLabel(content, isRu ? u"\u041F\u043E\u0434\u043A\u043B\u044E\u0447\u0451\u043D\u043D\u044B\u0435 \u0438\u0441\u0442\u043E\u0447\u043D\u0438\u043A\u0438"_q : u"Configured Sources"_q);
		const auto listCard = Exd::Md3::AddCard(content);
		const auto weakBox = base::make_weak(box.get());
		const auto weakList = QPointer<Ui::VerticalLayout>(listCard);
		const auto weakController = base::make_weak(controller);
		const auto rebuild = box->lifetime().make_state<Fn<void()>>();

		*rebuild = [=] {
			if (!weakBox || !weakList) {
				return;
			}
			weakList->clear();
			const auto sources = Sources();
			for (const auto &src : sources) {
				const auto subtitle = src.isJsonRepo
					? u"JSON"_q
					: (src.username.isEmpty() ? QString() : (u"@"_q + src.username));
				const auto label = (src.title.isEmpty() ? src.id : src.title)
					+ (subtitle.isEmpty() ? QString() : (u" - "_q + subtitle));
				const auto btn = weakList->add(
					object_ptr<Ui::SettingsButton>(
						weakList,
						rpl::single(label),
						st::settingsButtonNoIcon));
				btn->toggleOn(rpl::single(src.enabled));
				btn->toggledChanges(
				) | rpl::on_next([=](bool value) {
					SetSourceEnabled(src.id, value);
				}, btn->lifetime());
				btn->setClickedCallback([=] {
					const auto strong = weakController.get();
					if (!strong) {
						return;
					}
					strong->show(Box([=](not_null<Ui::GenericBox*> actBox) {
						actBox->setTitle(rpl::single(src.title.isEmpty() ? src.id : src.title));
						if (!src.isJsonRepo && !src.username.isEmpty()) {
							actBox->addButton(rpl::single(isRu ? u"\u041E\u0442\u043A\u0440\u044B\u0442\u044C \u043A\u0430\u043D\u0430\u043B"_q : u"Open Channel"_q), [=] {
								actBox->closeBox();
								UrlClickHandler::Open(u"https://t.me/"_q + src.username);
							});
							actBox->addButton(rpl::single(isRu ? u"\u0421\u0441\u044B\u043B\u043A\u0430"_q : u"Copy Link"_q), [=] {
								if (const auto cb = QGuiApplication::clipboard()) {
									cb->setText(BuildRepoShareLink(src.username));
								}
								actBox->closeBox();
								if (const auto c = weakController.get()) {
									c->showToast(isRu ? u"\u0421\u0441\u044B\u043B\u043A\u0430 \u0441\u043A\u043E\u043F\u0438\u0440\u043E\u0432\u0430\u043D\u0430"_q : u"Repo link copied"_q);
								}
							});
						}
						actBox->addButton(tr::lng_box_delete(), [=] {
							actBox->closeBox();
							RemoveSource(src.id);
							if (weakBox && *rebuild) {
								(*rebuild)();
							}
						}, st::attentionBoxButton);
						actBox->addLeftButton(tr::lng_cancel(), [=] { actBox->closeBox(); });
					}));
				});
			}
			weakList->resizeToWidth(weakBox->width());
		};
		(*rebuild)();

		Ui::AddSkip(content, style::ConvertScale(8));
		box->addButton(rpl::single(isRu ? u"\u0414\u043E\u0431\u0430\u0432\u0438\u0442\u044C"_q : u"Add Source"_q), [=] {
			const auto raw = addField->getLastText().trimmed();
			if (!AddSource(raw)) {
				addField->showError();
				return;
			}
			addField->setText(QString());
			if (weakBox && *rebuild) {
				(*rebuild)();
			}
		});
		box->addLeftButton(rpl::single(isRu ? u"\u0421\u0431\u0440\u043E\u0441"_q : u"Reset"_q), [=] {
			ResetDefaultSources();
			if (weakBox && *rebuild) {
				(*rebuild)();
			}
		});
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowStoreBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"\u041C\u0430\u0433\u0430\u0437\u0438\u043D \u043F\u043B\u0430\u0433\u0438\u043D\u043E\u0432 MoltenGram"_q
			: u"MoltenGram Plugin Store"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		Exd::Md3::AddHeroHeader(
			content,
			isRu ? u"\u041A\u0430\u0442\u0430\u043B\u043E\u0433 \u043F\u043B\u0430\u0433\u0438\u043D\u043E\u0432"_q : u"Plugin Catalog"_q,
			isRu ? u"\u041F\u0440\u043E\u0432\u0435\u0440\u043A\u0430 \u0440\u0438\u0441\u043A\u043E\u0432 \u0438 \u0443\u0441\u0442\u0430\u043D\u043E\u0432\u043A\u0430 \u0438\u0437 \u0440\u0435\u043F\u043E\u0437\u0438\u0442\u043E\u0440\u0438\u0435\u0432"_q : u"Static risk analysis and direct repository install"_q,
			&st::exdIconOther,
			u"STORE"_q);

		const auto searchCard = Exd::Md3::AddCard(content, 6);
		const auto searchField = searchCard->add(
			object_ptr<Ui::InputField>(
				searchCard,
				st::defaultInputField,
				rpl::single(isRu
					? u"\u041F\u043E\u0438\u0441\u043A \u043F\u043B\u0430\u0433\u0438\u043D\u043E\u0432 \u0438 \u043A\u0430\u043D\u0430\u043B\u043E\u0432..."_q
					: u"Search plugins and channels..."_q)),
			style::margins(style::ConvertScale(14), style::ConvertScale(4), style::ConvertScale(14), style::ConvertScale(6)));

		const auto listWrap = content->add(object_ptr<Ui::VerticalLayout>(box));
		const auto weakBox = base::make_weak(box.get());
		const auto weakList = QPointer<Ui::VerticalLayout>(listWrap);
		const auto weakController = base::make_weak(controller);
		const auto loadedPlugins = box->lifetime().make_state<std::vector<CatalogPlugin>>();

		const auto blendOver = [](const QColor &top, const QColor &base) {
			const auto a = top.alphaF();
			return QColor(
				int(std::round(top.red() * a + base.red() * (1.0 - a))),
				int(std::round(top.green() * a + base.green() * (1.0 - a))),
				int(std::round(top.blue() * a + base.blue() * (1.0 - a))));
		};

		const auto riskColors = [=](const QString &level) -> std::pair<QColor, QColor> {
			const auto cardBg = Exd::Md3::CurrentSurfaceTokens().surfaceContainerLow;
			const auto l = level.trimmed().toLower();
			auto bg = QColor(0x1E, 0x8E, 0x3E, 40);
			auto fg = QColor(0x1E, 0x8E, 0x3E);
			if (l == u"critical"_q || l == u"high"_q) {
				bg = QColor(0xB3, 0x26, 0x1E, 45);
				fg = QColor(0xD9, 0x30, 0x25);
			} else if (l == u"medium"_q) {
				bg = QColor(0xF2, 0x99, 0x00, 45);
				fg = QColor(0xE3, 0x74, 0x00);
			}
			const auto blendedBg = blendOver(bg, cardBg);
			return { bg, Exd::Md3::EnsureWcagAaBody(fg, blendedBg) };
		};

		const auto rebuild = box->lifetime().make_state<Fn<void()>>();
		*rebuild = [=] {
			if (!weakBox || !weakList) {
				return;
			}
			weakList->clear();
			const auto needle = searchField->getLastText().trimmed();

			// 1. JSON Catalog plugins (with MD3 risk pill)
			if (!loadedPlugins->empty()) {
				Exd::Md3::AddSectionLabel(
					weakList,
					isRu ? u"\u041A\u0430\u0442\u0430\u043B\u043E\u0433 \u0440\u0435\u043F\u043E\u0437\u0438\u0442\u043E\u0440\u0438\u0435\u0432"_q : u"Repository Catalog"_q);
				const auto catCard = Exd::Md3::AddCard(weakList);
				for (const auto &pl : *loadedPlugins) {
					if (!needle.isEmpty()
						&& !pl.name.contains(needle, Qt::CaseInsensitive)
						&& !pl.description.contains(needle, Qt::CaseInsensitive)
						&& !pl.author.contains(needle, Qt::CaseInsensitive)) {
						continue;
					}
					const auto risk = pl.kpmSigned
						? (isRu ? u"KPM \u043F\u043E\u0434\u043F\u0438\u0441\u0430\u043D"_q : u"KPM Verified"_q)
						: RiskBadgeLabel(pl.riskLevel, pl.riskScore, isRu);
					const auto [badgeBg, badgeFg] = pl.kpmSigned
						? [&]() -> std::pair<QColor, QColor> {
							const auto cardBg = Exd::Md3::CurrentSurfaceTokens().surfaceContainerLow;
							const auto bg = QColor(0x1E, 0x8E, 0x3E, 42);
							const auto fg = QColor(0x1E, 0x8E, 0x3E);
							return { bg, Exd::Md3::EnsureWcagAaBody(fg, blendOver(bg, cardBg)) };
						}()
						: riskColors(pl.riskLevel);
					const auto compatTag = (pl.status == u"library"_q)
						? (isRu ? u"\u0411\u0438\u0431\u043B\u0438\u043E\u0442\u0435\u043A\u0430"_q : u"Library"_q)
						: (pl.status == u"android"_q)
						? u"Android"_q
						: (isRu ? u"\u0414\u043B\u044F \u041F\u041A"_q : u"Desktop"_q);
					auto sub = compatTag;
					if (!pl.version.isEmpty()) {
						sub += u"  |  v"_q + pl.version;
					}
					if (!pl.author.isEmpty()) {
						sub += u"  |  "_q + pl.author;
					}
					if (!pl.description.isEmpty()) {
						sub += u"  |  "_q + pl.description;
					}
					Exd::Md3::AddCardRow(
						catCard,
						pl.name,
						sub,
						[=] {
							const auto strong = weakController.get();
							if (!strong) {
								return;
							}
							strong->show(Box([=](not_null<Ui::GenericBox*> detBox) {
								detBox->setWidth(Exd::Md3::BoxWidth());
								detBox->setTitle(rpl::single(pl.name));
								detBox->addTopButton(st::boxTitleClose, [=] { detBox->closeBox(); });
								const auto detBody = detBox->verticalLayout();
								auto meta = QString();
								if (!pl.author.isEmpty()) {
									meta += pl.author;
								}
								if (!pl.version.isEmpty()) {
									meta += (meta.isEmpty() ? QString() : u" | "_q) + u"v"_q + pl.version;
								}
								Exd::Md3::AddHeroHeader(
									detBody,
									pl.name,
									meta,
									&st::exdIconOther,
									risk + u" "_q + QString::number(pl.riskScore) + u"/100"_q);
								if (!pl.description.isEmpty()) {
									const auto descCard = Exd::Md3::AddCard(detBody, 10);
									descCard->add(
										object_ptr<Ui::FlatLabel>(descCard, rpl::single(pl.description), st::boxLabel),
										style::margins(style::ConvertScale(14), style::ConvertScale(4), style::ConvertScale(14), style::ConvertScale(4)));
								}
								{
									const auto secCard = Exd::Md3::AddCard(detBody, 8);
									auto secText = QString();
									secText += (isRu ? u"\u0421\u043E\u0432\u043C\u0435\u0441\u0442\u0438\u043C\u043E\u0441\u0442\u044C: "_q : u"Compatibility: "_q) + compatTag;
									secText += u"\n"_q + (pl.kpmSigned
										? (isRu ? u"\u041F\u043E\u0434\u043F\u0438\u0441\u044C: \u043F\u043E\u0434\u0442\u0432\u0435\u0440\u0436\u0434\u0435\u043D\u0430 KPM (Ed25519)"_q : u"Signature: KPM Verified (Ed25519)"_q)
										: (isRu ? u"\u041F\u043E\u0434\u043F\u0438\u0441\u044C: \u0441\u0442\u043E\u0440\u043E\u043D\u043D\u0438\u0439 \u0440\u0435\u043F\u043E\u0437\u0438\u0442\u043E\u0440\u0438\u0439 (\u043F\u0440\u043E\u0432\u0435\u0440\u043A\u0430 PluginGuard \u043F\u0440\u0438 \u0443\u0441\u0442\u0430\u043D\u043E\u0432\u043A\u0435)"_q : u"Signature: Third-party repo (PluginGuard scan on install)"_q));
									if (!pl.sha256.isEmpty()) {
										secText += u"\nSHA-256: "_q + pl.sha256.left(16) + u"..."_q;
									}
									secCard->add(
										object_ptr<Ui::FlatLabel>(secCard, rpl::single(secText), st::boxDividerLabel),
										style::margins(style::ConvertScale(14), style::ConvertScale(4), style::ConvertScale(14), style::ConvertScale(4)));
								}
								detBox->addButton(rpl::single(isRu ? u"\u0423\u0441\u0442\u0430\u043D\u043E\u0432\u0438\u0442\u044C"_q : u"Install"_q), [=] {
									detBox->closeBox();
									if (const auto c = weakController.get()) {
										DownloadAndInstallPlugin(c, pl);
									}
								});
								detBox->addButton(tr::lng_cancel(), [=] { detBox->closeBox(); });
							}));
						},
						risk,
						badgeBg,
						badgeFg);
				}
			}

			// 2. Telegram Plugin Channels (MoltenPluginRepo defaults + custom)
			Exd::Md3::AddSectionLabel(
				weakList,
				isRu ? u"\u041A\u0430\u043D\u0430\u043B\u044B \u0441 \u043F\u043B\u0430\u0433\u0438\u043D\u0430\u043C\u0438"_q : u"Plugin Channels"_q);
			const auto chCard = Exd::Md3::AddCard(weakList);
			for (const auto &src : Sources()) {
				if (!src.enabled || src.isJsonRepo) {
					continue;
				}
				if (!needle.isEmpty()
					&& !src.title.contains(needle, Qt::CaseInsensitive)
					&& !src.username.contains(needle, Qt::CaseInsensitive)) {
					continue;
				}
				const auto title = src.title.isEmpty() ? src.id : src.title;
				const auto sub = src.username.isEmpty() ? QString() : (u"@"_q + src.username);
				Exd::Md3::AddCardRow(
					chCard,
					title,
					sub,
					[=] {
						if (!src.username.isEmpty()) {
							UrlClickHandler::Open(u"https://t.me/"_q + src.username);
						}
					},
					isRu ? u"\u041A\u0430\u043D\u0430\u043B"_q : u"Channel"_q);
			}
			weakList->resizeToWidth(weakBox->width());
		};

		searchField->changes(
		) | rpl::on_next([=] {
			if (weakBox && *rebuild) {
				(*rebuild)();
			}
		}, searchField->lifetime());

		(*rebuild)();
		FetchJsonCatalogs([=](std::vector<CatalogPlugin> plugins) {
			if (!weakBox) {
				return;
			}
			*loadedPlugins = std::move(plugins);
			if (*rebuild) {
				(*rebuild)();
			}
		});

		Ui::AddSkip(content, style::ConvertScale(8));
		box->addLeftButton(rpl::single(isRu ? u"\u0420\u0435\u043F\u043E\u0437\u0438\u0442\u043E\u0440\u0438\u0438"_q : u"Repositories"_q), [=] {
			if (const auto c = weakController.get()) {
				ShowReposBox(c);
			}
		});
		box->addButton(rpl::single(isRu ? u"\u041C\u0435\u043D\u0435\u0434\u0436\u0435\u0440 \u043F\u043B\u0430\u0433\u0438\u043D\u043E\u0432"_q : u"Plugin Manager"_q), [=] {
			box->closeBox();
			if (const auto c = weakController.get()) {
				Exd::Plugins::ShowPluginsWindow(c, false);
			}
		});
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace Exd::PluginStore
