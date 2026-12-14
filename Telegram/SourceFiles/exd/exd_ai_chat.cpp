#include "exd/exd_ai_chat.h"
#include "exd/exd_plugin_porter.h"

#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "base/unixtime.h"
#include "base/weak_ptr.h"
#include "exd/exd_ai_chat_section.h"
#include "exd/molten_ai_extras.h"
#include "exd/molten_vosk.h"
#include "settings.h"
#include <QtCore/QFile>
#include "lang/lang_keys.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/scroll_area.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtGui/QGuiApplication>
#include <QtGui/QClipboard>
#include <QtNetwork/QHttpMultiPart>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

namespace Exd {
namespace {

const auto kModels = std::array{
	u"gemini-2.5-flash"_q,
	u"gemini-2.5-pro"_q,
	u"gemini-2.5-flash-lite"_q,
};

struct Message {
	bool user = false;
	bool error = false;
	QString text;
	TimeId date = 0;
};

[[nodiscard]] QString ErrorFrom(const QByteArray &data) {
	const auto document = QJsonDocument::fromJson(data);
	const auto object = document.isArray()
		? document.array().first().toObject()
		: document.object();
	const auto message = object.value(u"error"_q).toObject()
		.value(u"message"_q).toString();
	if (!message.isEmpty()) {
		return message;
	}
	const auto blocked = object.value(u"promptFeedback"_q).toObject()
		.value(u"blockReason"_q).toString();
	if (!blocked.isEmpty()) {
		return u"Blocked: "_q + blocked;
	}
	const auto candidates = object.value(u"candidates"_q).toArray();
	if (!candidates.isEmpty()) {
		const auto reason = candidates[0].toObject()
			.value(u"finishReason"_q).toString();
		if (!reason.isEmpty() && reason != u"STOP"_q) {
			return u"Finish reason: "_q + reason;
		}
	}
	return QString();
}

struct State {
	std::vector<Message> history;
	QNetworkAccessManager *manager = nullptr;
	QString partial;
	bool waiting = false;
};

State &Chat() {
	static auto result = State();
	return result;
}


[[nodiscard]] QString ModelName() {
	const auto index = std::clamp(
		Int(u"ai_chat_model"_q),
		0,
		int(kModels.size()) - 1);
	return kModels[index];
}

[[nodiscard]] QString RolePrompt() {
	const auto custom = String(u"ai_chat_system_prompt"_q).trimmed();
	if (!custom.isEmpty()) {
		return custom;
	}
	switch (Int(u"ai_chat_role"_q)) {
	case 1: return u"You are a translator. Translate the user's text into Russian if it is in another language, otherwise into English. Reply with the translation only."_q;
	case 2: return u"You are an editor. Fix spelling, grammar and style of the user's text and reply with the corrected text only."_q;
	case 3: return u"You summarize the user's text in a few short sentences."_q;
	}
	return u"You are a helpful assistant."_q;
}

[[nodiscard]] int ReasoningEffortLevel() {
	return std::clamp(Int(u"ai_chat_reasoning_effort"_q), 0, 3);
}

[[nodiscard]] QString WhisperApiKey() {
	const auto llmKey = String(u"ai_chat_llm_key"_q).trimmed();
	if (!llmKey.isEmpty()) {
		return llmKey;
	}
	return String(u"ai_chat_key"_q).trimmed();
}

void TranscribeWhisper(
		const QString &endpoint,
		const QString &model,
		const QString &apiKey,
		const QByteArray &data,
		const QString &mime,
		Fn<void(QString text, bool ok)> done) {
	auto &chat = Chat();
	if (!chat.manager) {
		chat.manager = new QNetworkAccessManager(qApp);
	}
	auto multiPart = new QHttpMultiPart(QHttpMultiPart::FormDataType);
	const auto filename = mime.contains(u"mp4"_q, Qt::CaseInsensitive)
		? u"video.mp4"_q
		: u"voice.ogg"_q;
	QHttpPart filePart;
	filePart.setHeader(
		QNetworkRequest::ContentTypeHeader,
		mime.isEmpty() ? u"audio/ogg"_q : mime);
	filePart.setHeader(
		QNetworkRequest::ContentDispositionHeader,
		u"form-data; name=\"file\"; filename=\"%1\""_q.arg(filename));
	filePart.setBody(data);
	multiPart->append(filePart);

	QHttpPart modelPart;
	modelPart.setHeader(
		QNetworkRequest::ContentDispositionHeader,
		u"form-data; name=\"model\""_q);
	modelPart.setBody(model.toUtf8());
	multiPart->append(modelPart);

	QHttpPart formatPart;
	formatPart.setHeader(
		QNetworkRequest::ContentDispositionHeader,
		u"form-data; name=\"response_format\""_q);
	formatPart.setBody("json");
	multiPart->append(formatPart);

	QNetworkRequest request{ QUrl(endpoint) };
	request.setRawHeader("Authorization", "Bearer " + apiKey.toUtf8());
	const auto reply = chat.manager->post(request, multiPart);
	multiPart->setParent(reply);
	QObject::connect(reply, &QNetworkReply::finished, [=] {
		reply->deleteLater();
		const auto bytes = reply->readAll();
		const auto object = QJsonDocument::fromJson(bytes).object();
		const auto text = object.value(u"text"_q).toString().trimmed();
		if (!text.isEmpty()) {
			done(text, true);
		} else {
			const auto error = ErrorFrom(bytes);
			done(error.isEmpty() ? reply->errorString() : error, false);
		}
	});
}

[[nodiscard]] int HistoryLimit() {
	switch (Int(u"ai_chat_history"_q)) {
	case 0: return 1;
	case 1: return 10;
	case 2: return 30;
	}
	return 1000;
}

[[nodiscard]] bool CustomProvider() {
	return (Int(u"ai_chat_llm_provider"_q) > 0);
}

void Request(
		Fn<void(QString answer, bool ok)> done,
		Fn<void(QString partial)> progress) {
	auto &chat = Chat();
	if (CustomProvider()) {
		auto list = QJsonArray();
		auto messages = std::vector<Message>();
		for (const auto &message : chat.history) {
			if (!message.error) {
				messages.push_back(message);
			}
		}
		const auto limit = HistoryLimit();
		auto skip = std::max(int(messages.size()) - limit, 0);
		while (skip < int(messages.size()) && !messages[skip].user) {
			++skip;
		}
		for (auto i = skip; i < int(messages.size()); ++i) {
			list.push_back(QJsonObject{
				{ u"role"_q, messages[i].user ? u"user"_q : u"assistant"_q },
				{ u"content"_q, messages[i].text },
			});
		}
		Exd::PluginPorter::Complete(
			u"ai_chat_llm"_q,
			RolePrompt(),
			list,
			std::move(done));
		return;
	}
	if (!chat.manager) {
		chat.manager = new QNetworkAccessManager(qApp);
	}
	auto contents = QJsonArray();
	auto messages = std::vector<Message>();
	for (const auto &message : chat.history) {
		if (!message.error) {
			messages.push_back(message);
		}
	}
	const auto limit = HistoryLimit();
	auto skip = std::max(int(messages.size()) - limit, 0);
	while (skip < int(messages.size()) && !messages[skip].user) {
		++skip;
	}
	auto index = 0;
	for (const auto &message : messages) {
		if (index++ < skip) {
			continue;
		}
		contents.push_back(QJsonObject{
			{ u"role"_q, message.user ? u"user"_q : u"model"_q },
			{ u"parts"_q, QJsonArray{ QJsonObject{
				{ u"text"_q, message.text },
			} } },
		});
	}
	const auto streaming = Bool(u"ai_chat_streaming"_q);
	const auto requestUrl = QString(
		u"https://generativelanguage.googleapis.com/v1beta/models/"_q
		+ ModelName()
		+ (streaming
			? u":streamGenerateContent?alt=sse"_q
			: u":generateContent"_q));
	QNetworkRequest request{ QUrl(requestUrl) };
	request.setHeader(
		QNetworkRequest::ContentTypeHeader,
		u"application/json"_q);
	request.setRawHeader(
		"x-goog-api-key",
		String(u"ai_chat_key"_q).trimmed().toUtf8());
	auto generationConfig = QJsonObject{
		{ u"temperature"_q, Int(u"ai_chat_temperature"_q) / 10. },
	};
	const auto effort = ReasoningEffortLevel();
	if (effort > 0) {
		const auto budget = (effort == 1)
			? 1024
			: (effort == 2)
			? 4096
			: 16384;
		generationConfig.insert(u"thinkingConfig"_q, QJsonObject{
			{ u"thinkingBudget"_q, budget },
		});
	}
	const auto body = QJsonDocument(QJsonObject{
		{ u"contents"_q, contents },
		{ u"systemInstruction"_q, QJsonObject{
			{ u"parts"_q, QJsonArray{ QJsonObject{
				{ u"text"_q, RolePrompt() },
			} } },
		} },
		{ u"generationConfig"_q, generationConfig },
	}).toJson(QJsonDocument::Compact);
	const auto reply = chat.manager->post(request, body);
	if (streaming) {
		const auto buffer = std::make_shared<QByteArray>();
		const auto text = std::make_shared<QString>();
		const auto error = std::make_shared<QString>();
		const auto parse = [=] {
			while (true) {
				const auto end = buffer->indexOf('\n');
				if (end < 0) {
					break;
				}
				const auto line = buffer->left(end).trimmed();
				buffer->remove(0, end + 1);
				if (!line.startsWith("data:")) {
					continue;
				}
				const auto object = QJsonDocument::fromJson(
					line.mid(5).trimmed()).object();
				const auto message = ErrorFrom(line.mid(5).trimmed());
				if (!message.isEmpty()) {
					*error = message;
				}
				const auto candidates = object.value(
					u"candidates"_q).toArray();
				if (candidates.isEmpty()) {
					continue;
				}
				const auto parts = candidates[0].toObject()
					.value(u"content"_q).toObject()
					.value(u"parts"_q).toArray();
				for (const auto &part : parts) {
					*text += part.toObject().value(u"text"_q).toString();
				}
				progress(*text);
			}
		};
		QObject::connect(reply, &QNetworkReply::readyRead, [=] {
			buffer->append(reply->readAll());
			parse();
		});
		QObject::connect(reply, &QNetworkReply::finished, [=] {
			reply->deleteLater();
			buffer->append(reply->readAll());
			buffer->append('\n');
			parse();
			if (!text->isEmpty()) {
				done(text->trimmed(), true);
			} else if (!error->isEmpty()) {
				done(*error, false);
			} else {
				const auto message = ErrorFrom(*buffer);
				done(message.isEmpty() ? reply->errorString() : message, false);
			}
		});
		return;
	}
	QObject::connect(reply, &QNetworkReply::finished, [=] {
		reply->deleteLater();
		const auto data = reply->readAll();
		const auto object = QJsonDocument::fromJson(data).object();
		const auto candidates = object.value(u"candidates"_q).toArray();
		auto text = QString();
		if (!candidates.isEmpty()) {
			const auto parts = candidates[0].toObject()
				.value(u"content"_q).toObject()
				.value(u"parts"_q).toArray();
			for (const auto &part : parts) {
				text += part.toObject().value(u"text"_q).toString();
			}
		}
		if (!text.isEmpty()) {
			done(text.trimmed(), true);
			return;
		}
		const auto error = ErrorFrom(data);
		done(error.isEmpty() ? reply->errorString() : error, false);
	});
}

[[nodiscard]] rpl::event_stream<> &Updates() {
	static auto result = rpl::event_stream<>();
	return result;
}

[[nodiscard]] QString HistoryPath() {
	return cWorkingDir() + u"tdata/exd_ai_chat.json"_q;
}

void SaveHistory() {
	auto list = QJsonArray();
	for (const auto &message : Chat().history) {
		list.push_back(QJsonObject{
			{ u"user"_q, message.user },
			{ u"error"_q, message.error },
			{ u"text"_q, message.text },
			{ u"date"_q, qint64(message.date) },
		});
	}
	auto file = QFile(HistoryPath());
	if (file.open(QIODevice::WriteOnly)) {
		file.write(QJsonDocument(list).toJson(QJsonDocument::Compact));
	}
}

void LoadHistory() {
	static auto loaded = false;
	if (std::exchange(loaded, true)) {
		return;
	}
	auto file = QFile(HistoryPath());
	if (!file.open(QIODevice::ReadOnly)) {
		return;
	}
	for (const auto &entry : QJsonDocument::fromJson(file.readAll()).array()) {
		const auto object = entry.toObject();
		Chat().history.push_back({
			.user = object.value(u"user"_q).toBool(),
			.error = object.value(u"error"_q).toBool(),
			.text = object.value(u"text"_q).toString(),
			.date = TimeId(object.value(u"date"_q).toInteger()),
		});
	}
}

} // namespace

void ShowKeyBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
		box->setTitle(tr::lng_exd_ai_key());
		box->setWidth(Exd::Md3::BoxWidth());
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });
		const auto content = box->verticalLayout();

		Ui::AddSkip(content, style::ConvertScale(4));

		Exd::Md3::AddSectionLabel(content, tr::lng_exd_ai_key(tr::now));
		const auto keyCard = Exd::Md3::AddCard(content, 8);
		const auto field = keyCard->add(
			object_ptr<Ui::InputField>(
				keyCard,
				st::defaultInputField,
				tr::lng_exd_ai_key(),
				String(u"ai_chat_key"_q)),
			style::margins(
				style::ConvertScale(16),
				style::ConvertScale(4),
				style::ConvertScale(16),
				style::ConvertScale(8)));
		content->add(
			object_ptr<Ui::FlatLabel>(
				content,
				tr::lng_exd_ai_key_about(),
				st::boxDividerLabel),
			style::margins(
				style::ConvertScale(18),
				style::ConvertScale(6),
				style::ConvertScale(18),
				style::ConvertScale(4)));

		Exd::Md3::AddSectionLabel(
			content,
			isRu
				? u"\u0421\u0438\u0441\u0442\u0435\u043C\u043D\u044B\u0439 \u043F\u0440\u043E\u043C\u043F\u0442"_q
				: u"System Prompt"_q);
		const auto promptCard = Exd::Md3::AddCard(content, 8);
		const auto promptField = promptCard->add(
			object_ptr<Ui::InputField>(
				promptCard,
				st::defaultInputField,
				Ui::InputField::Mode::MultiLine,
				rpl::single(isRu
					? u"\u0421\u0438\u0441\u0442\u0435\u043C\u043D\u044B\u0439 \u043F\u0440\u043E\u043C\u043F\u0442 (\u043F\u0443\u0441\u0442\u043E = \u043F\u043E \u0440\u043E\u043B\u0438)"_q
					: u"Custom system prompt (empty = use role preset)"_q),
				String(u"ai_chat_system_prompt"_q)),
			style::margins(
				style::ConvertScale(16),
				style::ConvertScale(4),
				style::ConvertScale(16),
				style::ConvertScale(8)));

		const auto effortName = [=](int level) -> QString {
			if (isRu) {
				switch (level) {
				case 1: return u"\u041D\u0438\u0437\u043A\u0438\u0439"_q;
				case 2: return u"\u0421\u0440\u0435\u0434\u043D\u0438\u0439"_q;
				case 3: return u"\u0412\u044B\u0441\u043E\u043A\u0438\u0439"_q;
				default: return u"\u0410\u0432\u0442\u043E"_q;
				}
			}
			switch (level) {
			case 1: return u"Low"_q;
			case 2: return u"Medium"_q;
			case 3: return u"High"_q;
			default: return u"Auto"_q;
			}
		};
		const auto sttName = [=](int provider) -> QString {
			switch (provider) {
			case 1: return u"Gemini"_q;
			case 2: return u"Groq Whisper"_q;
			case 3: return u"OpenAI Whisper"_q;
			default: return u"Telegram"_q;
			}
		};
		Exd::Md3::AddSectionLabel(
			content,
			isRu
				? u"\u0413\u0435\u043D\u0435\u0440\u0430\u0446\u0438\u044F \u0438 \u0433\u043E\u043B\u043E\u0441"_q
				: u"Generation & Voice"_q);
		const auto optionsCard = Exd::Md3::AddCard(content);
		const auto weakControls = QPointer<Ui::VerticalLayout>(optionsCard);
		const auto weakBox = base::make_weak(box.get());
		const auto rebuildControls = box->lifetime().make_state<Fn<void()>>();
		*rebuildControls = [=] {
			if (!weakControls || !weakBox) {
				return;
			}
			weakControls->clear();
			const auto curEffort = ReasoningEffortLevel();
			Exd::Md3::AddCardRow(
				weakControls,
				isRu
					? u"\u0413\u043B\u0443\u0431\u0438\u043D\u0430 \u0440\u0430\u0441\u0441\u0443\u0436\u0434\u0435\u043D\u0438\u0439"_q
					: u"Reasoning Effort"_q,
				isRu
					? u"\u041D\u0430\u0436\u043C\u0438\u0442\u0435 \u0434\u043B\u044F \u043F\u0435\u0440\u0435\u043A\u043B\u044E\u0447\u0435\u043D\u0438\u044F \u0431\u044E\u0434\u0436\u0435\u0442\u0430 \u0440\u0430\u0437\u043C\u044B\u0448\u043B\u0435\u043D\u0438\u0439"_q
					: u"Click to cycle thinking budget level"_q,
				[=] {
					Config::Instance().setInt(
						u"ai_chat_reasoning_effort"_q,
						(ReasoningEffortLevel() + 1) % 4);
					if (weakBox && *rebuildControls) {
						(*rebuildControls)();
					}
				},
				effortName(curEffort));
			const auto curStt = std::clamp(Int(u"transcribe_provider"_q), 0, 3);
			Exd::Md3::AddCardRow(
				weakControls,
				isRu
					? u"\u041F\u0440\u043E\u0432\u0430\u0439\u0434\u0435\u0440 \u0440\u0430\u0441\u0448\u0438\u0444\u0440\u043E\u0432\u043A\u0438 \u0433\u043E\u043B\u043E\u0441\u0430"_q
					: u"Voice Transcription Provider"_q,
				isRu
					? u"Telegram, Gemini, Groq Whisper \u0438\u043B\u0438 OpenAI Whisper"_q
					: u"Telegram, Gemini, Groq Whisper or OpenAI Whisper"_q,
				[=] {
					Config::Instance().setInt(
						u"transcribe_provider"_q,
						(std::clamp(Int(u"transcribe_provider"_q), 0, 3) + 1) % 4);
					if (weakBox && *rebuildControls) {
						(*rebuildControls)();
					}
				},
				sttName(curStt));
			if (const auto card = weakControls->parentWidget()
				; card && card->width() > 0) {
				weakControls->resizeToWidth(card->width());
			}
		};
		(*rebuildControls)();

		Ui::AddSkip(content, style::ConvertScale(8));
		box->setFocusCallback([=] { field->setFocusFast(); });
		box->addButton(tr::lng_settings_save(), [=] {
			Config::Instance().setString(
				u"ai_chat_key"_q,
				field->getLastText().trimmed());
			Config::Instance().setString(
				u"ai_chat_system_prompt"_q,
				promptField->getLastText().trimmed());
			box->closeBox();
		});
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

