#include "extera/exd_plugin_webview.h"

#include "base/platform/base_platform_info.h"

#include "extera/extera_plugins.h"
#include "core/application.h"
#include "main/main_session.h"
#include "storage/storage_account.h"
#include "ui/widgets/separate_panel.h"
#include "ui/rp_widget.h"
#include "webview/webview_embed.h"
#include "webview/webview_interface.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "styles/style_layers.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QUrl>
#include <QtCore/QUuid>
#include <QtGui/QGuiApplication>
#include <QtGui/QScreen>

namespace Extera::PluginWeb {
namespace {

struct Entry {
	std::unique_ptr<Ui::SeparatePanel> panel;
	std::unique_ptr<Webview::Window> webview;
	QString owner;
	bool closing = false;
};

base::flat_map<int64, std::unique_ptr<Entry>> Entries;

[[nodiscard]] QByteArray BridgeScript() {
	return R"(
(function () {
	if (window.exd) return;
	var handlers = [];
	var post = function (body) {
		try { window.external.invoke(JSON.stringify(body)); } catch (e) {}
	};
	window.exd = {
		send: function (data) { post({ event: 'message', data: data }); },
		close: function () { post({ event: 'close' }); },
		onMessage: function (fn) { handlers.push(fn); },
		_deliver: function (data) {
			for (var i = 0; i < handlers.length; ++i) {
				try { handlers[i](data); } catch (e) {}
			}
		},
		_interface: function (name) {
			window[name] = new Proxy({}, {
				get: function (target, method) {
					return function () {
						post({
							event: 'call',
							iface: name,
							method: String(method),
							args: Array.prototype.slice.call(arguments)
						});
					};
				}
			});
		}
	};
	window.addEventListener('error', function (e) {
		post({ event: 'console', level: 'error', text: String(e.message) });
	});
	var log = console.log;
	console.log = function () {
		post({ event: 'console', level: 'log', text: Array.prototype.join.call(arguments, ' ') });
		return log.apply(console, arguments);
	};
})();
)";
}

void Notify(int64 id, QJsonObject event) {
	event.insert(u"type"_q, u"webview"_q);
	event.insert(u"id"_q, double(id));
	Extera::Plugins::Call(u"event"_q, event);
}

[[nodiscard]] Window::SessionController *ActiveSession() {
	if (const auto window = Core::App().activeWindow()) {
		return window->sessionController();
	}
	return nullptr;
}

[[nodiscard]] int EffectivePort(const QUrl &url) {
	if (const auto port = url.port(); port > 0) {
		return port;
	}
	const auto scheme = url.scheme().toLower();
	if (scheme == u"https"_q || scheme == u"wss"_q) {
		return 443;
	}
	if (scheme == u"http"_q || scheme == u"ws"_q) {
		return 80;
	}
	return -1;
}

[[nodiscard]] bool SameOrigin(const QUrl &a, const QUrl &b) {
	return a.isValid()
		&& b.isValid()
		&& !a.scheme().isEmpty()
		&& !a.host().isEmpty()
		&& a.scheme().compare(b.scheme(), Qt::CaseInsensitive) == 0
		&& a.host().compare(b.host(), Qt::CaseInsensitive) == 0
		&& EffectivePort(a) == EffectivePort(b);
}

[[nodiscard]] bool IsHttpsUrl(const QString &raw) {
	const auto parsed = QUrl(raw);
	return parsed.isValid()
		&& parsed.scheme().compare(u"https"_q, Qt::CaseInsensitive) == 0
		&& !parsed.host().isEmpty();
}

[[nodiscard]] bool IsAllowedInterfaceName(const QString &name) {
	static const auto kIdentifier = QRegularExpression(
		u"^[A-Za-z_$][A-Za-z0-9_$]{0,63}$"_q);
	if (!kIdentifier.match(name).hasMatch()) {
		return false;
	}
	static const auto kReserved = base::flat_set<QString>{
		u"exd"_q,
		u"external"_q,
		u"__proto__"_q,
		u"constructor"_q,
		u"prototype"_q,
		u"window"_q,
		u"document"_q,
		u"globalThis"_q,
		u"self"_q,
		u"top"_q,
		u"parent"_q,
		u"location"_q,
		u"eval"_q,
		u"Function"_q,
		u"Object"_q,
		u"Proxy"_q,
		u"Reflect"_q,
		u"console"_q,
		u"fetch"_q,
		u"XMLHttpRequest"_q,
		u"WebSocket"_q,
	};
	return !kReserved.contains(name);
}

[[nodiscard]] Webview::StorageId IsolatedStorageId(
		not_null<Window::SessionController*> controller,
		const QString &owner,
		int64 id) {
	auto storageId = controller->session().local().resolveStorageIdOther();
	const auto key = owner.isEmpty()
		? (u"id_"_q + QString::number(id))
		: QString::fromLatin1(QCryptographicHash::hash(
			owner.toUtf8(),
			QCryptographicHash::Sha256).toHex().left(16));
	if (!storageId.path.isEmpty()) {
		storageId.path += u"_plugin_"_q + key;
		QDir().mkpath(storageId.path);
	}
	if (!storageId.token.isEmpty()) {
		auto bytes = QCryptographicHash::hash(
			storageId.token + ':' + key.toUtf8(),
			QCryptographicHash::Sha256).left(16);
		bytes[6] = char((uchar(bytes[6]) & 0x0F) | 0x40);
		bytes[8] = char((uchar(bytes[8]) & 0x3F) | 0x80);
		if (storageId.token.size() == 16) {
			storageId.token = bytes;
		} else if (storageId.token.size() == 36) {
			storageId.token = QUuid::fromRfc4122(bytes).toByteArray(
				QUuid::WithoutBraces);
		} else {
			storageId.token = QByteArray::fromStdString(
				Webview::GenerateStorageToken());
		}
	}
	return storageId;
}

} // namespace

