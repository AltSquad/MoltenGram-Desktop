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

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QHash>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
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

[[nodiscard]] bool IsRuLocale() {
	return Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
}

[[nodiscard]] QString AppDataDir() {
	return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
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
		if (f.open(QIODevice::ReadOnly)) {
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
			if (f.open(QIODevice::ReadOnly)) {
				filesObj.insert(
					dirName + u"/"_q + fileName,
					QString::fromUtf8(f.readAll().toBase64()));
			}
		}
	}
	root.insert(u"files"_q, filesObj);
	return QJsonDocument(root).toJson(QJsonDocument::Compact);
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

	if (root.value(u"exd_config"_q).isObject()) {
		const auto cfgObj = root.value(u"exd_config"_q).toObject();
		const auto cfgBytes = QJsonDocument(cfgObj).toJson(QJsonDocument::Compact);
		Exd::Config::Instance().importJson(cfgBytes);
		Exd::Config::Instance().saveNow();
		res.restoredKeys = int(cfgObj.size());
	} else {
		// Fallback: raw exd.json object
		if (Exd::Config::Instance().importJson(plain)) {
			Exd::Config::Instance().saveNow();
			res.restoredKeys = int(root.size());
		}
	}

	if (root.value(u"files"_q).isObject()) {
		const auto filesObj = root.value(u"files"_q).toObject();
		const auto baseDir = AppDataDir();
		QDir().mkpath(baseDir);
		for (auto it = filesObj.constBegin(); it != filesObj.constEnd(); ++it) {
			if (!IsAllowedCompanionKey(it.key())) {
				continue;
			}
			const auto decoded = QByteArray::fromBase64(it.value().toString().toUtf8());
			if (!decoded.isEmpty()) {
				const auto outPath = baseDir + u"/"_q + it.key();
				QDir().mkpath(QFileInfo(outPath).absolutePath());
				QFile out(outPath);
				if (out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
					out.write(decoded);
					++res.restoredFiles;
				}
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
		Exd::Md3::AddCardRow(
			backupCard,
			isRu ? u"\u0421\u043E\u0437\u0434\u0430\u0442\u044C \u0431\u044D\u043A\u0430\u043F \u043D\u0430\u0441\u0442\u0440\u043E\u0435\u043A"_q : u"Export MoltenGram Backup"_q,
			isRu ? u"\u0421\u043E\u0445\u0440\u0430\u043D\u0438\u0442\u044C \u043A\u043E\u043D\u0444\u0438\u0433, \u0437\u0430\u043A\u043B\u0430\u0434\u043A\u0438, \u0444\u0438\u043B\u044C\u0442\u0440\u044B, \u043F\u0438\u043B\u044E\u043B\u0438 \u0438 \u043F\u043B\u0435\u0439\u043B\u0438\u0441\u0442\u044B"_q : u"Save config, bookmarks, filters, custom pills and playlists"_q,
			[=] {
				const auto pass = passField->getLastText();
				const auto defaultName = pass.isEmpty()
					? u"molten_backup.json"_q
					: u"molten_backup.molten"_q;
				const auto path = QFileDialog::getSaveFileName(
					nullptr,
					isRu ? u"\u0421\u043E\u0445\u0440\u0430\u043D\u0438\u0442\u044C \u0431\u044D\u043A\u0430\u043F"_q : u"Save Backup"_q,
					defaultName,
					u"MoltenBackup (*.molten *.json)"_q);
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
			isRu ? u"\u0424\u0430\u0439\u043B\u044B .molten (\u0448\u0438\u0444\u0440\u043E\u0432\u0430\u043D\u043D\u044B\u0435) \u0438 .json"_q : u"Supports encrypted .molten and plain .json"_q,
			[=] {
				const auto path = QFileDialog::getOpenFileName(
					nullptr,
					isRu ? u"\u0412\u044B\u0431\u0440\u0430\u0442\u044C \u0431\u044D\u043A\u0430\u043F"_q : u"Select Backup"_q,
					QString(),
					u"MoltenBackup (*.molten *.json)"_q);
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
