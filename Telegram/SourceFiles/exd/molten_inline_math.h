/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"

#include <QtCore/QString>
#include <optional>

namespace Ui {
class InputField;
class VerticalLayout;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Exd::InlineMath {

enum class MeasureSystem : int {
	Auto = 0,
	Metric = 1,
	Imperial = 2,
};

struct Suggestion {
	int exprStart = 0;
	int insertAt = 0;
	QString value;
	QString insertText;
};

[[nodiscard]] bool Enabled();
[[nodiscard]] std::optional<Suggestion> EvaluateAt(
	const QString &text,
	int cursorPosition,
	Fn<void()> onRatesUpdated = nullptr,
	bool ignoreSwitches = false);

void AttachToField(not_null<Ui::InputField*> field);
void SetupSettingsInline(
	not_null<Ui::VerticalLayout*> container,
	not_null<Window::SessionController*> controller);
void ShowSettingsBox(not_null<Window::SessionController*> controller);

} // namespace Exd::InlineMath
