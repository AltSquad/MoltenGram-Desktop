/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop and exteraGram.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"

#include <QtCore/QString>

namespace Window {
class SessionController;
} // namespace Window

namespace Exd::Tor {

struct Status {
	bool running = false;
	int bootstrapPercent = 0;
	int socksPort = 9055;
	QString lastMessage;
};

[[nodiscard]] bool Enabled();
[[nodiscard]] Status CurrentStatus();
bool Start();
void Stop();
void Restart();

void ShowSettingsBox(not_null<Window::SessionController*> controller);

} // namespace Exd::Tor
