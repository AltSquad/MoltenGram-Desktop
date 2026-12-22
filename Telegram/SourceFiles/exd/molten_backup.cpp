/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "exd/molten_backup.h"

#include "base/weak_ptr.h"
#include "core/application.h"
#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "lang/lang_keys.h"
#include "settings.h"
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

#include <QtCore/QByteArray>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QHash>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSaveFile>
#include <QtCore/QStandardPaths>
#include <QtWidgets/QFileDialog>

#include <openssl/evp.h>
#include <openssl/rand.h>

#include <cstring>

namespace Exd::MoltenBackup {
namespace {

constexpr char kMagic[4] = { 'M', 'L', 'T', 'N' };
constexpr uchar kFormatVersion = 1;
constexpr int kSaltLen = 16;
constexpr int kIvLen = 12;
constexpr int kTagLen = 16;
constexpr int kKeyLen = 32;
constexpr int kPbkdf2Iters = 100000;
constexpr qint64 kMaxEntryBytes = 32LL * 1024 * 1024;
constexpr qint64 kMaxTotalRestoreBytes = 128LL * 1024 * 1024;
constexpr int kMaxPluginFiles = 512;

bool sIncludePluginsInExport = false;

[[nodiscard]] bool IsRuLocale() {
	return Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
}

[[nodiscard]] QString AppDataDir() {
	return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

[[nodiscard]] QString PluginsBaseDir() {
#ifdef Q_OS_WIN
	return cWorkingDir() + u"tdata/plugins/"_q;
#else
	if (cWorkingDir().isEmpty()) {
		return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + u"/plugins/"_q;
	}
	return cWorkingDir() + u"tdata/plugins/"_q;
#endif
}

[[nodiscard]] QString Sha256Hex(const QByteArray &data) {
	return QString::fromLatin1(
		QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

[[nodiscard]] bool IsSafeSingleName(const QString &name) {
	if (name.isEmpty() || name.size() > 180) {
		return false;
	}
	if (name == u"."_q || name == u".."_q || name.startsWith(QLatin1Char('.'))) {
		return false;
	}
	if (name.contains(u".."_q)) {
		return false;
	}
	for (const QChar ch : name) {
		if (ch == QLatin1Char('/')
			|| ch == QLatin1Char('\\')
			|| ch == QLatin1Char(':')
			|| ch.unicode() < 0x20
			|| ch.unicode() == 0x7F) {
			return false;
		}
	}
	return true;
}

[[nodiscard]] bool IsAllowedPluginFileName(const QString &name) {
	if (!IsSafeSingleName(name)) {
		return false;
	}
	const auto lower = name.toLower();
	return lower.endsWith(u".py"_q)
		|| lower.endsWith(u".plugin"_q)
		|| lower.endsWith(u".elyx"_q)
		|| lower.endsWith(u".eaf"_q);
}

[[nodiscard]] bool IsAllowedPluginDataKey(const QString &key) {
	const auto slash = key.indexOf(QLatin1Char('/'));
	if (slash < 0) {
		if (!IsSafeSingleName(key)) {
			return false;
		}
		const auto lower = key.toLower();
		return lower.endsWith(u".json"_q) && lower != u"_trusted.json"_q;
	}
	if (slash == 0 || key.indexOf(QLatin1Char('/'), slash + 1) >= 0) {
		return false;
	}
	const auto pluginId = key.left(slash);
	const auto fileName = key.mid(slash + 1);
	if (!IsSafeSingleName(pluginId) || !IsSafeSingleName(fileName)) {
		return false;
	}
	const auto lower = fileName.toLower();
	return lower.endsWith(u".json"_q) && lower != u"_trusted.json"_q;
}

[[nodiscard]] bool IsSafeDestinationPath(const QString &rootDir, const QString &destPath) {
	const auto rootInfo = QFileInfo(rootDir);
	const auto canonicalRoot = rootInfo.canonicalFilePath();
	if (canonicalRoot.isEmpty()) {
		return false;
	}
	const auto cleanDest = QDir::cleanPath(destPath);
	const auto prefix = canonicalRoot + QLatin1Char('/');
	const auto destInfo = QFileInfo(cleanDest);
	if (destInfo.isSymLink()) {
		return false;
	}
	const auto parentInfo = QFileInfo(destInfo.absolutePath());
	if (parentInfo.exists() && parentInfo.isSymLink()) {
		return false;
	}
	const auto canonicalParent = parentInfo.canonicalFilePath();
	if (!canonicalParent.isEmpty()) {
		const auto resolved = canonicalParent + QLatin1Char('/') + destInfo.fileName();
		return resolved.startsWith(prefix);
	}
	return cleanDest.startsWith(prefix);
}

[[nodiscard]] bool WriteFileAtomic(const QString &path, const QByteArray &data) {
	QSaveFile out(path);
	if (!out.open(QIODevice::WriteOnly)) {
		return false;
	}
	if (out.write(data) != data.size()) {
		out.cancelWriting();
		return false;
	}
	return out.commit();
}

void StripTrustEscalationKeys(QJsonObject &cfgObj) {
	// Never allow a restored backup to weaken sandbox/guard policy, enable
	// dev server/developer mode, or grant plugin trust automatically.
	cfgObj.remove(u"plugins_unknown_sources"_q);
	cfgObj.remove(u"plugins_guard_level"_q);
	cfgObj.remove(u"plugins_guard"_q);
	cfgObj.remove(u"plugins_guard_blocked"_q);
	cfgObj.remove(u"plugins_no_auto_safe"_q);
	cfgObj.remove(u"plugins_developer_mode"_q);
	cfgObj.remove(u"plugins_dev_server"_q);
}

[[nodiscard]] QStringList CompanionFiles() {
	return {
		u"molten_custom_commands.json"_q,
		u"molten_plugin_store.json"_q,
		u"molten_playlists.json"_q,
		u"molten_custom_pills.json"_q,
	};
}

[[nodiscard]] QStringList CompanionDirs() {
	return {
		u"molten_bookmarks"_q,
		u"molten_local_names"_q,
		u"molten_regex_filters"_q,
	};
}

[[nodiscard]] QByteArray BuildBackupPayloadWithOptions(bool includePlugins) {
	QJsonObject root;
	root.insert(u"format"_q, u"molten_desktop_backup"_q);
	root.insert(u"version"_q, 1);
	root.insert(u"created_at"_q, QDateTime::currentSecsSinceEpoch());

	const auto configDoc = QJsonDocument::fromJson(Exd::Config::Instance().exportJson());
	if (configDoc.isObject()) {
		root.insert(u"exd_config"_q, configDoc.object());
	}

	QJsonObject filesObj;
	const auto baseDir = AppDataDir();
	for (const auto &rel : CompanionFiles()) {
		QFile f(baseDir + u"/"_q + rel);
		if (f.open(QIODevice::ReadOnly) && f.size() <= kMaxEntryBytes) {
			filesObj.insert(rel, QString::fromUtf8(f.readAll().toBase64()));
		}
	}
	for (const auto &dirName : CompanionDirs()) {
		const auto dir = QDir(baseDir + u"/"_q + dirName);
		if (!dir.exists()) {
			continue;
		}
		const auto entries = dir.entryList(
			{ u"*.json"_q },
			QDir::Files | QDir::NoDotAndDotDot);
		for (const auto &fileName : entries) {
			QFile f(dir.filePath(fileName));
			if (f.open(QIODevice::ReadOnly) && f.size() <= kMaxEntryBytes) {
				filesObj.insert(
					dirName + u"/"_q + fileName,
					QString::fromUtf8(f.readAll().toBase64()));
			}
		}
	}
	root.insert(u"files"_q, filesObj);

	if (includePlugins) {
		QJsonObject pluginFilesObj;
		QJsonObject pluginDataObj;
		QJsonObject pluginHashesObj;
		int count = 0;

		const auto pluginsBase = PluginsBaseDir();
		const auto pluginsDirPath = pluginsBase + u"plugins"_q;
		const auto pluginsDir = QDir(pluginsDirPath);
		if (pluginsDir.exists()) {
			const auto entries = pluginsDir.entryList(
				QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks);
			for (const auto &fileName : entries) {
				if (count >= kMaxPluginFiles || !IsAllowedPluginFileName(fileName)) {
					continue;
				}
				QFile f(pluginsDir.filePath(fileName));
				if (!f.open(QIODevice::ReadOnly) || f.size() > kMaxEntryBytes) {
					continue;
				}
				const auto bytes = f.readAll();
				pluginFilesObj.insert(fileName, QString::fromUtf8(bytes.toBase64()));
				pluginHashesObj.insert(u"plugin_files:"_q + fileName, Sha256Hex(bytes));
				++count;
			}

			// Per-plugin runtime .data/<plugin_id>/*.json files
			const auto dataRootPath = pluginsDirPath + u"/.data"_q;
			const auto dataRoot = QDir(dataRootPath);
			if (dataRoot.exists()) {
				const auto pluginDirs = dataRoot.entryList(
					QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
				for (const auto &pluginId : pluginDirs) {
					if (!IsSafeSingleName(pluginId)) {
						continue;
					}
					const auto subDir = QDir(dataRoot.filePath(pluginId));
					QDirIterator it(
						subDir.absolutePath(),
						{ u"*.json"_q },
						QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks);
					while (it.hasNext() && count < kMaxPluginFiles) {
						it.next();
						const auto fileName = it.fileName();
						const auto relKey = pluginId + QLatin1Char('/') + fileName;
						if (!IsAllowedPluginDataKey(relKey)) {
							continue;
						}
						QFile f(it.filePath());
						if (!f.open(QIODevice::ReadOnly) || f.size() > kMaxEntryBytes) {
							continue;
						}
						const auto bytes = f.readAll();
						pluginDataObj.insert(relKey, QString::fromUtf8(bytes.toBase64()));
						pluginHashesObj.insert(u"plugin_data:"_q + relKey, Sha256Hex(bytes));
						++count;
					}
				}
			}
		}

		// Per-plugin settings JSON files (explicitly excluding _trusted.json)
		const auto settingsDir = QDir(pluginsBase + u"settings"_q);
		if (settingsDir.exists()) {
			const auto entries = settingsDir.entryList(
				{ u"*.json"_q },
				QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks);
			for (const auto &fileName : entries) {
				if (count >= kMaxPluginFiles || !IsAllowedPluginDataKey(fileName)) {
					continue;
				}
				QFile f(settingsDir.filePath(fileName));
				if (!f.open(QIODevice::ReadOnly) || f.size() > kMaxEntryBytes) {
					continue;
				}
				const auto bytes = f.readAll();
				pluginDataObj.insert(fileName, QString::fromUtf8(bytes.toBase64()));
				pluginHashesObj.insert(u"plugin_data:"_q + fileName, Sha256Hex(bytes));
				++count;
			}
		}

		if (!pluginFilesObj.isEmpty()) {
			root.insert(u"plugin_files"_q, pluginFilesObj);
		}
		if (!pluginDataObj.isEmpty()) {
			root.insert(u"plugin_data"_q, pluginDataObj);
		}
		if (!pluginHashesObj.isEmpty()) {
			root.insert(u"plugin_hashes"_q, pluginHashesObj);
		}
	}

	return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

[[nodiscard]] bool DecodeBoundedBase64(
		const QJsonValue &val,
		const QString &hashKey,
		const QJsonObject &hashesObj,
		qint64 &totalRestored,
		QByteArray &out,
		bool requireHash = true) {
	if (!val.isString()) {
		return false;
	}
	const auto encoded = val.toString().toUtf8();
	if (encoded.isEmpty() || encoded.size() > ((kMaxEntryBytes * 4) / 3 + 4)) {
		return false;
	}
	const auto decoded = QByteArray::fromBase64(encoded);
	if (decoded.isEmpty() || decoded.size() > kMaxEntryBytes) {
		return false;
	}
	if (totalRestored + decoded.size() > kMaxTotalRestoreBytes) {
		return false;
	}
	if (requireHash || hashesObj.contains(hashKey)) {
		if (!hashesObj.contains(hashKey)) {
			return false;
		}
		const auto expected = hashesObj.value(hashKey).toString().trimmed().toLower();
		if (expected.size() != 64 || Sha256Hex(decoded).toLower() != expected) {
			return false;
		}
	}
	totalRestored += decoded.size();
	out = decoded;
	return true;
}

[[nodiscard]] bool IsAllowedCompanionKey(const QString &key) {
	if (CompanionFiles().contains(key)) {
		return true;
	}
	const auto slash = key.indexOf(QLatin1Char('/'));
	if (slash <= 0 || key.indexOf(QLatin1Char('/'), slash + 1) >= 0) {
		return false;
	}
	const auto dirName = key.left(slash);
	const auto fileName = key.mid(slash + 1);
	if (!CompanionDirs().contains(dirName)) {
		return false;
	}
	if (fileName.isEmpty()
		|| fileName.contains(QLatin1Char('\\'))
		|| fileName.contains(u".."_q)
		|| !fileName.endsWith(u".json"_q)) {
		return false;
	}
	return true;
}

[[nodiscard]] bool DeriveKey(
		const QString &password,
		const unsigned char *salt,
		unsigned char *outKey) {
	const auto utf8 = password.toUtf8();
	return PKCS5_PBKDF2_HMAC(
		utf8.constData(),
		utf8.size(),
		salt,
		kSaltLen,
		kPbkdf2Iters,
		EVP_sha256(),
		kKeyLen,
		outKey) == 1;
}

[[nodiscard]] bool IsEncryptedContainer(const QByteArray &data) {
	return data.size() > (4 + 1 + kSaltLen + kIvLen + kTagLen)
		&& std::memcmp(data.constData(), kMagic, 4) == 0;
}

} // namespace

QByteArray BuildBackupPayload() {
	return BuildBackupPayloadWithOptions(sIncludePluginsInExport);
}

QByteArray EncryptPayload(const QByteArray &plain, const QString &password) {
	if (password.isEmpty()) {
		return plain;
	}
	unsigned char salt[kSaltLen];
	unsigned char iv[kIvLen];
	unsigned char key[kKeyLen];
	unsigned char tag[kTagLen];
	if (RAND_bytes(salt, kSaltLen) != 1 || RAND_bytes(iv, kIvLen) != 1) {
		return {};
	}
	if (!DeriveKey(password, salt, key)) {
		return {};
	}

	EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
	if (!ctx) {
		return {};
	}
	QByteArray cipher(plain.size() + 16, Qt::Uninitialized);
	int len = 0;
	int totalLen = 0;
	auto ok = (EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1)
		&& (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, kIvLen, nullptr) == 1)
		&& (EVP_EncryptInit_ex(ctx, nullptr, nullptr, key, iv) == 1)
		&& (EVP_EncryptUpdate(
			ctx,
			reinterpret_cast<unsigned char*>(cipher.data()),
			&len,
			reinterpret_cast<const unsigned char*>(plain.constData()),
			plain.size()) == 1);
	totalLen = len;
	if (ok) {
		ok = (EVP_EncryptFinal_ex(
			ctx,
			reinterpret_cast<unsigned char*>(cipher.data()) + totalLen,
			&len) == 1);
		totalLen += len;
	}
	if (ok) {
		ok = (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, kTagLen, tag) == 1);
	}
	EVP_CIPHER_CTX_free(ctx);
	if (!ok) {
		return {};
	}
	cipher.truncate(totalLen);

	QByteArray out;
	out.reserve(4 + 1 + kSaltLen + kIvLen + kTagLen + cipher.size());
	out.append(kMagic, 4);
	out.append(char(kFormatVersion));
	out.append(reinterpret_cast<const char*>(salt), kSaltLen);
	out.append(reinterpret_cast<const char*>(iv), kIvLen);
	out.append(reinterpret_cast<const char*>(tag), kTagLen);
	out.append(cipher);
	return out;
}

QByteArray DecryptPayload(const QByteArray &encrypted, const QString &password, bool *okOut) {
	if (okOut) {
		*okOut = false;
	}
	if (!IsEncryptedContainer(encrypted)) {
		if (okOut) {
			*okOut = true;
		}
		return encrypted;
	}
	if (password.isEmpty()) {
		return {};
	}
	const auto *raw = reinterpret_cast<const unsigned char*>(encrypted.constData());
	const auto version = raw[4];
	if (version != kFormatVersion) {
		return {};
	}
	const auto *salt = raw + 5;
	const auto *iv = salt + kSaltLen;
	const auto *tag = iv + kIvLen;
	const auto *cipher = tag + kTagLen;
	const auto cipherLen = encrypted.size() - (5 + kSaltLen + kIvLen + kTagLen);
	if (cipherLen < 0) {
		return {};
	}

	unsigned char key[kKeyLen];
	if (!DeriveKey(password, salt, key)) {
		return {};
	}

	EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
	if (!ctx) {
		return {};
	}
	QByteArray plain(cipherLen + 16, Qt::Uninitialized);
	int len = 0;
	int totalLen = 0;
	auto ok = (EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1)
		&& (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, kIvLen, nullptr) == 1)
		&& (EVP_DecryptInit_ex(ctx, nullptr, nullptr, key, iv) == 1)
		&& (EVP_DecryptUpdate(
			ctx,
			reinterpret_cast<unsigned char*>(plain.data()),
			&len,
			cipher,
			cipherLen) == 1);
	totalLen = len;
	if (ok) {
		ok = (EVP_CIPHER_CTX_ctrl(
			ctx,
			EVP_CTRL_GCM_SET_TAG,
			kTagLen,
			const_cast<unsigned char*>(tag)) == 1);
	}
	if (ok) {
		ok = (EVP_DecryptFinal_ex(
			ctx,
			reinterpret_cast<unsigned char*>(plain.data()) + totalLen,
			&len) == 1);
		totalLen += len;
	}
	EVP_CIPHER_CTX_free(ctx);
	if (!ok) {
		return {};
	}
	plain.truncate(totalLen);
	if (okOut) {
		*okOut = true;
	}
	return plain;
}

BackupResult ExportToFile(const QString &filePath, const QString &password) {
	if (filePath.isEmpty()) {
		return { .ok = false, .error = u"Empty output path"_q };
	}
	const auto plain = BuildBackupPayload();
	const auto payload = password.isEmpty() ? plain : EncryptPayload(plain, password);
	if (payload.isEmpty()) {
		return { .ok = false, .error = u"Failed to encrypt backup payload"_q };
	}
	QDir().mkpath(QFileInfo(filePath).absolutePath());
	QFile f(filePath);
	if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		return { .ok = false, .error = u"Cannot open file for writing"_q };
	}
	f.write(payload);
	f.close();
	return { .ok = true };
}

BackupResult ImportFromFile(const QString &filePath, const QString &password) {
	QFile f(filePath);
	if (!f.open(QIODevice::ReadOnly)) {
		return { .ok = false, .error = u"Cannot open backup file"_q };
	}
	constexpr qint64 kMaxContainerBytes = 256LL * 1024 * 1024;
	if (f.size() <= 0 || f.size() > kMaxContainerBytes) {
		return { .ok = false, .error = u"Backup file is empty or exceeds size limit"_q };
	}
	const auto raw = f.readAll();
	auto decryptedOk = false;
	const auto plain = DecryptPayload(raw, password, &decryptedOk);
	if (!decryptedOk || plain.isEmpty()) {
		return { .ok = false, .error = u"Invalid password or corrupted encrypted backup"_q };
	}
	const auto doc = QJsonDocument::fromJson(plain);
	if (!doc.isObject()) {
		return { .ok = false, .error = u"Invalid JSON backup format"_q };
	}
	const auto root = doc.object();
	BackupResult res;
	res.ok = true;
	qint64 totalRestored = 0;

	if (root.value(u"exd_config"_q).isObject()) {
		auto cfgObj = root.value(u"exd_config"_q).toObject();
		StripTrustEscalationKeys(cfgObj);
		const auto cfgBytes = QJsonDocument(cfgObj).toJson(QJsonDocument::Compact);
		Exd::Config::Instance().importJson(cfgBytes);
		Exd::Config::Instance().saveNow();
		res.restoredKeys = int(cfgObj.size());
	} else {
		// Fallback: raw exd.json object
		auto cfgObj = root;
		StripTrustEscalationKeys(cfgObj);
		const auto cfgBytes = QJsonDocument(cfgObj).toJson(QJsonDocument::Compact);
		if (Exd::Config::Instance().importJson(cfgBytes)) {
			Exd::Config::Instance().saveNow();
			res.restoredKeys = int(cfgObj.size());
		}
	}

	const auto hashesObj = root.value(u"plugin_hashes"_q).toObject();

	if (root.value(u"files"_q).isObject()) {
		const auto filesObj = root.value(u"files"_q).toObject();
		const auto baseDir = AppDataDir();
		QDir().mkpath(baseDir);
		for (auto it = filesObj.constBegin(); it != filesObj.constEnd(); ++it) {
			if (!IsAllowedCompanionKey(it.key())) {
				continue;
			}
			QByteArray decoded;
			if (!DecodeBoundedBase64(it.value(), QString(), QJsonObject(), totalRestored, decoded, false)) {
				continue;
			}
			const auto outPath = baseDir + u"/"_q + it.key();
			QDir().mkpath(QFileInfo(outPath).absolutePath());
			if (IsSafeDestinationPath(baseDir, outPath) && WriteFileAtomic(outPath, decoded)) {
				++res.restoredFiles;
			}
		}
	}

	const auto pluginsBase = PluginsBaseDir();
	if (root.value(u"plugin_files"_q).isObject()) {
		const auto pluginFilesObj = root.value(u"plugin_files"_q).toObject();
		const auto pluginsDir = pluginsBase + u"plugins"_q;
		QDir().mkpath(pluginsDir);
		for (auto it = pluginFilesObj.constBegin(); it != pluginFilesObj.constEnd(); ++it) {
			if (!IsAllowedPluginFileName(it.key())) {
				continue;
			}
			QByteArray decoded;
			if (!DecodeBoundedBase64(
					it.value(),
					u"plugin_files:"_q + it.key(),
					hashesObj,
					totalRestored,
					decoded)) {
				continue;
			}
			const auto outPath = pluginsDir + QLatin1Char('/') + it.key();
			if (IsSafeDestinationPath(pluginsDir, outPath) && WriteFileAtomic(outPath, decoded)) {
				++res.restoredFiles;
			}
		}
	}

	if (root.value(u"plugin_data"_q).isObject()) {
		const auto pluginDataObj = root.value(u"plugin_data"_q).toObject();
		const auto dataRoot = pluginsBase + u"plugins/.data"_q;
		const auto settingsRoot = pluginsBase + u"settings"_q;
		QDir().mkpath(dataRoot);
		QDir().mkpath(settingsRoot);
		for (auto it = pluginDataObj.constBegin(); it != pluginDataObj.constEnd(); ++it) {
			if (!IsAllowedPluginDataKey(it.key())) {
				continue;
			}
			QByteArray decoded;
			if (!DecodeBoundedBase64(
					it.value(),
					u"plugin_data:"_q + it.key(),
					hashesObj,
					totalRestored,
					decoded)) {
				continue;
			}
			const auto docCheck = QJsonDocument::fromJson(decoded);
			if (docCheck.isNull()) {
				continue;
			}
			const auto isSubData = it.key().contains(QLatin1Char('/'));
			const auto targetRoot = isSubData ? dataRoot : settingsRoot;
			const auto outPath = targetRoot + QLatin1Char('/') + it.key();
			QDir().mkpath(QFileInfo(outPath).absolutePath());
			if (IsSafeDestinationPath(targetRoot, outPath) && WriteFileAtomic(outPath, decoded)) {
				++res.restoredFiles;
			}
		}
	}

	return res;
}

BackupResult ImportExteraBackup(const QString &filePath) {
	QFile f(filePath);
	if (!f.open(QIODevice::ReadOnly)) {
		return { .ok = false, .error = u"Cannot open external JSON backup file"_q };
	}
	const auto doc = QJsonDocument::fromJson(f.readAll());
	if (!doc.isObject()) {
		return { .ok = false, .error = u"Expected valid JSON backup file"_q };
	}
	const auto root = doc.object();
	auto &cfg = Exd::Config::Instance();
	int imported = 0;

	const QHash<QString, QString> boolMap = {
		{ u"hideStories"_q, u"hide_stories"_q },
		{ u"disableStories"_q, u"hide_stories"_q },
		{ u"hidePhoneNumber"_q, u"hide_phone"_q },
		{ u"stripTracking"_q, u"strip_tracking_on_open"_q },
		{ u"inlineMathResult"_q, u"inline_math_enabled"_q },
		{ u"inlineMathCalculator"_q, u"inline_math_calculator"_q },
		{ u"inlineMathUnits"_q, u"inline_math_units"_q },
		{ u"inlineMathCurrency"_q, u"inline_math_currency"_q },
		{ u"inlineMathTimeZones"_q, u"inline_math_timezones"_q },
		{ u"inlineMathDegrees"_q, u"inline_math_degrees"_q },
		{ u"inlineMathGrouping"_q, u"inline_math_grouping"_q },
	};

	auto scanObject = [&](const QJsonObject &obj) {
		for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
			if (const auto mapped = boolMap.constFind(it.key()); mapped != boolMap.constEnd()) {
				if (it.value().isBool()) {
					cfg.setBool(mapped.value(), it.value().toBool());
					++imported;
				}
			}
		}
	};

