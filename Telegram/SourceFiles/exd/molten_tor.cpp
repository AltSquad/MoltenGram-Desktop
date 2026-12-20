/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "exd/molten_tor.h"

#include "base/weak_ptr.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "lang/lang_keys.h"
#include "mtproto/mtproto_proxy_data.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "ui/abstract_button.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QPointer>
#include <QtCore/QProcess>
#include <QtCore/QRegularExpression>
#include <QtCore/QStandardPaths>
#include <QtCore/QTextStream>
#include <QtCore/QTimer>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QTcpSocket>

namespace Exd::Tor {
namespace {

const auto kKeyEnabled = u"molten_tor_enabled"_q;
const auto kKeyAutoStart = u"molten_tor_autostart"_q;
const auto kKeyBinary = u"molten_tor_binary"_q;
const auto kKeyPort = u"molten_tor_port"_q;
const auto kKeyExitCountry = u"tor_exit_country"_q;
const auto kKeyBridgeType = u"tor_bridge_type"_q;
const auto kKeyCustomBridges = u"tor_custom_bridges"_q;

struct TorState {
	QProcess *process = nullptr;
	Status status;
	MTP::ProxyData proxy;
	bool proxyApplied = false;
};

[[nodiscard]] TorState &State() {
	static auto state = TorState();
	return state;
}

[[nodiscard]] bool IsRuLocale() {
	return Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
}

[[nodiscard]] QString TorDataDir() {
	return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
		+ u"/molten_tor"_q;
}

[[nodiscard]] QString ResolveTransportPlugin(const QString &name) {
#ifdef Q_OS_WIN
	const auto bundled = QCoreApplication::applicationDirPath()
		+ u"/tor/"_q + name + u".exe"_q;
	if (QFile::exists(bundled)) {
		return bundled;
	}
	const auto found = QStandardPaths::findExecutable(name + u".exe"_q);
	return found.isEmpty() ? (name + u".exe"_q) : found;
#else
	const auto bundled = QCoreApplication::applicationDirPath()
		+ u"/tor/"_q + name;
	if (QFile::exists(bundled)) {
		return bundled;
	}
	const auto found = QStandardPaths::findExecutable(name);
	return found.isEmpty() ? name : found;
#endif
}

[[nodiscard]] bool IsOurTorProxy(const MTP::ProxyData &p, int port) {
	return p.type == MTP::ProxyData::Type::Socks5
		&& p.host == u"127.0.0.1"_q
		&& int(p.port) == port;
}

void ApplyTorProxy(int port) {
	if (!Core::IsAppLaunched() || Core::Quitting()) {
		return;
	}
	auto &st = State();
	st.proxy = MTP::ProxyData();
	st.proxy.type = MTP::ProxyData::Type::Socks5;
	st.proxy.host = u"127.0.0.1"_q;
	st.proxy.port = uint32(port);
	Core::App().setCurrentProxy(
		st.proxy,
		MTP::ProxyData::Settings::Enabled);
	st.proxyApplied = true;
}

void DisableTorProxy() {
	if (!Core::IsAppLaunched() || Core::Quitting()) {
		return;
	}
	auto &st = State();
	const auto &settings = Core::App().settings().proxy();
	if (settings.isEnabled() && IsOurTorProxy(settings.selected(), st.status.socksPort)) {
		Core::App().setCurrentProxy(
			settings.selected(),
			MTP::ProxyData::Settings::Disabled);
	}
	st.proxyApplied = false;
}

[[nodiscard]] QString NormalizeBridgeLine(const QString &raw) {
	auto line = raw.trimmed();
	if (line.isEmpty() || line.startsWith(u"#"_q)) {
		return QString();
	}
	if (line.startsWith(u"Bridge "_q, Qt::CaseInsensitive)) {
		return line;
	}
	return u"Bridge "_q + line;
}

} // namespace

bool Enabled() {
	return Exd::Bool(kKeyEnabled);
}

void SetEnabled(bool enabled) {
	Exd::Config::Instance().setBool(kKeyEnabled, enabled);
}

bool AutoStart() {
	return Exd::Bool(kKeyAutoStart);
}

void SetAutoStart(bool enabled) {
	Exd::Config::Instance().setBool(kKeyAutoStart, enabled);
}

int SocksPort() {
	const auto rawPort = Exd::Int(kKeyPort);
	return (rawPort >= 1024 && rawPort <= 65000) ? rawPort : 9055;
}

void SetSocksPort(int port) {
	if (port >= 1024 && port <= 65000) {
		Exd::Config::Instance().setInt(kKeyPort, port);
	}
}

QString BinaryPath() {
	return Exd::String(kKeyBinary).trimmed();
}

void SetBinaryPath(const QString &path) {
	Exd::Config::Instance().setString(kKeyBinary, path.trimmed());
}

QString ExitCountry() {
	return Exd::String(kKeyExitCountry).trimmed().toLower();
}

void SetExitCountry(const QString &code) {
	Exd::Config::Instance().setString(kKeyExitCountry, code.trimmed().toLower());
}

int SelectedBridgeType() {
	const auto val = Exd::Int(kKeyBridgeType);
	return (val >= 0 && val <= int(BridgeType::Custom)) ? val : 0;
}

void SetSelectedBridgeType(int type) {
	const auto clamped = std::clamp(type, 0, int(BridgeType::Custom));
	Exd::Config::Instance().setInt(kKeyBridgeType, clamped);
}

QString CustomBridges() {
	return Exd::String(kKeyCustomBridges);
}

void SetCustomBridges(const QString &lines) {
	Exd::Config::Instance().setString(kKeyCustomBridges, lines);
}

std::vector<QString> ExitCountryCodes() {
	return {
		QString(),
		u"us"_q,
		u"de"_q,
		u"nl"_q,
		u"ch"_q,
		u"se"_q,
		u"fi"_q,
		u"fr"_q,
		u"gb"_q,
		u"ca"_q,
		u"jp"_q,
		u"sg"_q,
		u"no"_q,
		u"at"_q,
		u"is"_q,
	};
}

QString ExitCountryDisplayName(const QString &code, bool isRu) {
	const auto c = code.trimmed().toLower();
	if (c.isEmpty()) {
		return isRu
			? u"\u0410\u0432\u0442\u043E (\u043B\u044E\u0431\u0430\u044F \u0441\u0442\u0440\u0430\u043D\u0430)"_q
			: u"Auto (Any Country)"_q;
	}
	if (c == u"us"_q) return isRu ? u"\u0421\u0428\u0410 (US)"_q : u"United States (US)"_q;
	if (c == u"de"_q) return isRu ? u"\u0413\u0435\u0440\u043C\u0430\u043D\u0438\u044F (DE)"_q : u"Germany (DE)"_q;
	if (c == u"nl"_q) return isRu ? u"\u041D\u0438\u0434\u0435\u0440\u043B\u0430\u043D\u0434\u044B (NL)"_q : u"Netherlands (NL)"_q;
	if (c == u"ch"_q) return isRu ? u"\u0428\u0432\u0435\u0439\u0446\u0430\u0440\u0438\u044F (CH)"_q : u"Switzerland (CH)"_q;
	if (c == u"se"_q) return isRu ? u"\u0428\u0432\u0435\u0446\u0438\u044F (SE)"_q : u"Sweden (SE)"_q;
	if (c == u"fi"_q) return isRu ? u"\u0424\u0438\u043D\u043B\u044F\u043D\u0434\u0438\u044F (FI)"_q : u"Finland (FI)"_q;
	if (c == u"fr"_q) return isRu ? u"\u0424\u0440\u0430\u043D\u0446\u0438\u044F (FR)"_q : u"France (FR)"_q;
	if (c == u"gb"_q) return isRu ? u"\u0412\u0435\u043B\u0438\u043A\u043E\u0431\u0440\u0438\u0442\u0430\u043D\u0438\u044F (GB)"_q : u"United Kingdom (GB)"_q;
	if (c == u"ca"_q) return isRu ? u"\u041A\u0430\u043D\u0430\u0434\u0430 (CA)"_q : u"Canada (CA)"_q;
	if (c == u"jp"_q) return isRu ? u"\u042F\u043F\u043E\u043D\u0438\u044F (JP)"_q : u"Japan (JP)"_q;
	if (c == u"sg"_q) return isRu ? u"\u0421\u0438\u043D\u0433\u0430\u043F\u0443\u0440 (SG)"_q : u"Singapore (SG)"_q;
	if (c == u"no"_q) return isRu ? u"\u041D\u043E\u0440\u0432\u0435\u0433\u0438\u044F (NO)"_q : u"Norway (NO)"_q;
	if (c == u"at"_q) return isRu ? u"\u0410\u0432\u0441\u0442\u0440\u0438\u044F (AT)"_q : u"Austria (AT)"_q;
	if (c == u"is"_q) return isRu ? u"\u0418\u0441\u043B\u0430\u043D\u0434\u0438\u044F (IS)"_q : u"Iceland (IS)"_q;
	return c.toUpper();
}

QString BridgeTypeDisplayName(int type, bool isRu) {
	switch (BridgeType(type)) {
	case BridgeType::None:
		return isRu ? u"\u0411\u0435\u0437 \u043C\u043E\u0441\u0442\u043E\u0432 (\u043F\u0440\u044F\u043C\u043E\u0435)"_q : u"None (Direct)"_q;
	case BridgeType::Obfs4:
		return u"obfs4"_q;
	case BridgeType::Snowflake:
		return u"snowflake"_q;
	case BridgeType::Meek:
		return u"meek"_q;
	case BridgeType::Custom:
		return isRu ? u"\u0421\u0432\u043E\u0438 \u043C\u043E\u0441\u0442\u044B"_q : u"Custom"_q;
	}
	return isRu ? u"\u0411\u0435\u0437 \u043C\u043E\u0441\u0442\u043E\u0432"_q : u"None"_q;
}

QString ResolveBinaryPath() {
	const auto custom = BinaryPath();
	if (!custom.isEmpty() && QFile::exists(custom)) {
		return custom;
	}
#ifdef Q_OS_WIN
	const auto bundled = QCoreApplication::applicationDirPath() + u"/tor/tor.exe"_q;
	if (QFile::exists(bundled)) {
		return bundled;
	}
	const auto found = QStandardPaths::findExecutable(u"tor.exe"_q);
	return found.isEmpty() ? u"tor.exe"_q : found;
#else
	const auto bundled = QCoreApplication::applicationDirPath() + u"/tor/tor"_q;
	if (QFile::exists(bundled)) {
		return bundled;
	}
	const auto found = QStandardPaths::findExecutable(u"tor"_q);
	return found.isEmpty() ? u"tor"_q : found;
#endif
}

bool CheckBinaryAvailable(const QString &path) {
	if (path.isEmpty()) {
		return false;
	}
	const auto info = QFileInfo(path);
	if (info.exists() && info.isFile()) {
		return info.isExecutable();
	}
	return !QStandardPaths::findExecutable(path).isEmpty();
}

bool CheckPortListening(int port) {
	if (port < 1024 || port > 65000) {
		return false;
	}
	QTcpSocket socket;
	socket.connectToHost(QHostAddress::LocalHost, quint16(port));
	const auto ok = socket.waitForConnected(120);
	if (ok) {
		socket.disconnectFromHost();
	}
	return ok;
}

QString TorrcFilePath() {
	return TorDataDir() + u"/torrc"_q;
}

QString BuildTorrcContent() {
	const auto dataDir = TorDataDir();
	const auto port = SocksPort();
	const auto country = ExitCountry();
	const auto bridgeType = BridgeType(SelectedBridgeType());
	const auto customLines = CustomBridges().split('\n', Qt::SkipEmptyParts);

	QStringList out;
	out << u"# Auto-generated by MoltenGram Desktop"_q;
	out << (u"SocksPort 127.0.0.1:"_q + QString::number(port));
	out << (u"DataDirectory "_q + dataDir);
	out << u"Log notice stdout"_q;

	if (!country.isEmpty()) {
		out << (u"ExitNodes {"_q + country + u"}"_q);
		out << u"StrictNodes 1"_q;
	}

	if (bridgeType != BridgeType::None) {
		out << u"UseBridges 1"_q;
		switch (bridgeType) {
		case BridgeType::Obfs4: {
			const auto plugin = ResolveTransportPlugin(u"obfs4proxy"_q);
			out << (u"ClientTransportPlugin obfs4 exec "_q + plugin);
			for (const auto &raw : customLines) {
				const auto norm = NormalizeBridgeLine(raw);
				if (!norm.isEmpty()) {
					out << norm;
				}
			}
			break;
		}
		case BridgeType::Snowflake: {
			const auto plugin = ResolveTransportPlugin(u"snowflake-client"_q);
			out << (u"ClientTransportPlugin snowflake exec "_q + plugin);
			auto added = false;
			for (const auto &raw : customLines) {
				const auto norm = NormalizeBridgeLine(raw);
				if (!norm.isEmpty()) {
					out << norm;
					added = true;
				}
			}
			if (!added) {
				out << u"Bridge snowflake 192.0.2.3:80 2B280B23E1107BB62ABFC40DDCC8824814F80A72 fingerprint=2B280B23E1107BB62ABFC40DDCC8824814F80A72 url=https://snowflake-broker.torproject.net.global.prod.fastly.net/ fronts=cdn.sstatic.net,www.phpmyadmin.net ice=stun:stun.l.google.com:19302,stun:stun.antisip.com:3478 utls-imitate=hellorandomizedalpn"_q;
			}
			break;
		}
		case BridgeType::Meek: {
			const auto plugin = ResolveTransportPlugin(u"meek-client"_q);
			out << (u"ClientTransportPlugin meek_lite exec "_q + plugin);
			auto added = false;
			for (const auto &raw : customLines) {
				const auto norm = NormalizeBridgeLine(raw);
				if (!norm.isEmpty()) {
					out << norm;
					added = true;
				}
			}
			if (!added) {
				out << u"Bridge meek_lite 192.0.2.2:2 97700DFE9F483596DDA6264C4D7DF7641E1E39CE url=https://meek.azureedge.net/ front=ajax.aspnetcdn.com"_q;
			}
			break;
		}
		case BridgeType::Custom: {
			for (const auto &raw : customLines) {
				const auto norm = NormalizeBridgeLine(raw);
				if (!norm.isEmpty()) {
					out << norm;
				}
			}
			break;
		}
		case BridgeType::None:
			break;
		}
	}

	return out.join('\n') + '\n';
}

bool WriteTorrcFile() {
	const auto dataDir = TorDataDir();
	if (!QDir().mkpath(dataDir)) {
		return false;
	}
	QFile file(TorrcFilePath());
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
		return false;
	}
	QTextStream stream(&file);
	stream << BuildTorrcContent();
	file.close();
	return true;
}

