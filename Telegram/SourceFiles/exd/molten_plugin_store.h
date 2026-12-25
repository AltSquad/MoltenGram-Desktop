/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"
#include "base/object_ptr.h"

#include <QtCore/QString>
#include <QtCore/QStringList>
#include <vector>

class QWidget;

namespace Ui {
class AbstractButton;
class BoxContent;
class RpWidget;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Exd::PluginStore {

struct RepoSource {
	QString id;        // numeric channel id, username, or https JSON URL
	QString title;     // human-readable display name
	QString username;  // Telegram channel username if applicable
	bool isJsonRepo = false;
	bool isCustom = false;
	bool enabled = true;
};

struct CatalogPlugin {
	QString id;
	QString name;
	QString version;
	QString author;
	QString description;
	QString changelog;
	QString icon;
	QString downloadUrl;
	QString repoId;
	QString repoTitle;
	QString sourceChannel;
	QString channelPost;
	QString format = u".plugin"_q;
	QString size;
	qint64 sizeBytes = 0;
	QString category; // UI, Tweaks, Tools, Media, Chats, Dev
	QString riskLevel; // SAFE, LOW, MEDIUM, HIGH, CRITICAL
	int riskScore = 100;
	QString sha256;
	QString signature;
	QString minVersion;
	QStringList dependencies;
	QStringList requirements;
	bool verifiedSigned = false;
	QString status; // plugin, library, android, partial
	bool openSource = true;
	QStringList categories;
	int64 publishedAt = 0;
	std::vector<CatalogPlugin> versions;
};

struct StoreConfig {
	int sortMode = 0; // 0=Verified, 1=DateDesc, 2=DateAsc, 3=NameAsc, 4=NameDesc, 5=SizeDesc
	bool hideOldVersions = true;
	bool showClosedSource = false;
	bool deepSearch = true;
	bool autoUpdateCheck = true;
	int pageSize = 24;
};

struct StoreHost {
	Fn<void(object_ptr<Ui::BoxContent>)> showBox;
	Fn<void(not_null<Ui::AbstractButton*>, const QString &icon, int size, int badge)> bindIcon;
	Fn<void(const QString &id)> openPluginSettings;
	Fn<void(const QString &id, const QString &name)> openPluginPermissions;
	Fn<void(const QString &id, Fn<void()> done)> uninstallPlugin;
	Fn<void(const QString &filePath, bool trusted)> openInstallBox;
	Fn<void(int updatesCount)> updatesCountChanged;
	Fn<void()> onBack;
};

[[nodiscard]] QString ParseChannelInput(const QString &rawInput);
[[nodiscard]] QString BuildRepoShareLink(const QString &channelOrId);
[[nodiscard]] bool IsValidJsonRepoUrl(const QString &rawUrl);
[[nodiscard]] QString NormalizeJsonRepoUrl(const QString &rawUrl);
[[nodiscard]] QString NormalizeSha256(const QString &raw);
[[nodiscard]] bool IsSafeEntryPath(const QString &path);

[[nodiscard]] std::vector<RepoSource> Sources();
bool AddSource(const QString &rawInput, const QString &customTitle = QString());
void RemoveSource(const QString &id);
void SetSourceEnabled(const QString &id, bool enabled);
void ResetDefaultSources();

[[nodiscard]] StoreConfig CurrentConfig();
void ClearCatalogCache();
[[nodiscard]] int CachedUpdatesCount();
void CheckUpdatesSilently(Fn<void(int count)> done);

void FetchJsonCatalogs(Fn<void(std::vector<CatalogPlugin>)> done);

[[nodiscard]] object_ptr<Ui::RpWidget> CreateStorePage(
	not_null<QWidget*> parent,
	not_null<Window::SessionController*> controller,
	StoreHost host = {});

void ShowStoreBox(not_null<Window::SessionController*> controller);
void ShowReposBox(not_null<Window::SessionController*> controller);
void ShowStoreSettingsBox(
	not_null<Window::SessionController*> controller,
	StoreHost host = {},
	Fn<void()> onChanged = nullptr);

} // namespace Exd::PluginStore