	scanObject(root);
	for (const auto &nestedKey : { u"exteraconfig"_q, u"chats_config"_q, u"settings"_q }) {
		if (root.value(nestedKey).isObject()) {
			scanObject(root.value(nestedKey).toObject());
		}
	}
	cfg.saveNow();
	return { .ok = true, .restoredKeys = imported };
}

BackupResult ImportAyuDatabase(const QString &filePath) {
	QFile src(filePath);
	if (!src.open(QIODevice::ReadOnly)) {
		return { .ok = false, .error = u"Cannot open local history database file"_q };
	}
	const auto header = src.read(16);
	src.close();
	if (header.size() < 16 || std::memcmp(header.constData(), "SQLite format 3\0", 16) != 0) {
		return { .ok = false, .error = u"Selected file is not a valid SQLite database"_q };
	}

	const auto targetDir = AppDataDir() + u"/tdata"_q;
	QDir().mkpath(targetDir);
	const auto targetPath = targetDir + u"/ayudata.db"_q;
	const auto backupPath = targetDir + u"/ayudata.db.bak"_q;

	if (QFile::exists(targetPath)) {
		QFile::remove(backupPath);
		QFile::copy(targetPath, backupPath);
		QFile::remove(targetPath);
	}
	if (!QFile::copy(filePath, targetPath)) {
		if (QFile::exists(backupPath)) {
			QFile::copy(backupPath, targetPath);
		}
		return { .ok = false, .error = u"Failed to copy local history database into tdata"_q };
	}
	return { .ok = true, .restoredFiles = 1 };
}

void ShowBackupBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"\u0411\u044D\u043A\u0430\u043F \u0438 \u043C\u0438\u0433\u0440\u0430\u0446\u0438\u044F"_q
			: u"Backup & Migration"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		const auto weakController = base::make_weak(controller);

