/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "exd/molten_inline_math.h"

#include "base/event_filter.h"
#include "base/qt_signal_producer.h"
#include "base/weak_ptr.h"
#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "lang/lang_instance.h"
#include "lang/lang_keys.h"
#include "styles/style_basic.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include <QtGui/QFontMetrics>
#include <QtGui/QPainter>
#include "ui/rp_widget.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QHash>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QLocale>
#include <QtCore/QEvent>
#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QSet>
#include <QtCore/QStandardPaths>
#include <QtCore/QTimeZone>
#include <QtCore/QUrl>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeyEvent>
#include <QtGui/QPalette>
#include <QtGui/QTextCursor>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>
#include <QtWidgets/QScrollBar>
#include <QtWidgets/QTextEdit>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace Exd::InlineMath {
namespace {

constexpr auto kPi = 3.14159265358979323846;
constexpr auto kE = 2.71828182845904523536;
constexpr auto kRatesTtlSeconds = int64(12 * 3600);
constexpr auto kRatesRetryMs = int64(30000);

const auto kKeyEnabled = u"inline_math_enabled"_q;
const auto kKeyCalculator = u"inline_math_calculator"_q;
const auto kKeyUnits = u"inline_math_units"_q;
const auto kKeyCurrency = u"inline_math_currency"_q;
const auto kKeyCrypto = u"inline_math_crypto"_q;
const auto kKeyTimeZones = u"inline_math_timezones"_q;
const auto kKeyDegrees = u"inline_math_degrees"_q;
const auto kKeyGrouping = u"inline_math_grouping"_q;
const auto kKeyGhostPreview = u"inline_math_ghost_preview"_q;
const auto kKeyMeasureSystem = u"inline_math_measure_system"_q;
const auto kKeyTargetCurrency = u"inline_math_target_currency"_q;
const auto kKeyReplaceExpr = u"inline_math_replace_expr"_q;

[[nodiscard]] bool BoolDefaultTrue(const QString &key) {
	const auto val = Exd::Config::Instance().valueOf(key);
	return val.isBool() ? val.toBool() : true;
}

[[nodiscard]] bool IsCryptoCode(const QString &code) {
	return code == u"BTC"_q
		|| code == u"ETH"_q
		|| code == u"SOL"_q
		|| code == u"TON"_q
		|| code == u"USDT"_q
		|| code == u"USDC"_q
		|| code == u"BNB"_q
		|| code == u"DOGE"_q
		|| code == u"XRP"_q
		|| code == u"LTC"_q;
}

[[nodiscard]] bool IsCyrillicLocale() {
	const auto id = Lang::LanguageIdOrDefault(Lang::Id()).toLower();
	return id.startsWith(u"ru"_q)
		|| id.startsWith(u"uk"_q)
		|| id.startsWith(u"be"_q);
}

[[nodiscard]] bool IsImperialSystem() {
	const auto mode = static_cast<MeasureSystem>(Exd::Int(kKeyMeasureSystem));
	if (mode == MeasureSystem::Metric) {
		return false;
	}
	if (mode == MeasureSystem::Imperial) {
		return true;
	}
#if QT_VERSION >= QT_VERSION_CHECK(6, 2, 0)
	const auto territory = QLocale::system().territory();
#else
	const auto territory = QLocale::system().country();
#endif
	return (territory == QLocale::UnitedStates)
		|| (territory == QLocale::Liberia)
		|| (territory == QLocale::Myanmar);
}

[[nodiscard]] QChar DecimalSeparator() {
	const auto sep = QLocale::system().decimalPoint();
	return sep.isEmpty() ? QChar('.') : sep.at(0);
}

[[nodiscard]] QString FormatNumber(
		double value,
		int fixedDecimals = -1,
		bool allowGrouping = true) {
	if (!std::isfinite(value)) {
		return {};
	}
	if (std::abs(value) < 1e-12) {
		value = 0.0;
	}
	const auto negative = (value < 0.0);
	const auto absVal = std::abs(value);

	QString raw;
	if (fixedDecimals >= 0) {
		raw = QString::number(absVal, 'f', fixedDecimals);
		if (fixedDecimals > 0) {
			while (raw.endsWith('0')) {
				raw.chop(1);
			}
			if (raw.endsWith('.')) {
				raw.chop(1);
			}
		}
	} else {
		if (absVal >= 1e13 || (absVal > 0.0 && absVal < 1e-6)) {
			raw = QString::number(absVal, 'g', 8);
		} else {
			const auto rounded = std::round(absVal * 1e9) / 1e9;
			raw = QString::number(rounded, 'f', 9);
			while (raw.endsWith('0')) {
				raw.chop(1);
			}
			if (raw.endsWith('.')) {
				raw.chop(1);
			}
		}
	}

	if (raw.isEmpty()) {
		return {};
	}

	const auto dot = raw.indexOf('.');
	auto intPart = (dot >= 0) ? raw.left(dot) : raw;
	const auto fracPart = (dot >= 0) ? raw.mid(dot + 1) : QString();

	if (allowGrouping && Exd::Bool(kKeyGrouping) && intPart.size() > 3 && !raw.contains('e')) {
		QString grouped;
		grouped.reserve(intPart.size() + intPart.size() / 3);
		const auto len = intPart.size();
		for (auto i = 0; i < len; ++i) {
			if (i > 0 && ((len - i) % 3 == 0)) {
				grouped.append(QChar(0x00A0));
			}
			grouped.append(intPart[i]);
		}
		intPart = grouped;
	}

	auto result = negative ? (u"-"_q + intPart) : intPart;
	if (!fracPart.isEmpty()) {
		result.append(DecimalSeparator());
		result.append(fracPart);
	}
	return result;
}

[[nodiscard]] QString NormalizeWord(const QString &input) {
	auto s = input.toLower();
	s.replace(QChar(0x0451), QChar(0x0435)); // yo -> ye
	s.replace(QChar(0x2212), QChar('-')); // unicode minus -> ascii minus
	return s;
}

// ============================================================================
// 1. Math Expression Parser (Recursive Descent)
// ============================================================================

class MathParser final {
public:
	MathParser(const QString &input, bool degrees)
	: _src(input)
	, _degrees(degrees) {
	}

	struct Result {
		double value = 0.0;
		bool valid = false;
		bool hadOperation = false;
	};

	[[nodiscard]] Result parse() {
		skipSpaces();
		if (_pos >= _src.size()) {
			return {};
		}
		const auto val = parseAddSub();
		skipSpaces();
		if (!_ok || _pos != _src.size() || !std::isfinite(val)) {
			return {};
		}
		return {
			.value = val,
			.valid = true,
			.hadOperation = _hadOp,
		};
	}

private:
	void skipSpaces() {
		while (_pos < _src.size() && _src[_pos].isSpace()) {
			++_pos;
		}
	}

	[[nodiscard]] QChar peek() const {
		return (_pos < _src.size()) ? _src[_pos] : QChar();
	}

	[[nodiscard]] bool matchChar(QChar c) {
		skipSpaces();
		if (_pos < _src.size() && _src[_pos] == c) {
			++_pos;
			return true;
		}
		return false;
	}

	[[nodiscard]] double parseAddSub() {
		auto lhs = parseMulDiv();
		while (_ok) {
			skipSpaces();
			const auto c = peek();
			if (c == '+' || c == '-' || c == QChar(0x2212)) {
				const auto isAdd = (c == '+');
				++_pos;
				_hadOp = true;
				auto rhs = parseMulDiv();
				skipSpaces();
				if (_pos < _src.size() && _src[_pos] == '%') {
					++_pos;
					rhs = lhs * (rhs / 100.0);
				}
				lhs = isAdd ? (lhs + rhs) : (lhs - rhs);
			} else {
				break;
			}
		}
		return lhs;
	}

	[[nodiscard]] double parseMulDiv() {
		auto lhs = parsePower();
		while (_ok) {
			skipSpaces();
			const auto c = peek();
			if (c == '*' || c == QChar(0x00D7) || c == QChar(0x00B7) || c == '/') {
				const auto isMul = (c != '/');
				++_pos;
				_hadOp = true;
				const auto rhs = parsePower();
				if (!isMul) {
					if (rhs == 0.0) {
						_ok = false;
						return 0.0;
					}
					lhs /= rhs;
				} else {
					lhs *= rhs;
				}
			} else if (c == QChar(0x00F7)) {
				++_pos;
				_hadOp = true;
				const auto rhs = parsePower();
				if (rhs == 0.0) {
					_ok = false;
					return 0.0;
				}
				lhs /= rhs;
			} else if (c == '(' || c.isLetter() || c == QChar(0x03C0)) {
				// Implicit multiplication: 2(3+4), 2pi, 3sin(30)
				_hadOp = true;
				const auto rhs = parsePower();
				lhs *= rhs;
			} else {
				break;
			}
		}
		return lhs;
	}

	[[nodiscard]] double parsePower() {
		auto base = parseUnary();
		skipSpaces();
		if (_pos < _src.size() && _src[_pos] == '^') {
			++_pos;
			_hadOp = true;
			const auto exp = parsePower();
			return std::pow(base, exp);
		}
		if (_pos + 1 < _src.size() && _src[_pos] == '*' && _src[_pos + 1] == '*') {
			_pos += 2;
			_hadOp = true;
			const auto exp = parsePower();
			return std::pow(base, exp);
		}
		return base;
	}

	[[nodiscard]] double parseUnary() {
		skipSpaces();
		const auto c = peek();
		if (c == '+') {
			++_pos;
			return parseUnary();
		}
		if (c == '-' || c == QChar(0x2212)) {
			++_pos;
			return -parseUnary();
		}
		return parsePostfix();
	}

	[[nodiscard]] double parsePostfix() {
		auto val = parsePrimary();
		while (_ok) {
			skipSpaces();
			if (_pos < _src.size() && _src[_pos] == '!') {
				++_pos;
				_hadOp = true;
				if (val < 0.0 || val > 170.0 || std::floor(val) != val) {
					_ok = false;
					return 0.0;
				}
				auto fact = 1.0;
				for (auto i = 2; i <= int(val); ++i) {
					fact *= double(i);
				}
				val = fact;
			} else if (_pos < _src.size() && _src[_pos] == '%') {
				// Check for "X% of Y" or "X% от Y"
				const auto saved = _pos;
				++_pos;
				skipSpaces();
				const auto rest = _src.mid(_pos);
				if (rest.startsWith(u"of "_q, Qt::CaseInsensitive)) {
					_pos += 3;
					_hadOp = true;
					val = (val / 100.0) * parsePower();
				} else if (rest.startsWith(u"\u043E\u0442 "_q, Qt::CaseInsensitive)) {
					_pos += 3;
					_hadOp = true;
					val = (val / 100.0) * parsePower();
				} else {
					// Leave '%' for add/sub if followed by nothing else? No, standalone 50% = 0.5
					// Only treat standalone % here if not immediately consumed by AddSub
					if (_pos >= _src.size() || _src[_pos] == ')' || _src[_pos] == '*' || _src[_pos] == '/') {
						_hadOp = true;
						val /= 100.0;
					} else {
						_pos = saved;
						break;
					}
				}
			} else {
				break;
			}
		}
		return val;
	}

	[[nodiscard]] double parsePrimary() {
		skipSpaces();
		if (_pos >= _src.size()) {
			_ok = false;
			return 0.0;
		}
		const auto c = _src[_pos];
		if (c == '(') {
			++_pos;
			const auto val = parseAddSub();
			if (!matchChar(')')) {
				_ok = false;
				return 0.0;
			}
			return val;
		}
		if (c == QChar(0x221A)) { // sqrt symbol
			++_pos;
			_hadOp = true;
			const auto v = parseUnary();
			if (v < 0.0) {
				_ok = false;
				return 0.0;
			}
			return std::sqrt(v);
		}
		if (c == QChar(0x03C0)) { // pi symbol
			++_pos;
			_hadOp = true;
			return kPi;
		}
		if (c.isDigit() || c == '.' || c == ',') {
			return parseNumber();
		}
		if (c.isLetter()) {
			return parseIdent();
		}
		_ok = false;
		return 0.0;
	}

	[[nodiscard]] double parseNumber() {
		const auto start = _pos;
		auto hasDot = false;
		while (_pos < _src.size()) {
			const auto ch = _src[_pos];
			if (ch.isDigit()) {
				++_pos;
			} else if ((ch == '.' || ch == ',') && !hasDot) {
				hasDot = true;
				++_pos;
			} else if (ch == '_' || ch == QChar(0x00A0)) {
				++_pos;
			} else {
				break;
			}
		}
		auto numStr = _src.mid(start, _pos - start);
		numStr.replace(',', '.');
		numStr.remove('_');
		numStr.remove(QChar(0x00A0));
		auto ok = false;
		const auto val = numStr.toDouble(&ok);
		if (!ok) {
			_ok = false;
			return 0.0;
		}
		return val;
	}

