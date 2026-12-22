#pragma once

#include "ui/text/text_entity.h"

#include <QtCore/QJsonValue>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonArray>
#include <QtCore/QStringList>

#include <utility>
#include <vector>

class History;
class HistoryItem;
class PeerData;

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Exd::Plugins {

inline constexpr auto kSdkVersion = "1.4.6.5";

enum class SendStrategy {
	Default,
	Cancel,
	Modify,
};

struct SendResult {
	SendStrategy strategy = SendStrategy::Default;
	QString text;
	EntitiesInText entities;
	bool quote = false;
};

struct MenuItem {
	QString id;
	QString text;
};

enum class RequestStrategy {
	Default,
	Cancel,
	Modify,
	ModifyFinal,
};

struct RequestHookResult {
	RequestStrategy strategy = RequestStrategy::Default;
	QJsonValue payload;
	QJsonValue response;
	QString error;
};

struct MoltenHookStats {
	int totalHooks = 0;
	int activeHooks = 0;
	int trippedHooks = 0;
	int64 totalCalls = 0;
	int64 totalErrors = 0;
};

struct MoltenHookEntry {
	int line = 0;
	QString androidSymbol;
	QString desktopTarget;
	QString kind;
	QString status;
	QString note;
};

struct MoltenHookReport {
	QString pluginId;
	bool isAndroid = false;
	int translatedCount = 0;
	int adaptedCount = 0;
	int unsupportedCount = 0;
	std::vector<MoltenHookEntry> entries;
	QStringList warnings;
};

[[nodiscard]] MoltenHookStats HookStatsSnapshot();
void FetchMoltenHookStats(Fn<void(MoltenHookStats)> done);
void FetchMoltenHookReport(
	const QString &pluginId,
	Fn<void(MoltenHookReport)> done);
void ResetMoltenHookBreaker(
	const QString &pluginId,
	const QString &hookId,
	Fn<void(bool)> done);
void TranslatePluginWithMoltenHook(
	const QString &srcPath,
	const QString &dstPath,
	Fn<void(bool ok, const QString &dstPath, const MoltenHookReport &report)> done);

void Start();
void Shutdown();
int ExportAll(const QString &folder);

[[nodiscard]] bool Available();
[[nodiscard]] bool IsPluginFile(const QString &path);
[[nodiscard]] bool Started();
[[nodiscard]] QJsonArray ProfileRows(
	int64 dialogId,
	const QString &phone,
	const QString &username,
	const QString &bio);
[[nodiscard]] QString RuntimeError();

[[nodiscard]] QJsonValue Call(
	const QString &method,
	const QJsonObject &args = QJsonObject());

QJsonValue SandboxQuery(
	const QString &method,
	const QString &first,
	const QString &second = QString(),
	const QString &third = QString(),
	const QStringList &paths = QStringList());

[[nodiscard]] bool Bypassing();
[[nodiscard]] SendResult OnSendMessage(
	not_null<History*> history,
	const QString &text,
	MsgId replyTo);

[[nodiscard]] std::vector<MenuItem> MenuItems(const QString &type);
void ClickMenuItem(const QString &id, QJsonObject context);

void NotifyNewMessage(not_null<HistoryItem*> item);
void NotifyMessageRemoved(not_null<HistoryItem*> item);
void NotifyUpdate(
	int account,
	const QString &name,
	const QJsonObject &update);
void NotifyUpdates(
	int account,
	const QString &name,
	const QJsonObject &updates);
[[nodiscard]] RequestHookResult OnPreRequest(
	int account,
	const QString &name,
	const QJsonObject &payload = QJsonObject());
[[nodiscard]] RequestHookResult OnPostRequest(
	int account,
	const QString &name,
	const QJsonValue &response = QJsonValue(),
	const QString &error = QString());

void SetHotReloadEnabled(bool enabled);
[[nodiscard]] bool HotReloadEnabled();
void NotifyAppEvent(const QString &name);
void NotifyScreen(const QString &screen, int64 dialogId);
[[nodiscard]] bool InterceptLocalUrl(const QString &url);
[[nodiscard]] bool InterceptUrl(const QString &url);
[[nodiscard]] bool InterceptFileOpen(const QString &path, HistoryItem *item);
[[nodiscard]] bool HasUiHook(const QString &kind);
[[nodiscard]] int UiHookGeneration();
void NotifyPlayerShown(bool shown);
void RegisterComposeField(
	QObject *guard,
	Fn<QString()> get,
	Fn<void(const QString&, bool)> set);
[[nodiscard]] std::vector<std::pair<int, QString>> PlayerMenuItems();
void PlayerMenuClick(int id);
[[nodiscard]] std::optional<QString> UiHookText(
	const QString &kind,
	HistoryItem *item,
	PeerData *peer,
	const QString &text);
[[nodiscard]] bool InterceptClientEvent(
	const QString &kind,
	HistoryItem *item,
	QJsonObject args = QJsonObject());
void FillSendMenuExtra(not_null<Ui::PopupMenu*> menu);

[[nodiscard]] int64 DialogId(not_null<PeerData*> peer);
[[nodiscard]] bool IsTrustedSource(not_null<PeerData*> peer);

[[nodiscard]] rpl::producer<> listChanges();
[[nodiscard]] rpl::producer<QString> settingsChanges();
void notifyListChanged();

} // namespace Exd::Plugins
