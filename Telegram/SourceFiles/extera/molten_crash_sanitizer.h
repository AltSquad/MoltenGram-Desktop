/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop and exteraGram.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QString>

namespace Extera::CrashSanitizer {

inline constexpr auto kBotUsername = "moltengrambot";
inline constexpr auto kMaxBotUrlLength = 1500;

[[nodiscard]] QString Sanitize(const QString &raw);
[[nodiscard]] QString BuildMetadataHeader();
[[nodiscard]] QString BuildBotUrl(const QString &sanitizedReport);
[[nodiscard]] QString BuildBotWebUrl(const QString &sanitizedReport);

} // namespace Extera::CrashSanitizer