bool CanTranscribe() {
	if (Exd::Vosk::CanTranscribeOffline()) {
		return true;
	}
	const auto provider = Int(u"transcribe_provider"_q);
	if (provider == 1) {
		return !String(u"ai_chat_key"_q).trimmed().isEmpty();
	} else if (provider == 2 || provider == 3) {
		return !WhisperApiKey().isEmpty();
	}
	return false;
}

void Transcribe(
		const QByteArray &data,
		const QString &mime,
		Fn<void(QString text, bool ok)> done) {
	if (Exd::Vosk::CanTranscribeOffline()) {
		Exd::Vosk::TranscribeAudioBytes(data, std::move(done));
		return;
	}
	const auto provider = Int(u"transcribe_provider"_q);
	if (provider == 2) {
		TranscribeWhisper(
			u"https://api.groq.com/openai/v1/audio/transcriptions"_q,
			u"whisper-large-v3-turbo"_q,
			WhisperApiKey(),
			data,
			mime,
			std::move(done));
		return;
	} else if (provider == 3) {
		TranscribeWhisper(
			u"https://api.openai.com/v1/audio/transcriptions"_q,
			u"whisper-1"_q,
			WhisperApiKey(),
			data,
			mime,
			std::move(done));
		return;
	}
	auto &chat = Chat();
	if (!chat.manager) {
		chat.manager = new QNetworkAccessManager(qApp);
	}
	const auto requestUrl = QString(
		u"https://generativelanguage.googleapis.com/v1beta/models/"_q
		+ ModelName()
		+ u":generateContent"_q);
	QNetworkRequest request{ QUrl(requestUrl) };
	request.setHeader(
		QNetworkRequest::ContentTypeHeader,
		u"application/json"_q);
	request.setRawHeader(
		"x-goog-api-key",
		String(u"ai_chat_key"_q).trimmed().toUtf8());
	const auto body = QJsonDocument(QJsonObject{
		{ u"contents"_q, QJsonArray{ QJsonObject{
			{ u"role"_q, u"user"_q },
			{ u"parts"_q, QJsonArray{
				QJsonObject{
					{ u"inline_data"_q, QJsonObject{
						{ u"mime_type"_q, mime },
						{ u"data"_q, QString::fromLatin1(data.toBase64()) },
					} },
				},
				QJsonObject{
					{ u"text"_q, u"Transcribe the speech in this recording "
						"verbatim in its original language. Return only the "
						"transcription text without comments."_q },
				},
			} },
		} } },
		{ u"generationConfig"_q, QJsonObject{
			{ u"temperature"_q, 0. },
		} },
	}).toJson(QJsonDocument::Compact);
	const auto reply = chat.manager->post(request, body);
	QObject::connect(reply, &QNetworkReply::finished, [=] {
		reply->deleteLater();
		const auto bytes = reply->readAll();
		const auto object = QJsonDocument::fromJson(bytes).object();
		const auto candidates = object.value(u"candidates"_q).toArray();
		auto text = QString();
		if (!candidates.isEmpty()) {
			const auto parts = candidates[0].toObject()
				.value(u"content"_q).toObject()
				.value(u"parts"_q).toArray();
			for (const auto &part : parts) {
				text += part.toObject().value(u"text"_q).toString();
			}
		}
		if (!text.trimmed().isEmpty()) {
			done(text.trimmed(), true);
		} else {
			const auto error = ErrorFrom(bytes);
			done(error.isEmpty() ? reply->errorString() : error, false);
		}
	});
}