		content->add(
			object_ptr<Ui::FlatLabel>(
				content,
				rpl::single(isRu
					? u"\u042D\u043A\u0441\u043F\u043E\u0440\u0442 \u0438 \u0432\u043E\u0441\u0441\u0442\u0430\u043D\u043E\u0432\u043B\u0435\u043D\u0438\u0435 \u043D\u0430\u0441\u0442\u0440\u043E\u0435\u043A \u0432 \u043A\u043E\u043D\u0442\u0435\u0439\u043D\u0435\u0440\u0435 AES-256-GCM, \u0430 \u0442\u0430\u043A\u0436\u0435 \u043C\u0438\u0433\u0440\u0430\u0446\u0438\u044F \u0432\u043D\u0435\u0448\u043D\u0438\u0445 \u0434\u0430\u043D\u043D\u044B\u0445."_q
					: u"Export and restore settings in an optional AES-256-GCM container, or migrate external backups."_q),
				st::boxDividerLabel),
			style::margins(
				style::ConvertScale(18),
				style::ConvertScale(2),
				style::ConvertScale(18),
				style::ConvertScale(6)));

		Exd::Md3::AddSectionLabel(
			content,
			isRu
				? u"\u0428\u0438\u0444\u0440\u043E\u0432\u0430\u043D\u0438\u0435 (\u043D\u0435\u043E\u0431\u044F\u0437\u0430\u0442\u0435\u043B\u044C\u043D\u043E)"_q
				: u"Encryption (Optional)"_q);
		const auto passCard = Exd::Md3::AddCard(content, 8);
		const auto passField = passCard->add(
			object_ptr<Ui::InputField>(
				passCard,
				st::defaultInputField,
				rpl::single(isRu
					? u"\u041F\u0430\u0440\u043E\u043B\u044C \u0448\u0438\u0444\u0440\u043E\u0432\u0430\u043D\u0438\u044F AES-256 (\u043D\u0435\u043E\u0431\u044F\u0437\u0430\u0442\u0435\u043B\u044C\u043D\u043E)"_q
					: u"AES-256 encryption password (optional)"_q)),
			style::margins(
				style::ConvertScale(16),
				style::ConvertScale(4),
				style::ConvertScale(16),
				style::ConvertScale(8)));

