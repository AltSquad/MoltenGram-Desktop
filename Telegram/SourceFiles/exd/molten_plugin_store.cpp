/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "exd/molten_plugin_store.h"

#include "base/weak_ptr.h"
#include "core/click_handler_types.h"
#include "exd/exd_md3.h"
#include "exd/exd_plugin_guard.h"
#include "exd/exd_plugin_trust.h"
#include "exd/exd_plugins.h"
#include "exd/exd_plugins_ui.h"
#include "lang/lang_keys.h"
#include "styles/style_boxes.h"
#include "styles/style_info.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"
#include "ui/abstract_button.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/scroll_area.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QHash>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QSet>
#include <QtCore/QStandardPaths>
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>
#include <QtGui/QClipboard>
#include <QtGui/QCursor>
#include <QtGui/QFontMetrics>
#include <QtGui/QGuiApplication>
#include <QtGui/QLinearGradient>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QTextOption>
#include <QtGui/QWheelEvent>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <initializer_list>
#include <memory>
#include <unordered_map>
#include <utility>

namespace Exd::PluginStore {
namespace {

constexpr auto kMaxRepoUrlLength = 2048;
constexpr auto kMaxRepoJsonBytes = 4 * 1024 * 1024;
constexpr auto kMaxPluginBytes = 25 * 1024 * 1024;
constexpr auto kDefaultPageSize = 24;
constexpr auto kMinPageSize = 1;
constexpr auto kMaxPageSize = 100;
constexpr auto kDesktopCompatVersion = "13.2.2";

struct DefaultChannelDef {
	const char *id;
	const char *username;
	const char *title;
};

constexpr DefaultChannelDef kDefaultChannels[] = {
	{ "2349438816", "mishabotov", "\xD0\xBC\xD0\xB8 \xD1\x85\xD0\xB0 \xD0\xB8\xD0\xBB \xD0\xBA\xD0\xBE\xD1\x82\xD0\xB8\xD0\xBA\xD0\xB8 \xD0\xB8 \xD0\xBF\xD0\xBB\xD0\xB0\xD0\xB3\xD0\xB8\xD0\xBD\xD1\x8B" },
	{ "3490813925", "anivPlugins", "aniv Plugins" },
	{ "2329949330", "ytilities", "Ytilities" },
	{ "2443058177", "PESSDES_Plugins", "PESSDES Plugins" },
	{ "2467705421", "CactusPlugins", "\xD0\x9A\xD0\xBE\xD0\xBB\xD1\x8E\xD1\x87\xD0\xB8\xD0\xB5 \xD0\xB4\xD0\xBE\xD0\xBF\xD0\xBE\xD0\xBB\xD0\xBD\xD0\xB5\xD0\xBD\xD0\xB8\xD1\x8F!" },
	{ "2475313399", "shikaatuxplugins", "\xD0\xA8\xD0\x98\xD0\xA8\xD0\x9A\xD0\x98\xD0\x9D\xD0\xAB \xD0\x97\xD0\x90\xD0\x9C\xD0\xAB\xD0\xA1\xD0\x9B\xD0\xAB" },
	{ "2521243181", "zwyPlugins", "zwyPlugins" },
	{ "2554450010", "TheDotted", "Dotted" },
	{ "2618027830", "bleizixPlugins", "bleizix's plugins" },
	{ "2672610568", "meeownnews", "\xD0\xBC\xD1\x8F\xD1\x83\xD0\xBD\xD1\x8C\xD1\x8E\xD1\x81. / \xD0\xBD\xD0\xBE\xD0\xB2\xD0\xBE\xD1\x81\xD1\x82\xD0\xB8 \xD0\xB8 \xD0\xBF\xD0\xBB\xD0\xB0\xD0\xB3\xD0\xB8\xD0\xBD\xD1\x8B" },
	{ "2782987927", "swagnonher", "SWAGA" },
	{ "2813564336", "RnPlugins", "RnDev" },
};

constexpr auto kDefaultVerifiedStoreUrl =
	"https://git.kangel.xyz/KangelPlugins/Plugins-Store/raw/branch/main/store.json";

constexpr auto kCommunityCatalogUrl =
	"https://raw.githubusercontent.com/AltSquad/MoltenGram/beta/TMessagesProj/src/main/assets/packit_plugins.json";

enum class StoreFilter : int {
	All = 0,
	Updates = 1,
	OpenSource = 2,
	Ui = 3,
	Tweaks = 4,
	Tools = 5,
	Media = 6,
	Chats = 7,
	Dev = 8,
	Channels = 9,
};

enum class SortMode : int {
	VerifiedFirst = 0,
	DateDesc = 1,
	DateAsc = 2,
	NameAsc = 3,
	NameDesc = 4,
	SizeDesc = 5,
};

struct InstalledPluginInfo {
	QString id;
	QString name;
	QString version;
	bool enabled = true;
};

struct StoreState {
	bool loaded = false;
	std::vector<RepoSource> customSources;
	QStringList disabledIds;
	QStringList removedIds;
	StoreConfig config;
	std::vector<CatalogPlugin> cachedCatalog;
};

[[nodiscard]] StoreState &State() {
	static auto state = StoreState();
	return state;
}

[[nodiscard]] bool IsRuLocale() {
	return Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
}

[[nodiscard]] QString Tr(bool isRu, const QString &en, const QString &ru) {
	return isRu ? ru : en;
}

[[nodiscard]] int Px(int value) {
	return style::ConvertScale(value);
}

[[nodiscard]] QString StoragePath() {
	return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
		+ u"/molten_plugin_store.json"_q;
}

[[nodiscard]] QString CachePath() {
	return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
		+ u"/molten_plugin_store_cache.json"_q;
}

[[nodiscard]] QStringList VerifiedStoreMirrors() {
	return {
		u"https://git.kangel.xyz/KangelPlugins/Plugins-Store/raw/branch/main/"_q,
		u"https://raw.githubusercontent.com/Kangel-Plugins/Plugins-Store/main/"_q,
		u"https://codeberg.org/Kangel/Plugins-Store/raw/branch/main/"_q,
		u"https://gitverse.ru/api/repos/bigfishtheory/Plugins-Store/raw/branch/main/"_q,
	};
}

[[nodiscard]] QStringList ExpandMirrorUrls(const QString &url) {
	QStringList list;
	for (const auto &base : VerifiedStoreMirrors()) {
		if (url.startsWith(base)) {
			const auto tail = url.mid(base.size());
			for (const auto &mirror : VerifiedStoreMirrors()) {
				list.push_back(mirror + tail);
			}
			return list;
		}
	}
	list.push_back(url);
	return list;
}

[[nodiscard]] QNetworkAccessManager *StoreNetManager() {
	static const auto manager = new QNetworkAccessManager(QCoreApplication::instance());
	return manager;
}

void FetchUrlWithMirrors(
		QStringList urls,
		int maxBytes,
		Fn<void(QByteArray data, QString error)> done) {
	if (urls.isEmpty()) {
		if (done) {
			done({}, u"No mirror reachable"_q);
		}
		return;
	}
	const auto url = urls.takeFirst();
	const auto parsed = QUrl(url);
	if (!parsed.isValid() || parsed.scheme().compare(u"https"_q, Qt::CaseInsensitive) != 0) {
		FetchUrlWithMirrors(std::move(urls), maxBytes, std::move(done));
		return;
	}
	QNetworkRequest req{ parsed };
	req.setHeader(QNetworkRequest::UserAgentHeader, u"MoltenGram-Desktop/1.0"_q);
	req.setTransferTimeout(15000);
	req.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	const auto reply = StoreNetManager()->get(req);
	QObject::connect(reply, &QNetworkReply::finished, reply, [
		reply,
		maxBytes,
		urls = std::move(urls),
		done = std::move(done)
	]() mutable {
		reply->deleteLater();
		const auto status = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		if (reply->error() == QNetworkReply::NoError
			&& (status == 0 || status == 200)) {
			const auto payload = reply->readAll();
			if (maxBytes > 0 && payload.size() > qsizetype(maxBytes)) {
				if (!urls.isEmpty()) {
					FetchUrlWithMirrors(std::move(urls), maxBytes, std::move(done));
				} else if (done) {
					done({}, u"Response exceeds size limit"_q);
				}
				return;
			}
			if (done) {
				done(payload, QString());
			}
		} else if (!urls.isEmpty()) {
			FetchUrlWithMirrors(std::move(urls), maxBytes, std::move(done));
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

[[nodiscard]] QString ResolveJsonRepoEntryUrl(
		const QString &repoUrl,
		const QString &entryPath) {
	if (!IsSafeEntryPath(entryPath)) {
		return {};
	}
	if (entryPath.startsWith(u"https://"_q, Qt::CaseInsensitive)) {
		return NormalizeJsonRepoUrl(entryPath);
	}
	const auto baseNorm = NormalizeJsonRepoUrl(repoUrl);
	if (baseNorm.isEmpty()) {
		return {};
	}
	const auto resolved = QUrl(baseNorm).resolved(QUrl(entryPath));
	return NormalizeJsonRepoUrl(resolved.toString(QUrl::FullyEncoded));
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
	root.insert(u"sort_mode"_q, st.config.sortMode);
	root.insert(u"hide_old_versions"_q, st.config.hideOldVersions);
	root.insert(u"show_closed_source"_q, st.config.showClosedSource);
	root.insert(u"deep_search"_q, st.config.deepSearch);
	root.insert(u"auto_update_plugins"_q, st.config.autoUpdateCheck);
	root.insert(u"page_size"_q, std::clamp(st.config.pageSize, kMinPageSize, kMaxPageSize));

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
	st.config.sortMode = std::clamp(
		root.value(u"sort_mode"_q).toInt(int(SortMode::VerifiedFirst)),
		int(SortMode::VerifiedFirst),
		int(SortMode::SizeDesc));
	st.config.hideOldVersions = root.value(u"hide_old_versions"_q).toBool(true);
	st.config.showClosedSource = root.value(u"show_closed_source"_q).toBool(false);
	st.config.deepSearch = root.value(u"deep_search"_q).toBool(true);
	st.config.autoUpdateCheck = root.value(u"auto_update_plugins"_q).toBool(true);
	st.config.pageSize = std::clamp(
		root.value(u"page_size"_q).toInt(kDefaultPageSize),
		kMinPageSize,
		kMaxPageSize);
	for (const auto &entry : root.value(u"custom_sources"_q).toArray()) {
		const auto obj = entry.toObject();
		const auto id = obj.value(u"id"_q).toString().trimmed();
		if (id.isEmpty()) {
			continue;
		}
		const auto isJson = obj.value(u"is_json"_q).toBool(false);
		if (isJson && !IsValidJsonRepoUrl(id)) {
			continue;
		}
		st.customSources.push_back({
			.id = id,
			.title = obj.value(u"title"_q).toString().trimmed(),
			.username = obj.value(u"username"_q).toString().trimmed(),
			.isJsonRepo = isJson,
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

[[nodiscard]] QString NormalizePluginId(const QString &raw) {
	static const QRegularExpression kExtRe(u"\\.(plugin|py|eaf|elyx)$"_q);
	static const QRegularExpression kVerSuffixRe(u"(?:_|-|\\s+)(?:v|rel|ver)?\\s*[0-9]+(?:\\.[0-9]+)*.*$"_q);
	static const QRegularExpression kStripRe(u"[^a-z0-9_]"_q);
	auto s = raw.trimmed().toLower();
	s.remove(kExtRe);
	s.remove(kVerSuffixRe);
	s.remove(kStripRe);
	return s;
}

[[nodiscard]] int CompareVersions(const QString &v1, const QString &v2) {
	static const QRegularExpression kSplitRe(u"[^0-9]+"_q);
	const auto split = [](const QString &v) {
		auto clean = v.trimmed();
		if (clean.startsWith('v', Qt::CaseInsensitive)) {
			clean.remove(0, 1);
		}
		QVector<qint64> parts;
		for (const auto &seg : clean.split(kSplitRe, Qt::SkipEmptyParts)) {
			parts.push_back(seg.toLongLong());
		}
		return parts;
	};
	const auto a = split(v1);
	const auto b = split(v2);
	const auto n = std::max(int(a.size()), int(b.size()));
	for (int i = 0; i < n; ++i) {
		const auto va = (i < int(a.size())) ? a[i] : qint64(0);
		const auto vb = (i < int(b.size())) ? b[i] : qint64(0);
		if (va != vb) {
			return (va < vb) ? -1 : 1;
		}
	}
	return 0;
}

[[nodiscard]] qint64 ParseSizeBytes(const QString &text) {
	const auto trimmed = text.trimmed().toLower();
	if (trimmed.isEmpty()) {
		return 0;
	}
	static const QRegularExpression kNumRe(u"([0-9]+(?:[.,][0-9]+)?)\\s*(kb|mb|gb|b|k|m)?"_q);
	const auto m = kNumRe.match(trimmed);
	if (!m.hasMatch()) {
		return 0;
	}
	auto numStr = m.captured(1);
	numStr.replace(',', '.');
	const auto value = numStr.toDouble();
	const auto unit = m.captured(2);
	if (unit == u"gb"_q) {
		return qint64(std::llround(value * 1024.0 * 1024.0 * 1024.0));
	}
	if (unit == u"mb"_q || unit == u"m"_q) {
		return qint64(std::llround(value * 1024.0 * 1024.0));
	}
	if (unit == u"kb"_q || unit == u"k"_q) {
		return qint64(std::llround(value * 1024.0));
	}
	return qint64(std::llround(value));
}

[[nodiscard]] QString NormalizeSearchText(const QString &s) {
	auto out = s.toLower();
	out.replace(QChar(0x0451), QChar(0x0435));
	return out;
}

[[nodiscard]] QString ToCompactSearch(const QString &s) {
	QString out;
	out.reserve(s.size());
	for (const auto ch : NormalizeSearchText(s)) {
		const auto u = ch.unicode();
		const auto isAsciiAlnum = (u >= 'a' && u <= 'z') || (u >= '0' && u <= '9');
		const auto isCyr = (u >= 0x0430 && u <= 0x044F);
		if (isAsciiAlnum || isCyr) {
			out.append(ch);
		}
	}
	return out;
}

[[nodiscard]] QStringList SplitWords(const QString &s) {
	QStringList words;
	QString cur;
	for (const auto ch : s) {
		const auto u = ch.unicode();
		const auto isWord = (u >= 'a' && u <= 'z')
			|| (u >= 'A' && u <= 'Z')
			|| (u >= '0' && u <= '9')
			|| (u >= 0x0410 && u <= 0x044F)
			|| u == 0x0401 || u == 0x0451;
		if (isWord) {
			cur.append(ch.toLower());
		} else if (!cur.isEmpty()) {
			words.push_back(std::move(cur));
			cur.clear();
		}
	}
	if (!cur.isEmpty()) {
		words.push_back(std::move(cur));
	}
	return words;
}

[[nodiscard]] bool IsStopWord(const QString &word) {
	static const QSet<QString> kStops = {
		u"a"_q, u"an"_q, u"the"_q, u"for"_q, u"and"_q, u"or"_q, u"in"_q,
		u"of"_q, u"to"_q, u"with"_q, u"on"_q, u"by"_q, u"is"_q, u"plugin"_q,
		u"\u0438"_q, u"\u0432"_q, u"\u043D\u0430"_q, u"\u0434\u043B\u044F"_q,
		u"\u043F\u043E"_q, u"\u0441"_q, u"\u043E\u0442"_q, u"\u043A"_q,
		u"\u0438\u043B\u0438"_q, u"\u043F\u043B\u0430\u0433\u0438\u043D"_q,
	};
	return kStops.contains(word);
}

[[nodiscard]] QString TransliterateToLatin(const QString &s) {
	QString out;
	out.reserve(s.size() * 2);
	for (const auto ch : NormalizeSearchText(s)) {
		switch (ch.unicode()) {
		case 0x0430: out.append('a'); break;
		case 0x0431: out.append('b'); break;
		case 0x0432: out.append('v'); break;
		case 0x0433: out.append('g'); break;
		case 0x0434: out.append('d'); break;
		case 0x0435: out.append('e'); break;
		case 0x0436: out.append(u"zh"_q); break;
		case 0x0437: out.append('z'); break;
		case 0x0438: out.append('i'); break;
		case 0x0439: out.append('y'); break;
		case 0x043A: out.append('k'); break;
		case 0x043B: out.append('l'); break;
		case 0x043C: out.append('m'); break;
		case 0x043D: out.append('n'); break;
		case 0x043E: out.append('o'); break;
		case 0x043F: out.append('p'); break;
		case 0x0440: out.append('r'); break;
		case 0x0441: out.append('s'); break;
		case 0x0442: out.append('t'); break;
		case 0x0443: out.append('u'); break;
		case 0x0444: out.append('f'); break;
		case 0x0445: out.append('h'); break;
		case 0x0446: out.append(u"ts"_q); break;
		case 0x0447: out.append(u"ch"_q); break;
		case 0x0448: out.append(u"sh"_q); break;
		case 0x0449: out.append(u"shch"_q); break;
		case 0x044A: break;
		case 0x044B: out.append('y'); break;
		case 0x044C: break;
		case 0x044D: out.append('e'); break;
		case 0x044E: out.append(u"yu"_q); break;
		case 0x044F: out.append(u"ya"_q); break;
		default: out.append(ch); break;
		}
	}
	return out;
}

[[nodiscard]] QString TransliterateToCyrillic(const QString &s) {
	auto lower = s.toLower();
	lower.replace(u"shch"_q, u"\u0449"_q);
	lower.replace(u"ch"_q, u"\u0447"_q);
	lower.replace(u"sh"_q, u"\u0448"_q);
	lower.replace(u"zh"_q, u"\u0436"_q);
	lower.replace(u"ts"_q, u"\u0446"_q);
	lower.replace(u"yu"_q, u"\u044E"_q);
	lower.replace(u"ya"_q, u"\u044F"_q);
	lower.replace(u"ph"_q, u"\u0444"_q);
	lower.replace(u"th"_q, u"\u0442"_q);
	QString out;
	out.reserve(lower.size());
	for (const auto ch : lower) {
		switch (ch.unicode()) {
		case 'a': out.append(QChar(0x0430)); break;
		case 'b': out.append(QChar(0x0431)); break;
		case 'c': out.append(QChar(0x043A)); break;
		case 'd': out.append(QChar(0x0434)); break;
		case 'e': out.append(QChar(0x0435)); break;
		case 'f': out.append(QChar(0x0444)); break;
		case 'g': out.append(QChar(0x0433)); break;
		case 'h': out.append(QChar(0x0445)); break;
		case 'i': out.append(QChar(0x0438)); break;
		case 'j': out.append(QChar(0x0436)); break;
		case 'k': out.append(QChar(0x043A)); break;
		case 'l': out.append(QChar(0x043B)); break;
		case 'm': out.append(QChar(0x043C)); break;
		case 'n': out.append(QChar(0x043D)); break;
		case 'o': out.append(QChar(0x043E)); break;
		case 'p': out.append(QChar(0x043F)); break;
		case 'q': out.append(QChar(0x043A)); break;
		case 'r': out.append(QChar(0x0440)); break;
		case 's': out.append(QChar(0x0441)); break;
		case 't': out.append(QChar(0x0442)); break;
		case 'u': out.append(QChar(0x0443)); break;
		case 'v':
		case 'w': out.append(QChar(0x0432)); break;
		case 'x': out.append(u"\u043A\u0441"_q); break;
		case 'y': out.append(QChar(0x0439)); break;
		case 'z': out.append(QChar(0x0437)); break;
		default: out.append(ch); break;
		}
	}
	return out;
}

[[nodiscard]] int LevenshteinDistance(const QString &s1, const QString &s2) {
	if (s1 == s2) {
		return 0;
	}
	const auto len1 = int(s1.size());
	const auto len2 = int(s2.size());
	if (len1 == 0) {
		return len2;
	}
	if (len2 == 0) {
		return len1;
	}
	std::vector<int> prev(size_t(len2 + 1));
	std::vector<int> curr(size_t(len2 + 1));
	for (int j = 0; j <= len2; ++j) {
		prev[size_t(j)] = j;
	}
	for (int i = 1; i <= len1; ++i) {
		curr[0] = i;
		const auto c1 = s1[i - 1];
		for (int j = 1; j <= len2; ++j) {
			const auto cost = (c1 == s2[j - 1]) ? 0 : 1;
			curr[size_t(j)] = std::min({
				curr[size_t(j - 1)] + 1,
				prev[size_t(j)] + 1,
				prev[size_t(j - 1)] + cost,
			});
		}
		prev = curr;
	}
	return prev[size_t(len2)];
}

[[nodiscard]] bool ContainsWordOrPrefix(
		const QStringList &words,
		const QString &token) {
	for (const auto &w : words) {
		if (w.startsWith(token)) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] bool MatchSingleToken(
		const QString &token,
		const QString &primaryText,
		const QString &titleCompact,
		const QStringList &titleWords,
		const QString &desc,
		const QStringList &descWords,
		const QString &channel,
		bool deepSearch) {
	if (token.isEmpty()) {
		return true;
	}
	if (primaryText.contains(token)) {
		return true;
	}
	if (token.startsWith('@') && channel.contains(token)) {
		return true;
	}
	if (deepSearch && !desc.isEmpty()) {
		if (token.size() >= 3 && desc.contains(token)) {
			return true;
		}
		if (ContainsWordOrPrefix(descWords, token)) {
			return true;
		}
	}
	const auto tokenCompact = ToCompactSearch(token);
	if (tokenCompact.size() >= 3 && titleCompact.contains(tokenCompact)) {
		return true;
	}
	if (tokenCompact.size() >= 3) {
		const auto compactLatin = ToCompactSearch(TransliterateToLatin(token));
		if (compactLatin.size() >= 3 && titleCompact.contains(compactLatin)) {
			return true;
		}
		const auto compactCyr = ToCompactSearch(TransliterateToCyrillic(token));
		if (compactCyr.size() >= 3 && titleCompact.contains(compactCyr)) {
			return true;
		}
	}
	if (token.size() >= 5) {
		for (const auto &word : titleWords) {
			if (word.size() < 4) {
				continue;
			}
			if (std::abs(int(word.size()) - int(token.size())) <= 1
				&& LevenshteinDistance(word, token) <= 1) {
				return true;
			}
		}
	}
	return false;
}

[[nodiscard]] bool MatchPluginFuzzy(
		const CatalogPlugin &p,
		const QString &query,
		bool deepSearch) {
	const auto rawQuery = NormalizeSearchText(query).trimmed();
	if (rawQuery.isEmpty()) {
		return true;
	}
	const auto name = NormalizeSearchText(p.name);
	const auto id = NormalizeSearchText(p.id);
	const auto normId = NormalizeSearchText(NormalizePluginId(p.id));
	const auto author = NormalizeSearchText(p.author);
	const auto channel = NormalizeSearchText(p.sourceChannel);
	const auto tags = NormalizeSearchText(p.categories.join(' '));
	const auto desc = deepSearch ? NormalizeSearchText(p.description) : QString();

	if (name.contains(rawQuery)
		|| id.contains(rawQuery)
		|| normId.contains(rawQuery)
		|| author.contains(rawQuery)
		|| tags.contains(rawQuery)) {
		return true;
	}
	if (rawQuery.startsWith('@') && channel.contains(rawQuery)) {
		return true;
	}
	const auto descWords = deepSearch ? SplitWords(desc) : QStringList();
	if (deepSearch && !desc.isEmpty()) {
		if (rawQuery.size() >= 3 && desc.contains(rawQuery)) {
			return true;
		}
		if (rawQuery.size() <= 2 && ContainsWordOrPrefix(descWords, rawQuery)) {
			return true;
		}
	}
	const auto compactQuery = ToCompactSearch(rawQuery);
	const auto titleCompact = ToCompactSearch(name + ' ' + id + ' ' + normId + ' ' + author);
	if (compactQuery.size() >= 3 && titleCompact.contains(compactQuery)) {
		return true;
	}
	const auto tokens = rawQuery.split(QRegularExpression(u"\\s+"_q), Qt::SkipEmptyParts);
	QStringList meaningful;
	for (const auto &t : tokens) {
		if (tokens.size() > 1 && IsStopWord(t)) {
			continue;
		}
		meaningful.push_back(t);
	}
	if (meaningful.isEmpty()) {
		meaningful = tokens;
	}
	const auto primaryText = name + ' ' + id + ' ' + normId + ' ' + author + ' ' + tags;
	const auto titleWords = SplitWords(name + ' ' + id + ' ' + normId + ' ' + author);
	for (const auto &tok : meaningful) {
		if (!MatchSingleToken(
				tok,
				primaryText,
				titleCompact,
				titleWords,
				desc,
				descWords,
				channel,
				deepSearch)) {
			return false;
		}
	}
	return true;
}

[[nodiscard]] int ComputeSearchScore(
		const CatalogPlugin &p,
		const QString &query,
		bool deepSearch) {
	const auto rawQuery = NormalizeSearchText(query).trimmed();
	if (rawQuery.isEmpty()) {
		return 0;
	}
	const auto compactQuery = ToCompactSearch(rawQuery);
	const auto latinQuery = ToCompactSearch(TransliterateToLatin(rawQuery));
	const auto name = NormalizeSearchText(p.name).trimmed();
	const auto id = NormalizeSearchText(p.id).trimmed();
	const auto normId = NormalizeSearchText(NormalizePluginId(p.id));
	const auto author = NormalizeSearchText(p.author).trimmed();
	const auto desc = deepSearch ? NormalizeSearchText(p.description) : QString();
	const auto compactName = ToCompactSearch(name);
	const auto compactId = ToCompactSearch(normId.isEmpty() ? id : normId);

	int score = 0;
	if (name == rawQuery || id == rawQuery || normId == rawQuery
		|| (compactQuery.size() >= 3 && (compactName == compactQuery || compactId == compactQuery))) {
		score += 2000;
	} else if (name.startsWith(rawQuery) || id.startsWith(rawQuery) || normId.startsWith(rawQuery)
		|| (compactQuery.size() >= 3 && (compactName.startsWith(compactQuery) || compactId.startsWith(compactQuery)))
		|| (latinQuery.size() >= 3 && (compactName.startsWith(latinQuery) || compactId.startsWith(latinQuery)))) {
		score += 1200;
	} else if (name.contains(rawQuery) || id.contains(rawQuery) || normId.contains(rawQuery)
		|| (compactQuery.size() >= 3 && (compactName.contains(compactQuery) || compactId.contains(compactQuery)))
		|| (latinQuery.size() >= 3 && (compactName.contains(latinQuery) || compactId.contains(latinQuery)))) {
		score += 750;
	}

	if (!author.isEmpty() && (author == rawQuery || author == (u"@"_q + rawQuery))) {
		score += 450;
	} else if (!author.isEmpty() && author.contains(rawQuery)) {
		score += 260;
	}

	for (const auto &t : p.categories) {
		const auto tl = NormalizeSearchText(t);
		if (tl == rawQuery) {
			score += 220;
			break;
		} else if (tl.contains(rawQuery)) {
			score += 130;
			break;
		}
	}

	const auto descWords = deepSearch ? SplitWords(desc) : QStringList();
	if (deepSearch && !desc.isEmpty()) {
		if (ContainsWordOrPrefix(descWords, rawQuery)) {
			score += 120;
		} else if (desc.contains(rawQuery)) {
			score += 70;
		}
	}

	const auto nameWords = SplitWords(name + ' ' + id);
	const auto tokens = rawQuery.split(QRegularExpression(u"\\s+"_q), Qt::SkipEmptyParts);
	for (const auto &tok : tokens) {
		if (tokens.size() > 1 && IsStopWord(tok)) {
			continue;
		}
		const auto tokCompact = ToCompactSearch(tok);
		const auto tokLatin = ToCompactSearch(TransliterateToLatin(tok));
		bool matchedTitle = false;
		for (const auto &w : nameWords) {
			if (w == tok || (tokLatin.size() >= 3 && w == tokLatin)) {
				score += 200;
				matchedTitle = true;
				break;
			} else if (w.startsWith(tok) || (tokLatin.size() >= 3 && w.startsWith(tokLatin))) {
				score += 140;
				matchedTitle = true;
				break;
			}
		}
		if (!matchedTitle && tokCompact.size() >= 3
			&& (compactName.contains(tokCompact) || compactId.contains(tokCompact)
				|| (tokLatin.size() >= 3 && (compactName.contains(tokLatin) || compactId.contains(tokLatin))))) {
			score += 90;
		}
		if (!author.isEmpty() && author.contains(tok)) {
			score += 50;
		}
		if (deepSearch && ContainsWordOrPrefix(descWords, tok)) {
			score += 30;
		} else if (deepSearch && !desc.isEmpty() && tok.size() >= 3 && desc.contains(tok)) {
			score += 10;
		}
	}
	return score;
}

[[nodiscard]] std::vector<InstalledPluginInfo> LoadInstalledPlugins() {
	std::vector<InstalledPluginInfo> out;
	const auto arr = Exd::Plugins::Call(u"list"_q).toArray();
	for (const auto &val : arr) {
		if (!val.isObject()) {
			continue;
		}
		const auto obj = val.toObject();
		const auto id = obj.value(u"id"_q).toString().trimmed();
		if (id.isEmpty()) {
			continue;
		}
		out.push_back({
			.id = id,
			.name = obj.value(u"name"_q).toString().trimmed(),
			.version = obj.value(u"version"_q).toString().trimmed(),
			.enabled = obj.value(u"enabled"_q).toBool(true),
		});
	}
	return out;
}

[[nodiscard]] const InstalledPluginInfo *FindInstalled(
		const std::vector<InstalledPluginInfo> &installed,
		const CatalogPlugin &plugin) {
	const auto norm = NormalizePluginId(plugin.id);
	const auto lowerName = plugin.name.trimmed().toLower();
	for (const auto &inst : installed) {
		if (inst.id.compare(plugin.id, Qt::CaseInsensitive) == 0
			|| inst.id.compare(plugin.id + u"_exd"_q, Qt::CaseInsensitive) == 0) {
			return &inst;
		}
		if (!norm.isEmpty() && NormalizePluginId(inst.id) == norm) {
			return &inst;
		}
		if (!lowerName.isEmpty() && inst.name.trimmed().toLower() == lowerName) {
			return &inst;
		}
	}
	return nullptr;
}

[[nodiscard]] bool HasPluginUpdate(
		const CatalogPlugin &plugin,
		const InstalledPluginInfo *inst) {
	if (!inst || plugin.version.isEmpty() || inst->version.isEmpty()) {
		return false;
	}
	return CompareVersions(plugin.version, inst->version) > 0;
}

[[nodiscard]] int CountUpdatesIn(
		const std::vector<CatalogPlugin> &plugins,
		const std::vector<InstalledPluginInfo> &installed) {
	int count = 0;
	for (const auto &pl : plugins) {
		if (HasPluginUpdate(pl, FindInstalled(installed, pl))) {
			++count;
		}
	}
	return count;
}

void CategorizePlugin(CatalogPlugin &item) {
	const auto hasAny = [&](const QString &hay, std::initializer_list<const char*> keys) {
		for (const auto *k : keys) {
			if (hay.contains(QLatin1String(k), Qt::CaseInsensitive)) {
				return true;
			}
		}
		return false;
	};
	const auto addTag = [&](const QString &t) {
		if (!item.categories.contains(t, Qt::CaseInsensitive)) {
			item.categories.push_back(t);
		}
	};

	const auto combined = (item.name + u" "_q + item.description + u" "_q + item.status + u" "_q + item.categories.join(' ')).toLower();
	if (hasAny(combined, { "ui", "theme", "interface", "icon", "appearance", "folder", "drawer", "material", "glass", "blur", "color", "accent", "font", "customization" })) {
		addTag(u"UI"_q);
	}
	if (hasAny(combined, { "tweak", "custom", "hide", "disable", "bypass", "anti", "ghost", "spoof", "badge", "forward", "fun" })) {
		addTag(u"Tweaks"_q);
	}
	if (hasAny(combined, { "media", "music", "audio", "video", "voice", "player", "lyrics", "spotify", "youtube", "sticker", "emoji", "photo", "camera", "download" })) {
		addTag(u"Media"_q);
	}
	if (hasAny(combined, { "chat", "message", "translate", "reply", "typing", "filter", "spam", "delete", "read", "reaction", "quote", "search" })) {
		addTag(u"Chats"_q);
	}
	if (hasAny(combined, { "dev", "debug", "log", "inspect", "api", "hook", "dex", "python", "eval", "console", "library", "lib" })
		|| item.status == u"library"_q) {
		addTag(u"Dev"_q);
	}
	if (item.categories.isEmpty() || hasAny(combined, { "tool", "utility", "utilities", "helper", "backup", "export", "calc", "qr", "hash", "informational" })) {
		addTag(u"Tools"_q);
	}

	if (item.category.isEmpty()) {
		for (const auto &pref : { u"UI"_q, u"Media"_q, u"Chats"_q, u"Tweaks"_q, u"Dev"_q, u"Tools"_q }) {
			if (item.categories.contains(pref, Qt::CaseInsensitive)) {
				item.category = pref;
				break;
			}
		}
		if (item.category.isEmpty()) {
			item.category = u"Tools"_q;
		}
	}
}

[[nodiscard]] bool MatchesFilter(
		const CatalogPlugin &item,
		StoreFilter filter,
		const std::vector<InstalledPluginInfo> &installed) {
	if (filter == StoreFilter::All) {
		return true;
	}
	if (filter == StoreFilter::Updates) {
		return HasPluginUpdate(item, FindInstalled(installed, item));
	}
	if (filter == StoreFilter::OpenSource) {
		return item.openSource;
	}
	const auto hasTag = [&](std::initializer_list<const char*> targets) {
		for (const auto &c : item.categories) {
			for (const auto *t : targets) {
				if (c.compare(QLatin1String(t), Qt::CaseInsensitive) == 0) {
					return true;
				}
			}
		}
		return false;
	};
	switch (filter) {
	case StoreFilter::Ui:
		return hasTag({ "UI", "Interface", "Customization", "Appearance" });
	case StoreFilter::Tweaks:
		return hasTag({ "Tweaks", "Customization", "Tweak", "Fun" });
	case StoreFilter::Tools:
		return hasTag({ "Tools", "Utility", "Utilities", "Library", "Informational" });
	case StoreFilter::Media:
		return hasTag({ "Media", "Player", "Audio", "Music" });
	case StoreFilter::Chats:
		return hasTag({ "Chats", "Messages", "Chat", "Translate" });
	case StoreFilter::Dev:
		return hasTag({ "Dev", "DevTools", "Debug", "Dex", "Library" });
	default:
		return true;
	}
}

// M3Tone pastel pairs (L=0.82 bg / L=0.32 fg in light mode; readable tinted dark pair in dark mode)
[[nodiscard]] std::pair<QColor, QColor> CategoryToneColors(const QString &category, bool dark) {
	QColor seed;
	const auto c = category.toLower();
	if (c == u"ui"_q) {
		seed = Exd::Md3::CurrentSurfaceTokens().primary;
	} else if (c == u"tweaks"_q) {
		seed = QColor(0x7C, 0x4D, 0xFF);
	} else if (c == u"media"_q) {
		seed = QColor(0xE5, 0x39, 0x35);
	} else if (c == u"chats"_q) {
		seed = QColor(0x1E, 0x8E, 0x3E);
	} else if (c == u"dev"_q) {
		seed = QColor(0xE3, 0x74, 0x00);
	} else {
		seed = QColor(0x00, 0x89, 0x7B);
	}
	if (!dark) {
		return {
			Exd::Md3::M3TonalBackground(seed, seed),
			Exd::Md3::M3TonalForeground(seed, seed),
		};
	}
	auto bg = seed;
	bg.setAlpha(46);
	const auto tokens = Exd::Md3::CurrentSurfaceTokens();
	const auto fg = Exd::Md3::EnsureWcagAaBody(
		Exd::Md3::M3TonalBackground(seed, seed),
		tokens.surfaceContainerHigh);
	return { bg, fg };
}

[[nodiscard]] std::pair<QColor, QColor> ChannelToneColors(const QString &key, bool dark) {
	static constexpr QRgb kSeeds[] = {
		0x2B7DE9, 0x7C4DFF, 0x00897B, 0xE53935,
		0x1E8E3E, 0xE37400, 0x00838F, 0x8E24AA,
	};
	const auto idx = size_t(qHash(key)) % (sizeof(kSeeds) / sizeof(kSeeds[0]));
	const auto seed = QColor::fromRgb(kSeeds[idx]);
	if (!dark) {
		return {
			Exd::Md3::M3TonalBackground(seed, seed),
			Exd::Md3::M3TonalForeground(seed, seed),
		};
	}
	auto bg = seed;
	bg.setAlpha(52);
	const auto tokens = Exd::Md3::CurrentSurfaceTokens();
	return {
		bg,
		Exd::Md3::EnsureWcagAaBody(
			Exd::Md3::M3TonalBackground(seed, seed),
			tokens.surfaceContainerLow),
	};
}

[[nodiscard]] QColor ThemeStatusColor(QColor seed, const QColor &bg) {
	const auto tokens = Exd::Md3::CurrentSurfaceTokens();
	const auto dark = (Exd::Md3::RelativeLuminance(tokens.surface) < 0.18);
	const auto mix = dark ? 0.12 : 0.08;
	auto harmonized = QColor(
		int(std::lround(seed.red() * (1.0 - mix) + tokens.primary.red() * mix)),
		int(std::lround(seed.green() * (1.0 - mix) + tokens.primary.green() * mix)),
		int(std::lround(seed.blue() * (1.0 - mix) + tokens.primary.blue() * mix)));
	return Exd::Md3::EnsureWcagAaBody(harmonized, bg);
}

[[nodiscard]] bool IsSupportedIconRef(const QString &icon) {
	const auto trimmed = icon.trimmed();
	if (trimmed.isEmpty()) {
		return false;
	}
	if (trimmed.startsWith(u"http://"_q, Qt::CaseInsensitive)
		|| trimmed.startsWith(u"https://"_q, Qt::CaseInsensitive)) {
		return false;
	}
	return true;
}

void PaintCategorySquircle(
		QPainter &p,
		const QRectF &rect,
		const QString &category,
		bool installed,
		bool hasUpdate,
		bool verifiedSigned,
		bool hasCustomIcon) {
	const auto tokens = Exd::Md3::CurrentSurfaceTokens();
	const auto dark = (Exd::Md3::RelativeLuminance(tokens.surface) < 0.18);
	const auto [toneBg, toneFg] = CategoryToneColors(category, dark);
	const auto radius = rect.width() * 0.27;
	const auto path = Exd::Md3::SquirclePath(rect, radius, 0.65);

	p.save();
	p.setRenderHint(QPainter::Antialiasing, true);

	if (!hasCustomIcon) {
		if (dark) {
			p.fillPath(path, tokens.surfaceContainerHigh);
		}
		p.fillPath(path, toneBg);

		const auto cx = rect.center().x();
		const auto cy = rect.center().y();
		const auto s = rect.width() * 0.21;
		const auto cat = category.toLower();

		QPen iconPen(toneFg, std::max(1.7, rect.width() * 0.036), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
		p.setPen(iconPen);
		p.setBrush(Qt::NoBrush);

		if (cat == u"ui"_q) {
			p.drawRoundedRect(QRectF(cx - s, cy - s * 0.82, s * 1.32, s * 1.08), 3.0, 3.0);
			p.drawRoundedRect(QRectF(cx - s * 0.32, cy - s * 0.24, s * 1.32, s * 1.08), 3.0, 3.0);
		} else if (cat == u"tweaks"_q) {
			p.drawLine(QPointF(cx - s, cy - s * 0.44), QPointF(cx + s, cy - s * 0.44));
			p.drawLine(QPointF(cx - s, cy + s * 0.44), QPointF(cx + s, cy + s * 0.44));
			p.setBrush(toneFg);
			p.drawEllipse(QPointF(cx - s * 0.3, cy - s * 0.44), s * 0.24, s * 0.24);
			p.drawEllipse(QPointF(cx + s * 0.34, cy + s * 0.44), s * 0.24, s * 0.24);
		} else if (cat == u"media"_q) {
			QPainterPath tri;
			tri.moveTo(cx - s * 0.35, cy - s * 0.6);
			tri.lineTo(cx + s * 0.65, cy);
			tri.lineTo(cx - s * 0.35, cy + s * 0.6);
			tri.closeSubpath();
			p.setBrush(toneFg);
			p.drawPath(tri);
		} else if (cat == u"chats"_q) {
			QPainterPath bubble;
			bubble.addRoundedRect(QRectF(cx - s, cy - s * 0.78, s * 2.0, s * 1.32), s * 0.45, s * 0.45);
			p.drawPath(bubble);
			p.drawLine(QPointF(cx - s * 0.45, cy + s * 0.54), QPointF(cx - s * 0.75, cy + s * 0.92));
		} else if (cat == u"dev"_q) {
			p.drawLine(QPointF(cx - s * 0.55, cy - s * 0.45), QPointF(cx - s * 1.0, cy));
			p.drawLine(QPointF(cx - s * 1.0, cy), QPointF(cx - s * 0.55, cy + s * 0.45));
			p.drawLine(QPointF(cx + s * 0.55, cy - s * 0.45), QPointF(cx + s * 1.0, cy));
			p.drawLine(QPointF(cx + s * 1.0, cy), QPointF(cx + s * 0.55, cy + s * 0.45));
			p.drawLine(QPointF(cx + s * 0.18, cy - s * 0.65), QPointF(cx - s * 0.18, cy + s * 0.65));
		} else {
			const auto b = s * 0.78;
			const auto g = s * 0.22;
			p.drawRoundedRect(QRectF(cx - b - g * 0.5, cy - b - g * 0.5, b, b), 2.5, 2.5);
			p.drawRoundedRect(QRectF(cx + g * 0.5, cy - b - g * 0.5, b, b), 2.5, 2.5);
			p.drawRoundedRect(QRectF(cx - b - g * 0.5, cy + g * 0.5, b, b), 2.5, 2.5);
			p.setBrush(toneFg);
			p.drawRoundedRect(QRectF(cx + g * 0.5, cy + g * 0.5, b, b), 2.5, 2.5);
		}
	}

	const auto okBg = ThemeStatusColor(
		dark ? QColor(0x2E, 0x7D, 0x32) : QColor(0x1E, 0x8E, 0x3E),
		tokens.surface);
	if (installed || hasUpdate) {
		const auto badgeR = std::max(7.0, rect.width() * 0.145);
		const auto bx = rect.right() - badgeR * 0.72;
		const auto by = rect.bottom() - badgeR * 0.72;
		const auto badgeBg = hasUpdate ? tokens.primary : okBg;
		const auto badgeFg = hasUpdate ? tokens.onPrimary : QColor(0xFF, 0xFF, 0xFF);
		p.setPen(QPen(tokens.surface, style::ConvertScaleExact(2.0)));
		p.setBrush(badgeBg);
		p.drawEllipse(QPointF(bx, by), badgeR, badgeR);

		p.setPen(QPen(badgeFg, style::ConvertScaleExact(1.6), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		if (hasUpdate) {
			p.drawLine(QPointF(bx, by + badgeR * 0.42), QPointF(bx, by - badgeR * 0.42));
			p.drawLine(QPointF(bx - badgeR * 0.35, by - badgeR * 0.08), QPointF(bx, by - badgeR * 0.42));
			p.drawLine(QPointF(bx + badgeR * 0.35, by - badgeR * 0.08), QPointF(bx, by - badgeR * 0.42));
		} else {
			p.drawLine(QPointF(bx - badgeR * 0.38, by + badgeR * 0.04), QPointF(bx - badgeR * 0.1, by + badgeR * 0.34));
			p.drawLine(QPointF(bx - badgeR * 0.1, by + badgeR * 0.34), QPointF(bx + badgeR * 0.42, by - badgeR * 0.28));
		}
	} else if (verifiedSigned) {
		const auto dotR = std::max(4.5, rect.width() * 0.085);
		const auto dx = rect.right() - dotR * 1.3;
		const auto dy = rect.top() + dotR * 1.3;
		p.setPen(QPen(tokens.surface, style::ConvertScaleExact(1.5)));
		p.setBrush(okBg);
		p.drawEllipse(QPointF(dx, dy), dotR, dotR);
	}
	p.restore();
}

[[nodiscard]] QString RiskCompactLabel(const CatalogPlugin &pl, bool isRu) {
	if (pl.verifiedSigned) {
		return Tr(isRu, u"Verified"_q, u"\u041F\u0440\u043E\u0432\u0435\u0440\u0435\u043D"_q);
	}
	const auto upper = pl.riskLevel.toUpper();
	if (upper == u"CRITICAL"_q || pl.riskScore < 35) {
		return Tr(isRu, u"Critical"_q, u"\u041A\u0440\u0438\u0442. \u0440\u0438\u0441\u043A"_q);
	}
	if (upper == u"HIGH"_q || pl.riskScore < 55) {
		return Tr(isRu, u"High risk"_q, u"\u0412\u044B\u0441. \u0440\u0438\u0441\u043A"_q);
	}
	if (upper == u"MEDIUM"_q || pl.riskScore < 75) {
		return Tr(isRu, u"Medium"_q, u"\u0421\u0440\u0435\u0434. \u0440\u0438\u0441\u043A"_q);
	}
	return Tr(isRu, u"Safe"_q, u"\u0411\u0435\u0437\u043E\u043F\u0430\u0441\u043D\u043E"_q);
}

[[nodiscard]] std::pair<QColor, QColor> RiskPillColors(const CatalogPlugin &pl) {
	const auto tokens = Exd::Md3::CurrentSurfaceTokens();
	const auto dark = (Exd::Md3::RelativeLuminance(tokens.surfaceContainerLow) < 0.18);
	const auto l = pl.riskLevel.trimmed().toLower();
	auto bg = dark ? QColor(0x81, 0xC9, 0x95, 42) : QColor(0x1E, 0x8E, 0x3E, 34);
	auto fgSeed = dark ? QColor(0x81, 0xC9, 0x95) : QColor(0x1E, 0x8E, 0x3E);
	if (!pl.verifiedSigned) {
		if (l == u"critical"_q || l == u"high"_q || pl.riskScore < 55) {
			bg = dark ? QColor(0xF2, 0x8B, 0x82, 42) : QColor(0xB3, 0x26, 0x1E, 38);
			fgSeed = dark ? QColor(0xF2, 0x8B, 0x82) : QColor(0xD9, 0x30, 0x25);
		} else if (l == u"medium"_q || pl.riskScore < 75) {
			bg = dark ? QColor(0xFD, 0xD6, 0x63, 42) : QColor(0xF2, 0x99, 0x00, 38);
			fgSeed = dark ? QColor(0xFD, 0xD6, 0x63) : QColor(0xE3, 0x74, 0x00);
		}
	}
	const auto a = bg.alphaF();
	const auto base = tokens.surfaceContainerLow;
	const auto blended = QColor(
		int(std::lround(bg.red() * a + base.red() * (1.0 - a))),
		int(std::lround(bg.green() * a + base.green() * (1.0 - a))),
		int(std::lround(bg.blue() * a + base.blue() * (1.0 - a))));
	return { bg, ThemeStatusColor(fgSeed, blended) };
}

[[nodiscard]] bool ContainsVersion(
		const std::vector<CatalogPlugin> &list,
		const CatalogPlugin &item) {
	for (const auto &p : list) {
		if (!p.version.isEmpty() && p.version.compare(item.version, Qt::CaseInsensitive) == 0
			&& p.downloadUrl == item.downloadUrl) {
			return true;
		}
		if (!p.sha256.isEmpty() && p.sha256 == item.sha256) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] bool IsNewerCandidate(
		const CatalogPlugin &candidate,
		const CatalogPlugin &existing) {
	if (!candidate.version.isEmpty() && !existing.version.isEmpty()) {
		const auto cmp = CompareVersions(candidate.version, existing.version);
		if (cmp > 0) return true;
		if (cmp < 0) return false;
	}
	if (candidate.publishedAt > 0 && existing.publishedAt > 0 && candidate.publishedAt != existing.publishedAt) {
		return candidate.publishedAt > existing.publishedAt;
	}
	if (!existing.verifiedSigned && candidate.verifiedSigned) {
		return true;
	}
	if (existing.downloadUrl.isEmpty() && !candidate.downloadUrl.isEmpty()) {
		return true;
	}
	return false;
}

[[nodiscard]] std::vector<CatalogPlugin> ParseCatalogJson(
		const QByteArray &data,
		const RepoSource &source) {
	std::vector<CatalogPlugin> out;
	if (data.isEmpty() || data.size() > kMaxRepoJsonBytes) {
		return out;
	}
	const auto doc = QJsonDocument::fromJson(data);
	const auto langPrefix = Lang::LanguageIdOrDefault(Lang::Id()).left(2).toLower();
	QJsonArray arr;
	bool isDictFormat = false;
	if (doc.isArray()) {
		arr = doc.array();
	} else if (doc.isObject()) {
		const auto root = doc.object();
		if (root.value(u"plugins"_q).isArray()) {
			arr = root.value(u"plugins"_q).toArray();
		} else if (root.value(u"items"_q).isArray()) {
			arr = root.value(u"items"_q).toArray();
		} else {
			isDictFormat = true;
			Exd::PluginTrust::KpmRemember(data);
			for (auto it = root.begin(); it != root.end(); ++it) {
				if (!it.value().isObject()) {
					continue;
				}
				const auto obj = it.value().toObject();
				const auto url = ResolveJsonRepoEntryUrl(source.id, obj.value(u"url"_q).toString());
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
				item.changelog = obj.value(u"changelog"_q).toString().trimmed();
				item.icon = obj.value(u"icon"_q).toString().trimmed();
				item.downloadUrl = url;
				item.repoId = source.id;
				item.repoTitle = source.title.isEmpty() ? source.id : source.title;
				item.sha256 = NormalizeSha256(obj.value(u"hash"_q).toString());
				item.signature = obj.value(u"signature"_q).toString().trimmed();
				item.minVersion = obj.value(u"min_version"_q).toString().trimmed();
				for (const auto &v : obj.value(u"dependencies"_q).toArray()) {
					const auto dep = v.toString().trimmed();
					if (!dep.isEmpty()) item.dependencies.push_back(dep);
				}
				for (const auto &v : obj.value(u"requirements"_q).toArray()) {
					const auto req = v.toString().trimmed();
					if (!req.isEmpty()) item.requirements.push_back(req);
				}
				item.verifiedSigned = !item.sha256.isEmpty()
					&& !item.signature.isEmpty()
					&& Exd::PluginTrust::KpmValid(item.id, item.version, item.sha256, item.signature);
				item.status = obj.value(u"status"_q).toString(u"plugin"_q).trimmed().toLower();
				item.openSource = true;
				item.riskLevel = item.verifiedSigned ? u"SAFE"_q : u"LOW"_q;
				item.riskScore = item.verifiedSigned ? 100 : 85;
				const auto legacyObj = obj.value(u"legacy_version"_q).toObject();
				for (auto lv = legacyObj.begin(); lv != legacyObj.end(); ++lv) {
					const auto le = lv.value().toObject();
					const auto lUrl = ResolveJsonRepoEntryUrl(source.id, le.value(u"url"_q).toString());
					if (lUrl.isEmpty()) {
						continue;
					}
					CatalogPlugin old = item;
					old.version = lv.key();
					old.downloadUrl = lUrl;
					old.sha256 = NormalizeSha256(le.value(u"hash"_q).toString());
					old.signature = le.value(u"signature"_q).toString().trimmed();
					old.verifiedSigned = !old.sha256.isEmpty()
						&& !old.signature.isEmpty()
						&& Exd::PluginTrust::KpmValid(old.id, old.version, old.sha256, old.signature);
					old.versions.clear();
					item.versions.push_back(std::move(old));
				}
				std::sort(item.versions.begin(), item.versions.end(), [](const CatalogPlugin &a, const CatalogPlugin &b) {
					return CompareVersions(a.version, b.version) > 0;
				});
				CategorizePlugin(item);
				out.push_back(std::move(item));
			}
		}
	}
	if (!isDictFormat) {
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
			item.sourceChannel = obj.value(u"source_channel"_q).toString(item.author).trimmed();
			const auto locDesc = obj.value(u"description_"_q + langPrefix).toString().trimmed();
			item.description = locDesc.isEmpty()
				? obj.value(u"description"_q).toString().trimmed()
				: locDesc;
			item.changelog = obj.value(u"changelog"_q).toString().trimmed();
			item.icon = obj.value(u"icon"_q).toString().trimmed();
			auto dl = obj.value(u"download_url"_q).toString().trimmed();
			if (dl.isEmpty()) dl = obj.value(u"url"_q).toString().trimmed();
			if (dl.isEmpty()) dl = obj.value(u"path"_q).toString().trimmed();
			if (!dl.isEmpty()) {
				item.downloadUrl = IsSafeEntryPath(dl)
					? ResolveJsonRepoEntryUrl(source.id, dl)
					: QString();
			}
			item.channelPost = obj.value(u"channel_post"_q).toString().trimmed();
			if (item.channelPost.isEmpty()) {
				const auto link = obj.value(u"link"_q).toString().trimmed();
				if (IsTelegramRepoUrl(link)) {
					item.channelPost = link;
				}
			}
			item.format = obj.value(u"format"_q).toString(u".plugin"_q).trimmed();
			item.size = obj.value(u"size"_q).toString().trimmed();
			item.sizeBytes = obj.value(u"size_bytes"_q).toInteger(0);
			if (item.sizeBytes <= 0 && !item.size.isEmpty()) {
				item.sizeBytes = ParseSizeBytes(item.size);
			}
			item.repoId = source.id;
			item.repoTitle = obj.value(u"repo_title"_q).toString(
				source.title.isEmpty() ? source.id : source.title).trimmed();
			item.sha256 = NormalizeSha256(
				obj.value(u"sha256"_q).toString(obj.value(u"hash"_q).toString()));
			item.signature = obj.value(u"signature"_q).toString().trimmed();
			item.minVersion = obj.value(u"min_version"_q).toString().trimmed();
			for (const auto &v : obj.value(u"dependencies"_q).toArray()) {
				const auto dep = v.toString().trimmed();
				if (!dep.isEmpty()) item.dependencies.push_back(dep);
			}
			for (const auto &v : obj.value(u"requirements"_q).toArray()) {
				const auto req = v.toString().trimmed();
				if (!req.isEmpty()) item.requirements.push_back(req);
			}
			item.verifiedSigned = !item.sha256.isEmpty()
				&& !item.signature.isEmpty()
				&& Exd::PluginTrust::KpmValid(item.id, item.version, item.sha256, item.signature);
			item.status = obj.value(u"status"_q).toString(u"plugin"_q).trimmed().toLower();
			item.openSource = obj.value(u"is_open_source"_q).toBool(
				!item.format.endsWith(u".eaf"_q, Qt::CaseInsensitive)
				&& !item.format.endsWith(u".elyx"_q, Qt::CaseInsensitive));
			item.riskLevel = obj.value(u"risk_level"_q).toString(
				item.verifiedSigned ? u"SAFE"_q : u"LOW"_q).toUpper();
			item.riskScore = obj.value(u"risk_score"_q).toInt(item.verifiedSigned ? 100 : 85);
			item.publishedAt = obj.value(u"published_at"_q).toInteger(0);
			const auto addArrayTags = [&](const QJsonArray &a) {
				for (const auto &cat : a) {
					const auto c = cat.toString().trimmed();
					if (!c.isEmpty() && !item.categories.contains(c, Qt::CaseInsensitive)) {
						item.categories.push_back(c);
					}
				}
			};
			addArrayTags(obj.value(u"categories"_q).toArray());
			addArrayTags(obj.value(u"tags"_q).toArray());
			CategorizePlugin(item);
			out.push_back(std::move(item));
		}
	}
	return out;
}

[[nodiscard]] std::vector<CatalogPlugin> MergeCatalogPlugins(
		std::vector<CatalogPlugin> incoming,
		bool hideOldVersions) {
	std::vector<CatalogPlugin> merged;
	std::unordered_map<std::string, size_t> indexByKey;
	for (auto &pl : incoming) {
		auto keyStr = hideOldVersions
			? NormalizePluginId(pl.id)
			: pl.id.trimmed().toLower();
		if (keyStr.isEmpty()) {
			keyStr = NormalizePluginId(pl.name);
		}
		if (!hideOldVersions && !pl.version.isEmpty()) {
			keyStr += u"@"_q + pl.version.toLower();
		}
		const auto key = keyStr.toStdString();
		const auto it = indexByKey.find(key);
		if (it == indexByKey.end()) {
			indexByKey.emplace(key, merged.size());
			merged.push_back(std::move(pl));
			continue;
		}
		auto &dst = merged[it->second];
		if (IsNewerCandidate(pl, dst)) {
			auto oldCopy = dst;
			oldCopy.versions.clear();
			auto newVersions = pl.versions;
			if (!ContainsVersion(newVersions, oldCopy)) {
				newVersions.push_back(std::move(oldCopy));
			}
			for (const auto &ov : dst.versions) {
				if (!ContainsVersion(newVersions, ov)) {
					newVersions.push_back(ov);
				}
			}
			if (pl.channelPost.isEmpty()) pl.channelPost = dst.channelPost;
			if (pl.size.isEmpty()) pl.size = dst.size;
			if (pl.sizeBytes <= 0) pl.sizeBytes = dst.sizeBytes;
			if (pl.description.isEmpty()) pl.description = dst.description;
			if (pl.icon.isEmpty()) pl.icon = dst.icon;
			if (pl.changelog.isEmpty()) pl.changelog = dst.changelog;
			for (const auto &c : dst.categories) {
				if (!pl.categories.contains(c, Qt::CaseInsensitive)) {
					pl.categories.push_back(c);
				}
			}
			pl.versions = std::move(newVersions);
			dst = std::move(pl);
			CategorizePlugin(dst);
		} else {
			auto olderCopy = pl;
			olderCopy.versions.clear();
			if (!ContainsVersion(dst.versions, olderCopy)) {
				dst.versions.push_back(std::move(olderCopy));
			}
			for (const auto &nv : pl.versions) {
				if (!ContainsVersion(dst.versions, nv)) {
					dst.versions.push_back(nv);
				}
			}
			if (dst.channelPost.isEmpty()) dst.channelPost = pl.channelPost;
			if (dst.size.isEmpty()) dst.size = pl.size;
			if (dst.sizeBytes <= 0) dst.sizeBytes = pl.sizeBytes;
			if (dst.description.isEmpty()) dst.description = pl.description;
			if (dst.author.isEmpty()) dst.author = pl.author;
			if (dst.icon.isEmpty()) dst.icon = pl.icon;
			if (dst.changelog.isEmpty()) dst.changelog = pl.changelog;
			for (const auto &c : pl.categories) {
				if (!dst.categories.contains(c, Qt::CaseInsensitive)) {
					dst.categories.push_back(c);
				}
			}
			CategorizePlugin(dst);
		}
		std::sort(dst.versions.begin(), dst.versions.end(), [](const CatalogPlugin &a, const CatalogPlugin &b) {
			return CompareVersions(a.version, b.version) > 0;
		});
	}
	return merged;
}

void SaveCatalogCache(const std::vector<CatalogPlugin> &plugins) {
	if (plugins.empty()) {
		return;
	}
	QJsonArray arr;
	for (const auto &pl : plugins) {
		QJsonObject obj;
		obj.insert(u"id"_q, pl.id);
		obj.insert(u"name"_q, pl.name);
		obj.insert(u"version"_q, pl.version);
		obj.insert(u"author"_q, pl.author);
		obj.insert(u"source_channel"_q, pl.sourceChannel);
		obj.insert(u"description"_q, pl.description);
		obj.insert(u"changelog"_q, pl.changelog);
		obj.insert(u"icon"_q, pl.icon);
		obj.insert(u"download_url"_q, pl.downloadUrl);
		obj.insert(u"channel_post"_q, pl.channelPost);
		obj.insert(u"format"_q, pl.format);
		obj.insert(u"size"_q, pl.size);
		obj.insert(u"size_bytes"_q, qint64(pl.sizeBytes));
		obj.insert(u"repo_id"_q, pl.repoId);
		obj.insert(u"repo_title"_q, pl.repoTitle);
		obj.insert(u"sha256"_q, pl.sha256);
		obj.insert(u"signature"_q, pl.signature);
		obj.insert(u"min_version"_q, pl.minVersion);
		obj.insert(u"status"_q, pl.status);
		obj.insert(u"is_open_source"_q, pl.openSource);
		obj.insert(u"risk_level"_q, pl.riskLevel);
		obj.insert(u"risk_score"_q, pl.riskScore);
		obj.insert(u"published_at"_q, qint64(pl.publishedAt));
		QJsonArray deps;
		for (const auto &d : pl.dependencies) deps.append(d);
		obj.insert(u"dependencies"_q, deps);
		QJsonArray reqs;
		for (const auto &r : pl.requirements) reqs.append(r);
		obj.insert(u"requirements"_q, reqs);
		QJsonArray tags;
		for (const auto &c : pl.categories) tags.append(c);
		obj.insert(u"tags"_q, tags);
		arr.append(obj);
	}
	QJsonObject root;
	root.insert(u"plugins"_q, arr);
	const auto path = CachePath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	QFile f(path);
	if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		f.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
	}
}

[[nodiscard]] std::vector<CatalogPlugin> LoadCatalogCache() {
	QFile f(CachePath());
	if (!f.open(QIODevice::ReadOnly)) {
		return {};
	}
	RepoSource cacheSource;
	cacheSource.id = u"cache"_q;
	cacheSource.title = u"Cached Catalog"_q;
	cacheSource.isJsonRepo = true;
	return ParseCatalogJson(f.readAll(), cacheSource);
}

void ShowBoxViaHost(
		not_null<Window::SessionController*> controller,
		const StoreHost &host,
		object_ptr<Ui::BoxContent> box) {
	if (host.showBox) {
		host.showBox(std::move(box));
	} else {
		controller->show(std::move(box));
	}
}

void DownloadAndInstallOne(
		not_null<Window::SessionController*> controller,
		const StoreHost &host,
		const CatalogPlugin &plugin) {
	const auto isRu = IsRuLocale();
	if (plugin.downloadUrl.isEmpty()) {
		if (!plugin.channelPost.isEmpty()) {
			UrlClickHandler::Open(plugin.channelPost);
		}
		return;
	}
	controller->showToast(Tr(
		isRu,
		u"Downloading and verifying plugin..."_q,
		u"\u0417\u0430\u0433\u0440\u0443\u0437\u043A\u0430 \u0438 \u043F\u0440\u043E\u0432\u0435\u0440\u043A\u0430 \u043F\u043B\u0430\u0433\u0438\u043D\u0430..."_q));
	const auto weakController = base::make_weak(controller);
	FetchUrlWithMirrors(
		ExpandMirrorUrls(plugin.downloadUrl),
		kMaxPluginBytes,
		[=](QByteArray bytes, QString error) {
			const auto strong = weakController.get();
			if (!strong) {
				return;
			}
			if (!error.isEmpty()) {
				strong->showToast(
					Tr(isRu, u"Download failed: "_q, u"\u041E\u0448\u0438\u0431\u043A\u0430 \u0437\u0430\u0433\u0440\u0443\u0437\u043A\u0438: "_q)
					+ error);
				return;
			}
			if (bytes.isEmpty() || bytes.size() > kMaxPluginBytes) {
				strong->showToast(Tr(
					isRu,
					u"Invalid plugin file size"_q,
					u"\u041D\u0435\u043A\u043E\u0440\u0440\u0435\u043A\u0442\u043D\u044B\u0439 \u0440\u0430\u0437\u043C\u0435\u0440 \u0444\u0430\u0439\u043B\u0430 \u043F\u043B\u0430\u0433\u0438\u043D\u0430"_q));
				return;
			}
			if (LooksLikeHtmlErrorPage(bytes)) {
				strong->showToast(Tr(
					isRu,
					u"Server returned an HTML error page instead of a plugin file"_q,
					u"\u0421\u0435\u0440\u0432\u0435\u0440 \u0432\u0435\u0440\u043D\u0443\u043B HTML-\u0441\u0442\u0440\u0430\u043D\u0438\u0446\u0443 \u0432\u043C\u0435\u0441\u0442\u043E \u0444\u0430\u0439\u043B\u0430 \u043F\u043B\u0430\u0433\u0438\u043D\u0430"_q));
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
				strong->showToast(Tr(
					isRu,
					u"Failed to save temporary plugin file"_q,
					u"\u041D\u0435 \u0443\u0434\u0430\u043B\u043E\u0441\u044C \u0441\u043E\u0445\u0440\u0430\u043D\u0438\u0442\u044C \u0432\u0440\u0435\u043C\u0435\u043D\u043D\u044B\u0439 \u0444\u0430\u0439\u043B \u043F\u043B\u0430\u0433\u0438\u043D\u0430"_q));
				return;
			}
			out.write(bytes);
			out.close();

			const auto actualHash = Exd::PluginGuard::FileHash(filePath).toLower();
			if (!plugin.sha256.isEmpty() && actualHash != plugin.sha256.toLower()) {
				QFile::remove(filePath);
				strong->showToast(Tr(
					isRu,
					u"SHA-256 integrity mismatch: installation blocked"_q,
					u"\u041E\u0448\u0438\u0431\u043A\u0430 \u0446\u0435\u043B\u043E\u0441\u0442\u043D\u043E\u0441\u0442\u0438 SHA-256: \u0443\u0441\u0442\u0430\u043D\u043E\u0432\u043A\u0430 \u043E\u0442\u043C\u0435\u043D\u0435\u043D\u0430"_q));
				return;
			}
			if (!actualHash.isEmpty() && Exd::PluginGuard::IsBlocked(actualHash)) {
				QFile::remove(filePath);
				strong->showToast(Tr(
					isRu,
					u"Plugin is blocked by PluginGuard (high risk)"_q,
					u"\u041F\u043B\u0430\u0433\u0438\u043D \u0437\u0430\u0431\u043B\u043E\u043A\u0438\u0440\u043E\u0432\u0430\u043D PluginGuard (\u0432\u044B\u0441\u043E\u043A\u0438\u0439 \u0440\u0438\u0441\u043A)"_q));
				return;
			}
			if (HasAndroidOnlyImports(bytes)) {
				strong->showToast(Tr(
					isRu,
					u"Android-only APIs detected: offline translator & porter available"_q,
					u"\u041E\u0431\u043D\u0430\u0440\u0443\u0436\u0435\u043D\u044B Android-API: \u0434\u043E\u0441\u0442\u0443\u043F\u0435\u043D \u043F\u0435\u0440\u0435\u043D\u043E\u0441 \u0432 \u043E\u043A\u043D\u0435 \u0443\u0441\u0442\u0430\u043D\u043E\u0432\u043A\u0438"_q));
			}
			const auto trusted = plugin.verifiedSigned
				&& !plugin.sha256.isEmpty()
				&& (actualHash == plugin.sha256.toLower());
			if (host.openInstallBox) {
				host.openInstallBox(filePath, trusted);
			} else {
				Exd::Plugins::ShowInstallBox(strong, filePath, trusted);
			}
		});
}

void DownloadAndInstallTree(
		not_null<Window::SessionController*> controller,
		const StoreHost &host,
		const CatalogPlugin &plugin,
		const std::vector<CatalogPlugin> &catalog,
		const std::vector<InstalledPluginInfo> &installed,
		QSet<QString> &visited) {
	const auto key = plugin.id.toLower();
	if (visited.contains(key)) {
		return;
	}
	visited.insert(key);
	for (const auto &depId : plugin.dependencies) {
		const auto depNorm = NormalizePluginId(depId);
		bool depInstalled = false;
		for (const auto &inst : installed) {
			if (inst.id.compare(depId, Qt::CaseInsensitive) == 0
				|| (!depNorm.isEmpty() && NormalizePluginId(inst.id) == depNorm)) {
				depInstalled = true;
				break;
			}
		}
		if (depInstalled) {
			continue;
		}
		for (const auto &cand : catalog) {
			if (cand.id.compare(depId, Qt::CaseInsensitive) == 0
				|| (!depNorm.isEmpty() && NormalizePluginId(cand.id) == depNorm)) {
				DownloadAndInstallTree(controller, host, cand, catalog, installed, visited);
				break;
			}
		}
	}
	DownloadAndInstallOne(controller, host, plugin);
}

void DownloadAndInstallWithDeps(
		not_null<Window::SessionController*> controller,
		const StoreHost &host,
		const CatalogPlugin &plugin,
		const std::vector<CatalogPlugin> &catalog,
		const std::vector<InstalledPluginInfo> &installed) {
	QSet<QString> visited;
	DownloadAndInstallTree(controller, host, plugin, catalog, installed, visited);
}

// Borderless tonal pill button matching Material 3 Expressive style
class PillButton final : public Ui::AbstractButton {
public:
	PillButton(
		QWidget *parent,
		QString text,
		bool primary,
		bool active,
		int heightPx = 32,
		const style::icon *icon = nullptr)
	: Ui::AbstractButton(parent)
	, _text(std::move(text))
	, _primary(primary)
	, _active(active)
	, _heightPx(Px(heightPx))
	, _icon(icon) {
		setCursor(style::cur_pointer);
		updateMinWidth();
	}

	void setText(QString text) {
		_text = std::move(text);
		updateMinWidth();
		update();
	}

	void setActive(bool active) {
		if (_active != active) {
			_active = active;
			update();
		}
	}

	[[nodiscard]] int idealWidth() const {
		return _idealWidth;
	}

protected:
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing, true);
		const auto tokens = Exd::Md3::CurrentSurfaceTokens();
		const auto r = QRectF(rect());
		const auto rad = r.height() / 2.0;

		QColor bg;
		QColor fg;
		if (_primary) {
			bg = tokens.primary;
			fg = tokens.onPrimary;
		} else if (_active) {
			bg = tokens.primaryContainer;
			fg = tokens.onPrimaryContainer;
		} else {
			bg = tokens.surfaceContainerLow;
			fg = tokens.onSurfaceVariant;
		}

		p.setPen(Qt::NoPen);
		p.setBrush(bg);
		p.drawRoundedRect(r, rad, rad);

		if (isOver() || isDown()) {
			auto hover = fg;
			hover.setAlpha(isDown() ? 32 : 18);
			p.setBrush(hover);
			p.drawRoundedRect(r, rad, rad);
		}

		auto font = st::semiboldFont->f;
		font.setPixelSize(Px(_primary ? 13 : 12));
		font.setWeight((_primary || _active) ? QFont::DemiBold : QFont::Medium);
		p.setFont(font);
		const auto fm = QFontMetrics(font);
		const auto iconW = _icon ? (_icon->width() + Px(6)) : 0;
		const auto textW = fm.horizontalAdvance(_text);
		auto x = int((r.width() - textW - iconW) / 2.0);
		if (_icon) {
			_icon->paint(
				p,
				x,
				(height() - _icon->height()) / 2,
				width(),
				fg);
			x += iconW;
		}
		p.setPen(fg);
		p.drawText(
			QRect(x, 0, textW + 2, height()),
			Qt::AlignLeft | Qt::AlignVCenter,
			_text);
	}

private:
	void updateMinWidth() {
		auto font = st::semiboldFont->f;
		font.setPixelSize(Px(_primary ? 13 : 12));
		font.setWeight((_primary || _active) ? QFont::DemiBold : QFont::Medium);
		const auto fm = QFontMetrics(font);
		const auto iconW = _icon ? (_icon->width() + Px(6)) : 0;
		_idealWidth = fm.horizontalAdvance(_text) + iconW + Px(_primary ? 30 : 24);
		resize(_idealWidth, _heightPx);
	}

	QString _text;
	bool _primary = false;
	bool _active = false;
	int _heightPx = 32;
	int _idealWidth = 80;
	const style::icon *_icon = nullptr;
};

// Single-row horizontally scrollable chip strip (zero wrapping, wheel + arrows)
class ChipStripWidget final : public Ui::RpWidget {
public:
	explicit ChipStripWidget(QWidget *parent)
	: Ui::RpWidget(parent) {
		setFixedHeight(Px(36));
		_leftBtn = Ui::CreateChild<Ui::AbstractButton>(this);
		_rightBtn = Ui::CreateChild<Ui::AbstractButton>(this);
		_leftBtn->setCursor(style::cur_pointer);
		_rightBtn->setCursor(style::cur_pointer);
		_leftBtn->resize(Px(26), Px(30));
		_rightBtn->resize(Px(26), Px(30));
		_leftBtn->setClickedCallback([=] { scrollBy(-Px(180)); });
		_rightBtn->setClickedCallback([=] { scrollBy(Px(180)); });
		auto paintArrow = [=](Ui::AbstractButton *btn, bool left) {
			btn->paintRequest() | rpl::on_next([=] {
				QPainter p(btn);
				p.setRenderHint(QPainter::Antialiasing, true);
				const auto tokens = Exd::Md3::CurrentSurfaceTokens();
				p.setPen(Qt::NoPen);
				p.setBrush(tokens.surfaceContainerHigh);
				p.drawEllipse(QRectF(btn->rect()).adjusted(1, 3, -1, -3));
				p.setPen(QPen(tokens.onSurface, style::ConvertScaleExact(1.7), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
				const auto cx = btn->width() / 2.0;
				const auto cy = btn->height() / 2.0;
				const auto d = Px(4);
				if (left) {
					p.drawLine(QPointF(cx + d * 0.4, cy - d), QPointF(cx - d * 0.5, cy));
					p.drawLine(QPointF(cx - d * 0.5, cy), QPointF(cx + d * 0.4, cy + d));
				} else {
					p.drawLine(QPointF(cx - d * 0.4, cy - d), QPointF(cx + d * 0.5, cy));
					p.drawLine(QPointF(cx + d * 0.5, cy), QPointF(cx - d * 0.4, cy + d));
				}
			}, btn->lifetime());
		};
		paintArrow(_leftBtn, true);
		paintArrow(_rightBtn, false);
		_leftBtn->hide();
		_rightBtn->hide();
	}

	void clearChips() {
		for (auto *b : _chips) {
			delete b;
		}
		_chips.clear();
		_contentWidth = 0;
		_scrollX = 0;
		layoutChips();
	}

	PillButton *addChip(QString label, bool active, Fn<void()> onClick) {
		auto *btn = Ui::CreateChild<PillButton>(this, std::move(label), false, active, 30);
		btn->setClickedCallback(std::move(onClick));
		btn->show();
		_chips.push_back(btn);
		layoutChips();
		return btn;
	}

protected:
	void resizeEvent(QResizeEvent *) override {
		layoutChips();
	}

	void wheelEvent(QWheelEvent *e) override {
		const auto delta = (e->angleDelta().x() != 0)
			? e->angleDelta().x()
			: e->angleDelta().y();
		if (delta != 0 && _contentWidth > width()) {
			scrollBy(-delta);
			e->accept();
			return;
		}
		Ui::RpWidget::wheelEvent(e);
	}

private:
	void scrollBy(int dx) {
		const auto maxScroll = std::max(0, _contentWidth - width());
		_scrollX = std::clamp(_scrollX + dx, 0, maxScroll);
		layoutChips();
	}

	void layoutChips() {
		const auto gap = Px(6);
		int x = 0;
		for (auto *b : _chips) {
			x += b->idealWidth() + gap;
		}
		_contentWidth = std::max(0, x - gap);
		const auto maxScroll = std::max(0, _contentWidth - width());
		_scrollX = std::clamp(_scrollX, 0, maxScroll);
		const auto y = (height() - Px(30)) / 2;
		int cur = -_scrollX;
		for (auto *b : _chips) {
			b->move(cur, y);
			cur += b->idealWidth() + gap;
		}
		const auto showLeft = (_scrollX > 2);
		const auto showRight = (_scrollX < maxScroll - 2);
		_leftBtn->setVisible(showLeft);
		_rightBtn->setVisible(showRight);
		if (showLeft) {
			_leftBtn->move(0, (height() - _leftBtn->height()) / 2);
			_leftBtn->raise();
		}
		if (showRight) {
			_rightBtn->move(width() - _rightBtn->width(), (height() - _rightBtn->height()) / 2);
			_rightBtn->raise();
		}
	}

	std::vector<PillButton*> _chips;
	int _contentWidth = 0;
	int _scrollX = 0;
	Ui::AbstractButton *_leftBtn = nullptr;
	Ui::AbstractButton *_rightBtn = nullptr;
};

// Borderless Aurora-style squircle grid tile with optional real icon child
class StoreGridTile final : public Ui::AbstractButton {
public:
	StoreGridTile(
		QWidget *parent,
		CatalogPlugin plugin,
		bool installed,
		bool hasUpdate,
		bool isRu,
		const Fn<void(not_null<Ui::AbstractButton*>, const QString&, int, int)> &bindIcon)
	: Ui::AbstractButton(parent)
	, _plugin(std::move(plugin))
	, _installed(installed)
	, _hasUpdate(hasUpdate)
	, _isRu(isRu) {
		setCursor(style::cur_pointer);
		if (bindIcon && IsSupportedIconRef(_plugin.icon)) {
			_hasIconWidget = true;
			_iconWidget = Ui::CreateChild<Ui::AbstractButton>(this);
			_iconWidget->setAttribute(Qt::WA_TransparentForMouseEvents);
			bindIcon(_iconWidget, _plugin.icon, Px(60), 0);
			_iconWidget->move(Px(10), Px(10));
			_iconWidget->show();
		}
	}

protected:
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing, true);
		const auto tokens = Exd::Md3::CurrentSurfaceTokens();
		const auto r = QRectF(rect()).adjusted(2, 2, -2, -2);
		const auto pad = Px(8);

		if (isOver() || isDown()) {
			auto hover = tokens.primary;
			hover.setAlpha(isDown() ? 28 : 16);
			p.setPen(Qt::NoPen);
			p.setBrush(hover);
			p.drawRoundedRect(r, Px(16), Px(16));
		}

		const auto iconSize = Px(60);
		const auto iconRect = QRectF(r.left() + pad, r.top() + pad, iconSize, iconSize);
		if (_hasIconWidget && _iconWidget) {
			_iconWidget->move(int(iconRect.left()), int(iconRect.top()));
		}
		PaintCategorySquircle(
			p,
			iconRect,
			_plugin.category,
			_installed,
			_hasUpdate,
			_plugin.verifiedSigned,
			_hasIconWidget);

		const auto textLeft = r.left() + pad;
		const auto textWidth = r.width() - pad * 2;
		const auto titleTop = iconRect.bottom() + Px(8);

		auto titleFont = st::semiboldFont->f;
		titleFont.setPixelSize(Px(12));
		titleFont.setWeight(QFont::DemiBold);
		p.setFont(titleFont);
		p.setPen(tokens.onSurface);

		const auto fmTitle = QFontMetrics(titleFont);
		const auto lineH = fmTitle.lineSpacing();
		const auto titleRect = QRectF(textLeft, titleTop, textWidth, lineH * 2 + 2);
		QTextOption opt(Qt::AlignLeft | Qt::AlignTop);
		opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
		auto displayTitle = _plugin.name;
		if (fmTitle.horizontalAdvance(displayTitle) > textWidth * 1.95) {
			displayTitle = fmTitle.elidedText(displayTitle, Qt::ElideRight, int(textWidth * 1.85));
		}
		p.drawText(titleRect, displayTitle, opt);

		const auto subTop = titleTop + lineH * 2 + Px(3);
		auto subFont = st::normalFont->f;
		subFont.setPixelSize(Px(11));
		QString subText;
		QColor subColor = tokens.onSurfaceVariant;
		const auto dark = (Exd::Md3::RelativeLuminance(tokens.surface) < 0.18);
		if (_hasUpdate) {
			subText = Tr(_isRu, u"Update"_q, u"\u041E\u0431\u043D\u043E\u0432\u0438\u0442\u044C"_q);
			subColor = tokens.primary;
			subFont.setWeight(QFont::DemiBold);
		} else if (_installed) {
			subText = Tr(_isRu, u"Installed"_q, u"\u0423\u0441\u0442\u0430\u043D\u043E\u0432\u043B\u0435\u043D"_q);
			subColor = ThemeStatusColor(dark ? QColor(0x81, 0xC9, 0x95) : QColor(0x1E, 0x8E, 0x3E), tokens.surface);
			subFont.setWeight(QFont::DemiBold);
		} else if (_plugin.verifiedSigned) {
			subText = _plugin.version.isEmpty()
				? Tr(_isRu, u"Verified"_q, u"\u041F\u0440\u043E\u0432\u0435\u0440\u0435\u043D"_q)
				: (u"v"_q + _plugin.version + u" \u00B7 "_q + Tr(_isRu, u"Verified"_q, u"\u041F\u0440\u043E\u0432\u0435\u0440\u0435\u043D"_q));
			subColor = ThemeStatusColor(dark ? QColor(0x81, 0xC9, 0x95) : QColor(0x1E, 0x8E, 0x3E), tokens.surface);
		} else if (!_plugin.version.isEmpty()) {
			subText = u"v"_q + _plugin.version;
			if (!_plugin.size.isEmpty()) {
				subText += u" \u00B7 "_q + _plugin.size;
			}
		} else {
			subText = _plugin.category;
		}
		p.setFont(subFont);
		p.setPen(subColor);
		const auto fmSub = QFontMetrics(subFont);
		p.drawText(
			QRectF(textLeft, subTop, textWidth, fmSub.height() + 2),
			Qt::AlignLeft | Qt::AlignVCenter,
			fmSub.elidedText(subText, Qt::ElideRight, int(textWidth)));
	}

private:
	CatalogPlugin _plugin;
	bool _installed = false;
	bool _hasUpdate = false;
	bool _isRu = false;
	bool _hasIconWidget = false;
	Ui::AbstractButton *_iconWidget = nullptr;
};

// Search list horizontal row with direct action pill button
class StoreListRow final : public Ui::AbstractButton {
public:
	StoreListRow(
		QWidget *parent,
		CatalogPlugin plugin,
		bool installed,
		bool hasUpdate,
		bool isRu,
		const Fn<void(not_null<Ui::AbstractButton*>, const QString&, int, int)> &bindIcon,
		Fn<void()> onAction)
	: Ui::AbstractButton(parent)
	, _plugin(std::move(plugin))
	, _installed(installed)
	, _hasUpdate(hasUpdate)
	, _isRu(isRu) {
		setCursor(style::cur_pointer);
		setFixedHeight(Px(68));
		if (bindIcon && IsSupportedIconRef(_plugin.icon)) {
			_hasIconWidget = true;
			_iconWidget = Ui::CreateChild<Ui::AbstractButton>(this);
			_iconWidget->setAttribute(Qt::WA_TransparentForMouseEvents);
			bindIcon(_iconWidget, _plugin.icon, Px(46), 0);
			_iconWidget->show();
		}
		QString pillText;
		bool primary = false;
		bool active = false;
		if (_hasUpdate) {
			pillText = Tr(_isRu, u"Update"_q, u"\u041E\u0431\u043D\u043E\u0432\u0438\u0442\u044C"_q);
			primary = true;
		} else if (_installed) {
			pillText = Tr(_isRu, u"Manage"_q, u"\u041D\u0430\u0441\u0442\u0440\u043E\u0438\u0442\u044C"_q);
		} else if (!_plugin.downloadUrl.isEmpty()) {
			pillText = Tr(_isRu, u"Install"_q, u"\u0423\u0441\u0442\u0430\u043D\u043E\u0432\u0438\u0442\u044C"_q);
			active = true;
		} else {
			pillText = Tr(_isRu, u"Open"_q, u"\u041E\u0442\u043A\u0440\u044B\u0442\u044C"_q);
		}
		_actionBtn = Ui::CreateChild<PillButton>(this, std::move(pillText), primary, active, 28);
		_actionBtn->setClickedCallback(std::move(onAction));
		_actionBtn->show();
	}

protected:
	void resizeEvent(QResizeEvent *) override {
		const auto pad = Px(12);
		_actionBtn->move(
			width() - pad - _actionBtn->idealWidth(),
			(height() - _actionBtn->height()) / 2);
		if (_iconWidget) {
			_iconWidget->move(pad, (height() - Px(46)) / 2);
		}
	}

	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing, true);
		const auto tokens = Exd::Md3::CurrentSurfaceTokens();
		const auto r = QRectF(rect()).adjusted(2, 2, -2, -2);
		if (isOver() || isDown()) {
			auto hover = tokens.primary;
			hover.setAlpha(isDown() ? 28 : 16);
			p.setPen(Qt::NoPen);
			p.setBrush(hover);
			p.drawRoundedRect(r, Px(14), Px(14));
		}
		const auto pad = Px(12);
		const auto iconSize = Px(46);
		const auto iconRect = QRectF(pad, (height() - iconSize) / 2.0, iconSize, iconSize);
		PaintCategorySquircle(
			p,
			iconRect,
			_plugin.category,
			_installed,
			_hasUpdate,
			_plugin.verifiedSigned,
			_hasIconWidget);

		const auto textLeft = iconRect.right() + Px(12);
		const auto textRight = _actionBtn->x() - Px(12);
		const auto textW = std::max(40.0, textRight - textLeft);

		auto titleFont = st::semiboldFont->f;
		titleFont.setPixelSize(Px(14));
		titleFont.setWeight(QFont::DemiBold);
		p.setFont(titleFont);
		p.setPen(tokens.onSurface);
		const auto fmTitle = QFontMetrics(titleFont);
		p.drawText(
			QRectF(textLeft, r.top() + Px(11), textW, fmTitle.height() + 2),
			Qt::AlignLeft | Qt::AlignVCenter,
			fmTitle.elidedText(_plugin.name, Qt::ElideRight, int(textW)));

		auto metaFont = st::normalFont->f;
		metaFont.setPixelSize(Px(12));
		p.setFont(metaFont);
		p.setPen(tokens.onSurfaceVariant);
		QString meta;
		if (!_plugin.version.isEmpty()) meta += u"v"_q + _plugin.version;
		if (!_plugin.author.isEmpty()) {
			if (!meta.isEmpty()) meta += u" \u00B7 "_q;
			meta += _plugin.author;
		}
		if (!_plugin.description.isEmpty()) {
			if (!meta.isEmpty()) meta += u" \u00B7 "_q;
			meta += _plugin.description;
		}
		const auto fmMeta = QFontMetrics(metaFont);
		p.drawText(
			QRectF(textLeft, r.top() + Px(35), textW, fmMeta.height() + 2),
			Qt::AlignLeft | Qt::AlignVCenter,
			fmMeta.elidedText(meta, Qt::ElideRight, int(textW)));
	}

private:
	CatalogPlugin _plugin;
	bool _installed = false;
	bool _hasUpdate = false;
	bool _isRu = false;
	bool _hasIconWidget = false;
	Ui::AbstractButton *_iconWidget = nullptr;
	PillButton *_actionBtn = nullptr;
};

// Borderless tonal channel card with M3Tone pastel initial circle
class ChannelTile final : public Ui::AbstractButton {
public:
	ChannelTile(QWidget *parent, RepoSource source)
	: Ui::AbstractButton(parent)
	, _source(std::move(source)) {
		setCursor(style::cur_pointer);
	}

protected:
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing, true);
		const auto tokens = Exd::Md3::CurrentSurfaceTokens();
		const auto dark = (Exd::Md3::RelativeLuminance(tokens.surface) < 0.18);
		const auto r = QRectF(rect()).adjusted(2, 2, -2, -2);

		p.setPen(Qt::NoPen);
		p.setBrush(isOver() ? tokens.surfaceContainerHigh : tokens.surfaceContainerLow);
		p.drawRoundedRect(r, Px(16), Px(16));

		const auto pad = Px(12);
		const auto avSize = Px(40);
		const auto avRect = QRectF(r.left() + pad, r.center().y() - avSize / 2.0, avSize, avSize);
		const auto [toneBg, toneFg] = ChannelToneColors(_source.id, dark);
		p.setBrush(toneBg);
		p.drawEllipse(avRect);

		const auto title = _source.title.isEmpty() ? _source.id : _source.title;
		const auto letter = title.isEmpty() ? u"C"_q : title.left(1).toUpper();
		auto avFont = st::semiboldFont->f;
		avFont.setPixelSize(Px(15));
		avFont.setWeight(QFont::Bold);
		p.setFont(avFont);
		p.setPen(toneFg);
		p.drawText(avRect, Qt::AlignCenter, letter);

		const auto textLeft = avRect.right() + Px(12);
		const auto textW = std::max(40.0, r.right() - pad - textLeft);

		auto tFont = st::semiboldFont->f;
		tFont.setPixelSize(Px(13));
		tFont.setWeight(QFont::DemiBold);
		p.setFont(tFont);
		p.setPen(tokens.onSurface);
		const auto fmT = QFontMetrics(tFont);
		p.drawText(
			QRectF(textLeft, r.top() + Px(11), textW, fmT.height() + 2),
			Qt::AlignLeft | Qt::AlignVCenter,
			fmT.elidedText(title, Qt::ElideRight, int(textW)));

		auto sFont = st::normalFont->f;
		sFont.setPixelSize(Px(11));
		p.setFont(sFont);
		p.setPen(tokens.onSurfaceVariant);
		const auto sub = _source.username.isEmpty() ? _source.id : (u"@"_q + _source.username);
		const auto fmS = QFontMetrics(sFont);
		p.drawText(
			QRectF(textLeft, r.top() + Px(32), textW, fmS.height() + 2),
			Qt::AlignLeft | Qt::AlignVCenter,
			fmS.elidedText(sub, Qt::ElideRight, int(textW)));
	}

private:
	RepoSource _source;
};

void ShowPluginDetailsBox(
		not_null<Window::SessionController*> controller,
		const StoreHost &host,
		const CatalogPlugin &pl,
		const std::vector<CatalogPlugin> &catalog,
		const std::vector<InstalledPluginInfo> &installed,
		Fn<void()> onStateChanged) {
	const auto isRu = IsRuLocale();
	const auto instPtr = FindInstalled(installed, pl);
	const auto isInstalled = (instPtr != nullptr);
	const auto installedId = isInstalled ? instPtr->id : QString();
	const auto installedName = isInstalled ? (instPtr->name.isEmpty() ? pl.name : instPtr->name) : pl.name;
	const auto installedVersion = isInstalled ? instPtr->version : QString();
	const auto hasUpdate = HasPluginUpdate(pl, instPtr);
	const auto weakController = base::make_weak(controller);

	ShowBoxViaHost(controller, host, Box([=](not_null<Ui::GenericBox*> detBox) {
		detBox->setWidth(Exd::Md3::BoxWidth());
		detBox->setTitle(rpl::single(QString()));
		detBox->addTopButton(st::boxTitleClose, [=] { detBox->closeBox(); });

		const auto body = detBox->verticalLayout();
		const auto sidePad = Px(18);

		const auto header = body->add(
			object_ptr<Ui::RpWidget>(body),
			style::margins(sidePad, 0, sidePad, Px(12)));
		header->setFixedHeight(Px(72));
		const auto hasCustomIcon = (host.bindIcon && IsSupportedIconRef(pl.icon));
		if (hasCustomIcon) {
			const auto iconWidget = Ui::CreateChild<Ui::AbstractButton>(header);
			iconWidget->setAttribute(Qt::WA_TransparentForMouseEvents);
			host.bindIcon(iconWidget, pl.icon, Px(64), 0);
			iconWidget->move(0, 4);
			iconWidget->show();
		}
		header->paintRequest() | rpl::on_next([=] {
			QPainter p(header);
			p.setRenderHint(QPainter::Antialiasing, true);
			const auto tokens = Exd::Md3::CurrentSurfaceTokens();
			const auto iconSize = Px(64);
			const auto iconRect = QRectF(0, 4, iconSize, iconSize);
			PaintCategorySquircle(
				p,
				iconRect,
				pl.category,
				isInstalled,
				hasUpdate,
				pl.verifiedSigned,
				hasCustomIcon);

			const auto tx = iconRect.right() + Px(14);
			const auto tw = std::max(60.0, header->width() - tx);

			auto nameFont = st::semiboldFont->f;
			nameFont.setPixelSize(Px(18));
			nameFont.setWeight(QFont::Bold);
			p.setFont(nameFont);
			p.setPen(tokens.onSurface);
			const auto fmName = QFontMetrics(nameFont);
			p.drawText(
				QRectF(tx, 4, tw, fmName.height() + 2),
				Qt::AlignLeft | Qt::AlignVCenter,
				fmName.elidedText(pl.name, Qt::ElideRight, int(tw)));

			auto authorFont = st::normalFont->f;
			authorFont.setPixelSize(Px(13));
			authorFont.setWeight(QFont::Medium);
			p.setFont(authorFont);
			p.setPen(tokens.primary);
			const auto fmAuthor = QFontMetrics(authorFont);
			const auto authorText = !pl.author.isEmpty()
				? pl.author
				: (!pl.sourceChannel.isEmpty() ? pl.sourceChannel : pl.repoTitle);
			p.drawText(
				QRectF(tx, 4 + fmName.height() + 4, tw, fmAuthor.height() + 2),
				Qt::AlignLeft | Qt::AlignVCenter,
				fmAuthor.elidedText(authorText, Qt::ElideRight, int(tw)));

			auto metaFont = st::normalFont->f;
			metaFont.setPixelSize(Px(12));
			p.setFont(metaFont);
			p.setPen(tokens.onSurfaceVariant);
			QString meta;
			if (!pl.version.isEmpty()) meta += u"v"_q + pl.version;
			if (isInstalled && !installedVersion.isEmpty() && hasUpdate) {
				meta += Tr(isRu, u" (installed v"_q, u" (\u0443\u0441\u0442\u0430\u043D\u043E\u0432\u043B\u0435\u043D\u0430 v"_q)
					+ installedVersion + u")"_q;
			}
			if (!pl.size.isEmpty()) {
				if (!meta.isEmpty()) meta += u" \u00B7 "_q;
				meta += pl.size;
			}
			if (!pl.format.isEmpty()) {
				if (!meta.isEmpty()) meta += u" \u00B7 "_q;
				meta += pl.format;
			}
			const auto fmMeta = QFontMetrics(metaFont);
			p.drawText(
				QRectF(tx, 4 + fmName.height() + fmAuthor.height() + 8, tw, fmMeta.height() + 2),
				Qt::AlignLeft | Qt::AlignVCenter,
				fmMeta.elidedText(meta, Qt::ElideRight, int(tw)));
		}, header->lifetime());

		// Primary action row
		const auto actionRow = body->add(
			object_ptr<Ui::RpWidget>(body),
			style::margins(sidePad, 0, sidePad, Px(12)));
		actionRow->setFixedHeight(Px(40));

		QString primaryLabel;
		if (hasUpdate && !pl.downloadUrl.isEmpty()) {
			primaryLabel = Tr(isRu, u"Update"_q, u"\u041E\u0431\u043D\u043E\u0432\u0438\u0442\u044C"_q);
		} else if (isInstalled) {
			primaryLabel = Tr(isRu, u"Plugin Settings"_q, u"\u041D\u0430\u0441\u0442\u0440\u043E\u0439\u043A\u0438 \u043F\u043B\u0430\u0433\u0438\u043D\u0430"_q);
		} else if (!pl.downloadUrl.isEmpty()) {
			primaryLabel = Tr(isRu, u"Install"_q, u"\u0423\u0441\u0442\u0430\u043D\u043E\u0432\u0438\u0442\u044C"_q);
		} else {
			primaryLabel = Tr(isRu, u"Open Post in Telegram"_q, u"\u041E\u0442\u043A\u0440\u044B\u0442\u044C \u043F\u043E\u0441\u0442 \u0432 Telegram"_q);
		}

		const auto primaryBtn = Ui::CreateChild<PillButton>(
			actionRow,
			primaryLabel,
			true,
			false,
			38);
		primaryBtn->setClickedCallback([=] {
			detBox->closeBox();
			const auto c = weakController.get();
			if (!c) {
				return;
			}
			if (isInstalled && !hasUpdate && !installedId.isEmpty()) {
				if (host.openPluginSettings) {
					host.openPluginSettings(installedId);
				} else {
					Exd::Plugins::ShowPluginSettings(c, installedId);
				}
			} else if (!pl.downloadUrl.isEmpty()) {
				DownloadAndInstallWithDeps(c, host, pl, catalog, installed);
				if (onStateChanged) onStateChanged();
			} else if (!pl.channelPost.isEmpty()) {
				UrlClickHandler::Open(pl.channelPost);
			}
		});

		PillButton *secondaryBtn = nullptr;
		if (!pl.channelPost.isEmpty() && !pl.downloadUrl.isEmpty()) {
			secondaryBtn = Ui::CreateChild<PillButton>(
				actionRow,
				Tr(isRu, u"Post"_q, u"\u041F\u043E\u0441\u0442"_q),
				false,
				false,
				38);
			secondaryBtn->setClickedCallback([=] {
				UrlClickHandler::Open(pl.channelPost);
			});
		}

		actionRow->sizeValue() | rpl::on_next([=](QSize sz) {
			const auto gap = Px(8);
			if (secondaryBtn) {
				const auto secW = secondaryBtn->idealWidth();
				const auto priW = std::max(Px(120), sz.width() - secW - gap);
				primaryBtn->setGeometry(0, 0, priW, sz.height());
				secondaryBtn->setGeometry(priW + gap, 0, secW, sz.height());
			} else {
				primaryBtn->setGeometry(0, 0, sz.width(), sz.height());
			}
		}, actionRow->lifetime());

		// Trust, compatibility & category chips
		const auto chipsWidget = body->add(
			object_ptr<Ui::RpWidget>(body),
			style::margins(sidePad, 0, sidePad, Px(10)));
		chipsWidget->setFixedHeight(Px(28));
		chipsWidget->paintRequest() | rpl::on_next([=] {
			QPainter p(chipsWidget);
			p.setRenderHint(QPainter::Antialiasing, true);
			const auto tokens = Exd::Md3::CurrentSurfaceTokens();
			auto font = st::semiboldFont->f;
			font.setPixelSize(Px(11));
			font.setWeight(QFont::Medium);
			p.setFont(font);
			const auto fm = QFontMetrics(font);

			struct ChipSpec {
				QString text;
				QColor bg;
				QColor fg;
			};
			std::vector<ChipSpec> chips;
			const auto [riskBg, riskFg] = RiskPillColors(pl);
			chips.push_back({ RiskCompactLabel(pl, isRu), riskBg, riskFg });

			const auto compatTag = (pl.status == u"library"_q)
				? Tr(isRu, u"Library"_q, u"\u0411\u0438\u0431\u043B\u0438\u043E\u0442\u0435\u043A\u0430"_q)
				: (pl.status == u"android"_q)
				? u"Android"_q
				: Tr(isRu, u"Desktop"_q, u"\u0414\u043B\u044F \u041F\u041A"_q);
			chips.push_back({ compatTag, tokens.surfaceContainerHigh, tokens.onSurface });
			if (pl.openSource) {
				chips.push_back({ u"Open Source"_q, tokens.surfaceContainerHigh, tokens.onSurfaceVariant });
			}
			if (!pl.minVersion.isEmpty()
				&& CompareVersions(QString::fromLatin1(kDesktopCompatVersion), pl.minVersion) < 0) {
				auto warnBg = QColor(0xF2, 0x99, 0x00, 44);
				chips.push_back({
					Tr(isRu, u"Needs v"_q, u"\u041D\u0443\u0436\u043D\u0430 v"_q) + pl.minVersion,
					warnBg,
					ThemeStatusColor(QColor(0xE3, 0x74, 0x00), tokens.surface),
				});
			}
			for (const auto &cat : pl.categories) {
				if (chips.size() >= 6) break;
				if (cat.compare(u"OpenSource"_q, Qt::CaseInsensitive) == 0) continue;
				chips.push_back({ cat, tokens.surfaceContainerLow, tokens.onSurfaceVariant });
			}

			double x = 0.0;
			const auto h = double(Px(24));
			const auto gap = double(Px(6));
			for (const auto &ch : chips) {
				const auto w = double(fm.horizontalAdvance(ch.text) + Px(16));
				if (x + w > chipsWidget->width() && x > 0) {
					break;
				}
				const auto rect = QRectF(x, 2, w, h);
				p.setPen(Qt::NoPen);
				p.setBrush(ch.bg);
				p.drawRoundedRect(rect, h / 2.0, h / 2.0);
				p.setPen(ch.fg);
				p.drawText(rect, Qt::AlignCenter, ch.text);
				x += w + gap;
			}
		}, chipsWidget->lifetime());

		if (!pl.description.isEmpty()) {
			const auto descCard = Exd::Md3::AddCard(body, 10);
			descCard->add(
				object_ptr<Ui::FlatLabel>(descCard, rpl::single(pl.description), st::boxLabel),
				style::margins(Px(14), Px(4), Px(14), Px(4)));
		}

		if (!pl.changelog.isEmpty()) {
			Exd::Md3::AddSectionLabel(
				body,
				Tr(isRu, u"What's New"_q, u"\u0427\u0442\u043E \u043D\u043E\u0432\u043E\u0433\u043E"_q));
			const auto clCard = Exd::Md3::AddCard(body, 8);
			clCard->add(
				object_ptr<Ui::FlatLabel>(clCard, rpl::single(pl.changelog), st::boxLabel),
				style::margins(Px(14), Px(4), Px(14), Px(4)));
		}

		if (!pl.dependencies.isEmpty() || !pl.requirements.isEmpty()) {
			Exd::Md3::AddSectionLabel(
				body,
				Tr(isRu, u"Dependencies & Requirements"_q, u"\u0417\u0430\u0432\u0438\u0441\u0438\u043C\u043E\u0441\u0442\u0438 \u0438 \u0442\u0440\u0435\u0431\u043E\u0432\u0430\u043D\u0438\u044F"_q));
			const auto depCard = Exd::Md3::AddCard(body, 8);
			QString depText;
			if (!pl.dependencies.isEmpty()) {
				depText += Tr(isRu, u"Plugins: "_q, u"\u041F\u043B\u0430\u0433\u0438\u043D\u044B: "_q)
					+ pl.dependencies.join(u", "_q);
			}
			if (!pl.requirements.isEmpty()) {
				if (!depText.isEmpty()) depText += u"\n"_q;
				depText += Tr(isRu, u"Libraries: "_q, u"\u0411\u0438\u0431\u043B\u0438\u043E\u0442\u0435\u043A\u0438: "_q)
					+ pl.requirements.join(u", "_q);
			}
			depCard->add(
				object_ptr<Ui::FlatLabel>(depCard, rpl::single(depText), st::boxDividerLabel),
				style::margins(Px(14), Px(4), Px(14), Px(4)));
		}

		// Installed quick actions (matching Android showInstalledOptions)
		if (isInstalled && !installedId.isEmpty()) {
			Exd::Md3::AddSectionLabel(
				body,
				Tr(isRu, u"Manage Installed"_q, u"\u0423\u043F\u0440\u0430\u0432\u043B\u0435\u043D\u0438\u0435 \u043F\u043B\u0430\u0433\u0438\u043D\u043E\u043C"_q));
			const auto manageCard = Exd::Md3::AddCard(body, 4);
			if (host.openPluginPermissions) {
				Exd::Md3::AddCardRow(
					manageCard,
					Tr(isRu, u"Permissions"_q, u"\u0420\u0430\u0437\u0440\u0435\u0448\u0435\u043D\u0438\u044F"_q),
					QString(),
					[=] {
						detBox->closeBox();
						host.openPluginPermissions(installedId, installedName);
					},
					QString(), QColor(), QColor(), false, &st::menuIconLock);
			}
			if (!pl.downloadUrl.isEmpty()) {
				Exd::Md3::AddCardRow(
					manageCard,
					Tr(isRu, u"Reinstall latest version"_q, u"\u041F\u0435\u0440\u0435\u0443\u0441\u0442\u0430\u043D\u043E\u0432\u0438\u0442\u044C \u043F\u043E\u0441\u043B\u0435\u0434\u043D\u044E\u044E \u0432\u0435\u0440\u0441\u0438\u044E"_q),
					QString(),
					[=] {
						detBox->closeBox();
						if (const auto c = weakController.get()) {
							DownloadAndInstallWithDeps(c, host, pl, catalog, installed);
						}
					},
					QString(), QColor(), QColor(), false, &st::menuIconRestore);
			}
			if (host.uninstallPlugin) {
				Exd::Md3::AddCardRow(
					manageCard,
					Tr(isRu, u"Uninstall"_q, u"\u0423\u0434\u0430\u043B\u0438\u0442\u044C"_q),
					QString(),
					[=] {
						detBox->closeBox();
						host.uninstallPlugin(installedId, onStateChanged);
					},
					QString(), QColor(), QColor(), false, &st::menuIconDeleteAttention);
			}
		}

		// Version history picker
		if (!pl.versions.empty()) {
			Exd::Md3::AddSectionLabel(
				body,
				Tr(isRu, u"Other Versions"_q, u"\u0414\u0440\u0443\u0433\u0438\u0435 \u0432\u0435\u0440\u0441\u0438\u0438"_q));
			const auto verCard = Exd::Md3::AddCard(body, 4);
			const auto limit = std::min<int>(int(pl.versions.size()), 12);
			for (int i = 0; i < limit; ++i) {
				const auto ver = pl.versions[size_t(i)];
				const auto verTitle = ver.version.isEmpty()
					? ver.name
					: (u"v"_q + ver.version);
				const auto verSub = ver.repoTitle.isEmpty() ? ver.sourceChannel : ver.repoTitle;
				Exd::Md3::AddCardRow(
					verCard,
					verTitle,
					verSub,
					[=] {
						detBox->closeBox();
						if (const auto c = weakController.get()) {
							if (!ver.downloadUrl.isEmpty()) {
								DownloadAndInstallWithDeps(c, host, ver, catalog, installed);
							} else if (!ver.channelPost.isEmpty()) {
								UrlClickHandler::Open(ver.channelPost);
							}
						}
					},
					Tr(isRu, u"Install"_q, u"\u0423\u0441\u0442\u0430\u043D\u043E\u0432\u0438\u0442\u044C"_q));
			}
		}

		// Security & source info card
		{
			const auto secCard = Exd::Md3::AddCard(body, 8);
			QString secText = Tr(isRu, u"Source: "_q, u"\u0418\u0441\u0442\u043E\u0447\u043D\u0438\u043A: "_q)
				+ (pl.repoTitle.isEmpty() ? pl.sourceChannel : pl.repoTitle);
			secText += u"\n"_q + (pl.verifiedSigned
				? Tr(isRu,
					u"Signature: Verified (Ed25519)"_q,
					u"\u041F\u043E\u0434\u043F\u0438\u0441\u044C: \u043F\u043E\u0434\u0442\u0432\u0435\u0440\u0436\u0434\u0435\u043D\u0430 (Ed25519)"_q)
				: Tr(isRu,
					u"Verification: PluginGuard static scan on install"_q,
					u"\u041F\u0440\u043E\u0432\u0435\u0440\u043A\u0430: \u0441\u0442\u0430\u0442\u0438\u0447\u0435\u0441\u043A\u0438\u0439 \u0430\u043D\u0430\u043B\u0438\u0437 PluginGuard \u043F\u0440\u0438 \u0443\u0441\u0442\u0430\u043D\u043E\u0432\u043A\u0435"_q));
			if (!pl.sha256.isEmpty()) {
				secText += u"\nSHA-256: "_q + pl.sha256.left(16) + u"..."_q;
			}
			secCard->add(
				object_ptr<Ui::FlatLabel>(secCard, rpl::single(secText), st::boxDividerLabel),
				style::margins(Px(14), Px(4), Px(14), Px(4)));
		}

		Ui::AddSkip(body, Px(4));
		detBox->addButton(tr::lng_close(), [=] { detBox->closeBox(); });
	}));
}

void ShowPageSizeBox(
		not_null<Window::SessionController*> controller,
		const StoreHost &host,
		Fn<void()> onSaved) {
	const auto isRu = IsRuLocale();
	ShowBoxViaHost(controller, host, Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(Tr(
			isRu,
			u"Plugins Per Page"_q,
			u"\u041F\u043B\u0430\u0433\u0438\u043D\u043E\u0432 \u043D\u0430 \u0441\u0442\u0440\u0430\u043D\u0438\u0446\u0435"_q)));
		const auto field = box->addRow(
			object_ptr<Ui::InputField>(
				box,
				st::defaultInputField,
				rpl::single(u"1 - 100"_q),
				QString::number(CurrentConfig().pageSize)));
		box->setFocusCallback([=] { field->setFocusFast(); });
		const auto save = [=] {
			bool ok = false;
			const auto val = field->getLastText().trimmed().toInt(&ok);
			if (!ok) {
				field->showError();
				return;
			}
			EnsureLoaded();
			State().config.pageSize = std::clamp(val, kMinPageSize, kMaxPageSize);
			SaveState();
			box->closeBox();
			if (onSaved) onSaved();
		};
		field->submits() | rpl::on_next(save, field->lifetime());
		box->addButton(tr::lng_settings_save(), save);
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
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
					if (!cParam.isEmpty()) clean = cParam;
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
	if (qIdx >= 0) clean = clean.left(qIdx);
	const auto sIdx = clean.indexOf('/');
	if (sIdx >= 0) clean = clean.left(sIdx);
	return clean.trimmed();
}

QString BuildRepoShareLink(const QString &channelOrId) {
	const auto clean = ParseChannelInput(channelOrId);
	if (clean.isEmpty()) {
		return {};
	}
	return u"https://t.me/MoltenPluginRepo?c="_q + clean;
}

bool IsValidJsonRepoUrl(const QString &rawUrl) {
	return !NormalizeJsonRepoUrl(rawUrl).isEmpty();
}

QString NormalizeJsonRepoUrl(const QString &rawUrl) {
	const auto trimmed = rawUrl.trimmed();
	if (trimmed.isEmpty() || trimmed.size() > kMaxRepoUrlLength) {
		return {};
	}
	for (const auto ch : trimmed) {
		const auto u = ch.unicode();
		if (u <= 0x20 || u == 0x7F) {
			return {};
		}
	}
	const auto url = QUrl(trimmed);
	if (!url.isValid()) {
		return {};
	}
	if (url.scheme().compare(u"https"_q, Qt::CaseInsensitive) != 0) {
		return {};
	}
	if (url.host().isEmpty() || !url.userInfo().isEmpty()) {
		return {};
	}
	return trimmed;
}

QString NormalizeSha256(const QString &raw) {
	const auto lower = raw.trimmed().toLower();
	if (lower.size() != 64) {
		return {};
	}
	for (const auto ch : lower) {
		const auto u = ch.unicode();
		const auto hex = (u >= '0' && u <= '9') || (u >= 'a' && u <= 'f');
		if (!hex) {
			return {};
		}
	}
	return lower;
}

bool IsSafeEntryPath(const QString &path) {
	if (path.isEmpty() || path.size() > kMaxRepoUrlLength) {
		return false;
	}
	for (const auto ch : path) {
		const auto u = ch.unicode();
		if (u < 0x20 || u == 0x7F) {
			return false;
		}
	}
	if (path.contains(u"://"_q)) {
		return IsValidJsonRepoUrl(path);
	}
	if (path.startsWith('/') || path.startsWith('\\')) {
		return false;
	}
	for (const auto &seg : path.split(QRegularExpression(u"[/\\\\]"_q))) {
		if (seg == u".."_q) {
			return false;
		}
	}
	return true;
}

std::vector<RepoSource> Sources() {
	EnsureLoaded();
	const auto &st = State();
	std::vector<RepoSource> result;
	const auto verifiedId = QString::fromLatin1(kDefaultVerifiedStoreUrl);
	if (!st.removedIds.contains(verifiedId, Qt::CaseInsensitive)) {
		result.push_back({
			.id = verifiedId,
			.title = u"Verified Plugin Store"_q,
			.username = QString(),
			.isJsonRepo = true,
			.isCustom = false,
			.enabled = !st.disabledIds.contains(verifiedId, Qt::CaseInsensitive),
		});
	}
	const auto communityId = QString::fromLatin1(kCommunityCatalogUrl);
	if (!st.removedIds.contains(communityId, Qt::CaseInsensitive)) {
		result.push_back({
			.id = communityId,
			.title = u"MoltenGram Community Catalog"_q,
			.username = QString(),
			.isJsonRepo = true,
			.isCustom = false,
			.enabled = !st.disabledIds.contains(communityId, Qt::CaseInsensitive),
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
	QString id;
	if (isJson) {
		id = NormalizeJsonRepoUrl(trimmed);
		if (id.isEmpty()) {
			return false;
		}
	} else {
		id = ParseChannelInput(trimmed);
		if (id.isEmpty() || id.contains('/') || id.contains('?')) {
			return false;
		}
	}

	st.removedIds.removeAll(id);
	st.disabledIds.removeAll(id);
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

StoreConfig CurrentConfig() {
	EnsureLoaded();
	return State().config;
}

void ClearCatalogCache() {
	QFile::remove(CachePath());
	State().cachedCatalog.clear();
}

int CachedUpdatesCount() {
	EnsureLoaded();
	auto &st = State();
	if (st.cachedCatalog.empty()) {
		st.cachedCatalog = LoadCatalogCache();
	}
	return CountUpdatesIn(st.cachedCatalog, LoadInstalledPlugins());
}

void CheckUpdatesSilently(Fn<void(int count)> done) {
	EnsureLoaded();
	if (!State().config.autoUpdateCheck) {
		if (done) done(CachedUpdatesCount());
		return;
	}
	FetchJsonCatalogs([done = std::move(done)](std::vector<CatalogPlugin> plugins) {
		if (!plugins.empty()) {
			State().cachedCatalog = plugins;
		}
		if (done) {
			done(CountUpdatesIn(State().cachedCatalog, LoadInstalledPlugins()));
		}
	});
}

void FetchJsonCatalogs(Fn<void(std::vector<CatalogPlugin>)> done) {
	EnsureLoaded();
	const auto hideOld = State().config.hideOldVersions;
	const auto sources = Sources();
	std::vector<RepoSource> jsonSources;
	for (const auto &s : sources) {
		if (s.enabled && s.isJsonRepo) {
			jsonSources.push_back(s);
		}
	}
	if (jsonSources.empty()) {
		if (done) done({});
		return;
	}
	struct Batch {
		int remaining = 0;
		bool hideOld = true;
		std::vector<CatalogPlugin> plugins;
		Fn<void(std::vector<CatalogPlugin>)> done;
	};
	const auto batch = std::make_shared<Batch>();
	batch->remaining = int(jsonSources.size());
	batch->hideOld = hideOld;
	batch->done = std::move(done);

	for (const auto &src : jsonSources) {
		FetchUrlWithMirrors(
			ExpandMirrorUrls(src.id),
			kMaxRepoJsonBytes,
			[=](QByteArray data, QString error) {
				if (error.isEmpty() && !data.isEmpty()) {
					auto parsed = ParseCatalogJson(data, src);
					for (auto &item : parsed) {
						batch->plugins.push_back(std::move(item));
					}
				}
				if (--batch->remaining <= 0) {
					auto merged = MergeCatalogPlugins(std::move(batch->plugins), batch->hideOld);
					if (!merged.empty()) {
						State().cachedCatalog = merged;
						SaveCatalogCache(merged);
					}
					if (batch->done) {
						batch->done(std::move(merged));
					}
				}
			});
	}
}

void ShowStoreSettingsBox(
		not_null<Window::SessionController*> controller,
		StoreHost host,
		Fn<void()> onChanged) {
	EnsureLoaded();
	const auto isRu = IsRuLocale();
	const auto weakController = base::make_weak(controller);
	ShowBoxViaHost(controller, host, Box([=](not_null<Ui::GenericBox*> box) {
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(Tr(
			isRu,
			u"Store Settings"_q,
			u"\u041D\u0430\u0441\u0442\u0440\u043E\u0439\u043A\u0438 \u043C\u0430\u0433\u0430\u0437\u0438\u043D\u0430"_q)));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		const auto weakBox = base::make_weak(box.get());
		const auto notify = [=] {
			SaveState();
			if (onChanged) onChanged();
		};

		// Catalog & Search preferences (Android PluginStoreSettingsActivity parity)
		Exd::Md3::AddSectionLabel(
			content,
			Tr(isRu, u"Catalog & Search"_q, u"\u041A\u0430\u0442\u0430\u043B\u043E\u0433 \u0438 \u043F\u043E\u0438\u0441\u043A"_q));
		const auto prefsCard = Exd::Md3::AddCard(content);
		Exd::Md3::AddCardToggle(
			prefsCard,
			Tr(isRu, u"Hide old versions"_q, u"\u0421\u043A\u0440\u044B\u0432\u0430\u0442\u044C \u0441\u0442\u0430\u0440\u044B\u0435 \u0432\u0435\u0440\u0441\u0438\u0438"_q),
			State().config.hideOldVersions,
			[=](bool v) {
				State().config.hideOldVersions = v;
				notify();
			});
		Exd::Md3::AddCardToggle(
			prefsCard,
			Tr(isRu, u"Show closed-source plugins"_q, u"\u041F\u043E\u043A\u0430\u0437\u044B\u0432\u0430\u0442\u044C \u043F\u043B\u0430\u0433\u0438\u043D\u044B \u0441 \u0437\u0430\u043A\u0440\u044B\u0442\u044B\u043C \u043A\u043E\u0434\u043E\u043C"_q),
			State().config.showClosedSource,
			[=](bool v) {
				State().config.showClosedSource = v;
				notify();
			});
		Exd::Md3::AddCardToggle(
			prefsCard,
			Tr(isRu, u"Deep search (descriptions)"_q, u"\u0413\u043B\u0443\u0431\u043E\u043A\u0438\u0439 \u043F\u043E\u0438\u0441\u043A (\u043F\u043E \u043E\u043F\u0438\u0441\u0430\u043D\u0438\u044E)"_q),
			State().config.deepSearch,
			[=](bool v) {
				State().config.deepSearch = v;
				notify();
			});
		Exd::Md3::AddCardToggle(
			prefsCard,
			Tr(isRu, u"Check for updates automatically"_q, u"\u0410\u0432\u0442\u043E\u043F\u0440\u043E\u0432\u0435\u0440\u043A\u0430 \u043E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u0439"_q),
			State().config.autoUpdateCheck,
			[=](bool v) {
				State().config.autoUpdateCheck = v;
				notify();
			});
		Exd::Md3::AddCardRow(
			prefsCard,
			Tr(isRu, u"Plugins per page"_q, u"\u041F\u043B\u0430\u0433\u0438\u043D\u043E\u0432 \u043D\u0430 \u0441\u0442\u0440\u0430\u043D\u0438\u0446\u0435"_q),
			Tr(isRu, u"Range: 1 - 100"_q, u"\u0414\u0438\u0430\u043F\u0430\u0437\u043E\u043D: 1 - 100"_q),
			[=] {
				if (const auto c = weakController.get()) {
					ShowPageSizeBox(c, host, onChanged);
				}
			},
			QString::number(State().config.pageSize));

		// Sources & Repositories
		Exd::Md3::AddSectionLabel(
			content,
			Tr(isRu, u"Sources & Repositories"_q, u"\u0418\u0441\u0442\u043E\u0447\u043D\u0438\u043A\u0438 \u0438 \u0440\u0435\u043F\u043E\u0437\u0438\u0442\u043E\u0440\u0438\u0438"_q));
		const auto inputCard = Exd::Md3::AddCard(content, 6);
		const auto addField = inputCard->add(
			object_ptr<Ui::InputField>(
				inputCard,
				st::defaultInputField,
				rpl::single(Tr(
					isRu,
					u"@channel, t.me/MoltenPluginRepo?c=..., or https JSON URL"_q,
					u"@channel, t.me/MoltenPluginRepo?c=... \u0438\u043B\u0438 https JSON URL"_q))),
			style::margins(Px(14), Px(4), Px(14), Px(6)));

		const auto listCard = Exd::Md3::AddCard(content);
		const auto weakList = QPointer<Ui::VerticalLayout>(listCard);
		const auto rebuild = box->lifetime().make_state<Fn<void()>>();

		*rebuild = [=] {
			if (!weakBox || !weakList) {
				return;
			}
			weakList->clear();
			for (const auto &src : Sources()) {
				const auto subtitle = src.isJsonRepo
					? u"HTTPS JSON"_q
					: (src.username.isEmpty() ? QString() : (u"@"_q + src.username));
				const auto label = (src.title.isEmpty() ? src.id : src.title)
					+ (subtitle.isEmpty() ? QString() : (u" \u00B7 "_q + subtitle));
				const auto btn = weakList->add(
					object_ptr<Ui::SettingsButton>(
						weakList,
						rpl::single(label),
						st::settingsButtonNoIcon));
				btn->toggleOn(rpl::single(src.enabled));
				btn->toggledChanges() | rpl::on_next([=](bool value) {
					SetSourceEnabled(src.id, value);
					if (onChanged) onChanged();
				}, btn->lifetime());
				btn->setClickedCallback([=] {
					const auto strong = weakController.get();
					if (!strong) {
						return;
					}
					ShowBoxViaHost(strong, host, Box([=](not_null<Ui::GenericBox*> actBox) {
						actBox->setTitle(rpl::single(src.title.isEmpty() ? src.id : src.title));
						if (!src.isJsonRepo && !src.username.isEmpty()) {
							actBox->addButton(rpl::single(Tr(
								isRu,
								u"Open Channel"_q,
								u"\u041E\u0442\u043A\u0440\u044B\u0442\u044C \u043A\u0430\u043D\u0430\u043B"_q)), [=] {
								actBox->closeBox();
								UrlClickHandler::Open(u"https://t.me/"_q + src.username);
							});
							actBox->addButton(rpl::single(Tr(
								isRu,
								u"Copy Link"_q,
								u"\u0421\u0441\u044B\u043B\u043A\u0430"_q)), [=] {
								if (const auto cb = QGuiApplication::clipboard()) {
									cb->setText(BuildRepoShareLink(src.username));
								}
								actBox->closeBox();
								if (const auto c = weakController.get()) {
									c->showToast(Tr(
										isRu,
										u"Repo link copied"_q,
										u"\u0421\u0441\u044B\u043B\u043A\u0430 \u0441\u043A\u043E\u043F\u0438\u0440\u043E\u0432\u0430\u043D\u0430"_q));
								}
							});
						}
						actBox->addButton(tr::lng_box_delete(), [=] {
							actBox->closeBox();
							RemoveSource(src.id);
							if (onChanged) onChanged();
							if (weakBox && *rebuild) (*rebuild)();
						}, st::attentionBoxButton);
						actBox->addLeftButton(tr::lng_cancel(), [=] { actBox->closeBox(); });
					}));
				});
			}
			weakList->resizeToWidth(weakBox->width());
		};
		(*rebuild)();

		// Maintenance
		Exd::Md3::AddSectionLabel(
			content,
			Tr(isRu, u"Maintenance"_q, u"\u041E\u0431\u0441\u043B\u0443\u0436\u0438\u0432\u0430\u043D\u0438\u0435"_q));
		const auto maintCard = Exd::Md3::AddCard(content, 4);
		Exd::Md3::AddCardRow(
			maintCard,
			Tr(isRu, u"Clear catalog cache"_q, u"\u041E\u0447\u0438\u0441\u0442\u0438\u0442\u044C \u043A\u044D\u0448 \u043A\u0430\u0442\u0430\u043B\u043E\u0433\u0430"_q),
			Tr(isRu, u"Removes cached plugin index and forces refresh"_q, u"\u0423\u0434\u0430\u043B\u044F\u0435\u0442 \u043B\u043E\u043A\u0430\u043B\u044C\u043D\u044B\u0439 \u0438\u043D\u0434\u0435\u043A\u0441 \u0438 \u043E\u0431\u043D\u043E\u0432\u043B\u044F\u0435\u0442 \u0441\u043F\u0438\u0441\u043E\u043A"_q),
			[=] {
				ClearCatalogCache();
				if (const auto c = weakController.get()) {
					c->showToast(Tr(
						isRu,
						u"Catalog cache cleared"_q,
						u"\u041A\u044D\u0448 \u043A\u0430\u0442\u0430\u043B\u043E\u0433\u0430 \u043E\u0447\u0438\u0449\u0435\u043D"_q));
				}
				if (onChanged) onChanged();
			},
			QString(), QColor(), QColor(), false, &st::menuIconDeleteAttention);
		Exd::Md3::AddCardRow(
			maintCard,
			Tr(isRu, u"Reset default sources"_q, u"\u0421\u0431\u0440\u043E\u0441\u0438\u0442\u044C \u0438\u0441\u0442\u043E\u0447\u043D\u0438\u043A\u0438 \u043F\u043E \u0443\u043C\u043E\u043B\u0447\u0430\u043D\u0438\u044E"_q),
			QString(),
			[=] {
				ResetDefaultSources();
				if (onChanged) onChanged();
				if (weakBox && *rebuild) (*rebuild)();
			},
			QString(), QColor(), QColor(), false, &st::menuIconRestore);

		Ui::AddSkip(content, Px(8));
		box->addButton(rpl::single(Tr(
			isRu,
			u"Add Source"_q,
			u"\u0414\u043E\u0431\u0430\u0432\u0438\u0442\u044C"_q)), [=] {
			const auto raw = addField->getLastText().trimmed();
			if (!AddSource(raw)) {
				addField->showError();
				if (const auto c = weakController.get()) {
					c->showToast(Tr(
						isRu,
						u"Enter a valid @channel or https:// JSON URL"_q,
						u"\u0423\u043A\u0430\u0436\u0438\u0442\u0435 \u043A\u043E\u0440\u0440\u0435\u043A\u0442\u043D\u044B\u0439 @channel \u0438\u043B\u0438 https:// JSON URL"_q));
				}
				return;
			}
			addField->setText(QString());
			if (onChanged) onChanged();
			if (weakBox && *rebuild) (*rebuild)();
		});
		box->addLeftButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowReposBox(not_null<Window::SessionController*> controller) {
	ShowStoreSettingsBox(controller);
}

object_ptr<Ui::RpWidget> CreateStorePage(
		not_null<QWidget*> parent,
		not_null<Window::SessionController*> controller,
		StoreHost host) {
	EnsureLoaded();
	auto page = object_ptr<Ui::RpWidget>(parent);
	const auto rawPage = page.data();
	const auto isRu = IsRuLocale();
	const auto weakController = base::make_weak(controller);

	rawPage->paintRequest() | rpl::on_next([=] {
		QPainter p(rawPage);
		p.fillRect(rawPage->rect(), st::boxBg);
	}, rawPage->lifetime());

	struct StoreUiState {
		std::vector<CatalogPlugin> plugins;
		std::vector<InstalledPluginInfo> installed;
		StoreFilter filter = StoreFilter::All;
		SortMode sortMode = SortMode(State().config.sortMode);
		int pageLimit = std::clamp(State().config.pageSize, kMinPageSize, kMaxPageSize);
		bool loading = false;
		bool failed = false;
		base::unique_qptr<Ui::PopupMenu> sortMenu;
	};
	const auto uiState = rawPage->lifetime().make_state<StoreUiState>();
	uiState->installed = LoadInstalledPlugins();
	uiState->plugins = !State().cachedCatalog.empty()
		? State().cachedCatalog
		: LoadCatalogCache();

	// 1. Sticky Header (Back button + Title + Sort + Settings + Refresh)
	const auto header = Ui::CreateChild<Ui::RpWidget>(rawPage);
	header->setFixedHeight(Px(56));
	Ui::AbstractButton *backBtn = nullptr;
	if (host.onBack) {
		backBtn = Ui::CreateChild<Ui::AbstractButton>(header);
		backBtn->resize(Px(38), Px(38));
		backBtn->setCursor(style::cur_pointer);
		backBtn->paintRequest() | rpl::on_next([=] {
			QPainter p(backBtn);
			p.setRenderHint(QPainter::Antialiasing, true);
			if (backBtn->isOver()) {
				const auto tokens = Exd::Md3::CurrentSurfaceTokens();
				p.setPen(Qt::NoPen);
				p.setBrush(tokens.surfaceContainerHigh);
				p.drawEllipse(backBtn->rect());
			}
			st::infoTopBarBackIcon.paintInCenter(p, backBtn->rect());
		}, backBtn->lifetime());
		backBtn->setClickedCallback(host.onBack);
		backBtn->show();
	}
	const auto titleLabel = Ui::CreateChild<Ui::FlatLabel>(
		header,
		rpl::single(Tr(isRu, u"Plugin Store"_q, u"\u041C\u0430\u0433\u0430\u0437\u0438\u043D \u043F\u043B\u0430\u0433\u0438\u043D\u043E\u0432"_q)),
		st::exdUpdateCardTitle);
	titleLabel->setTextColorOverride(st::windowFg->c);
	titleLabel->show();

	const auto sortBtn = Ui::CreateChild<PillButton>(
		header,
		Tr(isRu, u"Sort"_q, u"\u0421\u043E\u0440\u0442\u0438\u0440\u043E\u0432\u043A\u0430"_q),
		false,
		false,
		32);
	const auto settingsBtn = Ui::CreateChild<PillButton>(
		header,
		Tr(isRu, u"Settings"_q, u"\u041D\u0430\u0441\u0442\u0440\u043E\u0439\u043A\u0438"_q),
		false,
		false,
		32,
		&st::menuIconSettings);
	const auto refreshBtn = Ui::CreateChild<PillButton>(
		header,
		Tr(isRu, u"Refresh"_q, u"\u041E\u0431\u043D\u043E\u0432\u0438\u0442\u044C"_q),
		false,
		false,
		32,
		&st::menuIconRestore);
	sortBtn->show();
	settingsBtn->show();
	refreshBtn->show();

	// 2. Sticky Borderless Search Pill
	const auto searchHost = Ui::CreateChild<Ui::RpWidget>(rawPage);
	searchHost->setFixedHeight(Px(40));
	searchHost->paintRequest() | rpl::on_next([=] {
		QPainter p(searchHost);
		p.setRenderHint(QPainter::Antialiasing, true);
		const auto tokens = Exd::Md3::CurrentSurfaceTokens();
		const auto r = QRectF(searchHost->rect());
		p.setPen(Qt::NoPen);
		p.setBrush(tokens.surfaceContainerHigh);
		p.drawRoundedRect(r, r.height() / 2.0, r.height() / 2.0);
		st::menuIconSearch.paint(
			p,
			Px(12),
			(searchHost->height() - st::menuIconSearch.height()) / 2,
			searchHost->width(),
			tokens.onSurfaceVariant);
	}, searchHost->lifetime());
	const auto searchField = Ui::CreateChild<Ui::InputField>(
		searchHost,
		st::defaultMultiSelectSearchField,
		rpl::single(Tr(
			isRu,
			u"Search plugins, authors, tags..."_q,
			u"\u041F\u043E\u0438\u0441\u043A \u043F\u043B\u0430\u0433\u0438\u043D\u043E\u0432, \u0430\u0432\u0442\u043E\u0440\u043E\u0432, \u0442\u0435\u0433\u043E\u0432..."_q)));
	searchField->show();
	const auto clearSearchBtn = Ui::CreateChild<PillButton>(
		searchHost,
		Tr(isRu, u"Clear"_q, u"\u0421\u0431\u0440\u043E\u0441"_q),
		false,
		false,
		26);
	clearSearchBtn->hide();
	clearSearchBtn->setClickedCallback([=] {
		searchField->setText(QString());
		searchField->setFocusFast();
	});

	// 3. Sticky Single-Row Category Chip Strip
	const auto chipStrip = Ui::CreateChild<ChipStripWidget>(rawPage);
	chipStrip->show();

	// 4. Internal ScrollArea (keeps header/search/chips permanently pinned!)
	const auto scroll = Ui::CreateChild<Ui::ScrollArea>(rawPage, st::defaultSolidScroll);
	const auto bodyWrap = scroll->setOwnedWidget(object_ptr<Ui::VerticalLayout>(scroll));
	scroll->show();

	const auto weakPage = QPointer<Ui::RpWidget>(rawPage);
	const auto weakBody = QPointer<Ui::VerticalLayout>(bodyWrap);
	const auto weakStrip = QPointer<ChipStripWidget>(chipStrip);
	const auto rebuild = rawPage->lifetime().make_state<Fn<void()>>();
	const auto rebuildChips = rawPage->lifetime().make_state<Fn<void()>>();
	const auto fetchCatalog = rawPage->lifetime().make_state<Fn<void()>>();

	const auto layoutAll = [=] {
		const auto size = rawPage->size();
		if (size.width() <= 0 || size.height() <= 0) {
			return;
		}
		header->setGeometry(0, 0, size.width(), Px(56));
		const auto sidePad = Px(20);
		auto right = size.width() - sidePad;
		const auto btnY = (Px(56) - refreshBtn->height()) / 2;
		refreshBtn->move(right - refreshBtn->idealWidth(), btnY);
		right = refreshBtn->x() - Px(6);
		settingsBtn->move(right - settingsBtn->idealWidth(), btnY);
		right = settingsBtn->x() - Px(6);
		sortBtn->move(right - sortBtn->idealWidth(), btnY);
		right = sortBtn->x() - Px(12);
		auto titleLeft = sidePad;
		if (backBtn) {
			backBtn->move(Px(8), (Px(56) - backBtn->height()) / 2);
			titleLeft = backBtn->x() + backBtn->width() + Px(8);
		}
		titleLabel->resizeToWidth(std::max(Px(80), right - titleLeft));
		titleLabel->move(titleLeft, (Px(56) - titleLabel->height()) / 2);

		const auto contentW = std::min(size.width() - sidePad * 2, Px(1100));
		const auto contentX = (size.width() - contentW) / 2;
		searchHost->setGeometry(contentX, Px(58), contentW, Px(40));
		const auto clearW = clearSearchBtn->isVisible() ? (clearSearchBtn->idealWidth() + Px(8)) : 0;
		searchField->setGeometry(
			Px(38),
			std::max(0, (Px(40) - searchField->height()) / 2),
			std::max(40, contentW - Px(50) - clearW),
			searchField->height());
		if (clearSearchBtn->isVisible()) {
			clearSearchBtn->move(
				contentW - clearSearchBtn->idealWidth() - Px(8),
				(Px(40) - clearSearchBtn->height()) / 2);
		}
		chipStrip->setGeometry(contentX, Px(106), contentW, Px(36));
		const auto scrollTop = Px(148);
		scroll->setGeometry(contentX, scrollTop, contentW, std::max(0, size.height() - scrollTop));
		bodyWrap->resizeToWidth(contentW);
	};

	*rebuildChips = [=] {
		if (!weakPage || !weakStrip) {
			return;
		}
		const auto updatesCount = CountUpdatesIn(uiState->plugins, uiState->installed);
		if (host.updatesCountChanged) {
			host.updatesCountChanged(updatesCount);
		}
		weakStrip->clearChips();
		const auto showClosed = CurrentConfig().showClosedSource;
		const auto updLabel = Tr(isRu, u"Updates"_q, u"\u041E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u044F"_q)
			+ (updatesCount > 0 ? (u" ("_q + QString::number(updatesCount) + u")"_q) : QString());
		struct ChipDef {
			StoreFilter id;
			QString label;
		};
		std::vector<ChipDef> defs = {
			{ StoreFilter::All, Tr(isRu, u"All"_q, u"\u0412\u0441\u0435"_q) },
			{ StoreFilter::Updates, updLabel },
		};
		if (showClosed) {
			defs.push_back({ StoreFilter::OpenSource, u"Open Source"_q });
		}
		defs.push_back({ StoreFilter::Ui, u"UI"_q });
		defs.push_back({ StoreFilter::Tweaks, Tr(isRu, u"Tweaks"_q, u"\u0422\u0432\u0438\u043A\u0438"_q) });
		defs.push_back({ StoreFilter::Tools, Tr(isRu, u"Tools"_q, u"\u0418\u043D\u0441\u0442\u0440\u0443\u043C\u0435\u043D\u0442\u044B"_q) });
		defs.push_back({ StoreFilter::Media, Tr(isRu, u"Media"_q, u"\u041C\u0435\u0434\u0438\u0430"_q) });
		defs.push_back({ StoreFilter::Chats, Tr(isRu, u"Chats"_q, u"\u0427\u0430\u0442\u044B"_q) });
		defs.push_back({ StoreFilter::Dev, u"Dev"_q });
		defs.push_back({ StoreFilter::Channels, Tr(isRu, u"Channels"_q, u"\u041A\u0430\u043D\u0430\u043B\u044B"_q) });

		for (const auto &d : defs) {
			weakStrip->addChip(d.label, uiState->filter == d.id, [=] {
				if (uiState->filter != d.id) {
					uiState->filter = d.id;
					uiState->pageLimit = std::clamp(CurrentConfig().pageSize, kMinPageSize, kMaxPageSize);
					if (*rebuildChips) (*rebuildChips)();
					if (*rebuild) (*rebuild)();
				}
			});
		}
	};

	*rebuild = [=] {
		if (!weakPage || !weakBody) {
			return;
		}
		weakBody->clear();
		const auto cfg = CurrentConfig();
		const auto needle = searchField->getLastText().trimmed();
		const auto isSearching = !needle.isEmpty();
		clearSearchBtn->setVisible(isSearching);
		const auto innerW = std::max(Px(240), scroll->width());

		// Channels tab
		if (uiState->filter == StoreFilter::Channels && !isSearching) {
			std::vector<RepoSource> channels;
			for (const auto &src : Sources()) {
				if (src.enabled && !src.isJsonRepo) {
					channels.push_back(src);
				}
			}
			const auto cols = std::max(1, std::min(3, innerW / Px(260)));
			const auto tileH = Px(62);
			const auto gap = Px(8);
			const auto rows = (int(channels.size()) + cols - 1) / cols;
			const auto gridHost = weakBody->add(
				object_ptr<Ui::RpWidget>(weakBody),
				style::margins(0, Px(6), 0, Px(12)));
			gridHost->setFixedHeight(std::max(Px(62), rows * (tileH + gap)));
			const auto colW = (innerW - gap * (cols - 1)) / cols;
			for (int i = 0; i < int(channels.size()); ++i) {
				const auto src = channels[size_t(i)];
				const auto tile = Ui::CreateChild<ChannelTile>(gridHost, src);
				tile->setGeometry((i % cols) * (colW + gap), (i / cols) * (tileH + gap), colW, tileH);
				tile->show();
				tile->setClickedCallback([=] {
					if (!src.username.isEmpty()) {
						UrlClickHandler::Open(u"https://t.me/"_q + src.username);
					}
				});
			}
			weakBody->resizeToWidth(innerW);
			layoutAll();
			return;
		}

		// Filter + fuzzy search + relevance score
		std::vector<std::pair<CatalogPlugin, int>> scored;
		scored.reserve(uiState->plugins.size());
		for (const auto &pl : uiState->plugins) {
			if (!cfg.showClosedSource && !pl.openSource) {
				continue;
			}
			if (isSearching) {
				if (uiState->filter == StoreFilter::Updates
					&& !HasPluginUpdate(pl, FindInstalled(uiState->installed, pl))) {
					continue;
				}
				if (uiState->filter == StoreFilter::OpenSource && !pl.openSource) {
					continue;
				}
				if (!MatchPluginFuzzy(pl, needle, cfg.deepSearch)) {
					continue;
				}
				scored.emplace_back(pl, ComputeSearchScore(pl, needle, cfg.deepSearch));
			} else if (MatchesFilter(pl, uiState->filter, uiState->installed)) {
				scored.emplace_back(pl, 0);
			}
		}

		std::sort(scored.begin(), scored.end(), [&](const auto &pa, const auto &pb) {
			if (isSearching && pa.second != pb.second) {
				return pa.second > pb.second;
			}
			const auto &a = pa.first;
			const auto &b = pb.first;
			switch (uiState->sortMode) {
			case SortMode::DateDesc:
				if (a.publishedAt != b.publishedAt) return a.publishedAt > b.publishedAt;
				return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
			case SortMode::DateAsc:
				if (a.publishedAt != b.publishedAt) return a.publishedAt < b.publishedAt;
				return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
			case SortMode::NameAsc:
				return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
			case SortMode::NameDesc:
				return a.name.compare(b.name, Qt::CaseInsensitive) > 0;
			case SortMode::SizeDesc:
				if (a.sizeBytes != b.sizeBytes) return a.sizeBytes > b.sizeBytes;
				return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
			case SortMode::VerifiedFirst:
			default:
				if (a.verifiedSigned != b.verifiedSigned) return a.verifiedSigned > b.verifiedSigned;
				if (!a.downloadUrl.isEmpty() != !b.downloadUrl.isEmpty()) {
					return !a.downloadUrl.isEmpty() > !b.downloadUrl.isEmpty();
				}
				return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
			}
		});

		// Updates tab "Update All" banner
		if (uiState->filter == StoreFilter::Updates && !scored.empty()) {
			std::vector<CatalogPlugin> toUpdate;
			toUpdate.reserve(scored.size());
			for (const auto &sp : scored) {
				if (!sp.first.downloadUrl.isEmpty()) {
					toUpdate.push_back(sp.first);
				}
			}
			const auto banner = weakBody->add(
				object_ptr<Ui::RpWidget>(weakBody),
				style::margins(0, Px(4), 0, Px(8)));
			banner->setFixedHeight(Px(46));
			banner->paintRequest() | rpl::on_next([=] {
				QPainter p(banner);
				p.setRenderHint(QPainter::Antialiasing, true);
				const auto tokens = Exd::Md3::CurrentSurfaceTokens();
				p.setPen(Qt::NoPen);
				p.setBrush(tokens.secondaryContainer);
				p.drawRoundedRect(banner->rect(), Px(14), Px(14));
			}, banner->lifetime());
			const auto lbl = Ui::CreateChild<Ui::FlatLabel>(
				banner,
				rpl::single(Tr(
					isRu,
					QString(u"%1 updates available"_q).arg(toUpdate.size()),
					QString(u"\u0414\u043E\u0441\u0442\u0443\u043F\u043D\u043E \u043E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u0439: %1"_q).arg(toUpdate.size()))),
				st::boxLabel);
			const auto updAllBtn = Ui::CreateChild<PillButton>(
				banner,
				Tr(isRu, u"Update All"_q, u"\u041E\u0431\u043D\u043E\u0432\u0438\u0442\u044C \u0432\u0441\u0435"_q),
				true,
				false,
				30);
			updAllBtn->setClickedCallback([=] {
				if (const auto c = weakController.get()) {
					for (const auto &item : toUpdate) {
						DownloadAndInstallWithDeps(c, host, item, uiState->plugins, uiState->installed);
					}
				}
			});
			lbl->show();
			updAllBtn->show();
			banner->sizeValue() | rpl::on_next([=](QSize sz) {
				updAllBtn->move(sz.width() - updAllBtn->idealWidth() - Px(10), (sz.height() - updAllBtn->height()) / 2);
				lbl->move(Px(14), (sz.height() - lbl->height()) / 2);
			}, banner->lifetime());
		}

		// Empty state with contextual recovery button
		if (scored.empty()) {
			const auto emptyBox = weakBody->add(
				object_ptr<Ui::RpWidget>(weakBody),
				style::margins(0, Px(48), 0, Px(48)));
			emptyBox->setFixedHeight(Px(110));
			const auto msg = uiState->loading
				? Tr(isRu, u"Loading catalog..."_q, u"\u0417\u0430\u0433\u0440\u0443\u0437\u043A\u0430 \u043A\u0430\u0442\u0430\u043B\u043E\u0433\u0430..."_q)
				: (uiState->filter == StoreFilter::Updates
					? Tr(isRu, u"All plugins are up to date"_q, u"\u0412\u0441\u0435 \u043F\u043B\u0430\u0433\u0438\u043D\u044B \u0430\u043A\u0442\u0443\u0430\u043B\u044C\u043D\u044B"_q)
					: (uiState->failed
						? Tr(isRu, u"Unable to reach plugin repositories"_q, u"\u041D\u0435 \u0443\u0434\u0430\u043B\u043E\u0441\u044C \u043F\u043E\u0434\u043A\u043B\u044E\u0447\u0438\u0442\u044C\u0441\u044F \u043A \u0440\u0435\u043F\u043E\u0437\u0438\u0442\u043E\u0440\u0438\u044F\u043C"_q)
						: Tr(isRu, u"Nothing found"_q, u"\u041D\u0438\u0447\u0435\u0433\u043E \u043D\u0435 \u043D\u0430\u0439\u0434\u0435\u043D\u043E"_q)));
			const auto lbl = Ui::CreateChild<Ui::FlatLabel>(emptyBox, rpl::single(msg), st::boxDividerLabel);
			lbl->show();
			PillButton *cta = nullptr;
			if (!uiState->loading) {
				const auto ctaLabel = isSearching
					? Tr(isRu, u"Reset Search"_q, u"\u0421\u0431\u0440\u043E\u0441\u0438\u0442\u044C \u043F\u043E\u0438\u0441\u043A"_q)
					: Tr(isRu, u"Check Again"_q, u"\u041F\u0440\u043E\u0432\u0435\u0440\u0438\u0442\u044C \u0441\u043D\u043E\u0432\u0430"_q);
				cta = Ui::CreateChild<PillButton>(emptyBox, ctaLabel, true, false, 34);
				cta->setClickedCallback([=] {
					if (isSearching) {
						searchField->setText(QString());
					} else if (*fetchCatalog) {
						(*fetchCatalog)();
					}
				});
				cta->show();
			}
			emptyBox->sizeValue() | rpl::on_next([=](QSize sz) {
				lbl->move((sz.width() - lbl->width()) / 2, Px(16));
				if (cta) {
					cta->move((sz.width() - cta->idealWidth()) / 2, Px(52));
				}
			}, emptyBox->lifetime());
			weakBody->resizeToWidth(innerW);
			layoutAll();
			return;
		}

		const auto showCount = std::min<int>(int(scored.size()), uiState->pageLimit);
		const auto openDetails = [=](const CatalogPlugin &pl) {
			if (const auto c = weakController.get()) {
				ShowPluginDetailsBox(c, host, pl, uiState->plugins, uiState->installed, [=] {
					if (!weakPage) return;
					uiState->installed = LoadInstalledPlugins();
					if (*rebuildChips) (*rebuildChips)();
					if (*rebuild) (*rebuild)();
				});
			}
		};

		if (isSearching) {
			for (int i = 0; i < showCount; ++i) {
				const auto pl = scored[size_t(i)].first;
				const auto inst = FindInstalled(uiState->installed, pl);
				const auto isInst = (inst != nullptr);
				const auto hasUpd = HasPluginUpdate(pl, inst);
				const auto row = weakBody->add(
					object_ptr<StoreListRow>(
						weakBody,
						pl,
						isInst,
						hasUpd,
						isRu,
						host.bindIcon,
						[=] {
							if (isInst && !hasUpd) {
								openDetails(pl);
							} else if (!pl.downloadUrl.isEmpty()) {
								if (const auto c = weakController.get()) {
									DownloadAndInstallWithDeps(c, host, pl, uiState->plugins, uiState->installed);
								}
							} else if (!pl.channelPost.isEmpty()) {
								UrlClickHandler::Open(pl.channelPost);
							}
						}),
					style::margins(0, 0, 0, Px(2)));
				row->setClickedCallback([=] { openDetails(pl); });
			}
		} else {
			const auto gap = Px(6);
			const auto cols = std::max(3, std::min(6, (innerW + gap) / (Px(124) + gap)));
			const auto tileW = (innerW - gap * (cols - 1)) / cols;
			const auto tileH = Px(138);
			const auto rows = (showCount + cols - 1) / cols;
			const auto gridHost = weakBody->add(
				object_ptr<Ui::RpWidget>(weakBody),
				style::margins(0, Px(4), 0, Px(4)));
			gridHost->setFixedHeight(rows * (tileH + gap));
			for (int i = 0; i < showCount; ++i) {
				const auto pl = scored[size_t(i)].first;
				const auto inst = FindInstalled(uiState->installed, pl);
				const auto tile = Ui::CreateChild<StoreGridTile>(
					gridHost,
					pl,
					inst != nullptr,
					HasPluginUpdate(pl, inst),
					isRu,
					host.bindIcon);
				tile->setGeometry((i % cols) * (tileW + gap), (i / cols) * (tileH + gap), tileW, tileH);
				tile->show();
				tile->setClickedCallback([=] { openDetails(pl); });
			}
		}

		if (int(scored.size()) > showCount) {
			const auto left = int(scored.size()) - showCount;
			const auto moreWrap = weakBody->add(
				object_ptr<Ui::RpWidget>(weakBody),
				style::margins(0, Px(10), 0, Px(6)));
			moreWrap->setFixedHeight(Px(38));
			const auto moreBtn = Ui::CreateChild<PillButton>(
				moreWrap,
				Tr(isRu, u"Show more ("_q, u"\u041F\u043E\u043A\u0430\u0437\u0430\u0442\u044C \u0435\u0449\u0451 ("_q)
					+ QString::number(left) + u")"_q,
				false,
				false,
				34);
			moreBtn->move(std::max(0, (innerW - moreBtn->idealWidth()) / 2), 2);
			moreBtn->show();
			moreBtn->setClickedCallback([=] {
				uiState->pageLimit += std::clamp(CurrentConfig().pageSize, kMinPageSize, kMaxPageSize);
				if (*rebuild) (*rebuild)();
			});
		}

		// Subtle attribution footer (replaces blocking 5s countdown dialog)
		weakBody->add(
			object_ptr<Ui::FlatLabel>(
				weakBody,
				rpl::single(Tr(
					isRu,
					u"Verified packages are checked with Ed25519; community plugins are scanned by PluginGuard on install."_q,
					u"\u041F\u0440\u043E\u0432\u0435\u0440\u0435\u043D\u043D\u044B\u0435 \u043F\u0430\u043A\u0435\u0442\u044B \u043F\u043E\u0434\u0442\u0432\u0435\u0440\u0436\u0434\u0435\u043D\u044B Ed25519; \u043F\u043B\u0430\u0433\u0438\u043D\u044B \u0441\u043E\u043E\u0431\u0449\u0435\u0441\u0442\u0432\u0430 \u043F\u0440\u043E\u0432\u0435\u0440\u044F\u044E\u0442\u0441\u044F PluginGuard."_q)),
				st::boxDividerLabel),
			style::margins(Px(4), Px(14), Px(4), Px(22)));

		weakBody->resizeToWidth(innerW);
		layoutAll();
	};

	*fetchCatalog = [=] {
		uiState->loading = true;
		uiState->failed = false;
		if (*rebuild && uiState->plugins.empty()) (*rebuild)();
		FetchJsonCatalogs([=](std::vector<CatalogPlugin> plugins) {
			if (!weakPage) return;
			uiState->loading = false;
			uiState->installed = LoadInstalledPlugins();
			if (!plugins.empty()) {
				uiState->plugins = std::move(plugins);
				uiState->failed = false;
			} else if (uiState->plugins.empty()) {
				uiState->failed = true;
			}
			if (*rebuildChips) (*rebuildChips)();
			if (*rebuild) (*rebuild)();
		});
	};

	sortBtn->setClickedCallback([=] {
		uiState->sortMenu = base::make_unique_q<Ui::PopupMenu>(sortBtn, st::popupMenuWithIcons);
		const auto pick = [=](SortMode mode) {
			uiState->sortMode = mode;
			State().config.sortMode = int(mode);
			SaveState();
			if (*rebuild) (*rebuild)();
		};
		const auto add = [&](SortMode m, QString label) {
			uiState->sortMenu->addAction(
				std::move(label),
				[=] { pick(m); },
				(uiState->sortMode == m) ? &st::menuIconSelect : nullptr);
		};
		add(SortMode::VerifiedFirst, Tr(isRu, u"Verified first"_q, u"\u0421\u043D\u0430\u0447\u0430\u043B\u0430 \u043F\u0440\u043E\u0432\u0435\u0440\u0435\u043D\u043D\u044B\u0435"_q));
		add(SortMode::DateDesc, Tr(isRu, u"Newest first"_q, u"\u0421\u043D\u0430\u0447\u0430\u043B\u0430 \u043D\u043E\u0432\u044B\u0435"_q));
		add(SortMode::DateAsc, Tr(isRu, u"Oldest first"_q, u"\u0421\u043D\u0430\u0447\u0430\u043B\u0430 \u0441\u0442\u0430\u0440\u044B\u0435"_q));
		add(SortMode::NameAsc, Tr(isRu, u"Name (A-Z)"_q, u"\u041F\u043E \u0438\u043C\u0435\u043D\u0438 (A-Z)"_q));
		add(SortMode::NameDesc, Tr(isRu, u"Name (Z-A)"_q, u"\u041F\u043E \u0438\u043C\u0435\u043D\u0438 (Z-A)"_q));
		add(SortMode::SizeDesc, Tr(isRu, u"Largest first"_q, u"\u041F\u043E \u0440\u0430\u0437\u043C\u0435\u0440\u0443"_q));
		uiState->sortMenu->popup(QCursor::pos());
	});

	settingsBtn->setClickedCallback([=] {
		if (const auto c = weakController.get()) {
			ShowStoreSettingsBox(c, host, [=] {
				if (!weakPage) return;
				uiState->pageLimit = std::clamp(CurrentConfig().pageSize, kMinPageSize, kMaxPageSize);
				if (*rebuildChips) (*rebuildChips)();
				if (*fetchCatalog) (*fetchCatalog)();
			});
		}
	});

	refreshBtn->setClickedCallback([=] {
		if (const auto c = weakController.get()) {
			c->showToast(Tr(
				isRu,
				u"Refreshing catalog..."_q,
				u"\u041E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u0435 \u043A\u0430\u0442\u0430\u043B\u043E\u0433\u0430..."_q));
		}
		if (*fetchCatalog) (*fetchCatalog)();
	});

	searchField->changes() | rpl::on_next([=] {
		uiState->pageLimit = std::clamp(CurrentConfig().pageSize, kMinPageSize, kMaxPageSize);
		if (weakPage && *rebuild) (*rebuild)();
	}, searchField->lifetime());

	Exd::Plugins::listChanges() | rpl::on_next([=] {
		if (!weakPage) return;
		uiState->installed = LoadInstalledPlugins();
		if (*rebuildChips) (*rebuildChips)();
		if (*rebuild) (*rebuild)();
	}, rawPage->lifetime());

	rawPage->sizeValue() | rpl::on_next([=](QSize) {
		layoutAll();
	}, rawPage->lifetime());

	(*rebuildChips)();
	(*rebuild)();
	if (CurrentConfig().autoUpdateCheck || uiState->plugins.empty()) {
		(*fetchCatalog)();
	}

	return page;
}

void ShowStoreBox(not_null<Window::SessionController*> controller) {
	Exd::Plugins::ShowPluginStoreWindow(controller);
}

} // namespace Exd::PluginStore