void Open(const QString &payload) {
	const auto data = QJsonDocument::fromJson(payload.toUtf8()).object();
	const auto id = int64(data.value(u"id"_q).toDouble());
	const auto title = data.value(u"title"_q).toString();
	const auto html = data.value(u"html"_q).toString();
	const auto url = data.value(u"url"_q).toString();
	const auto netOff = data.value(u"net_off"_q).toBool(true);
	const auto requestedBase = data.value(u"base_url"_q).toString();
	const auto baseUrl = (!netOff && IsHttpsUrl(requestedBase))
		? requestedBase
		: u"https://plugin.moltengram.local/"_q;
	const auto width = std::clamp(data.value(u"width"_q).toInt(420), 240, 1600);
	const auto height = std::clamp(data.value(u"height"_q).toInt(640), 200, 1200);
	const auto interfaces = data.value(u"interfaces"_q).toArray();
	if (!url.isEmpty() && (netOff || !IsHttpsUrl(url))) {
		Notify(id, QJsonObject{ { u"event"_q, u"error"_q }, { u"reason"_q, u"network"_q } });
		return;
	}
	const auto controller = ActiveSession();
	if (!controller || Entries.contains(id)) {
		return;
	}
	auto entry = std::make_unique<Entry>();
	entry->owner = data.value(u"owner"_q).toString();
	const auto raw = entry.get();
	raw->panel = std::make_unique<Ui::SeparatePanel>();
	const auto panel = raw->panel.get();
	panel->setWindowFlag(Qt::WindowStaysOnTopHint, false);
	panel->setTitle(rpl::single(title));
	panel->setInnerSize(QSize(width, height), true);
	panel->showInner(base::make_unique_q<Ui::RpWidget>(panel));
	const auto body = panel->inner();
	panel->closeRequests() | rpl::on_next([=] {
		Close(id);
	}, panel->lifetime());

	raw->webview = std::make_unique<Webview::Window>(
		body,
		Webview::WindowConfig{
			.opaqueBg = st::windowBg->c,
			.storageId = IsolatedStorageId(controller, entry->owner, id),
		});
	const auto webview = raw->webview.get();
	if (!webview->widget()) {
		Notify(id, QJsonObject{ { u"event"_q, u"error"_q } });
		return;
	}
	webview->widget()->show();
	body->sizeValue() | rpl::on_next([=](QSize size) {
		const auto it = Entries.find(id);
		if (it != Entries.end() && !it->second->closing && it->second->webview) {
			if (const auto widget = it->second->webview->widget()) {
				widget->setGeometry(QRect(QPoint(), size));
			}
		}
	}, body->lifetime());
	webview->setMessageHandler([=](const QJsonDocument &message) {
		const auto object = message.object();
		crl::on_main(panel, [=] {
			if (object.value(u"event"_q).toString() == u"close"_q) {
				Close(id);
				return;
			}
			Notify(id, object);
		});
	});
	auto document = QString();
	auto initialDataUrl = QString();
	if (url.isEmpty()) {
		const auto connect = netOff ? u"'none'"_q : u"https: wss:"_q;
		const auto remote = netOff ? QString() : u" https:"_q;
		const auto policy = u"default-src data: blob: 'unsafe-inline' 'unsafe-eval'"_q + remote
			+ u"; object-src 'none'; manifest-src 'none'; base-uri 'none'; form-action 'none'; "_q
			+ u"worker-src data: blob:"_q + remote + u"; "_q
			+ u"img-src data: blob:"_q + remote + u"; media-src data: blob:"_q + remote
			+ u"; font-src data:"_q + remote + u"; style-src 'unsafe-inline' data:"_q + remote
			+ u"; script-src 'unsafe-inline' 'unsafe-eval' data: blob:"_q + remote
			+ u"; connect-src "_q + connect + u"; frame-src data: blob:"_q + remote + u";"_q;
		document = u"<meta http-equiv=\"Content-Security-Policy\" content=\""_q
			+ policy
			+ u"\">"_q
			+ html;
		if (!Platform::IsLinux()) {
			initialDataUrl = u"data:text/html;charset=utf-8;base64,"_q
				+ QString::fromLatin1(document.toUtf8().toBase64());
		}
	}
	const auto allowInitialData = std::make_shared<bool>(!initialDataUrl.isEmpty());
	const auto parsedOrigin = QUrl(url.isEmpty() ? baseUrl : url);
	webview->setNavigationPolicyHandler([=](const QString &uri, bool newWindow) {
		if (uri == u"about:blank"_q) {
			return true;
		}
		if (*allowInitialData && uri == initialDataUrl) {
			*allowInitialData = false;
			return true;
		}
		const auto parsed = QUrl(uri);
		const auto scheme = parsed.scheme().toLower();
		if (scheme == u"data"_q
			|| scheme == u"javascript"_q
			|| scheme == u"blob"_q
			|| scheme == u"file"_q
			|| scheme == u"vbscript"_q) {
			return false;
		}
		if (scheme == u"https"_q && SameOrigin(parsed, parsedOrigin)) {
			return true;
		}
		if (netOff || scheme != u"https"_q) {
			return false;
		}
		const auto allowed = Extera::Plugins::Call(u"event"_q, QJsonObject{
			{ u"type"_q, u"webview_nav"_q },
			{ u"id"_q, double(id) },
			{ u"url"_q, uri },
			{ u"new_window"_q, newWindow },
		}).toBool();
		return allowed;
	});
	webview->setNavigationDoneHandler([=](bool success) {
		Notify(id, QJsonObject{
			{ u"event"_q, u"loaded"_q },
			{ u"success"_q, success },
		});
	});
	auto init = BridgeScript();
	for (const auto &value : interfaces) {
		const auto ifaceName = value.toString();
		if (!IsAllowedInterfaceName(ifaceName)) {
			continue;
		}
		init += "\nwindow.exd._interface("
			+ QJsonDocument(QJsonArray{ ifaceName }).toJson(
				QJsonDocument::Compact).mid(1).chopped(1)
			+ ");";
	}
	static auto quitHooked = false;
	if (!quitHooked && qApp) {
		quitHooked = true;
		QObject::connect(qApp, &QCoreApplication::aboutToQuit, [] {
			CloseAll();
		});
	}
	const auto parent = controller->widget()->geometry();
	panel->move(
		parent.x() + (parent.width() - panel->width()) / 2,
		parent.y() + (parent.height() - panel->height()) / 2);
	Entries.emplace(id, std::move(entry));
	webview->init(init);
	if (!url.isEmpty()) {
		webview->navigate(url);
	} else if (Platform::IsLinux()) {
		webview->loadHtml(document, baseUrl);
	} else {
		webview->navigate(initialDataUrl);
	}
	if (const auto it = Entries.find(id);
		it != Entries.end() && !it->second->closing && it->second->panel) {
		it->second->panel->showAndActivate();
	}
}

bool Owns(int64 id, const QString &owner) {
	if (owner.isEmpty()) {
		return false;
	}
	const auto it = Entries.find(id);
	if (it == Entries.end() || it->second->owner.isEmpty()) {
		return false;
	}
	return it->second->owner == owner;
}

void Eval(int64 id, const QString &script) {
	const auto it = Entries.find(id);
	if (it == Entries.end() || !it->second->webview) {
		return;
	}
	it->second->webview->eval(script.toUtf8());
}

void Close(int64 id) {
	const auto it = Entries.find(id);
	if (it == Entries.end() || it->second->closing) {
		return;
	}
	it->second->closing = true;
	auto entry = std::move(it->second);
	Entries.erase(it);
	entry->webview = nullptr;
	if (entry->panel) {
		entry->panel->hide();
	}
	Notify(id, QJsonObject{ { u"event"_q, u"closed"_q } });
	crl::on_main([entry = std::shared_ptr<Entry>(std::move(entry))] {});
}

void CloseAll() {
	auto ids = std::vector<int64>();
	for (const auto &[id, entry] : Entries) {
		ids.push_back(id);
	}
	for (const auto id : ids) {
		Close(id);
	}
}

} // namespace Extera::PluginWeb
