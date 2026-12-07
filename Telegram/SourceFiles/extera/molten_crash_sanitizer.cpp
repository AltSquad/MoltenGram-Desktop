/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop and exteraGram.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "extera/molten_crash_sanitizer.h"

#include "core/version.h"
#include "extera/extera_config.h"
#include "settings.h"

#include <QtCore/QDir>
#include <QtCore/QRegularExpression>
#include <QtCore/QSysInfo>
#include <QtCore/QUrl>

namespace Extera::CrashSanitizer {
namespace {

[[nodiscard]] QString BuildEncodedBotUrl(
		const QString &baseUrl,
		const QString &textParamPrefix,
		const QString &rawReport) {
	const auto clean = Sanitize(rawReport).trimmed();
	if (clean.isEmpty()) {
		return baseUrl;
	}
	const auto fullEncoded = QString::fromLatin1(
		QUrl::toPercentEncoding(clean));
	if (textParamPrefix.size() + fullEncoded.size() <= kMaxBotUrlLength) {
		return textParamPrefix + fullEncoded;
	}
	const auto suffix = u"\n... [truncated; paste full sanitized report from clipboard]"_q;
	const auto budget = kMaxBotUrlLength - textParamPrefix.size();
	const auto suffixEncoded = QString::fromLatin1(
		QUrl::toPercentEncoding(suffix));
	if (budget <= suffixEncoded.size()) {
		return baseUrl;
	}
	auto lo = decltype(clean.size())(0);
	auto hi = clean.size();
	while (lo < hi) {
		auto mid = lo + (hi - lo + 1) / 2;
		if (mid > 0 && clean.at(mid - 1).isHighSurrogate()) {
			--mid;
		}
		if (mid <= lo) {
			break;
		}
		const auto candidate = QUrl::toPercentEncoding(clean.left(mid) + suffix);
		if (candidate.size() <= budget) {
			lo = mid;
		} else {
			hi = mid - 1;
		}
	}
	while (lo > 0 && clean.at(lo - 1).isHighSurrogate()) {
		--lo;
	}
	const auto truncated = clean.left(lo).trimmed() + suffix;
	const auto encoded = QString::fromLatin1(QUrl::toPercentEncoding(truncated));
	if (textParamPrefix.size() + encoded.size() > kMaxBotUrlLength) {
		return baseUrl;
	}
	return textParamPrefix + encoded;
}

} // namespace

QString Sanitize(const QString &raw) {
	if (raw.isEmpty()) {
		return raw;
	}
	using Opt = QRegularExpression::PatternOption;
	static const auto kTelegramBotToken = QRegularExpression(
		uR"re(\b\d{8,11}:[A-Za-z0-9_-]{30,50}\b)re"_q);
	static const auto kAuthHeader = QRegularExpression(
		uR"re((authorization[ \t]*[:=][ \t]*(?:bearer|basic|token)[ \t]+)(?!\[REDACTED_)[^\s,;"'\]}]+)re"_q,
		Opt::CaseInsensitiveOption);
	static const auto kBearerToken = QRegularExpression(
		uR"re(\b(bearer[ \t]+)(?!\[REDACTED_)[A-Za-z0-9._~+/=-]{16,})re"_q,
		Opt::CaseInsensitiveOption);
	static const auto kJwtToken = QRegularExpression(
		uR"re(\beyJ[A-Za-z0-9_-]{10,}\.[A-Za-z0-9_-]{10,}\.[A-Za-z0-9_-]{10,}\b)re"_q);
	static const auto kKnownApiKey = QRegularExpression(
		uR"re(\b(?:sk-[A-Za-z0-9_-]{20,}|AIza[0-9A-Za-z_-]{35}|gh[pousr]_[A-Za-z0-9]{30,}|xox[baprs]-[A-Za-z0-9-]{20,})\b)re"_q);
	static const auto kLabeledApiSecret = QRegularExpression(
		uR"re(((?<![A-Za-z])(?:api[_-]?key|access[_-]?token|refresh[_-]?token|secret[_-]?key|client[_-]?secret|bot[_-]?token|x-api-key|token|secret)[ \t]*[:=][ \t]*["']?)(?!\[REDACTED_)[^\s,;"'&}\]]+)re"_q,
		Opt::CaseInsensitiveOption);
	static const auto kAuthSessionSecret = QRegularExpression(
		uR"re(((?<![A-Za-z])(?:auth_?key(?:_id)?|session(?:_?id|_?key|_?secret|_?string)?|mtproto_?key|dc_?auth_?key|server_?salt|passcode|password|passwd|cookie)[ \t]*[:=][ \t]*["']?)(?!\[REDACTED_)[^\s,;"'&}\]]+)re"_q,
		Opt::CaseInsensitiveOption);
	static const auto kLongHexSecret = QRegularExpression(
		uR"re((?<![0-9a-fA-F])[0-9a-fA-F]{64,}(?![0-9a-fA-F]))re"_q);
	static const auto kUsernameAnnotation = QRegularExpression(
		uR"re(^([ \t]*Username[ \t]*:[ \t]*)(?!\[REDACTED_|_not_included_)\S[^\r\n]*)re"_q,
		Opt::CaseInsensitiveOption | Opt::MultilineOption);
	static const auto kEmailAddress = QRegularExpression(
		uR"re(\b[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}\b)re"_q);
	static const auto kLabeledPhone = QRegularExpression(
		uR"re(((?<![A-Za-z])(?:phone(?:_?number)?|tel|msisdn)[ \t]*[:=][ \t]*["']?)(?!\[REDACTED_)\+?\d[\d \t().-]{5,18}\d)re"_q,
		Opt::CaseInsensitiveOption);
	static const auto kInternationalPhone = QRegularExpression(
		uR"re((?<![\w.+])\+[1-9][\d \t().-]{6,18}\d(?![\w.]))re"_q);
	static const auto kUnixHomePath = QRegularExpression(
		uR"re(/(home|Users)/[^/\s\\:,"')\]}]+)re"_q);
	static const auto kWinHomePathBack = QRegularExpression(
		uR"re(([A-Za-z]:\\Users\\)[^/\s\\:,"')\]}]+)re"_q,
		Opt::CaseInsensitiveOption);
	static const auto kWinHomePathFwd = QRegularExpression(
		uR"re(([A-Za-z]:/Users/)[^/\s\\:,"')\]}]+)re"_q,
		Opt::CaseInsensitiveOption);

	auto out = raw;
	out.replace(kTelegramBotToken, u"[REDACTED_BOT_TOKEN]"_q);
	out.replace(kAuthHeader, u"\\1[REDACTED_TOKEN]"_q);
	out.replace(kBearerToken, u"\\1[REDACTED_TOKEN]"_q);
	out.replace(kJwtToken, u"[REDACTED_TOKEN]"_q);
	out.replace(kKnownApiKey, u"[REDACTED_TOKEN]"_q);
	out.replace(kLabeledApiSecret, u"\\1[REDACTED_SECRET]"_q);
	out.replace(kAuthSessionSecret, u"\\1[REDACTED_SECRET]"_q);
	out.replace(kLongHexSecret, u"[REDACTED_HEX_KEY]"_q);
	out.replace(kUsernameAnnotation, u"\\1[REDACTED_USERNAME]"_q);
	out.replace(kEmailAddress, u"[REDACTED_EMAIL]"_q);
	out.replace(kLabeledPhone, u"\\1[REDACTED_PHONE]"_q);
	out.replace(kInternationalPhone, u"[REDACTED_PHONE]"_q);
	out.replace(kUnixHomePath, u"/\\1/<user>"_q);
	out.replace(kWinHomePathBack, u"\\1<user>"_q);
	out.replace(kWinHomePathFwd, u"\\1<user>"_q);
	return out;
}

