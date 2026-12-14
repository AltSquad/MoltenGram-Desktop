/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"

#include <QtCore/QString>
#include <QtCore/QStringList>
#include <vector>

namespace Window {
class SessionController;
} // namespace Window

namespace Exd::PluginStore {

struct RepoSource {
	QString id;        // numeric channel id, username, or http(s) JSON URL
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
	QString downloadUrl;
	QString repoId;
	QString repoTitle;
	QString sourceChannel;
	QString channelPost;
	QString format = u".plugin"_q;
	QString size;
	QString category; // UI, Tweaks, Tools, Media, Chats, Dev
	QString riskLevel; // SAFE, LOW, MEDIUM, HIGH, CRITICAL
	int riskScore = 100;
	QString sha256;
	QString signature;
	bool kpmSigned = false;
	QString status; // plugin, library, android, partial
	bool openSource = true;
	QStringList categories;
	int64 publishedAt = 0;
};

[[nodiscard]] QString ParseChannelInput(const QString &rawInput);
[[nodiscard]] QString BuildRepoShareLink(const QString &channelOrId);
[[nodiscard]] std::vector<RepoSource> Sources();
bool AddSource(const QString &rawInput, const QString &customTitle = QString());
void RemoveSource(const QString &id);
void SetSourceEnabled(const QString &id, bool enabled);
void ResetDefaultSources();

void FetchJsonCatalogs(Fn<void(std::vector<CatalogPlugin>)> done);
void ShowStoreBox(not_null<Window::SessionController*> controller);
void ShowReposBox(not_null<Window::SessionController*> controller);

} // namespace Exd::PluginStore
