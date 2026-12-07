#include "extera/extera_update.h"

#include "base/timer.h"
#include "core/application.h"
#include "core/update_channel.h"
#include "core/version.h"
#include "extera/extera_config.h"
#include "lang/lang_instance.h"
#include "lang/lang_keys.h"
#include "settings.h"
#include "ui/basic_click_handlers.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QProcess>
#include <QtCore/QSaveFile>
#include <QtCore/QUuid>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

namespace Extera::Update {
namespace {

constexpr auto kExteraBase = AppVersionStr;
constexpr auto kExteraBaseNumber = AppVersion;
constexpr auto kExteraBuild = 1;
constexpr auto kCheckInterval = 6 * 60 * 60 * crl::time(1000);
constexpr auto kFirstCheckDelay = 10 * crl::time(1000);
constexpr auto kApiTimeoutMs = 20 * 1000;
constexpr auto kDownloadTimeoutMs = 60 * 1000;
constexpr auto kStreamChunkBytes = qint64(64 * 1024);
constexpr auto kMaxApiResponseBytes = qint64(2 * 1024 * 1024);
constexpr auto kMaxDownloadBytes = qint64(1024) * 1024 * 1024;
constexpr auto kAutoUpdateModeInstall = 0;
constexpr auto kAutoUpdateModeDownload = 1;
constexpr auto kAutoUpdateModeOff = 2;

struct ParsedVersion {
	std::vector<qint64> core;
	bool prerelease = false;
	QStringList preParts;
};

struct State {
	QNetworkAccessManager *manager = nullptr;
	rpl::variable<bool> available = false;
	QString version;
	QString url;
	QString assetUrl;
	QString assetName;
	QString assetDigest;
	QString downloaded;
	QString notes;
	QDateTime published;
	bool prerelease = false;
	bool newer = false;
	bool checkedOnce = false;
	rpl::variable<float64> progress = -1.;
	rpl::event_stream<QString> errors;
	bool downloading = false;
	bool installAfterDownload = false;
	bool checking = false;
	std::vector<Fn<void(CheckResult)>> checkWaiters;
	std::unique_ptr<base::Timer> timer;
	rpl::lifetime lifetime;
};

State &Instance() {
	static auto *const result = new State();
	return *result;
}

[[nodiscard]] bool IsRussianUi() {
	return Lang::LanguageIdOrDefault(Lang::GetInstance().id()).startsWith(
		u"ru"_q,
		Qt::CaseInsensitive);
}

[[nodiscard]] QString TrMsg(const QString &en, const QString &ru) {
	return IsRussianUi() ? ru : en;
}

void RemoveDownloadFolder(const QString &filePath) {
	if (filePath.isEmpty()) {
		return;
	}
	const auto info = QFileInfo(filePath);
	const auto parent = info.absolutePath();
	const auto root = QDir(QDir::tempPath() + u"/MoltenGram-Desktop/update"_q)
		.absolutePath();
	if (parent.startsWith(root + '/')) {
		QDir(parent).removeRecursively();
	} else {
		QFile::remove(filePath);
	}
}

void PruneStaleDownloads() {
	const auto base = QDir(QDir::tempPath() + u"/MoltenGram-Desktop/update"_q);
	if (!base.exists()) {
		return;
	}
	const auto cutoff = QDateTime::currentDateTimeUtc().addSecs(-24 * 60 * 60);
	for (const auto &entry : base.entryInfoList(
			QDir::Dirs | QDir::NoDotAndDotDot)) {
		if (entry.lastModified().toUTC() < cutoff) {
			QDir(entry.absoluteFilePath()).removeRecursively();
		}
	}
}

[[nodiscard]] QStringList SplitPrereleaseTokens(const QString &suffix) {
	auto tokens = QStringList();
	auto current = QString();
	auto currentIsDigit = false;
	const auto flush = [&] {
		if (!current.isEmpty()) {
			tokens.push_back(current.toLower());
			current.clear();
		}
	};
	for (const auto ch : suffix) {
		if (ch == '.' || ch == '-' || ch == '_' || ch.isSpace()) {
			flush();
			continue;
		}
		if (!ch.isLetterOrNumber()) {
			flush();
			continue;
		}
		const auto isDigit = ch.isDigit();
		if (!current.isEmpty() && currentIsDigit != isDigit) {
			flush();
		}
		current.append(ch);
		currentIsDigit = isDigit;
	}
	flush();
	return tokens;
}

[[nodiscard]] int PrereleaseStageRank(const QString &token) {
	if (token == u"dev"_q || token == u"nightly"_q || token == u"canary"_q) {
		return 0;
	} else if (token == u"alpha"_q || token == u"a"_q) {
		return 1;
	} else if (token == u"beta"_q || token == u"b"_q) {
		return 2;
	} else if (token == u"rc"_q || token == u"pre"_q) {
		return 3;
	}
	return -1;
}

[[nodiscard]] ParsedVersion Parse(
		QString version,
		bool forcePrerelease = false) {
	version = version.trimmed();
	if (version.startsWith('v') || version.startsWith('V')) {
		version = version.mid(1);
	}
	// Strip SemVer build metadata (+...).
	if (const auto plus = version.indexOf('+'); plus >= 0) {
		version = version.left(plus);
	}
	auto coreText = version;
	auto preText = QString();
	auto splitAt = -1;
	for (auto i = 0; i < version.size(); ++i) {
		const auto ch = version[i];
		if (ch != '.' && !ch.isDigit()) {
			splitAt = i;
			break;
		}
	}
	if (splitAt >= 0) {
		coreText = version.left(splitAt);
		preText = version.mid(splitAt);
		while (preText.startsWith('-') || preText.startsWith('.')
			|| preText.startsWith('_')) {
			preText = preText.mid(1);
		}
	}

	auto parsed = ParsedVersion();
	for (const auto &part : coreText.split('.')) {
		if (part.isEmpty()) {
			continue;
		}
		auto ok = false;
		const auto value = part.toLongLong(&ok);
		parsed.core.push_back(ok ? std::max<qint64>(value, 0) : 0);
	}
	while (parsed.core.size() < 4) {
		parsed.core.push_back(0);
	}
	if (!preText.isEmpty()) {
		parsed.prerelease = true;
		parsed.preParts = SplitPrereleaseTokens(preText);
	} else if (forcePrerelease) {
		parsed.prerelease = true;
	}
	return parsed;
}

[[nodiscard]] int CompareVersions(
		const ParsedVersion &a,
		const ParsedVersion &b) {
	const auto maxLen = std::max(a.core.size(), b.core.size());
	for (std::size_t i = 0; i < maxLen; ++i) {
		const auto av = (i < a.core.size()) ? a.core[i] : qint64(0);
		const auto bv = (i < b.core.size()) ? b.core[i] : qint64(0);
		if (av != bv) {
			return (av < bv) ? -1 : 1;
		}
	}
	// Prerelease is always strictly lower than stable of the same numeric version.
	if (a.prerelease != b.prerelease) {
		return a.prerelease ? -1 : 1;
	}
	if (!a.prerelease) {
		return 0;
	}
	const auto minPre = std::min(a.preParts.size(), b.preParts.size());
	for (auto i = 0; i < minPre; ++i) {
		const auto &ap = a.preParts[i];
		const auto &bp = b.preParts[i];
		if (ap == bp) {
			continue;
		}
		auto aOk = false;
		auto bOk = false;
		const auto aNum = ap.toLongLong(&aOk);
		const auto bNum = bp.toLongLong(&bOk);
		if (aOk && bOk) {
			if (aNum != bNum) {
				return (aNum < bNum) ? -1 : 1;
			}
			continue;
		}
		if (aOk != bOk) {
			return aOk ? -1 : 1;
		}
		const auto aRank = PrereleaseStageRank(ap);
		const auto bRank = PrereleaseStageRank(bp);
		if (aRank >= 0 && bRank >= 0 && aRank != bRank) {
			return (aRank < bRank) ? -1 : 1;
		}
		const auto cmp = QString::compare(ap, bp, Qt::CaseInsensitive);
		if (cmp != 0) {
			return (cmp < 0) ? -1 : 1;
		}
	}
	if (a.preParts.size() != b.preParts.size()) {
		return (a.preParts.size() < b.preParts.size()) ? -1 : 1;
	}
	return 0;
}

[[nodiscard]] ParsedVersion Current() {
	auto result = Parse(QString::fromLatin1(kExteraBase));
	result.core.resize(3);
	result.core.push_back(kExteraBuild);
	if (Core::BuildIsCanary) {
		result.prerelease = true;
		result.preParts = {
			u"canary"_q,
			QString::number(Core::CanaryBuildCounter),
		};
	} else if (cAlphaVersion()) {
		result.prerelease = true;
		result.preParts = {
			u"alpha"_q,
			QString::number(cAlphaVersion()),
		};
	} else if (AppBetaVersion) {
		result.prerelease = true;
		result.preParts = { u"beta"_q };
	}
	return result;
}

#ifdef Q_OS_LINUX
[[nodiscard]] bool IsSystemPath(const QString &path) {
	return path.startsWith(u"/usr/"_q)
		|| path.startsWith(u"/opt/"_q)
		|| path.startsWith(u"/app/"_q)
		|| path.startsWith(u"/snap/"_q)
		|| path.startsWith(u"/nix/"_q);
}
[[nodiscard]] bool IsSystemManagedLinux() {
	if (!qEnvironmentVariableIsEmpty("FLATPAK_ID")
		|| !qEnvironmentVariableIsEmpty("SNAP")) {
		return true;
	}
	// Check $APPIMAGE path FIRST (applicationDirPath() points inside /tmp/.mount_*).
	const auto appImage = QString::fromLocal8Bit(qgetenv("APPIMAGE"));
	if (!appImage.isEmpty()) {
		const auto info = QFileInfo(appImage);
		const auto resolved = info.canonicalFilePath().isEmpty()
			? info.absoluteFilePath()
			: info.canonicalFilePath();
		if (IsSystemPath(resolved)) {
			return true;
		}
		const auto dirInfo = QFileInfo(QFileInfo(resolved).absolutePath());
		return !dirInfo.isWritable();
	}
	return IsSystemPath(QCoreApplication::applicationDirPath());
}
#endif // Q_OS_LINUX

#ifdef Q_OS_MAC
[[nodiscard]] bool IsHomebrewMac() {
	auto bundleDir = QDir(QCoreApplication::applicationDirPath());
	bundleDir.cdUp(); // Contents
	bundleDir.cdUp(); // MoltenGram-Desktop.app
	const auto canonical = QFileInfo(bundleDir.absolutePath())
		.canonicalFilePath();
	if (canonical.startsWith(u"/opt/homebrew/Caskroom/"_q)
		|| canonical.startsWith(u"/usr/local/Caskroom/"_q)) {
		return true;
	}
	return QDir(u"/opt/homebrew/Caskroom/moltengram-desktop"_q).exists()
		|| QDir(u"/usr/local/Caskroom/moltengram-desktop"_q).exists();
}
#endif // Q_OS_MAC

[[nodiscard]] bool Installed() {
#if defined(Q_OS_WIN)
	return QFile::exists(
		QCoreApplication::applicationDirPath() + u"/unins000.exe"_q);
#elif defined(Q_OS_MAC)
	return !IsHomebrewMac();
#elif defined(Q_OS_LINUX)
	return !IsSystemManagedLinux() && !qEnvironmentVariableIsEmpty("APPIMAGE");
#else
	return false;
#endif
}

[[nodiscard]] QString ManualInstallHint(const QString &assetName) {
#if defined(Q_OS_MAC)
	if (IsHomebrewMac()) {
		return TrMsg(
			u"Managed by Homebrew Cask. Run: brew upgrade --cask moltengram-desktop"_q,
			u"\u0423\u0441\u0442\u0430\u043D\u043E\u0432\u043B\u0435\u043D\u043E \u0447\u0435\u0440\u0435\u0437 Homebrew Cask. \u0412\u044B\u043F\u043E\u043B\u043D\u0438\u0442\u0435: brew upgrade --cask moltengram-desktop"_q);
	}
#elif defined(Q_OS_LINUX)
	if (IsSystemManagedLinux()) {
		return TrMsg(
			u"This installation is managed by your system package manager or is read-only. Update via your package manager or open the release page."_q,
			u"\u041F\u0440\u0438\u043B\u043E\u0436\u0435\u043D\u0438\u0435 \u0443\u043F\u0440\u0430\u0432\u043B\u044F\u0435\u0442\u0441\u044F \u0441\u0438\u0441\u0442\u0435\u043C\u043D\u044B\u043C \u043C\u0435\u043D\u0435\u0434\u0436\u0435\u0440\u043E\u043C \u043F\u0430\u043A\u0435\u0442\u043E\u0432 \u0438\u043B\u0438 \u0434\u043E\u0441\u0442\u0443\u043F\u043D\u043E \u0442\u043E\u043B\u044C\u043A\u043E \u0434\u043B\u044F \u0447\u0442\u0435\u043D\u0438\u044F. \u041E\u0431\u043D\u043E\u0432\u0438\u0442\u0435 \u0435\u0433\u043E \u0447\u0435\u0440\u0435\u0437 \u043C\u0435\u043D\u0435\u0434\u0436\u0435\u0440 \u043F\u0430\u043A\u0435\u0442\u043E\u0432 \u0438\u043B\u0438 \u043E\u0442\u043A\u0440\u043E\u0439\u0442\u0435 \u0441\u0442\u0440\u0430\u043D\u0438\u0446\u0443 \u0440\u0435\u043B\u0438\u0437\u0430."_q);
	}
	if (qEnvironmentVariableIsEmpty("APPIMAGE")) {
		if (assetName.endsWith(u".tar.gz"_q)) {
			return TrMsg(
				u"Portable .tar.gz builds cannot self-update automatically. Open the release page to download the archive or use the AppImage."_q,
				u"\u041F\u043E\u0440\u0442\u0430\u0442\u0438\u0432\u043D\u044B\u0435 \u0441\u0431\u043E\u0440\u043A\u0438 .tar.gz \u043D\u0435 \u043E\u0431\u043D\u043E\u0432\u043B\u044F\u044E\u0442\u0441\u044F \u0430\u0432\u0442\u043E\u043C\u0430\u0442\u0438\u0447\u0435\u0441\u043A\u0438. \u041E\u0442\u043A\u0440\u043E\u0439\u0442\u0435 \u0441\u0442\u0440\u0430\u043D\u0438\u0446\u0443 \u0440\u0435\u043B\u0438\u0437\u0430 \u0438\u043B\u0438 \u0438\u0441\u043F\u043E\u043B\u044C\u0437\u0443\u0439\u0442\u0435 AppImage."_q);
		}
		return TrMsg(
			u"Automatic installation is only available for AppImage builds. Open the release page to update manually."_q,
			u"\u0410\u0432\u0442\u043E\u0443\u0441\u0442\u0430\u043D\u043E\u0432\u043A\u0430 \u0434\u043E\u0441\u0442\u0443\u043F\u043D\u0430 \u0442\u043E\u043B\u044C\u043A\u043E \u0434\u043B\u044F AppImage. \u041E\u0442\u043A\u0440\u043E\u0439\u0442\u0435 \u0441\u0442\u0440\u0430\u043D\u0438\u0446\u0443 \u0440\u0435\u043B\u0438\u0437\u0430 \u0434\u043B\u044F \u0440\u0443\u0447\u043D\u043E\u0433\u043E \u043E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u044F."_q);
	}
#endif
	Q_UNUSED(assetName);
	return QString();
}

#ifdef Q_OS_LINUX
[[nodiscard]] bool MatchesLinuxArch(const QString &nameLower) {
#if defined(Q_PROCESSOR_ARM_64)
	return nameLower.contains(u"arm64"_q) || nameLower.contains(u"aarch64"_q);
#elif defined(Q_PROCESSOR_X86_64)
	return nameLower.contains(u"x86_64"_q)
		|| nameLower.contains(u"amd64"_q)
		|| nameLower.contains(u"x64"_q);
#else
	Q_UNUSED(nameLower);
	return false;
#endif
}
#endif // Q_OS_LINUX

[[nodiscard]] bool MatchesPlatformAsset(const QString &name) {
#if defined(Q_OS_WIN)
#if defined(Q_PROCESSOR_ARM_64)
	return name.startsWith(u"MoltenGram-Desktop-setup-arm64"_q)
		&& name.endsWith(u".exe"_q);
#else
	return name.startsWith(u"MoltenGram-Desktop-setup-x64"_q)
		&& name.endsWith(u".exe"_q);
#endif
#elif defined(Q_OS_MAC)
#if defined(Q_PROCESSOR_ARM_64)
	return name.startsWith(u"MoltenGram-Desktop-macos-arm64"_q)
		&& name.endsWith(u".dmg"_q);
#else
	return name.startsWith(u"MoltenGram-Desktop-macos-x64"_q)
		&& name.endsWith(u".dmg"_q);
#endif
#elif defined(Q_OS_LINUX)
	const auto lower = name.toLower();
	if (!name.startsWith(u"MoltenGram-Desktop"_q)
		|| !MatchesLinuxArch(lower)) {
		return false;
	}
	if (!qEnvironmentVariableIsEmpty("APPIMAGE")) {
		return name.endsWith(u".AppImage"_q);
	}
	return lower.contains(u"linux"_q) && name.endsWith(u".tar.gz"_q);
#else
	Q_UNUSED(name);
	return false;
#endif
}

[[nodiscard]] bool IsValidSha256Hex(const QString &hex) {
	if (hex.size() != 64) {
		return false;
	}
	for (const auto ch : hex) {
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

[[nodiscard]] bool IsAllowedReleaseUrl(const QString &url) {
	return url.startsWith(u"https://github.com/AltSquad/MoltenGram-Desktop/"_q);
}

[[nodiscard]] bool IsAllowedDownloadUrl(const QString &url) {
	return url.startsWith(
		u"https://github.com/AltSquad/MoltenGram-Desktop/releases/download/"_q);
}

[[nodiscard]] QString FileDigest(const QString &path) {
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

void EmitError(const QString &message) {
	if (!Core::Quitting() && !message.isEmpty()) {
		Instance().errors.fire_copy(message);
	}
}

void RunInstaller(const QString &path) {
	auto &state = Instance();
	state.installAfterDownload = false;
	if (state.assetDigest.isEmpty() || FileDigest(path) != state.assetDigest) {
		RemoveDownloadFolder(path);
		state.downloaded = QString();
		state.progress = -1.;
		EmitError(TrMsg(
			u"Update verification failed (SHA-256 mismatch)."_q,
			u"\u041E\u0448\u0438\u0431\u043A\u0430 \u043F\u0440\u043E\u0432\u0435\u0440\u043A\u0438 \u043E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u044F (\u043D\u0435\u0441\u043E\u0432\u043F\u0430\u0434\u0435\u043D\u0438\u0435 SHA-256)."_q));
		return;
	}
#if defined(Q_OS_WIN)
	const auto started = QProcess::startDetached(path, {
		u"/SILENT"_q,
		u"/SUPPRESSMSGBOXES"_q,
		u"/NORESTART"_q,
		u"/CLOSEAPPLICATIONS"_q,
		u"/RESTARTAPPLICATIONS"_q,
	});
	if (started) {
		Core::Quit();
	} else {
		state.progress = -1.;
		EmitError(TrMsg(
			u"Could not launch the update installer."_q,
			u"\u041D\u0435 \u0443\u0434\u0430\u043B\u043E\u0441\u044C \u0437\u0430\u043F\u0443\u0441\u0442\u0438\u0442\u044C \u0443\u0441\u0442\u0430\u043D\u043E\u0432\u0449\u0438\u043A \u043E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u044F."_q));
	}
#elif defined(Q_OS_MAC)
	if (!QProcess::startDetached(u"open"_q, { path })) {
		RemoveDownloadFolder(path);
		state.downloaded = QString();
		state.progress = -1.;
		EmitError(TrMsg(
			u"Could not open the downloaded disk image."_q,
			u"\u041D\u0435 \u0443\u0434\u0430\u043B\u043E\u0441\u044C \u043E\u0442\u043A\u0440\u044B\u0442\u044C \u0437\u0430\u0433\u0440\u0443\u0436\u0435\u043D\u043D\u044B\u0439 \u043E\u0431\u0440\u0430\u0437 .dmg."_q));
	}
#elif defined(Q_OS_LINUX)
	const auto appImage = QString::fromLocal8Bit(qgetenv("APPIMAGE"));
	if (!appImage.isEmpty() && path.endsWith(u".AppImage"_q)) {
		const auto execPerms = QFile::ReadOwner
			| QFile::WriteOwner
			| QFile::ExeOwner
			| QFile::ReadGroup
			| QFile::ExeGroup
			| QFile::ReadOther
			| QFile::ExeOther;
		const auto staged = appImage + u".new"_q;
		const auto backup = appImage + u".old"_q;
		QFile::remove(staged);
		if (!QFile::copy(path, staged)
			|| !QFile::setPermissions(staged, execPerms)) {
			QFile::remove(staged);
			state.progress = -1.;
			EmitError(TrMsg(
				u"Could not write updated AppImage (check disk space and permissions)."_q,
				u"\u041D\u0435 \u0443\u0434\u0430\u043B\u043E\u0441\u044C \u0437\u0430\u043F\u0438\u0441\u0430\u0442\u044C \u043E\u0431\u043D\u043E\u0432\u043B\u0451\u043D\u043D\u044B\u0439 AppImage (\u043F\u0440\u043E\u0432\u0435\u0440\u044C\u0442\u0435 \u043C\u0435\u0441\u0442\u043E \u043D\u0430 \u0434\u0438\u0441\u043A\u0435 \u0438 \u043F\u0440\u0430\u0432\u0430 \u0434\u043E\u0441\u0442\u0443\u043F\u0430)."_q));
			return;
		}
		QFile::remove(backup);
		if (!QFile::rename(appImage, backup)) {
			QFile::remove(staged);
			state.progress = -1.;
			EmitError(TrMsg(
				u"Could not back up the current AppImage."_q,
				u"\u041D\u0435 \u0443\u0434\u0430\u043B\u043E\u0441\u044C \u0441\u043E\u0437\u0434\u0430\u0442\u044C \u0440\u0435\u0437\u0435\u0440\u0432\u043D\u0443\u044E \u043A\u043E\u043F\u0438\u044E \u0442\u0435\u043A\u0443\u0449\u0435\u0433\u043E AppImage."_q));
			return;
		}
		if (!QFile::rename(staged, appImage)) {
			QFile::remove(staged);
			QFile::rename(backup, appImage);
			state.progress = -1.;
			EmitError(TrMsg(
				u"Could not replace the current AppImage; original restored."_q,
				u"\u041D\u0435 \u0443\u0434\u0430\u043B\u043E\u0441\u044C \u0437\u0430\u043C\u0435\u043D\u0438\u0442\u044C AppImage; \u043F\u0440\u0435\u0436\u043D\u044F\u044F \u0432\u0435\u0440\u0441\u0438\u044F \u0432\u043E\u0441\u0441\u0442\u0430\u043D\u043E\u0432\u043B\u0435\u043D\u0430."_q));
			return;
		}
		// Start the new AppImage BEFORE deleting the backup; roll back on failure.
		if (QProcess::startDetached(appImage, {})) {
			QFile::remove(backup);
			RemoveDownloadFolder(path);
			state.downloaded = QString();
			Core::Quit();
			return;
		}
		QFile::remove(appImage);
		QFile::rename(backup, appImage);
		state.progress = -1.;
		EmitError(TrMsg(
			u"Updated AppImage failed to launch; original restored."_q,
			u"\u041D\u0435 \u0443\u0434\u0430\u043B\u043E\u0441\u044C \u0437\u0430\u043F\u0443\u0441\u0442\u0438\u0442\u044C \u043D\u043E\u0432\u044B\u0439 AppImage; \u043F\u0440\u0435\u0436\u043D\u044F\u044F \u0432\u0435\u0440\u0441\u0438\u044F \u0432\u043E\u0441\u0441\u0442\u0430\u043D\u043E\u0432\u043B\u0435\u043D\u0430."_q));
		return;
	}
	OpenRelease();
#else
	OpenRelease();
#endif
}

void Download(bool install) {
	auto &state = Instance();
	if (!Installed()
		|| state.assetUrl.isEmpty()
		|| state.assetName.isEmpty()
		|| !IsValidSha256Hex(state.assetDigest)) {
		state.installAfterDownload = false;
		if (install) {
			OpenRelease();
		}
		return;
	}
	state.installAfterDownload = state.installAfterDownload || install;
	if (!state.downloaded.isEmpty() && QFile::exists(state.downloaded)) {
		if (state.installAfterDownload) {
			RunInstaller(state.downloaded);
		}
		return;
	} else if (state.downloading) {
		return;
	}

	const auto folder = QDir::tempPath()
		+ u"/MoltenGram-Desktop/update/"_q
		+ QUuid::createUuid().toString(QUuid::WithoutBraces);
	if (!QDir().mkpath(folder)) {
		state.progress = -1.;
		state.installAfterDownload = false;
		EmitError(TrMsg(
			u"Could not create temporary update directory."_q,
			u"\u041D\u0435 \u0443\u0434\u0430\u043B\u043E\u0441\u044C \u0441\u043E\u0437\u0434\u0430\u0442\u044C \u0432\u0440\u0435\u043C\u0435\u043D\u043D\u0443\u044E \u043F\u0430\u043F\u043A\u0443 \u043E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u044F."_q));
		return;
	}
	const auto targetPath = folder + '/' + state.assetName;
	auto saveFile = std::make_shared<QSaveFile>(targetPath);
	if (!saveFile->open(QIODevice::WriteOnly)) {
		QDir(folder).removeRecursively();
		state.progress = -1.;
		state.installAfterDownload = false;
		EmitError(TrMsg(
			u"Could not open temporary update file for writing."_q,
			u"\u041D\u0435 \u0443\u0434\u0430\u043B\u043E\u0441\u044C \u043E\u0442\u043A\u0440\u044B\u0442\u044C \u0432\u0440\u0435\u043C\u0435\u043D\u043D\u044B\u0439 \u0444\u0430\u0439\u043B \u043E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u044F \u0434\u043B\u044F \u0437\u0430\u043F\u0438\u0441\u0438."_q));
		return;
	}

	const auto expectedDigest = state.assetDigest;
	const auto expectedVersion = state.version;
	const auto hasher = std::make_shared<QCryptographicHash>(
		QCryptographicHash::Sha256);
	const auto writeFailed = std::make_shared<bool>(false);
	const auto sizeExceeded = std::make_shared<bool>(false);
	const auto bytesWritten = std::make_shared<qint64>(0);

	state.downloading = true;
	state.progress = 0.;
	if (!state.manager) {
		state.manager = new QNetworkAccessManager(qApp);
	}
	auto request = QNetworkRequest(QUrl(state.assetUrl));
	request.setRawHeader("User-Agent", "MoltenGram-Desktop");
	request.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	request.setAttribute(
		QNetworkRequest::CacheLoadControlAttribute,
		QNetworkRequest::AlwaysNetwork);
	request.setTransferTimeout(kDownloadTimeoutMs);
	const auto reply = state.manager->get(request);

	const auto drainReply = [=](QNetworkReply *r) {
		while (!*writeFailed && !*sizeExceeded && r->bytesAvailable() > 0) {
			const auto chunk = r->read(kStreamChunkBytes);
			if (chunk.isEmpty()) {
				break;
			}
			if (*bytesWritten + qint64(chunk.size()) > kMaxDownloadBytes) {
				*sizeExceeded = true;
				saveFile->cancelWriting();
				r->abort();
				return;
			}
			const auto written = saveFile->write(chunk);
			if (written != chunk.size()) {
				*writeFailed = true;
				saveFile->cancelWriting();
				r->abort();
				return;
			}
			hasher->addData(chunk);
			*bytesWritten += written;
		}
	};

	QObject::connect(reply, &QNetworkReply::metaDataChanged, reply, [=] {
		const auto lenVar = reply->header(QNetworkRequest::ContentLengthHeader);
		if (lenVar.isValid() && lenVar.toLongLong() > kMaxDownloadBytes) {
			*sizeExceeded = true;
			saveFile->cancelWriting();
			reply->abort();
		}
	});
	QObject::connect(reply, &QNetworkReply::readyRead, reply, [=] {
		if (Core::Quitting()) {
			saveFile->cancelWriting();
			reply->abort();
			return;
		}
		drainReply(reply);
	});
	QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [=](
			qint64 received,
			qint64 total) {
		if (Core::Quitting() || *writeFailed || *sizeExceeded) {
			return;
		}
		if (total > 0) {
			Instance().progress = std::clamp(
				float64(received) / float64(total),
				0.,
				0.99);
		}
	});
	QObject::connect(reply, &QNetworkReply::finished, reply, [=] {
		reply->deleteLater();
		if (Core::Quitting()) {
			saveFile->cancelWriting();
			QDir(folder).removeRecursively();
			Instance().downloading = false;
			Instance().installAfterDownload = false;
			return;
		}
		auto &state = Instance();
		const auto fail = [&](const QString &reason) {
			saveFile->cancelWriting();
			QDir(folder).removeRecursively();
			state.downloading = false;
			state.progress = -1.;
			state.installAfterDownload = false;
			EmitError(reason);
		};
		if (!*writeFailed
			&& !*sizeExceeded
			&& reply->error() == QNetworkReply::NoError) {
			drainReply(reply);
		}
		if (*sizeExceeded) {
			fail(TrMsg(
				u"Update download aborted: file exceeds maximum allowed size."_q,
				u"\u0417\u0430\u0433\u0440\u0443\u0437\u043A\u0430 \u043E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u044F \u043F\u0440\u0435\u0440\u0432\u0430\u043D\u0430: \u0444\u0430\u0439\u043B \u0441\u043B\u0438\u0448\u043A\u043E\u043C \u0431\u043E\u043B\u044C\u0448\u043E\u0439."_q));
			return;
		}
		if (*writeFailed) {
			fail(TrMsg(
				u"Update download failed: disk write error or insufficient space."_q,
				u"\u041E\u0448\u0438\u0431\u043A\u0430 \u0437\u0430\u043F\u0438\u0441\u0438 \u043D\u0430 \u0434\u0438\u0441\u043A \u0438\u043B\u0438 \u043D\u0435\u0434\u043E\u0441\u0442\u0430\u0442\u043E\u0447\u043D\u043E \u0441\u0432\u043E\u0431\u043E\u0434\u043D\u043E\u0433\u043E \u043C\u0435\u0441\u0442\u0430."_q));
			return;
		}
		const auto status = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		if (reply->error() != QNetworkReply::NoError
			|| (status > 0 && (status < 200 || status >= 300))) {
			fail(TrMsg(
				u"Update download failed: "_q + reply->errorString(),
				u"\u041D\u0435 \u0443\u0434\u0430\u043B\u043E\u0441\u044C \u0441\u043A\u0430\u0447\u0430\u0442\u044C \u043E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u0435: "_q + reply->errorString()));
			return;
		}
		if (*bytesWritten <= 0) {
			fail(TrMsg(
				u"Update download failed: empty response."_q,
				u"\u041D\u0435 \u0443\u0434\u0430\u043B\u043E\u0441\u044C \u0441\u043A\u0430\u0447\u0430\u0442\u044C \u043E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u0435: \u043F\u0443\u0441\u0442\u043E\u0439 \u0444\u0430\u0439\u043B."_q));
			return;
		}
		const auto digest = QString::fromLatin1(hasher->result().toHex()).toLower();
		if (expectedDigest.isEmpty() || digest != expectedDigest) {
			fail(TrMsg(
				u"Update verification failed (SHA-256 mismatch)."_q,
				u"\u041E\u0448\u0438\u0431\u043A\u0430 \u043F\u0440\u043E\u0432\u0435\u0440\u043A\u0438 \u043E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u044F (\u043D\u0435\u0441\u043E\u0432\u043F\u0430\u0434\u0435\u043D\u0438\u0435 SHA-256)."_q));
			return;
		}
		if (!saveFile->commit()) {
			fail(TrMsg(
				u"Could not finalize downloaded update file."_q,
				u"\u041D\u0435 \u0443\u0434\u0430\u043B\u043E\u0441\u044C \u0441\u043E\u0445\u0440\u0430\u043D\u0438\u0442\u044C \u0437\u0430\u0433\u0440\u0443\u0436\u0435\u043D\u043D\u044B\u0439 \u0444\u0430\u0439\u043B \u043E\u0431\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u044F."_q));
			return;
		}
		state.downloading = false;
		if (state.version != expectedVersion) {
			RemoveDownloadFolder(targetPath);
			state.progress = -1.;
			state.installAfterDownload = false;
			return;
		}
		if (!state.downloaded.isEmpty() && state.downloaded != targetPath) {
			RemoveDownloadFolder(state.downloaded);
		}
		state.downloaded = targetPath;
		state.progress = 1.;
		if (base::take(state.installAfterDownload)) {
			RunInstaller(targetPath);
		}
	});
}

void FinishCheck(CheckResult result) {
	auto &state = Instance();
	state.checking = false;
	auto waiters = base::take(state.checkWaiters);
	if (Core::Quitting()) {
		return;
	}
	for (const auto &done : waiters) {
		if (done) {
			done(result);
		}
	}
}

void Apply(const QJsonObject &object) {
	const auto tag = object.value(u"tag_name"_q).toString().trimmed();
	if (tag.isEmpty() || object.value(u"draft"_q).toBool()) {
		FinishCheck(CheckResult::Failed);
		return;
	}
	auto &state = Instance();
	state.checkedOnce = true;
	const auto isPre = object.value(u"prerelease"_q).toBool();
	const auto isNewer = (CompareVersions(Parse(tag, isPre), Current()) > 0);
	// Never mutate asset metadata or download state while a download is active.
	if (state.downloading) {
		FinishCheck(state.newer ? CheckResult::Available : CheckResult::Latest);
		return;
	}
	if (state.version != tag) {
		if (!state.downloaded.isEmpty()) {
			RemoveDownloadFolder(state.downloaded);
			state.downloaded = QString();
		}
		state.progress = -1.;
		state.installAfterDownload = false;
	}
	state.version = tag;
	state.notes = object.value(u"body"_q).toString();
	state.published = QDateTime::fromString(
		object.value(u"published_at"_q).toString(),
		Qt::ISODate).toLocalTime();
	state.prerelease = isPre;
	const auto page = object.value(u"html_url"_q).toString();
	state.url = IsAllowedReleaseUrl(page) ? page : QString();
	state.assetUrl = QString();
	state.assetName = QString();
	state.assetDigest = QString();
	for (const auto &asset : object.value(u"assets"_q).toArray()) {
		const auto info = asset.toObject();
		const auto name = info.value(u"name"_q).toString();
		const auto url = info.value(u"browser_download_url"_q).toString();
		const auto digest = info.value(u"digest"_q).toString();
		if (MatchesPlatformAsset(name)
			&& !name.contains('/')
			&& !name.contains('\\')
			&& name != u"."_q
			&& name != u".."_q
			&& IsAllowedDownloadUrl(url)
			&& digest.startsWith(u"sha256:"_q)) {
			const auto hex = digest.mid(7).toLower();
			if (IsValidSha256Hex(hex)) {
				state.assetName = name;
				state.assetUrl = url;
				state.assetDigest = hex;
				break;
			}
		}
	}
	state.newer = isNewer;
	state.available = state.newer
		&& (Extera::String(u"exd_update_skip"_q) != tag);
	if (state.available.current()) {
		const auto mode = Extera::Int(u"auto_update"_q);
		if (mode == kAutoUpdateModeInstall || mode == kAutoUpdateModeDownload) {
			Download(mode == kAutoUpdateModeInstall);
		}
	}
	FinishCheck(state.newer ? CheckResult::Available : CheckResult::Latest);
}

void Check(Fn<void(CheckResult)> done = nullptr) {
	auto &state = Instance();
	if (done) {
		state.checkWaiters.push_back(std::move(done));
	}
	if (state.downloading) {
		FinishCheck(state.newer ? CheckResult::Available : CheckResult::Latest);
		return;
	}
	if (state.checking) {
		return;
	}
	state.checking = true;
	if (!state.manager) {
		state.manager = new QNetworkAccessManager(qApp);
	}
	const auto beta = Extera::Bool(u"exd_update_beta"_q);
	auto request = QNetworkRequest(QUrl(beta
		? u"https://api.github.com/repos/AltSquad/MoltenGram-Desktop/releases?per_page=10"_q
		: u"https://api.github.com/repos/AltSquad/MoltenGram-Desktop/releases/latest"_q));
	request.setRawHeader("Accept", "application/vnd.github+json");
	request.setRawHeader("User-Agent", "MoltenGram-Desktop");
	request.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	request.setAttribute(
		QNetworkRequest::CacheLoadControlAttribute,
		QNetworkRequest::AlwaysNetwork);
	request.setTransferTimeout(kApiTimeoutMs);
	const auto reply = state.manager->get(request);
	const auto buffer = std::make_shared<QByteArray>();
	const auto overflow = std::make_shared<bool>(false);

	QObject::connect(reply, &QNetworkReply::metaDataChanged, reply, [=] {
		const auto lenVar = reply->header(QNetworkRequest::ContentLengthHeader);
		if (lenVar.isValid() && lenVar.toLongLong() > kMaxApiResponseBytes) {
			*overflow = true;
			reply->abort();
		}
	});
	QObject::connect(reply, &QNetworkReply::readyRead, reply, [=] {
		if (*overflow) {
			reply->abort();
			return;
		}
		const auto remaining = kMaxApiResponseBytes - qint64(buffer->size());
		if (remaining < 0) {
			*overflow = true;
			reply->abort();
			return;
		}
		const auto chunk = reply->read(remaining + 1);
		if (qint64(buffer->size()) + qint64(chunk.size()) > kMaxApiResponseBytes) {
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
			Instance().checking = false;
			Instance().checkWaiters.clear();
			return;
		}
		if (!*overflow && reply->bytesAvailable() > 0) {
			const auto remaining = kMaxApiResponseBytes - qint64(buffer->size());
			const auto chunk = reply->read(std::max<qint64>(remaining, 0) + 1);
			if (qint64(buffer->size()) + qint64(chunk.size()) > kMaxApiResponseBytes) {
				*overflow = true;
				buffer->clear();
			} else {
				buffer->append(chunk);
			}
		}
		const auto status = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		if (*overflow
			|| reply->error() != QNetworkReply::NoError
			|| (status > 0 && (status < 200 || status >= 300))) {
			FinishCheck(CheckResult::Failed);
			return;
		}
		const auto document = QJsonDocument::fromJson(*buffer);
		if (!beta) {
			Apply(document.object());
			return;
		}
		auto best = QJsonObject();
		auto bestVer = ParsedVersion();
		auto hasBest = false;
		for (const auto &item : document.array()) {
			const auto object = item.toObject();
			const auto tag = object.value(u"tag_name"_q).toString().trimmed();
			if (tag.isEmpty() || object.value(u"draft"_q).toBool()) {
				continue;
			}
			const auto parsed = Parse(
				tag,
				object.value(u"prerelease"_q).toBool());
			if (!hasBest || CompareVersions(parsed, bestVer) > 0) {
				best = object;
				bestVer = parsed;
				hasBest = true;
			}
		}
		if (hasBest) {
			Apply(best);
			return;
		}
		FinishCheck(CheckResult::Failed);
	});
}

void UpdatePollingSchedule() {
	auto &state = Instance();
	if (!state.timer) {
		return;
	}
	if (Extera::Int(u"auto_update"_q) == kAutoUpdateModeOff) {
		state.timer->cancel();
		return;
	}
	if (!state.timer->isActive()) {
		state.timer->callOnce(
			state.checkedOnce ? kCheckInterval : kFirstCheckDelay);
	}
}

} // namespace

void Start() {
	auto &state = Instance();
	if (state.timer) {
		return;
	}
	PruneStaleDownloads();
	state.timer = std::make_unique<base::Timer>([] {
		if (Extera::Int(u"auto_update"_q) == kAutoUpdateModeOff) {
			return;
		}
		Check();
		if (Extera::Int(u"auto_update"_q) != kAutoUpdateModeOff) {
			Instance().timer->callOnce(kCheckInterval);
		}
	});
	Extera::Config::Instance().intChanges(
		u"auto_update"_q
	) | rpl::on_next([](int) {
		UpdatePollingSchedule();
	}, state.lifetime);
	UpdatePollingSchedule();
}

void CheckNow(Fn<void(CheckResult)> done) {
	Check(std::move(done));
}

int Build() {
	return kExteraBuild;
}

int BaseVersion() {
	return kExteraBaseNumber;
}

QString VersionText() {
	return QString::fromLatin1(kExteraBase)
		+ '.'
		+ QString::number(kExteraBuild);
}

rpl::producer<bool> AvailableValue() {
	return Instance().available.value();
}

QString AvailableVersion() {
	return Instance().version;
}

void Install() {
	auto &state = Instance();
	if (Installed() && !state.assetUrl.isEmpty()) {
		Download(true);
	} else {
		OpenRelease();
	}
}

Release LatestRelease() {
	const auto &state = Instance();
	const auto canInstall = Installed() && !state.assetUrl.isEmpty();
	return {
		.version = state.version,
		.notes = state.notes,
		.published = state.published,
		.prerelease = state.prerelease,
		.newer = state.newer,
		.installable = canInstall,
		.installHint = canInstall
			? QString()
			: ManualInstallHint(state.assetName),
	};
}

rpl::producer<float64> ProgressValue() {
	return Instance().progress.value();
}

rpl::producer<QString> DownloadErrors() {
	return Instance().errors.events();
}

void Skip() {
	auto &state = Instance();
	Extera::Config::Instance().setString(u"exd_update_skip"_q, state.version);
	state.available = false;
}

void OpenAllReleases() {
	UrlClickHandler::Open(
		u"https://github.com/AltSquad/MoltenGram-Desktop/releases"_q);
}

void OpenRelease() {
	const auto &url = Instance().url;
	UrlClickHandler::Open(url.isEmpty()
		? u"https://github.com/AltSquad/MoltenGram-Desktop/releases/latest"_q
		: url);
}

} // namespace Extera::Update
