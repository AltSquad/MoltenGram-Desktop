/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop and exteraGram.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "exd/molten_pillstack.h"

#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "core/core_settings_proxy.h"
#include "main/main_session.h"
#include "main/main_account.h"
#include "window/window_session_controller.h"
#include "lang/lang_keys.h"
#include "ui/painter.h"
#include "ui/style/style_core.h"
#include "ui/vertical_list.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "styles/style_basic.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QSaveFile>
#include <QtCore/QDirIterator>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonValue>
#include <QtCore/QPointer>
#include <QtCore/QStandardPaths>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPen>
#include <QtGui/QBrush>
#include <QtGui/QColor>
#include <QtGui/QHideEvent>
#include <QtGui/QLinearGradient>
#include <QtGui/QMouseEvent>
#include <QtGui/QShowEvent>
#include <QtGui/QWheelEvent>
#include <QtGui/QContextMenuEvent>
#include <QtGui/QClipboard>
#include <QtWidgets/QApplication>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkProxy>
#include <QtNetwork/QNetworkRequest>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QTcpSocket>

#include <cmath>
#include <algorithm>
#include <memory>

#if defined(Q_OS_LINUX)
#include <unistd.h>
#elif defined(Q_OS_WIN)
#include "platform/win/windows_dlls.h"
#elif defined(Q_OS_MAC)
#include <mach/mach.h>
#endif

namespace Exd::PillStack {
namespace {

constexpr double kPi = 3.14159265358979323846;

const auto kPillStackEnabledKey = u"pillstack_enabled"_q;
const auto kDcPingKey = u"pillstack_dc_ping"_q;
const auto kNetSpeedKey = u"pillstack_net_speed"_q;
const auto kRamKey = u"pillstack_ram"_q;
const auto kGhostKey = u"pillstack_ghost"_q;
const auto kProxyKey = u"pillstack_proxy"_q;
const auto kWeatherKey = u"pillstack_weather"_q;
const auto kRatesKey = u"pillstack_rates"_q;
const auto kCpuKey = u"pillstack_cpu"_q;
const auto kCacheKey = u"pillstack_cache"_q;
const auto kBtcKey = u"pillstack_btc"_q;
const auto kEthKey = u"pillstack_eth"_q;
const auto kUsdKey = u"pillstack_usd"_q;
const auto kEurKey = u"pillstack_eur"_q;
const auto kWeatherCityKey = u"pillstack_location_city"_q;
const auto kWeatherLatKey = u"pillstack_location_lat"_q;
const auto kWeatherLonKey = u"pillstack_location_lon"_q;
const auto kWeatherUnitKey = u"pillstack_weather_unit"_q;
const auto kRatePairKey = u"pillstack_rate_pair"_q;
const auto kRateTickersKey = u"pillstack_rate_tickers"_q;
const auto kNetSpeedModeKey = u"pillstack_speed_mode"_q;
const auto kRamModeKey = u"pillstack_ram_mode"_q;


struct CpuState {
	double percent = -1.0;
	uint64 prevTotal = 0;
	uint64 prevIdle = 0;
};

CpuState &GetCpuState() {
	static CpuState state;
	return state;
}

void SampleCpuUsage() {
	auto &state = GetCpuState();
#if defined(Q_OS_LINUX)
	QFile f(u"/proc/stat"_q);
	if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
		return;
	}
	const auto line = QString::fromLatin1(f.readLine()).trimmed();
	const auto parts = line.split(' ', Qt::SkipEmptyParts);
	if (parts.size() < 5 || parts[0] != u"cpu"_q) {
		return;
	}
	uint64 total = 0;
	for (int i = 1; i < parts.size(); ++i) {
		total += parts[i].toULongLong();
	}
	const uint64 idle = parts[4].toULongLong()
		+ (parts.size() > 5 ? parts[5].toULongLong() : 0ULL);
	if (state.prevTotal > 0 && total > state.prevTotal) {
		const auto dTotal = total - state.prevTotal;
		const auto dIdle = (idle >= state.prevIdle) ? (idle - state.prevIdle) : 0ULL;
		const auto busy = (dTotal > dIdle) ? (dTotal - dIdle) : 0ULL;
		state.percent = std::clamp(100.0 * double(busy) / double(dTotal), 0.0, 100.0);
	}
	state.prevTotal = total;
	state.prevIdle = idle;
#elif defined(Q_OS_WIN)
	FILETIME idleFt{}, kernelFt{}, userFt{};
	if (!GetSystemTimes(&idleFt, &kernelFt, &userFt)) {
		return;
	}
	const auto toU64 = [](const FILETIME &ft) -> uint64 {
		return (uint64(ft.dwHighDateTime) << 32) | uint64(ft.dwLowDateTime);
	};
	const auto idle = toU64(idleFt);
	const auto total = toU64(kernelFt) + toU64(userFt);
	if (state.prevTotal > 0 && total > state.prevTotal) {
		const auto dTotal = total - state.prevTotal;
		const auto dIdle = (idle >= state.prevIdle) ? (idle - state.prevIdle) : 0ULL;
		const auto busy = (dTotal > dIdle) ? (dTotal - dIdle) : 0ULL;
		state.percent = std::clamp(100.0 * double(busy) / double(dTotal), 0.0, 100.0);
	}
	state.prevTotal = total;
	state.prevIdle = idle;
#elif defined(Q_OS_MAC)
	host_cpu_load_info_data_t cpuInfo{};
	mach_msg_type_number_t count = HOST_CPU_LOAD_INFO_COUNT;
	if (host_statistics(
			mach_host_self(),
			HOST_CPU_LOAD_INFO,
			reinterpret_cast<host_info_t>(&cpuInfo),
			&count) != KERN_SUCCESS) {
		return;
	}
	const uint64 total = uint64(cpuInfo.cpu_ticks[CPU_STATE_USER])
		+ uint64(cpuInfo.cpu_ticks[CPU_STATE_SYSTEM])
		+ uint64(cpuInfo.cpu_ticks[CPU_STATE_IDLE])
		+ uint64(cpuInfo.cpu_ticks[CPU_STATE_NICE]);
	const uint64 idle = uint64(cpuInfo.cpu_ticks[CPU_STATE_IDLE]);
	if (state.prevTotal > 0 && total > state.prevTotal) {
		const auto dTotal = total - state.prevTotal;
		const auto dIdle = (idle >= state.prevIdle) ? (idle - state.prevIdle) : 0ULL;
		const auto busy = (dTotal > dIdle) ? (dTotal - dIdle) : 0ULL;
		state.percent = std::clamp(100.0 * double(busy) / double(dTotal), 0.0, 100.0);
	}
	state.prevTotal = total;
	state.prevIdle = idle;
#endif
}

struct CacheState {
	int64 bytes = -1;
	int64 lastScanMs = 0;
};

CacheState &GetCacheState() {
	static CacheState state;
	return state;
}

void SampleCacheSize(bool force = false) {
	auto &state = GetCacheState();
	const auto now = QDateTime::currentMSecsSinceEpoch();
	if (!force && state.lastScanMs > 0 && (now - state.lastScanMs < 60 * 1000)) {
		return;
	}
	state.lastScanMs = now;
	const auto cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
	if (cacheDir.isEmpty()) {
		return;
	}
	int64 total = 0;
	int scanned = 0;
	QDirIterator it(cacheDir, QDir::Files, QDirIterator::Subdirectories);
	while (it.hasNext() && scanned < 2500) {
		it.next();
		total += it.fileInfo().size();
		++scanned;
	}
	state.bytes = total;
}

[[nodiscard]] bool AnyRatesPillEnabled() {
	return PillEnabled(PillType::Rates)
		|| PillEnabled(PillType::Btc)
		|| PillEnabled(PillType::Eth)
		|| PillEnabled(PillType::Usd)
		|| PillEnabled(PillType::Eur);
}

[[nodiscard]] bool ConfigBool(const QString &key, bool defaultValue = true) {
	const auto val = Config::Instance().valueOf(key);
	if (val.isUndefined() || val.isNull()) {
		return defaultValue;
	}
	return val.toBool(defaultValue);
}

void SetConfigBool(const QString &key, bool value) {
	Config::Instance().setBool(key, value);
}

[[nodiscard]] int ConfigInt(const QString &key, int defaultValue = 0) {
	const auto val = Config::Instance().valueOf(key);
	if (val.isUndefined() || val.isNull()) {
		return defaultValue;
	}
	return val.toInt(defaultValue);
}

void SetConfigInt(const QString &key, int value) {
	Config::Instance().setInt(key, value);
}

[[nodiscard]] QString ConfigString(const QString &key, const QString &defaultValue = QString()) {
	const auto val = Config::Instance().valueOf(key);
	if (val.isUndefined() || val.isNull() || !val.isString()) {
		return defaultValue;
	}
	return val.toString(defaultValue);
}

void SetConfigString(const QString &key, const QString &value) {
	Config::Instance().setString(key, value);
}

[[nodiscard]] qint64 BackoffDelayMs(int errorCount) {
	if (errorCount <= 1) {
		return 30'000;
	} else if (errorCount == 2) {
		return 60'000;
	}
	return 300'000;
}

void ApplyConfiguredProxy(QNetworkAccessManager &manager) {
	if (!Core::IsAppLaunched() || Core::Quitting()) {
		return;
	}
	const auto &proxySettings = Core::App().settings().proxy();
	if (proxySettings.isEnabled()) {
		const auto selected = proxySettings.selected();
		if (selected.type == MTP::ProxyData::Type::Socks5
			|| selected.type == MTP::ProxyData::Type::Http) {
			manager.setProxy(MTP::ToNetworkProxy(selected));
		} else {
			manager.setProxy(QNetworkProxy::NoProxy);
		}
	} else if (proxySettings.isSystem()) {
		manager.setProxy(QNetworkProxy::DefaultProxy);
	} else {
		manager.setProxy(QNetworkProxy::NoProxy);
	}
}

[[nodiscard]] QNetworkAccessManager *NetworkManager() {
	if (!QCoreApplication::instance()) {
		return nullptr;
	}
	static const auto manager = new QNetworkAccessManager(QCoreApplication::instance());
	ApplyConfiguredProxy(*manager);
	return manager;
}

// ---------------------------------------------------------------------------
// DC Ping State & Probe
// ---------------------------------------------------------------------------

struct DcPingState {
	int pingMs = -1;
	int dcId = 2;
	qint64 lastProbeTime = 0;
	bool inFlight = false;
};

[[nodiscard]] DcPingState &GetDcPingState() {
	static auto state = DcPingState();
	return state;
}

[[nodiscard]] QString GetDcHost(int dcId) {
	switch (dcId) {
	case 1: return u"149.154.175.53"_q;
	case 2: return u"149.154.167.51"_q;
	case 3: return u"149.154.175.100"_q;
	case 4: return u"149.154.167.91"_q;
	case 5: return u"91.108.56.130"_q;
	default: return u"149.154.167.51"_q;
	}
}

// ---------------------------------------------------------------------------
// Network Speed State & Sampler
// ---------------------------------------------------------------------------

struct NetSpeedState {
	uint64 lastRx = 0;
	uint64 lastTx = 0;
	qint64 lastTimestamp = 0;
	int64 speedRx = 0;
	int64 speedTx = 0;
	bool hasSample = false;
	NetSpeedDisplayMode mode = NetSpeedDisplayMode::Dominant;
};

[[nodiscard]] NetSpeedState &GetNetSpeedState() {
	static auto state = NetSpeedState();
	return state;
}

void SampleNetworkTraffic() {
	auto &state = GetNetSpeedState();
	const auto now = QDateTime::currentMSecsSinceEpoch();

#if defined(Q_OS_LINUX)
	QFile file(u"/proc/net/dev"_q);
	if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
		return;
	}

	uint64 totalRx = 0;
	uint64 totalTx = 0;

	while (!file.atEnd()) {
		const auto line = QString::fromUtf8(file.readLine()).trimmed();
		if (!line.contains(':')) {
			continue;
		}
		const auto colonIndex = line.indexOf(':');
		const auto iface = line.left(colonIndex).trimmed();
		if (iface == u"lo"_q) {
			continue;
		}

		const auto tokens = line.mid(colonIndex + 1).split(' ', Qt::SkipEmptyParts);
		if (tokens.size() >= 9) {
			bool okRx = false;
			bool okTx = false;
			const auto rx = tokens[0].toULongLong(&okRx);
			const auto tx = tokens[8].toULongLong(&okTx);
			if (okRx) totalRx += rx;
			if (okTx) totalTx += tx;
		}
	}

