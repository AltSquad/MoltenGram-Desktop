/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop and exteraGram.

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

namespace Exd::UiTweaks {

struct SettingIndexEntry {
	QString id;
	QString titleEn;
	QString titleRu;
	QString tags;
	bool isNew = false;
};

[[nodiscard]] std::vector<SettingIndexEntry> SettingsIndex();
[[nodiscard]] bool LiquidGlassEnabled();
[[nodiscard]] QString CustomFontFamily();

void ShowHideElementsBox(not_null<Window::SessionController*> controller);
void ShowMenusButtonsBox(not_null<Window::SessionController*> controller);
void ShowFontAndGlassBox(not_null<Window::SessionController*> controller);
void ShowWhatsNewBox(not_null<Window::SessionController*> controller);
void ShowSettingsSearchBox(not_null<Window::SessionController*> controller);

} // namespace Exd::UiTweaks
