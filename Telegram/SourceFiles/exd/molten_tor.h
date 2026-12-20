/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"

#include <QtCore/QString>
#include <vector>

namespace Window {
class SessionController;
} // namespace Window

namespace Exd::Tor {

enum class BridgeType : int {
	None = 0,
	Obfs4 = 1,
	Snowflake = 2,
	Meek = 3,
	Custom = 4,
};

struct Status {
	bool running = false;
	int bootstrapPercent = 0;
	int socksPort = 9055;
	QString lastMessage;
	QString binaryPath;
	bool binaryFound = false;
	bool portListening = false;
	QString torrcPath;
	QString exitCountry;
	int bridgeType = 0;
};

[[nodiscard]] bool Enabled();
void SetEnabled(bool enabled);

[[nodiscard]] bool AutoStart();
void SetAutoStart(bool enabled);

[[nodiscard]] int SocksPort();
void SetSocksPort(int port);

[[nodiscard]] QString BinaryPath();
void SetBinaryPath(const QString &path);

[[nodiscard]] QString ExitCountry();
void SetExitCountry(const QString &code);

[[nodiscard]] int SelectedBridgeType();
void SetSelectedBridgeType(int type);

[[nodiscard]] QString CustomBridges();
void SetCustomBridges(const QString &lines);

[[nodiscard]] std::vector<QString> ExitCountryCodes();
[[nodiscard]] QString ExitCountryDisplayName(const QString &code, bool isRu = false);
[[nodiscard]] QString BridgeTypeDisplayName(int type, bool isRu = false);

[[nodiscard]] QString ResolveBinaryPath();
[[nodiscard]] bool CheckBinaryAvailable(const QString &path);
[[nodiscard]] bool CheckPortListening(int port);
[[nodiscard]] QString TorrcFilePath();
[[nodiscard]] QString BuildTorrcContent();
bool WriteTorrcFile();

[[nodiscard]] Status CurrentStatus();
bool Start();
void Stop();
void Restart();

void ShowSettingsBox(not_null<Window::SessionController*> controller);

} // namespace Exd::Tor