	if (state.lastTimestamp > 0 && now > state.lastTimestamp) {
		const auto dt = now - state.lastTimestamp;
		if (dt > 0 && totalRx >= state.lastRx && totalTx >= state.lastTx) {
			state.speedRx = int64((totalRx - state.lastRx) * 1000 / dt);
			state.speedTx = int64((totalTx - state.lastTx) * 1000 / dt);
			state.hasSample = true;
		}
	}

	state.lastRx = totalRx;
	state.lastTx = totalTx;
	state.lastTimestamp = now;
#else
	// Fallback platform telemetry
	state.lastTimestamp = now;
#endif
}

// ---------------------------------------------------------------------------
// RAM / Memory Usage State & Sampler
// ---------------------------------------------------------------------------

struct RamState {
	int systemPercent = -1;
	int processRssMb = -1;
	RamDisplayMode mode = RamDisplayMode::SystemPercent;
};

[[nodiscard]] RamState &GetRamState() {
	static auto state = RamState();
	return state;
}

void SampleMemoryUsage() {
	auto &state = GetRamState();

#if defined(Q_OS_LINUX)
	// 1. Read /proc/meminfo for system memory percent
	QFile meminfo(u"/proc/meminfo"_q);
	if (meminfo.open(QIODevice::ReadOnly | QIODevice::Text)) {
		uint64 totalKb = 0;
		uint64 availKb = 0;
		while (!meminfo.atEnd()) {
			const auto line = QString::fromUtf8(meminfo.readLine());
			if (line.startsWith(u"MemTotal:"_q)) {
				const auto parts = line.split(' ', Qt::SkipEmptyParts);
				if (parts.size() >= 2) totalKb = parts[1].toULongLong();
			} else if (line.startsWith(u"MemAvailable:"_q)) {
				const auto parts = line.split(' ', Qt::SkipEmptyParts);
				if (parts.size() >= 2) availKb = parts[1].toULongLong();
			}
		}
		if (totalKb > 0 && availKb <= totalKb) {
			const auto usedKb = totalKb - availKb;
			state.systemPercent = int((usedKb * 100) / totalKb);
		}
	}

	// 2. Read /proc/self/statm for app RSS memory
	QFile statm(u"/proc/self/statm"_q);
	if (statm.open(QIODevice::ReadOnly | QIODevice::Text)) {
		const auto parts = QString::fromUtf8(statm.readLine()).trimmed().split(' ', Qt::SkipEmptyParts);
		if (parts.size() >= 2) {
			const auto residentPages = parts[1].toULongLong();
			const auto pageSize = sysconf(_SC_PAGESIZE);
			if (pageSize > 0) {
				state.processRssMb = int((residentPages * pageSize) / (1024 * 1024));
			}
		}
	}
#elif defined(Q_OS_WIN)
	MEMORYSTATUSEX memInfo;
	memInfo.dwLength = sizeof(MEMORYSTATUSEX);
	if (GlobalMemoryStatusEx(&memInfo)) {
		state.systemPercent = int(memInfo.dwMemoryLoad);
	}
	PROCESS_MEMORY_COUNTERS pmc;
	if (Platform::Dlls::GetProcessMemoryInfo
		&& Platform::Dlls::GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
		state.processRssMb = int(pmc.WorkingSetSize / (1024 * 1024));
	}
#elif defined(Q_OS_MAC)
	mach_port_t host_port = mach_host_self();
	mach_msg_type_number_t host_size = sizeof(vm_statistics64_data_t) / sizeof(integer_t);
	vm_size_t pagesize = 0;
	if (host_page_size(host_port, &pagesize) == KERN_SUCCESS && pagesize > 0) {
		vm_statistics64_data_t vm_stat;
		if (host_statistics64(host_port, HOST_VM_INFO64, (host_info64_t)&vm_stat, &host_size) == KERN_SUCCESS) {
			const uint64 total = (vm_stat.free_count + vm_stat.active_count + vm_stat.inactive_count + vm_stat.wire_count) * pagesize;
			const uint64 used = (vm_stat.active_count + vm_stat.wire_count) * pagesize;
			if (total > 0) {
				state.systemPercent = int((used * 100) / total);
			}
		}
	}
	mach_port_deallocate(mach_task_self(), host_port);
	mach_task_basic_info info;
	mach_msg_type_number_t size = MACH_TASK_BASIC_INFO_COUNT;
	if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, (task_info_t)&info, &size) == KERN_SUCCESS) {
		state.processRssMb = int(info.resident_size / (1024 * 1024));
	}
#endif
}

// ---------------------------------------------------------------------------
// Weather State & Open-Meteo Query
// ---------------------------------------------------------------------------

struct WeatherState {
	qint64 lastFetch = 0;
	qint64 nextRetryAt = 0;
	int consecutiveErrors = 0;
	double temperature = 0.0;
	int weatherCode = -1;
	bool hasData = false;
	bool isFahrenheit = false;
	bool inFlight = false;
};

[[nodiscard]] WeatherState &GetWeatherState() {
	static auto state = WeatherState();
	return state;
}

[[nodiscard]] QString WeatherCodeToEmoji(int code) {
	if (code == 0) return u"\u2600\uFE0F"_q;
	if (code > 0 && code <= 3) return u"\u26C5"_q;
	if (code == 45 || code == 48) return u"\U0001F32B\uFE0F"_q;
	if (code >= 51 && code <= 57) return u"\U0001F327\uFE0F"_q;
	if (code >= 61 && code <= 67) return u"\U0001F327\uFE0F"_q;
	if (code >= 71 && code <= 77) return u"\u2744\uFE0F"_q;
	if (code >= 80 && code <= 82) return u"\U0001F326\uFE0F"_q;
	if (code >= 85 && code <= 86) return u"\U0001F328\uFE0F"_q;
	if (code >= 95) return u"\u26C8\uFE0F"_q;
	return u"\u2600\uFE0F"_q;
}

// ---------------------------------------------------------------------------
// Exchange Rates State & CoinGecko / CBR Query
// ---------------------------------------------------------------------------

struct RatesState {
	qint64 lastCryptoFetch = 0;
	qint64 nextCryptoRetryAt = 0;
	int cryptoErrors = 0;
	bool cryptoInFlight = false;

	qint64 lastFiatFetch = 0;
	qint64 nextFiatRetryAt = 0;
	int fiatErrors = 0;
	bool fiatInFlight = false;

	double btcUsd = -1.0;
	double tonUsd = -1.0;
	double ethUsd = -1.0;
	double solUsd = -1.0;
	double dogeUsd = -1.0;
	double notUsd = -1.0;
	double usdRub = -1.0;
	double eurRub = -1.0;
	double eurUsd = -1.0;
	int activePairIndex = 0;
};

[[nodiscard]] RatesState &GetRatesState() {
	static auto state = RatesState();
	return state;
}

[[nodiscard]] bool IsCryptoTicker(const QString &rawTicker) {
	const auto t = rawTicker.trimmed().toUpper();
	return (t == u"BTC"_q || t == u"BTC/USD"_q || t == u"BITCOIN"_q
		|| t == u"TON"_q || t == u"TON/USD"_q || t == u"TONCOIN"_q
		|| t == u"ETH"_q || t == u"ETH/USD"_q || t == u"ETHEREUM"_q
		|| t == u"SOL"_q || t == u"SOL/USD"_q || t == u"SOLANA"_q
		|| t == u"DOGE"_q || t == u"DOGE/USD"_q || t == u"DOGECOIN"_q
		|| t == u"NOT"_q || t == u"NOT/USD"_q || t == u"NOTCOIN"_q);
}

[[nodiscard]] bool IsFiatTicker(const QString &rawTicker) {
	const auto t = rawTicker.trimmed().toUpper();
	return (t == u"USD/RUB"_q || t == u"USDRUB"_q
		|| t == u"EUR/RUB"_q || t == u"EURRUB"_q
		|| t == u"EUR/USD"_q || t == u"EURUSD"_q);
}

[[nodiscard]] QString FormatTickerValue(const QString &rawTicker, const RatesState &state) {
	const auto ticker = rawTicker.trimmed().toUpper();
	if (ticker == u"BTC"_q || ticker == u"BTC/USD"_q || ticker == u"BITCOIN"_q) {
		if (state.btcUsd < 0.0) return u"\u20BF --"_q;
		return (state.btcUsd >= 1000.0)
			? u"\u20BF $%1k"_q.arg(state.btcUsd / 1000.0, 0, 'f', 1)
			: u"\u20BF $%1"_q.arg(qRound(state.btcUsd));
	} else if (ticker == u"TON"_q || ticker == u"TON/USD"_q || ticker == u"TONCOIN"_q) {
		if (state.tonUsd < 0.0) return u"\U0001F48E --"_q;
		return u"\U0001F48E $%1"_q.arg(state.tonUsd, 0, 'f', 2);
	} else if (ticker == u"ETH"_q || ticker == u"ETH/USD"_q || ticker == u"ETHEREUM"_q) {
		if (state.ethUsd < 0.0) return u"\u039E --"_q;
		return (state.ethUsd >= 1000.0)
			? u"\u039E $%1k"_q.arg(state.ethUsd / 1000.0, 0, 'f', 1)
			: u"\u039E $%1"_q.arg(qRound(state.ethUsd));
	} else if (ticker == u"SOL"_q || ticker == u"SOL/USD"_q || ticker == u"SOLANA"_q) {
		if (state.solUsd < 0.0) return u"\u25CE --"_q;
		return u"\u25CE $%1"_q.arg(state.solUsd, 0, 'f', 1);
	} else if (ticker == u"DOGE"_q || ticker == u"DOGE/USD"_q || ticker == u"DOGECOIN"_q) {
		if (state.dogeUsd < 0.0) return u"\U0001F436 --"_q;
		return u"\U0001F436 $%1"_q.arg(state.dogeUsd, 0, 'f', 3);
	} else if (ticker == u"NOT"_q || ticker == u"NOT/USD"_q || ticker == u"NOTCOIN"_q) {
		if (state.notUsd < 0.0) return u"\U0001F994 --"_q;
		return u"\U0001F994 $%1"_q.arg(state.notUsd, 0, 'f', 4);
	} else if (ticker == u"USD/RUB"_q || ticker == u"USDRUB"_q) {
		if (state.usdRub < 0.0) return u"$ --"_q;
		return u"$ %1\u20BD"_q.arg(state.usdRub, 0, 'f', 1);
	} else if (ticker == u"EUR/RUB"_q || ticker == u"EURRUB"_q) {
		if (state.eurRub < 0.0) return u"\u20AC --"_q;
		return u"\u20AC %1\u20BD"_q.arg(state.eurRub, 0, 'f', 1);
	} else if (ticker == u"EUR/USD"_q || ticker == u"EURUSD"_q) {
		if (state.eurUsd < 0.0) return u"\u20AC --"_q;
		return u"\u20AC $%1"_q.arg(state.eurUsd, 0, 'f', 2);
	}
	return ticker.isEmpty() ? u"--"_q : u"%1: --"_q.arg(ticker);
}

// ---------------------------------------------------------------------------
// Icon Painter Helper
// ---------------------------------------------------------------------------