	[[nodiscard]] double parseIdent() {
		const auto start = _pos;
		while (_pos < _src.size() && (_src[_pos].isLetterOrNumber())) {
			++_pos;
		}
		const auto name = _src.mid(start, _pos - start).toLower();
		if (name == u"pi"_q) {
			_hadOp = true;
			return kPi;
		}
		if (name == u"e"_q) {
			_hadOp = true;
			return kE;
		}
		if (name == u"tau"_q) {
			_hadOp = true;
			return 2.0 * kPi;
		}
		skipSpaces();
		if (!matchChar('(')) {
			_ok = false;
			return 0.0;
		}
		const auto arg = parseAddSub();
		if (!matchChar(')')) {
			_ok = false;
			return 0.0;
		}
		_hadOp = true;
		const auto rad = _degrees ? (arg * kPi / 180.0) : arg;
		if (name == u"sqrt"_q) {
			if (arg < 0.0) { _ok = false; return 0.0; }
			return std::sqrt(arg);
		}
		if (name == u"cbrt"_q) return std::cbrt(arg);
		if (name == u"abs"_q) return std::abs(arg);
		if (name == u"sin"_q) return std::sin(rad);
		if (name == u"cos"_q) return std::cos(rad);
		if (name == u"tan"_q || name == u"tg"_q) return std::tan(rad);
		if (name == u"asin"_q) {
			const auto r = std::asin(arg);
			return _degrees ? (r * 180.0 / kPi) : r;
		}
		if (name == u"acos"_q) {
			const auto r = std::acos(arg);
			return _degrees ? (r * 180.0 / kPi) : r;
		}
		if (name == u"atan"_q) {
			const auto r = std::atan(arg);
			return _degrees ? (r * 180.0 / kPi) : r;
		}
		if (name == u"ln"_q) {
			if (arg <= 0.0) { _ok = false; return 0.0; }
			return std::log(arg);
		}
		if (name == u"log"_q || name == u"log10"_q) {
			if (arg <= 0.0) { _ok = false; return 0.0; }
			return std::log10(arg);
		}
		if (name == u"log2"_q) {
			if (arg <= 0.0) { _ok = false; return 0.0; }
			return std::log2(arg);
		}
		if (name == u"exp"_q) return std::exp(arg);
		if (name == u"floor"_q) return std::floor(arg);
		if (name == u"ceil"_q) return std::ceil(arg);
		if (name == u"round"_q) return std::round(arg);

		_ok = false;
		return 0.0;
	}

	QString _src;
	bool _degrees = true;
	int _pos = 0;
	bool _ok = true;
	bool _hadOp = false;
};

[[nodiscard]] std::optional<double> EvalNumericValue(const QString &expr) {
	const auto trimmed = expr.trimmed();
	if (trimmed.isEmpty()) {
		return std::nullopt;
	}
	MathParser parser(trimmed, Exd::Bool(kKeyDegrees));
	const auto res = parser.parse();
	if (!res.valid) {
		return std::nullopt;
	}
	return res.value;
}

// ============================================================================
// 2. Time Zones (Port of InlineTime.java)
// ============================================================================

[[nodiscard]] const QHash<QString, QByteArray> &TimeZoneTable() {
	static const auto table = [] {
		QHash<QString, QByteArray> m;
		auto add = [&](const char *zone, std::initializer_list<QString> names) {
			const auto id = QByteArray(zone);
			for (const auto &name : names) {
				auto k = NormalizeWord(name);
				k.replace('-', ' ');
				m.insert(k, id);
			}
		};
		add("UTC", { u"utc"_q });
		add("GMT", { u"gmt"_q });
		add("Europe/Kyiv", { u"\u043A\u0438\u0435\u0432"_q, u"\u043A\u0438\u0435\u0432\u0435"_q, u"\u043A\u0438\u0457\u0432"_q, u"\u043A\u0438\u0454\u0432\u0456"_q, u"kyiv"_q, u"kiev"_q, u"\u0445\u0430\u0440\u044C\u043A\u043E\u0432"_q, u"\u0445\u0430\u0440\u044C\u043A\u043E\u0432\u0435"_q, u"kharkiv"_q, u"\u043E\u0434\u0435\u0441\u0441\u0430"_q, u"\u043E\u0434\u0435\u0441\u0441\u0435"_q, u"odesa"_q, u"\u043B\u044C\u0432\u043E\u0432"_q, u"\u043B\u044C\u0432\u043E\u0432\u0435"_q, u"lviv"_q, u"\u0434\u043D\u0435\u043F\u0440"_q, u"\u0434\u043D\u0435\u043F\u0440\u0435"_q, u"dnipro"_q });
		add("Europe/Moscow", { u"msk"_q, u"\u043C\u0441\u043A"_q, u"\u043C\u043E\u0441\u043A\u0432\u0430"_q, u"\u043C\u043E\u0441\u043A\u0432\u0435"_q, u"moscow"_q, u"\u043F\u0438\u0442\u0435\u0440"_q, u"\u043F\u0438\u0442\u0435\u0440\u0435"_q, u"\u0441\u043F\u0431"_q, u"\u043F\u0435\u0442\u0435\u0440\u0431\u0443\u0440\u0433"_q, u"\u043F\u0435\u0442\u0435\u0440\u0431\u0443\u0440\u0433\u0435"_q, u"\u0441\u0430\u043D\u043A\u0442-\u043F\u0435\u0442\u0435\u0440\u0431\u0443\u0440\u0433"_q, u"st petersburg"_q, u"saint petersburg"_q });
		add("Europe/Kaliningrad", { u"\u043A\u0430\u043B\u0438\u043D\u0438\u043D\u0433\u0440\u0430\u0434"_q, u"\u043A\u0430\u043B\u0438\u043D\u0438\u043D\u0433\u0440\u0430\u0434\u0435"_q, u"kaliningrad"_q });
		add("Europe/Samara", { u"\u0441\u0430\u043C\u0430\u0440\u0430"_q, u"\u0441\u0430\u043C\u0430\u0440\u0435"_q, u"samara"_q });
		add("Asia/Yekaterinburg", { u"\u0435\u043A\u0431"_q, u"\u0435\u043A\u0430\u0442\u0435\u0440\u0438\u043D\u0431\u0443\u0440\u0433"_q, u"\u0435\u043A\u0430\u0442\u0435\u0440\u0438\u043D\u0431\u0443\u0440\u0433\u0435"_q, u"yekaterinburg"_q });
		add("Asia/Omsk", { u"\u043E\u043C\u0441\u043A"_q, u"\u043E\u043C\u0441\u043A\u0435"_q, u"omsk"_q });
		add("Asia/Novosibirsk", { u"\u043D\u0441\u043A"_q, u"\u043D\u043E\u0432\u043E\u0441\u0438\u0431\u0438\u0440\u0441\u043A"_q, u"\u043D\u043E\u0432\u043E\u0441\u0438\u0431\u0438\u0440\u0441\u043A\u0435"_q, u"novosibirsk"_q });
		add("Asia/Krasnoyarsk", { u"\u043A\u0440\u0430\u0441\u043D\u043E\u044F\u0440\u0441\u043A"_q, u"\u043A\u0440\u0430\u0441\u043D\u043E\u044F\u0440\u0441\u043A\u0435"_q, u"krasnoyarsk"_q });
		add("Asia/Irkutsk", { u"\u0438\u0440\u043A\u0443\u0442\u0441\u043A"_q, u"\u0438\u0440\u043A\u0443\u0442\u0441\u043A\u0435"_q, u"irkutsk"_q });
		add("Asia/Yakutsk", { u"\u044F\u043A\u0443\u0442\u0441\u043A"_q, u"\u044F\u043A\u0443\u0442\u0441\u043A\u0435"_q, u"yakutsk"_q });
		add("Asia/Vladivostok", { u"\u0432\u043B\u0430\u0434\u0438\u0432\u043E\u0441\u0442\u043E\u043A"_q, u"\u0432\u043B\u0430\u0434\u0438\u0432\u043E\u0441\u0442\u043E\u043A\u0435"_q, u"vladivostok"_q });
		add("Asia/Magadan", { u"\u043C\u0430\u0433\u0430\u0434\u0430\u043D"_q, u"\u043C\u0430\u0433\u0430\u0434\u0430\u043D\u0435"_q, u"magadan"_q });
		add("Asia/Kamchatka", { u"\u043A\u0430\u043C\u0447\u0430\u0442\u043A\u0430"_q, u"\u043A\u0430\u043C\u0447\u0430\u0442\u043A\u0435"_q, u"kamchatka"_q });
		add("Europe/Minsk", { u"\u043C\u0438\u043D\u0441\u043A"_q, u"\u043C\u0438\u043D\u0441\u043A\u0435"_q, u"minsk"_q });
		add("Asia/Almaty", { u"\u0430\u043B\u043C\u0430\u0442\u044B"_q, u"almaty"_q, u"\u0430\u0441\u0442\u0430\u043D\u0430"_q, u"\u0430\u0441\u0442\u0430\u043D\u0435"_q, u"astana"_q });
		add("Asia/Tashkent", { u"\u0442\u0430\u0448\u043A\u0435\u043D\u0442"_q, u"\u0442\u0430\u0448\u043A\u0435\u043D\u0442\u0435"_q, u"tashkent"_q });
		add("Asia/Bishkek", { u"\u0431\u0438\u0448\u043A\u0435\u043A"_q, u"\u0431\u0438\u0448\u043A\u0435\u043A\u0435"_q, u"bishkek"_q });
		add("Asia/Dushanbe", { u"\u0434\u0443\u0448\u0430\u043D\u0431\u0435"_q, u"dushanbe"_q });
		add("Asia/Tbilisi", { u"\u0442\u0431\u0438\u043B\u0438\u0441\u0438"_q, u"tbilisi"_q });
		add("Asia/Yerevan", { u"\u0435\u0440\u0435\u0432\u0430\u043D"_q, u"\u0435\u0440\u0435\u0432\u0430\u043D\u0435"_q, u"yerevan"_q });
		add("Asia/Baku", { u"\u0431\u0430\u043A\u0443"_q, u"baku"_q });
		add("Europe/Chisinau", { u"\u043A\u0438\u0448\u0438\u043D\u0435\u0432"_q, u"\u043A\u0438\u0448\u0438\u043D\u0435\u0432\u0435"_q, u"chisinau"_q });
		add("Europe/Riga", { u"\u0440\u0438\u0433\u0430"_q, u"\u0440\u0438\u0433\u0435"_q, u"riga"_q });
		add("Europe/Vilnius", { u"\u0432\u0438\u043B\u044C\u043D\u044E\u0441"_q, u"\u0432\u0438\u043B\u044C\u043D\u044E\u0441\u0435"_q, u"vilnius"_q });
		add("Europe/Tallinn", { u"\u0442\u0430\u043B\u043B\u0438\u043D"_q, u"\u0442\u0430\u043B\u043B\u0438\u043D\u0435"_q, u"tallinn"_q });
		add("Europe/Helsinki", { u"eet"_q, u"eest"_q, u"\u0445\u0435\u043B\u044C\u0441\u0438\u043D\u043A\u0438"_q, u"helsinki"_q });
		add("Europe/Warsaw", { u"\u0432\u0430\u0440\u0448\u0430\u0432\u0430"_q, u"\u0432\u0430\u0440\u0448\u0430\u0432\u0435"_q, u"warsaw"_q });
		add("Europe/Prague", { u"\u043F\u0440\u0430\u0433\u0430"_q, u"\u043F\u0440\u0430\u0433\u0435"_q, u"prague"_q });
		add("Europe/Berlin", { u"cet"_q, u"cest"_q, u"\u0431\u0435\u0440\u043B\u0438\u043D"_q, u"\u0431\u0435\u0440\u043B\u0438\u043D\u0435"_q, u"berlin"_q });
		add("Europe/Paris", { u"\u043F\u0430\u0440\u0438\u0436"_q, u"\u043F\u0430\u0440\u0438\u0436\u0435"_q, u"paris"_q });
		add("Europe/Rome", { u"\u0440\u0438\u043C"_q, u"\u0440\u0438\u043C\u0435"_q, u"rome"_q });
		add("Europe/Madrid", { u"\u043C\u0430\u0434\u0440\u0438\u0434"_q, u"\u043C\u0430\u0434\u0440\u0438\u0434\u0435"_q, u"madrid"_q, u"\u0431\u0430\u0440\u0441\u0435\u043B\u043E\u043D\u0430"_q, u"\u0431\u0430\u0440\u0441\u0435\u043B\u043E\u043D\u0435"_q, u"barcelona"_q });
		add("Europe/Amsterdam", { u"\u0430\u043C\u0441\u0442\u0435\u0440\u0434\u0430\u043C"_q, u"\u0430\u043C\u0441\u0442\u0435\u0440\u0434\u0430\u043C\u0435"_q, u"amsterdam"_q });
		add("Europe/London", { u"bst"_q, u"\u043B\u043E\u043D\u0434\u043E\u043D"_q, u"\u043B\u043E\u043D\u0434\u043E\u043D\u0435"_q, u"london"_q });
		add("Europe/Lisbon", { u"wet"_q, u"west"_q, u"\u043B\u0438\u0441\u0441\u0430\u0431\u043E\u043D"_q, u"\u043B\u0438\u0441\u0441\u0430\u0431\u043E\u043D\u0435"_q, u"lisbon"_q });
		add("Europe/Istanbul", { u"\u0441\u0442\u0430\u043C\u0431\u0443\u043B"_q, u"\u0441\u0442\u0430\u043C\u0431\u0443\u043B\u0435"_q, u"istanbul"_q, u"\u0430\u043D\u0442\u0430\u043B\u044C\u044F"_q, u"\u0430\u043D\u0442\u0430\u043B\u044C\u0435"_q, u"antalya"_q });
		add("Asia/Jerusalem", { u"\u0442\u0435\u043B\u044C-\u0430\u0432\u0438\u0432"_q, u"\u0442\u0435\u043B\u044C-\u0430\u0432\u0438\u0432\u0435"_q, u"tel aviv"_q, u"\u0438\u0435\u0440\u0443\u0441\u0430\u043B\u0438\u043C"_q, u"\u0438\u0435\u0440\u0443\u0441\u0430\u043B\u0438\u043C\u0435"_q, u"jerusalem"_q });
		add("Asia/Dubai", { u"\u0434\u0443\u0431\u0430\u0439"_q, u"\u0434\u0443\u0431\u0430\u0435"_q, u"dubai"_q });
		add("Africa/Cairo", { u"\u043A\u0430\u0438\u0440"_q, u"\u043A\u0430\u0438\u0440\u0435"_q, u"cairo"_q });
		add("Asia/Kolkata", { u"ist"_q, u"\u0434\u0435\u043B\u0438"_q, u"delhi"_q, u"new delhi"_q, u"\u043C\u0443\u043C\u0431\u0430\u0438"_q, u"mumbai"_q });
		add("Asia/Bangkok", { u"\u0431\u0430\u043D\u0433\u043A\u043E\u043A"_q, u"\u0431\u0430\u043D\u0433\u043A\u043E\u043A\u0435"_q, u"bangkok"_q, u"\u043F\u0445\u0443\u043A\u0435\u0442"_q, u"\u043F\u0445\u0443\u043A\u0435\u0442\u0435"_q, u"phuket"_q });
		add("Asia/Makassar", { u"\u0431\u0430\u043B\u0438"_q, u"bali"_q });
		add("Asia/Singapore", { u"sgt"_q, u"\u0441\u0438\u043D\u0433\u0430\u043F\u0443\u0440"_q, u"\u0441\u0438\u043D\u0433\u0430\u043F\u0443\u0440\u0435"_q, u"singapore"_q });
		add("Asia/Hong_Kong", { u"hkt"_q, u"\u0433\u043E\u043D\u043A\u043E\u043D\u0433"_q, u"\u0433\u043E\u043D\u043A\u043E\u043D\u0433\u0435"_q, u"hong kong"_q });
		add("Asia/Shanghai", { u"\u043F\u0435\u043A\u0438\u043D"_q, u"\u043F\u0435\u043A\u0438\u043D\u0435"_q, u"beijing"_q, u"\u0448\u0430\u043D\u0445\u0430\u0439"_q, u"\u0448\u0430\u043D\u0445\u0430\u0435"_q, u"shanghai"_q });
		add("Asia/Seoul", { u"kst"_q, u"\u0441\u0435\u0443\u043B"_q, u"\u0441\u0435\u0443\u043B\u0435"_q, u"seoul"_q });
		add("Asia/Tokyo", { u"jst"_q, u"\u0442\u043E\u043A\u0438\u043E"_q, u"\u0442\u043E\u043A\u0456\u043E"_q, u"tokyo"_q });
		add("Australia/Perth", { u"awst"_q, u"\u043F\u0435\u0440\u0442"_q, u"perth"_q });
		add("Australia/Sydney", { u"aest"_q, u"aedt"_q, u"\u0441\u0438\u0434\u043D\u0435\u0439"_q, u"\u0441\u0438\u0434\u043D\u0435\u0435"_q, u"sydney"_q });
		add("Australia/Melbourne", { u"\u043C\u0435\u043B\u044C\u0431\u0443\u0440\u043D"_q, u"\u043C\u0435\u043B\u044C\u0431\u0443\u0440\u043D\u0435"_q, u"melbourne"_q });
		add("Pacific/Auckland", { u"nzst"_q, u"nzdt"_q, u"\u043E\u043A\u043B\u0435\u043D\u0434"_q, u"auckland"_q });
		add("America/New_York", { u"est"_q, u"edt"_q, u"\u043D\u044C\u044E-\u0439\u043E\u0440\u043A"_q, u"\u043D\u044C\u044E-\u0439\u043E\u0440\u043A\u0435"_q, u"\u043D\u044C\u044E-\u0439\u043E\u0440\u043A\u0443"_q, u"new york"_q, u"nyc"_q, u"\u0432\u0430\u0448\u0438\u043D\u0433\u0442\u043E\u043D"_q, u"washington"_q, u"\u043C\u0430\u0439\u0430\u043C\u0438"_q, u"miami"_q });
		add("America/Toronto", { u"\u0442\u043E\u0440\u043E\u043D\u0442\u043E"_q, u"toronto"_q });
		add("America/Chicago", { u"cst"_q, u"cdt"_q, u"\u0447\u0438\u043A\u0430\u0433\u043E"_q, u"chicago"_q });
		add("America/Denver", { u"mst"_q, u"mdt"_q, u"\u0434\u0435\u043D\u0432\u0435\u0440"_q, u"denver"_q });
		add("America/Los_Angeles", { u"pst"_q, u"pdt"_q, u"\u043B\u043E\u0441-\u0430\u043D\u0434\u0436\u0435\u043B\u0435\u0441"_q, u"\u043B\u043E\u0441-\u0430\u043D\u0434\u0436\u0435\u043B\u0435\u0441\u0435"_q, u"los angeles"_q, u"\u0441\u0430\u043D-\u0444\u0440\u0430\u043D\u0446\u0438\u0441\u043A\u043E"_q, u"san francisco"_q, u"\u0441\u0438\u044D\u0442\u043B"_q, u"seattle"_q });
		add("America/Vancouver", { u"\u0432\u0430\u043D\u043A\u0443\u0432\u0435\u0440"_q, u"vancouver"_q });
		add("America/Anchorage", { u"akst"_q, u"akdt"_q, u"\u0430\u043D\u043A\u043E\u0440\u0438\u0434\u0436"_q, u"anchorage"_q });
		add("Pacific/Honolulu", { u"hst"_q, u"\u0433\u043E\u043D\u043E\u043B\u0443\u043B\u0443"_q, u"honolulu"_q });
		add("America/Mexico_City", { u"\u043C\u0435\u0445\u0438\u043A\u043E"_q, u"mexico city"_q });
		add("America/Sao_Paulo", { u"\u0441\u0430\u043D-\u043F\u0430\u0443\u043B\u0443"_q, u"sao paulo"_q });
		add("America/Argentina/Buenos_Aires", { u"\u0431\u0443\u044D\u043D\u043E\u0441-\u0430\u0439\u0440\u0435\u0441"_q, u"buenos aires"_q });
		return m;
	}();
	return table;
}

[[nodiscard]] QTimeZone MakeFixedOffsetZone(int offsetSeconds) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
	return QTimeZone::fromSecondsAheadOfUtc(offsetSeconds);
#else
	return QTimeZone(offsetSeconds);
#endif
}

