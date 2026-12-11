#include "exd/exd_app_icon.h"

#include "exd/exd_config.h"
#include "settings.h"
#include "lang/lang_keys.h"
#include "core/application.h"
#include "main/main_domain.h"
#include "tray.h"
#include "ui/painter.h"
#include "window/main_window.h"

#include <QtCore/QBuffer>
#include <QtCore/QSettings>
#include <QtCore/QStandardPaths>

#ifdef Q_OS_WIN
#include <shlobj.h>
#include <shobjidl.h>
#endif

namespace Exd::AppIcon {
namespace {

[[nodiscard]] QColor Lighter(QColor color, float64 amount) {
	return QColor(
		color.red() + int((255 - color.red()) * amount),
		color.green() + int((255 - color.green()) * amount),
		color.blue() + int((255 - color.blue()) * amount));
}

[[nodiscard]] QColor AccentColor() {
#ifdef Q_OS_WIN
	const auto settings = QSettings(
		u"HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\DWM"_q,
		QSettings::NativeFormat);
	const auto value = settings.value(u"AccentColor"_q);
	if (value.isValid()) {
		const auto abgr = value.toUInt();
		return QColor(abgr & 0xFF, (abgr >> 8) & 0xFF, (abgr >> 16) & 0xFF);
	}
#endif
	return QColor(34, 135, 203);
}

[[nodiscard]] const QImage &Glyph() {
	static const auto result = QImage(u":/gui/art/app_icon_glyph.png"_q)
		.convertToFormat(QImage::Format_ARGB32_Premultiplied);
	return result;
}

[[nodiscard]] QString IconFolder() {
	return cWorkingDir() + u"tdata/app_icons"_q;
}

[[nodiscard]] QString IconPath(const QString &id, bool square) {
	return IconFolder()
		+ u"/MoltenGram_"_q
		+ (id.isEmpty() ? u"default"_q : id)
		+ (square ? u"_square"_q : u"_round"_q)
		+ u".ico"_q;
}

void RemoveOldIcons(const QString &keep) {
	const auto dir = QDir(IconFolder());
	for (const auto &info : dir.entryInfoList(
			{ u"exDesktop.ico"_q, u"exDesktop_*.ico"_q, u"MoltenGram.ico"_q, u"MoltenGram_*.ico"_q },
			QDir::Files)) {
		if (info.absoluteFilePath() != QFileInfo(keep).absoluteFilePath()) {
			QFile::remove(info.absoluteFilePath());
		}
	}
}

[[nodiscard]] QByteArray IconFile(const QString &id, bool square) {
	const auto sizes = std::vector<int>{ 16, 24, 32, 48, 64, 128, 256 };
	auto images = std::vector<QByteArray>();
	for (const auto size : sizes) {
		auto bytes = QByteArray();
		auto buffer = QBuffer(&bytes);
		buffer.open(QIODevice::WriteOnly);
		Render(size, id, square).save(&buffer, "PNG");
		images.push_back(bytes);
	}
	auto result = QByteArray();
	const auto push16 = [&](int value) {
		result.append(char(value & 0xFF));
		result.append(char((value >> 8) & 0xFF));
	};
	const auto push32 = [&](int value) {
		push16(value & 0xFFFF);
		push16((value >> 16) & 0xFFFF);
	};
	push16(0);
	push16(1);
	push16(int(sizes.size()));
	auto offset = 6 + 16 * int(sizes.size());
	for (auto i = 0; i != int(sizes.size()); ++i) {
		const auto size = sizes[i];
		result.append(char(size >= 256 ? 0 : size));
		result.append(char(size >= 256 ? 0 : size));
		result.append(char(0));
		result.append(char(0));
		push16(1);
		push16(32);
		push32(int(images[i].size()));
		push32(offset);
		offset += int(images[i].size());
	}
	for (const auto &image : images) {
		result.append(image);
	}
	return result;
}

#ifdef Q_OS_WIN
void SetShortcutIcon(const QString &link, const QString &icon) {
	if (!QFile::exists(link)) {
		return;
	}
	auto shellLink = (IShellLinkW*)nullptr;
	if (FAILED(CoCreateInstance(
			CLSID_ShellLink,
			nullptr,
			CLSCTX_INPROC_SERVER,
			IID_PPV_ARGS(&shellLink)))) {
		return;
	}
	auto file = (IPersistFile*)nullptr;
	if (SUCCEEDED(shellLink->QueryInterface(IID_PPV_ARGS(&file)))) {
		const auto path = QDir::toNativeSeparators(link).toStdWString();
		if (SUCCEEDED(file->Load(path.c_str(), STGM_READWRITE))) {
			const auto location = QDir::toNativeSeparators(icon)
				.toStdWString();
			shellLink->SetIconLocation(location.c_str(), 0);
			file->Save(path.c_str(), TRUE);
			SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, path.c_str(), nullptr);
		}
		file->Release();
	}
	shellLink->Release();
}
[[nodiscard]] QString LinkTarget(const QString &link) {
	auto result = QString();
	auto shellLink = (IShellLinkW*)nullptr;
	if (FAILED(CoCreateInstance(
			CLSID_ShellLink,
			nullptr,
			CLSCTX_INPROC_SERVER,
			IID_PPV_ARGS(&shellLink)))) {
		return result;
	}
	auto file = (IPersistFile*)nullptr;
	if (SUCCEEDED(shellLink->QueryInterface(IID_PPV_ARGS(&file)))) {
		const auto path = QDir::toNativeSeparators(link).toStdWString();
		if (SUCCEEDED(file->Load(path.c_str(), STGM_READ))) {
			WCHAR target[MAX_PATH] = { 0 };
			if (SUCCEEDED(shellLink->GetPath(target, MAX_PATH, nullptr, 0))) {
				result = QDir::fromNativeSeparators(
					QString::fromWCharArray(target)).toLower();
			}
		}
		file->Release();
	}
	shellLink->Release();
	return result;
}

[[nodiscard]] bool OwnTarget(const QString &target) {
	if (target.isEmpty()) {
		return false;
	}
	const auto exe = QDir::fromNativeSeparators(
		QCoreApplication::applicationFilePath()).toLower();
	if (target == exe) {
		return true;
	}
	const auto dir = QFileInfo(exe).absolutePath() + '/';
	return target.startsWith(dir)
		&& QFileInfo(target).fileName().startsWith(u"unins"_q)
		&& target.endsWith(u".exe"_q);
}

void UpdateLinksIn(const QString &folder, const QString &icon, int depth) {
	const auto dir = QDir(folder);
	if (!dir.exists()) {
		return;
	}
	for (const auto &info : dir.entryInfoList({ u"*.lnk"_q }, QDir::Files)) {
		if (OwnTarget(LinkTarget(info.absoluteFilePath()))) {
			SetShortcutIcon(info.absoluteFilePath(), icon);
		}
	}
	if (depth > 0) {
		for (const auto &info : dir.entryInfoList(
				QDir::Dirs | QDir::NoDotAndDotDot)) {
			UpdateLinksIn(info.absoluteFilePath(), icon, depth - 1);
		}
	}
}

void UpdateUninstallIcon(const QString &icon) {
	const auto key = std::wstring(
		L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\"
		L"{7D324782-E0D8-4A3C-BCF8-ECABD916542F}_is1");
	auto handle = HKEY();
	if (RegOpenKeyExW(
			HKEY_CURRENT_USER,
			key.c_str(),
			0,
			KEY_SET_VALUE | KEY_QUERY_VALUE,
			&handle) != ERROR_SUCCESS) {
		return;
	}
	auto location = std::array<wchar_t, MAX_PATH * 2>();
	auto locationSize = DWORD(location.size() * sizeof(wchar_t));
	auto type = DWORD();
	const auto read = RegQueryValueExW(
		handle,
		L"InstallLocation",
		nullptr,
		&type,
		reinterpret_cast<BYTE*>(location.data()),
		&locationSize);
	const auto installed = (read == ERROR_SUCCESS)
		? QDir::cleanPath(QDir::fromNativeSeparators(
			QString::fromWCharArray(location.data())))
		: QString();
	const auto own = QDir::cleanPath(QCoreApplication::applicationDirPath());
	if (installed.isEmpty()
		|| installed.compare(own, Qt::CaseInsensitive) != 0) {
		RegCloseKey(handle);
		return;
	}
	const auto value = QDir::toNativeSeparators(icon).toStdWString();
	RegSetValueExW(
		handle,
		L"DisplayIcon",
		0,
		REG_SZ,
		reinterpret_cast<const BYTE*>(value.c_str()),
		DWORD((value.size() + 1) * sizeof(wchar_t)));
	RegCloseKey(handle);
}
#endif

} // namespace

