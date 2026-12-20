/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "settings/sections/settings_exd_common.h"

#include "base/weak_ptr.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "exd/molten_avatar_shapes.h"
#include "exd/molten_qr.h"
#include "lang/lang_keys.h"
#include "ui/boxes/confirm_box.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/style/style_core_font.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <QtCore/QFileInfo>
#include <QtCore/QPointer>
#include <QtGui/QFont>
#include <QtGui/QFontDatabase>
#include <QtGui/QFontMetrics>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPen>
#include <QtWidgets/QApplication>
#include <QtWidgets/QFileDialog>

#include <algorithm>
#include <array>
#include <memory>
#include <vector>

namespace Settings::ExdUi {
namespace {

using Builder::SectionBuilder;
using Builder::WidgetContext;

const auto kKeyUseSystemFonts = u"use_system_fonts"_q;
const auto kKeyNdotHeaders = u"ndot_font_headers"_q;
const auto kKeyFontLegacy = u"custom_font_path"_q;
const auto kKeyFontHeader = u"custom_font_header_path"_q;
const auto kKeyFontBody = u"custom_font_body_path"_q;
const auto kKeyFontMono = u"custom_font_mono_path"_q;

const auto kKeyQrMd3Card = u"qr_md3_card"_q;
const auto kKeyQrDotStyle = u"qr_dot_style"_q;
const auto kKeyQrMoltenLogo = u"qr_molten_logo"_q;
const auto kKeyFreeQrPremium = u"free_qr_premium"_q;
const auto kKeyQrColorSource = u"qr_color_source"_q;
const auto kKeyQrTopRight = u"qr_top_right_shape"_q;
const auto kKeyQrBottomLeft = u"qr_bottom_left_shape"_q;

const auto kKeyAvatarById = u"avatar_shapes_by_id"_q;
const auto kKeySingleCorner = u"single_corner_radius"_q;
const auto kKeyAvatarCornerRadius = u"avatar_corner_radius"_q;

[[nodiscard]] QString LoadFontFamilyFromFile(const QString &rawPath) {
	const auto path = rawPath.trimmed();
	if (path.isEmpty() || !QFileInfo::exists(path)) {
		return QString();
	}
	const auto id = QFontDatabase::addApplicationFont(path);
	if (id < 0) {
		return QString();
	}
	const auto families = QFontDatabase::applicationFontFamilies(id);
	return families.isEmpty() ? QString() : families.first();
}

[[nodiscard]] QString ShortFontLabel(const QString &rawPath, bool isRu) {
	const auto path = rawPath.trimmed();
	if (path.isEmpty()) {
		return isRu
			? u"\u041F\u043E \u0443\u043C\u043E\u043B\u0447\u0430\u043D\u0438\u044E"_q
			: u"Default"_q;
	}
	return QFileInfo(path).fileName();
}

void ApplyBodyFontToApp(const QString &path) {
	const auto family = LoadFontFamilyFromFile(path);
	if (!family.isEmpty()) {
		style::SetCustomFont(family);
		auto f = QApplication::font();
		f.setFamily(family);
		QApplication::setFont(f);
	}
}

void OfferRestart(Window::SessionController *controller) {
	if (!controller) {
		return;
	}
	controller->show(Ui::MakeConfirmBox({
		.text = tr::lng_exd_restart_required(),
		.confirmed = [] { Core::Restart(); },
		.confirmText = tr::lng_exd_restart(),
	}));
}

class ReactiveChoiceTile final : public Ui::AbstractButton {
public:
	using Ui::AbstractButton::AbstractButton;

protected:
	void onStateChanged(State was, StateChangeSource source) override {
		Ui::AbstractButton::onStateChanged(was, source);
		update();
	}
};

void AddChipSelectorRow(
		Builder::SectionBuilder &builder,
		const QString &title,
		const QString &configKey,
		std::vector<QString> labels,
		std::vector<int> values,
		Fn<void(int)> onSelect = nullptr) {
	builder.add([=](const WidgetContext &ctx) {
		auto wrap = object_ptr<Ui::RpWidget>(ctx.container);
		const auto raw = wrap.data();
		const auto count = int(std::min(labels.size(), values.size()));
		const auto padX = style::ConvertScale(18);
		const auto padTop = style::ConvertScale(10);
		const auto padBottom = style::ConvertScale(12);
		const auto titleH = st::semiboldFont->height + style::ConvertScale(8);
		const auto chipH = style::ConvertScale(32);
		const auto gap = style::ConvertScale(6);

		auto chips = std::make_shared<std::vector<QPointer<ReactiveChoiceTile>>>();
		chips->reserve(count);

		const auto activeValue = raw->lifetime().make_state<int>(
			Config().intValue(configKey));

		for (auto i = 0; i < count; ++i) {
			const auto chip = Ui::CreateChild<ReactiveChoiceTile>(raw);
			chip->setCursor(style::cur_pointer);
			const auto val = values[i];
			const auto label = labels[i];
			chips->push_back(chip);

			chip->paintRequest() | rpl::on_next([=] {
				auto p = QPainter(chip);
				auto hq = PainterHighQualityEnabler(p);
				const auto tokens = SafeM3Surface();
				const auto active = (*activeValue == val);
				const auto r = QRectF(chip->rect()).adjusted(0.5, 0.5, -0.5, -0.5);
				const auto rad = r.height() * 0.5;

				QColor bg = active
					? tokens.primary
					: tokens.surfaceContainerHigh;
				if (chip->isDown()) {
					bg = bg.darker(110);
				} else if (chip->isOver()) {
					bg = active ? bg.lighter(108) : tokens.surfaceContainerHighest;
				}
				p.setPen(Qt::NoPen);
				p.setBrush(bg);
				p.drawRoundedRect(r, rad, rad);

				p.setFont(active ? st::semiboldFont : st::normalFont);
				p.setPen(active ? tokens.onPrimary : tokens.onSurface);
				p.drawText(r, Qt::AlignCenter, label);
			}, chip->lifetime());

			chip->setClickedCallback([=] {
				*activeValue = val;
				Config().setInt(configKey, val);
				Config().saveNow();
				if (onSelect) {
					onSelect(val);
				}
				for (const auto &other : *chips) {
					if (other) {
						other->update();
					}
				}
				Exd::Md3::RepaintAll();
			});
		}

		Config().changes() | rpl::filter([=](const QString &k) {
			return (k == configKey);
		}) | rpl::on_next([=] {
			*activeValue = Config().intValue(configKey);
			for (const auto &c : *chips) {
				if (c) {
					c->update();
				}
			}
		}, raw->lifetime());

		raw->paintRequest() | rpl::on_next([=] {
			auto p = QPainter(raw);
			const auto tokens = SafeM3Surface();
			p.setFont(st::normalFont);
			p.setPen(tokens.onSurface);
			p.drawText(
				QRect(padX, padTop, std::max(0, raw->width() - padX * 2), st::normalFont->height),
				Qt::AlignLeft | Qt::AlignVCenter,
				title);
		}, raw->lifetime());

		const auto relayout = [=](int w) {
			if (w <= 0 || count <= 0) {
				return;
			}
			const auto availW = std::max(1, w - padX * 2);
			auto x = padX;
			auto y = padTop + titleH;
			const auto fontMetrics = QFontMetrics(st::semiboldFont->f);
			for (auto i = 0; i < count; ++i) {
				const auto textW = fontMetrics.horizontalAdvance(labels[i]);
				const auto cw = std::min(availW, textW + style::ConvertScale(26));
				if (x > padX && x + cw > w - padX) {
					x = padX;
					y += chipH + gap;
				}
				if (const auto c = (*chips)[i]) {
					c->setGeometry(x, y, cw, chipH);
				}
				x += cw + gap;
			}
			const auto totalH = y + chipH + padBottom;
			if (raw->height() != totalH) {
				raw->setMinimumHeight(totalH);
				raw->setMaximumHeight(totalH);
				raw->resize(w, totalH);
			}
		};

		raw->widthValue() | rpl::on_next(relayout, raw->lifetime());
		relayout(style::ConvertScale(360));

		return SectionBuilder::WidgetToAdd{
			.widget = std::move(wrap),
		};
	});
}

void AddFontPickerRow(
		Builder::SectionBuilder &builder,
		const QString &id,
		const QString &label,
		const QString &configKey,
		bool isBodyFont,
		bool isRu) {
	builder.add([=](const WidgetContext &ctx) {
		auto row = object_ptr<Ui::RpWidget>(ctx.container);
		const auto raw = row.data();
		const auto rowH = style::ConvertScale(56);
		raw->setMinimumHeight(rowH);
		raw->setMaximumHeight(rowH);

		const auto pickBtn = Ui::CreateChild<ReactiveChoiceTile>(raw);
		pickBtn->setCursor(style::cur_pointer);

		const auto resetBtn = Ui::CreateChild<ReactiveChoiceTile>(raw);
		resetBtn->setCursor(style::cur_pointer);

		const auto controller = ctx.controller;

		pickBtn->paintRequest() | rpl::on_next([=] {
			auto p = QPainter(pickBtn);
			auto hq = PainterHighQualityEnabler(p);
			const auto tokens = SafeM3Surface();
			const auto full = QRectF(pickBtn->rect());
			if (pickBtn->isDown() || pickBtn->isOver()) {
				p.fillRect(
					full,
					pickBtn->isDown()
						? tokens.surfaceContainerHighest
						: tokens.surfaceContainerHigh);
			}

			const auto padX = style::ConvertScale(18);
			const auto avail = std::max(0, pickBtn->width() - padX * 2);
			const auto path = Config().stringValue(configKey);
			const auto fileLabel = ShortFontLabel(path, isRu);

			p.setFont(st::normalFont);
			p.setPen(tokens.onSurface);
			p.drawText(
				QRect(padX, style::ConvertScale(9), avail, st::normalFont->height),
				Qt::AlignLeft | Qt::AlignVCenter,
				label);

			p.setFont(st::normalFont);
			p.setPen(path.trimmed().isEmpty()
				? tokens.onSurfaceVariant
				: tokens.primary);
			p.drawText(
				QRect(
					padX,
					style::ConvertScale(9) + st::normalFont->height + style::ConvertScale(2),
					avail,
					st::normalFont->height),
				Qt::AlignLeft | Qt::AlignVCenter,
				st::normalFont->elided(fileLabel, avail));
		}, pickBtn->lifetime());

		resetBtn->paintRequest() | rpl::on_next([=] {
			auto p = QPainter(resetBtn);
			auto hq = PainterHighQualityEnabler(p);
			const auto tokens = SafeM3Surface();
			const auto hasPath = !Config().stringValue(configKey).trimmed().isEmpty();
			const auto r = QRectF(resetBtn->rect()).adjusted(2., 8., -8., -8.);
			const auto rad = r.height() * 0.5;
			if (hasPath) {
				p.setPen(Qt::NoPen);
				p.setBrush(resetBtn->isOver()
					? tokens.surfaceContainerHighest
					: tokens.surfaceContainerHigh);
				p.drawRoundedRect(r, rad, rad);
				p.setFont(st::normalFont);
				p.setPen(tokens.onSurface);
				p.drawText(
					r,
					Qt::AlignCenter,
					isRu ? u"\u0421\u0431\u0440\u043E\u0441"_q : u"Reset"_q);
			}
		}, resetBtn->lifetime());

		const auto updateButtons = [=] {
			const auto hasPath = !Config().stringValue(configKey).trimmed().isEmpty();
			const auto resetW = hasPath ? style::ConvertScale(78) : 0;
			resetBtn->setVisible(hasPath);
			resetBtn->setGeometry(raw->width() - resetW, 0, resetW, raw->height());
			pickBtn->setGeometry(0, 0, std::max(0, raw->width() - resetW), raw->height());
			pickBtn->update();
			resetBtn->update();
		};

		pickBtn->setClickedCallback([=] {
			const auto picked = QFileDialog::getOpenFileName(
				nullptr,
				isRu ? u"\u0412\u044B\u0431\u0440\u0430\u0442\u044C \u0444\u0430\u0439\u043B \u0448\u0440\u0438\u0444\u0442\u0430"_q : u"Select Font File"_q,
				QString(),
				u"Fonts (*.ttf *.otf)"_q);
			if (picked.isEmpty()) {
				return;
			}
			Config().setString(configKey, picked);
			if (isBodyFont) {
				Config().setString(kKeyFontLegacy, picked);
				ApplyBodyFontToApp(picked);
			} else {
				LoadFontFamilyFromFile(picked);
			}
			Config().saveNow();
			Exd::Md3::RepaintAll();
			if (controller) {
				controller->showToast(isRu
					? u"\u0428\u0440\u0438\u0444\u0442 \u043F\u0440\u0438\u043C\u0435\u043D\u0451\u043D"_q
					: u"Font applied"_q);
			}
			updateButtons();
		});

		resetBtn->setClickedCallback([=] {
			Config().setString(configKey, QString());
			if (isBodyFont) {
				Config().setString(kKeyFontLegacy, QString());
				style::SetCustomFont(QString());
			}
			Config().saveNow();
			Exd::Md3::RepaintAll();
			updateButtons();
		});

		Config().changes() | rpl::filter([=](const QString &k) {
			return (k == configKey);
		}) | rpl::on_next([=] {
			updateButtons();
		}, raw->lifetime());

		raw->sizeValue() | rpl::on_next([=](QSize) {
			updateButtons();
		}, raw->lifetime());

		Q_UNUSED(id);
		return SectionBuilder::WidgetToAdd{
			.widget = std::move(row),
		};
	});
}

void RegisterFontSearchEntries(bool isRu) {
	const auto id = ExdFontsId();
	RegisterSearchEntry({
		.title = LocalizedNow(u"Custom Fonts"_q, u"\u041F\u043E\u043B\u044C\u0437\u043E\u0432\u0430\u0442\u0435\u043B\u044C\u0441\u043A\u0438\u0435 \u0448\u0440\u0438\u0444\u0442\u044B"_q),
		.subtitle = LocalizedNow(u"Header, body and monospace font files"_q, u"\u0417\u0430\u0433\u043E\u043B\u043E\u0432\u043A\u0438, \u043E\u0441\u043D\u043E\u0432\u043D\u043E\u0439 \u0438 \u043C\u043E\u043D\u043E\u0448\u0438\u0440\u0438\u043D\u043D\u044B\u0439"_q),
		.keywords = u"font ttf otf custom header body mono typography"_q,
		.sectionId = id,
		.controlId = u"exd/fonts_header_picker"_q,
	});
	RegisterSearchEntry({
		.title = LocalizedNow(u"Use System Fonts"_q, u"\u0421\u0438\u0441\u0442\u0435\u043C\u043D\u044B\u0435 \u0448\u0440\u0438\u0444\u0442\u044B"_q),
		.subtitle = LocalizedNow(u"Follow OS default font family"_q, u"\u0418\u0441\u043F\u043E\u043B\u044C\u0437\u043E\u0432\u0430\u0442\u044C \u0448\u0440\u0438\u0444\u0442 \u0441\u0438\u0441\u0442\u0435\u043C\u044B"_q),
		.keywords = u"system font os default"_q,
		.sectionId = id,
		.controlId = u"exd/use_system_fonts"_q,
	});
	RegisterSearchEntry({
		.title = LocalizedNow(u"Ndot Headers Font"_q, u"\u0428\u0440\u0438\u0444\u0442 Ndot \u0434\u043B\u044F \u0437\u0430\u0433\u043E\u043B\u043E\u0432\u043A\u043E\u0432"_q),
		.subtitle = LocalizedNow(u"Use dot-matrix display style for headers"_q, u"\u0422\u043E\u0447\u0435\u0447\u043D\u044B\u0439 \u0441\u0442\u0438\u043B\u044C \u0434\u043B\u044F \u0437\u0430\u0433\u043E\u043B\u043E\u0432\u043A\u043E\u0432"_q),
		.keywords = u"ndot nothing header font display"_q,
		.sectionId = id,
		.controlId = u"exd/ndot_font_headers"_q,
	});
	Q_UNUSED(isRu);
}

void RegisterQrSearchEntries() {
	const auto id = ExdQrId();
	RegisterSearchEntry({
		.title = LocalizedNow(u"QR Studio"_q, u"QR-\u0441\u0442\u0443\u0434\u0438\u044F"_q),
		.subtitle = LocalizedNow(u"MD3 card, dot style, logo, colors, corner shapes"_q, u"MD3-\u043A\u0430\u0440\u0442\u043E\u0447\u043A\u0430, \u0442\u043E\u0447\u043A\u0438, \u043B\u043E\u0433\u043E, \u0446\u0432\u0435\u0442\u0430, \u0443\u0433\u043B\u044B"_q),
		.keywords = u"qr code studio md3 dot style logo color finder corner"_q,
		.sectionId = id,
		.controlId = u"exd/molten_qr_md3"_q,
	});
	RegisterSearchEntry({
		.title = LocalizedNow(u"Free QR Premium Styles"_q, u"\u0411\u0435\u0441\u043F\u043B\u0430\u0442\u043D\u044B\u0435 \u0441\u0442\u0438\u043B\u0438 QR Premium"_q),
		.subtitle = LocalizedNow(u"Unlock premium QR themes locally"_q, u"\u041B\u043E\u043A\u0430\u043B\u044C\u043D\u0430\u044F \u0440\u0430\u0437\u0431\u043B\u043E\u043A\u0438\u0440\u043E\u0432\u043A\u0430 \u0441\u0442\u0438\u043B\u0435\u0439 QR"_q),
		.keywords = u"qr premium free themes"_q,
		.sectionId = id,
		.controlId = u"exd/free_qr_premium"_q,
	});
}

void RegisterAvatarShapesSearchEntries() {
	const auto id = ExdAvatarShapesId();
	RegisterSearchEntry({
		.title = LocalizedNow(u"Avatar Shapes"_q, u"\u0424\u043E\u0440\u043C\u044B \u0430\u0432\u0430\u0442\u0430\u0440\u043E\u0432"_q),
		.subtitle = LocalizedNow(u"44 MD3 shapes per peer type, corner radius"_q, u"44 \u0444\u043E\u0440\u043C\u044B MD3 \u0434\u043B\u044F \u0442\u0438\u043F\u043E\u0432 \u0447\u0430\u0442\u043E\u0432, \u0440\u0430\u0434\u0438\u0443\u0441 \u0443\u0433\u043B\u043E\u0432"_q),
		.keywords = u"avatar shape squircle clover peer corner radius md3"_q,
		.sectionId = id,
		.controlId = u"exd/avatar_shapes_by_id"_q,
	});
}

} // namespace

void FillFontsPage(Builder::SectionBuilder &builder) {
	const auto isRu = IsRuLocale();
	const auto controller = builder.controller();
	const auto settings = &Core::App().settings();
	RegisterFontSearchEntries(isRu);

	// 1. Live Font Preview Card
	AddCardSection(
		builder,
		Localized(u"Live Preview"_q, u"\u041F\u0440\u0435\u0434\u043F\u0440\u043E\u0441\u043C\u043E\u0442\u0440"_q),
		[&] {
			AddLivePreview(
				builder,
				[] { return style::ConvertScale(158); },
				[isRu](QPainter &p, QRect frame) {
					const auto tokens = SafeM3Surface();
					const auto padX = style::ConvertScale(16);
					const auto padY = style::ConvertScale(12);
					const auto inner = frame.adjusted(padX, padY, -padX, -padY);
					const auto sysFonts = Config().boolValue(kKeyUseSystemFonts);
					const auto ndotHeaders = Config().boolValue(kKeyNdotHeaders);
					const auto headerPath = Config().stringValue(kKeyFontHeader);
					const auto bodyPath = Config().stringValue(kKeyFontBody).isEmpty()
						? Config().stringValue(kKeyFontLegacy)
						: Config().stringValue(kKeyFontBody);
					const auto monoPath = Config().stringValue(kKeyFontMono);

					// Resolve preview fonts
					auto headerFont = QFont(st::semiboldFont->f);
					if (const auto fam = LoadFontFamilyFromFile(headerPath); !fam.isEmpty()) {
						headerFont.setFamily(fam);
					} else if (ndotHeaders) {
						headerFont.setLetterSpacing(QFont::AbsoluteSpacing, 1.2);
						headerFont.setCapitalization(QFont::AllUppercase);
					} else if (sysFonts) {
						headerFont.setFamily(QFontDatabase::systemFont(QFontDatabase::GeneralFont).family());
					}
					headerFont.setPixelSize(style::ConvertScale(18));
					headerFont.setBold(true);

					auto bodyFont = QFont(st::normalFont->f);
					if (const auto fam = LoadFontFamilyFromFile(bodyPath); !fam.isEmpty()) {
						bodyFont.setFamily(fam);
					} else if (sysFonts) {
						bodyFont.setFamily(QFontDatabase::systemFont(QFontDatabase::GeneralFont).family());
					}
					bodyFont.setPixelSize(style::ConvertScale(13));

					auto monoFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
					if (const auto fam = LoadFontFamilyFromFile(monoPath); !fam.isEmpty()) {
						monoFont.setFamily(fam);
					}
					monoFont.setPixelSize(style::ConvertScale(12));

					// Header sample
					auto y = inner.top();
					p.setFont(st::normalFont);
					p.setPen(tokens.onSurfaceVariant);
					const auto headerTag = ndotHeaders && headerPath.trimmed().isEmpty()
						? u"HEADER / NDOT"_q
						: (isRu ? u"\u0417\u0410\u0413\u041E\u041B\u041E\u0412\u041E\u041A"_q : u"HEADER"_q);
					p.drawText(QRect(inner.left(), y, inner.width(), style::ConvertScale(16)), Qt::AlignLeft | Qt::AlignVCenter, headerTag);
					y += style::ConvertScale(18);
					p.setFont(headerFont);
					p.setPen(tokens.onSurface);
					p.drawText(
						QRect(inner.left(), y, inner.width(), style::ConvertScale(26)),
						Qt::AlignLeft | Qt::AlignVCenter,
						isRu ? u"MoltenGram Expressive"_q : u"MoltenGram Expressive"_q);
					y += style::ConvertScale(32);

					// Body sample
					p.setFont(st::normalFont);
					p.setPen(tokens.onSurfaceVariant);
					p.drawText(
						QRect(inner.left(), y, inner.width(), style::ConvertScale(16)),
						Qt::AlignLeft | Qt::AlignVCenter,
						isRu ? u"\u041E\u0421\u041D\u041E\u0412\u041D\u041E\u0419"_q : u"BODY"_q);
					y += style::ConvertScale(18);
					p.setFont(bodyFont);
					p.setPen(tokens.onSurface);
					p.drawText(
						QRect(inner.left(), y, inner.width(), style::ConvertScale(22)),
						Qt::AlignLeft | Qt::AlignVCenter,
						isRu
							? u"\u041F\u0440\u0438\u043C\u0435\u0440 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F: \u043F\u0440\u0438\u0432\u0435\u0442, \u043A\u0430\u043A \u0434\u0435\u043B\u0430? 1234567890"_q
							: u"The quick brown fox jumps over the lazy dog. 0123456789"_q);
					y += style::ConvertScale(28);

					// Mono sample inside tinted pill
					const auto pillRect = QRectF(
						inner.left(),
						y,
						inner.width(),
						style::ConvertScale(30));
					p.setPen(Qt::NoPen);
					p.setBrush(tokens.surfaceContainerHigh);
					p.drawRoundedRect(pillRect, style::ConvertScale(8), style::ConvertScale(8));
					p.setFont(monoFont);
					p.setPen(tokens.primary);
					p.drawText(
						pillRect.adjusted(style::ConvertScale(10), 0, -style::ConvertScale(10), 0),
						Qt::AlignLeft | Qt::AlignVCenter,
						u"const molten = { md3: true, ver: \"7.5\" };"_q);
				},
				{
					kKeyUseSystemFonts,
					kKeyNdotHeaders,
					kKeyFontLegacy,
					kKeyFontHeader,
					kKeyFontBody,
					kKeyFontMono,
				});
		});

	// 2. Font System Toggles
	AddCardSection(
		builder,
		Localized(u"Typography"_q, u"\u0422\u0438\u043F\u043E\u0433\u0440\u0430\u0444\u0438\u043A\u0430"_q),
		[&] {
			AddReactiveToggle(
				builder,
				u"exd/use_system_fonts"_q,
				kKeyUseSystemFonts,
				Localized(u"Use System Fonts"_q, u"\u0421\u0438\u0441\u0442\u0435\u043C\u043D\u044B\u0435 \u0448\u0440\u0438\u0444\u0442\u044B"_q),
				M3Icon(&st::menuIconEdit, kM3SkyBlue),
				[=](bool v) {
					settings->setCustomFontFamily(v
						? style::SystemFontTag()
						: QString());
					Core::App().saveSettings();
					OfferRestart(controller);
				},
				{ u"system"_q, u"font"_q });
			AddReactiveToggle(
				builder,
				u"exd/ndot_font_headers"_q,
				kKeyNdotHeaders,
				Localized(u"Ndot Font for Headers"_q, u"\u0428\u0440\u0438\u0444\u0442 Ndot \u0434\u043B\u044F \u0437\u0430\u0433\u043E\u043B\u043E\u0432\u043A\u043E\u0432"_q),
				M3Icon(&st::menuIconCustomize, kM3Purple),
				[](bool) { Exd::Md3::RepaintAll(); },
				{ u"ndot"_q, u"nothing"_q, u"header"_q, u"font"_q });
		},
		Localized(
			u"Restart the client after changing system or body fonts for full coverage across all widgets."_q,
			u"\u041F\u0435\u0440\u0435\u0437\u0430\u043F\u0443\u0441\u0442\u0438\u0442\u0435 \u043A\u043B\u0438\u0435\u043D\u0442 \u043F\u043E\u0441\u043B\u0435 \u0441\u043C\u0435\u043D\u044B \u0441\u0438\u0441\u0442\u0435\u043C\u043D\u043E\u0433\u043E \u0438\u043B\u0438 \u043E\u0441\u043D\u043E\u0432\u043D\u043E\u0433\u043E \u0448\u0440\u0438\u0444\u0442\u0430 \u0434\u043B\u044F \u043F\u043E\u043B\u043D\u043E\u0433\u043E \u043F\u0440\u0438\u043C\u0435\u043D\u0435\u043D\u0438\u044F."_q));

	// 3. Separate Header / Body / Mono Font Pickers (.ttf / .otf)
	AddCardSection(
		builder,
		Localized(
			u"Custom Font Files (.ttf / .otf)"_q,
			u"\u0424\u0430\u0439\u043B\u044B \u0448\u0440\u0438\u0444\u0442\u043E\u0432 (.ttf / .otf)"_q),
		[&] {
			AddFontPickerRow(
				builder,
				u"exd/fonts_header_picker"_q,
				LocalizedNow(u"Header Font"_q, u"\u0428\u0440\u0438\u0444\u0442 \u0437\u0430\u0433\u043E\u043B\u043E\u0432\u043A\u043E\u0432"_q),
				kKeyFontHeader,
				false,
				isRu);
			AddFontPickerRow(
				builder,
				u"exd/fonts_body_picker"_q,
				LocalizedNow(u"Body Font"_q, u"\u041E\u0441\u043D\u043E\u0432\u043D\u043E\u0439 \u0448\u0440\u0438\u0444\u0442"_q),
				kKeyFontBody,
				true,
				isRu);
			AddFontPickerRow(
				builder,
				u"exd/fonts_mono_picker"_q,
				LocalizedNow(u"Monospace Font"_q, u"\u041C\u043E\u043D\u043E\u0448\u0438\u0440\u0438\u043D\u043D\u044B\u0439 \u0448\u0440\u0438\u0444\u0442"_q),
				kKeyFontMono,
				false,
				isRu);
			builder.addButton({
				.id = u"exd/fonts_reset_all"_q,
				.title = Localized(
					u"Reset All Custom Fonts"_q,
					u"\u0421\u0431\u0440\u043E\u0441\u0438\u0442\u044C \u0432\u0441\u0435 \u0448\u0440\u0438\u0444\u0442\u044B"_q),
				.icon = M3Icon(&st::menuIconRestore, kM3Coral),
				.onClick = [=] {
					Config().setString(kKeyFontHeader, QString());
					Config().setString(kKeyFontBody, QString());
					Config().setString(kKeyFontMono, QString());
					Config().setString(kKeyFontLegacy, QString());
					Config().setBool(kKeyNdotHeaders, false);
					Config().setBool(kKeyUseSystemFonts, false);
					settings->setCustomFontFamily(QString());
					Core::App().saveSettings();
					style::SetCustomFont(QString());
					Config().saveNow();
					Exd::Md3::RepaintAll();
					OfferRestart(controller);
				},
				.keywords = { u"font"_q, u"reset"_q, u"clear"_q },
			});
		});
}

void FillQrPage(Builder::SectionBuilder &builder) {
	const auto isRu = IsRuLocale();
	RegisterQrSearchEntries();

	const auto cachedMatrix = std::make_shared<Exd::QrGenerator::Matrix>(
		Exd::QrGenerator::GenerateMatrix(u"https://t.me/MoltenGram"_q));

	// 1. Live MD3 QR Preview Card
	AddCardSection(
		builder,
		Localized(u"Live QR Preview"_q, u"\u041F\u0440\u0435\u0434\u043F\u0440\u043E\u0441\u043C\u043E\u0442\u0440 QR"_q),
		[&] {
			AddLivePreview(
				builder,
				[] { return style::ConvertScale(290); },
				[cachedMatrix, isRu](QPainter &p, QRect frame) {
					auto opts = Exd::QrGenerator::DefaultOptions();
					opts.cardWidth = std::min(frame.width() - style::ConvertScale(16), style::ConvertScale(240));
					opts.cardHeight = frame.height() - style::ConvertScale(16);
					opts.qrSize = std::min(opts.cardWidth - style::ConvertScale(40), style::ConvertScale(176));
					opts.title = u"MoltenGram"_q;
					opts.subtitle = isRu
						? u"@MoltenGram"_q
						: u"@MoltenGram"_q;
					Exd::QrGenerator::PaintCard(p, frame, *cachedMatrix, opts);
				},
				{
					kKeyQrMd3Card,
					kKeyQrDotStyle,
					kKeyQrMoltenLogo,
					kKeyFreeQrPremium,
					kKeyQrColorSource,
					kKeyQrTopRight,
					kKeyQrBottomLeft,
				});
		});

	// 2. Card & Branding
	AddCardSection(
		builder,
		Localized(u"Card & Branding"_q, u"\u041A\u0430\u0440\u0442\u043E\u0447\u043A\u0430 \u0438 \u043B\u043E\u0433\u043E\u0442\u0438\u043F"_q),
		[&] {
			AddReactiveToggle(
				builder,
				u"exd/molten_qr_md3"_q,
				kKeyQrMd3Card,
				tr::lng_molten_qr_md3_card(),
				M3Icon(&st::menuIconPhoto, kM3RoyalBlue),
				[](bool) { Exd::Md3::RepaintAll(); },
				{ u"qr"_q, u"md3"_q, u"card"_q });
			AddReactiveToggle(
				builder,
				u"exd/qr_molten_logo"_q,
				kKeyQrMoltenLogo,
				tr::lng_molten_qr_molten_logo(),
				M3Icon(&st::menuIconCustomize, kM3Orange),
				[](bool) { Exd::Md3::RepaintAll(); },
				{ u"qr"_q, u"logo"_q });
			AddReactiveToggle(
				builder,
				u"exd/free_qr_premium"_q,
				kKeyFreeQrPremium,
				Localized(
					u"Free QR Premium Styles"_q,
					u"\u0411\u0435\u0441\u043F\u043B\u0430\u0442\u043D\u044B\u0435 \u0441\u0442\u0438\u043B\u0438 QR Premium"_q),
				M3Icon(&st::menuIconFave, kM3Amber),
				[](bool) { Exd::Md3::RepaintAll(); },
				{ u"qr"_q, u"premium"_q, u"free"_q });
		});

	// 3. Dot Style & Color Source
	AddCardSection(
		builder,
		Localized(u"Style & Color Source"_q, u"\u0421\u0442\u0438\u043B\u044C \u0438 \u0438\u0441\u0442\u043E\u0447\u043D\u0438\u043A \u0446\u0432\u0435\u0442\u0430"_q),
		[&] {
			std::vector<QString> dotLabels;
			std::vector<int> dotValues;
			for (const auto s : Exd::QrGenerator::AvailableDotStyles()) {
				dotLabels.push_back(Exd::QrGenerator::DotStyleName(s));
				dotValues.push_back(static_cast<int>(s));
			}
			AddChipSelectorRow(
				builder,
				LocalizedNow(u"Dot Style"_q, u"\u0421\u0442\u0438\u043B\u044C \u0442\u043E\u0447\u0435\u043A"_q),
				kKeyQrDotStyle,
				std::move(dotLabels),
				std::move(dotValues));

			std::vector<QString> colorLabels;
			std::vector<int> colorValues;
			for (const auto cs : Exd::QrGenerator::AvailableColorSources()) {
				colorLabels.push_back(Exd::QrGenerator::ColorSourceName(cs));
				colorValues.push_back(static_cast<int>(cs));
			}
			AddChipSelectorRow(
				builder,
				LocalizedNow(u"Color Source"_q, u"\u0418\u0441\u0442\u043E\u0447\u043D\u0438\u043A \u0446\u0432\u0435\u0442\u0430"_q),
				kKeyQrColorSource,
				std::move(colorLabels),
				std::move(colorValues));
		});

	// 4. Finder Corner Shapes
	AddCardSection(
		builder,
		Localized(u"Finder Corner Shapes"_q, u"\u0424\u043E\u0440\u043C\u044B \u0443\u0433\u043B\u043E\u0432\u044B\u0445 \u043C\u0430\u0440\u043A\u0435\u0440\u043E\u0432"_q),
		[&] {
			std::vector<QString> finderLabels;
			std::vector<int> finderValues;
			for (const auto fs : Exd::QrGenerator::AvailableFinderShapes()) {
				finderLabels.push_back(Exd::QrGenerator::FinderShapeName(fs));
				finderValues.push_back(static_cast<int>(fs));
			}
			AddChipSelectorRow(
				builder,
				LocalizedNow(u"Top-Right Finder Shape"_q, u"\u0412\u0435\u0440\u0445\u043D\u0438\u0439 \u043F\u0440\u0430\u0432\u044B\u0439 \u0443\u0433\u043E\u043B"_q),
				kKeyQrTopRight,
				finderLabels,
				finderValues);
			AddChipSelectorRow(
				builder,
				LocalizedNow(u"Bottom-Left Finder Shape"_q, u"\u041D\u0438\u0436\u043D\u0438\u0439 \u043B\u0435\u0432\u044B\u0439 \u0443\u0433\u043E\u043B"_q),
				kKeyQrBottomLeft,
				std::move(finderLabels),
				std::move(finderValues));
		});
}

void FillAvatarShapesPage(Builder::SectionBuilder &builder) {
	const auto isRu = IsRuLocale();
	RegisterAvatarShapesSearchEntries();

	using Exd::AvatarShapes::PeerType;
	const auto activePeerType = std::make_shared<PeerType>(PeerType::User);
	const auto peerTypes = std::array<PeerType, 5>{
		PeerType::Self,
		PeerType::User,
		PeerType::Bot,
		PeerType::Group,
		PeerType::Channel,
	};

	// 1. Live Preview Card showing all 5 peer types + corner radius
	AddCardSection(
		builder,
		Localized(u"Live Preview"_q, u"\u041F\u0440\u0435\u0434\u043F\u0440\u043E\u0441\u043C\u043E\u0442\u0440"_q),
		[&] {
			AddLivePreview(
				builder,
				[] { return style::ConvertScale(116); },
				[peerTypes, isRu](QPainter &p, QRect frame) {
					const auto tokens = SafeM3Surface();
					const auto count = int(peerTypes.size());
					const auto slotW = frame.width() / std::max(1, count);
					const auto shapeSide = float64(style::ConvertScale(46));
					const auto topY = frame.top() + style::ConvertScale(18);
					const auto cornerR = std::clamp(
						Config().intValue(kKeyAvatarCornerRadius),
						0,
						50);
					const auto singleCorner = Config().boolValue(kKeySingleCorner);

					for (auto i = 0; i < count; ++i) {
						const auto type = peerTypes[i];
						const auto shapeId = Exd::AvatarShapes::ShapeForPeerType(type);
						const auto cx = frame.left() + slotW * i + slotW * 0.5;
						const auto rect = QRectF(
							cx - shapeSide * 0.5,
							topY,
							shapeSide,
							shapeSide);

						if (shapeId == Exd::AvatarShapes::kShapeCircle && cornerR > 0) {
							const auto rPx = (cornerR / 100.0) * shapeSide;
							p.setPen(Qt::NoPen);
							p.setBrush(tokens.primary);
							if (singleCorner) {
								p.drawRoundedRect(rect, rPx, rPx);
							} else {
								QPainterPath path;
								path.addRoundedRect(rect, rPx, rPx * 0.45);
								p.drawPath(path);
							}
						} else {
							Exd::AvatarShapes::PaintShapePreview(
								p,
								shapeId,
								rect,
								tokens.primary);
						}

						p.setFont(st::normalFont);
						p.setPen(tokens.onSurface);
						const auto label = Exd::AvatarShapes::LocalizedPeerType(type, isRu);
						p.drawText(
							QRect(
								frame.left() + slotW * i + 2,
								int(rect.bottom()) + style::ConvertScale(8),
								slotW - 4,
								st::normalFont->height),
							Qt::AlignHCenter | Qt::AlignVCenter,
							st::normalFont->elided(label, slotW - 4));

						p.setPen(tokens.onSurfaceVariant);
						p.drawText(
							QRect(
								frame.left() + slotW * i + 2,
								int(rect.bottom()) + style::ConvertScale(8) + st::normalFont->height,
								slotW - 4,
								st::normalFont->height),
							Qt::AlignHCenter | Qt::AlignVCenter,
							st::normalFont->elided(Exd::AvatarShapes::ShapeName(shapeId), slotW - 4));
					}
				},
				{
					u"avatar_shape_self"_q,
					u"avatar_shape_users"_q,
					u"avatar_shape_bots"_q,
					u"avatar_shape_groups"_q,
					u"avatar_shape_channels"_q,
					kKeyAvatarById,
					kKeyAvatarCornerRadius,
					kKeySingleCorner,
				});
		});

	// 2. Mode & Corner Radius
	AddCardSection(
		builder,
		Localized(u"Mode & Corners"_q, u"\u0420\u0435\u0436\u0438\u043C \u0438 \u0441\u043A\u0440\u0443\u0433\u043B\u0435\u043D\u0438\u0435"_q),
		[&] {
			AddReactiveToggle(
				builder,
				u"exd/avatar_shapes_by_id"_q,
				kKeyAvatarById,
				Localized(
					u"Unique Shape per Peer ID"_q,
					u"\u0423\u043D\u0438\u043A\u0430\u043B\u044C\u043D\u0430\u044F \u0444\u043E\u0440\u043C\u0430 \u043F\u043E ID"_q),
				M3Icon(&st::menuIconProfile, kM3SkyBlue),
				[](bool v) { Exd::AvatarShapes::SetShapesByIdEnabled(v); },
				{ u"avatar"_q, u"id"_q, u"shape"_q });
			AddReactiveToggle(
				builder,
				u"exd/single_corner_radius"_q,
				kKeySingleCorner,
				Localized(
					u"Single Corner Radius"_q,
					u"\u0415\u0434\u0438\u043D\u044B\u0439 \u0440\u0430\u0434\u0438\u0443\u0441 \u0443\u0433\u043B\u043E\u0432"_q),
				M3Icon(&st::menuIconCustomize, kM3RoyalBlue),
				[](bool) { Exd::Md3::RepaintAll(); },
				{ u"corner"_q, u"radius"_q, u"single"_q });

			// Corner Radius Slider (0..50)
			builder.add([=](const WidgetContext &ctx) {
				auto wrap = object_ptr<Ui::RpWidget>(ctx.container);
				const auto raw = wrap.data();
				const auto h = style::ConvertScale(64);
				raw->setMinimumHeight(h);
				raw->setMaximumHeight(h);

				const auto padX = style::ConvertScale(18);
				const auto slider = Ui::CreateChild<Ui::MediaSlider>(raw, st::settingsScale);
				const auto curVal = std::clamp(Config().intValue(kKeyAvatarCornerRadius), 0, 50);
				slider->setValue(curVal / 50.0);

				const auto valueText = raw->lifetime().make_state<int>(curVal);

				slider->setChangeProgressCallback([=](float64 v) {
					const auto intVal = std::clamp(int(std::lround(v * 50.0)), 0, 50);
					*valueText = intVal;
					Config().setInt(kKeyAvatarCornerRadius, intVal);
					raw->update();
				});
				slider->setChangeFinishedCallback([=](float64 v) {
					const auto intVal = std::clamp(int(std::lround(v * 50.0)), 0, 50);
					*valueText = intVal;
					Config().setInt(kKeyAvatarCornerRadius, intVal);
					Config().saveNow();
					Exd::Md3::RepaintAll();
					raw->update();
				});

				raw->paintRequest() | rpl::on_next([=] {
					auto p = QPainter(raw);
					const auto tokens = SafeM3Surface();
					p.setFont(st::normalFont);
					p.setPen(tokens.onSurface);
					p.drawText(
						QRect(padX, style::ConvertScale(10), raw->width() - padX * 2, st::normalFont->height),
						Qt::AlignLeft | Qt::AlignVCenter,
						isRu ? u"\u0420\u0430\u0434\u0438\u0443\u0441 \u0443\u0433\u043B\u043E\u0432 \u0430\u0432\u0430\u0442\u0430\u0440\u0430"_q : u"Avatar Corner Radius"_q);
					p.setPen(tokens.primary);
					p.drawText(
						QRect(padX, style::ConvertScale(10), raw->width() - padX * 2, st::normalFont->height),
						Qt::AlignRight | Qt::AlignVCenter,
						QString::number(*valueText) + u"%"_q);
				}, raw->lifetime());

				raw->sizeValue() | rpl::on_next([=](QSize s) {
					slider->setGeometry(
						padX,
						style::ConvertScale(34),
						std::max(10, s.width() - padX * 2),
						style::ConvertScale(20));
				}, raw->lifetime());

				return SectionBuilder::WidgetToAdd{
					.widget = std::move(wrap),
				};
			});
		});

	// 3. Peer Type Selector + Inline 44-Shape Grid
	AddCardSection(
		builder,
		Localized(
			u"Assign Shape (44 MD3 Shapes)"_q,
			u"\u041D\u0430\u0437\u043D\u0430\u0447\u0438\u0442\u044C \u0444\u043E\u0440\u043C\u0443 (44 \u0444\u043E\u0440\u043C\u044B MD3)"_q),
		[&] {
			builder.add([=](const WidgetContext &ctx) {
				auto wrap = object_ptr<Ui::RpWidget>(ctx.container);
				const auto raw = wrap.data();
				const auto padX = style::ConvertScale(14);
				const auto padTop = style::ConvertScale(12);
				const auto padBottom = style::ConvertScale(14);
				const auto chipH = style::ConvertScale(32);
				const auto gap = style::ConvertScale(6);
				const auto cellH = style::ConvertScale(88);

				auto peerButtons = std::make_shared<std::vector<QPointer<ReactiveChoiceTile>>>();
				peerButtons->reserve(peerTypes.size());

				auto shapeButtons = std::make_shared<std::vector<QPointer<ReactiveChoiceTile>>>();
				shapeButtons->reserve(Exd::AvatarShapes::kShapesCount);

				const auto refreshAll = [=] {
					for (const auto &pb : *peerButtons) {
						if (pb) pb->update();
					}
					for (const auto &sb : *shapeButtons) {
						if (sb) sb->update();
					}
				};

				// Peer type chips
				for (const auto type : peerTypes) {
					const auto btn = Ui::CreateChild<ReactiveChoiceTile>(raw);
					btn->setCursor(style::cur_pointer);
					peerButtons->push_back(btn);

					btn->paintRequest() | rpl::on_next([=] {
						auto p = QPainter(btn);
						auto hq = PainterHighQualityEnabler(p);
						const auto tokens = SafeM3Surface();
						const auto active = (*activePeerType == type);
						const auto r = QRectF(btn->rect()).adjusted(0.5, 0.5, -0.5, -0.5);
						const auto rad = r.height() * 0.5;
						p.setPen(Qt::NoPen);
						p.setBrush(active
							? tokens.primary
							: (btn->isOver() ? tokens.surfaceContainerHighest : tokens.surfaceContainerHigh));
						p.drawRoundedRect(r, rad, rad);
						p.setFont(active ? st::semiboldFont : st::normalFont);
						p.setPen(active ? tokens.onPrimary : tokens.onSurface);
						p.drawText(r, Qt::AlignCenter, Exd::AvatarShapes::LocalizedPeerType(type, isRu));
					}, btn->lifetime());

					btn->setClickedCallback([=] {
						*activePeerType = type;
						refreshAll();
					});
				}

				// 44-shape inline visual grid
				for (auto i = 0; i < Exd::AvatarShapes::kShapesCount; ++i) {
					const auto btn = Ui::CreateChild<ReactiveChoiceTile>(raw);
					btn->setCursor(style::cur_pointer);
					btn->setToolTip(Exd::AvatarShapes::ShapeName(i));
					shapeButtons->push_back(btn);

					btn->paintRequest() | rpl::on_next([=] {
						auto p = QPainter(btn);
						auto hq = PainterHighQualityEnabler(p);
						const auto tokens = SafeM3Surface();
						const auto active = (Exd::AvatarShapes::ShapeForPeerType(*activePeerType) == i);
						const auto r = QRectF(btn->rect()).adjusted(1., 1., -1., -1.);
						const auto tilePath = Exd::Md3::SquirclePath(r, style::ConvertScale(14), 0.65);

						p.setPen(Qt::NoPen);
						p.fillPath(
							tilePath,
							active
								? tokens.primaryContainer
								: (btn->isOver() ? tokens.surfaceContainerHighest : tokens.surfaceContainerHigh));
						if (active) {
							p.setBrush(Qt::NoBrush);
							p.setPen(QPen(tokens.primary, style::ConvertScaleExact(2.0)));
							p.drawPath(tilePath);
						}

						const auto side = float64(style::ConvertScale(40));
						const auto shapeRect = QRectF(
							(btn->width() - side) * 0.5,
							style::ConvertScale(10),
							side,
							side);
						Exd::AvatarShapes::PaintShapePreview(p, i, shapeRect, tokens.primary);

						if (active) {
							const auto badge = float64(style::ConvertScale(16));
							const auto br = QRectF(
								r.right() - badge - style::ConvertScale(5),
								r.top() + style::ConvertScale(5),
								badge,
								badge);
							p.setPen(Qt::NoPen);
							p.setBrush(tokens.primary);
							p.drawEllipse(br);
							QPainterPath check;
							check.moveTo(br.left() + badge * 0.27, br.top() + badge * 0.52);
							check.lineTo(br.left() + badge * 0.44, br.top() + badge * 0.69);
							check.lineTo(br.left() + badge * 0.74, br.top() + badge * 0.34);
							p.setBrush(Qt::NoBrush);
							p.setPen(QPen(tokens.onPrimary, style::ConvertScaleExact(1.6), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
							p.drawPath(check);
						}

						p.setFont(active ? st::semiboldFont : st::normalFont);
						p.setPen(active ? tokens.onPrimaryContainer : tokens.onSurfaceVariant);
						p.drawText(
							QRect(
								style::ConvertScale(3),
								int(shapeRect.bottom()) + style::ConvertScale(4),
								btn->width() - style::ConvertScale(6),
								btn->height() - int(shapeRect.bottom()) - style::ConvertScale(6)),
							Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
							Exd::AvatarShapes::ShapeName(i));
					}, btn->lifetime());

					btn->setClickedCallback([=] {
						Exd::AvatarShapes::SetShapeForPeerType(*activePeerType, i);
						Config().saveNow();
						refreshAll();
					});
				}

				const auto relayout = [=](int w) {
					if (w <= 0) {
						return;
					}
					const auto availW = std::max(1, w - padX * 2);
					// Layout peer chips
					auto cx = padX;
					auto cy = padTop;
					const auto fm = QFontMetrics(st::semiboldFont->f);
					for (auto i = 0; i < int(peerButtons->size()); ++i) {
						const auto lbl = Exd::AvatarShapes::LocalizedPeerType(peerTypes[i], isRu);
						const auto cw = std::min(availW, fm.horizontalAdvance(lbl) + style::ConvertScale(24));
						if (cx > padX && cx + cw > w - padX) {
							cx = padX;
							cy += chipH + gap;
						}
						if (const auto pb = (*peerButtons)[i]) {
							pb->setGeometry(cx, cy, cw, chipH);
						}
						cx += cw + gap;
					}

					const auto gridTop = cy + chipH + style::ConvertScale(14);
					const auto cols = std::max(3, std::min(5, availW / style::ConvertScale(82)));
					const auto cellW = std::max(style::ConvertScale(64), (availW - gap * (cols - 1)) / cols);
					const auto gridW = cellW * cols + gap * (cols - 1);
					const auto startX = padX + std::max(0, (availW - gridW) / 2);
					const auto rows = (Exd::AvatarShapes::kShapesCount + cols - 1) / cols;

					for (auto i = 0; i < int(shapeButtons->size()); ++i) {
						if (const auto sb = (*shapeButtons)[i]) {
							const auto r = i / cols;
							const auto c = i % cols;
							sb->setGeometry(
								startX + c * (cellW + gap),
								gridTop + r * (cellH + gap),
								cellW,
								cellH);
						}
					}

					const auto totalH = gridTop + rows * cellH + std::max(0, rows - 1) * gap + padBottom;
					if (raw->height() != totalH) {
						raw->setMinimumHeight(totalH);
						raw->setMaximumHeight(totalH);
						raw->resize(w, totalH);
					}
				};

				raw->widthValue() | rpl::on_next(relayout, raw->lifetime());
				relayout(style::ConvertScale(380));

				return SectionBuilder::WidgetToAdd{
					.widget = std::move(wrap),
				};
			});

			builder.addButton({
				.id = u"exd/avatar_shapes_reset"_q,
				.title = Localized(
					u"Reset All Shapes to Circle"_q,
					u"\u0421\u0431\u0440\u043E\u0441\u0438\u0442\u044C \u0432\u0441\u0435 \u0444\u043E\u0440\u043C\u044B \u043D\u0430 \u043A\u0440\u0443\u0433"_q),
				.icon = M3Icon(&st::menuIconRestore, kM3Coral),
				.onClick = [=] {
					Exd::AvatarShapes::SetShapesByIdEnabled(false);
					for (const auto type : peerTypes) {
						Exd::AvatarShapes::SetShapeForPeerType(
							type,
							Exd::AvatarShapes::kShapeCircle);
					}
					Config().setInt(kKeyAvatarCornerRadius, 0);
					Config().saveNow();
					Exd::Md3::RepaintAll();
				},
				.keywords = { u"avatar"_q, u"reset"_q, u"circle"_q },
			});
		});
}

} // namespace Settings::ExdUi