std::vector<AiChatMessage> AiChatHistory() {
	LoadHistory();
	auto result = std::vector<AiChatMessage>();
	for (const auto &message : Chat().history) {
		result.push_back({
			message.user,
			message.error,
			message.text,
			message.date,
		});
	}
	return result;
}

QString AiChatPartial() {
	return Chat().partial;
}

bool AiChatWaiting() {
	return Chat().waiting;
}

QString AiChatModel() {
	return CustomProvider()
		? Exd::PluginPorter::ModelFor(u"ai_chat_llm"_q)
		: ModelName();
}

rpl::producer<> AiChatUpdates() {
	return Updates().events();
}

void AiChatClear() {
	LoadHistory();
	if (Chat().waiting) {
		return;
	}
	Chat().history.clear();
	SaveHistory();
	Updates().fire({});
}

bool AiChatSend(
		not_null<Window::SessionController*> controller,
		const QString &text) {
	LoadHistory();
	if (text.trimmed().isEmpty() || Chat().waiting) {
		return false;
	} else if (CustomProvider()) {
		if (!Exd::PluginPorter::ConfiguredFor(u"ai_chat_llm"_q)) {
			controller->showToast(tr::lng_exd_ai_provider_setup(tr::now));
			return false;
		}
	} else if (String(u"ai_chat_key"_q).trimmed().isEmpty()) {
		ShowKeyBox(controller);
		return false;
	}
	Chat().history.push_back({
		.user = true,
		.text = text.trimmed(),
		.date = base::unixtime::now(),
	});
	Chat().waiting = true;
	Chat().partial = QString();
	SaveHistory();
	Updates().fire({});
	Request([=](QString answer, bool ok) {
		Chat().waiting = false;
		Chat().partial = QString();
		if (ok && Exd::AiExtras::FilterReasoningEnabled()) {
			const auto filtered = Exd::AiExtras::FilterReasoning(answer);
			if (!filtered.answer.isEmpty()) {
				answer = filtered.answer;
			}
		}
		Chat().history.push_back({
			.error = !ok,
			.text = (!ok && CustomProvider() && !answer.isEmpty())
				? tr::lng_exd_ai_provider_error(
					tr::now,
					lt_text,
					answer)
				: answer,
			.date = base::unixtime::now(),
		});
		SaveHistory();
		Updates().fire({});
	}, [=](QString partial) {
		if (Exd::AiExtras::FilterReasoningEnabled()) {
			const auto filtered = Exd::AiExtras::FilterReasoning(partial);
			partial = filtered.answer;
		}
		Chat().partial = partial;
		Updates().fire({});
	});
	return true;
}

void ShowAiChat(not_null<Window::SessionController*> controller) {
	Exd::ShowAiChatSection(controller);
}

} // namespace Exd