void PaintPillIcon(QPainter &p, PillType type, const QRect &r, const QColor &fg) {
	p.save();
	p.setRenderHint(QPainter::Antialiasing, true);

	const auto cx = r.center().x();
	const auto cy = r.center().y();

	switch (type) {
	case PillType::DcPing: {
		p.setPen(Qt::NoPen);
		p.setBrush(fg);
		p.drawEllipse(QPointF(cx, cy + 2), 1.6, 1.6);

		p.setBrush(Qt::NoBrush);
		p.setPen(QPen(fg, 1.3));
		p.drawArc(QRectF(cx - 4, cy - 2, 8, 8), 45 * 16, 90 * 16);
		p.drawArc(QRectF(cx - 7, cy - 5, 14, 14), 45 * 16, 90 * 16);
		break;
	}
	case PillType::NetSpeed: {
		p.setPen(QPen(fg, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		p.drawLine(cx, cy - 4, cx, cy + 3);
		p.drawLine(cx - 3, cy, cx, cy + 3);
		p.drawLine(cx + 3, cy, cx, cy + 3);
		p.drawLine(cx - 4, cy + 5, cx + 4, cy + 5);
		break;
	}
	case PillType::Ram: {
		p.setPen(QPen(fg, 1.2));
		p.setBrush(Qt::NoBrush);
		p.drawRoundedRect(QRectF(cx - 4, cy - 4, 8, 8), 1.5, 1.5);
		p.drawLine(cx - 2, cy - 6, cx - 2, cy - 4);
		p.drawLine(cx + 2, cy - 6, cx + 2, cy - 4);
		p.drawLine(cx - 2, cy + 4, cx - 2, cy + 6);
		p.drawLine(cx + 2, cy + 4, cx + 2, cy + 6);
		p.drawLine(cx - 6, cy - 2, cx - 4, cy - 2);
		p.drawLine(cx - 6, cy + 2, cx - 4, cy + 2);
		p.drawLine(cx + 4, cy - 2, cx + 6, cy - 2);
		p.drawLine(cx + 4, cy + 2, cx + 6, cy + 2);
		break;
	}
	case PillType::Ghost: {
		QPainterPath gp;
		gp.moveTo(cx - 4, cy + 4);
		gp.lineTo(cx - 4, cy);
		gp.arcTo(QRectF(cx - 4, cy - 5, 8, 8), 180, -180);
		gp.lineTo(cx + 4, cy + 4);
		gp.lineTo(cx + 2, cy + 2.5);
		gp.lineTo(cx, cy + 4);
		gp.lineTo(cx - 2, cy + 2.5);
		gp.closeSubpath();
		p.setPen(QPen(fg, 1.1));
		p.setBrush(QColor(fg.red(), fg.green(), fg.blue(), 60));
		p.drawPath(gp);
		p.setPen(Qt::NoPen);
		p.setBrush(fg);
		p.drawEllipse(QPointF(cx - 1.5, cy - 1), 0.9, 0.9);
		p.drawEllipse(QPointF(cx + 1.5, cy - 1), 0.9, 0.9);
		break;
	}
	case PillType::Proxy: {
		QPainterPath sp;
		sp.moveTo(cx - 4.5, cy - 4.5);
		sp.lineTo(cx + 4.5, cy - 4.5);
		sp.lineTo(cx + 4.5, cy - 1.0);
		sp.quadTo(cx + 4.0, cy + 4.0, cx, cy + 5.5);
		sp.quadTo(cx - 4.0, cy + 4.0, cx - 4.5, cy - 1.0);
		sp.closeSubpath();
		p.setPen(QPen(fg, 1.2));
		p.setBrush(QColor(fg.red(), fg.green(), fg.blue(), 50));
		p.drawPath(sp);
		p.setPen(QPen(fg, 1.2, Qt::SolidLine, Qt::RoundCap));
		p.drawLine(cx - 2, cy, cx - 0.5, cy + 1.8);
		p.drawLine(cx - 0.5, cy + 1.8, cx + 2.2, cy - 1.5);
		break;
	}
	case PillType::Weather: {
		const auto sunColor = (fg.lightness() < 128)
			? QColor(200, 125, 0)
			: QColor(255, 185, 45);
		p.setPen(QPen(sunColor, 1.2));
		p.setBrush(QColor(sunColor.red(), sunColor.green(), sunColor.blue(), 140));
		p.drawEllipse(QPointF(cx, cy), 3.2, 3.2);
		for (int i = 0; i < 8; ++i) {
			const double angle = i * (kPi / 4.0);
			const double r1 = 4.2;
			const double r2 = 5.7;
			p.drawLine(
				QPointF(cx + std::cos(angle) * r1, cy + std::sin(angle) * r1),
				QPointF(cx + std::cos(angle) * r2, cy + std::sin(angle) * r2));
		}
		break;
	}
	case PillType::Rates: {
		const auto coinColor = (fg.lightness() < 128)
			? QColor(196, 108, 0)
			: QColor(247, 147, 26);
		p.setPen(QPen(coinColor, 1.2));
		p.setBrush(QColor(coinColor.red(), coinColor.green(), coinColor.blue(), 60));
		p.drawEllipse(QPointF(cx, cy), 4.8, 4.8);
		auto badgeFont = st::semiboldFont->f;
		badgeFont.setPointSizeF(7.0);
		p.setFont(badgeFont);
		p.setPen(coinColor);
		p.drawText(QRectF(cx - 4, cy - 4, 8, 8), Qt::AlignCenter, u"$"_q);
		break;
	}
	case PillType::Cpu: {
		p.setPen(QPen(fg, 1.2));
		p.setBrush(Qt::NoBrush);
		p.drawRoundedRect(QRectF(cx - 3.5, cy - 3.5, 7.0, 7.0), 1.4, 1.4);
		p.setBrush(fg);
		p.drawRect(QRectF(cx - 1.3, cy - 1.3, 2.6, 2.6));
		for (int i = -1; i <= 1; i += 2) {
			p.drawLine(QPointF(cx + i * 2.0, cy - 5.2), QPointF(cx + i * 2.0, cy - 3.5));
			p.drawLine(QPointF(cx + i * 2.0, cy + 3.5), QPointF(cx + i * 2.0, cy + 5.2));
			p.drawLine(QPointF(cx - 5.2, cy + i * 2.0), QPointF(cx - 3.5, cy + i * 2.0));
			p.drawLine(QPointF(cx + 3.5, cy + i * 2.0), QPointF(cx + 5.2, cy + i * 2.0));
		}
		break;
	}
	case PillType::Custom: {
		p.setPen(QPen(fg, 1.3));
		p.setBrush(Qt::NoBrush);
		p.drawEllipse(QPointF(cx, cy), 4.4, 4.4);
		p.setBrush(fg);
		p.drawEllipse(QPointF(cx, cy), 1.6, 1.6);
		break;
	}
	case PillType::Cache: {
		p.setPen(QPen(fg, 1.2));
		p.setBrush(Qt::NoBrush);
		p.drawEllipse(QPointF(cx, cy - 3.0), 4.2, 1.7);
		p.drawLine(QPointF(cx - 4.2, cy - 3.0), QPointF(cx - 4.2, cy + 3.0));
		p.drawLine(QPointF(cx + 4.2, cy - 3.0), QPointF(cx + 4.2, cy + 3.0));
		p.drawArc(QRectF(cx - 4.2, cy + 1.3, 8.4, 3.4), 180 * 16, 180 * 16);
		break;
	}
	case PillType::Btc:
	case PillType::Eth:
	case PillType::Usd:
	case PillType::Eur: {
		const auto sym = (type == PillType::Btc)
			? u"B"_q
			: (type == PillType::Eth)
			? u"E"_q
			: (type == PillType::Usd)
			? u"$"_q
			: u"€"_q;
		const auto lightTheme = (fg.lightness() < 128);
		const auto coinColor = (type == PillType::Btc)
			? (lightTheme ? QColor(196, 108, 0) : QColor(247, 147, 26))
			: (type == PillType::Eth)
			? (lightTheme ? QColor(65, 88, 196) : QColor(122, 148, 245))
			: (type == PillType::Usd)
			? (lightTheme ? QColor(34, 134, 78) : QColor(72, 187, 120))
			: (lightTheme ? QColor(37, 99, 210) : QColor(96, 165, 250));
		p.setPen(QPen(coinColor, 1.2));
		p.setBrush(QColor(coinColor.red(), coinColor.green(), coinColor.blue(), 55));
		p.drawEllipse(QPointF(cx, cy), 4.8, 4.8);
		auto badgeFont = st::semiboldFont->f;
		badgeFont.setPointSizeF(7.0);
		p.setFont(badgeFont);
		p.setPen(coinColor);
		p.drawText(QRectF(cx - 4, cy - 4, 8, 8), Qt::AlignCenter, sym);
		break;
	}
	}

	p.restore();
}

} // namespace

// ---------------------------------------------------------------------------
// Global Settings Accessors
// ---------------------------------------------------------------------------

bool Enabled() {
	return ConfigBool(kPillStackEnabledKey, true);
}

bool PillEnabled(PillType type) {
	switch (type) {
	case PillType::DcPing: return ConfigBool(kDcPingKey, true);
	case PillType::NetSpeed: return ConfigBool(kNetSpeedKey, true);
	case PillType::Ram: return ConfigBool(kRamKey, true);
	case PillType::Ghost: return ConfigBool(kGhostKey, true);
	case PillType::Proxy: return ConfigBool(kProxyKey, true);
	case PillType::Weather: return ConfigBool(kWeatherKey, true);
	case PillType::Rates: return ConfigBool(kRatesKey, true);
	case PillType::Cpu: return ConfigBool(kCpuKey, false);
	case PillType::Cache: return ConfigBool(kCacheKey, false);
	case PillType::Btc: return ConfigBool(kBtcKey, false);
	case PillType::Eth: return ConfigBool(kEthKey, false);
	case PillType::Usd: return ConfigBool(kUsdKey, false);
	case PillType::Eur: return ConfigBool(kEurKey, false);
	case PillType::Custom: return true;
	}
	return true;
}

void SetPillEnabled(PillType type, bool enabled) {
	switch (type) {
	case PillType::DcPing: SetConfigBool(kDcPingKey, enabled); break;
	case PillType::NetSpeed: SetConfigBool(kNetSpeedKey, enabled); break;
	case PillType::Ram: SetConfigBool(kRamKey, enabled); break;
	case PillType::Ghost: SetConfigBool(kGhostKey, enabled); break;
	case PillType::Proxy: SetConfigBool(kProxyKey, enabled); break;
	case PillType::Weather: SetConfigBool(kWeatherKey, enabled); break;
	case PillType::Rates: SetConfigBool(kRatesKey, enabled); break;
	case PillType::Cpu: SetConfigBool(kCpuKey, enabled); break;
	case PillType::Cache: SetConfigBool(kCacheKey, enabled); break;
	case PillType::Btc: SetConfigBool(kBtcKey, enabled); break;
	case PillType::Eth: SetConfigBool(kEthKey, enabled); break;
	case PillType::Usd: SetConfigBool(kUsdKey, enabled); break;
	case PillType::Eur: SetConfigBool(kEurKey, enabled); break;
	case PillType::Custom: break;
	}
}

// ---------------------------------------------------------------------------
// Weather & Rates Config Helpers
// ---------------------------------------------------------------------------

WeatherUnit CurrentWeatherUnit() {
	return (ConfigInt(kWeatherUnitKey, 0) == 1)
		? WeatherUnit::Fahrenheit
		: WeatherUnit::Celsius;
}

void SetWeatherUnit(WeatherUnit unit) {
	auto &wstate = GetWeatherState();
	wstate.isFahrenheit = (unit == WeatherUnit::Fahrenheit);
	SetConfigInt(kWeatherUnitKey, wstate.isFahrenheit ? 1 : 0);
	RefreshWeather(true);
}

void ToggleWeatherUnit() {
	auto &wstate = GetWeatherState();
	wstate.isFahrenheit = !wstate.isFahrenheit;
	SetConfigInt(kWeatherUnitKey, wstate.isFahrenheit ? 1 : 0);
	RefreshWeather(true);
}

QString CurrentWeatherCity() {
	return ConfigString(kWeatherCityKey, u"Berlin"_q);
}

void SetWeatherLocation(const QString &city, const QString &lat, const QString &lon) {
	SetConfigString(kWeatherCityKey, city.trimmed());
	SetConfigString(kWeatherLatKey, lat.trimmed());
	SetConfigString(kWeatherLonKey, lon.trimmed());
	RefreshWeather(true);
}

QString CurrentRatesTickers() {
	return ConfigString(kRateTickersKey, u"BTC,TON,ETH,SOL,USD/RUB,EUR/RUB"_q);
}

void SetRatesTickers(const QString &tickers) {
	SetConfigString(kRateTickersKey, tickers.trimmed());
	RefreshRates(true);
}

// ---------------------------------------------------------------------------
// Formatting Helpers
// ---------------------------------------------------------------------------

QString FormatSpeed(int64 bytesPerSec) {
	if (bytesPerSec < 0) bytesPerSec = 0;
	if (bytesPerSec < 1024) {
		return QString::number(bytesPerSec) + u" B/s"_q;
	} else if (bytesPerSec < 1024 * 1024) {
		return QString::number(bytesPerSec / 1024.0, 'f', 1) + u" KB/s"_q;
	} else if (bytesPerSec < 1024 * 1024 * 1024) {
		return QString::number(bytesPerSec / (1024.0 * 1024.0), 'f', 1) + u" MB/s"_q;
	} else {
		return QString::number(bytesPerSec / (1024.0 * 1024.0 * 1024.0), 'f', 2) + u" GB/s"_q;
	}
}

QString FormatBytes(int64 bytes) {
	if (bytes < 0) bytes = 0;
	if (bytes < 1024) {
		return QString::number(bytes) + u" B"_q;
	} else if (bytes < 1024 * 1024) {
		return QString::number(bytes / 1024.0, 'f', 1) + u" KB"_q;
	} else if (bytes < 1024 * 1024 * 1024) {
		return QString::number(bytes / (1024.0 * 1024.0), 'f', 1) + u" MB"_q;
	} else {
		return QString::number(bytes / (1024.0 * 1024.0 * 1024.0), 'f', 2) + u" GB"_q;
	}
}

// ---------------------------------------------------------------------------
// Telemetry & Live Queries
// ---------------------------------------------------------------------------

int CurrentDcPingMs() {
	return GetDcPingState().pingMs;
}

QString CurrentNetSpeedText() {
	const auto &state = GetNetSpeedState();
	if (!state.hasSample) {
		return u"--"_q;
	}
	switch (state.mode) {
	case NetSpeedDisplayMode::Dominant:
		return (state.speedRx >= state.speedTx)
			? (u"\u2193"_q + FormatSpeed(state.speedRx))
			: (u"\u2191"_q + FormatSpeed(state.speedTx));
	case NetSpeedDisplayMode::Download:
		return u"\u2193"_q + FormatSpeed(state.speedRx);
	case NetSpeedDisplayMode::Upload:
		return u"\u2191"_q + FormatSpeed(state.speedTx);
	case NetSpeedDisplayMode::Combined:
		return u"\u2193"_q + FormatSpeed(state.speedRx)
			+ u" \u2191"_q + FormatSpeed(state.speedTx);
	}
	return u"--"_q;
}

QString CurrentRamText() {
	const auto &state = GetRamState();
	if (state.mode == RamDisplayMode::AppRss) {
		return (state.processRssMb >= 0)
			? (QString::number(state.processRssMb) + u" MB"_q)
			: u"--"_q;
	}
	return (state.systemPercent >= 0)
		? (QString::number(state.systemPercent) + u"% RAM"_q)
		: u"--"_q;
}

QString CurrentWeatherText() {
	const auto &state = GetWeatherState();
	if (!state.hasData) {
		return u"--"_q;
	}
	const auto emoji = WeatherCodeToEmoji(state.weatherCode);
	if (state.isFahrenheit) {
		const auto f = state.temperature * 9.0 / 5.0 + 32.0;
		const auto rounded = qRound(f);
		return u"%1 %2%3\u00B0F"_q
			.arg(emoji)
			.arg(rounded > 0 ? u"+"_q : QString())
			.arg(rounded);
	}
	const auto rounded = qRound(state.temperature);
	return u"%1 %2%3\u00B0C"_q
		.arg(emoji)
		.arg(rounded > 0 ? u"+"_q : QString())
		.arg(rounded);
}

QString CurrentCpuText() {
	const auto &s = GetCpuState();
	return (s.percent >= 0.0) ? u"CPU: %1%"_q.arg(qRound(s.percent)) : u"CPU: --"_q;
}

QString CurrentCacheText() {
	const auto &s = GetCacheState();
	return (s.bytes >= 0) ? (u"Cache: "_q + FormatBytes(s.bytes)) : u"Cache: --"_q;
}

QString CurrentRatesText() {
	const auto &state = GetRatesState();
	const auto tickers = CurrentRatesTickers().split(',', Qt::SkipEmptyParts);
	if (tickers.isEmpty()) {
		return FormatTickerValue(u"BTC"_q, state);
	}
	const auto idx = std::abs(state.activePairIndex) % tickers.size();
	return FormatTickerValue(tickers[idx], state);
}

void TriggerDcPingProbe(Window::SessionController *controller) {
	if (!QCoreApplication::instance() || Core::Quitting() || !Core::IsAppLaunched()) {
		return;
	}
	auto &state = GetDcPingState();
	if (state.inFlight) {
		return;
	}

	if (controller) {
		const auto dc = int(controller->session().mainDcId());
		if (dc > 0 && dc <= 5) {
			state.dcId = dc;
		}
	}

	// Honor Telegram proxy settings: never bypass an active proxy with a raw direct socket.
	auto socketProxy = QNetworkProxy(QNetworkProxy::NoProxy);
	const auto &proxySettings = Core::App().settings().proxy();
	if (proxySettings.isEnabled()) {
		const auto selected = proxySettings.selected();
		if (selected.type == MTP::ProxyData::Type::Socks5
			|| selected.type == MTP::ProxyData::Type::Http) {
			socketProxy = MTP::ToNetworkProxy(selected);
		} else {
			// MTProto / Web proxies cannot tunnel raw TCP ping; skip to avoid IP leak.
			state.pingMs = -1;
			return;
		}
	} else if (proxySettings.isSystem()) {
		socketProxy = QNetworkProxy(QNetworkProxy::DefaultProxy);
	}

	state.inFlight = true;
	const auto host = GetDcHost(state.dcId);

	auto socket = new QTcpSocket(qApp);
	socket->setProxy(socketProxy);
	auto timer = std::make_shared<QElapsedTimer>();
	auto finished = std::make_shared<bool>(false);
	const auto guardSocket = QPointer<QTcpSocket>(socket);
	timer->start();

	const auto finish = [guardSocket, finished, &state](bool connected, const std::shared_ptr<QElapsedTimer> &t) {
		if (*finished) {
			return;
		}
		*finished = true;
		if (connected) {
			state.pingMs = int(t->elapsed());
			state.lastProbeTime = QDateTime::currentMSecsSinceEpoch();
		} else if (state.lastProbeTime == 0) {
			state.pingMs = -1;
		}
		state.inFlight = false;
		if (guardSocket) {
			guardSocket->abort();
			guardSocket->deleteLater();
		}
	};

	QObject::connect(socket, &QTcpSocket::connected, socket, [finish, timer] {
		finish(true, timer);
	});

	QObject::connect(socket, &QTcpSocket::errorOccurred, socket, [finish, timer](QAbstractSocket::SocketError) {
		finish(false, timer);
	});

	socket->connectToHost(host, 443);

	// Timeout safeguard
	QTimer::singleShot(2500, socket, [finish, timer] {
		finish(false, timer);
	});
}

void RefreshWeather(bool force) {
	if (!QCoreApplication::instance() || Core::Quitting()) {
		return;
	}
	if (!force && (!Enabled() || !PillEnabled(PillType::Weather))) {
		return;
	}
	auto &state = GetWeatherState();
	const auto now = QDateTime::currentMSecsSinceEpoch();
	if (!force) {
		if (state.hasData && state.lastFetch > 0 && (now - state.lastFetch < 15 * 60 * 1000)) {
			return;
		}
		if (state.nextRetryAt > 0 && now < state.nextRetryAt) {
			return;
		}
	}
	if (state.inFlight) {
		return;
	}
	const auto manager = NetworkManager();
	if (!manager) {
		return;
	}
	state.inFlight = true;

	const auto latStr = ConfigString(kWeatherLatKey, u"52.5200"_q).trimmed();
	const auto lonStr = ConfigString(kWeatherLonKey, u"13.4050"_q).trimmed();
	auto latOk = false;
	auto lonOk = false;
	auto lat = latStr.toDouble(&latOk);
	auto lon = lonStr.toDouble(&lonOk);
	if (!latOk || !std::isfinite(lat) || lat < -90.0 || lat > 90.0) {
		lat = 52.5200;
	}
	if (!lonOk || !std::isfinite(lon) || lon < -180.0 || lon > 180.0) {
		lon = 13.4050;
	}

	QUrl url(u"https://api.open-meteo.com/v1/forecast"_q);
	QUrlQuery query;
	query.addQueryItem(u"latitude"_q, QString::number(lat, 'f', 4));
	query.addQueryItem(u"longitude"_q, QString::number(lon, 'f', 4));
	query.addQueryItem(u"current"_q, u"temperature_2m,weather_code"_q);
	url.setQuery(query);

	auto req = QNetworkRequest(url);
	req.setHeader(QNetworkRequest::UserAgentHeader, u"MoltenGram/2.0"_q);
	req.setTransferTimeout(15000);

	const auto reply = manager->get(req);
	QObject::connect(reply, &QNetworkReply::finished, reply, [reply, &state] {
		reply->deleteLater();
		state.inFlight = false;
		if (Core::Quitting()) {
			return;
		}
		const auto doneAt = QDateTime::currentMSecsSinceEpoch();
		auto ok = false;
		if (reply->error() == QNetworkReply::NoError) {
			const auto doc = QJsonDocument::fromJson(reply->readAll());
			const auto current = doc.object().value(u"current"_q).toObject();
			if (!current.isEmpty() && current.contains(u"temperature_2m"_q)) {
				state.temperature = current.value(u"temperature_2m"_q).toDouble(state.temperature);
				state.weatherCode = current.value(u"weather_code"_q).toInt(0);
				state.hasData = true;
				state.lastFetch = doneAt;
				state.consecutiveErrors = 0;
				state.nextRetryAt = 0;
				ok = true;
			}
		}
		if (!ok) {
			++state.consecutiveErrors;
			state.nextRetryAt = doneAt + BackoffDelayMs(state.consecutiveErrors);
		}
	});
}

void RefreshRates(bool force) {
	if (!QCoreApplication::instance() || Core::Quitting()) {
		return;
	}
	if (!force && (!Enabled() || !AnyRatesPillEnabled())) {
		return;
	}
	auto &state = GetRatesState();
	const auto now = QDateTime::currentMSecsSinceEpoch();
	const auto tickers = CurrentRatesTickers().split(',', Qt::SkipEmptyParts);
	auto needsCrypto = tickers.isEmpty() || PillEnabled(PillType::Btc) || PillEnabled(PillType::Eth);
	auto needsFiat = PillEnabled(PillType::Usd) || PillEnabled(PillType::Eur);
	for (const auto &ticker : tickers) {
		if (IsCryptoTicker(ticker)) {
			needsCrypto = true;
		}
		if (IsFiatTicker(ticker)) {
			needsFiat = true;
		}
	}

	const auto manager = NetworkManager();
	if (!manager) {
		return;
	}

	// 1. CoinGecko API for BTC, TON, ETH, SOL, DOGE, NOT
	const auto shouldFetchCrypto = needsCrypto
		&& !state.cryptoInFlight
		&& (force
			|| ((state.lastCryptoFetch == 0 || (now - state.lastCryptoFetch >= 10 * 60 * 1000))
				&& (state.nextCryptoRetryAt == 0 || now >= state.nextCryptoRetryAt)));
	if (shouldFetchCrypto) {
		state.cryptoInFlight = true;
		const auto cgUrl = QUrl(u"https://api.coingecko.com/api/v3/simple/price?ids=bitcoin,the-open-network,ethereum,solana,dogecoin,notcoin&vs_currencies=usd,eur,rub"_q);
		auto cgReq = QNetworkRequest(cgUrl);
		cgReq.setHeader(QNetworkRequest::UserAgentHeader, u"MoltenGram/2.0"_q);
		cgReq.setTransferTimeout(15000);

		const auto cgReply = manager->get(cgReq);
		QObject::connect(cgReply, &QNetworkReply::finished, cgReply, [cgReply, &state] {
			cgReply->deleteLater();
			state.cryptoInFlight = false;
			if (Core::Quitting()) {
				return;
			}
			const auto doneAt = QDateTime::currentMSecsSinceEpoch();
			auto anyUpdated = false;
			if (cgReply->error() == QNetworkReply::NoError) {
				const auto obj = QJsonDocument::fromJson(cgReply->readAll()).object();
				const auto readUsd = [&](const QString &coinKey, double &dst) {
					const auto coin = obj.value(coinKey).toObject();
					if (coin.contains(u"usd"_q)) {
						const auto v = coin.value(u"usd"_q).toDouble(-1.0);
						if (std::isfinite(v) && v >= 0.0) {
							dst = v;
							anyUpdated = true;
						}
					}
				};
				readUsd(u"bitcoin"_q, state.btcUsd);
				readUsd(u"the-open-network"_q, state.tonUsd);
				readUsd(u"ethereum"_q, state.ethUsd);
				readUsd(u"solana"_q, state.solUsd);
				readUsd(u"dogecoin"_q, state.dogeUsd);
				readUsd(u"notcoin"_q, state.notUsd);
			}
			if (anyUpdated) {
				state.lastCryptoFetch = doneAt;
				state.cryptoErrors = 0;
				state.nextCryptoRetryAt = 0;
			} else {
				++state.cryptoErrors;
				state.nextCryptoRetryAt = doneAt + BackoffDelayMs(state.cryptoErrors);
			}
		});
	}

	// 2. CBR API for USD/RUB and EUR/RUB
	const auto shouldFetchFiat = needsFiat
		&& !state.fiatInFlight
		&& (force
			|| ((state.lastFiatFetch == 0 || (now - state.lastFiatFetch >= 10 * 60 * 1000))
				&& (state.nextFiatRetryAt == 0 || now >= state.nextFiatRetryAt)));
	if (shouldFetchFiat) {
		state.fiatInFlight = true;
		const auto cbrUrl = QUrl(u"https://www.cbr-xml-daily.ru/daily_json.js"_q);
		auto cbrReq = QNetworkRequest(cbrUrl);
		cbrReq.setHeader(QNetworkRequest::UserAgentHeader, u"MoltenGram/2.0"_q);
		cbrReq.setTransferTimeout(15000);

		const auto cbrReply = manager->get(cbrReq);
		QObject::connect(cbrReply, &QNetworkReply::finished, cbrReply, [cbrReply, &state] {
			cbrReply->deleteLater();
			state.fiatInFlight = false;
			if (Core::Quitting()) {
				return;
			}
			const auto doneAt = QDateTime::currentMSecsSinceEpoch();
			auto anyUpdated = false;
			if (cbrReply->error() == QNetworkReply::NoError) {
				const auto doc = QJsonDocument::fromJson(cbrReply->readAll());
				const auto valute = doc.object().value(u"Valute"_q).toObject();
				const auto usd = valute.value(u"USD"_q).toObject();
				const auto eur = valute.value(u"EUR"_q).toObject();
				if (usd.contains(u"Value"_q)) {
					const auto v = usd.value(u"Value"_q).toDouble(-1.0);
					if (std::isfinite(v) && v > 0.0) {
						state.usdRub = v;
						anyUpdated = true;
					}
				}
				if (eur.contains(u"Value"_q)) {
					const auto v = eur.value(u"Value"_q).toDouble(-1.0);
					if (std::isfinite(v) && v > 0.0) {
						state.eurRub = v;
						anyUpdated = true;
					}
				}
				if (state.usdRub > 0.0 && state.eurRub > 0.0) {
					state.eurUsd = state.eurRub / state.usdRub;
				}
			}
			if (anyUpdated) {
				state.lastFiatFetch = doneAt;
				state.fiatErrors = 0;
				state.nextFiatRetryAt = 0;
			} else {
				++state.fiatErrors;
				state.nextFiatRetryAt = doneAt + BackoffDelayMs(state.fiatErrors);
			}
		});
	}
}

void CycleRatesPair() {
	auto &state = GetRatesState();
	const auto tickers = CurrentRatesTickers().split(',', Qt::SkipEmptyParts);
	const int count = std::max(1, int(tickers.size()));
	state.activePairIndex = (state.activePairIndex + 1) % count;
	SetConfigInt(kRatePairKey, state.activePairIndex);
}

void CycleNetSpeedMode() {
	auto &state = GetNetSpeedState();
	state.mode = static_cast<NetSpeedDisplayMode>((int(state.mode) + 1) % 4);
	SetConfigInt(kNetSpeedModeKey, int(state.mode));
}

void CycleRamMode() {
	auto &state = GetRamState();
	state.mode = (state.mode == RamDisplayMode::SystemPercent)
		? RamDisplayMode::AppRss
		: RamDisplayMode::SystemPercent;
	SetConfigInt(kRamModeKey, int(state.mode));
}

// ---------------------------------------------------------------------------
// Standalone Badges Painter
// ---------------------------------------------------------------------------

void PaintPills(
		QPainter &p,
		const QRect &geometry,
		const std::vector<PillInfo> &pills,
		int hoveredIndex,
		int pressedIndex) {
	p.save();
	p.setRenderHint(QPainter::Antialiasing, true);
	p.setRenderHint(QPainter::TextAntialiasing, true);

	const bool isDark = (st::dialogsBg->c.lightness() < 128);

	for (int i = 0; i < int(pills.size()); ++i) {
		const auto &pill = pills[i];
		const auto &rect = pill.rect;
		if (rect.isEmpty() || !geometry.intersects(rect)) {
			continue;
		}

		const auto hovered = (i == hoveredIndex);
		const auto pressed = (i == pressedIndex);

		const auto h = rect.height();
		const auto r = h / 2.0;

		QPainterPath path;
		path.addRoundedRect(QRectF(rect), r, r);

		QColor fill;
		QColor border;

		if (pill.type == PillType::Ghost && Exd::GhostActive()) {
			fill = QColor(160, 110, 240, hovered ? 75 : (pressed ? 95 : 55));
			border = QColor(160, 110, 240, 150);
		} else if (pill.type == PillType::Proxy && Core::App().settings().proxy().isEnabled()) {
			fill = QColor(52, 180, 90, hovered ? 75 : (pressed ? 95 : 55));
			border = QColor(52, 180, 90, 150);
		} else if (pill.type == PillType::DcPing) {
			const auto ping = CurrentDcPingMs();
			if (ping < 0) {
				if (isDark) {
					fill = QColor(255, 255, 255, hovered ? 32 : (pressed ? 46 : 20));
					border = QColor(255, 255, 255, 34);
				} else {
					fill = QColor(0, 0, 0, hovered ? 26 : (pressed ? 40 : 15));
					border = QColor(0, 0, 0, 24);
				}
			} else if (ping < 70) {
				fill = isDark ? QColor(76, 175, 80, hovered ? 55 : 38) : QColor(76, 175, 80, hovered ? 45 : 30);
				border = QColor(76, 175, 80, 110);
			} else if (ping < 150) {
				fill = isDark ? QColor(255, 193, 7, hovered ? 55 : 38) : QColor(255, 193, 7, hovered ? 45 : 30);
				border = QColor(255, 193, 7, 110);
			} else {
				fill = isDark ? QColor(244, 67, 54, hovered ? 55 : 38) : QColor(244, 67, 54, hovered ? 45 : 30);
				border = QColor(244, 67, 54, 110);
			}
		} else {
			if (isDark) {
				fill = QColor(255, 255, 255, hovered ? 32 : (pressed ? 46 : 20));
				border = QColor(255, 255, 255, 34);
			} else {
				fill = QColor(0, 0, 0, hovered ? 26 : (pressed ? 40 : 15));
				border = QColor(0, 0, 0, 24);
			}
		}

		p.fillPath(path, fill);
		p.setPen(QPen(border, style::ConvertScale(1)));
		p.drawPath(path);

		// Icon
		const auto iconSize = style::ConvertScale(13);
		const auto padLeft = style::ConvertScale(8);
		const auto iconRect = QRect(
			rect.left() + padLeft,
			rect.top() + (h - iconSize) / 2,
			iconSize,
			iconSize);

		const auto iconColor = (pill.type == PillType::Ghost && Exd::GhostActive())
			? (isDark ? QColor(200, 160, 255) : QColor(103, 58, 183))
			: (pill.type == PillType::Proxy && Core::App().settings().proxy().isEnabled())
			? (isDark ? QColor(100, 220, 130) : QColor(27, 132, 62))
			: st::windowFg->c;

		PaintPillIcon(p, pill.type, iconRect, iconColor);

		// Text
		const auto textLeft = iconRect.right() + style::ConvertScale(5);
		const auto textRight = rect.right() - style::ConvertScale(8);
		const auto textRect = QRect(textLeft, rect.top(), std::max(1, textRight - textLeft), h);

		p.setFont(st::semiboldFont);
		p.setPen(st::windowFg);
		p.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, pill.text);
	}

	p.restore();
}

