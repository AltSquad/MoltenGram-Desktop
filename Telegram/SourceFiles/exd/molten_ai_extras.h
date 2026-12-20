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

namespace Ui {
class VerticalLayout;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Exd::AiExtras {

struct ProviderPreset {
	QString id;
	QString title;
	QString baseUrl;
	QString defaultModel;
	bool requiresKey = true;
};

struct FilteredResponse {
	QString reasoning;
	QString answer;
};

[[nodiscard]] std::vector<ProviderPreset> ProviderPresets();
[[nodiscard]] FilteredResponse FilterReasoning(const QString &raw);
[[nodiscard]] bool FilterReasoningEnabled();

void ApplyProviderPreset(const ProviderPreset &preset);
void RunQuickAction(
	not_null<Window::SessionController*> controller,
	const QString &instruction,
	const QString &inputText);

void SetupCatalogInline(
	not_null<Ui::VerticalLayout*> container,
	not_null<Window::SessionController*> controller);
void ShowAiCatalogBox(not_null<Window::SessionController*> controller);

} // namespace Exd::AiExtras