[[nodiscard]] std::optional<QTimeZone> ResolveZone(const QStringList &words, int from, int to) {
	QStringList slice;
	for (auto i = from; i < to; ++i) {
		slice.push_back(words[i]);
	}
	const auto joined = slice.join(' ');
	auto key = NormalizeWord(joined);
	key.replace('-', ' ');

	const auto &table = TimeZoneTable();
	if (const auto it = table.constFind(key); it != table.constEnd()) {
		auto tz = QTimeZone(it.value());
		if (!tz.isValid() && it.value() == "Europe/Kyiv") {
			tz = QTimeZone("Europe/Kiev");
		}
		if (tz.isValid()) {
			return tz;
		}
	}

	static const QRegularExpression offsetRe(
		u"^(utc|gmt|msk|\u043C\u0441\u043A) ?([+-]) ?(\\d{1,2})(?::?(\\d{2}))?$"_q);
	const auto m = offsetRe.match(joined);
	if (!m.hasMatch()) {
		return std::nullopt;
	}
	const auto base = m.captured(1);
	const auto isMoscow = (base == u"msk"_q || base == u"\u043C\u0441\u043A"_q);
	const auto hours = m.captured(3).toInt();
	const auto minutes = m.captured(4).isEmpty() ? 0 : m.captured(4).toInt();
	if (hours > 18 || minutes > 59) {
		return std::nullopt;
	}
	const auto sign = (m.captured(2) == u"-"_q) ? -1 : 1;
	const auto totalMinutes = (isMoscow ? 180 : 0) + sign * (hours * 60 + minutes);
	if (std::abs(totalMinutes) > 18 * 60) {
		return std::nullopt;
	}
	return MakeFixedOffsetZone(totalMinutes * 60);
}

[[nodiscard]] QString FormatClockTime(const QTime &t, const QString &meridiem) {
	const auto minStr = QString::number(t.minute()).rightJustified(2, '0');
	if (meridiem.isEmpty()) {
		return QString::number(t.hour()).rightJustified(2, '0') + u":"_q + minStr;
	}
	const auto h12 = ((t.hour() + 11) % 12) + 1;
	return QString::number(h12) + u":"_q + minStr + (t.hour() < 12 ? u" am"_q : u" pm"_q);
}

[[nodiscard]] std::optional<QString> TryEvalTime(const QString &segment) {
	const auto lower = NormalizeWord(segment);
	static const QRegularExpression wsRe(u"[ \\t\\u00A0]+"_q);
	const auto words = lower.split(wsRe, Qt::SkipEmptyParts);
	if (words.isEmpty()) {
		return std::nullopt;
	}

	static const QSet<QString> targetMarkers = { u"\u0432"_q, u"\u0432\u043E"_q, u"\u0443"_q, u"to"_q, u"in"_q };
	static const QSet<QString> sourceMarkers = { u"\u043F\u043E"_q, u"\u0437\u0430"_q };
	static const QSet<QString> nowWords = { u"\u0441\u0435\u0439\u0447\u0430\u0441"_q, u"\u0437\u0430\u0440\u0430\u0437"_q, u"now"_q };
	static const QSet<QString> meridiems = { u"am"_q, u"pm"_q, u"a.m."_q, u"p.m."_q };

	auto size = int(words.size());
	std::optional<QTimeZone> target;
	for (auto count = 3; count > 0 && !target; --count) {
		const auto from = size - count;
		if (from >= 1 && targetMarkers.contains(words[from - 1])) {
			if (auto z = ResolveZone(words, from, size)) {
				target = std::move(z);
				size = from - 1;
			}
		}
	}
	std::optional<QTimeZone> source;
	for (auto count = 3; count > 0 && !source; --count) {
		const auto from = size - count;
		if (from >= 1) {
			if (auto z = ResolveZone(words, from, size)) {
				source = std::move(z);
				size = (from > 1 && sourceMarkers.contains(words[from - 1])) ? (from - 1) : from;
			}
		}
	}
	if (size < 1) {
		return std::nullopt;
	}

	auto token = words[size - 1];
	if (meridiems.contains(token) && size >= 2) {
		token = words[size - 2] + token;
	}

	const auto localTz = QTimeZone::systemTimeZone();
	const auto nowUtc = QDateTime::currentDateTimeUtc();

	if (nowWords.contains(token)) {
		if (!target || source) {
			return std::nullopt;
		}
		const auto converted = nowUtc.toTimeZone(*target);
		return FormatClockTime(converted.time(), QString());
	}

	static const QRegularExpression timeRe(
		u"^(\\d{1,2})(?:[:.](\\d{2}))?(am|pm|a\\.m\\.|p\\.m\\.)?$"_q);
	const auto m = timeRe.match(token);
	if (!m.hasMatch()) {
		return std::nullopt;
	}
	auto hour = m.captured(1).toInt();
	const auto hasMinute = !m.captured(2).isEmpty();
	const auto minute = hasMinute ? m.captured(2).toInt() : 0;
	const auto meridiem = m.captured(3);

	if (!source && !target && meridiem.isEmpty()) {
		return std::nullopt;
	}
	if (!hasMinute && meridiem.isEmpty() && !source) {
		return std::nullopt;
	}
	if (minute > 59) {
		return std::nullopt;
	}
	if (!meridiem.isEmpty()) {
		if (hour < 1 || hour > 12) {
			return std::nullopt;
		}
		hour = (hour % 12) + (meridiem.startsWith('p') ? 12 : 0);
	} else if (hour > 23) {
		return std::nullopt;
	}

	if (!source && !target) {
		return FormatClockTime(QTime(hour, minute), QString());
	}

	const auto fromTz = source ? *source : localTz;
	const auto toTz = target ? *target : localTz;
	const auto sourceDate = nowUtc.toTimeZone(fromTz).date();
	const auto sourceDt = QDateTime(sourceDate, QTime(hour, minute), fromTz);
	const auto targetDt = sourceDt.toTimeZone(toTz);

	if (targetDt.offsetFromUtc() == sourceDt.offsetFromUtc()) {
		return std::nullopt;
	}
	const auto dayDiff = sourceDt.date().daysTo(targetDt.date());
	auto formatted = FormatClockTime(targetDt.time(), meridiem);
	if (dayDiff > 0) {
		formatted += u" (+"_q + QString::number(dayDiff) + u")"_q;
	} else if (dayDiff < 0) {
		formatted += u" ("_q + QString::number(dayDiff) + u")"_q;
	}
	return formatted;
}

// ============================================================================
// 3. Currencies & Async Rates Cache (Port of InlineCurrencies.java)
// ============================================================================

struct RatesStore {
	bool loaded = false;
	bool fetching = false;
	int64 fetchedAtSec = 0;
	int64 lastAttemptMs = 0;
	QHash<QString, double> usdPerUnit; // price of 1 CODE in USD
	std::vector<Fn<void()>> listeners;
};

[[nodiscard]] RatesStore &GetRatesStore() {
	static auto store = RatesStore();
	return store;
}

[[nodiscard]] QString RatesCachePath() {
	return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
		+ u"/molten_inline_rates.json"_q;
}

[[nodiscard]] QNetworkAccessManager *RatesNetworkManager() {
	static const auto manager = new QNetworkAccessManager(QCoreApplication::instance());
	return manager;
}

void SaveRatesCache() {
	const auto &store = GetRatesStore();
	QJsonObject ratesObj;
	for (auto it = store.usdPerUnit.constBegin(); it != store.usdPerUnit.constEnd(); ++it) {
		ratesObj.insert(it.key(), it.value());
	}
	QJsonObject root;
	root.insert(u"fetched_at"_q, qint64(store.fetchedAtSec));
	root.insert(u"usd_per_unit"_q, ratesObj);
	const auto path = RatesCachePath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	QFile f(path);
	if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		f.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
	}
}