		Exd::Md3::AddSectionLabel(
			content,
			isRu
				? u"\u0420\u0435\u0437\u0435\u0440\u0432\u043D\u0430\u044F \u043A\u043E\u043F\u0438\u044F MoltenGram"_q
				: u"MoltenGram Backup"_q);
		const auto backupCard = Exd::Md3::AddCard(content);
		Exd::Md3::AddCardToggle(
			backupCard,
			isRu
				? u"\u0412\u043A\u043B\u044E\u0447\u0438\u0442\u044C \u043F\u043B\u0430\u0433\u0438\u043D\u044B \u0438 \u0438\u0445 \u0434\u0430\u043D\u043D\u044B\u0435"_q
				: u"Include plugins and plugin data"_q,
			sIncludePluginsInExport,
			[](bool checked) {
				sIncludePluginsInExport = checked;
			});
		Exd::Md3::AddCardRow(
			backupCard,
			isRu ? u"\u0421\u043E\u0437\u0434\u0430\u0442\u044C \u0431\u044D\u043A\u0430\u043F \u043D\u0430\u0441\u0442\u0440\u043E\u0435\u043A"_q : u"Export MoltenGram Backup"_q,
			isRu ? u"\u0421\u043E\u0445\u0440\u0430\u043D\u0438\u0442\u044C \u043A\u043E\u043D\u0444\u0438\u0433, \u0437\u0430\u043A\u043B\u0430\u0434\u043A\u0438, \u0444\u0438\u043B\u044C\u0442\u0440\u044B, \u043F\u0438\u043B\u044E\u043B\u0438 \u0438 \u043F\u043B\u0435\u0439\u043B\u0438\u0441\u0442\u044B"_q : u"Save config, bookmarks, filters, custom pills and playlists"_q,
			[=] {
				const auto pass = passField->getLastText();
				const auto defaultName = pass.isEmpty()
					? u"molten_backup.json"_q
					: u"molten_backup.mltn"_q;
				const auto path = QFileDialog::getSaveFileName(
					nullptr,
					isRu ? u"\u0421\u043E\u0445\u0440\u0430\u043D\u0438\u0442\u044C \u0431\u044D\u043A\u0430\u043F"_q : u"Save Backup"_q,
					defaultName,
					u"MoltenBackup (*.mltn *.molten *.json)"_q);
				if (path.isEmpty()) {
					return;
				}
				const auto res = ExportToFile(path, pass);
				if (const auto c = weakController.get()) {
					c->showToast(res.ok
						? (isRu ? u"\u0411\u044D\u043A\u0430\u043F \u0441\u043E\u0445\u0440\u0430\u043D\u0451\u043D"_q : u"Backup exported"_q)
						: res.error);
				}
			},
			isRu ? u"\u042D\u043A\u0441\u043F\u043E\u0440\u0442"_q : u"Export"_q);