// ---------------------------------------------------------------------------
// UI Widget Implementation
// ---------------------------------------------------------------------------

Widget::Widget(QWidget *parent, Window::SessionController *controller)
: Ui::RpWidget(parent)
, _controller(controller ? base::make_weak(controller) : base::weak_ptr<Window::SessionController>())
, _refreshTimer([=] { updateData(); }) {
	setAttribute(Qt::WA_OpaquePaintEvent, false);
	setMouseTracking(true);

	// Load initial state modes from config
	GetNetSpeedState().mode = static_cast<NetSpeedDisplayMode>(ConfigInt(kNetSpeedModeKey, 0));
	GetRamState().mode = static_cast<RamDisplayMode>(ConfigInt(kRamModeKey, 0));
	GetRatesState().activePairIndex = ConfigInt(kRatePairKey, 0);
	GetWeatherState().isFahrenheit = (ConfigInt(kWeatherUnitKey, 0) == 1);

	Config::Instance().changes(
	) | rpl::filter([](const QString &key) {
		return key.startsWith(u"pillstack_"_q);
	}) | rpl::on_next([=](const QString &key) {
		if (key == kPillStackEnabledKey) {
			const auto shouldShow = Enabled() && !_suppressedByHeader;
			setVisible(shouldShow);
			syncTimerState();
			if (shouldShow && isVisible()) {
				updateData();
			}
		} else if (Enabled() && !_suppressedByHeader && isVisible()) {
			updateData();
		} else {
			rebuildPills();
		}
	}, lifetime());

	if (!Enabled()) {
		hide();
	}
	rebuildPills();
	syncTimerState();
}

