#include "exd/molten_custom_commands.h"

#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "lang/lang_keys.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QStandardPaths>

namespace Exd::MoltenCommands {
namespace {

const std::vector<CustomCommand> &PresetTemplates() {
	static const auto list = std::vector<CustomCommand>{
		{ u"."_q, u"id"_q, u"Show current chat and user ID"_q },
		{ u"."_q, u"tagall"_q, u"Mention chat members"_q },
		{ u"."_q, u"ping"_q, u"Check latency to Telegram DC"_q },
		{ u"."_q, u"shrug"_q, u"¯\\_(ツ)_/¯"_q },
		{ u"."_q, u"tableflip"_q, u"(╯°□°)╯︵ ┻━┻"_q },
		{ u"."_q, u"unflip"_q, u"┬─┬ノ( º _ ºノ)"_q },
		{ u"."_q, u"lenny"_q, u"( ͡° ͜ʖ ͡°)"_q },
		{ u"."_q, u"dis"_q, u"ಠ_ಠ"_q },
	};
	return list;
}

struct Store {
	bool loaded = false;
	std::vector<CustomCommand> commands;
};

[[nodiscard]] Store &State() {
	static auto instance = Store();
	return instance;
}

[[nodiscard]] QString StoragePath() {
	return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
		+ u"/molten_custom_commands.json"_q;
}

void Save();

void EnsureLoaded() {
	auto &state = State();
	if (state.loaded) {
		return;
	}
	state.loaded = true;
	state.commands.clear();

	auto file = QFile(StoragePath());
	if (!file.open(QIODevice::ReadOnly)) {
		state.commands = PresetTemplates();
		Save();
		return;
	}
	const auto doc = QJsonDocument::fromJson(file.readAll());
	if (!doc.isArray()) {
		return;
	}
	for (const auto &entry : doc.array()) {
		if (!entry.isObject()) {
			continue;
		}
		const auto obj = entry.toObject();
		auto prefix = obj.value(u"prefix"_q).toString().trimmed();
		const auto name = obj.value(u"name"_q).toString().trimmed();
		const auto desc = obj.value(u"description"_q).toString().trimmed();
		if (name.isEmpty()) {
			continue;
		}
		if (prefix.isEmpty()) {
			prefix = u"."_q;
		}
		state.commands.push_back({
			.prefix = prefix.left(1),
			.name = name,
			.description = desc,
		});
	}
}

void Save() {
	const auto &state = State();
	auto arr = QJsonArray();
	for (const auto &cmd : state.commands) {
		auto obj = QJsonObject();
		obj.insert(u"prefix"_q, cmd.prefix.isEmpty() ? u"."_q : cmd.prefix.left(1));
		obj.insert(u"name"_q, cmd.name);
		obj.insert(u"description"_q, cmd.description);
		arr.append(obj);
	}
	const auto path = StoragePath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	auto file = QFile(path);
	if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		file.write(QJsonDocument(arr).toJson(QJsonDocument::Compact));
	}
}

[[nodiscard]] bool IsRuLocale() {
	return Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
}

void ShowEditCommandBox(
		not_null<Window::SessionController*> controller,
		int editIndex,
		Fn<void()> onSaved) {
	EnsureLoaded();
	const auto existing = (editIndex >= 0
		&& editIndex < int(State().commands.size()))
		? std::make_optional(State().commands[editIndex])
		: std::nullopt;

	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(existing
			? (isRu ? u"\u0420\u0435\u0434\u0430\u043A\u0442\u0438\u0440\u043E\u0432\u0430\u0442\u044C \u043A\u043E\u043C\u0430\u043D\u0434\u0443"_q : u"Edit custom command"_q)
			: (isRu ? u"\u0414\u043E\u0431\u0430\u0432\u0438\u0442\u044C \u043A\u043E\u043C\u0430\u043D\u0434\u0443"_q : u"Add custom command"_q)));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		content->add(
			object_ptr<Ui::FlatLabel>(
				content,
				rpl::single(isRu
					? u"\u0417\u0430\u0434\u0430\u0439\u0442\u0435 \u043F\u0440\u0435\u0444\u0438\u043A\u0441, \u0438\u043C\u044F \u0438 \u043E\u043F\u0438\u0441\u0430\u043D\u0438\u0435 \u0434\u043B\u044F \u0430\u0432\u0442\u043E\u0434\u043E\u043F\u043E\u043B\u043D\u0435\u043D\u0438\u044F."_q
					: u"Configure prefix, trigger name, and optional description for autocomplete."_q),
				st::boxDividerLabel),
			style::margins(
				style::ConvertScale(18),
				style::ConvertScale(2),
				style::ConvertScale(18),
				style::ConvertScale(8)));

