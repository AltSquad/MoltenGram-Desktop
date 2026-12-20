#include "settings/sections/settings_exd_common.h"

#include "boxes/translate_box.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "exd/exd_ai_chat.h"
#include "exd/molten_ai_extras.h"
#include "exd/molten_inline_math.h"
#include "exd/molten_voice_changer.h"
#include "exd/molten_vosk.h"
#include "lang/lang_keys.h"
#include "spellcheck/spellcheck_types.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "ui/boxes/choose_language_box.h"
#include "ui/layers/generic_box.h"
#include "ui/new_badges.h"
#include "ui/text/text_utilities.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <utility>

namespace Settings::ExdUi {
namespace {

using namespace Builder;

void AddLocalizedChoice(
		SectionBuilder &builder,
		const QString &key,
		const QString &titleEn,
		const QString &titleRu,
		const std::vector<std::pair<QString, QString>> &options,
		const style::icon *icon = nullptr,
		std::optional<M3Pair> m3Colors = std::nullopt,
		QStringList keywords = {},
		rpl::producer<bool> shown = nullptr) {
	const auto controller = builder.controller();
	const auto optionLabel = [=](int idx) -> QString {
		if (idx < 0 || idx >= int(options.size())) {
			return options.empty()
				? QString()
				: LocalizedNow(options.front().first, options.front().second);
		}
		return LocalizedNow(options[idx].first, options[idx].second);
	};
	auto iconDesc = (icon && m3Colors)
		? M3Icon(icon, *m3Colors)
		: IconDescriptor();
	builder.addButton({
		.id = u"exd/"_q + key,
		.title = Localized(titleEn, titleRu),
		.st = (icon && m3Colors) ? nullptr : &st::settingsButtonNoIcon,
		.icon = std::move(iconDesc),
		.label = Config().intChanges(key)
			| rpl::map([=](int value) { return optionLabel(value); }),
		.onClick = [=] {
			if (!controller) {
				return;
			}
			controller->show(Box([=](not_null<Ui::GenericBox*> box) {
				box->setTitle(Localized(titleEn, titleRu));
				box->addTopButton(st::boxTitleClose, [=] {
					box->closeBox();
				});
				const auto container = box->verticalLayout();
				const auto current = Exd::Int(key);
				for (auto i = 0; i < int(options.size()); ++i) {
					const auto label = LocalizedNow(
						options[i].first,
						options[i].second);
					const auto btn = container->add(
						object_ptr<Ui::SettingsButton>(
							container,
							rpl::single(i == current
								? Ui::Text::Bold(label)
								: TextWithEntities{ label }),
							st::settingsButtonNoIcon));
					btn->setClickedCallback([=] {
						Config().setInt(key, i);
						box->closeBox();
					});
				}
				box->addButton(tr::lng_close(), [=] { box->closeBox(); });
			}));
		},
		.keywords = std::move(keywords),
		.shown = std::move(shown),
	});
}

void AddLocalizedSecretField(
		SectionBuilder &builder,
		const QString &configKey,
		const QString &titleEn,
		const QString &titleRu,
		const QString &placeholderEn,
		const QString &placeholderRu,
		bool secret,
		rpl::producer<bool> shown = nullptr) {
	const auto controller = builder.controller();
	builder.addButton({
		.id = u"exd/"_q + configKey,
		.title = Localized(titleEn, titleRu),
		.st = &st::settingsButtonNoIcon,
		.label = Config().stringChanges(configKey)
			| rpl::map([=](const QString &value) {
				if (value.trimmed().isEmpty()) {
					return tr::lng_exd_translate_none(tr::now);
				}
				return secret
					? (QString(u"\u2022\u2022\u2022\u2022"_q)
						+ value.trimmed().right(4))
					: value.trimmed();
			}),
		.onClick = [=] {
			if (!controller) {
				return;
			}
			ShowStringBox(
				controller,
				configKey,
				Localized(titleEn, titleRu),
				Localized(placeholderEn, placeholderRu));
		},
		.shown = std::move(shown),
	});
}

void AddTranslateProviderKeys(SectionBuilder &builder) {
	const auto controller = builder.controller();
	const auto showEditor = [=](
			const QString &configKey,
			Phrase rowTitle,
			Phrase rowPlaceholder) {
		if (!controller) {
			return;
		}
		controller->show(Box([=](not_null<Ui::GenericBox*> box) {
			box->setTitle(rpl::single(rowTitle(tr::now)));
			box->setWidth(st::boxWideWidth);
			box->addTopButton(st::boxTitleClose, [=] {
				box->closeBox();
			});
			const auto container = box->verticalLayout();
			Ui::AddSkip(container, 8);
			const auto field = container->add(object_ptr<Ui::InputField>(
				container,
				st::defaultInputField,
				rpl::single(rowPlaceholder(tr::now)),
				Exd::String(configKey)));
			field->setMaxLength(4096);
			Ui::AddSkip(container, 12);
			box->addButton(tr::lng_settings_save(), [=] {
				Config().setString(
					configKey,
					field->getLastText().trimmed());
				box->closeBox();
			});
			box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
			box->setFocusCallback([=] { field->setFocusFast(); });
		}));
	};
	const auto addField = [&](
			const QString &configKey,
			Phrase rowTitle,
			Phrase rowPlaceholder,
			bool secret) {
		builder.addButton({
			.id = u"exd/"_q + configKey,
			.title = rowTitle(),
			.st = &st::settingsButtonNoIcon,
			.label = Config().stringChanges(configKey)
				| rpl::map([=](const QString &value) {
					if (value.isEmpty()) {
						return tr::lng_exd_translate_none(tr::now);
					}
					return secret
						? (QString(u"\u2022\u2022\u2022\u2022"_q)
							+ value.right(4))
						: value;
				}),
			.onClick = [=] {
				showEditor(configKey, rowTitle, rowPlaceholder);
			},
		});
	};

	AddCardSection(builder, rpl::single(QString(u"DeepL"_q)), [&] {
		addField(
			u"ai_translate_deepl_key"_q,
			tr::lng_exd_translate_deepl_key,
			tr::lng_exd_translate_deepl_key,
			true);
		AddChoice(
			builder,
			u"ai_translate_deepl_formality"_q,
			tr::lng_exd_translate_deepl_formality,
			{
				&tr::lng_exd_translate_formality_default,
				&tr::lng_exd_translate_formality_less,
				&tr::lng_exd_translate_formality_more,
			});
	}, tr::lng_exd_translate_deepl_key_about());

	builder.addSkip();
	builder.addSubsectionTitle(rpl::single(QString(u"Yandex"_q)));
	AddAbout(builder, tr::lng_exd_translate_yandex_about());

	AddCardSection(builder, rpl::single(QString(u"Baidu"_q)), [&] {
		addField(
			u"ai_translate_baidu_app_id"_q,
			tr::lng_exd_translate_baidu_app_id,
			tr::lng_exd_translate_baidu_app_id,
			false);
		addField(
			u"ai_translate_baidu_secret"_q,
			tr::lng_exd_translate_baidu_secret,
			tr::lng_exd_translate_baidu_secret,
			true);
	});

	AddCardSection(builder, rpl::single(QString(u"LLM"_q)), [&] {
		addField(
			u"ai_translate_llm_key"_q,
			tr::lng_exd_translate_llm_key,
			tr::lng_exd_translate_llm_key,
			true);
		addField(
			u"ai_translate_llm_base_url"_q,
			tr::lng_exd_translate_llm_base_url,
			tr::lng_exd_translate_llm_base_url,
			false);
		addField(
			u"ai_translate_llm_model"_q,
			tr::lng_exd_translate_llm_model,
			tr::lng_exd_translate_llm_model,
			false);
	});
	AddAbout(builder, tr::lng_exd_translate_llm_key_about());
	AddAbout(builder, tr::lng_exd_translate_llm_base_url_about());
	AddAbout(builder, tr::lng_exd_translate_llm_model_about());
}

void AddAiCatalogInlineWidget(SectionBuilder &builder) {
	const auto controller = builder.controller();
	if (!controller) {
		return;
	}
	builder.add([=](const WidgetContext &ctx) {
		auto wrap = object_ptr<Ui::VerticalLayout>(ctx.container);
		Exd::AiExtras::SetupCatalogInline(wrap.data(), controller);
		return SectionBuilder::WidgetToAdd{ .widget = std::move(wrap) };
	});
}

void AddVoskInlineWidget(SectionBuilder &builder) {
	const auto controller = builder.controller();
	if (!controller) {
		return;
	}
	builder.add([=](const WidgetContext &ctx) {
		auto wrap = object_ptr<Ui::VerticalLayout>(ctx.container);
		Exd::Vosk::SetupSettingsInline(wrap.data(), controller);
		return SectionBuilder::WidgetToAdd{ .widget = std::move(wrap) };
	});
}

} // namespace

void FillAiHubPage(SectionBuilder &builder) {
	const auto controller = builder.controller();

	RegisterSearchEntry({
		.title = LocalizedNow(u"AI & Translate"_q, u"\u0418\u0418 \u0438 \u043F\u0435\u0440\u0435\u0432\u043E\u0434"_q),
		.subtitle = LocalizedNow(u"Assistant, translator, speech-to-text"_q, u"\u0410\u0441\u0441\u0438\u0441\u0442\u0435\u043D\u0442, \u043F\u0435\u0440\u0435\u0432\u043E\u0434\u0447\u0438\u043A, \u0440\u0430\u0441\u043F\u043E\u0437\u043D\u0430\u0432\u0430\u043D\u0438\u0435 \u0440\u0435\u0447\u0438"_q),
		.keywords = u"ai assistant translate stt speech vosk cloudflare gemini openai groq whisper"_q,
		.sectionId = ExdAiHubId(),
		.controlId = u"exd/ai_hub_open"_q,
	});
	RegisterSearchEntry({
		.title = LocalizedNow(u"Speech & STT"_q, u"\u0420\u0435\u0447\u044C \u0438 \u0440\u0430\u0441\u043F\u043E\u0437\u043D\u0430\u0432\u0430\u043D\u0438\u0435"_q),
		.subtitle = LocalizedNow(u"Telegram, Vosk offline, Cloudflare, Gemini, OpenAI, Groq Whisper"_q, u"Telegram, Vosk \u043E\u0444\u043B\u0430\u0439\u043D, Cloudflare, Gemini, OpenAI, Groq Whisper"_q),
		.keywords = u"stt speech transcribe voice vosk cloudflare gemini openai groq whisper"_q,
		.sectionId = ExdAiHubId(),
		.controlId = u"exd/transcribe_provider"_q,
	});

	AddCardSection(builder, tr::lng_exd_ai_chat(), [&] {
		builder.addSectionButton({
			.title = tr::lng_exd_ai_chat(),
			.targetSection = ExdAiChatId(),
			.icon = M3Icon(&st::exdMenuIconAi, kM3Purple),
		});
		builder.addButton({
			.id = u"exd/ai_hub_open"_q,
			.title = tr::lng_exd_ai_open(),
			.icon = M3Icon(&st::menuIconBot, kM3RoyalBlue),
			.onClick = [=] {
				if (controller) {
					Exd::ShowAiChat(controller);
				}
			},
			.keywords = { u"ai"_q, u"assistant"_q, u"gemini"_q },
		});
	}, tr::lng_exd_ai_settings_about());

	AddCardSection(builder, tr::lng_exd_cat_translate(), [&] {
		builder.addSectionButton({
			.title = tr::lng_exd_translate_messages(),
			.targetSection = ExdTranslateId(),
			.icon = M3Icon(&st::exdIconTranslate, kM3SkyBlue),
		});
		AddToggle(
			builder,
			u"translate_in_sheet"_q,
			Localized(
				u"Translate in bottom sheet"_q,
				u"\u041F\u0435\u0440\u0435\u0432\u043E\u0434 \u0432\u043E \u0432\u0441\u043F\u043B\u044B\u0432\u0430\u044E\u0449\u0435\u0439 \u043F\u0430\u043D\u0435\u043B\u0438"_q),
			{ u"translate"_q, u"sheet"_q, u"popup"_q },
			Localized(
				u"Open translation in a popup sheet instead of replacing message text"_q,
				u"\u041E\u0442\u043A\u0440\u044B\u0432\u0430\u0442\u044C \u043F\u0435\u0440\u0435\u0432\u043E\u0434 \u0432 \u043E\u0442\u0434\u0435\u043B\u044C\u043D\u043E\u0439 \u043F\u0430\u043D\u0435\u043B\u0438 \u0432\u043C\u0435\u0441\u0442\u043E \u0437\u0430\u043C\u0435\u043D\u044B \u0442\u0435\u043A\u0441\u0442\u0430 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F"_q),
			true);
	}, tr::lng_exd_cat_translate_about());

	const auto sttProviderEq = [](int target) {
		return rpl::single(Exd::Int(u"transcribe_provider"_q))
			| rpl::then(Config().intChanges(u"transcribe_provider"_q))
			| rpl::map([=](int value) { return value == target; });
	};

	AddCardSection(
		builder,
		Localized(
			u"Speech & STT"_q,
			u"\u0420\u0435\u0447\u044C \u0438 \u0440\u0430\u0441\u043F\u043E\u0437\u043D\u0430\u0432\u0430\u043D\u0438\u0435"_q),
		[&] {
			AddLocalizedChoice(
				builder,
				u"transcribe_provider"_q,
				u"Transcription provider"_q,
				u"\u041F\u0440\u043E\u0432\u0430\u0439\u0434\u0435\u0440 \u0440\u0430\u0441\u0448\u0438\u0444\u0440\u043E\u0432\u043A\u0438"_q,
				{
					{ u"Telegram"_q, u"Telegram"_q },
					{ u"Vosk (Offline)"_q, u"Vosk (\u043E\u0444\u043B\u0430\u0439\u043D)"_q },
					{ u"Cloudflare Workers AI"_q, u"Cloudflare Workers AI"_q },
					{ u"Google Gemini"_q, u"Google Gemini"_q },
					{ u"OpenAI Whisper"_q, u"OpenAI Whisper"_q },
					{ u"Groq Whisper"_q, u"Groq Whisper"_q },
				},
				&st::menuIconSoundOn,
				kM3Cyan,
				{ u"voice"_q, u"transcribe"_q, u"stt"_q, u"whisper"_q, u"vosk"_q, u"cloudflare"_q });
			AddLocalizedSecretField(
				builder,
				u"stt_cloudflare_account_id"_q,
				u"Cloudflare Account ID"_q,
				u"Cloudflare Account ID"_q,
				u"Enter Cloudflare account ID"_q,
				u"\u0412\u0432\u0435\u0434\u0438\u0442\u0435 ID \u0430\u043A\u043A\u0430\u0443\u043D\u0442\u0430 Cloudflare"_q,
				false,
				sttProviderEq(2));
			AddLocalizedSecretField(
				builder,
				u"stt_cloudflare_token"_q,
				u"Cloudflare API Token"_q,
				u"Cloudflare API-\u0442\u043E\u043A\u0435\u043D"_q,
				u"Enter Cloudflare API token"_q,
				u"\u0412\u0432\u0435\u0434\u0438\u0442\u0435 API-\u0442\u043E\u043A\u0435\u043D Cloudflare"_q,
				true,
				sttProviderEq(2));
			builder.addButton({
				.id = u"exd/stt_gemini_key"_q,
				.title = tr::lng_exd_premium_gemini_key(),
				.st = &st::settingsButtonNoIcon,
				.label = Config().stringChanges(
					u"ai_chat_key"_q
				) | rpl::map([](const QString &key) {
					return key.trimmed().isEmpty()
						? tr::lng_exd_streamer_hotkey_none(tr::now)
						: tr::lng_exd_premium_gemini_set(tr::now);
				}),
				.onClick = [=] {
					if (controller) {
						Exd::ShowKeyBox(controller);
					}
				},
				.shown = sttProviderEq(3),
			});
			AddLocalizedSecretField(
				builder,
				u"stt_openai_key"_q,
				u"OpenAI API Key (Whisper)"_q,
				u"API-\u043A\u043B\u044E\u0447 OpenAI (Whisper)"_q,
				u"sk-..."_q,
				u"sk-..."_q,
				true,
				sttProviderEq(4));
			AddLocalizedSecretField(
				builder,
				u"stt_groq_key"_q,
				u"Groq API Key (Whisper)"_q,
				u"API-\u043A\u043B\u044E\u0447 Groq (Whisper)"_q,
				u"gsk_..."_q,
				u"gsk_..."_q,
				true,
				sttProviderEq(5));
		},
		Localized(
			u"Choose how voice messages are transcribed. Vosk runs fully offline using local models below."_q,
			u"\u0412\u044B\u0431\u0435\u0440\u0438\u0442\u0435 \u043F\u0440\u043E\u0432\u0430\u0439\u0434\u0435\u0440 \u0440\u0430\u0441\u0448\u0438\u0444\u0440\u043E\u0432\u043A\u0438 \u0433\u043E\u043B\u043E\u0441\u043E\u0432\u044B\u0445. Vosk \u0440\u0430\u0431\u043E\u0442\u0430\u0435\u0442 \u043F\u043E\u043B\u043D\u043E\u0441\u0442\u044C\u044E \u043E\u0444\u043B\u0430\u0439\u043D \u0441 \u043B\u043E\u043A\u0430\u043B\u044C\u043D\u044B\u043C\u0438 \u043C\u043E\u0434\u0435\u043B\u044F\u043C\u0438 \u043D\u0438\u0436\u0435."_q));

	builder.addSkip();
	builder.addSubsectionTitle(Localized(
		u"Vosk Offline Models"_q,
		u"\u041E\u0444\u043B\u0430\u0439\u043D-\u043C\u043E\u0434\u0435\u043B\u0438 Vosk"_q));
	AddVoskInlineWidget(builder);

	builder.addSkip();
	builder.addSubsectionTitle(tr::lng_molten_ai_catalog());
	AddAiCatalogInlineWidget(builder);
}

void FillAiChatPage(SectionBuilder &builder) {
	const auto controller = builder.controller();

	RegisterSearchEntry({
		.title = LocalizedNow(u"AI Assistant"_q, u"\u0418\u0418-\u0430\u0441\u0441\u0438\u0441\u0442\u0435\u043D\u0442"_q),
		.subtitle = LocalizedNow(u"Provider, model, API key, system prompt, reasoning effort, temperature"_q, u"\u041F\u0440\u043E\u0432\u0430\u0439\u0434\u0435\u0440, \u043C\u043E\u0434\u0435\u043B\u044C, API-\u043A\u043B\u044E\u0447, \u0441\u0438\u0441\u0442\u0435\u043C\u043D\u044B\u0439 \u043F\u0440\u043E\u043C\u043F\u0442, \u0440\u0430\u0441\u0441\u0443\u0436\u0434\u0435\u043D\u0438\u044F, \u0442\u0435\u043C\u043F\u0435\u0440\u0430\u0442\u0443\u0440\u0430"_q),
		.keywords = u"ai chat assistant gemini openai anthropic deepseek ollama system prompt reasoning effort temperature"_q,
		.sectionId = ExdAiChatId(),
		.controlId = u"exd/ai_open"_q,
	});

	builder.add([=](const WidgetContext &ctx) {
		auto header = object_ptr<Ui::VerticalLayout>(ctx.container);
		const auto raw = header.data();
		const auto aiTitle = raw->add(
			object_ptr<Ui::FlatLabel>(
				raw,
				tr::lng_exd_ai_chat(),
				st::exdInstallName),
			st::exdAiHeaderTitlePadding,
			style::al_top);
		{
			const auto badge = Ui::NewBadge::CreateNewBadge(
				raw,
				tr::lng_exd_beta());
			aiTitle->geometryValue(
			) | rpl::on_next([=](QRect geometry) {
				badge->move(
					geometry.x() + geometry.width() + st::normalFont->spacew,
					geometry.y()
						+ (geometry.height() - badge->height()) / 2);
			}, badge->lifetime());
		}
		raw->add(
			object_ptr<Ui::FlatLabel>(
				raw,
				tr::lng_exd_ai_header_about(),
				st::exdAppIconAuthor),
			st::exdAiHeaderAboutPadding,
			style::al_top);
		return SectionBuilder::WidgetToAdd{ .widget = std::move(header) };
	});

	AddCardSection(builder, tr::lng_exd_ai_general(), [&] {
		builder.addButton({
			.id = u"exd/ai_open"_q,
			.title = tr::lng_exd_ai_open(),
			.icon = M3Icon(&st::exdMenuIconAi, kM3Purple),
			.onClick = [=] {
				if (controller) {
					Exd::ShowAiChat(controller);
				}
			},
			.keywords = { u"ai"_q, u"gemini"_q },
		});
		AddToggle(
			builder,
			u"ai_chat_main"_q,
			tr::lng_exd_ai_main_button(),
			{ u"ai"_q, u"main"_q, u"button"_q });
		AddChoice(
			builder,
			u"ai_chat_llm_provider"_q,
			tr::lng_exd_ai_service,
			{
				&tr::lng_exd_ai_provider_builtin,
				&tr::lng_exd_port_provider_openai,
				&tr::lng_exd_port_provider_anthropic,
				&tr::lng_exd_port_provider_openrouter,
				&tr::lng_exd_port_provider_groq,
				&tr::lng_exd_port_provider_deepseek,
				&tr::lng_exd_port_provider_ollama,
				&tr::lng_exd_port_provider_lmstudio,
				&tr::lng_exd_port_provider_custom,
				&tr::lng_exd_port_provider_gemini,
			},
			{ u"ai"_q, u"provider"_q, u"openai"_q, u"ollama"_q },
			nullptr,
			&st::exdIconWebsite,
			nullptr,
			kM3SkyBlue);
		const auto aiCustom = [] {
			return rpl::single(
				Exd::Int(u"ai_chat_llm_provider"_q)
			) | rpl::then(
				Config().intChanges(u"ai_chat_llm_provider"_q)
			) | rpl::map([](int value) { return value > 0; });
		};
		const auto addLlmField = [&](
				const QString &key,
				const Phrase *title,
				const style::icon &icon,
				const M3Pair &colors,
				const Phrase *placeholder,
				bool secret) {
			builder.addButton({
				.id = u"exd/"_q + key,
				.title = (*title)(),
				.icon = M3Icon(&icon, colors),
				.label = Config().stringChanges(
					key
				) | rpl::map([=](const QString &value) {
					return value.trimmed().isEmpty()
						? tr::lng_exd_guard_llm_model_default(tr::now)
						: secret
						? tr::lng_exd_premium_gemini_set(tr::now)
						: value.trimmed();
				}),
				.onClick = [=] {
					if (controller) {
						ShowStringBox(
							controller,
							key,
							(*title)(),
							(*placeholder)());
					}
				},
				.shown = aiCustom(),
			});
		};
		addLlmField(
			u"ai_chat_llm_key"_q,
			&tr::lng_exd_port_key,
			st::menuIcon2SV,
			kM3Amber,
			&tr::lng_exd_port_key_placeholder,
			true);
		addLlmField(
			u"ai_chat_llm_model"_q,
			&tr::lng_exd_port_model,
			st::menuIconCustomize,
			kM3Cyan,
			&tr::lng_exd_guard_llm_model_placeholder,
			false);
		addLlmField(
			u"ai_chat_llm_endpoint"_q,
			&tr::lng_exd_port_endpoint,
			st::menuIconLink,
			kM3RoyalBlue,
			&tr::lng_exd_port_endpoint_placeholder,
			false);
		builder.addButton({
			.id = u"exd/ai_key"_q,
			.title = tr::lng_exd_ai_key(),
			.icon = M3Icon(&st::menuIconLock, kM3Green),
			.label = Config().stringChanges(
				u"ai_chat_key"_q
			) | rpl::map([](const QString &key) {
				return key.trimmed().isEmpty()
					? tr::lng_exd_ai_key_missing(tr::now)
					: tr::lng_exd_ai_key_set(tr::now);
			}),
			.onClick = [=] {
				if (controller) {
					Exd::ShowKeyBox(controller);
				}
			},
			.shown = aiCustom() | rpl::map([](bool custom) { return !custom; }),
		});
		AddChoice(
			builder,
			u"ai_chat_model"_q,
			tr::lng_exd_ai_model,
			{
				&tr::lng_exd_ai_model_flash,
				&tr::lng_exd_ai_model_pro,
				&tr::lng_exd_ai_model_lite,
			},
			{},
			nullptr,
			nullptr,
			aiCustom() | rpl::map([](bool custom) { return !custom; }));
		AddChoice(
			builder,
			u"ai_chat_role"_q,
			tr::lng_exd_ai_role,
			{
				&tr::lng_exd_ai_role_assistant,
				&tr::lng_exd_ai_role_translator,
				&tr::lng_exd_ai_role_editor,
				&tr::lng_exd_ai_role_summary,
			});
		AddChoice(
			builder,
			u"ai_chat_history"_q,
			tr::lng_exd_ai_history,
			{
				&tr::lng_exd_ai_history_none,
				&tr::lng_exd_ai_history_10,
				&tr::lng_exd_ai_history_30,
				&tr::lng_exd_ai_history_all,
			});
	}, tr::lng_exd_ai_history_about());

	AddCardSection(
		builder,
		Localized(
			u"System Prompt & Reasoning"_q,
			u"\u0421\u0438\u0441\u0442\u0435\u043C\u043D\u044B\u0439 \u043F\u0440\u043E\u043C\u043F\u0442 \u0438 \u0440\u0430\u0441\u0441\u0443\u0436\u0434\u0435\u043D\u0438\u044F"_q),
		[&] {
			builder.addButton({
				.id = u"exd/ai_chat_system_prompt"_q,
				.title = Localized(
					u"Custom system prompt"_q,
					u"\u0421\u0432\u043E\u0439 \u0441\u0438\u0441\u0442\u0435\u043C\u043D\u044B\u0439 \u043F\u0440\u043E\u043C\u043F\u0442"_q),
				.st = &st::settingsButtonNoIcon,
				.label = Config().stringChanges(
					u"ai_chat_system_prompt"_q
				) | rpl::map([](const QString &value) {
					const auto trimmed = value.trimmed();
					if (trimmed.isEmpty()) {
						return tr::lng_exd_translate_none(tr::now);
					}
					return (trimmed.size() > 28)
						? (trimmed.left(28) + u"..."_q)
						: trimmed;
				}),
				.onClick = [=] {
					if (controller) {
						ShowStringBox(
							controller,
							u"ai_chat_system_prompt"_q,
							Localized(
								u"Custom system prompt"_q,
								u"\u0421\u0432\u043E\u0439 \u0441\u0438\u0441\u0442\u0435\u043C\u043D\u044B\u0439 \u043F\u0440\u043E\u043C\u043F\u0442"_q),
							Localized(
								u"You are a concise, helpful assistant..."_q,
								u"\u0422\u044B \u043A\u0440\u0430\u0442\u043A\u0438\u0439 \u0438 \u043F\u043E\u043B\u0435\u0437\u043D\u044B\u0439 \u0430\u0441\u0441\u0438\u0441\u0442\u0435\u043D\u0442..."_q));
					}
				},
				.keywords = { u"prompt"_q, u"system"_q, u"persona"_q },
			});
			AddLocalizedChoice(
				builder,
				u"ai_chat_reasoning_effort"_q,
				u"Reasoning effort"_q,
				u"\u0413\u043B\u0443\u0431\u0438\u043D\u0430 \u0440\u0430\u0441\u0441\u0443\u0436\u0434\u0435\u043D\u0438\u0439"_q,
				{
					{ u"Default / Off"_q, u"\u041F\u043E \u0443\u043C\u043E\u043B\u0447\u0430\u043D\u0438\u044E / \u0412\u044B\u043A\u043B."_q },
					{ u"Low"_q, u"\u041D\u0438\u0437\u043A\u0430\u044F"_q },
					{ u"Medium"_q, u"\u0421\u0440\u0435\u0434\u043D\u044F\u044F"_q },
					{ u"High"_q, u"\u0412\u044B\u0441\u043E\u043A\u0430\u044F"_q },
				},
				nullptr,
				std::nullopt,
				{ u"reasoning"_q, u"thinking"_q, u"effort"_q });
			AddToggle(
				builder,
				u"ai_chat_filter_reasoning"_q,
				Localized(
					u"Hide <think> reasoning blocks"_q,
					u"\u0421\u043A\u0440\u044B\u0432\u0430\u0442\u044C \u0431\u043B\u043E\u043A\u0438 <think> (\u0440\u0430\u0441\u0441\u0443\u0436\u0434\u0435\u043D\u0438\u044F)"_q),
				{ u"think"_q, u"reasoning"_q, u"filter"_q });
		});

	AddCardSection(builder, tr::lng_exd_ai_generation(), [&] {
		AddToggle(
			builder,
			u"ai_chat_streaming"_q,
			tr::lng_exd_ai_streaming(),
			{},
			tr::lng_exd_ai_streaming_about());
	});

	AddCardSection(builder, tr::lng_exd_ai_temperature(), [&] {
		auto values = std::vector<int>();
		for (auto i = 0; i <= 20; ++i) {
			values.push_back(i);
		}
		AddSlider(
			builder,
			u"ai_chat_temperature"_q,
			tr::lng_exd_ai_temperature,
			std::move(values),
			{ &tr::lng_exd_ai_temperature_min, &tr::lng_exd_ai_temperature_max },
			[](int value) {
				return QString::number(value / 10.0, 'f', 1);
			},
			false);
	});
	AddAbout(builder, rpl::combine(
		tr::lng_exd_ai_temperature_about(),
		tr::lng_exd_ai_about()
	) | rpl::map([](const QString &a, const QString &b) {
		return a + u"\n\n"_q + b;
	}));

	builder.addSkip();
	builder.addSubsectionTitle(tr::lng_molten_ai_catalog());
	AddAiCatalogInlineWidget(builder);
}

void FillTranslatePage(SectionBuilder &builder) {
	const auto controller = builder.controller();
	const auto settings = &Core::App().settings();

	RegisterSearchEntry({
		.title = LocalizedNow(u"Translator"_q, u"\u041F\u0435\u0440\u0435\u0432\u043E\u0434\u0447\u0438\u043A"_q),
		.subtitle = LocalizedNow(u"Provider, API keys, target language, translate in sheet"_q, u"\u041F\u0440\u043E\u0432\u0430\u0439\u0434\u0435\u0440, API-\u043A\u043B\u044E\u0447\u0438, \u044F\u0437\u044B\u043A, \u043F\u0435\u0440\u0435\u0432\u043E\u0434 \u0432 \u043F\u0430\u043D\u0435\u043B\u0438"_q),
		.keywords = u"translate deepl google yandex baidu llm sheet popup formality skip language"_q,
		.sectionId = ExdTranslateId(),
		.controlId = u"exd/translate_in_sheet"_q,
	});

	AddCardSection(builder, tr::lng_exd_translate_messages(), [&] {
		AddCoreToggle(
			builder,
			u"translate_button"_q,
			tr::lng_exd_translate_button(),
			[=] { return settings->translateButtonEnabled(); },
			[=](bool v) { settings->setTranslateButtonEnabled(v); });
		AddCoreToggle(
			builder,
			u"translate_chats"_q,
			tr::lng_exd_translate_chats(),
			[=] { return settings->translateChatEnabled(); },
			[=](bool v) { settings->setTranslateChatEnabled(v); });
		AddToggle(
			builder,
			u"translate_in_sheet"_q,
			Localized(
				u"Translate in bottom sheet"_q,
				u"\u041F\u0435\u0440\u0435\u0432\u043E\u0434 \u0432\u043E \u0432\u0441\u043F\u043B\u044B\u0432\u0430\u044E\u0449\u0435\u0439 \u043F\u0430\u043D\u0435\u043B\u0438"_q),
			{ u"translate"_q, u"sheet"_q, u"popup"_q },
			Localized(
				u"Show translated text in a popup sheet instead of replacing the message"_q,
				u"\u041F\u043E\u043A\u0430\u0437\u044B\u0432\u0430\u0442\u044C \u043F\u0435\u0440\u0435\u0432\u043E\u0434 \u0432 \u043E\u0442\u0434\u0435\u043B\u044C\u043D\u043E\u0439 \u043F\u0430\u043D\u0435\u043B\u0438 \u0432\u043C\u0435\u0441\u0442\u043E \u0437\u0430\u043C\u0435\u043D\u044B \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F"_q),
			true);
		AddChoice(
			builder,
			u"translate_provider"_q,
			tr::lng_exd_translate_provider,
			{
				&tr::lng_exd_provider_telegram,
				&tr::lng_exd_provider_google,
				&tr::lng_exd_provider_deepl,
				&tr::lng_exd_provider_yandex,
				&tr::lng_exd_provider_llm,
				&tr::lng_exd_provider_baidu,
				&tr::lng_exd_provider_microsoft,
			});
		builder.addButton({
			.id = u"exd/translate_target"_q,
			.title = tr::lng_exd_translate_target(),
			.st = &st::settingsButtonNoIcon,
			.label = settings->translateToValue(
			) | rpl::map([](LanguageId id) {
				return Exd::Bool(u"translate_follow_app"_q)
					? tr::lng_exd_translate_follow_app(tr::now)
					: Ui::LanguageName(id);
			}),
			.onClick = [=] {
				if (!controller) {
					return;
				}
				controller->show(Box([=](not_null<Ui::GenericBox*> box) {
					const auto &core = Core::App().settings();
					auto selected = std::vector<LanguageId>{ core.translateTo() };
					for (const auto &id : core.skipTranslationLanguages()) {
						if (id != selected.front()) {
							selected.push_back(id);
						}
					}
					Ui::ChooseLanguageBox(
						box,
						tr::lng_languages(),
						[=](const std::vector<LanguageId> &ids) {
							Config().setBool(u"translate_follow_app"_q, false);
							settings->setTranslateTo(ids.front());
							Core::App().saveSettingsDelayed();
						},
						selected,
						false,
						nullptr);
					const auto follow = Exd::Bool(u"translate_follow_app"_q);
					auto text = tr::lng_exd_translate_follow_app(tr::now);
					const auto button = box->verticalLayout()->insert(
						0,
						object_ptr<Ui::SettingsButton>(
							box->verticalLayout(),
							rpl::single(follow
								? Ui::Text::Bold(text)
								: TextWithEntities{ text }),
							st::settingsButtonNoIcon));
					button->setClickedCallback([=] {
						Config().setBool(u"translate_follow_app"_q, true);
						settings->setTranslateTo(LanguageId());
						Core::App().saveSettingsDelayed();
						box->closeBox();
					});
				}));
			},
		});
		builder.addButton({
			.id = u"exd/translate_skip"_q,
			.title = tr::lng_exd_translate_skip(),
			.st = &st::settingsButtonNoIcon,
			.label = settings->skipTranslationLanguagesValue(
			) | rpl::map([](const std::vector<LanguageId> &list) {
				auto names = QStringList();
				for (const auto &id : list) {
					names.push_back(Ui::LanguageName(id));
				}
				return names.join(u", "_q);
			}),
			.onClick = [=] {
				if (controller) {
					controller->show(Ui::EditSkipTranslationLanguages());
				}
			},
		});
	});
	AddTranslateProviderKeys(builder);
	AddAbout(builder, tr::lng_exd_translate_about());
	AddAbout(builder, tr::lng_exd_translate_fallback_about());
}

void FillMediaCameraPage(SectionBuilder &builder) {
	RegisterSearchEntry({
		.title = LocalizedNow(u"Media & Video"_q, u"\u041C\u0435\u0434\u0438\u0430 \u0438 \u0432\u0438\u0434\u0435\u043E"_q),
		.subtitle = LocalizedNow(u"HDR photos, seek step, decoder, bitrate, GIFs, voice enhancements, round size"_q, u"HDR-\u0444\u043E\u0442\u043E, \u043F\u0435\u0440\u0435\u043C\u043E\u0442\u043A\u0430, \u0434\u0435\u043A\u043E\u0434\u0435\u0440, \u0431\u0438\u0442\u0440\u0435\u0439\u0442, GIF, \u0443\u043B\u0443\u0447\u0448\u0435\u043D\u0438\u0435 \u0433\u043E\u043B\u043E\u0441\u0430, \u0440\u0430\u0437\u043C\u0435\u0440 \u043A\u0440\u0443\u0436\u043A\u043E\u0432"_q),
		.keywords = u"media camera video hdr seek decoder bitrate gif voice round pause minimize"_q,
		.sectionId = ExdMediaCameraId(),
		.controlId = u"exd/hdr_photos"_q,
	});

	AddCardSection(builder, tr::lng_exd_photos_videos(), [&] {
		AddToggle(builder, u"always_send_hd"_q, tr::lng_exd_send_hd());
		AddToggle(
			builder,
			u"hdr_photos"_q,
			Localized(
				u"HDR photos"_q,
				u"HDR-\u0444\u043E\u0442\u043E"_q),
			{ u"hdr"_q, u"photo"_q, u"image"_q },
			Localized(
				u"Preserve extended dynamic range when viewing supported photos"_q,
				u"\u0421\u043E\u0445\u0440\u0430\u043D\u044F\u0442\u044C \u0440\u0430\u0441\u0448\u0438\u0440\u0435\u043D\u043D\u044B\u0439 \u0434\u0438\u043D\u0430\u043C\u0438\u0447\u0435\u0441\u043A\u0438\u0439 \u0434\u0438\u0430\u043F\u0430\u0437\u043E\u043D \u043F\u0440\u0438 \u043F\u0440\u043E\u0441\u043C\u043E\u0442\u0440\u0435 HDR-\u0444\u043E\u0442\u043E"_q),
			true);
		AddToggle(
			builder,
			u"prefer_original_quality"_q,
			tr::lng_exd_original_quality());
		AddToggle(
			builder,
			u"enhanced_video_bitrate"_q,
			Localized(
				u"Enhanced video bitrate"_q,
				u"\u041F\u043E\u0432\u044B\u0448\u0435\u043D\u043D\u044B\u0439 \u0431\u0438\u0442\u0440\u0435\u0439\u0442 \u0432\u0438\u0434\u0435\u043E"_q),
			{ u"video"_q, u"bitrate"_q, u"quality"_q });
		AddToggle(
			builder,
			u"show_small_gif"_q,
			Localized(
				u"Compact GIF previews"_q,
				u"\u041A\u043E\u043C\u043F\u0430\u043A\u0442\u043D\u044B\u0435 \u043F\u0440\u0435\u0432\u044C\u044E GIF"_q),
			{ u"gif"_q, u"small"_q, u"compact"_q });
		AddValueChoice(
			builder,
			u"video_seek_step"_q,
			tr::lng_exd_seek_step,
			{ 5, 10, 15, 30 },
			[](int value) {
				return tr::lng_exd_seconds(tr::now, lt_count, value);
			});
		AddLocalizedChoice(
			builder,
			u"double_tap_seek_duration"_q,
			u"Double-click seek duration"_q,
			u"\u0428\u0430\u0433 \u043F\u0435\u0440\u0435\u043C\u043E\u0442\u043A\u0438 \u0434\u0432\u043E\u0439\u043D\u044B\u043C \u043A\u043B\u0438\u043A\u043E\u043C"_q,
			{
				{ u"5 s"_q, u"5 \u0441\u0435\u043A."_q },
				{ u"10 s"_q, u"10 \u0441\u0435\u043A."_q },
				{ u"15 s"_q, u"15 \u0441\u0435\u043A."_q },
				{ u"30 s"_q, u"30 \u0441\u0435\u043A."_q },
			},
			nullptr,
			std::nullopt,
			{ u"seek"_q, u"double"_q, u"tap"_q, u"video"_q });
		AddLocalizedChoice(
			builder,
			u"video_player_decoder"_q,
			u"Video player decoder"_q,
			u"\u0414\u0435\u043A\u043E\u0434\u0435\u0440 \u0432\u0438\u0434\u0435\u043E\u043F\u043B\u0435\u0435\u0440\u0430"_q,
			{
				{ u"Auto"_q, u"\u0410\u0432\u0442\u043E"_q },
				{ u"Hardware"_q, u"\u0410\u043F\u043F\u0430\u0440\u0430\u0442\u043D\u044B\u0439"_q },
				{ u"Software"_q, u"\u041F\u0440\u043E\u0433\u0440\u0430\u043C\u043C\u043D\u044B\u0439"_q },
			},
			nullptr,
			std::nullopt,
			{ u"decoder"_q, u"hardware"_q, u"software"_q, u"video"_q });
		AddLocalizedChoice(
			builder,
			u"exd_round_size"_q,
			u"Round video message size"_q,
			u"\u0420\u0430\u0437\u043C\u0435\u0440 \u0432\u0438\u0434\u0435\u043E\u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0439 (\u043A\u0440\u0443\u0436\u043A\u043E\u0432)"_q,
			{
				{ u"Default"_q, u"\u041F\u043E \u0443\u043C\u043E\u043B\u0447\u0430\u043D\u0438\u044E"_q },
				{ u"Compact"_q, u"\u041A\u043E\u043C\u043F\u0430\u043A\u0442\u043D\u044B\u0439"_q },
				{ u"Large"_q, u"\u041A\u0440\u0443\u043F\u043D\u044B\u0439"_q },
			},
			nullptr,
			std::nullopt,
			{ u"round"_q, u"video"_q, u"size"_q });
	});

	AddCardSection(
		builder,
		Localized(
			u"Voice & Audio"_q,
			u"\u0413\u043E\u043B\u043E\u0441 \u0438 \u0430\u0443\u0434\u0438\u043E"_q),
		[&] {
			AddToggle(
				builder,
				u"voice_enhancements"_q,
				Localized(
					u"Voice enhancements"_q,
					u"\u0423\u043B\u0443\u0447\u0448\u0435\u043D\u0438\u0435 \u0433\u043E\u043B\u043E\u0441\u0430"_q),
				{ u"voice"_q, u"noise"_q, u"enhance"_q },
				Localized(
					u"Apply noise suppression and clarity enhancement for voice notes"_q,
					u"\u041F\u0440\u0438\u043C\u0435\u043D\u044F\u0442\u044C \u0448\u0443\u043C\u043E\u043F\u043E\u0434\u0430\u0432\u043B\u0435\u043D\u0438\u0435 \u0438 \u0443\u043B\u0443\u0447\u0448\u0435\u043D\u0438\u0435 \u0447\u0435\u0442\u043A\u043E\u0441\u0442\u0438 \u0433\u043E\u043B\u043E\u0441\u043E\u0432\u044B\u0445"_q),
				true);
			AddToggle(
				builder,
				u"dont_auto_play_next_voice"_q,
				Localized(
					u"Don't auto-play next voice message"_q,
					u"\u041D\u0435 \u0432\u043E\u0441\u043F\u0440\u043E\u0438\u0437\u0432\u043E\u0434\u0438\u0442\u044C \u0441\u043B\u0435\u0434\u0443\u044E\u0449\u0435\u0435 \u0433\u043E\u043B\u043E\u0441\u043E\u0432\u043E\u0435"_q),
				{ u"voice"_q, u"autoplay"_q, u"next"_q });
			builder.addSectionButton({
				.title = tr::lng_molten_voice_title(),
				.targetSection = ExdVoiceChangerId(),
				.icon = M3Icon(&st::menuIconSoundOn, kM3Coral),
			});
			builder.addSectionButton({
				.title = Localized(
					u"Speech & STT Providers"_q,
					u"\u041F\u0440\u043E\u0432\u0430\u0439\u0434\u0435\u0440\u044B \u0440\u0430\u0441\u043F\u043E\u0437\u043D\u0430\u0432\u0430\u043D\u0438\u044F \u0440\u0435\u0447\u0438"_q),
				.targetSection = ExdAiHubId(),
				.icon = M3Icon(&st::exdMenuIconAi, kM3Cyan),
			});
		});

	AddCardSection(builder, tr::lng_exd_auto_pause(), [&] {
		AddSwitchGroup(
			builder,
			u"auto_pause"_q,
			tr::lng_exd_auto_pause,
			{
				{ u"pause_on_minimize_video"_q, &tr::lng_exd_pause_video },
				{ u"pause_on_minimize_voice"_q, &tr::lng_exd_pause_voice },
				{ u"pause_on_minimize_round"_q, &tr::lng_exd_pause_round },
			});
	}, tr::lng_exd_auto_pause_about());
}

void FillInlineMathPage(SectionBuilder &builder) {
	const auto controller = builder.controller();

	RegisterSearchEntry({
		.title = LocalizedNow(u"Inline Math & Converters"_q, u"\u0418\u043D\u043B\u0430\u0439\u043D-\u0432\u044B\u0447\u0438\u0441\u043B\u0435\u043D\u0438\u044F"_q),
		.subtitle = LocalizedNow(u"Calculator, units, currency, crypto, timezones, live examples"_q, u"\u041A\u0430\u043B\u044C\u043A\u0443\u043B\u044F\u0442\u043E\u0440, \u0435\u0434\u0438\u043D\u0438\u0446\u044B, \u0432\u0430\u043B\u044E\u0442\u044B, \u043A\u0440\u0438\u043F\u0442\u0430, \u0447\u0430\u0441\u043E\u0432\u044B\u0435 \u043F\u043E\u044F\u0441\u0430, \u043F\u0440\u0438\u043C\u0435\u0440\u044B"_q),
		.keywords = u"math calc formula units currency crypto timezone degrees grouping ghost preview"_q,
		.sectionId = ExdInlineMathId(),
		.controlId = u"exd/inline_math_enabled"_q,
	});

	if (!controller) {
		return;
	}
	builder.add([=](const WidgetContext &ctx) {
		auto wrap = object_ptr<Ui::VerticalLayout>(ctx.container);
		Exd::InlineMath::SetupSettingsInline(wrap.data(), controller);
		return SectionBuilder::WidgetToAdd{ .widget = std::move(wrap) };
	});
}

void FillVoiceChangerPage(SectionBuilder &builder) {
	const auto controller = builder.controller();

	RegisterSearchEntry({
		.title = LocalizedNow(u"Voice Changer"_q, u"\u0418\u0437\u043C\u0435\u043D\u0435\u043D\u0438\u0435 \u0433\u043E\u043B\u043E\u0441\u0430"_q),
		.subtitle = LocalizedNow(u"Presets, pitch, tempo, robot, echo, telephone"_q, u"\u041F\u0440\u0435\u0441\u0435\u0442\u044B, \u0442\u043E\u043D, \u0442\u0435\u043C\u043F, \u0440\u043E\u0431\u043E\u0442, \u044D\u0445\u043E, \u0442\u0435\u043B\u0435\u0444\u043E\u043D"_q),
		.keywords = u"voice changer pitch tempo robot echo telephone audio effect"_q,
		.sectionId = ExdVoiceChangerId(),
		.controlId = u"exd/voice_changer_inline"_q,
	});

	if (!controller) {
		return;
	}
	builder.add([=](const WidgetContext &ctx) {
		auto wrap = object_ptr<Ui::VerticalLayout>(ctx.container);
		Exd::VoiceChanger::SetupSettings(wrap.data(), controller);
		return SectionBuilder::WidgetToAdd{ .widget = std::move(wrap) };
	});
}

} // namespace Settings::ExdUi
