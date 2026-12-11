/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop and exteraGram.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "exd/molten_vosk.h"

#include "base/weak_ptr.h"
#include "exd/exd_config.h"
#include "lang/lang_keys.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "exd/exd_md3.h"
#include "ui/abstract_button.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QLibrary>
#include <QtCore/QPointer>
#include <QtCore/QStandardPaths>
#include <QtWidgets/QFileDialog>

namespace Exd::Vosk {
namespace {

const auto kKeyEnabled = u"molten_vosk_enabled"_q;
const auto kKeyModel = u"molten_vosk_model"_q;

using VoskModelNewFn = void*(*)(const char*);
using VoskModelFreeFn = void(*)(void*);
using VoskRecNewFn = void*(*)(void*, float);
using VoskRecFreeFn = void(*)(void*);
using VoskRecAcceptFn = int(*)(void*, const char*, int);
using VoskRecFinalFn = const char*(*)(void*);

struct VoskApi {
	bool attempted = false;
	bool loaded = false;
	QLibrary lib;
	VoskModelNewFn modelNew = nullptr;
	VoskModelFreeFn modelFree = nullptr;
	VoskRecNewFn recNew = nullptr;
	VoskRecFreeFn recFree = nullptr;
	VoskRecAcceptFn recAccept = nullptr;
	VoskRecFinalFn recFinal = nullptr;
};

[[nodiscard]] bool IsRuLocale() {
	return Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
}

[[nodiscard]] QString VoskRootDir() {
	return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
		+ u"/molten_vosk"_q;
}

[[nodiscard]] VoskApi &Api() {
	static auto api = VoskApi();
	if (api.attempted) {
		return api;
	}
	api.attempted = true;
	const auto appDir = QCoreApplication::applicationDirPath();
	const auto dataDir = VoskRootDir();
	const QStringList candidates = {
		dataDir + u"/libvosk"_q,
		appDir + u"/libvosk"_q,
		u"vosk"_q,
		u"libvosk"_q,
	};
	for (const auto &name : candidates) {
		api.lib.setFileName(name);
		if (api.lib.load()) {
			api.modelNew = reinterpret_cast<VoskModelNewFn>(api.lib.resolve("vosk_model_new"));
			api.modelFree = reinterpret_cast<VoskModelFreeFn>(api.lib.resolve("vosk_model_free"));
			api.recNew = reinterpret_cast<VoskRecNewFn>(api.lib.resolve("vosk_recognizer_new"));
			api.recFree = reinterpret_cast<VoskRecFreeFn>(api.lib.resolve("vosk_recognizer_free"));
			api.recAccept = reinterpret_cast<VoskRecAcceptFn>(api.lib.resolve("vosk_recognizer_accept_waveform"));
			api.recFinal = reinterpret_cast<VoskRecFinalFn>(api.lib.resolve("vosk_recognizer_final_result"));
			if (api.modelNew && api.modelFree && api.recNew && api.recFree && api.recAccept && api.recFinal) {
				api.loaded = true;
				break;
			}
			api.lib.unload();
		}
	}
	return api;
}

} // namespace

bool Enabled() {
	return Exd::Bool(kKeyEnabled);
}

bool IsLibraryAvailable() {
	return Api().loaded;
}

QString ActiveModelId() {
	const auto id = Exd::String(kKeyModel).trimmed();
	return id.isEmpty() ? u"vosk-model-small-ru-0.22"_q : id;
}

void SetActiveModelId(const QString &modelId) {
	Exd::Config::Instance().setString(kKeyModel, modelId.trimmed());
	Exd::Config::Instance().saveNow();
}

std::vector<ModelInfo> AvailableModels() {
	const auto modelsDir = QDir(VoskRootDir() + u"/models"_q);
	std::vector<ModelInfo> list = {
		{ u"vosk-model-small-ru-0.22"_q, u"Russian Small (45 MB)"_q, u"ru"_q, u"https://alphacephei.com/vosk/models/vosk-model-small-ru-0.22.zip"_q, false },
		{ u"vosk-model-small-en-us-0.15"_q, u"English US Small (40 MB)"_q, u"en"_q, u"https://alphacephei.com/vosk/models/vosk-model-small-en-us-0.15.zip"_q, false },
		{ u"vosk-model-small-uk-v3-nano"_q, u"Ukrainian Nano (73 MB)"_q, u"uk"_q, u"https://alphacephei.com/vosk/models/vosk-model-small-uk-v3-nano.zip"_q, false },
	};
	for (auto &m : list) {
		m.installed = QDir(modelsDir.filePath(m.id)).exists();
	}
	return list;
}

QString TranscribePcm16k(const QByteArray &pcm16Mono, QString *errorOut) {
	auto &api = Api();
	if (!api.loaded) {
		if (errorOut) *errorOut = u"libvosk not found in molten_vosk directory"_q;
		return {};
	}
	const auto modelPath = VoskRootDir() + u"/models/"_q + ActiveModelId();
	if (!QDir(modelPath).exists()) {
		if (errorOut) *errorOut = u"Vosk model not installed: "_q + ActiveModelId();
		return {};
	}
	const auto utf8Path = modelPath.toUtf8();
	void *model = api.modelNew(utf8Path.constData());
	if (!model) {
		if (errorOut) *errorOut = u"Failed to load Vosk model"_q;
		return {};
	}
	void *rec = api.recNew(model, 16000.0f);
	if (!rec) {
		api.modelFree(model);
		if (errorOut) *errorOut = u"Failed to initialize Vosk recognizer"_q;
		return {};
	}
	api.recAccept(rec, pcm16Mono.constData(), int(pcm16Mono.size()));
	const auto *rawJson = api.recFinal(rec);
	const auto jsonBytes = rawJson ? QByteArray(rawJson) : QByteArray();
	api.recFree(rec);
	api.modelFree(model);

	const auto doc = QJsonDocument::fromJson(jsonBytes);
	return doc.object().value(u"text"_q).toString().trimmed();
}

void ShowSettingsBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"\u041E\u0444\u0444\u043B\u0430\u0439\u043D-\u0440\u0430\u0441\u0448\u0438\u0444\u0440\u043E\u0432\u043A\u0430 (Vosk)"_q
			: u"Offline Speech-to-Text (Vosk)"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		const auto available = IsLibraryAvailable();
		Exd::Md3::AddHeroHeader(
			content,
			isRu ? u"\u0420\u0430\u0441\u0448\u0438\u0444\u0440\u043E\u0432\u043A\u0430 \u0433\u043E\u043B\u043E\u0441\u043E\u0432\u044B\u0445 \u0431\u0435\u0437 \u0438\u043D\u0442\u0435\u0440\u043D\u0435\u0442\u0430"_q : u"Voice Transcription Without Internet"_q,
			available
				? (isRu ? u"\u0411\u0438\u0431\u043B\u0438\u043E\u0442\u0435\u043A\u0430 libvosk \u043D\u0430\u0439\u0434\u0435\u043D\u0430"_q : u"libvosk library detected"_q)
				: (isRu ? u"libvosk \u043D\u0435 \u043D\u0430\u0439\u0434\u0435\u043D\u0430 (\u043F\u043E\u043B\u043E\u0436\u0438\u0442\u0435 \u0432 molten_vosk/)"_q : u"libvosk not found (place it in molten_vosk/)"_q),
			&st::menuIconSoundOn,
			available ? u"READY"_q : u"NO LIB"_q);

