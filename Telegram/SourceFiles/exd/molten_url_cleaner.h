#pragma once

#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtGui/QColor>

#include <memory>
#include <optional>
#include <vector>

namespace Ui {
class Show;
} // namespace Ui

struct TextWithEntities;

namespace Exd::UrlCleaner {

struct CustomRule {
	QString raw;
	QString domain; // empty = global
	QString param;  // exact name, prefix (without '*'), or regex body (without '/.../')
	bool isRegex = false;
	bool isPrefix = false;
};

[[nodiscard]] bool Enabled();
[[nodiscard]] QString Clean(const QString &url);
[[nodiscard]] QString CleanUrl(const QString &url);
[[nodiscard]] QString CleanIfEnabled(const QString &url);
[[nodiscard]] QString CleanTextUrls(const QString &text);

// Custom $removeparam tracking rules (stored in "url_cleaner_custom_rules").
[[nodiscard]] QString CustomRulesKey();
[[nodiscard]] QStringList CustomRulesRaw();
[[nodiscard]] std::optional<CustomRule> ParseRule(const QString &rule);
[[nodiscard]] std::vector<CustomRule> ParseCustomRules();
[[nodiscard]] bool ValidateCustomRule(const QString &rule);
bool AddCustomRule(const QString &rule);
bool RemoveCustomRule(int index);
void ClearCustomRules();

} // namespace Exd::UrlCleaner

namespace Exd::ColoredText {

[[nodiscard]] bool Enabled();
[[nodiscard]] bool IsColorUrl(const QString &url);
[[nodiscard]] std::optional<QColor> ParseColor(const QString &url);
[[nodiscard]] int ParseLength(const QString &url);
[[nodiscard]] QString BuildColorUrl(const QColor &color, int length = 0);
[[nodiscard]] TextWithEntities WrapColored(
	const QString &text,
	const QColor &color);
void HandleColorUrlClick(
	const QString &url,
	std::shared_ptr<Ui::Show> show);

} // namespace Exd::ColoredText