Widget::~Widget() = default;

void Widget::setSuppressedByHeader(bool suppressed) {
	_suppressedByHeader = suppressed;
	const auto shouldShow = Enabled() && !_suppressedByHeader;
	setVisible(shouldShow);
	syncTimerState();
}

bool Widget::isSuppressedByHeader() const {
	return _suppressedByHeader;
}

void Widget::syncTimerState() {
	if (Enabled() && !_suppressedByHeader && isVisible()) {
		if (!_refreshTimer.isActive()) {
			_refreshTimer.callEach(2000);
		}
	} else {
		_refreshTimer.cancel();
	}
}

void Widget::showEvent(QShowEvent *e) {
	Ui::RpWidget::showEvent(e);
	if (!Enabled() || _suppressedByHeader) {
		_refreshTimer.cancel();
		hide();
		return;
	}
	syncTimerState();
	updateData();
}

void Widget::hideEvent(QHideEvent *e) {
	_refreshTimer.cancel();
	Ui::RpWidget::hideEvent(e);
}

void Widget::updateData() {
	if (!Enabled() || _suppressedByHeader) {
		_refreshTimer.cancel();
		if (isVisible()) {
			hide();
		}
		return;
	}
	// Never force show() here: respect external hiding (narrow sidebar, slide animation, headers).
	if (!isVisible()) {
		_refreshTimer.cancel();
		return;
	}

	if (PillEnabled(PillType::NetSpeed)) {
		SampleNetworkTraffic();
	}
	if (PillEnabled(PillType::Ram)) {
		SampleMemoryUsage();
	}
	if (PillEnabled(PillType::Cpu)) {
		SampleCpuUsage();
	}
	if (PillEnabled(PillType::Cache)) {
		SampleCacheSize(false);
	}

	// Only fetch weather/rates when their corresponding pills are actually enabled.
	if (PillEnabled(PillType::Weather)) {
		RefreshWeather(false);
	}
	if (AnyRatesPillEnabled()) {
		RefreshRates(false);
	}
	RefreshCustomPills(false);

	rebuildPills();
	update();
}

namespace { [[nodiscard]] QString CustomPillLastValue(const QString &id); }