		const auto card = Exd::Md3::AddCard(content, 8);
		const auto fieldMargins = style::margins(
			style::ConvertScale(16),
			style::ConvertScale(4),
			style::ConvertScale(16),
			style::ConvertScale(8));
		const auto prefixField = card->add(
			object_ptr<Ui::InputField>(
				card,
				st::defaultInputField,
				rpl::single(isRu
					? u"\u041F\u0440\u0435\u0444\u0438\u043A\u0441 (., /, !, $, ?)"_q
					: u"Prefix (., /, !, $, ?)"_q),
				existing ? existing->prefix : u"."_q),
			fieldMargins);
		prefixField->setMaxLength(1);

		const auto nameField = card->add(
			object_ptr<Ui::InputField>(
				card,
				st::defaultInputField,
				rpl::single(isRu
					? u"\u0418\u043C\u044F \u043A\u043E\u043C\u0430\u043D\u0434\u044B (\u043D\u0430\u043F\u0440. id, tagall)"_q
					: u"Command name (e.g. id, tagall)"_q),
				existing ? existing->name : QString()),
			fieldMargins);

		const auto descField = card->add(
			object_ptr<Ui::InputField>(
				card,
				st::defaultInputField,
				rpl::single(isRu
					? u"\u041E\u043F\u0438\u0441\u0430\u043D\u0438\u0435 (\u043D\u0435\u043E\u0431\u044F\u0437\u0430\u0442\u0435\u043B\u044C\u043D\u043E)"_q
					: u"Description (optional)"_q),
				existing ? existing->description : QString()),
			fieldMargins);

		const auto submit = [=] {
			auto prefix = prefixField->getLastText().trimmed();
			auto name = nameField->getLastText().trimmed();
			const auto desc = descField->getLastText().trimmed();
			if (!name.isEmpty() && IsPrefix(name.left(1))) {
				if (prefix.isEmpty()) {
					prefix = name.left(1);
				}
				name.remove(0, 1);
				name = name.trimmed();
			}
			if (prefix.isEmpty()) {
				prefix = u"."_q;
			}
			if (name.isEmpty()) {
				nameField->showError();
				return;
			}
			const auto cmd = CustomCommand{
				.prefix = prefix.left(1),
				.name = name,
				.description = desc,
			};
			if (existing) {
				Update(editIndex, cmd);
			} else {
				Add(cmd);
			}
			box->closeBox();
			if (onSaved) {
				onSaved();
			}
		};

		Ui::AddSkip(content, style::ConvertScale(8));
		box->addButton(tr::lng_settings_save(), submit);
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
		box->setFocusCallback([=] { nameField->setFocusFast(); });
	}));
}

} // namespace

bool Enabled() {
	return Exd::Bool(u"custom_commands_enabled"_q);
}

QString RawPrefixes() {
	const auto raw = Exd::String(u"custom_command_prefixes"_q).trimmed();
	return raw.isEmpty() ? u".,!,$,?"_q : raw;
}

void SetPrefixes(const QString &rawPrefixes) {
	auto cleaned = QStringList();
	for (const auto &part : rawPrefixes.split(',', Qt::SkipEmptyParts)) {
		const auto trimmed = part.trimmed();
		if (!trimmed.isEmpty()) {
			const auto ch = trimmed.left(1);
			if (!cleaned.contains(ch)) {
				cleaned.push_back(ch);
			}
		}
	}
	Exd::Config::Instance().setString(
		u"custom_command_prefixes"_q,
		cleaned.isEmpty() ? u".,!,$,?"_q : cleaned.join(','));
}

QStringList Prefixes() {
	const auto raw = RawPrefixes();
	auto result = QStringList();
	for (const auto &part : raw.split(',', Qt::SkipEmptyParts)) {
		const auto trimmed = part.trimmed();
		if (!trimmed.isEmpty()) {
			const auto ch = trimmed.left(1);
			if (!result.contains(ch)) {
				result.push_back(ch);
			}
		}
	}
	if (result.isEmpty()) {
		result = { u"."_q, u"!"_q, u"$"_q, u"?"_q };
	}
	return result;
}

