/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "exd/molten_ai_extras.h"

#include "base/weak_ptr.h"
#include "exd/exd_ai_chat.h"
#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "lang/lang_keys.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "ui/abstract_button.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <QtCore/QRegularExpression>

namespace Exd::AiExtras {
namespace {

const auto kKeyFilterReasoning = u"ai_chat_filter_reasoning"_q;
const auto kKeyLlmProvider = u"ai_chat_llm_provider"_q;
const auto kKeyLlmEndpoint = u"ai_chat_llm_endpoint"_q;
const auto kKeyLlmModel = u"ai_chat_llm_model"_q;

[[nodiscard]] bool IsRuLocale() {
	return Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
}

} // namespace

std::vector<ProviderPreset> ProviderPresets() {
	return {
		{
			.id = u"gemini"_q,
			.title = u"Google Gemini (gemini-2.5-flash)"_q,
			.baseUrl = u"https://generativelanguage.googleapis.com/v1beta/openai/"_q,
			.defaultModel = u"gemini-2.5-flash"_q,
			.requiresKey = true,
		},
		{
			.id = u"perplexity"_q,
			.title = u"Perplexity Web Search (sonar-pro)"_q,
			.baseUrl = u"https://api.perplexity.ai/"_q,
			.defaultModel = u"sonar-pro"_q,
			.requiresKey = true,
		},
		{
			.id = u"requesty"_q,
			.title = u"Requesty Router (openai/gpt-4o-mini)"_q,
			.baseUrl = u"https://router.requesty.ai/v1/"_q,
			.defaultModel = u"openai/gpt-4o-mini"_q,
			.requiresKey = true,
		},
		{
			.id = u"deepseek"_q,
			.title = u"DeepSeek (deepseek-chat)"_q,
			.baseUrl = u"https://api.deepseek.com/v1/"_q,
			.defaultModel = u"deepseek-chat"_q,
			.requiresKey = true,
		},
		{
			.id = u"groq"_q,
			.title = u"Groq Fast Inference (llama-3.3-70b-versatile)"_q,
			.baseUrl = u"https://api.groq.com/openai/v1/"_q,
			.defaultModel = u"llama-3.3-70b-versatile"_q,
			.requiresKey = true,
		},
		{
			.id = u"openrouter"_q,
			.title = u"OpenRouter (deepseek/deepseek-r1)"_q,
			.baseUrl = u"https://openrouter.ai/api/v1/"_q,
			.defaultModel = u"deepseek/deepseek-r1"_q,
			.requiresKey = true,
		},
		{
			.id = u"openai"_q,
			.title = u"OpenAI (gpt-4o-mini)"_q,
			.baseUrl = u"https://api.openai.com/v1/"_q,
			.defaultModel = u"gpt-4o-mini"_q,
			.requiresKey = true,
		},
		{
			.id = u"ollama"_q,
			.title = u"Ollama Local (localhost:11434)"_q,
			.baseUrl = u"http://127.0.0.1:11434/v1/"_q,
			.defaultModel = u"qwen2.5:7b"_q,
			.requiresKey = false,
		},
		{
			.id = u"lmstudio"_q,
			.title = u"LM Studio Local (localhost:1234)"_q,
			.baseUrl = u"http://127.0.0.1:1234/v1/"_q,
			.defaultModel = u"local-model"_q,
			.requiresKey = false,
		},
	};
}

FilteredResponse FilterReasoning(const QString &raw) {
	static const QRegularExpression thinkRe(
		u"<think>([\\s\\S]*?)</think>"_q,
		QRegularExpression::CaseInsensitiveOption);
	QStringList thoughts;
	auto cleaned = raw;
	auto it = thinkRe.globalMatch(raw);
	while (it.hasNext()) {
		const auto m = it.next();
		const auto t = m.captured(1).trimmed();
		if (!t.isEmpty()) {
			thoughts.push_back(t);
		}
	}
	cleaned.remove(thinkRe);
	// Handle unclosed streaming <think> tag
	const auto openIdx = cleaned.indexOf(u"<think>"_q, 0, Qt::CaseInsensitive);
	if (openIdx >= 0) {
		const auto tail = cleaned.mid(openIdx + 7).trimmed();
		if (!tail.isEmpty()) {
			thoughts.push_back(tail);
		}
		cleaned = cleaned.left(openIdx);
	}
	return {
		.reasoning = thoughts.join(u"\n\n"_q),
		.answer = cleaned.trimmed(),
	};
}

bool FilterReasoningEnabled() {
	return Exd::Bool(kKeyFilterReasoning);
}

void ApplyProviderPreset(const ProviderPreset &preset) {
	auto &cfg = Exd::Config::Instance();
	// Indices match kProviders in exd_plugin_porter.cpp:
	// 0=Gemini native, 1=OpenAI, 2=Anthropic, 3=OpenRouter, 4=Groq,
	// 5=DeepSeek, 6=Ollama, 7=LM Studio, 8=Custom OpenAI-compat, 9=Gemini OpenAI
	if (preset.id == u"gemini"_q) {
		cfg.setInt(kKeyLlmProvider, 0);
		cfg.setString(kKeyLlmEndpoint, QString());
		cfg.setString(kKeyLlmModel, QString());
	} else if (preset.id == u"openai"_q) {
		cfg.setInt(kKeyLlmProvider, 1);
		cfg.setString(kKeyLlmEndpoint, preset.baseUrl);
		cfg.setString(kKeyLlmModel, preset.defaultModel);
	} else if (preset.id == u"openrouter"_q) {
		cfg.setInt(kKeyLlmProvider, 3);
		cfg.setString(kKeyLlmEndpoint, preset.baseUrl);
		cfg.setString(kKeyLlmModel, preset.defaultModel);
	} else if (preset.id == u"groq"_q) {
		cfg.setInt(kKeyLlmProvider, 4);
		cfg.setString(kKeyLlmEndpoint, preset.baseUrl);
		cfg.setString(kKeyLlmModel, preset.defaultModel);
	} else if (preset.id == u"deepseek"_q) {
		cfg.setInt(kKeyLlmProvider, 5);
		cfg.setString(kKeyLlmEndpoint, preset.baseUrl);
		cfg.setString(kKeyLlmModel, preset.defaultModel);
	} else if (preset.id == u"ollama"_q) {
		cfg.setInt(kKeyLlmProvider, 6);
		cfg.setString(kKeyLlmEndpoint, u"http://localhost:11434/api/chat"_q);
		cfg.setString(kKeyLlmModel, preset.defaultModel);
	} else if (preset.id == u"lmstudio"_q) {
		cfg.setInt(kKeyLlmProvider, 7);
		cfg.setString(kKeyLlmEndpoint, preset.baseUrl);
		cfg.setString(kKeyLlmModel, preset.defaultModel);
	} else {
		// Perplexity or custom OpenAI-compatible provider
		cfg.setInt(kKeyLlmProvider, 8);
		cfg.setString(kKeyLlmEndpoint, preset.baseUrl);
		cfg.setString(kKeyLlmModel, preset.defaultModel);
	}
	cfg.saveNow();
}

void RunQuickAction(
		not_null<Window::SessionController*> controller,
		const QString &instruction,
		const QString &inputText) {
	const auto prompt = instruction + u"\n\n"_q + inputText;
	Exd::ShowAiChat(controller);
	Exd::AiChatSend(controller, prompt);
}

void SetupCatalogInline(
		not_null<Ui::VerticalLayout*> container,
		not_null<Window::SessionController*> controller) {
	const auto isRu = IsRuLocale();
	const auto weakController = base::make_weak(controller);
	const auto filterCard = Exd::Md3::AddCard(container);
	Exd::Md3::AddCardToggle(
		filterCard,
		isRu
			? u"\u0424\u0438\u043B\u044C\u0442\u0440\u043E\u0432\u0430\u0442\u044C \u0431\u043B\u043E\u043A\u0438 <think> (\u0440\u0430\u0441\u0441\u0443\u0436\u0434\u0435\u043D\u0438\u044F)"_q
			: u"Filter <think> reasoning blocks"_q,
		FilterReasoningEnabled(),
		[](bool value) { Exd::Config::Instance().setBool(kKeyFilterReasoning, value); });

	Exd::Md3::AddSectionLabel(
		container,
		isRu ? u"\u041F\u0440\u0435\u0441\u0435\u0442\u044B \u043F\u0440\u043E\u0432\u0430\u0439\u0434\u0435\u0440\u043E\u0432"_q : u"Provider Presets"_q);
	const auto presetsCard = Exd::Md3::AddCard(container);
	const auto weakPresets = QPointer<Ui::VerticalLayout>(presetsCard);
	const auto rebuildPresets = container->lifetime().make_state<Fn<void()>>();
	*rebuildPresets = [=] {
		if (!weakPresets) {
			return;
		}
		weakPresets->clear();
		const auto activeProvider = Exd::Int(kKeyLlmProvider);
		const auto activeModel = Exd::String(kKeyLlmModel);
		const auto activeEndpoint = Exd::String(kKeyLlmEndpoint);
		for (const auto &preset : ProviderPresets()) {
			const auto isActive = (preset.id == u"gemini"_q)
				? (activeProvider == 0 && activeEndpoint.isEmpty())
				: (preset.id == u"ollama"_q)
				? (activeProvider == 6 && activeModel == preset.defaultModel)
				: (preset.id == u"lmstudio"_q)
				? (activeProvider == 7 && activeModel == preset.defaultModel)
				: (activeModel == preset.defaultModel
					&& activeEndpoint == preset.baseUrl);
			const auto badge = isActive
				? (isRu ? u"\u0410\u043A\u0442\u0438\u0432\u0435\u043D"_q : u"Active"_q)
				: (!preset.requiresKey
					? (isRu ? u"\u041B\u043E\u043A\u0430\u043B\u044C\u043D\u043E"_q : u"Local"_q)
					: QString());
			Exd::Md3::AddCardRow(
				weakPresets,
				preset.title,
				preset.defaultModel.isEmpty()
					? preset.baseUrl
					: (preset.defaultModel
						+ QString::fromUtf8(" \xC2\xB7 ")
						+ preset.baseUrl),
				[=] {
					ApplyProviderPreset(preset);
					if (weakPresets && *rebuildPresets) {
						(*rebuildPresets)();
					}
					if (const auto c = weakController.get()) {
						c->showToast((isRu ? u"\u0412\u044B\u0431\u0440\u0430\u043D \u043F\u0440\u043E\u0432\u0430\u0439\u0434\u0435\u0440: "_q : u"Active provider: "_q)
							+ preset.title);
					}
				},
				badge,
				QColor(),
				QColor(),
				isActive);
		}
		if (const auto card = weakPresets->parentWidget()
			; card && card->width() > 0) {
			weakPresets->resizeToWidth(card->width());
		}
	};
	(*rebuildPresets)();
}

void ShowAiCatalogBox(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"\u041A\u0430\u0442\u0430\u043B\u043E\u0433 \u0418\u0418-\u043C\u043E\u0434\u0435\u043B\u0435\u0439 \u0438 \u043F\u0440\u043E\u0432\u0430\u0439\u0434\u0435\u0440\u043E\u0432"_q
			: u"AI Models Catalog & Providers"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		const auto weakController = base::make_weak(controller);

		Ui::AddSkip(content, style::ConvertScale(4));
		SetupCatalogInline(content, controller);

		Exd::Md3::AddSectionLabel(content, isRu ? u"\u0414\u0435\u0439\u0441\u0442\u0432\u0438\u044F"_q : u"Quick Actions"_q);
		const auto actionsCard = Exd::Md3::AddCard(content);
		Exd::Md3::AddCardRow(
			actionsCard,
			isRu ? u"\u041E\u0442\u043A\u0440\u044B\u0442\u044C \u0418\u0418-\u0447\u0430\u0442"_q : u"Open AI Chat"_q,
			isRu ? u"\u041F\u0435\u0440\u0435\u0439\u0442\u0438 \u043A \u0434\u0438\u0430\u043B\u043E\u0433\u0443 \u0441 \u0432\u044B\u0431\u0440\u0430\u043D\u043D\u043E\u0439 \u043C\u043E\u0434\u0435\u043B\u044C\u044E"_q : u"Open conversation with selected model"_q,
			[=] {
				box->closeBox();
				if (const auto c = weakController.get()) {
					Exd::ShowAiChat(c);
				}
			},
			QString(),
			QColor(),
			QColor(),
			false,
			&st::menuIconChatBubble);
		Exd::Md3::AddCardRow(
			actionsCard,
			isRu ? u"\u041D\u0430\u0441\u0442\u0440\u043E\u0438\u0442\u044C API-\u043A\u043B\u044E\u0447"_q : u"Configure API Key"_q,
			isRu ? u"\u0412\u0432\u0435\u0441\u0442\u0438 \u0442\u043E\u043A\u0435\u043D \u0438 \u043F\u0430\u0440\u0430\u043C\u0435\u0442\u0440\u044B \u0441\u0435\u0440\u0432\u0435\u0440\u0430"_q : u"Set API token and endpoint settings"_q,
			[=] {
				if (const auto c = weakController.get()) {
					Exd::ShowKeyBox(c);
				}
			},
			QString(),
			QColor(),
			QColor(),
			false,
			&st::menuIconLock);

		Ui::AddSkip(content, style::ConvertScale(8));
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace Exd::AiExtras
