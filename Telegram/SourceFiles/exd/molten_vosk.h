/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"

#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <vector>

namespace Ui {
class VerticalLayout;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Exd::Vosk {

struct ModelInfo {
	QString id;
	QString title;
	QString language;
	QString downloadUrl;
	bool installed = false;
};

[[nodiscard]] bool Enabled();
[[nodiscard]] bool IsLibraryAvailable();
[[nodiscard]] QString ActiveModelId();
void SetActiveModelId(const QString &modelId);
[[nodiscard]] std::vector<ModelInfo> AvailableModels();

[[nodiscard]] bool CanTranscribeOffline();
[[nodiscard]] QString TranscribePcm16k(const QByteArray &pcm16Mono, QString *errorOut = nullptr);
void TranscribeAudioBytes(
	const QByteArray &data,
	Fn<void(QString text, bool ok)> done);
void SetupSettingsInline(
	not_null<Ui::VerticalLayout*> container,
	not_null<Window::SessionController*> controller);
void ShowSettingsBox(not_null<Window::SessionController*> controller);

} // namespace Exd::Vosk