Status CurrentStatus() {
	auto s = State().status;
	s.socksPort = s.running ? s.socksPort : SocksPort();
	s.binaryPath = ResolveBinaryPath();
	s.binaryFound = CheckBinaryAvailable(s.binaryPath);
	s.portListening = s.running && CheckPortListening(s.socksPort);
	s.torrcPath = TorrcFilePath();
	s.exitCountry = ExitCountry();
	s.bridgeType = SelectedBridgeType();
	return s;
}

bool Start() {
	auto &st = State();
	if (st.process && st.process->state() != QProcess::NotRunning) {
		return true;
	}
	const auto dataDir = TorDataDir();
	QDir().mkpath(dataDir);
	st.status.socksPort = SocksPort();
	st.status.bootstrapPercent = 0;
	st.status.binaryPath = ResolveBinaryPath();
	st.status.binaryFound = CheckBinaryAvailable(st.status.binaryPath);
	st.status.torrcPath = TorrcFilePath();
	st.status.exitCountry = ExitCountry();
	st.status.bridgeType = SelectedBridgeType();
	st.status.lastMessage = u"Starting Tor..."_q;

	if (!WriteTorrcFile()) {
		st.status.running = false;
		st.status.lastMessage = u"Failed to write torrc configuration file"_q;
		return false;
	}

	if (!st.process) {
		st.process = new QProcess(QCoreApplication::instance());
		QObject::connect(st.process, &QProcess::readyReadStandardOutput, st.process, [=] {
			auto &s = State();
			const auto out = QString::fromUtf8(s.process->readAllStandardOutput());
			static const QRegularExpression bsRe(u"Bootstrapped (\\d+)%"_q);
			auto it = bsRe.globalMatch(out);
			while (it.hasNext()) {
				const auto m = it.next();
				s.status.bootstrapPercent = m.captured(1).toInt();
			}
			if (s.status.bootstrapPercent >= 100 && !s.proxyApplied && Enabled()) {
				ApplyTorProxy(s.status.socksPort);
			}
			const auto lines = out.split('\n', Qt::SkipEmptyParts);
			if (!lines.isEmpty()) {
				s.status.lastMessage = lines.last().trimmed();
			}
		});
		QObject::connect(
			st.process,
			QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
			st.process,
			[=](int, QProcess::ExitStatus) {
				auto &s = State();
				s.status.running = false;
				s.status.bootstrapPercent = 0;
				DisableTorProxy();
			});
	}

	const QStringList args = {
		u"-f"_q, TorrcFilePath(),
	};
	st.process->start(st.status.binaryPath, args);
	if (!st.process->waitForStarted(2000)) {
		st.status.running = false;
		st.status.lastMessage = u"Failed to start tor binary (install tor or set path)"_q;
		return false;
	}
	st.status.running = true;
	return true;
}

