/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop and exteraGram.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "exd/molten_plugin_store.h"

#include "base/weak_ptr.h"
#include "core/click_handler_types.h"
#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "exd/exd_plugin_guard.h"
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
	QJsonArray arr;
	if (doc.isArray()) {
		arr = doc.array();
	} else if (doc.isObject()) {
		const auto root = doc.object();
		if (root.value(u"plugins"_q).isArray()) {
			arr = root.value(u"plugins"_q).toArray();
		} else if (root.value(u"items"_q).isArray()) {
			arr = root.value(u"items"_q).toArray();
		}
	}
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
		item.description = obj.value(u"description"_q).toString().trimmed();
		item.downloadUrl = obj.value(u"download_url"_q).toString().trimmed();
		if (item.downloadUrl.isEmpty()) {
			item.downloadUrl = obj.value(u"url"_q).toString().trimmed();
		}
		item.channelPost = obj.value(u"channel_post"_q).toString().trimmed();
		item.repoId = source.id;
		item.repoTitle = source.title.isEmpty() ? source.id : source.title;
		item.riskLevel = obj.value(u"risk_level"_q).toString(u"SAFE"_q).toUpper();
		item.riskScore = obj.value(u"risk_score"_q).toInt(100);
		item.publishedAt = obj.value(u"published_at"_q).toInteger(0);
		for (const auto &cat : obj.value(u"categories"_q).toArray()) {
			const auto c = cat.toString().trimmed();
			if (!c.isEmpty()) {
				item.categories.push_back(c);
			}
		}
		out.push_back(std::move(item));
	}
	return out;
}

void DownloadAndInstallPlugin(
		not_null<Window::SessionController*> controller,
		const CatalogPlugin &plugin) {
	if (plugin.downloadUrl.isEmpty()) {
		if (!plugin.channelPost.isEmpty()) {
			UrlClickHandler::Open(plugin.channelPost);
		}
		return;
	}
	const auto weakController = base::make_weak(controller);
	QNetworkRequest req(QUrl(plugin.downloadUrl));
	req.setHeader(QNetworkRequest::UserAgentHeader, u"MoltenGram-Desktop/1.0"_q);
	req.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	const auto reply = StoreNetManager()->get(req);
	QObject::connect(reply, &QNetworkReply::finished, reply, [=] {
		reply->deleteLater();
		const auto strong = weakController.get();
		if (!strong) {
			return;
		}
		if (reply->error() != QNetworkReply::NoError) {
			strong->showToast(u"Download failed: "_q + reply->errorString());
			return;
		}
		const auto bytes = reply->readAll();
		if (bytes.isEmpty()) {
			strong->showToast(u"Downloaded plugin file is empty"_q);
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
			strong->showToast(u"Failed to save temporary plugin file"_q);
			return;
		}
		out.write(bytes);
		out.close();
		Exd::Plugins::ShowInstallBox(strong, filePath, false);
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
		QNetworkRequest req(QUrl(src.id));
		req.setHeader(QNetworkRequest::UserAgentHeader, u"MoltenGram-Desktop/1.0"_q);
		req.setAttribute(
			QNetworkRequest::RedirectPolicyAttribute,
			QNetworkRequest::NoLessSafeRedirectPolicy);
		const auto reply = StoreNetManager()->get(req);
		QObject::connect(reply, &QNetworkReply::finished, reply, [=] {
			reply->deleteLater();
			if (reply->error() == QNetworkReply::NoError) {
				auto parsed = ParseCatalogJson(reply->readAll(), src);
				for (auto &item : parsed) {
					batch->plugins.push_back(std::move(item));
				}
			}
			if (--batch->remaining <= 0 && batch->done) {
				std::sort(batch->plugins.begin(), batch->plugins.end(), [](
						const CatalogPlugin &a,
						const CatalogPlugin &b) {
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

		const auto riskColors = [](const QString &level) -> std::pair<QColor, QColor> {
			const auto l = level.trimmed().toLower();
			if (l == u"critical"_q || l == u"high"_q) {
				return { QColor(0xB3, 0x26, 0x1E, 45), QColor(0xD9, 0x30, 0x25) };
			}
			if (l == u"medium"_q) {
				return { QColor(0xF2, 0x99, 0x00, 45), QColor(0xE3, 0x74, 0x00) };
			}
			return { QColor(0x1E, 0x8E, 0x3E, 40), QColor(0x1E, 0x8E, 0x3E) };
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
					const auto risk = RiskBadgeLabel(pl.riskLevel, pl.riskScore, isRu);
					const auto [badgeBg, badgeFg] = riskColors(pl.riskLevel);
					auto sub = QString();
					if (!pl.version.isEmpty()) {
						sub += u"v"_q + pl.version;
					}
					if (!pl.author.isEmpty()) {
						sub += (sub.isEmpty() ? QString() : u"  |  "_q) + pl.author;
					}
					if (!pl.description.isEmpty()) {
						sub += (sub.isEmpty() ? QString() : u"  |  "_q) + pl.description;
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
		box->addButton(rpl::single(isRu ? u"\u0420\u0435\u043F\u043E\u0437\u0438\u0442\u043E\u0440\u0438\u0438"_q : u"Repositories"_q), [=] {
			if (const auto c = weakController.get()) {
				ShowReposBox(c);
			}
		});
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace Exd::PluginStore