void EnsureRatesLoaded() {
	auto &store = GetRatesStore();
	if (store.loaded) {
		return;
	}
	store.loaded = true;
	store.usdPerUnit.insert(u"USD"_q, 1.0);
	store.usdPerUnit.insert(u"USDT"_q, 1.0);
	store.usdPerUnit.insert(u"USDC"_q, 1.0);

	QFile f(RatesCachePath());
	if (!f.open(QIODevice::ReadOnly)) {
		return;
	}
	const auto doc = QJsonDocument::fromJson(f.readAll());
	if (!doc.isObject()) {
		return;
	}
	const auto root = doc.object();
	store.fetchedAtSec = root.value(u"fetched_at"_q).toInteger(0);
	const auto rates = root.value(u"usd_per_unit"_q).toObject();
	for (auto it = rates.constBegin(); it != rates.constEnd(); ++it) {
		const auto v = it.value().toDouble(0.0);
		if (v > 0.0) {
			store.usdPerUnit.insert(it.key(), v);
		}
	}
}

void NotifyRatesListeners() {
	auto &store = GetRatesStore();
	auto cbs = std::move(store.listeners);
	store.listeners.clear();
	for (const auto &cb : cbs) {
		if (cb) {
			cb();
		}
	}
}

void RequestRatesRefresh(Fn<void()> onUpdated) {
	EnsureRatesLoaded();
	auto &store = GetRatesStore();
	const auto nowSec = QDateTime::currentSecsSinceEpoch();
	const auto nowMs = QDateTime::currentMSecsSinceEpoch();
	if (store.fetchedAtSec > 0 && (nowSec - store.fetchedAtSec) < kRatesTtlSeconds) {
		return;
	}
	if (onUpdated) {
		store.listeners.push_back(std::move(onUpdated));
	}
	if (store.fetching || (store.lastAttemptMs > 0 && (nowMs - store.lastAttemptMs) < kRatesRetryMs)) {
		return;
	}
	store.fetching = true;
	store.lastAttemptMs = nowMs;

	const auto manager = RatesNetworkManager();
	const auto pending = std::make_shared<int>(2);
	const auto finishOne = [=] {
		if (--(*pending) <= 0) {
			auto &st = GetRatesStore();
			st.fetching = false;
			st.fetchedAtSec = QDateTime::currentSecsSinceEpoch();
			SaveRatesCache();
			NotifyRatesListeners();
		}
	};

	// 1. Fiat rates (USD base -> open.er-api.com returns units per 1 USD, so usdPerUnit = 1 / rate)
	QNetworkRequest fiatReq{ QUrl(u"https://open.er-api.com/v6/latest/USD"_q) };
	fiatReq.setHeader(QNetworkRequest::UserAgentHeader, u"MoltenGram-Desktop/1.0"_q);
	const auto fiatReply = manager->get(fiatReq);
	QObject::connect(fiatReply, &QNetworkReply::finished, fiatReply, [=] {
		fiatReply->deleteLater();
		if (fiatReply->error() == QNetworkReply::NoError) {
			const auto doc = QJsonDocument::fromJson(fiatReply->readAll());
			const auto rates = doc.object().value(u"rates"_q).toObject();
			auto &st = GetRatesStore();
			for (auto it = rates.constBegin(); it != rates.constEnd(); ++it) {
				const auto perUsd = it.value().toDouble(0.0);
				if (perUsd > 0.0) {
					st.usdPerUnit.insert(it.key().toUpper(), 1.0 / perUsd);
				}
			}
		}
		finishOne();
	});

	// 2. Crypto rates (CoinGecko returns USD price per 1 coin directly)
	QNetworkRequest cryptoReq{ QUrl(
		u"https://api.coingecko.com/api/v3/simple/price?ids=bitcoin,the-open-network,ethereum,solana,tether,usd-coin,notcoin,dogecoin&vs_currencies=usd"_q) };
	cryptoReq.setHeader(QNetworkRequest::UserAgentHeader, u"MoltenGram-Desktop/1.0"_q);
	const auto cryptoReply = manager->get(cryptoReq);
	QObject::connect(cryptoReply, &QNetworkReply::finished, cryptoReply, [=] {
		cryptoReply->deleteLater();
		if (cryptoReply->error() == QNetworkReply::NoError) {
			const auto root = QJsonDocument::fromJson(cryptoReply->readAll()).object();
			auto &st = GetRatesStore();
			auto apply = [&](const QString &cgId, const QString &code) {
				const auto v = root.value(cgId).toObject().value(u"usd"_q).toDouble(0.0);
				if (v > 0.0) {
					st.usdPerUnit.insert(code, v);
				}
			};
			apply(u"bitcoin"_q, u"BTC"_q);
			apply(u"the-open-network"_q, u"TON"_q);
			apply(u"the-open-network"_q, u"GRAM"_q);
			apply(u"ethereum"_q, u"ETH"_q);
			apply(u"solana"_q, u"SOL"_q);
			apply(u"tether"_q, u"USDT"_q);
			apply(u"usd-coin"_q, u"USDC"_q);
			apply(u"notcoin"_q, u"NOT"_q);
			apply(u"dogecoin"_q, u"DOGE"_q);
		}
		finishOne();
	});
}

struct CurrencyMaps {
	QHash<QChar, QString> symbols;
	QHash<QString, QString> labels;
	QHash<QString, QString> words;
	QSet<QString> upperOnly;
};

[[nodiscard]] const CurrencyMaps &GetCurrencyMaps() {
	static const auto maps = [] {
		CurrencyMaps m;
		m.upperOnly = { u"TRY"_q, u"NOT"_q, u"SOL"_q, u"TON"_q };

		auto sym = [&](QChar c, const QString &code, bool useLabel) {
			m.symbols.insert(c, code);
			if (useLabel) {
				m.labels.insert(code, QString(c));
			}
		};
		auto words = [&](const QString &code, std::initializer_list<QString> list) {
			m.words.insert(code.toLower(), code);
			for (const auto &w : list) {
				m.words.insert(NormalizeWord(w), code);
			}
		};

		sym('$', u"USD"_q, true);
		sym(QChar(0x20AC), u"EUR"_q, true); // euro
		sym(QChar(0x20BD), u"RUB"_q, true); // ruble
		sym(QChar(0x00A3), u"GBP"_q, true); // pound
		sym(QChar(0x00A5), u"JPY"_q, true); // yen
		sym(QChar(0x20B8), u"KZT"_q, true); // tenge
		sym(QChar(0x20B4), u"UAH"_q, true); // hryvnia
		sym(QChar(0x20BA), u"TRY"_q, true); // lira
		sym(QChar(0x20B9), u"INR"_q, true); // rupee
		sym(QChar(0x20AA), u"ILS"_q, true); // shekel
		sym(QChar(0x20A9), u"KRW"_q, true); // won
		sym(QChar(0x20BE), u"GEL"_q, true); // lari
		sym(QChar(0x20BC), u"AZN"_q, true); // manat
		sym(QChar(0x058F), u"AMD"_q, true); // dram
		sym(QChar(0x20AB), u"VND"_q, true); // dong
		sym(QChar(0x0E3F), u"THB"_q, true); // baht
		sym(QChar(0x20B1), u"PHP"_q, true); // peso
		sym(QChar(0x20A6), u"NGN"_q, true); // naira
		sym(QChar(0x20BF), u"BTC"_q, false); // bitcoin

		words(u"USD"_q, { u"\u0434\u043E\u043B\u043B\u0430\u0440"_q, u"\u0434\u043E\u043B\u043B\u0430\u0440\u0430"_q, u"\u0434\u043E\u043B\u043B\u0430\u0440\u043E\u0432"_q, u"\u0434\u043E\u043B\u043B\u0430\u0440\u044B"_q, u"\u0434\u043E\u043B\u043B\u0430\u0440\u0430\u0445"_q, u"\u0434\u043E\u043B\u043B"_q, u"\u0431\u0430\u043A\u0441"_q, u"\u0431\u0430\u043A\u0441\u0430"_q, u"\u0431\u0430\u043A\u0441\u043E\u0432"_q, u"\u0431\u0430\u043A\u0441\u044B"_q, u"\u0431\u0430\u043A\u0441\u0430\u0445"_q, u"dollar"_q, u"dollars"_q, u"buck"_q, u"bucks"_q });
		words(u"EUR"_q, { u"\u0435\u0432\u0440\u043E"_q, u"\u0454\u0432\u0440\u043E"_q, u"euro"_q, u"euros"_q });
		words(u"RUB"_q, { u"\u0440\u0443\u0431\u043B\u044C"_q, u"\u0440\u0443\u0431\u043B\u044F"_q, u"\u0440\u0443\u0431\u043B\u0435\u0439"_q, u"\u0440\u0443\u0431\u043B\u0438"_q, u"\u0440\u0443\u0431\u043B\u044F\u0445"_q, u"\u0440\u0443\u0431"_q, u"\u0440"_q, u"ruble"_q, u"rubles"_q, u"rouble"_q, u"roubles"_q });
		words(u"GBP"_q, { u"pound"_q, u"pounds"_q, u"quid"_q });
		words(u"KZT"_q, { u"\u0442\u0435\u043D\u0433\u0435"_q, u"tenge"_q });
		words(u"UAH"_q, { u"\u0433\u0440\u0438\u0432\u043D\u0430"_q, u"\u0433\u0440\u0438\u0432\u043D\u044B"_q, u"\u0433\u0440\u0438\u0432\u0435\u043D"_q, u"\u0433\u0440\u0438\u0432\u043D\u0430\u0445"_q, u"\u0433\u0440\u0438\u0432\u043D\u044F"_q, u"\u0433\u0440\u043D"_q, u"hryvnia"_q, u"hryvnias"_q });
		words(u"BYN"_q, { u"\u0431\u0443\u043D"_q });
		words(u"CNY"_q, { u"\u044E\u0430\u043D\u044C"_q, u"\u044E\u0430\u043D\u044F"_q, u"\u044E\u0430\u043D\u0435\u0439"_q, u"\u044E\u0430\u043D\u0438"_q, u"yuan"_q });
		words(u"JPY"_q, { u"\u0438\u0435\u043D\u0430"_q, u"\u0438\u0435\u043D\u044B"_q, u"\u0438\u0435\u043D"_q, u"\u0439\u0435\u043D\u0430"_q, u"\u0439\u0435\u043D"_q, u"yen"_q });
		words(u"TRY"_q, { u"\u043B\u0438\u0440\u0430"_q, u"\u043B\u0438\u0440\u044B"_q, u"\u043B\u0438\u0440"_q, u"\u043B\u0438\u0440\u0430\u0445"_q, u"lira"_q, u"liras"_q });
		words(u"PLN"_q, { u"\u0437\u043B\u043E\u0442\u044B\u0439"_q, u"\u0437\u043B\u043E\u0442\u044B\u0445"_q, u"zloty"_q });
		words(u"INR"_q, { u"\u0440\u0443\u043F\u0438\u044F"_q, u"\u0440\u0443\u043F\u0438\u0439"_q, u"rupee"_q, u"rupees"_q });
		words(u"ILS"_q, { u"\u0448\u0435\u043A\u0435\u043B\u044C"_q, u"\u0448\u0435\u043A\u0435\u043B\u0435\u0439"_q, u"shekel"_q, u"shekels"_q });
		words(u"CHF"_q, { u"\u0444\u0440\u0430\u043D\u043A"_q, u"\u0444\u0440\u0430\u043D\u043A\u043E\u0432"_q, u"franc"_q, u"francs"_q });
		words(u"AED"_q, { u"\u0434\u0438\u0440\u0445\u0430\u043C"_q, u"\u0434\u0438\u0440\u0445\u0430\u043C\u043E\u0432"_q, u"dirham"_q, u"dirhams"_q });
		words(u"THB"_q, { u"\u0431\u0430\u0442"_q, u"\u0431\u0430\u0442\u043E\u0432"_q, u"baht"_q });
		words(u"GEL"_q, { u"\u043B\u0430\u0440\u0438"_q, u"lari"_q });
		words(u"AMD"_q, { u"\u0434\u0440\u0430\u043C"_q, u"\u0434\u0440\u0430\u043C\u043E\u0432"_q, u"dram"_q, u"drams"_q });
		words(u"UZS"_q, { u"\u0441\u0443\u043C"_q, u"\u0441\u0443\u043C\u043E\u0432"_q });
		words(u"KGS"_q, { u"\u0441\u043E\u043C"_q, u"\u0441\u043E\u043C\u043E\u0432"_q, u"som"_q });
		words(u"BTC"_q, { u"\u0431\u0438\u0442\u043A\u043E\u0438\u043D"_q, u"\u0431\u0438\u0442\u043A\u043E\u0438\u043D\u0430"_q, u"\u0431\u0438\u0442\u043A\u043E\u0438\u043D\u043E\u0432"_q, u"\u0431\u0438\u0442\u043E\u043A"_q, u"bitcoin"_q, u"bitcoins"_q });
		words(u"ETH"_q, { u"\u044D\u0444\u0438\u0440\u0438\u0443\u043C"_q, u"\u044D\u0444\u0438\u0440\u0438\u0443\u043C\u0430"_q, u"ethereum"_q, u"ether"_q });
		words(u"TON"_q, { u"\u0442\u043E\u043D"_q, u"\u0442\u043E\u043D\u0430"_q, u"\u0442\u043E\u043D\u043E\u0432"_q, u"\u0442\u043E\u043D\u043A\u043E\u0438\u043D"_q, u"toncoin"_q, u"toncoins"_q, u"gram"_q, u"grams"_q });
		words(u"USDT"_q, { u"tether"_q });
		words(u"USDC"_q, {});
		words(u"SOL"_q, {});
		words(u"DOGE"_q, { u"dogecoin"_q });
		words(u"NOT"_q, { u"notcoin"_q });
		for (const auto &c : { u"AUD"_q, u"CAD"_q, u"HKD"_q, u"HUF"_q, u"KRW"_q, u"MXN"_q, u"NOK"_q, u"RON"_q, u"SAR"_q, u"SEK"_q, u"SGD"_q, u"DKK"_q, u"BRL"_q, u"VND"_q, u"AZN"_q, u"CZK"_q }) {
			m.words.insert(c.toLower(), c);
		}
		return m;
	}();
	return maps;
}