void Widget::rebuildPills() {
	_pills.clear();

	const auto addPill = [&](PillType type, const QString &id, const QString &text, const QString &tooltip, const QColor &accent) {
		if (PillEnabled(type)) {
			_pills.push_back({
				.type = type,
				.id = id,
				.text = text,
				.tooltip = tooltip,
				.accentColor = accent,
				.active = true,
			});
		}
	};

	const auto pingMs = CurrentDcPingMs();
	const auto pingText = (pingMs >= 0)
		? u"DC%1: %2ms"_q.arg(GetDcPingState().dcId).arg(pingMs)
		: u"DC%1: --"_q.arg(GetDcPingState().dcId);
	addPill(
		PillType::DcPing,
		u"dc_ping"_q,
		pingText,
		u"Telegram Data Center RTT (Click to re-ping socket)"_q,
		QColor(76, 175, 80));

	addPill(
		PillType::NetSpeed,
		u"net_speed"_q,
		CurrentNetSpeedText(),
		u"Network Throughput (Click to cycle display mode)"_q,
		QColor(33, 150, 243));

	addPill(
		PillType::Ram,
		u"ram"_q,
		CurrentRamText(),
		u"Memory Usage (Click to toggle System % / App Process RSS)"_q,
		QColor(156, 39, 176));

	addPill(
		PillType::Ghost,
		u"ghost"_q,
		Exd::GhostActive() ? u"Ghost: ON"_q : u"Ghost: OFF"_q,
		u"Ghost Mode (Click to toggle stealth ON/OFF)"_q,
		QColor(160, 110, 240));

	addPill(
		PillType::Proxy,
		u"proxy"_q,
		Core::App().settings().proxy().isEnabled() ? u"Proxy: ON"_q : u"Proxy: OFF"_q,
		u"Proxy Connection (Click to toggle ON/OFF)"_q,
		QColor(52, 180, 90));

	const auto cityName = CurrentWeatherCity();
	addPill(
		PillType::Weather,
		u"weather"_q,
		CurrentWeatherText(),
		u"Weather in %1 (Click to toggle \u00B0C / \u00B0F)"_q.arg(cityName),
		QColor(255, 152, 0));

	const auto tickers = CurrentRatesTickers().split(',', Qt::SkipEmptyParts);
	const auto &rstate = GetRatesState();
	const auto tickerIdx = (!tickers.isEmpty()) ? (std::abs(rstate.activePairIndex) % tickers.size()) : 0;
	const auto activeTicker = (!tickers.isEmpty()) ? tickers[tickerIdx].trimmed() : u"BTC"_q;
	addPill(
		PillType::Rates,
		u"rates"_q,
		CurrentRatesText(),
		u"Exchange Rates (%1 - Click to cycle tickers)"_q.arg(activeTicker),
		QColor(247, 147, 26));

	addPill(
		PillType::Cpu,
		u"cpu"_q,
		CurrentCpuText(),
		u"System CPU Usage"_q,
		QColor(239, 83, 80));

	addPill(
		PillType::Cache,
		u"cache"_q,
		CurrentCacheText(),
		u"Local Cache Size (Click to rescan)"_q,
		QColor(0, 150, 136));

	addPill(
		PillType::Btc,
		u"btc"_q,
		FormatTickerValue(u"BTC"_q, rstate),
		u"Bitcoin (BTC/USD) - Click to refresh"_q,
		QColor(247, 147, 26));

	addPill(
		PillType::Eth,
		u"eth"_q,
		FormatTickerValue(u"ETH"_q, rstate),
		u"Ethereum (ETH/USD) - Click to refresh"_q,
		QColor(98, 126, 234));

	addPill(
		PillType::Usd,
		u"usd"_q,
		FormatTickerValue(u"USD/RUB"_q, rstate),
		u"US Dollar (USD/RUB) - Click to refresh"_q,
		QColor(56, 161, 105));

	addPill(
		PillType::Eur,
		u"eur"_q,
		FormatTickerValue(u"EUR/RUB"_q, rstate),
		u"Euro (EUR/RUB) - Click to refresh"_q,
		QColor(59, 130, 246));

	for (const auto &def : CustomPills()) {
		if (!def.enabled) {
			continue;
		}
		const auto lastVal = CustomPillLastValue(def.id);
		auto txt = def.formatTemplate;
		txt.replace(u"{label}"_q, def.label);
		txt.replace(u"{v}"_q, lastVal.isEmpty() ? u"--"_q : lastVal);
		const QColor acc(def.colorHex);
		addPill(
			PillType::Custom,
			def.id,
			txt,
			def.url + u" (Click to refresh)"_q,
			acc.isValid() ? acc : QColor(100, 181, 246));
	}

	// Compute geometries adhering to MD3 8dp spatial grid
	const auto font = st::semiboldFont;
	const auto pillH = style::ConvertScale(24);
	const auto gap = style::ConvertScale(8);
	const auto padX = style::ConvertScale(8);
	const auto iconSize = style::ConvertScale(14);
	const auto textGap = style::ConvertScale(6);

	int curX = padX;
	const int curY = (height() > pillH) ? ((height() - pillH) / 2) : 0;

	for (auto &pill : _pills) {
		const auto textWidth = font->width(pill.text);
		const auto pillW = padX + iconSize + textGap + textWidth + padX;
		pill.rect = QRect(curX, curY, pillW, pillH);
		curX += pillW + gap;
	}

	const int totalW = curX + padX;
	_maxScrollX = std::max(0, totalW - width());
	_scrollX = std::clamp(_scrollX, 0, _maxScrollX);
}

int Widget::naturalWidth() const {
	if (_pills.empty()) {
		return 0;
	}
	return _pills.back().rect.right() + style::ConvertScale(8);
}

int Widget::pillAt(const QPoint &pos) const {
	const auto translatedPos = pos + QPoint(_scrollX, 0);
	for (int i = 0; i < int(_pills.size()); ++i) {
		if (_pills[i].rect.contains(translatedPos)) {
			return i;
		}
	}
	return -1;
}

void Widget::paintEvent(QPaintEvent *e) {
	QPainter p(this);
	p.setClipRect(rect());

	p.save();
	p.translate(-_scrollX, 0);
	const auto visibleRect = rect().translated(_scrollX, 0);
	PaintPills(p, visibleRect, _pills, _hoveredIndex, _pressedIndex);
	p.restore();

	// Smooth fade edge gradients matching dialogs sidebar background
	if (_scrollX > 0) {
		const auto edgeW = style::ConvertScale(16);
		QLinearGradient lg(0, 0, edgeW, 0);
		lg.setColorAt(0, st::dialogsBg->c);
		lg.setColorAt(1, QColor(st::dialogsBg->c.red(), st::dialogsBg->c.green(), st::dialogsBg->c.blue(), 0));
		p.fillRect(0, 0, edgeW, height(), lg);
	}
	if (_scrollX < _maxScrollX) {
		const auto edgeW = style::ConvertScale(16);
		QLinearGradient rg(width() - edgeW, 0, width(), 0);
		rg.setColorAt(0, QColor(st::dialogsBg->c.red(), st::dialogsBg->c.green(), st::dialogsBg->c.blue(), 0));
		rg.setColorAt(1, st::dialogsBg->c);
		p.fillRect(width() - edgeW, 0, edgeW, height(), rg);
	}
}

void Widget::wheelEvent(QWheelEvent *e) {
	const auto delta = e->angleDelta();
	const auto d = (delta.x() != 0) ? delta.x() : delta.y();
	if (d != 0) {
		_scrollX = std::clamp(_scrollX - (d > 0 ? 35 : -35), 0, _maxScrollX);
		update();
		e->accept();
	}
}

void Widget::mouseMoveEvent(QMouseEvent *e) {
	if (e->buttons() & Qt::LeftButton) {
		const auto dx = e->pos().x() - _dragStartPos.x();
		if (std::abs(dx) > 3) {
			_dragging = true;
			_scrollX = std::clamp(_dragStartScrollX - dx, 0, _maxScrollX);
			_pressedIndex = -1;
			update();
			return;
		}
	}
	const auto idx = pillAt(e->pos());
	if (idx != _hoveredIndex) {
		_hoveredIndex = idx;
		setCursor((_hoveredIndex >= 0) ? Qt::PointingHandCursor : Qt::ArrowCursor);
		if (_hoveredIndex >= 0 && _hoveredIndex < int(_pills.size())) {
			setToolTip(_pills[_hoveredIndex].tooltip);
		} else {
			setToolTip(QString());
		}
		update();
	}
}

void Widget::leaveEventHook(QEvent *e) {
	if (_hoveredIndex != -1) {
		_hoveredIndex = -1;
		setToolTip(QString());
		update();
	}
}

void Widget::mousePressEvent(QMouseEvent *e) {
	if (e->button() == Qt::LeftButton) {
		_dragStartPos = e->pos();
		_dragStartScrollX = _scrollX;
		_dragging = false;
		_pressedIndex = pillAt(e->pos());
		update();
	}
}

void Widget::mouseReleaseEvent(QMouseEvent *e) {
	if (e->button() == Qt::LeftButton) {
		if (!_dragging) {
			const auto idx = pillAt(e->pos());
			if (idx >= 0 && idx == _pressedIndex) {
				onPillClicked(idx);
			}
		}
		_dragging = false;
		_pressedIndex = -1;
		update();
	}
}

void Widget::contextMenuEvent(QContextMenuEvent *e) {
	const auto idx = pillAt(e->pos());
	_menu = base::make_unique_q<Ui::PopupMenu>(
		this,
		st::popupMenuWithIcons);

	const auto weakWidget = QPointer<Widget>(this);
	const auto weakController = _controller;

	if (weakController.get()) {
		_menu->addAction(u"Datacenter Status (DC1-DC5)..."_q, [=] {
			if (const auto strong = weakController.get()) {
				ShowDcStatusBox(strong);
			}
		}, &st::menuIconInfo);
		_menu->addAction(u"PillStack Settings..."_q, [=] {
			if (const auto strong = weakController.get()) {
				ShowSettingsBox(strong);
			}
		}, &st::menuIconSettings);
		_menu->addSeparator();
	}

	_menu->addAction(u"Refresh All Telemetry"_q, [=] {
		if (PillEnabled(PillType::DcPing)) {
			TriggerDcPingProbe(weakController.get());
		}
		if (PillEnabled(PillType::Weather)) {
			RefreshWeather(true);
		}
		if (PillEnabled(PillType::Rates)) {
			RefreshRates(true);
		}
		if (weakWidget) {
			weakWidget->updateData();
		}
	}, &st::menuIconRestore);

	if (idx >= 0 && idx < int(_pills.size())) {
		const auto pill = _pills[idx];
		_menu->addSeparator();
		_menu->addAction(u"Hide '%1' Badge"_q.arg(pill.id), [=] {
			SetPillEnabled(pill.type, false);
			if (weakWidget) {
				weakWidget->updateData();
			}
		}, &st::menuIconRemove);
	}

	_menu->popup(e->globalPos());
}

void Widget::onPillClicked(int index) {
	if (index < 0 || index >= int(_pills.size())) {
		return;
	}
	const auto &pill = _pills[index];
	switch (pill.type) {
	case PillType::DcPing:
		TriggerDcPingProbe(_controller.get());
		updateData();
		break;
	case PillType::NetSpeed:
		CycleNetSpeedMode();
		updateData();
		break;
	case PillType::Ram:
		CycleRamMode();
		updateData();
		break;
	case PillType::Ghost:
		Exd::SetGhostAll(!Exd::GhostActive());
		updateData();
		for (const auto w : QApplication::topLevelWidgets()) {
			if (w) w->update();
		}
		break;
	case PillType::Proxy: {
		auto &settings = Core::App().settings().proxy();
		if (settings.isEnabled()) {
			settings.setSettings(MTP::ProxyData::Settings::Disabled);
		} else {
			auto selected = settings.selected();
			if (!selected.valid()) {
				for (const auto &entry : settings.list()) {
					if (entry.valid()) {
						selected = entry;
						settings.setSelected(selected);
						break;
					}
				}
			}
			if (!selected.valid()) {
				if (const auto controller = _controller.get()) {
					controller->showToast(u"No proxy server configured."_q);
				}
				return;
			}
			settings.setSettings(MTP::ProxyData::Settings::Enabled);
		}
		settings.connectionTypeChangesNotify();
		Core::App().saveSettingsDelayed();
		updateData();
		break;
	}
	case PillType::Weather: {
		ToggleWeatherUnit();
		updateData();
		break;
	}
	case PillType::Rates:
		CycleRatesPair();
		updateData();
		break;
	case PillType::Cpu:
		SampleCpuUsage();
		updateData();
		break;
	case PillType::Cache:
		SampleCacheSize(true);
		updateData();
		break;
	case PillType::Btc:
	case PillType::Eth:
	case PillType::Usd:
	case PillType::Eur:
		RefreshRates(true);
		updateData();
		break;
	case PillType::Custom:
		RefreshCustomPills(true);
		updateData();
		break;
	}
}

// ---------------------------------------------------------------------------
// Settings Box Implementation
// ---------------------------------------------------------------------------