		Exd::Md3::AddCardRow(
			backupCard,
			isRu ? u"\u0412\u043E\u0441\u0441\u0442\u0430\u043D\u043E\u0432\u0438\u0442\u044C \u0438\u0437 \u0431\u044D\u043A\u0430\u043F\u0430"_q : u"Restore MoltenGram Backup"_q,
			isRu ? u"\u0424\u0430\u0439\u043B\u044B .mltn / .molten (\u0448\u0438\u0444\u0440\u043E\u0432\u0430\u043D\u043D\u044B\u0435) \u0438 .json"_q : u"Supports encrypted .mltn / .molten and plain .json"_q,
			[=] {
				const auto path = QFileDialog::getOpenFileName(
					nullptr,
					isRu ? u"\u0412\u044B\u0431\u0440\u0430\u0442\u044C \u0431\u044D\u043A\u0430\u043F"_q : u"Select Backup"_q,
					QString(),
					u"MoltenBackup (*.mltn *.molten *.json)"_q);
				if (path.isEmpty()) {
					return;
				}
				const auto res = ImportFromFile(path, passField->getLastText());
				if (const auto c = weakController.get()) {
					c->showToast(res.ok
						? ((isRu ? u"\u0412\u043E\u0441\u0441\u0442\u0430\u043D\u043E\u0432\u043B\u0435\u043D\u043E \u043A\u043B\u044E\u0447\u0435\u0439: "_q : u"Restored keys: "_q)
							+ QString::number(res.restoredKeys))
						: res.error);
				}
			},
			isRu ? u"\u0418\u043C\u043F\u043E\u0440\u0442"_q : u"Restore"_q);