[[nodiscard]] QString ResolveCurrencyToken(const QString &raw) {
	if (raw.isEmpty()) {
		return {};
	}
	const auto &m = GetCurrencyMaps();
	if (raw.size() == 1) {
		if (const auto it = m.symbols.constFind(raw[0]); it != m.symbols.constEnd()) {
			return it.value();
		}
	}
	const auto upper = raw.toUpper();
	if (m.upperOnly.contains(upper) && raw != upper) {
		return {};
	}
	return m.words.value(NormalizeWord(raw));
}

[[nodiscard]] QString DefaultLocalCurrency() {
	const auto custom = Exd::String(kKeyTargetCurrency).trimmed().toUpper();
	if (!custom.isEmpty() && custom != u"AUTO"_q) {
		return custom;
	}
	const auto lang = Lang::LanguageIdOrDefault(Lang::Id()).toLower();
	if (lang.startsWith(u"ru"_q)) {
		return u"RUB"_q;
	}
	if (lang.startsWith(u"uk"_q)) {
		return u"UAH"_q;
	}
	return u"USD"_q;
}

[[nodiscard]] std::optional<QString> TryEvalCurrency(
		const QString &segment,
		Fn<void()> onRatesUpdated) {
	auto trimmed = segment.trimmed();
	if (trimmed.isEmpty()) {
		return std::nullopt;
	}

	// Split optional target: "<lhs> (to|in|в|во|у) <target>"
	static const QRegularExpression targetRe(
		u"^(.+?)\\s+(?:to|in|\u0432|\u0432\u043E|\u0443)\\s+([^\\s]+)$"_q,
		QRegularExpression::CaseInsensitiveOption);

	QString lhs = trimmed;
	QString targetCode;
	if (const auto tm = targetRe.match(trimmed); tm.hasMatch()) {
		const auto candTarget = ResolveCurrencyToken(tm.captured(2));
		if (!candTarget.isEmpty()) {
			lhs = tm.captured(1).trimmed();
			targetCode = candTarget;
		}
	}

	// Parse source currency from lhs: either prefix symbol ($100) or suffix token (100 usd, 100$)
	QString sourceCode;
	QString numPart;
	const auto &maps = GetCurrencyMaps();

	if (!lhs.isEmpty() && maps.symbols.contains(lhs[0])) {
		sourceCode = maps.symbols.value(lhs[0]);
		numPart = lhs.mid(1).trimmed();
	} else if (!lhs.isEmpty() && maps.symbols.contains(lhs[lhs.size() - 1])) {
		sourceCode = maps.symbols.value(lhs[lhs.size() - 1]);
		numPart = lhs.left(lhs.size() - 1).trimmed();
	} else {
		static const QRegularExpression suffixRe(u"^(.+?)\\s*([^\\s0-9.,)+\\-*/^]+)$"_q);
		if (const auto sm = suffixRe.match(lhs); sm.hasMatch()) {
			const auto cand = ResolveCurrencyToken(sm.captured(2));
			if (!cand.isEmpty()) {
				sourceCode = cand;
				numPart = sm.captured(1).trimmed();
			}
		}
	}

	if (sourceCode.isEmpty() || numPart.isEmpty()) {
		return std::nullopt;
	}
	const auto amount = EvalNumericValue(numPart);
	if (!amount) {
		return std::nullopt;
	}

	if (targetCode.isEmpty()) {
		targetCode = DefaultLocalCurrency();
		if (targetCode == sourceCode) {
			targetCode = (sourceCode == u"USD"_q) ? u"EUR"_q : u"USD"_q;
		}
	}
	if (targetCode == sourceCode) {
		return std::nullopt;
	}

	RequestRatesRefresh(std::move(onRatesUpdated));
	const auto &store = GetRatesStore();
	const auto fromUsd = store.usdPerUnit.value(sourceCode, 0.0);
	const auto toUsd = store.usdPerUnit.value(targetCode, 0.0);
	if (fromUsd <= 0.0 || toUsd <= 0.0) {
		return std::nullopt;
	}

	const auto converted = (*amount) * (fromUsd / toUsd);
	const auto isCrypto = IsCryptoCode(sourceCode) || IsCryptoCode(targetCode);
	const auto formatted = FormatNumber(converted, isCrypto ? -1 : 2, true);
	if (formatted.isEmpty()) {
		return std::nullopt;
	}
	const auto label = maps.labels.value(targetCode, targetCode);
	return formatted + QChar(0x00A0) + label;
}

// ============================================================================
// 4. Units Converter (Port of InlineUnits.java)
// ============================================================================

enum class UnitKind {
	Length,
	Mass,
	Volume,
	Area,
	Speed,
	Temperature,
	Duration,
};

struct UnitDef {
	QString code;
	QString label;
	QString cyrillicLabel;
	UnitKind kind = UnitKind::Length;
	double scale = 1.0;
	double offset = 0.0;
	QString counterpart;

	[[nodiscard]] double toBase(double v) const { return v * scale + offset; }
	[[nodiscard]] double fromBase(double b) const { return (b - offset) / scale; }
	[[nodiscard]] QString displayLabel(bool cyr) const { return cyr ? cyrillicLabel : label; }
};

struct UnitMaps {
	QHash<QString, UnitDef> defs;
	QHash<QString, QString> words;
};

