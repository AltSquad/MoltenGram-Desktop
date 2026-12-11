/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop and exteraGram.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"

#include <QtCore/QSize>
#include <QtCore/QString>
#include <QtGui/QColor>
#include <QtGui/QPixmap>
#include <vector>

namespace Window {
class SessionController;
} // namespace Window

namespace Exd::IconPacks {

struct PackInfo {
	QString id;
	QString name;
	QString author;
	QString version;
	QString directory;
	int iconCount = 0;
};

[[nodiscard]] QString ActivePackId();
void SetActivePackId(const QString &packId);
[[nodiscard]] std::vector<PackInfo> InstalledPacks();
[[nodiscard]] bool InstallPackFromFolder(const QString &folderPath, QString *errorOut = nullptr);
void RemovePack(const QString &packId);

[[nodiscard]] QPixmap RenderIcon(
	const QString &iconName,
	const QSize &logicalSize,
	const QColor &tintColor,
	qreal devicePixelRatio = 1.0);
void ClearRenderCache();

void ShowIconPacksBox(not_null<Window::SessionController*> controller);

} // namespace Exd::IconPacks