		Exd::Md3::AddSectionLabel(content, isRu ? u"\u041C\u0438\u0433\u0440\u0430\u0446\u0438\u044F"_q : u"Migration"_q);
		const auto migCard = Exd::Md3::AddCard(content);
		Exd::Md3::AddCardRow(
			migCard,
			isRu ? u"\u0418\u043C\u043F\u043E\u0440\u0442 \u0432\u043D\u0435\u0448\u043D\u0435\u0433\u043E JSON-\u0431\u044D\u043A\u0430\u043F\u0430"_q : u"Import External JSON Backup"_q,
			isRu ? u"\u041F\u0435\u0440\u0435\u043D\u043E\u0441 \u0441\u043E\u0432\u043F\u0430\u0434\u0430\u044E\u0449\u0438\u0445 \u043F\u0430\u0440\u0430\u043C\u0435\u0442\u0440\u043E\u0432 \u0438\u0437 \u0441\u043E\u0432\u043C\u0435\u0441\u0442\u0438\u043C\u043E\u0433\u043E JSON"_q : u"Map matching settings from a compatible JSON backup"_q,
			[=] {
				const auto path = QFileDialog::getOpenFileName(
					nullptr,
					isRu ? u"\u0412\u043D\u0435\u0448\u043D\u0438\u0439 JSON-\u0431\u044D\u043A\u0430\u043F"_q : u"External JSON Backup"_q,
					QString(),
					u"JSON (*.json)"_q);
				if (path.isEmpty()) {
					return;
				}
				const auto res = ImportExteraBackup(path);
				if (const auto c = weakController.get()) {
					c->showToast(res.ok
						? ((isRu ? u"\u041F\u0435\u0440\u0435\u043D\u0435\u0441\u0435\u043D\u043E \u043D\u0430\u0441\u0442\u0440\u043E\u0435\u043A: "_q : u"Migrated settings: "_q)
							+ QString::number(res.restoredKeys))
						: res.error);
				}
			},
			u".json"_q);

