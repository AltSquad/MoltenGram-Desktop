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
#include "mtproto/mtproto_proxy_data.h"
#include "lang/lang_keys.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "exd/exd_md3.h"
#include "ui/abstract_button.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QPointer>
#include <QtCore/QProcess>
#include <QtCore/QRegularExpression>
#include <QtCore/QStandardPaths>
#include <QtCore/QTimer>

namespace Exd::Tor {
namespace {

const auto kKeyEnabled = u"molten_tor_enabled"_q;
const auto kKeyBinary = u"molten_tor_binary"_q;
const auto kKeyPort = u"molten_tor_port"_q;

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

[[nodiscard]] QString ResolveTorBinary() {
	const auto custom = Exd::String(kKeyBinary).trimmed();
	if (!custom.isEmpty() && QFile::exists(custom)) {
		return custom;
	}
#ifdef Q_OS_WIN
	const auto bundled = QCoreApplication::applicationDirPath() + u"/tor/tor.exe"_q;
	if (QFile::exists(bundled)) {
		return bundled;
	}
	return u"tor.exe"_q;
#else
	const auto bundled = QCoreApplication::applicationDirPath() + u"/tor/tor"_q;
	if (QFile::exists(bundled)) {
		return bundled;
	}
	return u"tor"_q;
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

} // namespace

bool Enabled() {
	return Exd::Bool(kKeyEnabled);
}

Status CurrentStatus() {
	return State().status;
}

bool Start() {
	auto &st = State();
	if (st.process && st.process->state() != QProcess::NotRunning) {
		return true;
	}
	const auto dataDir = TorDataDir();
	QDir().mkpath(dataDir);
	const auto rawPort = Exd::Int(kKeyPort);
	st.status.socksPort = (rawPort >= 1024 && rawPort <= 65000) ? rawPort : 9055;
	st.status.bootstrapPercent = 0;
	st.status.lastMessage = u"Starting Tor..."_q;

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
		u"--SocksPort"_q, QString::number(st.status.socksPort),
		u"--DataDirectory"_q, dataDir,
	};
	st.process->start(ResolveTorBinary(), args);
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

		const auto st = CurrentStatus();
		const auto formatDiag = [=](const Status &cur) {
			if (cur.running) {
				auto text = (isRu
					? u"\u0417\u0430\u043F\u0443\u0449\u0435\u043D, Bootstrap "_q
					: u"Running, bootstrap "_q)
					+ QString::number(cur.bootstrapPercent)
					+ u"%  |  SOCKS5 127.0.0.1:"_q
					+ QString::number(cur.socksPort);
				if (!cur.lastMessage.isEmpty()) {
					text += u"\n"_q + cur.lastMessage;
				}
				return text;
			}
			auto text = isRu
				? u"\u041E\u0441\u0442\u0430\u043D\u043E\u0432\u043B\u0435\u043D"_q
				: u"Stopped"_q;
			if (!cur.lastMessage.isEmpty() && cur.lastMessage != u"Stopped"_q) {
				text += u" — "_q + cur.lastMessage;
			}
			return text;
		};

		content->add(
			object_ptr<Ui::FlatLabel>(
				content,
				rpl::single(isRu
					? u"\u0410\u0432\u0442\u043E\u043C\u0430\u0442\u0438\u0447\u0435\u0441\u043A\u0438\u0439 \u043B\u043E\u043A\u0430\u043B\u044C\u043D\u044B\u0439 SOCKS5-\u043F\u0440\u043E\u043A\u0441\u0438 \u0447\u0435\u0440\u0435\u0437 \u0432\u0441\u0442\u0440\u043E\u0435\u043D\u043D\u044B\u0439 \u0434\u0435\u043C\u043E\u043D Tor."_q
					: u"Automatic local SOCKS5 proxy routed through a local Tor daemon."_q),
				st::boxDividerLabel),
			style::margins(
				style::ConvertScale(18),
				style::ConvertScale(2),
				style::ConvertScale(18),
				style::ConvertScale(6)));

		Exd::Md3::AddSectionLabel(
			content,
			isRu ? u"\u0421\u0442\u0430\u0442\u0443\u0441"_q : u"Status"_q);
		const auto statusCard = Exd::Md3::AddCard(content, 8);
		const auto statusLabel = statusCard->add(
			object_ptr<Ui::FlatLabel>(
				statusCard,
				formatDiag(st),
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
				Exd::Config::Instance().setBool(kKeyEnabled, value);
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

		Exd::Md3::AddSectionLabel(content, isRu ? u"\u041D\u0430\u0441\u0442\u0440\u043E\u0439\u043A\u0438"_q : u"Settings"_q);
		const auto settingsCard = Exd::Md3::AddCard(content, 8);
		const auto fieldMargins = style::margins(
			style::ConvertScale(16),
			style::ConvertScale(4),
			style::ConvertScale(16),
			style::ConvertScale(8));
		const auto rawSavedPort = Exd::Int(kKeyPort);
		const auto initialPort = (rawSavedPort >= 1024 && rawSavedPort <= 65000)
			? rawSavedPort
			: 9055;
		const auto portField = settingsCard->add(
			object_ptr<Ui::InputField>(
				settingsCard,
				st::defaultInputField,
				rpl::single(isRu
					? u"SOCKS5 \u043F\u043E\u0440\u0442 Tor (1024\u201365000, \u043F\u043E \u0443\u043C\u043E\u043B\u0447\u0430\u043D\u0438\u044E 9055)"_q
					: u"Tor SOCKS5 port (1024-65000, default 9055)"_q),
				QString::number(initialPort)),
			fieldMargins);
		portField->changes(
		) | rpl::on_next([=] {
			auto ok = false;
			const auto parsed = portField->getLastText().trimmed().toInt(&ok);
			if (ok && parsed >= 1024 && parsed <= 65000) {
				Exd::Config::Instance().setInt(kKeyPort, parsed);
			}
		}, portField->lifetime());

		const auto binField = settingsCard->add(
			object_ptr<Ui::InputField>(
				settingsCard,
				st::defaultInputField,
				rpl::single(isRu ? u"\u041F\u0443\u0442\u044C \u043A \u0431\u0438\u043D\u0430\u0440\u043D\u0438\u043A\u0443 tor (\u043F\u0443\u0441\u0442\u043E = \u0430\u0432\u0442\u043E)"_q : u"Path to tor binary (empty = auto)"_q),
				Exd::String(kKeyBinary)),
			fieldMargins);
		binField->changes(
		) | rpl::on_next([=] {
			Exd::Config::Instance().setString(kKeyBinary, binField->getLastText().trimmed());
		}, binField->lifetime());

		Exd::Md3::AddSectionLabel(
			content,
			isRu ? u"\u0414\u0435\u0439\u0441\u0442\u0432\u0438\u044F"_q : u"Actions"_q);
		const auto actionsCard = Exd::Md3::AddCard(content);
		Exd::Md3::AddCardRow(
			actionsCard,
			isRu ? u"\u041F\u0435\u0440\u0435\u0437\u0430\u043F\u0443\u0441\u0442\u0438\u0442\u044C \u0446\u0435\u043F\u043E\u0447\u043A\u0443 Tor"_q : u"Restart Tor Circuit"_q,
			isRu ? u"\u041F\u043E\u043B\u0443\u0447\u0438\u0442\u044C \u043D\u043E\u0432\u044B\u0439 \u043C\u0430\u0440\u0448\u0440\u0443\u0442"_q : u"Obtain a fresh route"_q,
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
