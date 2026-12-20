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
#include "exd/exd_plugins.h"
#include "exd/exd_plugins_ui.h"
#include "lang/lang_keys.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"
#include "ui/abstract_button.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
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
#include <QtGui/QCursor>
#include <QtGui/QFontMetrics>
#include <QtGui/QGuiApplication>
#include <QtGui/QLinearGradient>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QTextOption>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <unordered_map>

namespace Exd::PluginStore {
namespace {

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

constexpr auto kDefaultKpmStoreUrl =
	"https://git.kangel.xyz/KangelPlugins/Plugins-Store/raw/branch/main/store.json";

constexpr auto kCommunityCatalogUrl =
	"https://raw.githubusercontent.com/AltSquad/MoltenGram/beta/TMessagesProj/src/main/assets/packit_plugins.json";

enum class StoreFilter : int {
	All = 0,
	Updates = 1,
	Ui = 2,
	Tweaks = 3,
	Tools = 4,
	Media = 5,
	Chats = 6,
	Dev = 7,
	Channels = 8,
};

enum class SortMode : int {
	VerifiedFirst = 0,
	NameAsc = 1,
	NameDesc = 2,
	DateDesc = 3,
};

struct InstalledPluginInfo {
	QString id;
	QString name;
	QString version;
	bool enabled = true;
};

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

[[nodiscard]] QNetworkAccessManager *StoreNetManager() {
	static const auto manager = new QNetworkAccessManager(QCoreApplication::instance());
	return manager;
}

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
	int sortMode = int(SortMode::VerifiedFirst);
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

[[nodiscard]] QString CachePath() {
	return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
		+ u"/molten_plugin_store_cache.json"_q;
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
	root.insert(u"sort_mode"_q, st.sortMode);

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
	st.sortMode = root.value(u"sort_mode"_q).toInt(int(SortMode::VerifiedFirst));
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

[[nodiscard]] QString NormalizePluginId(const QString &raw) {
	auto s = raw.trimmed().toLower();
	s.remove(QRegularExpression(u"\\.(plugin|py|eaf|elyx)$"_q));
	s.remove(QRegularExpression(u"(?:_|-|\\s+)(?:v|rel|ver)?\\s*[0-9]+(?:\\.[0-9]+)*.*$"_q));
	s.remove(QRegularExpression(u"[^a-z0-9_]"_q));
	return s;
}

[[nodiscard]] int CompareVersions(const QString &v1, const QString &v2) {
	const auto split = [](const QString &v) {
		auto clean = v.trimmed();
		if (clean.startsWith('v', Qt::CaseInsensitive)) {
			clean.remove(0, 1);
		}
		QVector<int> parts;
		for (const auto &seg : clean.split(QRegularExpression(u"[^0-9]+"_q), Qt::SkipEmptyParts)) {
			parts.push_back(seg.toInt());
		}
		return parts;
	};
	const auto a = split(v1);
	const auto b = split(v2);
	const auto n = std::max(a.size(), b.size());
	for (int i = 0; i < n; ++i) {
		const auto va = (i < a.size()) ? a[i] : 0;
		const auto vb = (i < b.size()) ? b[i] : 0;
		if (va != vb) {
			return (va < vb) ? -1 : 1;
		}
	}
	return 0;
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
		if (inst.id.compare(plugin.id, Qt::CaseInsensitive) == 0) {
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

	const auto combined = (item.name + u" "_q + item.description + u" "_q + item.categories.join(' ')).toLower();
	if (hasAny(combined, { "ui", "theme", "interface", "icon", "appearance", "folder", "drawer", "material", "glass", "blur", "color", "accent", "font" })) {
		addTag(u"UI"_q);
	}
	if (hasAny(combined, { "tweak", "custom", "hide", "disable", "bypass", "anti", "ghost", "spoof", "badge", "forward" })) {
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
	if (item.categories.isEmpty() || hasAny(combined, { "tool", "utility", "helper", "backup", "export", "calc", "qr", "hash" })) {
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
		return hasTag({ "Tweaks", "Customization", "Tweak" });
	case StoreFilter::Tools:
		return hasTag({ "Tools", "Utility", "Library" });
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

[[nodiscard]] QColor CategoryAccentColor(const QString &category, bool dark) {
	const auto tokens = Exd::Md3::CurrentSurfaceTokens();
	const auto bg = tokens.surfaceContainerHigh;
	const auto c = category.toLower();
	if (c == u"ui"_q) {
		return Exd::Md3::EnsureWcagAaBody(tokens.primary, bg);
	}
	if (c == u"tweaks"_q) {
		return ThemeStatusColor(dark ? QColor(0xD0, 0xBC, 0xFF) : QColor(0x7C, 0x4D, 0xFF), bg);
	}
	if (c == u"media"_q) {
		return ThemeStatusColor(dark ? QColor(0xF6, 0xAE, 0xA9) : QColor(0xE5, 0x39, 0x35), bg);
	}
	if (c == u"chats"_q) {
		return ThemeStatusColor(dark ? QColor(0x81, 0xC9, 0x95) : QColor(0x1E, 0x8E, 0x3E), bg);
	}
	if (c == u"dev"_q) {
		return ThemeStatusColor(dark ? QColor(0xFD, 0xD6, 0x63) : QColor(0xE3, 0x74, 0x00), bg);
	}
	return ThemeStatusColor(dark ? QColor(0x78, 0xD9, 0xEC) : QColor(0x00, 0x89, 0x7B), bg);
}

void PaintCategorySquircle(
		QPainter &p,
		const QRectF &rect,
		const QString &category,
		const QString &name,
		bool installed,
		bool hasUpdate,
		bool kpmSigned) {
	const auto tokens = Exd::Md3::CurrentSurfaceTokens();
	const auto dark = tokens.surface.lightnessF() < 0.5;
	const auto accent = CategoryAccentColor(category, dark);

	auto bgTop = accent;
	bgTop.setAlpha(dark ? 48 : 34);
	auto bgBot = accent;
	bgBot.setAlpha(dark ? 26 : 18);

	const auto radius = rect.width() * 0.27;
	const auto path = Exd::Md3::SquirclePath(rect, radius, 0.65);

	p.save();
	p.setRenderHint(QPainter::Antialiasing, true);

	// Base surface fill under translucent tint
	p.fillPath(path, tokens.surfaceContainerHigh);
	QLinearGradient grad(rect.topLeft(), rect.bottomRight());
	grad.setColorAt(0.0, bgTop);
	grad.setColorAt(1.0, bgBot);
	p.fillPath(path, grad);

	// Subtle 1px tonal outline
	auto rim = accent;
	rim.setAlpha(dark ? 55 : 42);
	p.setPen(QPen(rim, style::ConvertScaleExact(1.0)));
	p.setBrush(Qt::NoBrush);
	p.drawPath(path);

	// Crisp geometric vector glyph matching category
	const auto cx = rect.center().x();
	const auto cy = rect.center().y();
	const auto s = rect.width() * 0.22;
	const auto cat = category.toLower();

	QPen iconPen(accent, std::max(1.8, rect.width() * 0.036), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
	p.setPen(iconPen);
	p.setBrush(Qt::NoBrush);

	if (cat == u"ui"_q) {
		// Layered cards / palette blocks
		p.drawRoundedRect(QRectF(cx - s, cy - s * 0.85, s * 1.35, s * 1.1), 3.0, 3.0);
		p.drawRoundedRect(QRectF(cx - s * 0.35, cy - s * 0.25, s * 1.35, s * 1.1), 3.0, 3.0);
	} else if (cat == u"tweaks"_q) {
		// Two horizontal sliders with knobs
		p.drawLine(QPointF(cx - s, cy - s * 0.45), QPointF(cx + s, cy - s * 0.45));
		p.drawLine(QPointF(cx - s, cy + s * 0.45), QPointF(cx + s, cy + s * 0.45));
		p.setBrush(accent);
		p.drawEllipse(QPointF(cx - s * 0.3, cy - s * 0.45), s * 0.24, s * 0.24);
		p.drawEllipse(QPointF(cx + s * 0.35, cy + s * 0.45), s * 0.24, s * 0.24);
	} else if (cat == u"media"_q) {
		// Play triangle inside soft ring
		QPainterPath tri;
		tri.moveTo(cx - s * 0.35, cy - s * 0.6);
		tri.lineTo(cx + s * 0.65, cy);
		tri.lineTo(cx - s * 0.35, cy + s * 0.6);
		tri.closeSubpath();
		p.setBrush(accent);
		p.drawPath(tri);
	} else if (cat == u"chats"_q) {
		// Rounded speech bubble
		QPainterPath bubble;
		bubble.addRoundedRect(QRectF(cx - s, cy - s * 0.78, s * 2.0, s * 1.32), s * 0.45, s * 0.45);
		p.drawPath(bubble);
		p.drawLine(QPointF(cx - s * 0.45, cy + s * 0.54), QPointF(cx - s * 0.75, cy + s * 0.92));
	} else if (cat == u"dev"_q) {
		// Code angle brackets < />
		p.drawLine(QPointF(cx - s * 0.55, cy - s * 0.45), QPointF(cx - s * 1.0, cy));
		p.drawLine(QPointF(cx - s * 1.0, cy), QPointF(cx - s * 0.55, cy + s * 0.45));
		p.drawLine(QPointF(cx + s * 0.55, cy - s * 0.45), QPointF(cx + s * 1.0, cy));
		p.drawLine(QPointF(cx + s * 1.0, cy), QPointF(cx + s * 0.55, cy + s * 0.45));
		p.drawLine(QPointF(cx + s * 0.18, cy - s * 0.65), QPointF(cx - s * 0.18, cy + s * 0.65));
	} else {
		// Clean 2x2 extension blocks
		const auto b = s * 0.78;
		const auto g = s * 0.22;
		p.drawRoundedRect(QRectF(cx - b - g * 0.5, cy - b - g * 0.5, b, b), 2.5, 2.5);
		p.drawRoundedRect(QRectF(cx + g * 0.5, cy - b - g * 0.5, b, b), 2.5, 2.5);
		p.drawRoundedRect(QRectF(cx - b - g * 0.5, cy + g * 0.5, b, b), 2.5, 2.5);
		p.setBrush(accent);
		p.drawRoundedRect(QRectF(cx + g * 0.5, cy + g * 0.5, b, b), 2.5, 2.5);
	}
	Q_UNUSED(name);

	// Bottom-right status badge (installed check or update dot)
	const auto okBadgeBg = ThemeStatusColor(
		dark ? QColor(0x2E, 0x7D, 0x32) : QColor(0x1E, 0x8E, 0x3E),
		tokens.surface);
	if (installed || hasUpdate) {
		const auto badgeR = std::max(7.0, rect.width() * 0.14);
		const auto bx = rect.right() - badgeR * 0.75;
		const auto by = rect.bottom() - badgeR * 0.75;
		const auto badgeBg = hasUpdate ? tokens.primary : okBadgeBg;
		const auto badgeFg = Exd::Md3::EnsureWcagAaBody(
			hasUpdate ? tokens.onPrimary : Qt::white,
			badgeBg);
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
	} else if (kpmSigned) {
		const auto dotR = std::max(4.5, rect.width() * 0.085);
		const auto dx = rect.right() - dotR * 1.4;
		const auto dy = rect.top() + dotR * 1.4;
		p.setPen(QPen(tokens.surface, style::ConvertScaleExact(1.5)));
		p.setBrush(okBadgeBg);
		p.drawEllipse(QPointF(dx, dy), dotR, dotR);
	}

	p.restore();
}

[[nodiscard]] QString RiskCompactLabel(const CatalogPlugin &pl, bool isRu) {
	if (pl.kpmSigned) {
		return isRu ? u"KPM \u043F\u0440\u043E\u0432\u0435\u0440\u0435\u043D"_q : u"KPM Verified"_q;
	}
	const auto upper = pl.riskLevel.toUpper();
	if (upper == u"CRITICAL"_q || pl.riskScore < 35) {
		return isRu ? u"\u041A\u0440\u0438\u0442. \u0440\u0438\u0441\u043A"_q : u"Critical"_q;
	}
	if (upper == u"HIGH"_q || pl.riskScore < 55) {
		return isRu ? u"\u0412\u044B\u0441. \u0440\u0438\u0441\u043A"_q : u"High risk"_q;
	}
	if (upper == u"MEDIUM"_q || pl.riskScore < 75) {
		return isRu ? u"\u0421\u0440\u0435\u0434. \u0440\u0438\u0441\u043A"_q : u"Medium"_q;
	}
	return isRu ? u"\u0411\u0435\u0437\u043E\u043F\u0430\u0441\u043D\u043E"_q : u"Safe"_q;
}

[[nodiscard]] std::pair<QColor, QColor> RiskPillColors(const CatalogPlugin &pl) {
	const auto tokens = Exd::Md3::CurrentSurfaceTokens();
	const auto dark = (Exd::Md3::RelativeLuminance(tokens.surfaceContainerLow) < 0.18);
	const auto l = pl.riskLevel.trimmed().toLower();
	auto bg = dark ? QColor(0x81, 0xC9, 0x95, 42) : QColor(0x1E, 0x8E, 0x3E, 34);
	auto fgSeed = dark ? QColor(0x81, 0xC9, 0x95) : QColor(0x1E, 0x8E, 0x3E);
	if (!pl.kpmSigned) {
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
				CategorizePlugin(item);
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
			item.sourceChannel = obj.value(u"source_channel"_q).toString(item.author).trimmed();
			const auto locDesc = obj.value(u"description_"_q + langPrefix).toString().trimmed();
			item.description = locDesc.isEmpty()
				? obj.value(u"description"_q).toString().trimmed()
				: locDesc;
			item.downloadUrl = obj.value(u"download_url"_q).toString().trimmed();
			if (item.downloadUrl.isEmpty()) {
				item.downloadUrl = obj.value(u"url"_q).toString().trimmed();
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
			item.repoId = source.id;
			item.repoTitle = source.title.isEmpty() ? source.id : source.title;
			item.sha256 = obj.value(u"sha256"_q).toString(obj.value(u"hash"_q).toString()).trimmed().toLower();
			item.signature = obj.value(u"signature"_q).toString().trimmed();
			item.kpmSigned = !item.sha256.isEmpty()
				&& !item.signature.isEmpty()
				&& Exd::PluginTrust::KpmValid(item.id, item.version, item.sha256, item.signature);
			item.status = obj.value(u"status"_q).toString(u"plugin"_q).trimmed().toLower();
			item.openSource = obj.value(u"is_open_source"_q).toBool(
				!item.format.endsWith(u".eaf"_q, Qt::CaseInsensitive)
				&& !item.format.endsWith(u".elyx"_q, Qt::CaseInsensitive));
			item.riskLevel = obj.value(u"risk_level"_q).toString(item.kpmSigned ? u"SAFE"_q : u"LOW"_q).toUpper();
			item.riskScore = obj.value(u"risk_score"_q).toInt(item.kpmSigned ? 100 : 85);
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
		std::vector<CatalogPlugin> incoming) {
	std::vector<CatalogPlugin> merged;
	std::unordered_map<std::string, size_t> indexByNorm;
	for (auto &pl : incoming) {
		auto norm = NormalizePluginId(pl.id);
		if (norm.isEmpty()) {
			norm = NormalizePluginId(pl.name);
		}
		const auto key = norm.toStdString();
		const auto it = indexByNorm.find(key);
		if (it == indexByNorm.end()) {
			indexByNorm.emplace(key, merged.size());
			merged.push_back(std::move(pl));
		} else {
			auto &dst = merged[it->second];
			const auto preferNew = (!dst.kpmSigned && pl.kpmSigned)
				|| (dst.downloadUrl.isEmpty() && !pl.downloadUrl.isEmpty());
			if (preferNew) {
				const auto oldPost = dst.channelPost;
				const auto oldCats = dst.categories;
				const auto oldSize = dst.size;
				const auto oldDesc = dst.description;
				dst = std::move(pl);
				if (dst.channelPost.isEmpty()) dst.channelPost = oldPost;
				if (dst.size.isEmpty()) dst.size = oldSize;
				if (dst.description.isEmpty()) dst.description = oldDesc;
				for (const auto &c : oldCats) {
					if (!dst.categories.contains(c, Qt::CaseInsensitive)) {
						dst.categories.push_back(c);
					}
				}
				CategorizePlugin(dst);
			} else {
				if (dst.channelPost.isEmpty()) dst.channelPost = pl.channelPost;
				if (dst.size.isEmpty()) dst.size = pl.size;
				if (dst.description.isEmpty()) dst.description = pl.description;
				if (dst.author.isEmpty()) dst.author = pl.author;
				for (const auto &c : pl.categories) {
					if (!dst.categories.contains(c, Qt::CaseInsensitive)) {
						dst.categories.push_back(c);
					}
				}
				CategorizePlugin(dst);
			}
		}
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
		obj.insert(u"download_url"_q, pl.downloadUrl);
		obj.insert(u"channel_post"_q, pl.channelPost);
		obj.insert(u"format"_q, pl.format);
		obj.insert(u"size"_q, pl.size);
		obj.insert(u"repo_id"_q, pl.repoId);
		obj.insert(u"repo_title"_q, pl.repoTitle);
		obj.insert(u"sha256"_q, pl.sha256);
		obj.insert(u"signature"_q, pl.signature);
		obj.insert(u"status"_q, pl.status);
		obj.insert(u"is_open_source"_q, pl.openSource);
		obj.insert(u"risk_level"_q, pl.riskLevel);
		obj.insert(u"risk_score"_q, pl.riskScore);
		obj.insert(u"published_at"_q, qint64(pl.publishedAt));
		QJsonArray tags;
		for (const auto &c : pl.categories) {
			tags.append(c);
		}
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

// Compact MD3 pill button (used for filter chips, toolbar actions, CTA buttons)
class PillButton final : public Ui::AbstractButton {
public:
	PillButton(
		QWidget *parent,
		QString text,
		bool primary,
		bool active,
		int heightPx = 32)
	: Ui::AbstractButton(parent)
	, _text(std::move(text))
	, _primary(primary)
	, _active(active)
	, _heightPx(style::ConvertScale(heightPx)) {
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
		const auto r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
		const auto rad = r.height() / 2.0;

		QColor bg;
		QColor fg;
		QColor border;
		if (_primary) {
			bg = tokens.primary;
			fg = tokens.onPrimary;
		} else if (_active) {
			bg = tokens.primaryContainer;
			fg = tokens.onPrimaryContainer;
		} else {
			bg = tokens.surfaceContainerLow;
			fg = tokens.onSurfaceVariant;
			border = tokens.outlineVariant;
		}

		p.setPen(border.isValid() ? QPen(border, 1.0) : Qt::NoPen);
		p.setBrush(bg);
		p.drawRoundedRect(r, rad, rad);

		if (isOver() || isDown()) {
			auto hover = fg;
			hover.setAlpha(isDown() ? 32 : 20);
			p.setPen(Qt::NoPen);
			p.setBrush(hover);
			p.drawRoundedRect(r, rad, rad);
		}

		auto font = st::semiboldFont->f;
		font.setPixelSize(style::ConvertScale(_primary ? 13 : 12));
		font.setWeight((_primary || _active) ? QFont::DemiBold : QFont::Medium);
		p.setFont(font);
		p.setPen(fg);
		p.drawText(r, Qt::AlignCenter, _text);
	}

private:
	void updateMinWidth() {
		auto font = st::semiboldFont->f;
		font.setPixelSize(style::ConvertScale(_primary ? 13 : 12));
		font.setWeight((_primary || _active) ? QFont::DemiBold : QFont::Medium);
		const auto fm = QFontMetrics(font);
		_idealWidth = fm.horizontalAdvance(_text) + style::ConvertScale(_primary ? 32 : 24);
		resize(_idealWidth, _heightPx);
	}

	QString _text;
	bool _primary = false;
	bool _active = false;
	int _heightPx = 32;
	int _idealWidth = 80;
};

// Aurora / Play Store squircle grid tile (matching Android StorePluginCell)
class StoreGridTile final : public Ui::AbstractButton {
public:
	StoreGridTile(
		QWidget *parent,
		CatalogPlugin plugin,
		bool installed,
		bool hasUpdate,
		bool isRu)
	: Ui::AbstractButton(parent)
	, _plugin(std::move(plugin))
	, _installed(installed)
	, _hasUpdate(hasUpdate)
	, _isRu(isRu) {
		setCursor(style::cur_pointer);
	}

protected:
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing, true);
		const auto tokens = Exd::Md3::CurrentSurfaceTokens();
		const auto r = QRectF(rect()).adjusted(2, 2, -2, -2);
		const auto pad = style::ConvertScale(8);

		if (isOver() || isDown()) {
			auto hover = tokens.primary;
			hover.setAlpha(isDown() ? 32 : 20);
			p.setPen(Qt::NoPen);
			p.setBrush(hover);
			p.drawRoundedRect(r, style::ConvertScale(16), style::ConvertScale(16));
		}

		// 64x64 Aurora Store squircle icon (left-aligned)
		const auto iconSize = style::ConvertScale(64);
		const auto iconRect = QRectF(r.left() + pad, r.top() + pad, iconSize, iconSize);
		PaintCategorySquircle(
			p,
			iconRect,
			_plugin.category,
			_plugin.name,
			_installed,
			_hasUpdate,
			_plugin.kpmSigned);

		// 2-line bold title left-aligned under icon
		const auto textLeft = r.left() + pad;
		const auto textWidth = r.width() - pad * 2;
		const auto titleTop = iconRect.bottom() + style::ConvertScale(8);

		auto titleFont = st::semiboldFont->f;
		titleFont.setPixelSize(style::ConvertScale(12));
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

		// Compact 1-line status/meta under title
		const auto subTop = titleTop + lineH * 2 + style::ConvertScale(3);
		auto subFont = st::normalFont->f;
		subFont.setPixelSize(style::ConvertScale(11));
		QString subText;
		QColor subColor = tokens.onSurfaceVariant;
		if (_hasUpdate) {
			subText = _isRu ? u"\u041E\u0431\u043D\u043E\u0432\u0438\u0442\u044C"_q : u"Update"_q;
			subColor = tokens.primary;
			subFont.setWeight(QFont::DemiBold);
		} else if (_installed) {
			subText = _isRu ? u"\u0423\u0441\u0442\u0430\u043D\u043E\u0432\u043B\u0435\u043D"_q : u"Installed"_q;
			const auto dark = (Exd::Md3::RelativeLuminance(tokens.surface) < 0.18);
			subColor = ThemeStatusColor(
				dark ? QColor(0x81, 0xC9, 0x95) : QColor(0x1E, 0x8E, 0x3E),
				tokens.surface);
			subFont.setWeight(QFont::DemiBold);
		} else if (_plugin.kpmSigned) {
			subText = _plugin.version.isEmpty()
				? u"KPM"_q
				: (u"v"_q + _plugin.version + u" \u00B7 KPM"_q);
			const auto dark = (Exd::Md3::RelativeLuminance(tokens.surface) < 0.18);
			subColor = ThemeStatusColor(
				dark ? QColor(0x81, 0xC9, 0x95) : QColor(0x1E, 0x8E, 0x3E),
				tokens.surface);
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
};

// Search List Mode horizontal row (matching Android StorePluginCell listMode = true)
class StoreListRow final : public Ui::AbstractButton {
public:
	StoreListRow(
		QWidget *parent,
		CatalogPlugin plugin,
		bool installed,
		bool hasUpdate,
		bool isRu)
	: Ui::AbstractButton(parent)
	, _plugin(std::move(plugin))
	, _installed(installed)
	, _hasUpdate(hasUpdate)
	, _isRu(isRu) {
		setCursor(style::cur_pointer);
		resize(width(), style::ConvertScale(68));
	}

protected:
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing, true);
		const auto tokens = Exd::Md3::CurrentSurfaceTokens();
		const auto r = QRectF(rect()).adjusted(4, 2, -4, -2);

		if (isOver() || isDown()) {
			auto hover = tokens.primary;
			hover.setAlpha(isDown() ? 30 : 18);
			p.setPen(Qt::NoPen);
			p.setBrush(hover);
			p.drawRoundedRect(r, style::ConvertScale(14), style::ConvertScale(14));
		}

		const auto pad = style::ConvertScale(10);
		const auto iconSize = style::ConvertScale(48);
		const auto iconRect = QRectF(
			r.left() + pad,
			r.center().y() - iconSize / 2.0,
			iconSize,
			iconSize);
		PaintCategorySquircle(
			p,
			iconRect,
			_plugin.category,
			_plugin.name,
			_installed,
			_hasUpdate,
			_plugin.kpmSigned);

		// Right-side compact pill badge
		auto pillFont = st::semiboldFont->f;
		pillFont.setPixelSize(style::ConvertScale(11));
		pillFont.setWeight(QFont::DemiBold);
		const auto fmPill = QFontMetrics(pillFont);
		QString pillText;
		QColor pillBg;
		QColor pillFg;
		if (_hasUpdate) {
			pillText = _isRu ? u"\u041E\u0431\u043D\u043E\u0432\u0438\u0442\u044C"_q : u"Update"_q;
			pillBg = tokens.primary;
			pillFg = tokens.onPrimary;
		} else if (_installed) {
			pillText = _isRu ? u"\u0423\u0441\u0442\u0430\u043D\u043E\u0432\u043B\u0435\u043D"_q : u"Installed"_q;
			pillBg = tokens.surfaceContainerHigh;
			pillFg = tokens.onSurfaceVariant;
		} else if (!_plugin.downloadUrl.isEmpty()) {
			pillText = _isRu ? u"\u0423\u0441\u0442\u0430\u043D\u043E\u0432\u0438\u0442\u044C"_q : u"Install"_q;
			pillBg = tokens.primaryContainer;
			pillFg = tokens.onPrimaryContainer;
		} else {
			pillText = _isRu ? u"\u041E\u0442\u043A\u0440\u044B\u0442\u044C"_q : u"Open"_q;
			pillBg = tokens.surfaceContainerHigh;
			pillFg = tokens.onSurface;
		}
		const auto pillW = fmPill.horizontalAdvance(pillText) + style::ConvertScale(20);
		const auto pillH = style::ConvertScale(28);
		const auto pillRect = QRectF(
			r.right() - pad - pillW,
			r.center().y() - pillH / 2.0,
			pillW,
			pillH);
		p.setPen(Qt::NoPen);
		p.setBrush(pillBg);
		p.drawRoundedRect(pillRect, pillH / 2.0, pillH / 2.0);
		p.setFont(pillFont);
		p.setPen(pillFg);
		p.drawText(pillRect, Qt::AlignCenter, pillText);

		// Center text column
		const auto textLeft = iconRect.right() + style::ConvertScale(12);
		const auto textRight = pillRect.left() - style::ConvertScale(12);
		const auto textW = std::max(40.0, textRight - textLeft);

		auto titleFont = st::semiboldFont->f;
		titleFont.setPixelSize(style::ConvertScale(14));
		titleFont.setWeight(QFont::DemiBold);
		p.setFont(titleFont);
		p.setPen(tokens.onSurface);
		const auto fmTitle = QFontMetrics(titleFont);
		p.drawText(
			QRectF(textLeft, r.top() + style::ConvertScale(11), textW, fmTitle.height() + 2),
			Qt::AlignLeft | Qt::AlignVCenter,
			fmTitle.elidedText(_plugin.name, Qt::ElideRight, int(textW)));

		auto metaFont = st::normalFont->f;
		metaFont.setPixelSize(style::ConvertScale(12));
		p.setFont(metaFont);
		p.setPen(tokens.onSurfaceVariant);
		QString meta;
		if (!_plugin.version.isEmpty()) {
			meta += u"v"_q + _plugin.version;
		}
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
			QRectF(textLeft, r.top() + style::ConvertScale(34), textW, fmMeta.height() + 2),
			Qt::AlignLeft | Qt::AlignVCenter,
			fmMeta.elidedText(meta, Qt::ElideRight, int(textW)));
	}

private:
	CatalogPlugin _plugin;
	bool _installed = false;
	bool _hasUpdate = false;
	bool _isRu = false;
};

// Clean Channel Card for the "Channels" tab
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
		const auto r = QRectF(rect()).adjusted(3, 3, -3, -3);

		p.setPen(QPen(tokens.outlineVariant, 1.0));
		p.setBrush(tokens.surfaceContainerLow);
		p.drawRoundedRect(r, style::ConvertScale(14), style::ConvertScale(14));

		if (isOver() || isDown()) {
			auto hover = tokens.primary;
			hover.setAlpha(isDown() ? 28 : 16);
			p.setPen(Qt::NoPen);
			p.setBrush(hover);
			p.drawRoundedRect(r, style::ConvertScale(14), style::ConvertScale(14));
		}

		const auto pad = style::ConvertScale(10);
		const auto avSize = style::ConvertScale(40);
		const auto avRect = QRectF(r.left() + pad, r.center().y() - avSize / 2.0, avSize, avSize);
		const auto avPath = Exd::Md3::SquirclePath(avRect, avSize * 0.28, 0.65);
		p.fillPath(avPath, tokens.primaryContainer);

		const auto title = _source.title.isEmpty() ? _source.id : _source.title;
		const auto letter = title.isEmpty() ? u"C"_q : title.left(1).toUpper();
		auto avFont = st::semiboldFont->f;
		avFont.setPixelSize(style::ConvertScale(16));
		avFont.setWeight(QFont::Bold);
		p.setFont(avFont);
		p.setPen(tokens.onPrimaryContainer);
		p.drawText(avRect, Qt::AlignCenter, letter);

		const auto textLeft = avRect.right() + style::ConvertScale(10);
		const auto textW = std::max(40.0, r.right() - pad - textLeft);

		auto tFont = st::semiboldFont->f;
		tFont.setPixelSize(style::ConvertScale(13));
		tFont.setWeight(QFont::DemiBold);
		p.setFont(tFont);
		p.setPen(tokens.onSurface);
		const auto fmT = QFontMetrics(tFont);
		p.drawText(
			QRectF(textLeft, r.top() + style::ConvertScale(10), textW, fmT.height() + 2),
			Qt::AlignLeft | Qt::AlignVCenter,
			fmT.elidedText(title, Qt::ElideRight, int(textW)));

		auto sFont = st::normalFont->f;
		sFont.setPixelSize(style::ConvertScale(11));
		p.setFont(sFont);
		p.setPen(tokens.onSurfaceVariant);
		const auto sub = _source.username.isEmpty() ? _source.id : (u"@"_q + _source.username);
		const auto fmS = QFontMetrics(sFont);
		p.drawText(
			QRectF(textLeft, r.top() + style::ConvertScale(30), textW, fmS.height() + 2),
			Qt::AlignLeft | Qt::AlignVCenter,
			fmS.elidedText(sub, Qt::ElideRight, int(textW)));
	}

private:
	RepoSource _source;
};

void ShowPluginDetailsBox(
		not_null<Window::SessionController*> controller,
		const CatalogPlugin &pl,
		const std::vector<InstalledPluginInfo> &installed,
		Fn<void()> onStateChanged) {
	const auto isRu = IsRuLocale();
	const auto instPtr = FindInstalled(installed, pl);
	const auto isInstalled = (instPtr != nullptr);
	const auto installedId = isInstalled ? instPtr->id : QString();
	const auto installedVersion = isInstalled ? instPtr->version : QString();
	const auto hasUpdate = HasPluginUpdate(pl, instPtr);
	const auto weakController = base::make_weak(controller);

	controller->show(Box([=](not_null<Ui::GenericBox*> detBox) {
		detBox->setWidth(Exd::Md3::BoxWidth());
		detBox->setTitle(rpl::single(QString()));
		detBox->addTopButton(st::boxTitleClose, [=] { detBox->closeBox(); });

		const auto body = detBox->verticalLayout();
		const auto sidePad = style::ConvertScale(18);

		// 1. Aurora / Play Store Header (64x64 squircle + Title + Author + Version)
		const auto header = body->add(
			object_ptr<Ui::RpWidget>(body),
			style::margins(sidePad, 0, sidePad, style::ConvertScale(12)));
		header->resize(header->width(), style::ConvertScale(72));
		header->paintRequest(
		) | rpl::on_next([=] {
			QPainter p(header);
			p.setRenderHint(QPainter::Antialiasing, true);
			const auto tokens = Exd::Md3::CurrentSurfaceTokens();
			const auto iconSize = style::ConvertScale(64);
			const auto iconRect = QRectF(0, 4, iconSize, iconSize);
			PaintCategorySquircle(
				p,
				iconRect,
				pl.category,
				pl.name,
				isInstalled,
				hasUpdate,
				pl.kpmSigned);

			const auto tx = iconRect.right() + style::ConvertScale(14);
			const auto tw = std::max(60.0, header->width() - tx);

			auto nameFont = st::semiboldFont->f;
			nameFont.setPixelSize(style::ConvertScale(18));
			nameFont.setWeight(QFont::Bold);
			p.setFont(nameFont);
			p.setPen(tokens.onSurface);
			const auto fmName = QFontMetrics(nameFont);
			p.drawText(
				QRectF(tx, 4, tw, fmName.height() + 2),
				Qt::AlignLeft | Qt::AlignVCenter,
				fmName.elidedText(pl.name, Qt::ElideRight, int(tw)));

			auto authorFont = st::normalFont->f;
			authorFont.setPixelSize(style::ConvertScale(13));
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
			metaFont.setPixelSize(style::ConvertScale(12));
			p.setFont(metaFont);
			p.setPen(tokens.onSurfaceVariant);
			QString meta;
			if (!pl.version.isEmpty()) {
				meta += u"v"_q + pl.version;
			}
			if (isInstalled && !installedVersion.isEmpty() && hasUpdate) {
				meta += (isRu ? u" (\u0443\u0441\u0442\u0430\u043D\u043E\u0432\u043B\u0435\u043D\u0430 v"_q : u" (installed v"_q) + installedVersion + u")"_q;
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

		// 2. Primary Action Pill Row (Install / Update / Settings / Open Post)
		const auto actionRow = body->add(
			object_ptr<Ui::RpWidget>(body),
			style::margins(sidePad, 0, sidePad, style::ConvertScale(12)));
		actionRow->resize(actionRow->width(), style::ConvertScale(40));

		QString primaryLabel;
		if (hasUpdate && !pl.downloadUrl.isEmpty()) {
			primaryLabel = isRu ? u"\u041E\u0431\u043D\u043E\u0432\u0438\u0442\u044C"_q : u"Update"_q;
		} else if (isInstalled) {
			primaryLabel = isRu ? u"\u041D\u0430\u0441\u0442\u0440\u043E\u0439\u043A\u0438 \u043F\u043B\u0430\u0433\u0438\u043D\u0430"_q : u"Plugin Settings"_q;
		} else if (!pl.downloadUrl.isEmpty()) {
			primaryLabel = isRu ? u"\u0423\u0441\u0442\u0430\u043D\u043E\u0432\u0438\u0442\u044C"_q : u"Install"_q;
		} else {
			primaryLabel = isRu ? u"\u041E\u0442\u043A\u0440\u044B\u0442\u044C \u043F\u043E\u0441\u0442 \u0432 Telegram"_q : u"Open Post in Telegram"_q;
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
				Exd::Plugins::ShowPluginSettings(c, installedId);
			} else if (!pl.downloadUrl.isEmpty()) {
				DownloadAndInstallPlugin(c, pl);
				if (onStateChanged) {
					onStateChanged();
				}
			} else if (!pl.channelPost.isEmpty()) {
				UrlClickHandler::Open(pl.channelPost);
			}
		});

		PillButton *secondaryBtn = nullptr;
		if (!pl.channelPost.isEmpty() && !pl.downloadUrl.isEmpty()) {
			secondaryBtn = Ui::CreateChild<PillButton>(
				actionRow,
				isRu ? u"\u041F\u043E\u0441\u0442"_q : u"Post"_q,
				false,
				false,
				38);
			secondaryBtn->setClickedCallback([=] {
				UrlClickHandler::Open(pl.channelPost);
			});
		}

		actionRow->sizeValue(
		) | rpl::on_next([=](QSize sz) {
			const auto gap = style::ConvertScale(8);
			if (secondaryBtn) {
				const auto secW = secondaryBtn->idealWidth();
				const auto priW = std::max(style::ConvertScale(120), sz.width() - secW - gap);
				primaryBtn->setGeometry(0, 0, priW, sz.height());
				secondaryBtn->setGeometry(priW + gap, 0, secW, sz.height());
			} else {
				primaryBtn->setGeometry(0, 0, sz.width(), sz.height());
			}
		}, actionRow->lifetime());

		// 3. Compact Verification & Tag Chips Row
		const auto chipsWidget = body->add(
			object_ptr<Ui::RpWidget>(body),
			style::margins(sidePad, 0, sidePad, style::ConvertScale(10)));
		chipsWidget->resize(chipsWidget->width(), style::ConvertScale(28));
		chipsWidget->paintRequest(
		) | rpl::on_next([=] {
			QPainter p(chipsWidget);
			p.setRenderHint(QPainter::Antialiasing, true);
			const auto tokens = Exd::Md3::CurrentSurfaceTokens();
			auto font = st::semiboldFont->f;
			font.setPixelSize(style::ConvertScale(11));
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
				? (isRu ? u"\u0411\u0438\u0431\u043B\u0438\u043E\u0442\u0435\u043A\u0430"_q : u"Library"_q)
				: (pl.status == u"android"_q)
				? u"Android"_q
				: (isRu ? u"\u0414\u043B\u044F \u041F\u041A"_q : u"Desktop"_q);
			chips.push_back({ compatTag, tokens.surfaceContainerHigh, tokens.onSurface });
			if (pl.openSource) {
				chips.push_back({ u"Open Source"_q, tokens.surfaceContainerHigh, tokens.onSurfaceVariant });
			}
			for (const auto &cat : pl.categories) {
				if (chips.size() >= 6) break;
				if (cat.compare(u"OpenSource"_q, Qt::CaseInsensitive) == 0) continue;
				chips.push_back({ cat, tokens.surfaceContainerLow, tokens.onSurfaceVariant });
			}

			auto x = 0.0;
			const auto h = style::ConvertScale(24);
			const auto gap = style::ConvertScale(6);
			for (const auto &ch : chips) {
				const auto w = fm.horizontalAdvance(ch.text) + style::ConvertScale(16);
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

		// 4. Description Card
		if (!pl.description.isEmpty()) {
			const auto descCard = Exd::Md3::AddCard(body, 10);
			descCard->add(
				object_ptr<Ui::FlatLabel>(descCard, rpl::single(pl.description), st::boxLabel),
				style::margins(style::ConvertScale(14), style::ConvertScale(4), style::ConvertScale(14), style::ConvertScale(4)));
		}

		// 5. Security & Source Info Card
		{
			const auto secCard = Exd::Md3::AddCard(body, 8);
			auto secText = QString();
			secText += (isRu ? u"\u0418\u0441\u0442\u043E\u0447\u043D\u0438\u043A: "_q : u"Source: "_q)
				+ (pl.repoTitle.isEmpty() ? pl.sourceChannel : pl.repoTitle);
			secText += u"\n"_q + (pl.kpmSigned
				? (isRu ? u"\u041F\u043E\u0434\u043F\u0438\u0441\u044C: \u043F\u043E\u0434\u0442\u0432\u0435\u0440\u0436\u0434\u0435\u043D\u0430 KPM (Ed25519)"_q : u"Signature: KPM Verified (Ed25519)"_q)
				: (isRu ? u"\u041F\u0440\u043E\u0432\u0435\u0440\u043A\u0430: \u0441\u0442\u0430\u0442\u0438\u0447\u0435\u0441\u043A\u0438\u0439 \u0430\u043D\u0430\u043B\u0438\u0437 PluginGuard \u043F\u0440\u0438 \u0443\u0441\u0442\u0430\u043D\u043E\u0432\u043A\u0435"_q : u"Verification: PluginGuard static scan on install"_q));
			if (!pl.sha256.isEmpty()) {
				secText += u"\nSHA-256: "_q + pl.sha256.left(16) + u"..."_q;
			}
			secCard->add(
				object_ptr<Ui::FlatLabel>(secCard, rpl::single(secText), st::boxDividerLabel),
				style::margins(style::ConvertScale(14), style::ConvertScale(4), style::ConvertScale(14), style::ConvertScale(4)));
		}

		Ui::AddSkip(body, style::ConvertScale(4));
		detBox->addButton(tr::lng_close(), [=] { detBox->closeBox(); });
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
	const auto id = isJson ? trimmed : ParseChannelInput(trimmed);
	if (id.isEmpty()) {
		return false;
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
				auto merged = MergeCatalogPlugins(std::move(batch->plugins));
				SaveCatalogCache(merged);
				batch->done(std::move(merged));
			}
		});
	}
}

void ShowReposBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"\u0418\u0441\u0442\u043E\u0447\u043D\u0438\u043A\u0438 \u043F\u043B\u0430\u0433\u0438\u043D\u043E\u0432"_q
			: u"Plugin Sources"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();

		const auto inputCard = Exd::Md3::AddCard(content, 6);
		const auto addField = inputCard->add(
			object_ptr<Ui::InputField>(
				inputCard,
				st::defaultInputField,
				rpl::single(isRu
					? u"@channel, t.me/MoltenPluginRepo?c=... \u0438\u043B\u0438 URL JSON"_q
					: u"@channel, t.me/MoltenPluginRepo?c=..., or JSON URL"_q)),
			style::margins(style::ConvertScale(14), style::ConvertScale(4), style::ConvertScale(14), style::ConvertScale(6)));

		Exd::Md3::AddSectionLabel(content, isRu ? u"\u041F\u043E\u0434\u043A\u043B\u044E\u0447\u0451\u043D\u043D\u044B\u0435 \u0440\u0435\u043F\u043E\u0437\u0438\u0442\u043E\u0440\u0438\u0438 \u0438 \u043A\u0430\u043D\u0430\u043B\u044B"_q : u"Configured Repositories & Channels"_q);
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
	EnsureLoaded();
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		const auto storeWidth = std::max(st::boxWideWidth, style::ConvertScale(640));
		box->setWidth(storeWidth);
		box->setTitle(rpl::single(isRu
			? u"\u041C\u0430\u0433\u0430\u0437\u0438\u043D \u043F\u043B\u0430\u0433\u0438\u043D\u043E\u0432"_q
			: u"Plugin Store"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		const auto sidePad = style::ConvertScale(16);

		struct StoreUiState {
			std::vector<CatalogPlugin> plugins;
			std::vector<InstalledPluginInfo> installed;
			StoreFilter filter = StoreFilter::All;
			SortMode sortMode = SortMode(State().sortMode);
			int pageLimit = 24;
			bool loading = true;
			base::unique_qptr<Ui::PopupMenu> sortMenu;
		};
		const auto uiState = box->lifetime().make_state<StoreUiState>();
		uiState->installed = LoadInstalledPlugins();
		uiState->plugins = LoadCatalogCache();

		// 1. Compact Top Toolbar: Pill Search Bar + Sort + Sources + Refresh
		const auto topBar = content->add(
			object_ptr<Ui::RpWidget>(content),
			style::margins(sidePad, style::ConvertScale(4), sidePad, style::ConvertScale(8)));
		topBar->resize(topBar->width(), style::ConvertScale(40));

		const auto searchHost = Ui::CreateChild<Ui::RpWidget>(topBar);
		searchHost->paintRequest(
		) | rpl::on_next([=] {
			QPainter p(searchHost);
			p.setRenderHint(QPainter::Antialiasing, true);
			const auto tokens = Exd::Md3::CurrentSurfaceTokens();
			const auto r = QRectF(searchHost->rect()).adjusted(0.5, 0.5, -0.5, -0.5);
			p.setPen(QPen(tokens.outlineVariant, style::ConvertScaleExact(1.0)));
			p.setBrush(tokens.surfaceContainerHigh);
			p.drawRoundedRect(r, r.height() / 2.0, r.height() / 2.0);

			// Clean magnifying glass glyph
			const auto cx = style::ConvertScale(18);
			const auto cy = r.center().y();
			const auto rad = (style::ConvertScale(5) + 0.5);
			p.setPen(QPen(tokens.onSurfaceVariant, style::ConvertScaleExact(1.6), Qt::SolidLine, Qt::RoundCap));
			p.setBrush(Qt::NoBrush);
			p.drawEllipse(QPointF(cx, cy - 1), rad, rad);
			p.drawLine(QPointF(cx + rad * 0.72, cy - 1 + rad * 0.72), QPointF(cx + rad * 1.45, cy - 1 + rad * 1.45));
		}, searchHost->lifetime());

		const auto searchField = Ui::CreateChild<Ui::InputField>(
			searchHost,
			st::defaultMultiSelectSearchField,
			rpl::single(isRu
				? u"\u041F\u043E\u0438\u0441\u043A \u043F\u043B\u0430\u0433\u0438\u043D\u043E\u0432..."_q
				: u"Search plugins..."_q));
		searchHost->sizeValue(
		) | rpl::on_next([=](QSize sz) {
			const auto leftPad = style::ConvertScale(34);
			const auto rightPad = style::ConvertScale(12);
			searchField->setGeometry(
				leftPad,
				std::max(0, (sz.height() - searchField->height()) / 2),
				std::max(40, sz.width() - leftPad - rightPad),
				searchField->height());
		}, searchHost->lifetime());

		const auto sortBtn = Ui::CreateChild<PillButton>(
			topBar,
			isRu ? u"\u0421\u043E\u0440\u0442\u0438\u0440\u043E\u0432\u043A\u0430"_q : u"Sort"_q,
			false,
			false,
			36);
		const auto reposBtn = Ui::CreateChild<PillButton>(
			topBar,
			isRu ? u"\u0418\u0441\u0442\u043E\u0447\u043D\u0438\u043A\u0438"_q : u"Sources"_q,
			false,
			false,
			36);
		const auto refreshBtn = Ui::CreateChild<PillButton>(
			topBar,
			isRu ? u"\u041E\u0431\u043D\u043E\u0432\u0438\u0442\u044C"_q : u"Refresh"_q,
			false,
			false,
			36);

		topBar->sizeValue(
		) | rpl::on_next([=](QSize sz) {
			const auto gap = style::ConvertScale(6);
			const auto refW = refreshBtn->idealWidth();
			const auto repW = reposBtn->idealWidth();
			const auto srtW = sortBtn->idealWidth();
			const auto rightTotal = refW + repW + srtW + gap * 3;
			const auto searchW = std::max(style::ConvertScale(160), sz.width() - rightTotal);
			const auto yBtn = (sz.height() - sortBtn->height()) / 2;
			searchHost->setGeometry(0, 0, searchW, sz.height());
			auto x = searchW + gap;
			sortBtn->moveToLeft(x, yBtn);
			x += srtW + gap;
			reposBtn->moveToLeft(x, yBtn);
			x += repW + gap;
			refreshBtn->moveToLeft(x, yBtn);
		}, topBar->lifetime());

		// 2. Category Chip Bar (matching Android MoltenTabBar filters)
		const auto chipsContainer = content->add(
			object_ptr<Ui::RpWidget>(content),
			style::margins(sidePad, 0, sidePad, style::ConvertScale(8)));

		// 3. Main Store Content Area (4-col Aurora Grid or Search List or Channels)
		const auto bodyWrap = content->add(object_ptr<Ui::VerticalLayout>(box));

		const auto weakBox = base::make_weak(box.get());
		const auto weakChips = QPointer<Ui::RpWidget>(chipsContainer);
		const auto weakBody = QPointer<Ui::VerticalLayout>(bodyWrap);
		const auto weakController = base::make_weak(controller);
		const auto rebuild = box->lifetime().make_state<Fn<void()>>();
		const auto rebuildChips = box->lifetime().make_state<Fn<void()>>();

		const auto countUpdates = [=] {
			int count = 0;
			for (const auto &pl : uiState->plugins) {
				if (HasPluginUpdate(pl, FindInstalled(uiState->installed, pl))) {
					++count;
				}
			}
			return count;
		};

		*rebuildChips = [=] {
			if (!weakBox || !weakChips) {
				return;
			}
			for (const auto child : weakChips->children()) {
				if (auto *w = qobject_cast<QWidget*>(child)) {
					w->deleteLater();
				}
			}
			const auto updatesCount = countUpdates();
			struct ChipDef {
				StoreFilter id;
				QString label;
			};
			const auto updLabel = (isRu ? u"\u041E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u044F"_q : u"Updates"_q)
				+ (updatesCount > 0 ? (u" ("_q + QString::number(updatesCount) + u")"_q) : QString());
			const std::vector<ChipDef> defs = {
				{ StoreFilter::All, isRu ? u"\u0412\u0441\u0435"_q : u"All"_q },
				{ StoreFilter::Updates, updLabel },
				{ StoreFilter::Ui, u"UI"_q },
				{ StoreFilter::Tweaks, isRu ? u"\u0422\u0432\u0438\u043A\u0438"_q : u"Tweaks"_q },
				{ StoreFilter::Tools, isRu ? u"\u0418\u043D\u0441\u0442\u0440\u0443\u043C\u0435\u043D\u0442\u044B"_q : u"Tools"_q },
				{ StoreFilter::Media, isRu ? u"\u041C\u0435\u0434\u0438\u0430"_q : u"Media"_q },
				{ StoreFilter::Chats, isRu ? u"\u0427\u0430\u0442\u044B"_q : u"Chats"_q },
				{ StoreFilter::Dev, u"Dev"_q },
				{ StoreFilter::Channels, isRu ? u"\u041A\u0430\u043D\u0430\u043B\u044B"_q : u"Channels"_q },
			};
			const auto maxW = std::max(style::ConvertScale(320), storeWidth - sidePad * 2);
			const auto gapX = style::ConvertScale(6);
			const auto gapY = style::ConvertScale(6);
			const auto chipH = style::ConvertScale(30);
			int x = 0;
			int y = 0;
			for (const auto &d : defs) {
				const auto btn = Ui::CreateChild<PillButton>(
					weakChips,
					d.label,
					false,
					uiState->filter == d.id,
					30);
				if (x > 0 && x + btn->idealWidth() > maxW) {
					x = 0;
					y += chipH + gapY;
				}
				btn->moveToLeft(x, y);
				btn->show();
				btn->setClickedCallback([=] {
					if (uiState->filter != d.id) {
						uiState->filter = d.id;
						uiState->pageLimit = 24;
						if (*rebuildChips) (*rebuildChips)();
						if (*rebuild) (*rebuild)();
					}
				});
				x += btn->idealWidth() + gapX;
			}
			weakChips->resize(maxW, y + chipH);
		};

		*rebuild = [=] {
			if (!weakBox || !weakBody) {
				return;
			}
			weakBody->clear();
			const auto needle = searchField->getLastText().trimmed();
			const auto isSearching = !needle.isEmpty();
			const auto innerW = storeWidth - sidePad * 2;

			// Channels Tab
			if (uiState->filter == StoreFilter::Channels && !isSearching) {
				std::vector<RepoSource> channels;
				for (const auto &src : Sources()) {
					if (src.enabled && !src.isJsonRepo) {
						channels.push_back(src);
					}
				}
				const auto cols = 2;
				const auto tileH = style::ConvertScale(58);
				const auto gap = style::ConvertScale(6);
				const auto rows = (int(channels.size()) + cols - 1) / cols;
				const auto gridHost = weakBody->add(
					object_ptr<Ui::RpWidget>(weakBody),
					style::margins(sidePad, 0, sidePad, style::ConvertScale(8)));
				gridHost->resize(innerW, std::max(style::ConvertScale(60), rows * (tileH + gap)));
				const auto colW = (innerW - gap * (cols - 1)) / cols;
				for (int i = 0; i < int(channels.size()); ++i) {
					const auto src = channels[i];
					const auto tile = Ui::CreateChild<ChannelTile>(gridHost, src);
					const auto col = i % cols;
					const auto row = i / cols;
					tile->setGeometry(col * (colW + gap), row * (tileH + gap), colW, tileH);
					tile->show();
					tile->setClickedCallback([=] {
						if (!src.username.isEmpty()) {
							UrlClickHandler::Open(u"https://t.me/"_q + src.username);
						}
					});
				}
				weakBody->resizeToWidth(weakBox->width());
				return;
			}

			// Filter & Sort plugins
			std::vector<CatalogPlugin> filtered;
			filtered.reserve(uiState->plugins.size());
			for (const auto &pl : uiState->plugins) {
				if (isSearching) {
					if (!pl.name.contains(needle, Qt::CaseInsensitive)
						&& !pl.description.contains(needle, Qt::CaseInsensitive)
						&& !pl.author.contains(needle, Qt::CaseInsensitive)
						&& !pl.id.contains(needle, Qt::CaseInsensitive)
						&& !pl.categories.join(' ').contains(needle, Qt::CaseInsensitive)) {
						continue;
					}
					if (uiState->filter == StoreFilter::Updates
						&& !HasPluginUpdate(pl, FindInstalled(uiState->installed, pl))) {
						continue;
					}
				} else if (!MatchesFilter(pl, uiState->filter, uiState->installed)) {
					continue;
				}
				filtered.push_back(pl);
			}

			std::sort(filtered.begin(), filtered.end(), [&](const CatalogPlugin &a, const CatalogPlugin &b) {
				switch (uiState->sortMode) {
				case SortMode::NameAsc:
					return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
				case SortMode::NameDesc:
					return a.name.compare(b.name, Qt::CaseInsensitive) > 0;
				case SortMode::DateDesc:
					if (a.publishedAt != b.publishedAt) {
						return a.publishedAt > b.publishedAt;
					}
					return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
				case SortMode::VerifiedFirst:
				default:
					if (a.kpmSigned != b.kpmSigned) {
						return a.kpmSigned > b.kpmSigned;
					}
					if (!a.downloadUrl.isEmpty() != !b.downloadUrl.isEmpty()) {
						return !a.downloadUrl.isEmpty() > !b.downloadUrl.isEmpty();
					}
					return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
				}
			});

			if (filtered.empty()) {
				const auto emptyText = uiState->loading
					? (isRu ? u"\u0417\u0430\u0433\u0440\u0443\u0437\u043A\u0430 \u043A\u0430\u0442\u0430\u043B\u043E\u0433\u0430..."_q : u"Loading catalog..."_q)
					: (uiState->filter == StoreFilter::Updates
						? (isRu ? u"\u0412\u0441\u0435 \u043F\u043B\u0430\u0433\u0438\u043D\u044B \u0430\u043A\u0442\u0443\u0430\u043B\u044C\u043D\u044B"_q : u"All plugins are up to date"_q)
						: (isRu ? u"\u041D\u0438\u0447\u0435\u0433\u043E \u043D\u0435 \u043D\u0430\u0439\u0434\u0435\u043D\u043E"_q : u"Nothing found"_q));
				weakBody->add(
					object_ptr<Ui::FlatLabel>(weakBody, rpl::single(emptyText), st::boxDividerLabel),
					style::margins(sidePad, style::ConvertScale(28), sidePad, style::ConvertScale(28)),
					style::al_top);
				weakBody->resizeToWidth(weakBox->width());
				return;
			}

			const auto showCount = std::min(int(filtered.size()), uiState->pageLimit);
			const auto openDetails = [=](const CatalogPlugin &pl) {
				if (const auto c = weakController.get()) {
					ShowPluginDetailsBox(c, pl, uiState->installed, [=] {
						if (!weakBox) return;
						uiState->installed = LoadInstalledPlugins();
						if (*rebuildChips) (*rebuildChips)();
						if (*rebuild) (*rebuild)();
					});
				}
			};

			if (isSearching) {
				// Search List Mode (matching Android StorePluginActivity search list)
				for (int i = 0; i < showCount; ++i) {
					const auto pl = filtered[i];
					const auto inst = FindInstalled(uiState->installed, pl);
					const auto row = weakBody->add(
						object_ptr<StoreListRow>(
							weakBody,
							pl,
							inst != nullptr,
							HasPluginUpdate(pl, inst),
							isRu),
						style::margins(sidePad - style::ConvertScale(4), 0, sidePad - style::ConvertScale(4), 0));
					row->setClickedCallback([=] { openDetails(pl); });
				}
			} else {
				// 4-Column Aurora / Play Store Squircle Grid
				const auto cols = 4;
				const auto gap = style::ConvertScale(4);
				const auto tileW = (innerW - gap * (cols - 1)) / cols;
				const auto tileH = style::ConvertScale(142);
				const auto rows = (showCount + cols - 1) / cols;

				const auto gridHost = weakBody->add(
					object_ptr<Ui::RpWidget>(weakBody),
					style::margins(sidePad, 0, sidePad, style::ConvertScale(4)));
				gridHost->resize(innerW, rows * (tileH + gap));

				for (int i = 0; i < showCount; ++i) {
					const auto pl = filtered[i];
					const auto inst = FindInstalled(uiState->installed, pl);
					const auto tile = Ui::CreateChild<StoreGridTile>(
						gridHost,
						pl,
						inst != nullptr,
						HasPluginUpdate(pl, inst),
						isRu);
					const auto col = i % cols;
					const auto row = i / cols;
					tile->setGeometry(col * (tileW + gap), row * (tileH + gap), tileW, tileH);
					tile->show();
					tile->setClickedCallback([=] { openDetails(pl); });
				}
			}

			// "Show more" centered tonal pill if paginated
			if (int(filtered.size()) > showCount) {
				const auto left = int(filtered.size()) - showCount;
				const auto moreWrap = weakBody->add(
					object_ptr<Ui::RpWidget>(weakBody),
					style::margins(sidePad, style::ConvertScale(8), sidePad, style::ConvertScale(8)));
				moreWrap->resize(innerW, style::ConvertScale(36));
				const auto moreBtn = Ui::CreateChild<PillButton>(
					moreWrap,
					(isRu ? u"\u041F\u043E\u043A\u0430\u0437\u0430\u0442\u044C \u0435\u0449\u0451 ("_q : u"Show more ("_q)
						+ QString::number(left) + u")"_q,
					false,
					false,
					34);
				moreBtn->moveToLeft(std::max(0, (innerW - moreBtn->idealWidth()) / 2), 1);
				moreBtn->show();
				moreBtn->setClickedCallback([=] {
					uiState->pageLimit += 24;
					if (*rebuild) (*rebuild)();
				});
			}

			weakBody->resizeToWidth(weakBox->width());
		};

		// Wire toolbar actions
		sortBtn->setClickedCallback([=] {
			uiState->sortMenu = base::make_unique_q<Ui::PopupMenu>(
				sortBtn,
				st::popupMenuWithIcons);
			const auto pick = [=](SortMode mode) {
				uiState->sortMode = mode;
				State().sortMode = int(mode);
				SaveState();
				if (*rebuild) (*rebuild)();
			};
			uiState->sortMenu->addAction(
				isRu ? u"\u0421\u043D\u0430\u0447\u0430\u043B\u0430 \u043F\u0440\u043E\u0432\u0435\u0440\u0435\u043D\u043D\u044B\u0435"_q : u"Verified first"_q,
				[=] { pick(SortMode::VerifiedFirst); },
				(uiState->sortMode == SortMode::VerifiedFirst) ? &st::menuIconSelect : nullptr);
			uiState->sortMenu->addAction(
				isRu ? u"\u041F\u043E \u0438\u043C\u0435\u043D\u0438 (A-Z)"_q : u"Name (A-Z)"_q,
				[=] { pick(SortMode::NameAsc); },
				(uiState->sortMode == SortMode::NameAsc) ? &st::menuIconSelect : nullptr);
			uiState->sortMenu->addAction(
				isRu ? u"\u041F\u043E \u0438\u043C\u0435\u043D\u0438 (Z-A)"_q : u"Name (Z-A)"_q,
				[=] { pick(SortMode::NameDesc); },
				(uiState->sortMode == SortMode::NameDesc) ? &st::menuIconSelect : nullptr);
			uiState->sortMenu->addAction(
				isRu ? u"\u0421\u043D\u0430\u0447\u0430\u043B\u0430 \u043D\u043E\u0432\u044B\u0435"_q : u"Newest first"_q,
				[=] { pick(SortMode::DateDesc); },
				(uiState->sortMode == SortMode::DateDesc) ? &st::menuIconSelect : nullptr);
			uiState->sortMenu->popup(QCursor::pos());
		});

		reposBtn->setClickedCallback([=] {
			if (const auto c = weakController.get()) {
				ShowReposBox(c);
			}
		});

		const auto fetchCatalog = [=] {
			uiState->loading = true;
			FetchJsonCatalogs([=](std::vector<CatalogPlugin> plugins) {
				if (!weakBox) {
					return;
				}
				uiState->loading = false;
				uiState->installed = LoadInstalledPlugins();
				if (!plugins.empty()) {
					uiState->plugins = std::move(plugins);
				}
				if (*rebuildChips) (*rebuildChips)();
				if (*rebuild) (*rebuild)();
			});
		};

		refreshBtn->setClickedCallback([=] {
			if (const auto c = weakController.get()) {
				c->showToast(isRu ? u"\u041E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u0435 \u043A\u0430\u0442\u0430\u043B\u043E\u0433\u0430..."_q : u"Refreshing catalog..."_q);
			}
			fetchCatalog();
		});

		searchField->changes(
		) | rpl::on_next([=] {
			uiState->pageLimit = 24;
			if (weakBox && *rebuild) {
				(*rebuild)();
			}
		}, searchField->lifetime());

		// Refresh installed state live if user installs/removes a plugin
		Exd::Plugins::listChanges(
		) | rpl::on_next([=] {
			if (!weakBox) {
				return;
			}
			uiState->installed = LoadInstalledPlugins();
			if (*rebuildChips) (*rebuildChips)();
			if (*rebuild) (*rebuild)();
		}, box->lifetime());

		(*rebuildChips)();
		(*rebuild)();
		fetchCatalog();

		Ui::AddSkip(content, style::ConvertScale(6));
		box->addLeftButton(rpl::single(isRu ? u"\u041C\u0435\u043D\u0435\u0434\u0436\u0435\u0440 \u043F\u043B\u0430\u0433\u0438\u043D\u043E\u0432"_q : u"Plugin Manager"_q), [=] {
			box->closeBox();
			if (const auto c = weakController.get()) {
				Exd::Plugins::ShowPluginsWindow(c, false);
			}
		});
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace Exd::PluginStore