namespace {

struct CustomPillRuntime {
	QString lastValue;
	qint64 lastFetchMs = 0;
	bool inFlight = false;
};

struct CustomPillsStore {
	bool loaded = false;
	std::vector<CustomPillDef> defs;
	std::map<QString, CustomPillRuntime> runtime;
};

CustomPillsStore &GetCustomPillsStore() {
	static CustomPillsStore store;
	return store;
}

[[nodiscard]] QString CustomPillLastValue(const QString &id) {
	return GetCustomPillsStore().runtime[id].lastValue;
}

[[nodiscard]] QString CustomPillsPath() {
	const auto dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
	QDir().mkpath(dir);
	return dir + u"/molten_custom_pills.json"_q;
}

[[nodiscard]] QString ExtractJsonPath(const QJsonValue &root, const QString &path) {
	if (path.trimmed().isEmpty()) {
		return root.isString() ? root.toString() : QString::number(root.toDouble());
	}
	auto cur = root;
	const auto parts = path.trimmed().split('.', Qt::SkipEmptyParts);
	for (const auto &rawPart : parts) {
		auto key = rawPart;
		int arrIdx = -1;
		const auto lbr = key.indexOf('[');
		if (lbr >= 0) {
			const auto rbr = key.indexOf(']', lbr + 1);
			if (rbr > lbr + 1) {
				arrIdx = key.mid(lbr + 1, rbr - lbr - 1).toInt();
			}
			key = key.left(lbr);
		}
		if (!key.isEmpty()) {
			if (!cur.isObject()) {
				return QString();
			}
			cur = cur.toObject().value(key);
		}
		if (arrIdx >= 0) {
			if (!cur.isArray()) {
				return QString();
			}
			const auto arr = cur.toArray();
			if (arrIdx >= arr.size()) {
				return QString();
			}
			cur = arr.at(arrIdx);
		}
	}
	if (cur.isString()) {
		return cur.toString();
	}
	if (cur.isDouble()) {
		const auto v = cur.toDouble();
		return (std::abs(v - std::round(v)) < 1e-6)
			? QString::number(qint64(std::llround(v)))
			: QString::number(v, 'f', 2);
	}
	if (cur.isBool()) {
		return cur.toBool() ? u"true"_q : u"false"_q;
	}
	return QString();
}

void EnsureCustomPillsLoaded() {
	auto &store = GetCustomPillsStore();
	if (store.loaded) {
		return;
	}
	store.loaded = true;
	QFile f(CustomPillsPath());
	if (!f.open(QIODevice::ReadOnly)) {
		return;
	}
	const auto arr = QJsonDocument::fromJson(f.readAll()).array();
	for (const auto &v : arr) {
		const auto o = v.toObject();
		CustomPillDef d;
		d.id = o.value(u"id"_q).toString();
		d.label = o.value(u"label"_q).toString();
		d.url = o.value(u"url"_q).toString();
		d.jsonPath = o.value(u"jsonPath"_q).toString();
		d.formatTemplate = o.value(u"format"_q).toString(u"{label}: {v}"_q);
		d.colorHex = o.value(u"color"_q).toString(u"#64B5F6"_q);
		d.refreshSec = std::clamp(o.value(u"refreshSec"_q).toInt(60), 10, 86400);
		d.enabled = o.value(u"enabled"_q).toBool(true);
		if (!d.id.isEmpty() && !d.url.isEmpty()) {
			store.defs.push_back(std::move(d));
		}
	}
}

[[nodiscard]] QByteArray SerializeCustomPillsJson(const std::vector<CustomPillDef> &pills) {
	QJsonArray arr;
	for (const auto &d : pills) {
		QJsonObject o;
		o.insert(u"id"_q, d.id);
		o.insert(u"label"_q, d.label);
		o.insert(u"url"_q, d.url);
		o.insert(u"jsonPath"_q, d.jsonPath);
		o.insert(u"format"_q, d.formatTemplate);
		o.insert(u"color"_q, d.colorHex);
		o.insert(u"refreshSec"_q, d.refreshSec);
		o.insert(u"enabled"_q, d.enabled);
		arr.push_back(o);
	}
	return QJsonDocument(arr).toJson(QJsonDocument::Indented);
}

} // namespace

std::vector<CustomPillDef> CustomPills() {
	EnsureCustomPillsLoaded();
	return GetCustomPillsStore().defs;
}

void SaveCustomPills(const std::vector<CustomPillDef> &pills) {
	EnsureCustomPillsLoaded();
	GetCustomPillsStore().defs = pills;
	QSaveFile sf(CustomPillsPath());
	if (sf.open(QIODevice::WriteOnly)) {
		sf.write(SerializeCustomPillsJson(pills));
		sf.commit();
	}
}

void RefreshCustomPills(bool force) {
	if (!QCoreApplication::instance() || Core::Quitting() || !Enabled()) {
		return;
	}
	EnsureCustomPillsLoaded();
	auto &store = GetCustomPillsStore();
	if (store.defs.empty()) {
		return;
	}
	const auto manager = NetworkManager();
	if (!manager) {
		return;
	}
	const auto now = QDateTime::currentMSecsSinceEpoch();
	for (const auto &def : store.defs) {
		if (!def.enabled || def.url.isEmpty()) {
			continue;
		}
		auto &rt = store.runtime[def.id];
		if (rt.inFlight) {
			continue;
		}
		if (!force && rt.lastFetchMs > 0 && (now - rt.lastFetchMs < qint64(def.refreshSec) * 1000)) {
			continue;
		}
		const QUrl url(def.url);
		if (!url.isValid() || (url.scheme() != u"https"_q && url.scheme() != u"http"_q)) {
			continue;
		}
		rt.inFlight = true;
		auto req = QNetworkRequest(url);
		req.setHeader(QNetworkRequest::UserAgentHeader, u"MoltenGram/2.0"_q);
		req.setTransferTimeout(12000);
		const auto reply = manager->get(req);
		const auto id = def.id;
		const auto jsonPath = def.jsonPath;
		QObject::connect(reply, &QNetworkReply::finished, reply, [reply, id, jsonPath] {
			reply->deleteLater();
			auto &rtRef = GetCustomPillsStore().runtime[id];
			rtRef.inFlight = false;
			if (Core::Quitting()) {
				return;
			}
			rtRef.lastFetchMs = QDateTime::currentMSecsSinceEpoch();
			if (reply->error() == QNetworkReply::NoError) {
				const auto raw = reply->readAll();
				const auto doc = QJsonDocument::fromJson(raw);
				if (doc.isObject()) {
					const auto val = ExtractJsonPath(QJsonValue(doc.object()), jsonPath);
					if (!val.isEmpty()) {
						rtRef.lastValue = val;
					}
				} else if (doc.isArray()) {
					const auto val = ExtractJsonPath(QJsonValue(doc.array()), jsonPath);
					if (!val.isEmpty()) {
						rtRef.lastValue = val;
					}
				} else {
					const auto plain = QString::fromUtf8(raw).trimmed().left(32);
					if (!plain.isEmpty()) {
						rtRef.lastValue = plain;
					}
				}
			}
		});
	}
}