void Stop() {
	auto &st = State();
	if (st.process && st.process->state() != QProcess::NotRunning) {
		st.process->terminate();
		if (!st.process->waitForFinished(1500)) {
			st.process->kill();
		}
	}
	DisableTorProxy();
	st.status.running = false;
	st.status.bootstrapPercent = 0;
	st.status.lastMessage = u"Stopped"_q;
}

void Restart() {
	Stop();
	Start();
}

void ShowSettingsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"\u0412\u0441\u0442\u0440\u043E\u0435\u043D\u043D\u044B\u0439 Tor"_q
			: u"Built-in Tor Proxy"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		const auto weakController = base::make_weak(controller);

		const auto formatDiag = [=](const Status &cur) {
			auto text = cur.running
				? ((isRu ? u"\u0417\u0430\u043F\u0443\u0449\u0435\u043D, Bootstrap "_q : u"Running, bootstrap "_q)
					+ QString::number(cur.bootstrapPercent) + u"%"_q)
				: (isRu ? u"\u041E\u0441\u0442\u0430\u043D\u043E\u0432\u043B\u0435\u043D"_q : u"Stopped"_q);
			text += u"\nSOCKS5 127.0.0.1:"_q + QString::number(cur.socksPort)
				+ (cur.portListening
					? (isRu ? u" (\u0441\u043B\u0443\u0448\u0430\u0435\u0442)"_q : u" (listening)"_q)
					: (isRu ? u" (\u043D\u0435 \u0430\u043A\u0442\u0438\u0432\u0435\u043D)"_q : u" (closed)"_q));
			text += (isRu ? u"\n\u0411\u0438\u043D\u0430\u0440\u043D\u0438\u043A: "_q : u"\nBinary: "_q)
				+ cur.binaryPath
				+ (cur.binaryFound
					? (isRu ? u" [\u043D\u0430\u0439\u0434\u0435\u043D]"_q : u" [OK]"_q)
					: (isRu ? u" [\u043D\u0435 \u043D\u0430\u0439\u0434\u0435\u043D]"_q : u" [Missing]"_q));
			if (!cur.lastMessage.isEmpty()) {
				text += u"\n"_q + cur.lastMessage;
			}
			return text;
		};

		Exd::Md3::AddSectionLabel(
			content,
			isRu ? u"\u0414\u0438\u0430\u0433\u043D\u043E\u0441\u0442\u0438\u043A\u0430"_q : u"Diagnostics"_q);
		const auto statusCard = Exd::Md3::AddCard(content, 8);
		const auto statusLabel = statusCard->add(
			object_ptr<Ui::FlatLabel>(
				statusCard,
				formatDiag(CurrentStatus()),
				st::boxLabel),
			style::margins(
				style::ConvertScale(16),
				style::ConvertScale(6),
				style::ConvertScale(16),
				style::ConvertScale(6)));
		const auto weakStatus = QPointer<Ui::FlatLabel>(statusLabel);
		const auto refreshStatus = [=] {
			if (const auto lbl = weakStatus.data()) {
				lbl->setText(formatDiag(CurrentStatus()));
			}
		};

		const auto timer = new QTimer(box);
		timer->setInterval(1000);
		QObject::connect(timer, &QTimer::timeout, box, refreshStatus);
		timer->start();
		box->lifetime().add([timer] {
			timer->stop();
		});

		Ui::AddSkip(content, style::ConvertScale(8));
		const auto toggleCard = Exd::Md3::AddCard(content);
		Exd::Md3::AddCardToggle(
			toggleCard,
			isRu ? u"\u0412\u043A\u043B\u044E\u0447\u0438\u0442\u044C \u043B\u043E\u043A\u0430\u043B\u044C\u043D\u044B\u0439 Tor"_q : u"Enable local Tor daemon"_q,
			Enabled(),
			[=](bool value) {
				SetEnabled(value);
				if (value) {
					if (!Start()) {
						if (const auto c = weakController.get()) {
							c->showToast(CurrentStatus().lastMessage);
						}
					}
				} else {
					Stop();
				}
				refreshStatus();
			});

		Exd::Md3::AddCardToggle(
			toggleCard,
			isRu ? u"\u0410\u0432\u0442\u043E\u0437\u0430\u043F\u0443\u0441\u043A Tor"_q : u"Auto-start Tor on launch"_q,
			AutoStart(),
			[=](bool value) {
				SetAutoStart(value);
			});

		Exd::Md3::AddSectionLabel(
			content,
			isRu ? u"\u0414\u0435\u0439\u0441\u0442\u0432\u0438\u044F"_q : u"Actions"_q);
		const auto actionsCard = Exd::Md3::AddCard(content);
		Exd::Md3::AddCardRow(
			actionsCard,
			isRu ? u"\u041F\u0435\u0440\u0435\u0437\u0430\u043F\u0443\u0441\u0442\u0438\u0442\u044C Tor"_q : u"Restart Tor"_q,
			isRu ? u"\u041F\u0440\u0438\u043C\u0435\u043D\u0438\u0442\u044C torrc \u0438 \u043D\u043E\u0432\u0443\u044E \u0446\u0435\u043F\u043E\u0447\u043A\u0443"_q : u"Apply torrc and obtain a fresh circuit"_q,
			[=] {
				Restart();
				refreshStatus();
				if (const auto c = weakController.get()) {
					c->showToast(CurrentStatus().lastMessage);
				}
			});

		Ui::AddSkip(content, style::ConvertScale(8));
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace Exd::Tor