bool IsPrefix(const QString &ch) {
	if (ch.size() != 1) {
		return false;
	}
	return Prefixes().contains(ch);
}

std::vector<CustomCommand> List() {
	EnsureLoaded();
	return State().commands;
}

void Add(const CustomCommand &command) {
	EnsureLoaded();
	if (command.name.trimmed().isEmpty()) {
		return;
	}
	State().commands.push_back({
		.prefix = command.prefix.isEmpty() ? u"."_q : command.prefix.left(1),
		.name = command.name.trimmed(),
		.description = command.description.trimmed(),
	});
	Save();
}

void Update(int index, const CustomCommand &command) {
	EnsureLoaded();
	if (index < 0 || index >= int(State().commands.size())) {
		return;
	}
	if (command.name.trimmed().isEmpty()) {
		return;
	}
	State().commands[index] = {
		.prefix = command.prefix.isEmpty() ? u"."_q : command.prefix.left(1),
		.name = command.name.trimmed(),
		.description = command.description.trimmed(),
	};
	Save();
}

void Remove(int index) {
	EnsureLoaded();
	if (index < 0 || index >= int(State().commands.size())) {
		return;
	}
	State().commands.erase(State().commands.begin() + index);
	Save();
}

std::vector<CustomCommand> Match(
		const QString &prefix,
		const QString &filter) {
	EnsureLoaded();
	auto result = std::vector<CustomCommand>();
	const auto needle = filter.trimmed();
	for (const auto &cmd : State().commands) {
		const auto cmdPrefix = cmd.prefix.isEmpty() ? u"."_q : cmd.prefix;
		if (cmdPrefix != prefix) {
			continue;
		}
		if (needle.isEmpty()
			|| cmd.name.startsWith(needle, Qt::CaseInsensitive)
			|| cmd.description.contains(needle, Qt::CaseInsensitive)) {
			result.push_back(cmd);
		}
	}
	return result;
}

ParsedQuery ParseQuery(const QString &text, int cursorPosition) {
	if (!Enabled() || text.isEmpty() || cursorPosition <= 0) {
		return {};
	}
	const auto pos = std::min(cursorPosition, int(text.size()));
	auto start = pos;
	while (start > 0 && !text[start - 1].isSpace()) {
		--start;
	}
	if (start >= pos) {
		return {};
	}
	const auto token = text.mid(start, pos - start);
	if (token.isEmpty() || !IsPrefix(token.left(1))) {
		return {};
	}
	return {
		.query = token,
		.fromStart = (start == 0),
	};
}