std::vector<Variant> Variants() {
	const auto accent = AccentColor();
	return {
		{ QString(), QColor(), QColor(), QColor(), u":/gui/art/molten_icons/default.png"_q },
		{ u"accent"_q, accent, Lighter(accent, 0.35), Qt::white },
		{ u"classic"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/classic.png"_q },
		{ u"light"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/light.png"_q },
		{ u"altsquad_dark"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/altsquad_dark.png"_q },
		{ u"altsquad"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/altsquad.png"_q },
		{ u"magma"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/magma.png"_q },
		{ u"blueprint_dark"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/blueprint_dark.png"_q },
		{ u"blueprint_light"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/blueprint_light.png"_q },
		{ u"mono_dark"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/mono_dark.png"_q },
		{ u"mono_light"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/mono_light.png"_q },
		{ u"nothing"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/nothing.png"_q },
		{ u"nothing_light"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/nothing_light.png"_q },
		{ u"google"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/google.png"_q },
		{ u"proton"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/proton.png"_q },
		{ u"exteragram_dark"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/exteragram_dark.png"_q },
		{ u"exteragram"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/exteragram.png"_q },
		{ u"coffee"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/coffee.png"_q },
		{ u"coffee_light"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/coffee_light.png"_q },
		{ u"damagedfile"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/damagedfile.png"_q },
		{ u"damagedfile_light"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/damagedfile_light.png"_q },
		{ u"aero"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/aero.png"_q },
		{ u"aerosolid"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/aerosolid.png"_q },
		{ u"aqua"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/aqua.png"_q },
		{ u"dreams"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/dreams.png"_q },
		{ u"childhood"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/childhood.png"_q },
		{ u"schizophrenia"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/schizophrenia.png"_q },
		{ u"winter"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/winter.png"_q },
		{ u"glacier"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/glacier.png"_q },
		{ u"sunrise"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/sunrise.png"_q },
		{ u"sunshine"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/sunshine.png"_q },
		{ u"coral"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/coral.png"_q },
		{ u"candy"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/candy.png"_q },
		{ u"burning"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/burning.png"_q },
		{ u"rage"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/rage.png"_q },
		{ u"toxic"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/toxic.png"_q },
		{ u"onyx"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/onyx.png"_q },
		{ u"stone"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/stone.png"_q },
		{ u"star"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/star.png"_q },
		{ u"cinema"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/cinema.png"_q },
		{ u"pizza"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/pizza.png"_q },
		{ u"beer"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/beer.png"_q },
		{ u"sad"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/sad.png"_q },
		{ u"stilllife"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/stilllife.png"_q },
		{ u"yinyang"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/yinyang.png"_q },
		{ u"anotherchance"_q, QColor(), QColor(), QColor(), u":/gui/art/molten_icons/anotherchance.png"_q },
	};
}

QString Title(const QString &id) {
	if (id.isEmpty()) {
		return tr::lng_exd_app_icon_default(tr::now);
	} else if (id == u"accent"_q) {
		return tr::lng_exd_app_icon_accent(tr::now);
	} else if (id == u"classic"_q || id == u"molten_classic"_q) {
		return u"Molten Classic"_q;
	} else if (id == u"light"_q) {
		return u"Molten Light"_q;
	} else if (id == u"altsquad_dark"_q) {
		return u"AltSquad Dark"_q;
	} else if (id == u"altsquad"_q) {
		return u"AltSquad Light"_q;
	} else if (id == u"magma"_q) {
		return u"Magma"_q;
	} else if (id == u"blueprint_dark"_q) {
		return u"Blueprint Dark"_q;
	} else if (id == u"blueprint_light"_q) {
		return u"Blueprint Light"_q;
	} else if (id == u"mono_dark"_q) {
		return u"Mono Dark"_q;
	} else if (id == u"mono_light"_q) {
		return u"Mono Light"_q;
	} else if (id == u"nothing"_q || id == u"molten_nothing"_q) {
		return u"Nothing"_q;
	} else if (id == u"nothing_light"_q) {
		return u"Nothing Light"_q;
	} else if (id == u"google"_q || id == u"molten_google"_q) {
		return u"Google"_q;
	} else if (id == u"proton"_q) {
		return u"Proton"_q;
	} else if (id == u"exteragram_dark"_q) {
		return u"exteraGram Dark"_q;
	} else if (id == u"exteragram"_q) {
		return u"exteraGram"_q;
	} else if (id == u"coffee"_q) {
		return u"Coffee"_q;
	} else if (id == u"coffee_light"_q) {
		return u"Coffee Light"_q;
	} else if (id == u"damagedfile"_q) {
		return u"Damaged File"_q;
	} else if (id == u"damagedfile_light"_q) {
		return u"Damaged File Light"_q;
	} else if (id == u"aero"_q) {
		return u"Aero"_q;
	} else if (id == u"aerosolid"_q) {
		return u"Aero Solid"_q;
	} else if (id == u"aqua"_q) {
		return u"Aqua"_q;
	} else if (id == u"dreams"_q) {
		return u"Dreams"_q;
	} else if (id == u"childhood"_q) {
		return u"Childhood"_q;
	} else if (id == u"schizophrenia"_q) {
		return u"Schizophrenia"_q;
	} else if (id == u"winter"_q) {
		return u"Winter"_q;
	} else if (id == u"glacier"_q) {
		return u"Glacier"_q;
	} else if (id == u"sunrise"_q) {
		return u"Sunrise"_q;
	} else if (id == u"sunshine"_q) {
		return u"Sunshine"_q;
	} else if (id == u"coral"_q) {
		return u"Coral"_q;
	} else if (id == u"candy"_q) {
		return u"Candy"_q;
	} else if (id == u"burning"_q) {
		return u"Burning"_q;
	} else if (id == u"rage"_q) {
		return u"Rage"_q;
	} else if (id == u"toxic"_q) {
		return u"Toxic"_q;
	} else if (id == u"onyx"_q) {
		return u"Onyx"_q;
	} else if (id == u"stone"_q) {
		return u"Stone"_q;
	} else if (id == u"star"_q) {
		return u"Star"_q;
	} else if (id == u"cinema"_q) {
		return u"Cinema"_q;
	} else if (id == u"pizza"_q) {
		return u"Pizza"_q;
	} else if (id == u"beer"_q) {
		return u"Beer"_q;
	} else if (id == u"sad"_q) {
		return u"Sad"_q;
	} else if (id == u"stilllife"_q) {
		return u"Still Life"_q;
	} else if (id == u"yinyang"_q) {
		return u"Yin-Yang"_q;
	} else if (id == u"anotherchance"_q) {
		return u"Another Chance"_q;
	}
	return id;
}

QImage Render(int size, const QString &id, bool square) {
	const auto variants = Variants();
	const auto i = ranges::find(variants, id, &Variant::id);
	const auto &variant = (i != end(variants)) ? *i : variants.front();

	auto result = QImage(
		QSize(size, size),
		QImage::Format_ARGB32_Premultiplied);
	result.fill(Qt::transparent);

	if (!variant.image.isEmpty()) {
		auto p = QPainter(&result);
		auto hq = PainterHighQualityEnabler(p);
		const auto rect = QRectF(0, 0, size, size);
		auto path = QPainterPath();
		if (square) {
			path.addRoundedRect(rect, size * 0.23, size * 0.23);
		} else {
			path.addEllipse(rect);
		}
		p.setClipPath(path);
		p.drawImage(rect, QImage(variant.image).scaled(
			size,
			size,
			Qt::IgnoreAspectRatio,
			Qt::SmoothTransformation));
		return result;
	}

	auto glyph = Glyph().scaled(
		size,
		size,
		Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation);
	{
		auto p = QPainter(&glyph);
		p.setCompositionMode(QPainter::CompositionMode_SourceIn);
		p.fillRect(glyph.rect(), variant.fg);
	}

	auto p = QPainter(&result);
	auto hq = PainterHighQualityEnabler(p);
	auto gradient = QLinearGradient(0, size, size, 0);
	gradient.setColorAt(0., variant.from);
	gradient.setColorAt(1., variant.to);
	p.setPen(Qt::NoPen);
	p.setBrush(gradient);
	const auto rect = QRectF(0, 0, size, size);
	if (square) {
		const auto radius = size * 0.23;
		p.drawRoundedRect(rect, radius, radius);
	} else {
		p.drawEllipse(rect);
	}
	p.drawImage(0, 0, glyph);
	return result;
}

QImage Current(int size) {
	return Render(
		size,
		Exd::String(u"app_icon"_q),
		Exd::Bool(u"app_icon_square"_q));
}

void ApplyToShortcuts() {
#ifdef Q_OS_WIN
	const auto id = Exd::String(u"app_icon"_q);
	const auto square = Exd::Bool(u"app_icon_square"_q);
	auto icon = QCoreApplication::applicationFilePath();
	if (!id.isEmpty() || square) {
		const auto path = IconPath(id, square);
		QDir().mkpath(QFileInfo(path).absolutePath());
		auto file = QFile(path);
		if (file.open(QIODevice::WriteOnly)) {
			file.write(IconFile(id, square));
			file.close();
			icon = path;
		}
	}
	for (const auto location : {
			QStandardPaths::ApplicationsLocation,
			QStandardPaths::DesktopLocation }) {
		for (const auto &folder : QStandardPaths::standardLocations(
				location)) {
			UpdateLinksIn(folder, icon, 1);
		}
	}
	const auto appData = QDir::fromNativeSeparators(
		qEnvironmentVariable("APPDATA"));
	UpdateLinksIn(
		appData + u"/Microsoft/Internet Explorer/Quick Launch"_q,
		icon,
		2);
	UpdateLinksIn(
		QDir::fromNativeSeparators(qEnvironmentVariable("PROGRAMDATA"))
			+ u"/Microsoft/Windows/Start Menu/Programs"_q,
		icon,
		1);
	UpdateUninstallIcon(icon);
	RemoveOldIcons(icon);
	SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
#endif
}

void Apply() {
	ApplyToShortcuts();
	Window::RefreshLogo();
	Window::OverrideApplicationIcon(Window::Logo());
	Core::App().refreshApplicationIcon();
	Core::App().tray().updateIconCounters();
	Core::App().domain().notifyUnreadBadgeChanged();
}

void MakeDefaultClient() {
#ifdef Q_OS_WIN
	for (const auto protocol : { L"tg", L"tonsite", L"ton" }) {
		const auto path = std::wstring(
			L"Software\\Microsoft\\Windows\\Shell\\Associations\\"
			L"UrlAssociations\\") + protocol + L"\\UserChoice";
		RegDeleteTreeW(HKEY_CURRENT_USER, path.c_str());
		RegDeleteKeyW(HKEY_CURRENT_USER, path.c_str());
	}
#endif
	Core::Application::RegisterUrlScheme();
#ifdef Q_OS_WIN
	SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
#endif
}

} // namespace Exd::AppIcon