[[nodiscard]] const UnitMaps &GetUnitMaps() {
	static const auto maps = [] {
		UnitMaps m;
		auto add = [&](
				const QString &code,
				const QString &label,
				const QString &cyr,
				UnitKind kind,
				double scale,
				double offset,
				const QString &counterpart,
				std::initializer_list<QString> aliases) {
			m.defs.insert(code, { code, label, cyr, kind, scale, offset, counterpart });
			for (const auto &w : aliases) {
				m.words.insert(NormalizeWord(w), code);
			}
		};

		add(u"mm"_q, u"mm"_q, u"\u043C\u043C"_q, UnitKind::Length, 0.001, 0.0, u"in"_q, { u"mm"_q, u"\u043C\u043C"_q, u"\u043C\u0438\u043B\u043B\u0438\u043C\u0435\u0442\u0440"_q, u"\u043C\u0438\u043B\u043B\u0438\u043C\u0435\u0442\u0440\u0430"_q, u"\u043C\u0438\u043B\u043B\u0438\u043C\u0435\u0442\u0440\u043E\u0432"_q, u"millimeter"_q, u"millimeters"_q });
		add(u"cm"_q, u"cm"_q, u"\u0441\u043C"_q, UnitKind::Length, 0.01, 0.0, u"in"_q, { u"cm"_q, u"\u0441\u043C"_q, u"\u0441\u0430\u043D\u0442\u0438\u043C\u0435\u0442\u0440"_q, u"\u0441\u0430\u043D\u0442\u0438\u043C\u0435\u0442\u0440\u0430"_q, u"\u0441\u0430\u043D\u0442\u0438\u043C\u0435\u0442\u0440\u043E\u0432"_q, u"centimeter"_q, u"centimeters"_q });
		add(u"m"_q, u"m"_q, u"\u043C"_q, UnitKind::Length, 1.0, 0.0, u"ft"_q, { u"m"_q, u"\u043C"_q, u"\u043C\u0435\u0442\u0440"_q, u"\u043C\u0435\u0442\u0440\u0430"_q, u"\u043C\u0435\u0442\u0440\u043E\u0432"_q, u"meter"_q, u"meters"_q });
		add(u"km"_q, u"km"_q, u"\u043A\u043C"_q, UnitKind::Length, 1000.0, 0.0, u"mi"_q, { u"km"_q, u"\u043A\u043C"_q, u"\u043A\u0438\u043B\u043E\u043C\u0435\u0442\u0440"_q, u"\u043A\u0438\u043B\u043E\u043C\u0435\u0442\u0440\u0430"_q, u"\u043A\u0438\u043B\u043E\u043C\u0435\u0442\u0440\u043E\u0432"_q, u"kilometer"_q, u"kilometers"_q });
		add(u"in"_q, u"in"_q, u"in"_q, UnitKind::Length, 0.0254, 0.0, u"cm"_q, { u"inch"_q, u"inches"_q, u"\u0434\u044E\u0439\u043C"_q, u"\u0434\u044E\u0439\u043C\u0430"_q, u"\u0434\u044E\u0439\u043C\u043E\u0432"_q });
		add(u"ft"_q, u"ft"_q, u"ft"_q, UnitKind::Length, 0.3048, 0.0, u"m"_q, { u"ft"_q, u"foot"_q, u"feet"_q, u"\u0444\u0443\u0442"_q, u"\u0444\u0443\u0442\u0430"_q, u"\u0444\u0443\u0442\u043E\u0432"_q });
		add(u"yd"_q, u"yd"_q, u"yd"_q, UnitKind::Length, 0.9144, 0.0, u"m"_q, { u"yd"_q, u"yard"_q, u"yards"_q, u"\u044F\u0440\u0434"_q, u"\u044F\u0440\u0434\u0430"_q, u"\u044F\u0440\u0434\u043E\u0432"_q });
		add(u"mi"_q, u"mi"_q, u"mi"_q, UnitKind::Length, 1609.344, 0.0, u"km"_q, { u"mi"_q, u"mile"_q, u"miles"_q, u"\u043C\u0438\u043B\u044F"_q, u"\u043C\u0438\u043B\u0438"_q, u"\u043C\u0438\u043B\u044C"_q });

		add(u"mg"_q, u"mg"_q, u"\u043C\u0433"_q, UnitKind::Mass, 1e-6, 0.0, QString(), { u"mg"_q, u"\u043C\u0433"_q, u"milligram"_q, u"milligrams"_q });
		add(u"g"_q, u"g"_q, u"\u0433"_q, UnitKind::Mass, 0.001, 0.0, u"oz"_q, { u"g"_q, u"\u0433"_q, u"\u0433\u0440"_q, u"\u0433\u0440\u0430\u043C\u043C"_q, u"\u0433\u0440\u0430\u043C\u043C\u0430"_q, u"\u0433\u0440\u0430\u043C\u043C\u043E\u0432"_q });
		add(u"kg"_q, u"kg"_q, u"\u043A\u0433"_q, UnitKind::Mass, 1.0, 0.0, u"lb"_q, { u"kg"_q, u"\u043A\u0433"_q, u"\u043A\u0438\u043B\u043E\u0433\u0440\u0430\u043C\u043C"_q, u"\u043A\u0438\u043B\u043E\u0433\u0440\u0430\u043C\u043C\u0430"_q, u"\u043A\u0438\u043B\u043E\u0433\u0440\u0430\u043C\u043C\u043E\u0432"_q, u"kilogram"_q, u"kilograms"_q, u"kilo"_q, u"kilos"_q });
		add(u"t"_q, u"t"_q, u"\u0442"_q, UnitKind::Mass, 1000.0, 0.0, u"lb"_q, { u"t"_q, u"\u0442"_q, u"\u0442\u043E\u043D\u043D\u0430"_q, u"\u0442\u043E\u043D\u043D\u044B"_q, u"\u0442\u043E\u043D\u043D"_q, u"tonne"_q, u"tonnes"_q });
		add(u"oz"_q, u"oz"_q, u"oz"_q, UnitKind::Mass, 0.028349523125, 0.0, u"g"_q, { u"oz"_q, u"ounce"_q, u"ounces"_q, u"\u0443\u043D\u0446\u0438\u044F"_q, u"\u0443\u043D\u0446\u0438\u0438"_q, u"\u0443\u043D\u0446\u0438\u0439"_q });
		add(u"lb"_q, u"lb"_q, u"lb"_q, UnitKind::Mass, 0.45359237, 0.0, u"kg"_q, { u"lb"_q, u"lbs"_q, u"pound"_q, u"pounds"_q, u"\u0444\u0443\u043D\u0442"_q, u"\u0444\u0443\u043D\u0442\u0430"_q, u"\u0444\u0443\u043D\u0442\u043E\u0432"_q });

		add(u"ml"_q, u"ml"_q, u"\u043C\u043B"_q, UnitKind::Volume, 0.001, 0.0, u"floz"_q, { u"ml"_q, u"\u043C\u043B"_q, u"\u043C\u0438\u043B\u043B\u0438\u043B\u0438\u0442\u0440"_q, u"\u043C\u0438\u043B\u043B\u0438\u043B\u0438\u0442\u0440\u043E\u0432"_q, u"milliliter"_q, u"milliliters"_q });
		add(u"l"_q, u"l"_q, u"\u043B"_q, UnitKind::Volume, 1.0, 0.0, u"gal"_q, { u"l"_q, u"\u043B"_q, u"\u043B\u0438\u0442\u0440"_q, u"\u043B\u0438\u0442\u0440\u0430"_q, u"\u043B\u0438\u0442\u0440\u043E\u0432"_q, u"liter"_q, u"liters"_q, u"litre"_q, u"litres"_q });
		add(u"floz"_q, u"fl oz"_q, u"fl oz"_q, UnitKind::Volume, 0.0295735295625, 0.0, u"ml"_q, { u"floz"_q, u"fl oz"_q });
		add(u"gal"_q, u"gal"_q, u"gal"_q, UnitKind::Volume, 3.785411784, 0.0, u"l"_q, { u"gal"_q, u"gallon"_q, u"gallons"_q, u"\u0433\u0430\u043B\u043B\u043E\u043D"_q, u"\u0433\u0430\u043B\u043B\u043E\u043D\u043E\u0432"_q });

		add(u"m2"_q, u"m\u00B2"_q, u"\u043C\u00B2"_q, UnitKind::Area, 1.0, 0.0, u"ft2"_q, { u"m2"_q, u"m\u00B2"_q, u"\u043C2"_q, u"\u043C\u00B2"_q, u"sqm"_q });
		add(u"km2"_q, u"km\u00B2"_q, u"\u043A\u043C\u00B2"_q, UnitKind::Area, 1e6, 0.0, u"mi2"_q, { u"km2"_q, u"km\u00B2"_q, u"\u043A\u043C2"_q, u"\u043A\u043C\u00B2"_q });
		add(u"ha"_q, u"ha"_q, u"\u0433\u0430"_q, UnitKind::Area, 1e4, 0.0, u"acre"_q, { u"ha"_q, u"\u0433\u0430"_q, u"\u0433\u0435\u043A\u0442\u0430\u0440"_q, u"\u0433\u0435\u043A\u0442\u0430\u0440\u043E\u0432"_q, u"hectare"_q, u"hectares"_q });
		add(u"ft2"_q, u"ft\u00B2"_q, u"ft\u00B2"_q, UnitKind::Area, 0.09290304, 0.0, u"m2"_q, { u"ft2"_q, u"ft\u00B2"_q, u"sqft"_q });
		add(u"mi2"_q, u"mi\u00B2"_q, u"mi\u00B2"_q, UnitKind::Area, 2589988.110336, 0.0, u"km2"_q, { u"mi2"_q, u"mi\u00B2"_q });
		add(u"acre"_q, u"ac"_q, u"ac"_q, UnitKind::Area, 4046.8564224, 0.0, u"ha"_q, { u"ac"_q, u"acre"_q, u"acres"_q, u"\u0430\u043A\u0440"_q, u"\u0430\u043A\u0440\u043E\u0432"_q });

		add(u"kmh"_q, u"km/h"_q, u"\u043A\u043C/\u0447"_q, UnitKind::Speed, 1.0 / 3.6, 0.0, u"mph"_q, { u"kmh"_q, u"kph"_q, u"km/h"_q, u"\u043A\u043C/\u0447"_q });
		add(u"ms"_q, u"m/s"_q, u"\u043C/\u0441"_q, UnitKind::Speed, 1.0, 0.0, u"kmh"_q, { u"mps"_q, u"m/s"_q, u"\u043C/\u0441"_q });
		add(u"mph"_q, u"mph"_q, u"mph"_q, UnitKind::Speed, 0.44704, 0.0, u"kmh"_q, { u"mph"_q });
		add(u"knot"_q, u"kn"_q, u"\u0443\u0437"_q, UnitKind::Speed, 1852.0 / 3600.0, 0.0, u"kmh"_q, { u"knot"_q, u"knots"_q, u"\u0443\u0437\u0435\u043B"_q, u"\u0443\u0437\u043B\u043E\u0432"_q });

		add(u"C"_q, u"\u00B0C"_q, u"\u00B0C"_q, UnitKind::Temperature, 1.0, 273.15, u"F"_q, { u"c"_q, u"\u0441"_q, u"\u00B0c"_q, u"\u00B0\u0441"_q, u"\u2103"_q, u"celsius"_q, u"\u0446\u0435\u043B\u044C\u0441\u0438\u0439"_q, u"\u0446\u0435\u043B\u044C\u0441\u0438\u044F"_q });
		add(u"F"_q, u"\u00B0F"_q, u"\u00B0F"_q, UnitKind::Temperature, 5.0 / 9.0, 273.15 - 160.0 / 9.0, u"C"_q, { u"f"_q, u"\u0444"_q, u"\u00B0f"_q, u"\u00B0\u0444"_q, u"\u2109"_q, u"fahrenheit"_q, u"\u0444\u0430\u0440\u0435\u043D\u0433\u0435\u0439\u0442"_q, u"\u0444\u0430\u0440\u0435\u043D\u0433\u0435\u0439\u0442\u0430"_q });
		add(u"K"_q, u"K"_q, u"K"_q, UnitKind::Temperature, 1.0, 0.0, u"C"_q, { u"k"_q, u"\u043A"_q, u"kelvin"_q, u"kelvins"_q, u"\u043A\u0435\u043B\u044C\u0432\u0438\u043D"_q, u"\u043A\u0435\u043B\u044C\u0432\u0438\u043D\u043E\u0432"_q });

		add(u"msec"_q, u"ms"_q, u"\u043C\u0441"_q, UnitKind::Duration, 0.001, 0.0, QString(), { u"ms"_q, u"\u043C\u0441"_q, u"millisecond"_q, u"milliseconds"_q });
		add(u"s"_q, u"s"_q, u"\u0441"_q, UnitKind::Duration, 1.0, 0.0, QString(), { u"s"_q, u"sec"_q, u"secs"_q, u"second"_q, u"seconds"_q, u"\u0441\u0435\u043A"_q, u"\u0441\u0435\u043A\u0443\u043D\u0434"_q, u"\u0441\u0435\u043A\u0443\u043D\u0434\u044B"_q });
		add(u"min"_q, u"min"_q, u"\u043C\u0438\u043D"_q, UnitKind::Duration, 60.0, 0.0, QString(), { u"min"_q, u"mins"_q, u"minute"_q, u"minutes"_q, u"\u043C\u0438\u043D"_q, u"\u043C\u0438\u043D\u0443\u0442"_q, u"\u043C\u0438\u043D\u0443\u0442\u044B"_q, u"\u0445\u0432"_q });
		add(u"h"_q, u"h"_q, u"\u0447"_q, UnitKind::Duration, 3600.0, 0.0, QString(), { u"h"_q, u"hr"_q, u"hrs"_q, u"hour"_q, u"hours"_q, u"\u0447"_q, u"\u0447\u0430\u0441"_q, u"\u0447\u0430\u0441\u0430"_q, u"\u0447\u0430\u0441\u043E\u0432"_q });
		add(u"d"_q, u"d"_q, u"\u0434"_q, UnitKind::Duration, 86400.0, 0.0, QString(), { u"d"_q, u"day"_q, u"days"_q, u"\u0434"_q, u"\u0434\u043D"_q, u"\u0434\u0435\u043D\u044C"_q, u"\u0434\u043D\u044F"_q, u"\u0434\u043D\u0435\u0439"_q, u"\u0441\u0443\u0442"_q });
		add(u"w"_q, u"w"_q, u"\u043D\u0435\u0434"_q, UnitKind::Duration, 604800.0, 0.0, QString(), { u"w"_q, u"wk"_q, u"week"_q, u"weeks"_q, u"\u043D\u0435\u0434"_q, u"\u043D\u0435\u0434\u0435\u043B\u044C"_q });
		add(u"mo"_q, u"mo"_q, u"\u043C\u0435\u0441"_q, UnitKind::Duration, 2592000.0, 0.0, QString(), { u"mo"_q, u"month"_q, u"months"_q, u"\u043C\u0435\u0441"_q, u"\u043C\u0435\u0441\u044F\u0446\u0435\u0432"_q });
		add(u"y"_q, u"y"_q, u"\u0433."_q, UnitKind::Duration, 31536000.0, 0.0, QString(), { u"y"_q, u"yr"_q, u"yrs"_q, u"year"_q, u"years"_q, u"\u0433\u043E\u0434"_q, u"\u0433\u043E\u0434\u0430"_q, u"\u043B\u0435\u0442"_q });

		return m;
	}();
	return maps;
}

[[nodiscard]] std::optional<UnitDef> ResolveUnit(const QString &raw) {
	const auto &m = GetUnitMaps();
	const auto code = m.words.value(NormalizeWord(raw.trimmed()));
	if (code.isEmpty()) {
		return std::nullopt;
	}
	return m.defs.value(code);
}

[[nodiscard]] std::optional<QString> FormatDurationBreakdown(double value, const UnitDef &unit, bool cyr) {
	const auto seconds = value * unit.scale;
	const auto absSec = std::abs(seconds);
	if (!std::isfinite(absSec) || absSec >= 1e12 || absSec < 60.0) {
		return std::nullopt;
	}
	const auto &defs = GetUnitMaps().defs;
	const QStringList order = { u"d"_q, u"h"_q, u"min"_q, u"s"_q };
	auto left = static_cast<int64>(std::llround(absSec));
	QStringList parts;
	QString onlyCode;
	for (const auto &code : order) {
		const auto &d = defs[code];
		const auto sc = static_cast<int64>(d.scale);
		const auto cnt = left / sc;
		if (cnt > 0) {
			left -= cnt * sc;
			onlyCode = code;
			parts.push_back(QString::number(cnt) + QChar(0x00A0) + d.displayLabel(cyr));
		}
	}
	if (parts.isEmpty() || (parts.size() == 1 && onlyCode == unit.code)) {
		return std::nullopt;
	}
	return (seconds < 0.0 ? u"-"_q : QString()) + parts.join(' ');
}

[[nodiscard]] std::optional<QString> TryEvalUnits(const QString &segment) {
	const auto trimmed = segment.trimmed();
	if (trimmed.isEmpty()) {
		return std::nullopt;
	}

	static const QRegularExpression targetRe(
		u"^(.+?)\\s+(?:to|in|\u0432|\u0432\u043E|\u0443)\\s+([^\\s]+(?:\\s+oz)?)$"_q,
		QRegularExpression::CaseInsensitiveOption);

	QString lhs = trimmed;
	std::optional<UnitDef> targetUnit;
	if (const auto tm = targetRe.match(trimmed); tm.hasMatch()) {
		if (auto u = ResolveUnit(tm.captured(2))) {
			lhs = tm.captured(1).trimmed();
			targetUnit = u;
		}
	}

	static const QRegularExpression srcRe(u"^(.+?)\\s*([^\\s\\d.,)+\\-*/^]+(?:/[^\\s\\d.,)+\\-*/^]+)?)$"_q);
	const auto sm = srcRe.match(lhs);
	if (!sm.hasMatch()) {
		return std::nullopt;
	}
	const auto numPart = sm.captured(1).trimmed();
	const auto unitToken = sm.captured(2).trimmed();
	const auto srcUnit = ResolveUnit(unitToken);
	if (!srcUnit) {
		return std::nullopt;
	}
	const auto amount = EvalNumericValue(numPart);
	if (!amount) {
		return std::nullopt;
	}

	const auto cyr = IsCyrillicLocale();
	if (targetUnit) {
		if (targetUnit->kind != srcUnit->kind || targetUnit->code == srcUnit->code) {
			return std::nullopt;
		}
		const auto converted = targetUnit->fromBase(srcUnit->toBase(*amount));
		const auto formatted = FormatNumber(converted, 2, true);
		if (formatted.isEmpty()) {
			return std::nullopt;
		}
		return formatted + QChar(0x00A0) + targetUnit->displayLabel(cyr);
	}

	// Implicit conversion
	if (srcUnit->kind == UnitKind::Duration) {
		return FormatDurationBreakdown(*amount, *srcUnit, cyr);
	}

	const auto &defs = GetUnitMaps().defs;
	const auto imperial = IsImperialSystem();
	// Try rescaling inside the user's preferred system first (e.g. 1500 m -> 1.5 km)
	auto pickRescale = [&](const QStringList &ladder) -> std::optional<UnitDef> {
		if (!ladder.contains(srcUnit->code)) {
			return std::nullopt;
		}
		const auto baseAbs = std::abs(srcUnit->toBase(*amount));
		for (auto i = int(ladder.size()) - 1; i >= 0; --i) {
			const auto &code = ladder[i];
			if (code == srcUnit->code) {
				continue;
			}
			const auto &cand = defs[code];
			const auto v = cand.fromBase(baseAbs);
			if (v >= 0.1 && v < 1000.0) {
				return cand;
			}
		}
		return std::nullopt;
	};

	std::optional<UnitDef> implicitTarget;
	if (!imperial) {
		if (auto r = pickRescale({ u"mm"_q, u"cm"_q, u"m"_q, u"km"_q })) implicitTarget = r;
		else if (auto r = pickRescale({ u"mg"_q, u"g"_q, u"kg"_q, u"t"_q })) implicitTarget = r;
		else if (auto r = pickRescale({ u"ml"_q, u"l"_q })) implicitTarget = r;
	} else {
		if (auto r = pickRescale({ u"in"_q, u"ft"_q, u"mi"_q })) implicitTarget = r;
		else if (auto r = pickRescale({ u"oz"_q, u"lb"_q })) implicitTarget = r;
		else if (auto r = pickRescale({ u"floz"_q, u"gal"_q })) implicitTarget = r;
	}

	if (!implicitTarget && !srcUnit->counterpart.isEmpty()) {
		implicitTarget = defs.value(srcUnit->counterpart);
	}
	if (!implicitTarget || implicitTarget->code.isEmpty()) {
		return std::nullopt;
	}
	const auto converted = implicitTarget->fromBase(srcUnit->toBase(*amount));
	const auto formatted = FormatNumber(converted, 2, true);
	if (formatted.isEmpty()) {
		return std::nullopt;
	}
	return formatted + QChar(0x00A0) + implicitTarget->displayLabel(cyr);
}

// ============================================================================
// 5. Ghost Overlay Widget & InputField Attachment
// ============================================================================

