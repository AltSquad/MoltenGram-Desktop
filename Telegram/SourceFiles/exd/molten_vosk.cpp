/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop and exteraGram.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "exd/molten_vosk.h"

#include "base/weak_ptr.h"
#include "exd/exd_config.h"
#include "ffmpeg/ffmpeg_utility.h"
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
#include <QtCore/QTemporaryFile>
#include <crl/crl_async.h>
#include <crl/crl_on_main.h>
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

[[nodiscard]] QByteArray DecodeAudioFileToPcm16k(const QString &filePath) {
	QByteArray result;
	if (filePath.isEmpty() || !QFile::exists(filePath)) {
		return result;
	}
	AVFormatContext *fmtCtx = nullptr;
	const auto u8Path = filePath.toUtf8();
	if (avformat_open_input(&fmtCtx, u8Path.constData(), nullptr, nullptr) < 0) {
		return result;
	}
	const auto closeFmt = gsl::finally([&] {
		avformat_close_input(&fmtCtx);
	});
	if (avformat_find_stream_info(fmtCtx, nullptr) < 0) {
		return result;
	}
	int audioStream = -1;
	for (unsigned int i = 0; i < fmtCtx->nb_streams; ++i) {
		if (fmtCtx->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
			audioStream = int(i);
			break;
		}
	}
	if (audioStream < 0) {
		return result;
	}
	const auto codecPar = fmtCtx->streams[audioStream]->codecpar;
	const auto codec = avcodec_find_decoder(codecPar->codec_id);
	if (!codec) {
		return result;
	}
	auto codecCtx = avcodec_alloc_context3(codec);
	if (!codecCtx) {
		return result;
	}
	const auto freeCodec = gsl::finally([&] {
		avcodec_free_context(&codecCtx);
	});
	if (avcodec_parameters_to_context(codecCtx, codecPar) < 0
		|| avcodec_open2(codecCtx, codec, nullptr) < 0) {
		return result;
	}
	SwrContext *swr = nullptr;
	AVChannelLayout monoLayout = AV_CHANNEL_LAYOUT_MONO;
	if (swr_alloc_set_opts2(
			&swr,
			&monoLayout,
			AV_SAMPLE_FMT_S16,
			16000,
			&codecCtx->ch_layout,
			codecCtx->sample_fmt,
			codecCtx->sample_rate,
			0,
			nullptr) < 0 || !swr) {
		return result;
	}
	const auto freeSwr = gsl::finally([&] {
		swr_free(&swr);
	});
	if (swr_init(swr) < 0) {
		return result;
	}
	auto frame = av_frame_alloc();
	auto pkt = av_packet_alloc();
	const auto freePktFrame = gsl::finally([&] {
		av_frame_free(&frame);
		av_packet_free(&pkt);
	});
	if (!frame || !pkt) {
		return result;
	}
	constexpr int kMaxBytes = 16000 * 2 * 300; // up to 5 minutes
	while (av_read_frame(fmtCtx, pkt) >= 0 && result.size() < kMaxBytes) {
		const auto unref = gsl::finally([&] { av_packet_unref(pkt); });
		if (pkt->stream_index != audioStream) {
			continue;
		}
		if (avcodec_send_packet(codecCtx, pkt) < 0) {
			continue;
		}
		while (avcodec_receive_frame(codecCtx, frame) >= 0) {
			const int outCount = swr_get_out_samples(swr, frame->nb_samples);
			if (outCount <= 0) {
				continue;
			}
			QByteArray chunk(outCount * int(sizeof(int16_t)), Qt::Uninitialized);
			uint8_t *outPtr = reinterpret_cast<uint8_t*>(chunk.data());
			const int converted = swr_convert(
				swr,
				&outPtr,
				outCount,
				const_cast<const uint8_t**>(frame->extended_data),
				frame->nb_samples);
			if (converted > 0) {
				result.append(chunk.constData(), converted * int(sizeof(int16_t)));
			}
		}
	}
	return result;
}

bool CanTranscribeOffline() {
	if (!Enabled() || !IsLibraryAvailable()) {
		return false;
	}
	const auto modelPath = VoskRootDir() + u"/models/"_q + ActiveModelId();
	return QDir(modelPath).exists();
}

void TranscribeAudioBytes(
		const QByteArray &data,
		Fn<void(QString text, bool ok)> done) {
	crl::async([data, done = std::move(done)]() mutable {
		QTemporaryFile tmp(QDir::tempPath() + u"/molten_vosk_XXXXXX.ogg"_q);
		QString text;
		QString err;
		if (!tmp.open()) {
			err = u"Failed to create temporary audio file"_q;
		} else {
			tmp.write(data);
			tmp.flush();
			const auto path = tmp.fileName();
			tmp.close();
			const auto pcm = DecodeAudioFileToPcm16k(path);
			if (pcm.isEmpty()) {
				err = u"Failed to decode voice audio for Vosk"_q;
			} else {
				text = TranscribePcm16k(pcm, &err);
			}
		}
		const auto ok = !text.isEmpty();
		const auto result = ok ? text : (err.isEmpty() ? u"Empty transcription"_q : err);
		crl::on_main([done = std::move(done), result, ok] {
			done(result, ok);
		});
	});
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