		const auto toggleCard = Exd::Md3::AddCard(content);
		Exd::Md3::AddCardToggle(
			toggleCard,
			isRu ? u"\u0418\u0441\u043F\u043E\u043B\u044C\u0437\u043E\u0432\u0430\u0442\u044C \u043B\u043E\u043A\u0430\u043B\u044C\u043D\u044B\u0439 Vosk"_q : u"Use local offline Vosk"_q,
			Enabled(),
			[](bool value) { Exd::Config::Instance().setBool(kKeyEnabled, value); });

		Exd::Md3::AddSectionLabel(content, isRu ? u"\u041C\u043E\u0434\u0435\u043B\u0438"_q : u"Models"_q);
		const auto modelsCard = Exd::Md3::AddCard(content);
		const auto weakBox = base::make_weak(box.get());
		const auto weakModels = QPointer<Ui::VerticalLayout>(modelsCard);
		const auto weakController = base::make_weak(controller);
		const auto rebuild = box->lifetime().make_state<Fn<void()>>();
		*rebuild = [=] {
			if (!weakBox || !weakModels) {
				return;
			}
			weakModels->clear();
			const auto active = ActiveModelId();
			for (const auto &m : AvailableModels()) {
				const auto isActive = (active == m.id);
				Exd::Md3::AddCardRow(
					weakModels,
					m.title,
					(m.installed
						? (isRu ? u"\u0423\u0441\u0442\u0430\u043D\u043E\u0432\u043B\u0435\u043D\u0430"_q : u"Installed"_q)
						: (isRu ? u"\u041D\u0435 \u0443\u0441\u0442\u0430\u043D\u043E\u0432\u043B\u0435\u043D\u0430"_q : u"Not installed"_q))
						+ (m.language.isEmpty() ? QString() : (u"  |  "_q + m.language)),
					[=] {
						SetActiveModelId(m.id);
						if (weakBox && *rebuild) (*rebuild)();
						if (const auto c = weakController.get()) {
							c->showToast((isRu ? u"\u0412\u044B\u0431\u0440\u0430\u043D\u0430 \u043C\u043E\u0434\u0435\u043B\u044C: "_q : u"Selected model: "_q) + m.id);
						}
					},
					isActive ? (isRu ? u"\u0412\u044B\u0431\u0440\u0430\u043D\u0430"_q : u"Selected"_q) : QString(),
					QColor(),
					QColor(),
					isActive);
			}
			weakModels->resizeToWidth(weakBox->width());
		};
		(*rebuild)();

		Ui::AddSkip(content, style::ConvertScale(8));
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace Exd::Vosk