class GhostOverlay final : public QWidget {
public:
	explicit GhostOverlay(QTextEdit *edit)
	: QWidget(edit->viewport())
	, _edit(edit) {
		setAttribute(Qt::WA_TransparentForMouseEvents);
		setAttribute(Qt::WA_NoSystemBackground);
		setAttribute(Qt::WA_TranslucentBackground);
		hide();
	}

	void setSuggestion(const QString &ghostText) {
		if (_ghostText == ghostText) {
			return;
		}
		_ghostText = ghostText;
		if (_ghostText.isEmpty()) {
			hide();
		} else {
			syncGeometry();
			show();
			raise();
			update();
		}
	}

	void syncGeometry() {
		if (!_edit || !_edit->viewport()) {
			return;
		}
		const auto rect = _edit->viewport()->rect();
		if (geometry() != rect) {
			setGeometry(rect);
		}
		if (!_ghostText.isEmpty()) {
			update();
		}
	}

protected:
	void paintEvent(QPaintEvent *) override {
		if (_ghostText.isEmpty() || !_edit) {
			return;
		}
		const auto cursorRect = _edit->cursorRect();
		QPainter p(this);
		auto hq = PainterHighQualityEnabler(p);
		p.setFont(_edit->font());

		const auto fm = QFontMetrics(_edit->font());
		const auto tokens = Exd::Md3::CurrentSurfaceTokens();
		const auto x = cursorRect.right() + 4;
		const auto padX = 8;
		const auto pillH = std::max(fm.height() + 4, cursorRect.height());
		const auto pillTop = cursorRect.top() + (cursorRect.height() - pillH) / 2;
		const auto tabText = u"Tab"_q;
		const auto tabW = st::semiboldFont->width(tabText) + 10;
		const auto maxPillW = width() - x - 6;
		if (maxPillW <= tabW + padX * 2 + 12) {
			return;
		}
		const auto textAvail = maxPillW - padX * 2 - tabW - 8;
		const auto elided = fm.elidedText(_ghostText, Qt::ElideRight, textAvail);
		const auto textW = fm.horizontalAdvance(elided);
		const auto pillW = std::min(maxPillW, padX + textW + 6 + tabW + 6);
		const auto pillRect = QRectF(x, pillTop, pillW, pillH);

		auto bg = tokens.primaryContainer;
		bg.setAlpha(215);
		const auto radius = pillH / 2.;
		Exd::Md3::PaintSquircle(p, pillRect, bg, radius, 0.65);

		p.setFont(_edit->font());
		p.setPen(tokens.onPrimaryContainer);
		const auto baseline = pillTop + fm.ascent() + std::max(0, (pillH - fm.height()) / 2);
		p.drawText(x + padX, baseline, elided);

		const auto tabH = std::max(14, pillH - 6);
		const auto tabRect = QRectF(
			pillRect.right() - tabW - 5,
			pillTop + (pillH - tabH) / 2.,
			tabW,
			tabH);
		Exd::Md3::PaintSquircle(p, tabRect, tokens.primary, tabH / 2., 0.65);
		p.setFont(st::semiboldFont);
		p.setPen(tokens.onPrimary);
		p.drawText(tabRect, Qt::AlignCenter, tabText);
	}

private:
	QPointer<QTextEdit> _edit;
	QString _ghostText;
};

struct FieldMathState {
	QPointer<QTextEdit> edit;
	QPointer<GhostOverlay> overlay;
	std::optional<Suggestion> current;
	int suppressedAt = -1;
	int undoStart = -1;
	int undoEnd = -1;
	QString undoOriginal;
	bool internalEdit = false;

	void clearUndo() {
		undoStart = -1;
		undoEnd = -1;
		undoOriginal.clear();
	}

	void refresh() {
		if (!edit || !overlay) {
			return;
		}
		if (!Enabled() || !edit->hasFocus()) {
			current.reset();
			overlay->setSuggestion(QString());
			return;
		}
		const auto cursor = edit->textCursor();
		if (cursor.hasSelection()) {
			current.reset();
			overlay->setSuggestion(QString());
			return;
		}
		const auto pos = cursor.position();
		if (pos == suppressedAt) {
			current.reset();
			overlay->setSuggestion(QString());
			return;
		}
		suppressedAt = -1;
		const auto text = edit->toPlainText();
		const auto weakOverlay = overlay;
		current = EvaluateAt(text, pos, [=] {
			if (weakOverlay) {
				QMetaObject::invokeMethod(weakOverlay, [=] {
					if (weakOverlay) {
						refresh();
					}
				}, Qt::QueuedConnection);
			}
		});
		if (!current) {
			overlay->setSuggestion(QString());
			return;
		}
		if (!BoolDefaultTrue(kKeyGhostPreview)) {
			overlay->setSuggestion(QString());
			return;
		}
		const auto prefix = Exd::Bool(kKeyReplaceExpr) ? u" -> "_q : QString();
		overlay->setSuggestion(prefix + current->insertText);
	}

	bool commit() {
		if (!current || !edit) {
			return false;
		}
		auto cursor = edit->textCursor();
		if (cursor.hasSelection() || cursor.position() != current->insertAt) {
			return false;
		}
		const auto s = *current;
		const auto replaceMode = Exd::Bool(kKeyReplaceExpr);
		internalEdit = true;
		if (replaceMode) {
			const auto plain = edit->toPlainText();
			undoOriginal = plain.mid(s.exprStart, s.insertAt - s.exprStart);
			cursor.setPosition(s.exprStart);
			cursor.setPosition(s.insertAt, QTextCursor::KeepAnchor);
			cursor.insertText(s.value);
			undoStart = s.exprStart;
			undoEnd = s.exprStart + s.value.size();
		} else {
			undoOriginal.clear();
			cursor.insertText(s.insertText);
			undoStart = s.insertAt;
			undoEnd = s.insertAt + s.insertText.size();
		}
		edit->setTextCursor(cursor);
		internalEdit = false;
		current.reset();
		if (overlay) {
			overlay->setSuggestion(QString());
		}
		return true;
	}

	bool undoLast() {
		if (undoStart < 0 || !edit) {
			return false;
		}
		auto cursor = edit->textCursor();
		if (cursor.hasSelection() || cursor.position() != undoEnd) {
			clearUndo();
			return false;
		}
		internalEdit = true;
		cursor.setPosition(undoStart);
		cursor.setPosition(undoEnd, QTextCursor::KeepAnchor);
		if (!undoOriginal.isEmpty()) {
			cursor.insertText(undoOriginal);
		} else {
			cursor.removeSelectedText();
		}
		edit->setTextCursor(cursor);
		internalEdit = false;
		clearUndo();
		refresh();
		return true;
	}
};

} // namespace

bool Enabled() {
	return Exd::Bool(kKeyEnabled);
}

std::optional<Suggestion> EvaluateAt(
		const QString &text,
		int cursorPosition,
		Fn<void()> onRatesUpdated,
		bool ignoreSwitches) {
	if (!ignoreSwitches && !Enabled()) {
		return std::nullopt;
	}
	if (cursorPosition < 2 || cursorPosition > text.size() || text[cursorPosition - 1] != '=') {
		return std::nullopt;
	}
	const auto equalsIndex = cursorPosition - 1;
	auto start = std::max(0, equalsIndex - 96);
	for (auto i = equalsIndex - 1; i >= start; --i) {
		const auto ch = text[i];
		if (ch == '\n' || ch == '=') {
			start = i + 1;
			break;
		}
	}
	while (start < equalsIndex && text[start].isSpace()) {
		++start;
	}
	if (start >= equalsIndex) {
		return std::nullopt;
	}
	const auto segment = text.mid(start, equalsIndex - start).trimmed();
	if (segment.isEmpty()) {
		return std::nullopt;
	}

	const auto makeResult = [&](const QString &val) -> std::optional<Suggestion> {
		if (val.isEmpty()) {
			return std::nullopt;
		}
		const auto needSpace = u" "_q;
		return Suggestion{
			.exprStart = start,
			.insertAt = cursorPosition,
			.value = val,
			.insertText = needSpace + val,
		};
	};

	if (ignoreSwitches || Exd::Bool(kKeyTimeZones)) {
		if (const auto r = TryEvalTime(segment)) {
			return makeResult(*r);
		}
	}
	if (ignoreSwitches || Exd::Bool(kKeyCurrency) || BoolDefaultTrue(kKeyCrypto)) {
		if (const auto r = TryEvalCurrency(segment, onRatesUpdated)) {
			if (!ignoreSwitches) {
				const auto upper = segment.toUpper();
				const auto hasCrypto = upper.contains(u"BTC"_q)
					|| upper.contains(u"ETH"_q)
					|| upper.contains(u"SOL"_q)
					|| upper.contains(u"TON"_q)
					|| upper.contains(u"USDT"_q)
					|| upper.contains(u"USDC"_q)
					|| upper.contains(u"BNB"_q)
					|| upper.contains(u"DOGE"_q)
					|| upper.contains(u"XRP"_q)
					|| upper.contains(u"LTC"_q);
				if (hasCrypto && !BoolDefaultTrue(kKeyCrypto)) {
					return std::nullopt;
				}
				if (!hasCrypto && !Exd::Bool(kKeyCurrency)) {
					return std::nullopt;
				}
			}
			return makeResult(*r);
		}
	}
	if (ignoreSwitches || Exd::Bool(kKeyUnits)) {
		if (const auto r = TryEvalUnits(segment)) {
			return makeResult(*r);
		}
	}
	if (ignoreSwitches || Exd::Bool(kKeyCalculator)) {
		MathParser parser(segment, Exd::Bool(kKeyDegrees));
		const auto res = parser.parse();
		if (res.valid && res.hadOperation) {
			const auto formatted = FormatNumber(res.value, -1, true);
			if (!formatted.isEmpty()) {
				return makeResult(formatted);
			}
		}
	}
	return std::nullopt;
}

void AttachToField(not_null<Ui::InputField*> field) {
	const auto raw = field->rawTextEdit().get();
	if (!raw || !raw->viewport()) {
		return;
	}
	const auto state = field->lifetime().make_state<FieldMathState>();
	state->edit = raw;
	state->overlay = new GhostOverlay(raw);

	field->changes(
	) | rpl::on_next([=] {
		if (!state->internalEdit) {
			state->clearUndo();
			state->refresh();
		}
	}, field->lifetime());

	base::qt_signal_producer(
		raw,
		&QTextEdit::cursorPositionChanged
	) | rpl::on_next([=] {
		if (!state->internalEdit) {
			state->refresh();
		}
	}, field->lifetime());

	if (const auto sb = raw->verticalScrollBar()) {
		base::qt_signal_producer(
			sb,
			&QScrollBar::valueChanged
		) | rpl::on_next([=] {
			if (state->overlay) {
				state->overlay->syncGeometry();
			}
		}, field->lifetime());
	}

	base::install_event_filter(field, raw->viewport(), [=](not_null<QEvent*> e) {
		if (e->type() == QEvent::Resize && state->overlay) {
			state->overlay->syncGeometry();
		}
		return base::EventFilterResult::Continue;
	});

	base::install_event_filter(field, raw, [=](not_null<QEvent*> e) {
		using Result = base::EventFilterResult;
		if (e->type() == QEvent::FocusOut) {
			state->current.reset();
			if (state->overlay) {
				state->overlay->setSuggestion(QString());
			}
			return Result::Continue;
		}
		if (e->type() == QEvent::FocusIn) {
			state->refresh();
			return Result::Continue;
		}
		if (e->type() != QEvent::KeyPress) {
			return Result::Continue;
		}
		const auto k = static_cast<QKeyEvent*>(e.get());
		const auto key = k->key();
		const auto mods = k->modifiers();

		if (state->current && mods == Qt::NoModifier) {
			if (key == Qt::Key_Tab || key == Qt::Key_Space) {
				if (state->commit()) {
					return Result::Cancel;
				}
			} else if (key == Qt::Key_Escape) {
				state->suppressedAt = state->current->insertAt;
				state->current.reset();
				if (state->overlay) {
					state->overlay->setSuggestion(QString());
				}
				return Result::Cancel;
			}
		}
		if (key == Qt::Key_Backspace && mods == Qt::NoModifier && state->undoStart >= 0) {
			if (state->undoLast()) {
				return Result::Cancel;
			}
		}
		return Result::Continue;
	});
}

