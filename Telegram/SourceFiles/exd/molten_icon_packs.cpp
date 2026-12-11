/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop and exteraGram.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "exd/molten_icon_packs.h"

#include "base/weak_ptr.h"
#include "exd/exd_config.h"
#include "lang/lang_keys.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QHash>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QStandardPaths>
#include <QtGui/QPainter>
#include <QtSvg/QSvgRenderer>
#include <QtWidgets/QFileDialog>

namespace Exd::IconPacks {
namespace {

const auto kKeyActivePack = u"molten_active_icon_pack"_q;

[[nodiscard]] bool IsRuLocale() {
	return Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
}

[[nodiscard]] QString PacksRootDir() {
	return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
		+ u"/molten_iconpacks"_q;
}

[[nodiscard]] QHash<QString, QPixmap> &PixmapCache() {
	static auto cache = QHash<QString, QPixmap>();
	return cache;
}

[[nodiscard]] PackInfo ReadPackDir(const QString &dirPath) {
	PackInfo info;
	const auto dir = QDir(dirPath);
	info.id = dir.dirName();
	info.name = info.id;
	info.directory = dir.absolutePath();

	QFile manifest(dir.filePath(u"manifest.json"_q));
	if (manifest.open(QIODevice::ReadOnly)) {
		const auto obj = QJsonDocument::fromJson(manifest.readAll()).object();
		if (const auto n = obj.value(u"name"_q).toString().trimmed(); !n.isEmpty()) {
			info.name = n;
		}
		info.author = obj.value(u"author"_q).toString().trimmed();
		info.version = obj.value(u"version"_q).toString().trimmed();
	}

	const auto svgs = dir.entryList({ u"*.svg"_q }, QDir::Files);
	info.iconCount = int(svgs.size());
	return info;
}

} // namespace

QString ActivePackId() {
	return Exd::String(kKeyActivePack).trimmed();
}

void SetActivePackId(const QString &packId) {
	Exd::Config::Instance().setString(kKeyActivePack, packId.trimmed());
	Exd::Config::Instance().saveNow();
	ClearRenderCache();
}

std::vector<PackInfo> InstalledPacks() {
	std::vector<PackInfo> result;
	const auto root = QDir(PacksRootDir());
	if (!root.exists()) {
		return result;
	}
	const auto entries = root.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
	for (const auto &entry : entries) {
		auto info = ReadPackDir(root.filePath(entry));
		if (info.iconCount > 0 || QFile::exists(root.filePath(entry + u"/manifest.json"_q))) {
			result.push_back(std::move(info));
		}
	}
	return result;
}

bool InstallPackFromFolder(const QString &folderPath, QString *errorOut) {
	const auto src = QDir(folderPath);
	if (!src.exists()) {
		if (errorOut) *errorOut = u"Source folder does not exist"_q;
		return false;
	}
	const auto svgs = src.entryList({ u"*.svg"_q }, QDir::Files);
	if (svgs.isEmpty()) {
		if (errorOut) *errorOut = u"No SVG icons found in selected folder"_q;
		return false;
	}
	const auto id = src.dirName();
	const auto destPath = PacksRootDir() + u"/"_q + id;
	QDir().mkpath(destPath);
	const auto dest = QDir(destPath);

	if (QFile::exists(src.filePath(u"manifest.json"_q))) {
		QFile::remove(dest.filePath(u"manifest.json"_q));
		QFile::copy(src.filePath(u"manifest.json"_q), dest.filePath(u"manifest.json"_q));
	}
	for (const auto &svg : svgs) {
		QFile::remove(dest.filePath(svg));
		QFile::copy(src.filePath(svg), dest.filePath(svg));
	}
	ClearRenderCache();
	return true;
}

void RemovePack(const QString &packId) {
	if (packId.isEmpty()) {
		return;
	}
	if (ActivePackId() == packId) {
		SetActivePackId(QString());
	}
	QDir(PacksRootDir() + u"/"_q + packId).removeRecursively();
	ClearRenderCache();
}

QPixmap RenderIcon(
		const QString &iconName,
		const QSize &logicalSize,
		const QColor &tintColor,
		qreal devicePixelRatio) {
	const auto packId = ActivePackId();
	if (packId.isEmpty() || iconName.isEmpty() || !logicalSize.isValid()) {
		return {};
	}
	const auto key = packId + u":"_q + iconName + u":"_q
		+ QString::number(logicalSize.width()) + u"x"_q + QString::number(logicalSize.height())
		+ u":"_q + QString::number(tintColor.rgba(), 16)
		+ u":"_q + QString::number(int(devicePixelRatio * 100));
	auto &cache = PixmapCache();
	if (const auto it = cache.constFind(key); it != cache.constEnd()) {
		return it.value();
	}

	const auto svgPath = PacksRootDir() + u"/"_q + packId + u"/"_q + iconName + u".svg"_q;
	if (!QFile::exists(svgPath)) {
		return {};
	}
	QSvgRenderer renderer(svgPath);
	if (!renderer.isValid()) {
		return {};
	}

	const auto physSize = QSize(
		std::max(1, int(std::lround(logicalSize.width() * devicePixelRatio))),
		std::max(1, int(std::lround(logicalSize.height() * devicePixelRatio))));
	QPixmap pix(physSize);
	pix.setDevicePixelRatio(devicePixelRatio);
	pix.fill(Qt::transparent);

	QPainter p(&pix);
	p.setRenderHint(QPainter::Antialiasing, true);
	renderer.render(&p, QRectF(0, 0, logicalSize.width(), logicalSize.height()));
	if (tintColor.isValid()) {
		p.setCompositionMode(QPainter::CompositionMode_SourceIn);
		p.fillRect(QRectF(0, 0, logicalSize.width(), logicalSize.height()), tintColor);
	}
	p.end();

	cache.insert(key, pix);
	return pix;
}

void ClearRenderCache() {
	PixmapCache().clear();
}

void ShowIconPacksBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		box->setTitle(rpl::single(isRu
			? u"\u0418\u043A\u043E\u043D\u043F\u0430\u043A\u0438 \u0438\u043D\u0442\u0435\u0440\u0444\u0435\u0439\u0441\u0430"_q
			: u"UI Icon Packs"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		const auto listWrap = content->add(object_ptr<Ui::VerticalLayout>(box));
		const auto weakBox = base::make_weak(box.get());
		const auto weakList = QPointer<Ui::VerticalLayout>(listWrap);
		const auto weakController = base::make_weak(controller);
		const auto rebuild = box->lifetime().make_state<Fn<void()>>();

		*rebuild = [=] {
			if (!weakBox || !weakList) {
				return;
			}
			while (weakList->count() > 0) {
				delete weakList->widgetAt(0);
			}
			const auto active = ActivePackId();
			const auto defLabel = (active.isEmpty() ? u"[Active] "_q : QString())
				+ (isRu ? u"\u0421\u0442\u0430\u043D\u0434\u0430\u0440\u0442\u043D\u044B\u0435 \u0438\u043A\u043E\u043D\u043A\u0438"_q : u"Default Icons"_q);
			const auto defBtn = weakList->add(
				object_ptr<Ui::SettingsButton>(
					weakList,
					rpl::single(defLabel),
					st::settingsButtonNoIcon));
			defBtn->setClickedCallback([=] {
				SetActivePackId(QString());
				if (weakBox && *rebuild) (*rebuild)();
			});

			for (const auto &pack : InstalledPacks()) {
				auto label = (active == pack.id ? u"[Active] "_q : QString())
					+ pack.name + u" ("_q + QString::number(pack.iconCount) + u" SVG)"_q;
				const auto btn = weakList->add(
					object_ptr<Ui::SettingsButton>(
						weakList,
						rpl::single(label),
						st::settingsButtonNoIcon));
				btn->setClickedCallback([=] {
					SetActivePackId(pack.id);
					if (weakBox && *rebuild) (*rebuild)();
				});
			}
			weakList->resizeToWidth(weakBox->width());
		};
		(*rebuild)();

		box->addButton(rpl::single(isRu ? u"\u0423\u0441\u0442\u0430\u043D\u043E\u0432\u0438\u0442\u044C \u0438\u0437 \u043F\u0430\u043F\u043A\u0438"_q : u"Install from Folder"_q), [=] {
			const auto folder = QFileDialog::getExistingDirectory(
				nullptr,
				isRu ? u"\u0412\u044B\u0431\u0435\u0440\u0438\u0442\u0435 \u043F\u0430\u043F\u043A\u0443 \u0441 SVG-\u0438\u043A\u043E\u043D\u043A\u0430\u043C\u0438"_q : u"Select SVG Icon Pack Folder"_q);
			if (folder.isEmpty()) {
				return;
			}
			QString err;
			const auto ok = InstallPackFromFolder(folder, &err);
			if (const auto c = weakController.get()) {
				c->showToast(ok
					? (isRu ? u"\u0418\u043A\u043E\u043D\u043F\u0430\u043A \u0443\u0441\u0442\u0430\u043D\u043E\u0432\u043B\u0435\u043D"_q : u"Icon pack installed"_q)
					: err);
			}
			if (ok && weakBox && *rebuild) {
				(*rebuild)();
			}
		});
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace Exd::IconPacks