void ShowCustomPillsBox(not_null<Window::SessionController*> controller) {
	const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu ? u"Конструктор кастомных пиллов"_q : u"Custom Pills Builder"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });
		const auto container = box->verticalLayout();

		Exd::Md3::AddSectionLabel(container, isRu ? u"Новый пилл"_q : u"New Custom Pill"_q);
		const auto formCard = Exd::Md3::AddCard(container, 8);
		const auto fieldMargins = QMargins(16, 2, 16, 6);
		const auto labelField = formCard->add(
			object_ptr<Ui::InputField>(formCard, st::defaultInputField, rpl::single(isRu ? u"Название (напр. TON)"_q : u"Label (e.g. TON)"_q)),
			fieldMargins);
		const auto urlField = formCard->add(
			object_ptr<Ui::InputField>(formCard, st::defaultInputField, rpl::single(u"HTTP(S) JSON URL"_q)),
			fieldMargins);
		const auto pathField = formCard->add(
			object_ptr<Ui::InputField>(formCard, st::defaultInputField, rpl::single(u"JSONPath (e.g. data.price or items[0].val)"_q)),
			fieldMargins);
		const auto fmtField = formCard->add(
			object_ptr<Ui::InputField>(formCard, st::defaultInputField, rpl::single(u"Template ({label}: {v})"_q), u"{label}: {v}"_q),
			fieldMargins);
		const auto colorField = formCard->add(
			object_ptr<Ui::InputField>(formCard, st::defaultInputField, rpl::single(u"Accent Hex (#64B5F6)"_q), u"#64B5F6"_q),
			fieldMargins);

		Exd::Md3::AddCardRow(
			formCard,
			isRu ? u"Добавить кастомный пилл"_q : u"Add Custom Pill"_q,
			isRu ? u"Сохранить и сразу запросить данные"_q : u"Save and fetch live value"_q,
			[=] {
				const auto url = urlField->getLastText().trimmed();
				const auto label = labelField->getLastText().trimmed();
				if (url.isEmpty() || label.isEmpty()) {
					controller->showToast(isRu ? u"Укажите название и URL"_q : u"Enter both label and URL"_q);
					return;
				}
				auto list = CustomPills();
				CustomPillDef d;
				d.id = u"custom_%1"_q.arg(QDateTime::currentMSecsSinceEpoch());
				d.label = label;
				d.url = url;
				d.jsonPath = pathField->getLastText().trimmed();
				d.formatTemplate = fmtField->getLastText().trimmed().isEmpty() ? u"{label}: {v}"_q : fmtField->getLastText().trimmed();
				d.colorHex = colorField->getLastText().trimmed().isEmpty() ? u"#64B5F6"_q : colorField->getLastText().trimmed();
				list.push_back(std::move(d));
				SaveCustomPills(list);
				RefreshCustomPills(true);
				box->closeBox();
				ShowCustomPillsBox(controller);
			});

		Exd::Md3::AddSectionLabel(container, isRu ? u"Импорт и экспорт"_q : u"Import & Export"_q);
		const auto ioCard = Exd::Md3::AddCard(container);
		Exd::Md3::AddCardRow(
			ioCard,
			isRu ? u"Экспорт JSON в буфер"_q : u"Export Pills JSON to Clipboard"_q,
			isRu ? u"Скопировать список пиллов для обмена"_q : u"Copy pill definitions to share"_q,
			[=] {
				if (auto cb = QApplication::clipboard()) {
					cb->setText(QString::fromUtf8(SerializeCustomPillsJson(CustomPills())));
					controller->showToast(isRu ? u"JSON скопирован"_q : u"Copied JSON to clipboard"_q);
				}
			});
		Exd::Md3::AddCardRow(
			ioCard,
			isRu ? u"Импорт JSON из буфера"_q : u"Import Pills JSON from Clipboard"_q,
			isRu ? u"Загрузить массив пиллов из буфера обмена"_q : u"Load pill array from clipboard"_q,
			[=] {
				const auto cb = QApplication::clipboard();
				const auto doc = cb ? QJsonDocument::fromJson(cb->text().toUtf8()) : QJsonDocument();
				if (!doc.isArray()) {
					controller->showToast(isRu ? u"В буфере нет корректного JSON-массива"_q : u"Clipboard does not contain a valid JSON array"_q);
					return;
				}
				std::vector<CustomPillDef> imported;
				for (const auto &v : doc.array()) {
					const auto o = v.toObject();
					CustomPillDef d;
					d.id = o.value(u"id"_q).toString(u"imp_%1"_q.arg(imported.size()));
					d.label = o.value(u"label"_q).toString();
					d.url = o.value(u"url"_q).toString();
					d.jsonPath = o.value(u"jsonPath"_q).toString();
					d.formatTemplate = o.value(u"format"_q).toString(u"{label}: {v}"_q);
					d.colorHex = o.value(u"color"_q).toString(u"#64B5F6"_q);
					d.refreshSec = std::clamp(o.value(u"refreshSec"_q).toInt(60), 10, 86400);
					d.enabled = o.value(u"enabled"_q).toBool(true);
					if (!d.label.isEmpty() && !d.url.isEmpty()) {
						imported.push_back(std::move(d));
					}
				}
				SaveCustomPills(imported);
				RefreshCustomPills(true);
				controller->showToast(isRu ? u"Импортировано: %1"_q.arg(imported.size()) : u"Imported %1 custom pills"_q.arg(imported.size()));
				box->closeBox();
				ShowCustomPillsBox(controller);
			});

		const auto existing = CustomPills();
		if (!existing.empty()) {
			Exd::Md3::AddSectionLabel(
				container,
				isRu ? u"Сохранённые (нажмите для удаления)"_q : u"Saved Custom Pills (click to remove)"_q);
			const auto listCard = Exd::Md3::AddCard(container);
			for (int i = 0; i < int(existing.size()); ++i) {
				const auto &d = existing[i];
				Exd::Md3::AddCardRow(
					listCard,
					d.label,
					d.jsonPath.isEmpty() ? d.url : d.jsonPath,
					[=] {
						auto list = CustomPills();
						if (i >= 0 && i < int(list.size())) {
							list.erase(list.begin() + i);
							SaveCustomPills(list);
						}
						box->closeBox();
						ShowCustomPillsBox(controller);
					},
					isRu ? u"Удалить"_q : u"Remove"_q);
			}
		}
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowDcStatusBox(not_null<Window::SessionController*> controller) {
	const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"Статус дата-центров Telegram"_q
			: u"Telegram Datacenter Status"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto container = box->verticalLayout();
		Exd::Md3::AddSectionLabel(
			container,
			isRu ? u"Задержка до серверов (TCP 443)"_q : u"Live Server Latency (TCP 443)"_q);
		const auto card = Exd::Md3::AddCard(container, 8);

		struct DcRow {
			int id;
			QString region;
			QPointer<Ui::FlatLabel> status;
		};
		auto rows = std::make_shared<std::vector<DcRow>>();
		const std::pair<int, QString> dcs[] = {
			{ 1, u"DC1 - Miami, US"_q },
			{ 2, u"DC2 - Amsterdam, NL"_q },
			{ 3, u"DC3 - Miami, US"_q },
			{ 4, u"DC4 - Amsterdam, NL"_q },
			{ 5, u"DC5 - Singapore, SG"_q },
		};
		for (const auto &[id, region] : dcs) {
			card->add(
				object_ptr<Ui::FlatLabel>(
					card,
					rpl::single(region),
					st::defaultFlatLabel),
				QMargins(16, 6, 16, 0));
			const auto lbl = card->add(
				object_ptr<Ui::FlatLabel>(
					card,
					rpl::single(isRu ? u"Проверка..."_q : u"Checking..."_q),
					st::boxDividerLabel),
				QMargins(16, 1, 16, 6));
			rows->push_back({ id, region, lbl });
		}

		const auto runProbes = [=] {
			auto socketProxy = QNetworkProxy(QNetworkProxy::NoProxy);
			const auto &proxySettings = Core::App().settings().proxy();
			if (proxySettings.isEnabled()) {
				const auto selected = proxySettings.selected();
				if (selected.type == MTP::ProxyData::Type::Socks5
					|| selected.type == MTP::ProxyData::Type::Http) {
					socketProxy = MTP::ToNetworkProxy(selected);
				} else {
					for (const auto &row : *rows) {
						if (row.status) {
							row.status->setText(isRu
								? u"Пропущено (активен MTProto-прокси)"_q
								: u"Skipped (MTProto proxy active)"_q);
						}
					}
					return;
				}
			} else if (proxySettings.isSystem()) {
				socketProxy = QNetworkProxy(QNetworkProxy::DefaultProxy);
			}
			for (const auto &row : *rows) {
				if (row.status) {
					row.status->setText(isRu ? u"Проверка..."_q : u"Checking..."_q);
				}
				const auto host = GetDcHost(row.id);
				auto socket = new QTcpSocket(qApp);
				socket->setProxy(socketProxy);
				const auto guardSocket = QPointer<QTcpSocket>(socket);
				const auto statusLbl = row.status;
				const auto timer = std::make_shared<QElapsedTimer>();
				const auto done = std::make_shared<bool>(false);
				timer->start();
				const auto finish = [guardSocket, statusLbl, done, timer, host, isRu](bool ok) {
					if (*done) {
						return;
					}
					*done = true;
					const auto ms = int(timer->elapsed());
					if (statusLbl) {
						statusLbl->setText(ok
							? (isRu ? u"Доступен  |  %1 ms  (%2)"_q : u"Online  |  %1 ms  (%2)"_q).arg(ms).arg(host)
							: (isRu ? u"Недоступен  (%1)"_q : u"Unreachable  (%1)"_q).arg(host));
					}
					if (guardSocket) {
						guardSocket->abort();
						guardSocket->deleteLater();
					}
				};
				QObject::connect(socket, &QTcpSocket::connected, socket, [finish] { finish(true); });
				QObject::connect(socket, &QTcpSocket::errorOccurred, socket, [finish](QAbstractSocket::SocketError) { finish(false); });
				QTimer::singleShot(4000, socket, [finish] { finish(false); });
				socket->connectToHost(host, 443);
			}
		};

		runProbes();
		box->addLeftButton(rpl::single(isRu ? u"Обновить"_q : u"Refresh"_q), runProbes);
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowSettingsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setWidth(st::boxWideWidth);
		box->setTitle(rpl::single(u"PillStack Information Badges"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });
		const auto container = box->verticalLayout();

		Ui::AddSubsectionTitle(container, rpl::single(u"General"_q));
		Ui::AddSkip(container, 8);

		const auto masterToggle = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Enable PillStack Bar in Sidebar Header"_q),
				st::settingsButtonNoIcon));
		masterToggle->toggleOn(rpl::single(Enabled()));
		masterToggle->toggledChanges() | rpl::on_next([](bool enabled) {
			SetConfigBool(kPillStackEnabledKey, enabled);
			for (const auto w : QApplication::topLevelWidgets()) {
				if (w) w->update();
			}
		}, masterToggle->lifetime());

		const auto posBtn = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				Exd::Config::Instance().intChanges(
					u"pillstack_position"_q
				) | rpl::map([](int v) {
					return (v == 1)
						? u"Position: Bottom of Chat List"_q
						: u"Position: Top of Chat List"_q;
				}),
				st::settingsButtonNoIcon));
		posBtn->setClickedCallback([] {
			const auto next = (Exd::Int(u"pillstack_position"_q) == 1) ? 0 : 1;
			Exd::Config::Instance().setInt(u"pillstack_position"_q, next);
		});

		Ui::AddSkip(container, 16);
		Ui::AddSubsectionTitle(container, rpl::single(u"Telemetry & Hardware Monitors"_q));
		Ui::AddSkip(container, 8);

		const auto pingToggle = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"DC Ping & RTT Latency Badge"_q),
				st::settingsButtonNoIcon));
		pingToggle->toggleOn(rpl::single(PillEnabled(PillType::DcPing)));
		pingToggle->toggledChanges() | rpl::on_next([](bool val) {
			SetPillEnabled(PillType::DcPing, val);
		}, pingToggle->lifetime());

		Ui::AddSkip(container, 4);
		const auto currentPing = CurrentDcPingMs();
		const auto pingLabel = (currentPing >= 0)
			? u"%1ms"_q.arg(currentPing)
			: u"--"_q;
		const auto pingBtn = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Probe Active Data Center Now (DC%1: %2)"_q
					.arg(GetDcPingState().dcId)
					.arg(pingLabel)),
				st::settingsButtonNoIcon));
		pingBtn->setClickedCallback([=] {
			TriggerDcPingProbe(controller);
		});
		const auto dcStatusBtn = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Check All Datacenters (DC1 - DC5)"_q),
				st::settingsButtonNoIcon));
		dcStatusBtn->setClickedCallback([=] {
			ShowDcStatusBox(controller);
		});

		Ui::AddSkip(container, 8);
		const auto speedToggle = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Network Throughput Monitor Badge"_q),
				st::settingsButtonNoIcon));
		speedToggle->toggleOn(rpl::single(PillEnabled(PillType::NetSpeed)));
		speedToggle->toggledChanges() | rpl::on_next([](bool val) {
			SetPillEnabled(PillType::NetSpeed, val);
		}, speedToggle->lifetime());

		Ui::AddSkip(container, 4);
		const auto speedModeBtn = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Cycle Network Speed Mode (Dominant / Download / Upload / Combined)"_q),
				st::settingsButtonNoIcon));
		speedModeBtn->setClickedCallback([=] {
			CycleNetSpeedMode();
		});

		Ui::AddSkip(container, 8);
		const auto ramToggle = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"RAM / Memory Usage Badge"_q),
				st::settingsButtonNoIcon));
		ramToggle->toggleOn(rpl::single(PillEnabled(PillType::Ram)));
		ramToggle->toggledChanges() | rpl::on_next([](bool val) {
			SetPillEnabled(PillType::Ram, val);
		}, ramToggle->lifetime());

		Ui::AddSkip(container, 4);
		const auto ramModeBtn = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Toggle RAM Mode (System Memory % / Telegram Process RSS)"_q),
				st::settingsButtonNoIcon));
		ramModeBtn->setClickedCallback([=] {
			CycleRamMode();
		});

		Ui::AddSkip(container, 16);
		Ui::AddSubsectionTitle(container, rpl::single(u"Privacy & Network Badges"_q));
		Ui::AddSkip(container, 8);

		const auto ghostToggle = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Ghost Mode Status Badge"_q),
				st::settingsButtonNoIcon));
		ghostToggle->toggleOn(rpl::single(PillEnabled(PillType::Ghost)));
		ghostToggle->toggledChanges() | rpl::on_next([](bool val) {
			SetPillEnabled(PillType::Ghost, val);
		}, ghostToggle->lifetime());

		Ui::AddSkip(container, 4);
		const auto proxyToggle = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Proxy Status Badge"_q),
				st::settingsButtonNoIcon));
		proxyToggle->toggleOn(rpl::single(PillEnabled(PillType::Proxy)));
		proxyToggle->toggledChanges() | rpl::on_next([](bool val) {
			SetPillEnabled(PillType::Proxy, val);
		}, proxyToggle->lifetime());

		Ui::AddSkip(container, 16);
		Ui::AddSubsectionTitle(container, rpl::single(u"Live Weather (Open-Meteo)"_q));
		Ui::AddSkip(container, 8);

		const auto weatherToggle = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Open-Meteo Weather Badge"_q),
				st::settingsButtonNoIcon));
		weatherToggle->toggleOn(rpl::single(PillEnabled(PillType::Weather)));
		weatherToggle->toggledChanges() | rpl::on_next([](bool val) {
			SetPillEnabled(PillType::Weather, val);
		}, weatherToggle->lifetime());

		Ui::AddSkip(container, 4);
		const auto unitToggle = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Use Fahrenheit (\u00B0F) instead of Celsius (\u00B0C)"_q),
				st::settingsButtonNoIcon));
		unitToggle->toggleOn(rpl::single(GetWeatherState().isFahrenheit));
		unitToggle->toggledChanges() | rpl::on_next([](bool val) {
			SetWeatherUnit(val ? WeatherUnit::Fahrenheit : WeatherUnit::Celsius);
		}, unitToggle->lifetime());

		Ui::AddSkip(container, 8);
		const auto cityField = container->add(
			object_ptr<Ui::InputField>(
				container,
				st::defaultInputField,
				rpl::single(u"City Name"_q),
				CurrentWeatherCity()));

		Ui::AddSkip(container, 8);
		const auto latField = container->add(
			object_ptr<Ui::InputField>(
				container,
				st::defaultInputField,
				rpl::single(u"Latitude (e.g. 52.5200)"_q),
				ConfigString(kWeatherLatKey, u"52.5200"_q)));

		Ui::AddSkip(container, 8);
		const auto lonField = container->add(
			object_ptr<Ui::InputField>(
				container,
				st::defaultInputField,
				rpl::single(u"Longitude (e.g. 13.4050)"_q),
				ConfigString(kWeatherLonKey, u"13.4050"_q)));

		Ui::AddSkip(container, 8);
		const auto saveWeatherBtn = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Save Weather Location & Fetch"_q),
				st::settingsButtonNoIcon));
		saveWeatherBtn->setClickedCallback([=] {
			SetWeatherLocation(
				cityField->getLastText(),
				latField->getLastText(),
				lonField->getLastText());
		});

		Ui::AddSkip(container, 16);
		Ui::AddSubsectionTitle(container, rpl::single(u"Crypto & Currency Exchange Rates"_q));
		Ui::AddSkip(container, 8);

		const auto ratesToggle = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Exchange Rates Badge"_q),
				st::settingsButtonNoIcon));
		ratesToggle->toggleOn(rpl::single(PillEnabled(PillType::Rates)));
		ratesToggle->toggledChanges() | rpl::on_next([](bool val) {
			SetPillEnabled(PillType::Rates, val);
		}, ratesToggle->lifetime());

		Ui::AddSkip(container, 8);
		const auto tickersField = container->add(
			object_ptr<Ui::InputField>(
				container,
				st::defaultInputField,
				rpl::single(u"Customizable Tickers (comma-separated, e.g. BTC, TON, ETH, SOL, USD/RUB, EUR/RUB)"_q),
				CurrentRatesTickers()));

		Ui::AddSkip(container, 8);
		const auto saveTickersBtn = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Save Tickers & Refresh Rates"_q),
				st::settingsButtonNoIcon));
		saveTickersBtn->setClickedCallback([=] {
			SetRatesTickers(tickersField->getLastText());
		});

		Ui::AddSkip(container, 12);
		Ui::AddSubsectionTitle(container, rpl::single(u"Additional Telemetry & Ticker Pills"_q));
		Ui::AddSkip(container, 6);
		const auto addSimpleToggle = [&](const QString &label, PillType t) {
			const auto btn = container->add(
				object_ptr<Ui::SettingsButton>(
					container,
					rpl::single(label),
					st::settingsButtonNoIcon));
			btn->toggleOn(rpl::single(PillEnabled(t)));
			btn->toggledChanges() | rpl::on_next([t](bool val) {
				SetPillEnabled(t, val);
			}, btn->lifetime());
		};
		addSimpleToggle(u"CPU Usage Badge"_q, PillType::Cpu);
		addSimpleToggle(u"Cache Size Badge"_q, PillType::Cache);
		addSimpleToggle(u"Dedicated BTC Badge"_q, PillType::Btc);
		addSimpleToggle(u"Dedicated ETH Badge"_q, PillType::Eth);
		addSimpleToggle(u"Dedicated USD Badge"_q, PillType::Usd);
		addSimpleToggle(u"Dedicated EUR Badge"_q, PillType::Eur);
		Ui::AddSkip(container, 8);
		const auto customPillsBtn = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(u"Custom Pills Builder (HTTP / JSONPath)..."_q),
				st::settingsButtonNoIcon));
		customPillsBtn->setClickedCallback([=] {
			ShowCustomPillsBox(controller);
		});

		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace Exd::PillStack