void SetupSettingsInline(
		not_null<Ui::VerticalLayout*> container,
		not_null<Window::SessionController*> controller) {
	const auto isRu = IsCyrillicLocale();
	const auto weakController = base::make_weak(controller);

	Exd::Md3::AddHeroHeader(
		container,
		isRu ? u"\u041C\u0433\u043D\u043E\u0432\u0435\u043D\u043D\u044B\u0435 \u0432\u044B\u0447\u0438\u0441\u043B\u0435\u043D\u0438\u044F"_q : u"Instant Inline Evaluator"_q,
		isRu ? u"\u041C\u0430\u0442\u0435\u043C\u0430\u0442\u0438\u043A\u0430, \u0432\u0430\u043B\u044E\u0442\u044B, \u0435\u0434\u0438\u043D\u0438\u0446\u044B \u0438 \u0447\u0430\u0441\u043E\u0432\u044B\u0435 \u043F\u043E\u044F\u0441\u0430 \u043F\u043E '=' "_q.trimmed() : u"Math, currencies, units and timezones after '=' "_q.trimmed(),
		&st::exdIconChats,
		u"MD3"_q);

	const auto masterCard = Exd::Md3::AddCard(container);
	Exd::Md3::AddCardToggle(
		masterCard,
		isRu ? u"\u0412\u043A\u043B\u044E\u0447\u0438\u0442\u044C \u043F\u043E\u0434\u0441\u043A\u0430\u0437\u043A\u0438 \u043F\u043E '=' "_q.trimmed() : u"Enable inline results on '=' "_q.trimmed(),
		Exd::Bool(kKeyEnabled),
		[](bool value) {
			Exd::Config::Instance().setBool(kKeyEnabled, value);
			Exd::Config::Instance().setBool(u"inline_math"_q, value);
		});

	Exd::Md3::AddSectionLabel(container, isRu ? u"\u0420\u0435\u0436\u0438\u043C\u044B"_q : u"Modules"_q);
	const auto modulesCard = Exd::Md3::AddCard(container);
	Exd::Md3::AddCardToggle(
		modulesCard,
		isRu ? u"\u041A\u0430\u043B\u044C\u043A\u0443\u043B\u044F\u0442\u043E\u0440 (250*14=, sqrt(144)=)"_q : u"Calculator (250*14=, sqrt(144)=)"_q,
		Exd::Bool(kKeyCalculator),
		[](bool value) { Exd::Config::Instance().setBool(kKeyCalculator, value); });
	Exd::Md3::AddCardToggle(
		modulesCard,
		isRu ? u"\u0415\u0434\u0438\u043D\u0438\u0446\u044B \u0438\u0437\u043C\u0435\u0440\u0435\u043D\u0438\u044F (10 km to mi=, 30c=)"_q : u"Unit conversions (10 km to mi=, 30c=)"_q,
		Exd::Bool(kKeyUnits),
		[](bool value) { Exd::Config::Instance().setBool(kKeyUnits, value); });
	Exd::Md3::AddCardToggle(
		modulesCard,
		isRu ? u"\u0412\u0430\u043B\u044E\u0442\u044B (100 usd in rub=)"_q : u"Currencies (100 usd in rub=)"_q,
		Exd::Bool(kKeyCurrency),
		[](bool value) { Exd::Config::Instance().setBool(kKeyCurrency, value); });
	Exd::Md3::AddCardToggle(
		modulesCard,
		isRu ? u"\u041A\u0440\u0438\u043F\u0442\u043E\u0432\u0430\u043B\u044E\u0442\u044B (10 ton=, 0.1 btc=)"_q : u"Crypto (10 ton=, 0.1 btc=)"_q,
		BoolDefaultTrue(kKeyCrypto),
		[](bool value) { Exd::Config::Instance().setBool(kKeyCrypto, value); });
	Exd::Md3::AddCardToggle(
		modulesCard,
		isRu ? u"\u0427\u0430\u0441\u043E\u0432\u044B\u0435 \u043F\u043E\u044F\u0441\u0430 (18:00 msk to utc=, now in tokyo=)"_q : u"Time zones (18:00 msk to utc=, now in tokyo=)"_q,
		Exd::Bool(kKeyTimeZones),
		[](bool value) { Exd::Config::Instance().setBool(kKeyTimeZones, value); });

	Exd::Md3::AddSectionLabel(container, isRu ? u"\u041F\u0430\u0440\u0430\u043C\u0435\u0442\u0440\u044B"_q : u"Options"_q);
	const auto optionsCard = Exd::Md3::AddCard(container);
	Exd::Md3::AddCardToggle(
		optionsCard,
		isRu ? u"\u0422\u0440\u0438\u0433\u043E\u043D\u043E\u043C\u0435\u0442\u0440\u0438\u044F \u0432 \u0433\u0440\u0430\u0434\u0443\u0441\u0430\u0445 (deg / rad)"_q : u"Use degrees for trigonometry (deg / rad)"_q,
		Exd::Bool(kKeyDegrees),
		[](bool value) { Exd::Config::Instance().setBool(kKeyDegrees, value); });
	Exd::Md3::AddCardToggle(
		optionsCard,
		isRu ? u"\u0420\u0430\u0437\u0434\u0435\u043B\u044F\u0442\u044C \u0440\u0430\u0437\u0440\u044F\u0434\u044B \u0442\u044B\u0441\u044F\u0447"_q : u"Group thousands in results"_q,
		Exd::Bool(kKeyGrouping),
		[](bool value) { Exd::Config::Instance().setBool(kKeyGrouping, value); });
	Exd::Md3::AddCardToggle(
		optionsCard,
		isRu ? u"\u041F\u0440\u0438\u0437\u0440\u0430\u0447\u043D\u0430\u044F \u043F\u043E\u0434\u0441\u043A\u0430\u0437\u043A\u0430 \u043F\u0440\u0438 \u0432\u0432\u043E\u0434\u0435"_q : u"Ghost preview while typing"_q,
		BoolDefaultTrue(kKeyGhostPreview),
		[](bool value) { Exd::Config::Instance().setBool(kKeyGhostPreview, value); });
	Exd::Md3::AddCardToggle(
		optionsCard,
		isRu ? u"\u0417\u0430\u043C\u0435\u043D\u044F\u0442\u044C \u0432\u044B\u0440\u0430\u0436\u0435\u043D\u0438\u0435 \u0432\u043C\u0435\u0441\u0442\u043E \u0434\u043E\u043F\u0438\u0441\u044B\u0432\u0430\u043D\u0438\u044F"_q : u"Replace expression instead of appending"_q,
		Exd::Bool(kKeyReplaceExpr),
		[](bool value) { Exd::Config::Instance().setBool(kKeyReplaceExpr, value); });

	const auto measureName = [=](int mode) -> QString {
		if (isRu) {
			if (mode == 1) return u"\u041C\u0435\u0442\u0440\u0438\u0447\u0435\u0441\u043A\u0430\u044F"_q;
			if (mode == 2) return u"\u0418\u043C\u043F\u0435\u0440\u0441\u043A\u0430\u044F"_q;
			return u"\u0410\u0432\u0442\u043E"_q;
		}
		if (mode == 1) return u"Metric"_q;
		if (mode == 2) return u"Imperial"_q;
		return u"Auto"_q;
	};
	const auto measureWrap = optionsCard->add(object_ptr<Ui::VerticalLayout>(optionsCard));
	const auto weakMeasure = QPointer<Ui::VerticalLayout>(measureWrap);
	const auto rebuildMeasure = optionsCard->lifetime().make_state<Fn<void()>>();
	*rebuildMeasure = [=] {
		if (!weakMeasure) return;
		weakMeasure->clear();
		const auto mode = Exd::Int(kKeyMeasureSystem);
		Exd::Md3::AddCardRow(
			weakMeasure,
			isRu ? u"\u0421\u0438\u0441\u0442\u0435\u043C\u0430 \u043C\u0435\u0440"_q : u"Measurement system"_q,
			isRu ? u"\u041D\u0430\u0436\u043C\u0438\u0442\u0435 \u0434\u043B\u044F \u043F\u0435\u0440\u0435\u043A\u043B\u044E\u0447\u0435\u043D\u0438\u044F"_q : u"Click to cycle target units"_q,
			[=] {
				Exd::Config::Instance().setInt(kKeyMeasureSystem, (Exd::Int(kKeyMeasureSystem) + 1) % 3);
				if (weakMeasure && *rebuildMeasure) (*rebuildMeasure)();
			},
			measureName(mode));
		if (const auto card = weakMeasure->parentWidget()
			; card && card->width() > 0) {
			weakMeasure->resizeToWidth(card->width());
		}
	};
	(*rebuildMeasure)();

	const auto currencyField = optionsCard->add(
		object_ptr<Ui::InputField>(
			optionsCard,
			st::defaultInputField,
			rpl::single(isRu
				? u"\u0412\u0430\u043B\u044E\u0442\u0430 \u043F\u043E \u0443\u043C\u043E\u043B\u0447\u0430\u043D\u0438\u044E (\u043F\u0443\u0441\u0442\u043E = \u0430\u0432\u0442\u043E, \u043D\u0430\u043F\u0440. RUB, USD)"_q
				: u"Default currency (empty = auto, e.g. USD, EUR, RUB)"_q),
			Exd::String(kKeyTargetCurrency)),
		style::margins(style::ConvertScale(14), style::ConvertScale(4), style::ConvertScale(14), style::ConvertScale(8)));
	currencyField->setMaxLength(8);
	currencyField->changes(
	) | rpl::on_next([=] {
		Exd::Config::Instance().setString(
			kKeyTargetCurrency,
			currencyField->getLastText().trimmed().toUpper());
	}, currencyField->lifetime());

	Exd::Md3::AddSectionLabel(
		container,
		isRu ? u"\u0416\u0438\u0432\u044B\u0435 \u043F\u0440\u0438\u043C\u0435\u0440\u044B (\u043D\u0430\u0436\u043C\u0438\u0442\u0435 \u0434\u043B\u044F \u043A\u043E\u043F\u0438\u0440\u043E\u0432\u0430\u043D\u0438\u044F)"_q
			: u"Live Examples (click to copy)"_q);
	const auto examplesCard = Exd::Md3::AddCard(container);
	const auto weakExamples = QPointer<Ui::VerticalLayout>(examplesCard);
	const auto rebuildExamples = container->lifetime().make_state<Fn<void()>>();
	*rebuildExamples = [=] {
		if (!weakExamples) {
			return;
		}
		weakExamples->clear();
		struct ExampleSpec {
			QString expr;
			QString descEn;
			QString descRu;
		};
		const std::vector<ExampleSpec> specs = {
			{ u"125*8"_q, u"Calculator"_q, u"\u041A\u0430\u043B\u044C\u043A\u0443\u043B\u044F\u0442\u043E\u0440"_q },
			{ u"100 usd in rub"_q, u"Currency"_q, u"\u0412\u0430\u043B\u044E\u0442\u044B"_q },
			{ u"25 km to mi"_q, u"Units"_q, u"\u0415\u0434\u0438\u043D\u0438\u0446\u044B"_q },
			{ u"14:00 utc in msk"_q, u"Time zones"_q, u"\u0427\u0430\u0441\u043E\u0432\u044B\u0435 \u043F\u043E\u044F\u0441\u0430"_q },
		};
		for (const auto &spec : specs) {
			const auto probe = spec.expr + u"="_q;
			const auto res = EvaluateAt(
				probe,
				int(probe.size()),
				[=] {
					if (weakExamples && *rebuildExamples) {
						QMetaObject::invokeMethod(weakExamples, [=] {
							if (weakExamples && *rebuildExamples) {
								(*rebuildExamples)();
							}
						}, Qt::QueuedConnection);
					}
				},
				true);
			const auto valueText = res ? res->value : (isRu ? u"..."_q : u"..."_q);
			const auto copyText = res ? (probe + u" "_q + res->value) : probe;
			Exd::Md3::AddCardRow(
				weakExamples,
				probe,
				(isRu ? spec.descRu : spec.descEn)
					+ (res ? (u"  ->  "_q + res->value) : QString()),
				[=] {
					if (auto *cb = QGuiApplication::clipboard()) {
						cb->setText(copyText);
					}
					if (const auto c = weakController.get()) {
						c->showToast((isRu ? u"\u0421\u043A\u043E\u043F\u0438\u0440\u043E\u0432\u0430\u043D\u043E: "_q : u"Copied: "_q) + copyText);
					}
				},
				valueText);
		}
		if (const auto card = weakExamples->parentWidget()
			; card && card->width() > 0) {
			weakExamples->resizeToWidth(card->width());
		}
	};
	(*rebuildExamples)();

	Exd::Md3::AddSectionLabel(container, isRu ? u"\u041F\u0440\u043E\u0432\u0435\u0440\u043A\u0430"_q : u"Live Preview"_q);
	const auto previewCard = Exd::Md3::AddCard(container, 8);
	const auto testField = previewCard->add(
		object_ptr<Ui::InputField>(
			previewCard,
			st::defaultInputField,
			rpl::single(isRu
				? u"\u0412\u0432\u0435\u0434\u0438\u0442\u0435 250*14= \u0438 \u043D\u0430\u0436\u043C\u0438\u0442\u0435 Tab \u0438\u043B\u0438 \u043F\u0440\u043E\u0431\u0435\u043B"_q
				: u"Type 250*14= and press Tab or Space"_q)),
		style::margins(style::ConvertScale(14), style::ConvertScale(4), style::ConvertScale(14), style::ConvertScale(4)));
	AttachToField(testField);

	previewCard->add(
		object_ptr<Ui::FlatLabel>(
			previewCard,
			rpl::single(isRu
				? u"\u041F\u043E\u0434\u0441\u043A\u0430\u0437\u043A\u0430 \u043F\u043E\u044F\u0432\u043B\u044F\u0435\u0442\u0441\u044F \u043F\u043E\u0441\u043B\u0435 '='. Tab \u0438\u043B\u0438 \u043F\u0440\u043E\u0431\u0435\u043B \u0432\u0441\u0442\u0430\u0432\u043B\u044F\u0435\u0442 \u0440\u0435\u0437\u0443\u043B\u044C\u0442\u0430\u0442, Backspace \u0441\u0440\u0430\u0437\u0443 \u043E\u0442\u043C\u0435\u043D\u044F\u0435\u0442 \u0432\u0441\u0442\u0430\u0432\u043A\u0443."_q
				: u"Preview appears after '='. Press Tab or Space to insert, Backspace immediately to undo."_q),
			st::boxDividerLabel),
		style::margins(style::ConvertScale(14), style::ConvertScale(2), style::ConvertScale(14), style::ConvertScale(4)));
}

void ShowSettingsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsCyrillicLocale();
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"\u0418\u043D\u043B\u0430\u0439\u043D-\u0432\u044B\u0447\u0438\u0441\u043B\u0435\u043D\u0438\u044F"_q
			: u"Inline Math & Converters"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		SetupSettingsInline(content, controller);

		Ui::AddSkip(content, style::ConvertScale(8));
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace Exd::InlineMath