		Exd::Md3::AddCardRow(
			migCard,
			isRu ? u"\u0418\u043C\u043F\u043E\u0440\u0442 \u0431\u0430\u0437\u044B \u0438\u0441\u0442\u043E\u0440\u0438\u0438"_q : u"Import Local History DB"_q,
			isRu ? u"\u0421\u043E\u0437\u0434\u0430\u0451\u0442 \u0440\u0435\u0437\u0435\u0440\u0432\u043D\u0443\u044E \u043A\u043E\u043F\u0438\u044E (.bak) \u0438 \u0437\u0430\u043C\u0435\u043D\u044F\u0435\u0442 \u043B\u043E\u043A\u0430\u043B\u044C\u043D\u0443\u044E \u0431\u0430\u0437\u0443 SQLite"_q : u"Backs up current DB (.bak) and replaces it with the selected SQLite file"_q,
			[=] {
				const auto path = QFileDialog::getOpenFileName(
					nullptr,
					isRu ? u"\u0411\u0430\u0437\u0430 \u0438\u0441\u0442\u043E\u0440\u0438\u0438 SQLite"_q : u"Local History Database"_q,
					QString(),
					u"SQLite Database (*.db *.sqlite)"_q);
				if (path.isEmpty()) {
					return;
				}
				const auto res = ImportAyuDatabase(path);
				if (const auto c = weakController.get()) {
					c->showToast(res.ok
						? (isRu
							? u"\u0411\u0430\u0437\u0430 \u0438\u0441\u0442\u043E\u0440\u0438\u0438 \u0438\u043C\u043F\u043E\u0440\u0442\u0438\u0440\u043E\u0432\u0430\u043D\u0430. \u041F\u0435\u0440\u0435\u0437\u0430\u043F\u0443\u0441\u0442\u0438\u0442\u0435 \u043A\u043B\u0438\u0435\u043D\u0442."_q
							: u"Local history database imported. Restart client to apply."_q)
						: res.error);
				}
			},
			u".db"_q);

		Ui::AddSkip(content, style::ConvertScale(8));
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace Exd::MoltenBackup
