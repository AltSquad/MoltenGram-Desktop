/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop and exteraGram.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"

#include <QtCore/QByteArray>
#include <QtCore/QString>

namespace Window {
class SessionController;
} // namespace Window

namespace Exd::MoltenBackup {

struct BackupResult {
	bool ok = false;
	QString error;
	int restoredKeys = 0;
	int restoredFiles = 0;
};

[[nodiscard]] QByteArray BuildBackupPayload();
[[nodiscard]] QByteArray EncryptPayload(const QByteArray &plain, const QString &password);
[[nodiscard]] QByteArray DecryptPayload(const QByteArray &encrypted, const QString &password, bool *ok = nullptr);

[[nodiscard]] BackupResult ExportToFile(const QString &filePath, const QString &password = QString());
[[nodiscard]] BackupResult ImportFromFile(const QString &filePath, const QString &password = QString());
[[nodiscard]] BackupResult ImportExteraBackup(const QString &filePath);
[[nodiscard]] BackupResult ImportAyuDatabase(const QString &filePath);

void ShowBackupBox(not_null<Window::SessionController*> controller);

} // namespace Exd::MoltenBackup