void ShowSettingsBox(not_null<Window::SessionController*> controller) {
	EnsureLoaded();
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto isRu = IsRuLocale();
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"\u041F\u043E\u043B\u044C\u0437\u043E\u0432\u0430\u0442\u0435\u043B\u044C\u0441\u043A\u0438\u0435 \u043A\u043E\u043C\u0430\u043D\u0434\u044B"_q
			: u"Custom Autocomplete Commands"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto content = box->verticalLayout();
		content->add(
			object_ptr<Ui::FlatLabel>(
				content,
				rpl::single(isRu
					? u"\u0411\u044B\u0441\u0442\u0440\u044B\u0435 \u043F\u043E\u0434\u0441\u043A\u0430\u0437\u043A\u0438 \u043F\u043E \u043F\u0440\u0435\u0444\u0438\u043A\u0441\u0430\u043C \u0432 \u043F\u043E\u043B\u0435 \u0432\u0432\u043E\u0434\u0430 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0439."_q
					: u"Instant prefix-triggered suggestions in the message input field."_q),
				st::boxDividerLabel),
			style::margins(
				style::ConvertScale(18),
				style::ConvertScale(2),
				style::ConvertScale(18),
				style::ConvertScale(6)));

		Exd::Md3::AddSectionLabel(
			content,
			isRu
				? u"\u041F\u0440\u0435\u0444\u0438\u043A\u0441\u044B \u043A\u043E\u043C\u0430\u043D\u0434"_q
				: u"Command Prefixes"_q);
		const auto prefixCard = Exd::Md3::AddCard(content, 8);
		const auto prefixesField = prefixCard->add(
			object_ptr<Ui::InputField>(
				prefixCard,
				st::defaultInputField,
				rpl::single(isRu
					? u"\u041F\u0440\u0435\u0444\u0438\u043A\u0441\u044B \u0447\u0435\u0440\u0435\u0437 \u0437\u0430\u043F\u044F\u0442\u0443\u044E (.,!,$,?)"_q
					: u"Prefixes separated by commas (.,!,$,?)"_q),
				RawPrefixes()),
			style::margins(
				style::ConvertScale(16),
				style::ConvertScale(4),
				style::ConvertScale(16),
				style::ConvertScale(6)));
		prefixesField->setMaxLength(64);
		prefixesField->changes(
		) | rpl::on_next([=] {
			const auto text = prefixesField->getLastText().trimmed();
			if (!text.isEmpty()) {
				SetPrefixes(text);
			}
		}, prefixesField->lifetime());
		prefixCard->add(
			object_ptr<Ui::FlatLabel>(
				prefixCard,
				rpl::single(isRu
					? u"\u041E\u0434\u043D\u043E\u0441\u0438\u043C\u0432\u043E\u043B\u044C\u043D\u044B\u0435 \u043F\u0440\u0435\u0444\u0438\u043A\u0441\u044B \u0447\u0435\u0440\u0435\u0437 \u0437\u0430\u043F\u044F\u0442\u0443\u044E (\u043F\u043E \u0443\u043C\u043E\u043B\u0447\u0430\u043D\u0438\u044E: .,!,$,?)."_q
					: u"Single-character prefixes separated by commas (default: .,!,$,?)."_q),
				st::boxDividerLabel),
			style::margins(
				style::ConvertScale(16),
				style::ConvertScale(2),
				style::ConvertScale(16),
				style::ConvertScale(6)));

		Exd::Md3::AddSectionLabel(
			content,
			isRu
				? u"\u041A\u043E\u043C\u0430\u043D\u0434\u044B"_q
				: u"Commands"_q);

		const auto listCard = Exd::Md3::AddCard(content);
		const auto weakBox = base::make_weak(box.get());
		const auto weakList = QPointer<Ui::VerticalLayout>(listCard);
		const auto weakController = base::make_weak(controller);
		const auto rebuild = box->lifetime().make_state<Fn<void()>>();
		*rebuild = [=] {
			if (!weakBox || !weakList) {
				return;
			}
			weakList->clear();
			const auto commands = List();
			if (commands.empty()) {
				weakList->add(
					object_ptr<Ui::FlatLabel>(
						weakList,
						rpl::single(isRu
							? u"\u041A\u043E\u043C\u0430\u043D\u0434 \u043F\u043E\u043A\u0430 \u043D\u0435\u0442. \u0414\u043E\u0431\u0430\u0432\u044C\u0442\u0435 .id \u0438\u043B\u0438 .tagall \u0434\u043B\u044F \u0431\u044B\u0441\u0442\u0440\u043E\u0433\u043E \u0432\u0432\u043E\u0434\u0430."_q
							: u"No custom commands yet. Add commands like .id or .tagall for instant autocomplete."_q),
						st::boxDividerLabel),
					style::margins(
						style::ConvertScale(16),
						style::ConvertScale(8),
						style::ConvertScale(16),
						style::ConvertScale(8)));
			} else {
				const auto safeRebuild = crl::guard(weakBox, [=] {
					if (*rebuild) {
						(*rebuild)();
					}
				});
				for (auto i = 0; i != int(commands.size()); ++i) {
					const auto &cmd = commands[i];
					Exd::Md3::AddCardRow(
						weakList,
						cmd.fullCommand(),
						cmd.description.isEmpty()
							? (isRu ? u"\u041D\u0430\u0436\u043C\u0438\u0442\u0435 \u0434\u043B\u044F \u0438\u0437\u043C\u0435\u043D\u0435\u043D\u0438\u044F"_q : u"Click to edit or delete"_q)
							: cmd.description,
						[=] {
							const auto strongController = weakController.get();
							if (!strongController) {
								return;
							}
							strongController->show(Box([=](not_null<Ui::GenericBox*> actionBox) {
								actionBox->setWidth(Exd::Md3::BoxWidth());
								actionBox->setTitle(rpl::single(cmd.fullCommand()));
								actionBox->addTopButton(st::boxTitleClose, [=] { actionBox->closeBox(); });
								const auto actionContent = actionBox->verticalLayout();
								const auto infoCard = Exd::Md3::AddCard(actionContent, 8);
								infoCard->add(
									object_ptr<Ui::FlatLabel>(
										infoCard,
										rpl::single(cmd.description.isEmpty()
											? (isRu ? u"\u041E\u043F\u0438\u0441\u0430\u043D\u0438\u0435 \u043D\u0435 \u0437\u0430\u0434\u0430\u043D\u043E."_q : u"No description set."_q)
											: cmd.description),
										st::boxLabel),
									style::margins(
										style::ConvertScale(16),
										style::ConvertScale(6),
										style::ConvertScale(16),
										style::ConvertScale(6)));
								Ui::AddSkip(actionContent, style::ConvertScale(8));
								actionBox->addLeftButton(tr::lng_box_delete(), [=] {
									actionBox->closeBox();
									Remove(i);
									safeRebuild();
								}, st::attentionBoxButton);
								actionBox->addButton(
									rpl::single(isRu ? u"\u0418\u0437\u043C\u0435\u043D\u0438\u0442\u044C"_q : u"Edit"_q),
									[=] {
										actionBox->closeBox();
										if (const auto c = weakController.get()) {
											ShowEditCommandBox(c, i, safeRebuild);
										}
									});
								actionBox->addButton(tr::lng_cancel(), [=] {
									actionBox->closeBox();
								});
							}));
						});
				}
			}
			weakList->resizeToWidth(weakBox->width());
		};
		(*rebuild)();

		const auto safeRebuild = crl::guard(weakBox, [=] {
			if (*rebuild) {
				(*rebuild)();
			}
		});
		Ui::AddSkip(content, style::ConvertScale(8));
		box->addLeftButton(
			rpl::single(isRu ? u"\u0428\u0430\u0431\u043B\u043E\u043D\u044B"_q : u"Templates"_q),
			[=] {
				const auto strongController = weakController.get();
				if (!strongController) {
					return;
				}
				strongController->show(Box([=](not_null<Ui::GenericBox*> tmplBox) {
					tmplBox->setWidth(Exd::Md3::BoxWidth());
					tmplBox->setTitle(rpl::single(isRu
						? u"\u0428\u0430\u0431\u043B\u043E\u043D\u044B \u043A\u043E\u043C\u0430\u043D\u0434"_q
						: u"Command Templates"_q));
					tmplBox->addTopButton(st::boxTitleClose, [=] { tmplBox->closeBox(); });
					const auto tmplContent = tmplBox->verticalLayout();
					tmplContent->add(
						object_ptr<Ui::FlatLabel>(
							tmplContent,
							rpl::single(isRu
								? u"\u041D\u0430\u0436\u043C\u0438\u0442\u0435 \u043D\u0430 \u0448\u0430\u0431\u043B\u043E\u043D, \u0447\u0442\u043E\u0431\u044B \u0434\u043E\u0431\u0430\u0432\u0438\u0442\u044C \u0435\u0433\u043E \u0432 \u0441\u043F\u0438\u0441\u043E\u043A \u043A\u043E\u043C\u0430\u043D\u0434."_q
								: u"Click a template to add it to your custom commands."_q),
							st::boxDividerLabel),
						style::margins(
							style::ConvertScale(18),
							style::ConvertScale(2),
							style::ConvertScale(18),
							style::ConvertScale(8)));
					const auto tmplCard = Exd::Md3::AddCard(tmplContent);
					for (const auto &tmpl : PresetTemplates()) {
						Exd::Md3::AddCardRow(
							tmplCard,
							tmpl.fullCommand(),
							tmpl.description,
							[=] {
								Add(tmpl);
								tmplBox->closeBox();
								safeRebuild();
								if (const auto c = weakController.get()) {
									c->showToast((isRu
										? u"\u0414\u043E\u0431\u0430\u0432\u043B\u0435\u043D \u0448\u0430\u0431\u043B\u043E\u043D: "_q
										: u"Added template: "_q) + tmpl.fullCommand());
								}
							});
					}
					Ui::AddSkip(tmplContent, style::ConvertScale(8));
					tmplBox->addButton(tr::lng_close(), [=] { tmplBox->closeBox(); });
				}));
			});
		box->addButton(
			rpl::single(isRu ? u"\u0414\u043E\u0431\u0430\u0432\u0438\u0442\u044C"_q : u"Add command"_q),
			[=] {
				if (const auto c = weakController.get()) {
					ShowEditCommandBox(c, -1, safeRebuild);
				}
			});
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace Exd::MoltenCommands