QString BuildMetadataHeader() {
	auto pluginCount = 0;
	const auto working = cWorkingDir();
	if (!working.isEmpty()) {
		const auto pluginsDir = QDir(working + u"tdata/plugins"_q);
		if (pluginsDir.exists()) {
			const auto entries = pluginsDir.entryList(
				{ u"*.py"_q, u"*.plugin"_q, u"*.elyx"_q, u"*.eaf"_q },
				QDir::Files | QDir::NoDotAndDotDot);
			pluginCount = static_cast<int>(entries.size());
		}
	}
	const auto version = QString::fromLatin1(AppVersionStr);
	const auto osName = QSysInfo::prettyProductName();
	const auto cpuArch = QSysInfo::currentCpuArchitecture();
	const auto qtVer = QString::fromLatin1(qVersion());
	const auto md3 = Extera::Bool(u"md3"_q) ? u"on"_q : u"off"_q;
	const auto glass = Extera::Bool(u"glass_enabled"_q) ? u"on"_q : u"off"_q;
	const auto stylePreset = Extera::Int(u"ui_style_preset"_q);
	return u"MoltenGram Desktop %1 (code %2)\n"_q.arg(version).arg(AppVersion)
		+ u"Platform: %1 (%2)\n"_q.arg(osName, cpuArch)
		+ u"Qt: %1\n"_q.arg(qtVer)
		+ u"UI: style_preset=%1, md3=%2, glass=%3, plugins=%4\n"_q
			.arg(stylePreset)
			.arg(md3, glass)
			.arg(pluginCount);
}

QString BuildBotUrl(const QString &sanitizedReport) {
	const auto user = QString::fromLatin1(kBotUsername);
	const auto base = u"tg://resolve?domain="_q + user;
	return BuildEncodedBotUrl(base, base + u"&text="_q, sanitizedReport);
}

QString BuildBotWebUrl(const QString &sanitizedReport) {
	const auto user = QString::fromLatin1(kBotUsername);
	const auto base = u"https://t.me/"_q + user;
	return BuildEncodedBotUrl(base, base + u"?text="_q, sanitizedReport);
}

} // namespace Extera::CrashSanitizer
