/*
This file is part of MoltenGram Desktop,
based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "exd/molten_chat_extras.h"

#include "apiwrap.h"
#include "api/api_common.h"
#include "base/unixtime.h"
#include "boxes/translate_box.h"
#include "core/application.h"
#include "data/data_changes.h"
#include "data/data_message_reaction_id.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_types.h"
#include "data/data_user.h"
#include "exd/exd_config.h"
#include "exd/exd_md3.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/history_item_helpers.h"
#include "history/view/history_view_element.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "styles/style_boxes.h"
#include "styles/style_chat.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "ui/effects/animations.h"
#include "ui/effects/reaction_fly_animation.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/power_saving.h"
#include "ui/rp_widget.h"
#include "ui/style/style_core.h"
#include "ui/text/text_entity.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_peer_menu.h"
#include "window/window_session_controller.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QRegularExpression>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QSaveFile>
#include <QtCore/QStandardPaths>
#include <QtCore/QTimer>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtGui/QMouseEvent>

#include <algorithm>
#include <list>
#include <map>
#include <tuple>

namespace Exd::ChatExtras {
namespace {

const auto kDoubleTapEnabledKey = u"molten_doubletap_enabled"_q;
const auto kDoubleTapIncomingKey = u"molten_doubletap_action"_q;
const auto kDoubleTapOutgoingKey = u"molten_doubletap_action_out"_q;
const auto kDoubleTapReactionKey = u"molten_doubletap_reaction"_q;
const auto kLegacyDoubleClickIncomingKey = u"double_click_incoming"_q;
const auto kLegacyDoubleClickOutgoingKey = u"double_click_outgoing"_q;
const auto kDeleteAnimationStyleKey = u"delete_animation_style"_q;
const auto kDeletedReplyQuoteKey = u"molten_deleted_reply_quote"_q;
const auto kReplyToDeletedAsQuoteKey = u"molten_reply_to_deleted_as_quote"_q;

constexpr auto kMaxRetainedQuotesMemory = size_t(3000);
constexpr auto kQuoteSaveDelayMs = crl::time(2000);
constexpr auto kMaxDeleteOverlays = 4;
constexpr auto kMaxDeleteBatchCount = 10;
constexpr auto kDeleteBatchWindowMs = crl::time(150);
constexpr auto kDeleteBurstWindowMs = crl::time(120);

[[nodiscard]] bool IsRuLocale() {
	return Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
}

[[nodiscard]] QString ReactionFromCodepoint(char32_t cp, char32_t vs = 0) {
	auto result = QString::fromUcs4(&cp, 1);
	if (vs != 0) {
		result.append(QString::fromUcs4(&vs, 1));
	}
	return result;
}

[[nodiscard]] QString DefaultThumbUpReaction() {
	static const auto value = ReactionFromCodepoint(0x1F44D);
	return value;
}

[[nodiscard]] const std::vector<QString> &PresetReactions() {
	static const auto list = std::vector<QString>{
		ReactionFromCodepoint(0x1F44D),
		ReactionFromCodepoint(0x2764, 0xFE0F),
		ReactionFromCodepoint(0x1F525),
		ReactionFromCodepoint(0x1F389),
		ReactionFromCodepoint(0x1F44F),
		ReactionFromCodepoint(0x1F602),
		ReactionFromCodepoint(0x26A1),
		ReactionFromCodepoint(0x1F970),
	};
	return list;
}

[[nodiscard]] uint64 ActiveAccountId() {
	if (!Core::IsAppLaunched() || Core::Quitting()) {
		return 0;
	}
	const auto &domain = Core::App().domain();
	if (!domain.started()) {
		return 0;
	}
	if (const auto session = domain.active().maybeSession()) {
		return session->userId().bare;
	}
	return 0;
}

[[nodiscard]] uint64 ResolveAccountId(uint64 explicitAccountId) {
	return explicitAccountId ? explicitAccountId : ActiveAccountId();
}

struct DeleteBurstState {
	crl::time lastBatchTime = 0;
	int lastBatchCount = 0;
	crl::time burstStart = 0;
	int burstCount = 0;
	int activeOverlays = 0;
};

[[nodiscard]] DeleteBurstState &BurstState() {
	static auto state = DeleteBurstState();
	return state;
}

class DeleteAnimationOverlay final : public Ui::RpWidget {
public:
	DeleteAnimationOverlay(
		not_null<QWidget*> parent,
		QPixmap snapshot,
		QRect geometry,
		int animStyle)
	: Ui::RpWidget(parent.get())
	, _snapshot(std::move(snapshot))
	, _style(animStyle)
	, _drift((animStyle == 2) ? style::ConvertScale(14) : 0) {
		++BurstState().activeOverlays;
		setAttribute(Qt::WA_TransparentForMouseEvents, true);
		setAttribute(Qt::WA_TranslucentBackground, true);
		setAttribute(Qt::WA_NoSystemBackground, true);
		setAttribute(Qt::WA_OpaquePaintEvent, false);
		setFocusPolicy(Qt::NoFocus);

		if (_style == 2 && _drift > 0) {
			setGeometry(geometry.adjusted(0, -_drift, 0, 0));
			_snapshotTop = _drift;
		} else {
			setGeometry(geometry);
		}
		show();
		raise();

		const auto duration = (_style == 2) ? crl::time(260) : crl::time(220);
		const auto weak = QPointer<DeleteAnimationOverlay>(this);
		_anim.start([weak] {
			if (!weak) {
				return;
			}
			weak->update();
			if (!weak->_anim.animating()) {
				weak->finish();
			}
		}, 0., 1., duration);

		QTimer::singleShot(int(duration) + 250, this, [weak] {
			if (weak) {
				weak->finish();
			}
		});
	}

	~DeleteAnimationOverlay() override {
		_anim.stop();
		auto &active = BurstState().activeOverlays;
		if (active > 0) {
			--active;
		}
	}

protected:
	void paintEvent(QPaintEvent *e) override {
		if (_snapshot.isNull() || _finishing) {
			return;
		}
		const auto t = std::clamp(_anim.value(1.), 0., 1.);
		const auto inv = 1.0 - t;
		auto p = QPainter(this);
		p.setRenderHint(QPainter::SmoothPixmapTransform, true);
		if (_style == 2) {
			// Dissolve: smooth fade with subtle upward drift.
			const auto eased = 1.0 - inv * inv;
			p.setOpacity(std::clamp(1.0 - eased, 0.0, 1.0));
			const auto dy = -double(_drift) * eased;
			p.drawPixmap(QPointF(0.0, double(_snapshotTop) + dy), _snapshot);
		} else {
			// MD3 Spring: expressive scale-down + fade.
			const auto eased = 1.0 - inv * inv * inv;
			const auto scale = 1.0 - 0.14 * eased;
			p.setOpacity(std::clamp(1.0 - (0.75 * t + 0.25 * t * t), 0.0, 1.0));
			const auto cx = width() / 2.0;
			const auto cy = height() / 2.0;
			p.translate(cx, cy);
			p.scale(scale, scale);
			p.translate(-cx, -cy);
			p.drawPixmap(QPointF(0.0, 0.0), _snapshot);
		}
	}

private:
	void finish() {
		if (_finishing) {
			return;
		}
		_finishing = true;
		_anim.stop();
		hide();
		deleteLater();
	}

	QPixmap _snapshot;
	int _style = 1;
	int _drift = 0;
	int _snapshotTop = 0;
	Ui::Animations::Simple _anim;
	bool _finishing = false;
};

struct QuoteKey {
	uint64 accountId = 0;
	FullMsgId fullId;

	friend bool operator<(const QuoteKey &a, const QuoteKey &b) noexcept {
		return std::tie(a.accountId, a.fullId)
			< std::tie(b.accountId, b.fullId);
	}
};

class QuoteStore final {
public:
	static QuoteStore &Instance() {
		static auto *store = new QuoteStore();
		return *store;
	}

	void retain(
			uint64 accountId,
			FullMsgId id,
			const QString &authorName,
			const QString &text,
			TimeId date) {
		const auto trimmedAuthor = authorName.trimmed();
		const auto trimmedText = text.trimmed();
		if (!id.msg || (trimmedAuthor.isEmpty() && trimmedText.isEmpty())) {
			return;
		}
		ensureLoaded();
		const auto key = QuoteKey{ ResolveAccountId(accountId), id };
		if (const auto it = _index.find(key); it != _index.end()) {
			auto entryIt = it->second;
			entryIt->lastUsed = ++_seq;
			if (entryIt != _lru.begin()) {
				_lru.splice(_lru.begin(), _lru, entryIt);
			}
			if (entryIt->quote.authorName == trimmedAuthor
				&& entryIt->quote.text == trimmedText
				&& entryIt->quote.date == date) {
				return;
			}
			entryIt->quote.authorName = trimmedAuthor;
			entryIt->quote.text = trimmedText;
			entryIt->quote.date = date;
			markDirty();
			return;
		}

		_lru.push_front(Entry{
			.key = key,
			.quote = RetainedQuote{
				.fullId = id,
				.authorName = trimmedAuthor,
				.text = trimmedText,
				.date = date,
			},
			.lastUsed = ++_seq,
		});
		_index.emplace(key, _lru.begin());
		evictIfNeeded();
		markDirty();
	}

	[[nodiscard]] std::optional<RetainedQuote> find(
			uint64 accountId,
			FullMsgId id) {
		if (!id.msg) {
			return std::nullopt;
		}
		ensureLoaded();
		const auto effective = ResolveAccountId(accountId);
		auto it = _index.find(QuoteKey{ effective, id });
		if (it == _index.end() && effective != 0) {
			// Backwards-compat read for pre-migration unpartitioned quotes.
			it = _index.find(QuoteKey{ 0, id });
		}
		if (it == _index.end()) {
			return std::nullopt;
		}
		auto entryIt = it->second;
		entryIt->lastUsed = ++_seq;
		if (entryIt != _lru.begin()) {
			_lru.splice(_lru.begin(), _lru, entryIt);
		}
		return entryIt->quote;
	}

	[[nodiscard]] std::optional<RetainedQuote> find(
			uint64 accountId,
			PeerId peerId,
			MsgId msgId) {
		return find(accountId, FullMsgId(peerId, msgId));
	}

	void clear(uint64 accountId) {
		ensureLoaded();
		auto removed = false;
		if (accountId == 0) {
			removed = !_lru.empty();
			_index.clear();
			_lru.clear();
		} else {
			for (auto it = _lru.begin(); it != _lru.end();) {
				if (it->key.accountId == accountId) {
					_index.erase(it->key);
					it = _lru.erase(it);
					removed = true;
				} else {
					++it;
				}
			}
		}
		if (removed) {
			_dirty = true;
			saveNow();
		}
	}

	[[nodiscard]] size_t count(uint64 accountId) {
		ensureLoaded();
		if (accountId == 0) {
			return _lru.size();
		}
		size_t total = 0;
		for (const auto &entry : _lru) {
			if (entry.key.accountId == accountId) {
				++total;
			}
		}
		return total;
	}

	void saveNow() {
		_saveTimer.cancel();
		if (!_dirty) {
			return;
		}
		saveToFile();
	}

private:
	struct Entry {
		QuoteKey key;
		RetainedQuote quote;
		uint64 lastUsed = 0;
	};

	QuoteStore() {
		_saveTimer.setCallback([this] { saveNow(); });
		qAddPostRoutine([] {
			if (QCoreApplication::instance()) {
				QuoteStore::Instance().saveNow();
			}
		});
	}

	void markDirty() {
		_dirty = true;
		if (QCoreApplication::instance() && !_saveTimer.isActive()) {
			_saveTimer.callOnce(kQuoteSaveDelayMs);
		}
	}

	void evictIfNeeded() {
		while (_lru.size() > kMaxRetainedQuotesMemory) {
			_index.erase(_lru.back().key);
			_lru.pop_back();
		}
	}

	void ensureLoaded() {
		if (_loaded) {
			return;
		}
		_loaded = true;
		loadFromFile();
	}

	void loadFromFile() {
		QFile file(storagePath());
		if (!file.open(QIODevice::ReadOnly)) {
			return;
		}
		const auto doc = QJsonDocument::fromJson(file.readAll());
		if (!doc.isArray()) {
			return;
		}
		struct LoadedItem {
			QuoteKey key;
			RetainedQuote quote;
			uint64 lastUsed = 0;
			size_t order = 0;
		};
		auto loaded = std::vector<LoadedItem>();
		const auto arr = doc.array();
		loaded.reserve(size_t(arr.size()));
		size_t idx = 0;
		for (const auto &item : arr) {
			if (!item.isObject()) {
				continue;
			}
			const auto obj = item.toObject();
			const auto accountId = obj.value(u"accountId"_q).toString().toULongLong();
			const auto peerId = PeerId(obj.value(u"peerId"_q).toString().toULongLong());
			const auto msgId = MsgId(obj.value(u"msgId"_q).toInteger());
			const auto author = obj.value(u"author"_q).toString();
			const auto text = obj.value(u"text"_q).toString();
			const auto date = TimeId(obj.value(u"date"_q).toInteger());
			const auto lastUsedVal = obj.value(u"lastUsed"_q).toInteger();
			const auto lastUsed = (lastUsedVal > 0) ? uint64(lastUsedVal) : uint64(0);
			if (msgId) {
				const auto id = FullMsgId(peerId, msgId);
				loaded.push_back(LoadedItem{
					.key = QuoteKey{ accountId, id },
					.quote = RetainedQuote{
						.fullId = id,
						.authorName = author,
						.text = text,
						.date = date,
					},
					.lastUsed = lastUsed,
					.order = idx++,
				});
			}
		}
		std::stable_sort(loaded.begin(), loaded.end(), [](const LoadedItem &a, const LoadedItem &b) {
			if (a.lastUsed != b.lastUsed) {
				return a.lastUsed > b.lastUsed;
			}
			return a.order < b.order;
		});
		for (auto &entry : loaded) {
			if (_lru.size() >= kMaxRetainedQuotesMemory) {
				break;
			}
			if (_index.find(entry.key) != _index.end()) {
				continue;
			}
			if (entry.lastUsed > _seq) {
				_seq = entry.lastUsed;
			}
			_lru.push_back(Entry{
				.key = entry.key,
				.quote = std::move(entry.quote),
				.lastUsed = entry.lastUsed,
			});
			_index.emplace(entry.key, std::prev(_lru.end()));
		}
	}

	void saveToFile() {
		if (!_dirty) {
			return;
		}
		QJsonArray arr;
		for (const auto &entry : _lru) {
			QJsonObject obj;
			if (entry.key.accountId != 0) {
				obj[u"accountId"_q] = QString::number(entry.key.accountId);
			}
			obj[u"peerId"_q] = QString::number(entry.key.fullId.peer.value);
			obj[u"msgId"_q] = static_cast<qint64>(entry.key.fullId.msg.bare);
			obj[u"author"_q] = entry.quote.authorName;
			obj[u"text"_q] = entry.quote.text;
			obj[u"date"_q] = static_cast<qint64>(entry.quote.date);
			obj[u"lastUsed"_q] = static_cast<qint64>(entry.lastUsed);
			arr.append(obj);
		}
		const auto path = storagePath();
		QDir().mkpath(QFileInfo(path).absolutePath());
		QSaveFile file(path);
		if (!file.open(QIODevice::WriteOnly)) {
			return;
		}
		const auto payload = QJsonDocument(arr).toJson(QJsonDocument::Compact);
		if (file.write(payload) != payload.size()) {
			file.cancelWriting();
			return;
		}
		if (file.commit()) {
			_dirty = false;
		}
	}

	[[nodiscard]] QString storagePath() const {
		return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
			+ u"/molten_retained_quotes.json"_q;
	}

	std::list<Entry> _lru;
	std::map<QuoteKey, std::list<Entry>::iterator> _index;
	uint64 _seq = 0;
	base::Timer _saveTimer;
	bool _loaded = false;
	bool _dirty = false;
};

[[nodiscard]] DoubleTapAction ReadCanonicalAction(
		const QString &canonicalKey,
		DoubleTapAction canonicalDefault,
		const QString &legacyKey) {
	const auto val = Config::Instance().valueOf(canonicalKey);
	auto action = canonicalDefault;
	if (!val.isUndefined() && !val.isNull()) {
		action = val.isString()
			? ActionFromId(val.toString())
			: ActionFromInt(val.toInt());
	}
	// Backwards compatibility: if canonical key is still at its default
	// and legacy double_click_{incoming,outgoing} was customized (!= 0),
	// honor the legacy setting across both main chats and threads/topics.
	if (action == canonicalDefault) {
		const auto legacyVal = Config::Instance().valueOf(legacyKey);
		if (!legacyVal.isUndefined() && !legacyVal.isNull()) {
			const auto legacyInt = legacyVal.toInt(0);
			if (legacyInt != 0) {
				return ActionFromLegacyInt(legacyInt);
			}
		}
	}
	return action;
}

} // namespace

bool DoubleTapEnabled() {
	const auto val = Config::Instance().valueOf(kDoubleTapEnabledKey);
	return val.isUndefined() ? true : val.toBool();
}

void SetDoubleTapEnabled(bool enabled) {
	Config::Instance().setBool(kDoubleTapEnabledKey, enabled);
}

DoubleTapAction IncomingAction() {
	return ReadCanonicalAction(
		kDoubleTapIncomingKey,
		DoubleTapAction::Reaction,
		kLegacyDoubleClickIncomingKey);
}

void SetIncomingAction(DoubleTapAction action) {
	Config::Instance().setValue(kDoubleTapIncomingKey, ActionId(action));
	Config::Instance().setInt(
		kLegacyDoubleClickIncomingKey,
		ActionToLegacyInt(action));
}

DoubleTapAction OutgoingAction() {
	return ReadCanonicalAction(
		kDoubleTapOutgoingKey,
		DoubleTapAction::Reply,
		kLegacyDoubleClickOutgoingKey);
}

void SetOutgoingAction(DoubleTapAction action) {
	Config::Instance().setValue(kDoubleTapOutgoingKey, ActionId(action));
	Config::Instance().setInt(
		kLegacyDoubleClickOutgoingKey,
		ActionToLegacyInt(action));
}

DoubleTapAction ResolveDoubleTapAction(bool outgoing) {
	if (!DoubleTapEnabled()) {
		return DoubleTapAction::None;
	}
	return outgoing ? OutgoingAction() : IncomingAction();
}

QString DefaultReactionEmoji() {
	const auto str = Config::Instance().stringValue(kDoubleTapReactionKey);
	return str.trimmed().isEmpty() ? DefaultThumbUpReaction() : str.trimmed();
}

void SetDefaultReactionEmoji(const QString &emoji) {
	Config::Instance().setString(kDoubleTapReactionKey, emoji.trimmed());
}

QString ActionName(DoubleTapAction action) {
	const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
	switch (action) {
	case DoubleTapAction::None: return isRu ? u"\u041E\u0442\u043A\u043B\u044E\u0447\u0435\u043D\u043E"_q : u"None"_q;
	case DoubleTapAction::Reaction: return isRu ? u"\u0411\u044B\u0441\u0442\u0440\u0430\u044F \u0440\u0435\u0430\u043A\u0446\u0438\u044F"_q : u"Quick Reaction"_q;
	case DoubleTapAction::Reply: return isRu ? u"\u041E\u0442\u0432\u0435\u0442\u0438\u0442\u044C"_q : u"Reply"_q;
	case DoubleTapAction::Translate: return isRu ? u"\u041F\u0435\u0440\u0435\u0432\u0435\u0441\u0442\u0438"_q : u"Translate"_q;
	case DoubleTapAction::Copy: return isRu ? u"\u041A\u043E\u043F\u0438\u0440\u043E\u0432\u0430\u0442\u044C \u0442\u0435\u043A\u0441\u0442"_q : u"Copy Text"_q;
	case DoubleTapAction::ForwardToSaved: return isRu ? u"\u0412 \u00AB\u0418\u0437\u0431\u0440\u0430\u043D\u043D\u043E\u0435\u00BB"_q : u"Forward to Saved Messages"_q;
	case DoubleTapAction::Edit: return isRu ? u"\u0418\u0437\u043C\u0435\u043D\u0438\u0442\u044C"_q : u"Edit"_q;
	case DoubleTapAction::Forward: return isRu ? u"\u041F\u0435\u0440\u0435\u0441\u043B\u0430\u0442\u044C"_q : u"Forward"_q;
	}
	return isRu ? u"\u041E\u0442\u043A\u043B\u044E\u0447\u0435\u043D\u043E"_q : u"None"_q;
}

QString ActionId(DoubleTapAction action) {
	switch (action) {
	case DoubleTapAction::None: return u"none"_q;
	case DoubleTapAction::Reaction: return u"reaction"_q;
	case DoubleTapAction::Reply: return u"reply"_q;
	case DoubleTapAction::Translate: return u"translate"_q;
	case DoubleTapAction::Copy: return u"copy"_q;
	case DoubleTapAction::ForwardToSaved: return u"forward"_q;
	case DoubleTapAction::Edit: return u"edit"_q;
	case DoubleTapAction::Forward: return u"forward_chat"_q;
	}
	return u"none"_q;
}

DoubleTapAction ActionFromId(const QString &id) {
	if (id == u"reaction"_q) return DoubleTapAction::Reaction;
	if (id == u"reply"_q) return DoubleTapAction::Reply;
	if (id == u"translate"_q) return DoubleTapAction::Translate;
	if (id == u"copy"_q) return DoubleTapAction::Copy;
	if (id == u"forward"_q || id == u"save"_q) return DoubleTapAction::ForwardToSaved;
	if (id == u"edit"_q) return DoubleTapAction::Edit;
	if (id == u"forward_chat"_q) return DoubleTapAction::Forward;
	return DoubleTapAction::None;
}

DoubleTapAction ActionFromInt(int val) {
	switch (val) {
	case 1: return DoubleTapAction::Reaction;
	case 2: return DoubleTapAction::Reply;
	case 3: return DoubleTapAction::Translate;
	case 4: return DoubleTapAction::Copy;
	case 5: return DoubleTapAction::ForwardToSaved;
	case 6: return DoubleTapAction::Edit;
	case 7: return DoubleTapAction::Forward;
	default: return DoubleTapAction::None;
	}
}

int ActionToInt(DoubleTapAction action) {
	return static_cast<int>(action);
}

DoubleTapAction ActionFromLegacyInt(int legacyVal) {
	// Legacy mapping (double_click_{incoming,outgoing}):
	// 0=Reply, 1=Reaction, 2=Edit, 3=Copy, 4=Forward, 5=None.
	switch (legacyVal) {
	case 0: return DoubleTapAction::Reply;
	case 1: return DoubleTapAction::Reaction;
	case 2: return DoubleTapAction::Edit;
	case 3: return DoubleTapAction::Copy;
	case 4: return DoubleTapAction::Forward;
	default: return DoubleTapAction::None;
	}
}

int ActionToLegacyInt(DoubleTapAction action) {
	switch (action) {
	case DoubleTapAction::Reply: return 0;
	case DoubleTapAction::Reaction: return 1;
	case DoubleTapAction::Edit: return 2;
	case DoubleTapAction::Copy: return 3;
	case DoubleTapAction::Forward:
	case DoubleTapAction::ForwardToSaved: return 4;
	case DoubleTapAction::Translate: return 0;
	case DoubleTapAction::None: return 5;
	}
	return 5;
}

const std::vector<DoubleTapAction> &AllActions() {
	static const auto list = std::vector<DoubleTapAction>{
		DoubleTapAction::Reaction,
		DoubleTapAction::Reply,
		DoubleTapAction::Edit,
		DoubleTapAction::Translate,
		DoubleTapAction::Copy,
		DoubleTapAction::Forward,
		DoubleTapAction::ForwardToSaved,
		DoubleTapAction::None,
	};
	return list;
}

bool HandleDoubleTap(
		not_null<Window::SessionController*> controller,
		not_null<HistoryItem*> item,
		HistoryView::Element *view) {
	return HandleDoubleTap(controller, item, view, DoubleTapCallbacks{});
}

bool HandleDoubleTap(
		not_null<Window::SessionController*> controller,
		not_null<HistoryItem*> item,
		HistoryView::Element *view,
		const DoubleTapCallbacks &callbacks) {
	const auto action = ResolveDoubleTapAction(item->out());
	return HandleDoubleTapAction(action, controller, item, view, callbacks);
}

bool HandleDoubleTapAction(
		DoubleTapAction action,
		not_null<Window::SessionController*> controller,
		not_null<HistoryItem*> item,
		HistoryView::Element *view) {
	return HandleDoubleTapAction(
		action,
		controller,
		item,
		view,
		DoubleTapCallbacks{});
}

bool HandleDoubleTapAction(
		DoubleTapAction action,
		not_null<Window::SessionController*> controller,
		not_null<HistoryItem*> item,
		HistoryView::Element *view,
		const DoubleTapCallbacks &callbacks) {
	if (!view) {
		view = item->mainView();
	}
	switch (action) {
	case DoubleTapAction::None:
		return false;

	case DoubleTapAction::Reaction: {
		if (!item->canReact()) {
			return false;
		}
		const auto emoji = DefaultReactionEmoji();
		auto reactionId = Data::ReactionId{
			emoji.isEmpty() ? DefaultThumbUpReaction() : emoji
		};
		if (emoji.startsWith(u"animated_"_q)) {
			auto ok = false;
			const auto docId = emoji.mid(9).toULongLong(&ok);
			if (ok && docId != 0) {
				reactionId = Data::ReactionId{ docId };
			} else {
				reactionId = Data::ReactionId{ DefaultThumbUpReaction() };
			}
		}
		if (view && !ranges::contains(item->chosenReactions(), reactionId)) {
			view->animateReaction(Ui::ReactionFlyAnimationArgs{ .id = reactionId });
		}
		item->toggleReaction(reactionId, HistoryReactionSource::Quick);
		return true;
	}

	case DoubleTapAction::Reply: {
		if (callbacks.reply) {
			callbacks.reply();
			return true;
		}
		if (view && view->delegate()) {
			view->delegate()->elementReplyTo(FullReplyTo{ .messageId = item->fullId() });
			return true;
		}
		return false;
	}

	case DoubleTapAction::Edit: {
		if (item->allowsEdit(base::unixtime::now())) {
			if (callbacks.edit) {
				callbacks.edit();
				return true;
			}
		} else if (callbacks.favoriteReaction) {
			callbacks.favoriteReaction();
			return true;
		}
		return false;
	}

	case DoubleTapAction::Translate: {
		const auto original = item->originalText();
		if (original.text.trimmed().isEmpty()) {
			const auto isRu = IsRuLocale();
			controller->showToast(isRu
				? u"\u041D\u0435\u0442 \u0442\u0435\u043A\u0441\u0442\u0430 \u0434\u043B\u044F \u043F\u0435\u0440\u0435\u0432\u043E\u0434\u0430."_q
				: u"No text to translate."_q);
			return false;
		}
		controller->show(Box(
			Ui::TranslateBox,
			item->history()->peer,
			item->fullId().msg,
			original,
			item->forbidsForward()));
		return true;
	}

	case DoubleTapAction::Copy: {
		if (callbacks.copy) {
			callbacks.copy();
			return true;
		}
		const auto text = item->originalText().text;
		const auto isRu = IsRuLocale();
		if (text.trimmed().isEmpty()) {
			controller->showToast(isRu
				? u"\u041D\u0435\u0442 \u0442\u0435\u043A\u0441\u0442\u0430 \u0434\u043B\u044F \u043A\u043E\u043F\u0438\u0440\u043E\u0432\u0430\u043D\u0438\u044F."_q
				: u"No text to copy."_q);
			return false;
		}
		if (const auto clipboard = QGuiApplication::clipboard()) {
			clipboard->setText(text);
		}
		controller->showToast(isRu
			? u"\u0422\u0435\u043A\u0441\u0442 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F \u0441\u043A\u043E\u043F\u0438\u0440\u043E\u0432\u0430\u043D."_q
			: u"Message text copied to clipboard."_q);
		return true;
	}

	case DoubleTapAction::Forward: {
		if (!item->allowsForward()) {
			const auto isRu = IsRuLocale();
			controller->showToast(isRu
				? u"\u041F\u0435\u0440\u0435\u0441\u044B\u043B\u043A\u0430 \u0437\u0430\u043F\u0440\u0435\u0449\u0435\u043D\u0430 \u0434\u043B\u044F \u044D\u0442\u043E\u0433\u043E \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F."_q
				: u"Forwarding is restricted for this message."_q);
			return false;
		}
		if (callbacks.forward) {
			callbacks.forward();
			return true;
		}
		Window::ShowForwardMessagesBox(
			controller,
			MessageIdsList{ item->fullId() });
		return true;
	}

	case DoubleTapAction::ForwardToSaved: {
		const auto isRu = IsRuLocale();
		if (!item->allowsForward()) {
			controller->showToast(isRu
				? u"\u041F\u0435\u0440\u0435\u0441\u044B\u043B\u043A\u0430 \u0437\u0430\u043F\u0440\u0435\u0449\u0435\u043D\u0430 \u0434\u043B\u044F \u044D\u0442\u043E\u0433\u043E \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F."_q
				: u"Forwarding is restricted for this message."_q);
			return false;
		}
		auto &session = item->history()->session();
		const auto savedHistory = session.data().history(session.user());
		session.api().forwardMessages(
			Data::ResolvedForwardDraft{
				.items = { item },
				.options = Data::ForwardOptions::PreserveInfo,
			},
			Api::SendAction(savedHistory));
		controller->showToast(isRu
			? u"\u0421\u043E\u0445\u0440\u0430\u043D\u0435\u043D\u043E \u0432 \u00AB\u0418\u0437\u0431\u0440\u0430\u043D\u043D\u043E\u0435\u00BB."_q
			: u"Saved to Saved Messages."_q);
		return true;
	}
	}
	return false;
}

int DeleteAnimationStyle() {
	const auto val = Config::Instance().valueOf(kDeleteAnimationStyleKey);
	if (val.isUndefined() || val.isNull()) {
		return 1;
	}
	return std::clamp(val.toInt(1), 0, 2);
}

void SetDeleteAnimationStyle(int style) {
	Config::Instance().setInt(
		kDeleteAnimationStyleKey,
		std::clamp(style, 0, 2));
}

void NoteDeleteBatch(int batchCount) {
	if (batchCount <= 0) {
		return;
	}
	auto &state = BurstState();
	state.lastBatchCount = batchCount;
	state.lastBatchTime = crl::now();
}

bool CanShowDeleteAnimation(int batchCount) {
	if (!QCoreApplication::instance() || Core::Quitting()) {
		return false;
	}
	if (DeleteAnimationStyle() == 0) {
		return false;
	}
	if (PowerSaving::On(PowerSaving::kAnimations)
		|| PowerSaving::On(PowerSaving::kChatEffects)) {
		return false;
	}
	if (batchCount > kMaxDeleteBatchCount) {
		return false;
	}
	const auto &state = BurstState();
	if (state.activeOverlays >= kMaxDeleteOverlays) {
		return false;
	}
	const auto now = crl::now();
	if (state.lastBatchTime > 0
		&& (now - state.lastBatchTime) <= kDeleteBatchWindowMs
		&& state.lastBatchCount > kMaxDeleteBatchCount) {
		return false;
	}
	if (state.burstStart > 0
		&& (now - state.burstStart) <= kDeleteBurstWindowMs
		&& state.burstCount >= kMaxDeleteBatchCount) {
		return false;
	}
	return true;
}

void ShowDeleteAnimation(
		QWidget *parent,
		QPixmap snapshot,
		QRect geometry,
		int batchCount) {
	if (!parent
		|| !parent->isVisible()
		|| snapshot.isNull()
		|| geometry.isEmpty()
		|| !CanShowDeleteAnimation(batchCount)) {
		return;
	}
	auto &state = BurstState();
	const auto now = crl::now();
	if (state.burstStart == 0 || (now - state.burstStart) > kDeleteBurstWindowMs) {
		state.burstStart = now;
		state.burstCount = 0;
	}
	++state.burstCount;
	if (state.burstCount > kMaxDeleteBatchCount) {
		return;
	}
	const auto style = DeleteAnimationStyle();
	// Owned by parent and self-deletes via deleteLater() when animation completes.
	new DeleteAnimationOverlay(parent, std::move(snapshot), geometry, style);
}

bool DeletedReplyQuoteEnabled() {
	const auto val = Config::Instance().valueOf(kDeletedReplyQuoteKey);
	return val.isUndefined() ? true : val.toBool();
}

void SetDeletedReplyQuoteEnabled(bool enabled) {
	Config::Instance().setBool(kDeletedReplyQuoteKey, enabled);
}

bool ReplyToDeletedAsQuoteEnabled() {
	const auto val = Config::Instance().valueOf(kReplyToDeletedAsQuoteKey);
	return val.isUndefined() ? true : val.toBool();
}

void SetReplyToDeletedAsQuoteEnabled(bool enabled) {
	Config::Instance().setBool(kReplyToDeletedAsQuoteKey, enabled);
}

void RetainMessage(not_null<const HistoryItem*> item) {
	if (!DeletedReplyQuoteEnabled()) {
		return;
	}
	const auto fullId = item->fullId();
	const auto accountId = item->history()->session().userId().bare;
	const auto author = item->author();
	const auto authorName = author
		? author->name()
		: (item->originalHiddenSenderInfo()
			? item->originalHiddenSenderInfo()->name
			: QString());
	const auto text = item->originalText().text;
	QuoteStore::Instance().retain(accountId, fullId, authorName, text, item->date());
}

void RetainReply(not_null<const HistoryItem*> replyingItem) {
	if (!DeletedReplyQuoteEnabled()) {
		return;
	}
	const auto reply = replyingItem->Get<HistoryMessageReply>();
	if (!reply) {
		return;
	}
	if (const auto original = reply->resolvedMessage.get()) {
		RetainMessage(original);
		return;
	}
	const auto &fields = reply->fields();
	if (fields.messageId) {
		const auto peerId = fields.externalPeerId
			? fields.externalPeerId
			: replyingItem->history()->peer->id;
		const auto accountId = replyingItem->history()->session().userId().bare;
		if (const auto orig = replyingItem->history()->owner().message(peerId, fields.messageId)) {
			RetainMessage(orig);
		} else if (!fields.displayQuote().text.isEmpty()) {
			RetainQuote(
				peerId,
				fields.messageId,
				fields.externalSenderName,
				fields.displayQuote().text,
				0,
				accountId);
		}
	}
}

void RetainQuote(
		FullMsgId id,
		const QString &authorName,
		const QString &text,
		TimeId date,
		uint64 accountId) {
	QuoteStore::Instance().retain(accountId, id, authorName, text, date);
}

void RetainQuote(
		PeerId peerId,
		MsgId msgId,
		const QString &authorName,
		const QString &text,
		TimeId date,
		uint64 accountId) {
	QuoteStore::Instance().retain(
		accountId,
		FullMsgId(peerId, msgId),
		authorName,
		text,
		date);
}

std::optional<RetainedQuote> FindRetainedQuote(FullMsgId id, uint64 accountId) {
	return QuoteStore::Instance().find(accountId, id);
}

std::optional<RetainedQuote> FindRetainedQuote(
		PeerId peerId,
		MsgId msgId,
		uint64 accountId) {
	return QuoteStore::Instance().find(accountId, peerId, msgId);
}

bool HasRetainedQuote(PeerId peerId, MsgId msgId, uint64 accountId) {
	return FindRetainedQuote(peerId, msgId, accountId).has_value();
}

QString FormatPreservedSnippet(const RetainedQuote &quote, int maxLen) {
	auto result = QString();
	if (!quote.authorName.isEmpty()) {
		result += quote.authorName;
	}
	if (!quote.text.isEmpty()) {
		if (!result.isEmpty()) {
			result += u": "_q;
		}
		result += quote.text;
	}
	if (result.size() > maxLen) {
		result = result.left(std::max(0, maxLen - 3)) + u"..."_q;
	}
	return result;
}

QString PreservedQuoteForDisplay(
		PeerId peerId,
		MsgId msgId,
		const QString &fallback,
		uint64 accountId) {
	if (!DeletedReplyQuoteEnabled()) {
		return fallback;
	}
	if (const auto quote = FindRetainedQuote(peerId, msgId, accountId)) {
		const auto formatted = FormatPreservedSnippet(*quote);
		if (!formatted.isEmpty()) {
			return u"["_q + tr::lng_deleted_message(tr::now) + u"] "_q + formatted;
		}
	}
	return fallback;
}

QString PreservedAuthorForDisplay(
		PeerId peerId,
		MsgId msgId,
		const QString &fallback,
		uint64 accountId) {
	if (!DeletedReplyQuoteEnabled()) {
		return fallback;
	}
	if (const auto quote = FindRetainedQuote(peerId, msgId, accountId)) {
		if (!quote->authorName.isEmpty()) {
			return quote->authorName;
		}
	}
	return fallback;
}

bool ResolveDeletedReplyState(
		PeerId peerId,
		MsgId msgId,
		QString &stateTextOut,
		uint64 accountId) {
	if (!DeletedReplyQuoteEnabled()) {
		return false;
	}
	const auto quote = FindRetainedQuote(peerId, msgId, accountId);
	if (!quote || quote->empty()) {
		return false;
	}
	const auto snippet = FormatPreservedSnippet(*quote, 100);
	if (snippet.isEmpty()) {
		return false;
	}
	stateTextOut = u"["_q + tr::lng_deleted_message(tr::now) + u"] "_q + snippet;
	return true;
}

bool ShouldRewriteReplyToQuote(not_null<const HistoryItem*> targetItem) {
	if (!ReplyToDeletedAsQuoteEnabled()) {
		return false;
	}
	return targetItem->isEmpty();
}

TextWithEntities BuildQuotePrefix(const RetainedQuote &quote) {
	auto result = TextWithEntities();
	const auto author = quote.authorName.isEmpty()
		? tr::lng_deleted_message(tr::now)
		: quote.authorName;
	const auto header = author + u"\n"_q;
	const auto body = quote.text;
	const auto totalQuote = header + body;

	result.text = totalQuote + u"\n\n"_q;
	result.entities.push_back({
		EntityType::Blockquote,
		0,
		int(totalQuote.size()),
	});
	result.entities.push_back({
		EntityType::Bold,
		0,
		int(author.size()),
	});
	return result;
}

TextWithEntities RewriteReplyToQuote(
		const RetainedQuote &quote,
		const TextWithEntities &replyText) {
	auto prefix = BuildQuotePrefix(quote);
	const auto shift = prefix.text.size();
	auto combined = prefix;
	combined.text += replyText.text;
	for (const auto &ent : replyText.entities) {
		combined.entities.push_back(EntityInText(
			ent.type(),
			ent.offset() + shift,
			ent.length(),
			ent.data()));
	}
	return combined;
}

void ClearRetainedQuotes(uint64 accountId) {
	QuoteStore::Instance().clear(accountId);
}

size_t RetainedQuotesCount(uint64 accountId) {
	return QuoteStore::Instance().count(accountId);
}

namespace {

void ShowDoubleTapActionPickerBox(
		not_null<Window::SessionController*> controller,
		const QString &title,
		DoubleTapAction current,
		Fn<void(DoubleTapAction)> onPicked) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(title));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto container = box->verticalLayout();
		const auto card = Exd::Md3::AddCard(container, 8);
		const auto group = std::make_shared<Ui::RadiobuttonGroup>(
			ActionToInt(current));
		for (const auto action : AllActions()) {
			const auto btn = card->add(
				object_ptr<Ui::Radiobutton>(
					card,
					group,
					ActionToInt(action),
					ActionName(action)),
				style::margins(
					style::ConvertScale(16),
					style::ConvertScale(6),
					style::ConvertScale(16),
					style::ConvertScale(6)));
			btn->setCheckAlignment(style::al_topleft);
		}
		const auto weakBox = base::make_weak(box.get());
		group->setChangedCallback([=](int val) {
			if (onPicked) {
				onPicked(ActionFromInt(val));
			}
			if (const auto b = weakBox.get()) {
				b->closeBox();
			}
		});

		Ui::AddSkip(container, style::ConvertScale(8));
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace

void AddDoubleTapSettings(
		not_null<Ui::VerticalLayout*> container,
		not_null<Window::SessionController*> controller) {
	const auto isRu = IsRuLocale();
	Exd::Md3::AddSectionLabel(
		container,
		isRu
			? u"\u0414\u0432\u043E\u0439\u043D\u043E\u0435 \u043D\u0430\u0436\u0430\u0442\u0438\u0435 \u043D\u0430 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F"_q
			: u"Double-Tap Message Actions"_q);

	const auto masterCard = Exd::Md3::AddCard(container);
	const auto enableToggle = Exd::Md3::AddCardToggle(
		masterCard,
		isRu
			? u"\u0412\u043A\u043B\u044E\u0447\u0438\u0442\u044C \u0434\u0435\u0439\u0441\u0442\u0432\u0438\u044F \u043F\u043E \u0434\u0432\u043E\u0439\u043D\u043E\u043C\u0443 \u043A\u043B\u0438\u043A\u0443"_q
			: u"Enable Double-Tap Actions on Messages"_q,
		DoubleTapEnabled(),
		[](bool checked) { SetDoubleTapEnabled(checked); });
	Ui::AddSkip(container, style::ConvertScale(4));
	Ui::AddDividerText(
		container,
		rpl::single(isRu
			? u"\u0411\u044B\u0441\u0442\u0440\u044B\u0435 \u0440\u0435\u0430\u043A\u0446\u0438\u0438, \u043E\u0442\u0432\u0435\u0442, \u043F\u0435\u0440\u0435\u0432\u043E\u0434 \u0438\u043B\u0438 \u043A\u043E\u043F\u0438\u0440\u043E\u0432\u0430\u043D\u0438\u0435 \u043F\u043E \u0434\u0432\u043E\u0439\u043D\u043E\u043C\u0443 \u043A\u043B\u0438\u043A\u0443."_q
			: u"Quickly trigger reactions, replies, translation, or copying with a double-tap on messages."_q));

	const auto optionsWrap = container->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			container,
			object_ptr<Ui::VerticalLayout>(container)));
	const auto options = optionsWrap->entity();

	Exd::Md3::AddSectionLabel(
		options,
		isRu
			? u"\u0414\u0435\u0439\u0441\u0442\u0432\u0438\u044F"_q
			: u"Actions"_q);
	const auto actionsWrap = options->add(
		object_ptr<Ui::VerticalLayout>(options));
	const auto weakOptions = QPointer<Ui::VerticalLayout>(options);
	const auto weakActions = QPointer<Ui::VerticalLayout>(actionsWrap);
	const auto weakController = base::make_weak(controller);
	const auto rebuildActions = options->lifetime().make_state<Fn<void()>>();
	*rebuildActions = [=] {
		if (!weakActions) {
			return;
		}
		weakActions->clear();
		const auto actionsCard = Exd::Md3::AddCard(weakActions);
		const auto incomingTitle = isRu
			? u"\u0412\u0445\u043E\u0434\u044F\u0449\u0438\u0435 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F"_q
			: u"Incoming Messages"_q;
		const auto outgoingTitle = isRu
			? u"\u0418\u0441\u0445\u043E\u0434\u044F\u0449\u0438\u0435 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F"_q
			: u"Outgoing Messages"_q;
		Exd::Md3::AddCardRow(
			actionsCard,
			incomingTitle,
			ActionName(IncomingAction()),
			[=] {
				if (const auto c = weakController.get()) {
					ShowDoubleTapActionPickerBox(
						c,
						incomingTitle,
						IncomingAction(),
						[=](DoubleTapAction picked) {
							SetIncomingAction(picked);
							if (weakActions && *rebuildActions) {
								(*rebuildActions)();
							}
						});
				}
			});
		Exd::Md3::AddCardRow(
			actionsCard,
			outgoingTitle,
			ActionName(OutgoingAction()),
			[=] {
				if (const auto c = weakController.get()) {
					ShowDoubleTapActionPickerBox(
						c,
						outgoingTitle,
						OutgoingAction(),
						[=](DoubleTapAction picked) {
							SetOutgoingAction(picked);
							if (weakActions && *rebuildActions) {
								(*rebuildActions)();
							}
						});
				}
			});
		if (weakOptions && weakOptions->width() > 0) {
			weakActions->resizeToWidth(weakOptions->width());
		}
	};
	(*rebuildActions)();

	Exd::Md3::AddSectionLabel(
		options,
		isRu
			? u"\u0411\u044B\u0441\u0442\u0440\u0430\u044F \u0440\u0435\u0430\u043A\u0446\u0438\u044F"_q
			: u"Quick Reaction Preset"_q);
	const auto reactionCard = Exd::Md3::AddCard(options, 10);
	reactionCard->add(
		object_ptr<Ui::FlatLabel>(
			reactionCard,
			rpl::single(isRu
				? u"\u0412\u044B\u0431\u0435\u0440\u0438\u0442\u0435 \u0440\u0435\u0430\u043A\u0446\u0438\u044E \u0438\u043B\u0438 \u0432\u0432\u0435\u0434\u0438\u0442\u0435 \u0441\u0432\u043E\u044E:"_q
				: u"Select a reaction preset or enter a custom reaction:"_q),
			st::boxDividerLabel),
		style::margins(
			style::ConvertScale(16),
			style::ConvertScale(2),
			style::ConvertScale(16),
			style::ConvertScale(6)));

	const auto emojis = PresetReactions();
	const auto emojiChips = reactionCard->add(
		object_ptr<Ui::RpWidget>(reactionCard),
		style::margins(
			style::ConvertScale(16),
			style::ConvertScale(2),
			style::ConvertScale(16),
			style::ConvertScale(6)));
	const auto chipSize = style::ConvertScale(40);
	const auto chipGap = style::ConvertScale(8);
	const auto chipsHeight = chipSize + style::ConvertScale(8);
	emojiChips->resize(Exd::Md3::BoxWidth() - style::ConvertScale(56), chipsHeight);
	emojiChips->setMinimumHeight(chipsHeight);
	emojiChips->setMaximumHeight(chipsHeight);
	emojiChips->setCursor(style::cur_pointer);
	emojiChips->setMouseTracking(true);

	const auto hoveredIdx = emojiChips->lifetime().make_state<int>(-1);

	const auto reactionField = reactionCard->add(
		object_ptr<Ui::InputField>(
			reactionCard,
			st::defaultInputField,
			rpl::single(isRu
				? u"\u0421\u0432\u043E\u044F \u0440\u0435\u0430\u043A\u0446\u0438\u044F"_q
				: u"Custom reaction"_q),
			DefaultReactionEmoji()),
		style::margins(
			style::ConvertScale(16),
			style::ConvertScale(2),
			style::ConvertScale(16),
			style::ConvertScale(6)));

	emojiChips->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(emojiChips);
		PainterHighQualityEnabler hq(p);
		const auto current = DefaultReactionEmoji();
		const auto md3On = Exd::Md3::Enabled();
		const auto tokens = Exd::Md3::CurrentSurfaceTokens();
		const auto radius = chipSize / 2.0;
		const auto stride = chipSize + chipGap;
		for (size_t i = 0; i < emojis.size(); ++i) {
			const auto x = int(i) * stride;
			if (x + chipSize > emojiChips->width()) {
				break;
			}
			const auto r = QRect(x, style::ConvertScale(4), chipSize, chipSize);
			const bool isSelected = (emojis[i] == current);
			const bool isHovered = (*hoveredIdx == int(i));
			QColor bg;
			if (md3On) {
				bg = isSelected
					? tokens.primaryContainer
					: (isHovered ? tokens.surfaceContainerHighest : tokens.surfaceContainerHigh);
				p.setBrush(bg);
				p.setPen(isSelected
					? QPen(tokens.primary, style::ConvertScaleExact(1.8))
					: Qt::NoPen);
			} else {
				bg = isSelected
					? st::windowBgActive->c
					: (isHovered ? st::windowBgOver->c : st::windowBg->c);
				p.setBrush(bg);
				p.setPen(isSelected ? Qt::NoPen : QPen(st::boxDividerBg->c, 1.0));
			}
			p.drawRoundedRect(QRectF(r), radius, radius);
			p.setFont(st::semiboldFont);
			p.setPen(md3On
				? (isSelected ? tokens.onPrimaryContainer : tokens.onSurface)
				: (isSelected ? st::windowFgActive->c : st::windowFg->c));
			p.drawText(r, Qt::AlignCenter, emojis[i]);
		}
	}, emojiChips->lifetime());

	emojiChips->events() | rpl::on_next([=](not_null<QEvent*> e) {
		const auto stride = chipSize + chipGap;
		if (e->type() == QEvent::Leave) {
			if (*hoveredIdx != -1) {
				*hoveredIdx = -1;
				emojiChips->update();
			}
			return;
		}
		if (e->type() == QEvent::MouseMove) {
			const auto me = static_cast<QMouseEvent*>(e.get());
			const auto mx = int(me->pos().x());
			const auto idx = (mx >= 0) ? (mx / stride) : -1;
			const auto localX = (idx >= 0) ? (mx - idx * stride) : -1;
			const auto hit = (idx >= 0 && size_t(idx) < emojis.size() && localX <= chipSize)
				? idx
				: -1;
			if (*hoveredIdx != hit) {
				*hoveredIdx = hit;
				emojiChips->update();
			}
			return;
		}
		if (e->type() != QEvent::MouseButtonRelease) {
			return;
		}
		const auto me = static_cast<QMouseEvent*>(e.get());
		const auto mx = int(me->pos().x());
		const auto idx = (mx >= 0) ? (mx / stride) : -1;
		const auto localX = (idx >= 0) ? (mx - idx * stride) : -1;
		if (idx >= 0 && size_t(idx) < emojis.size() && localX <= chipSize) {
			SetDefaultReactionEmoji(emojis[idx]);
			reactionField->setText(emojis[idx]);
			emojiChips->update();
			if (const auto c = weakController.get()) {
				c->showToast((isRu
					? u"\u0412\u044B\u0431\u0440\u0430\u043D\u0430 \u0440\u0435\u0430\u043A\u0446\u0438\u044F: "_q
					: u"Selected quick reaction: "_q) + emojis[idx]);
			}
		}
	}, emojiChips->lifetime());

	reactionField->changes(
	) | rpl::on_next([=] {
		const auto text = reactionField->getLastText().trimmed();
		if (!text.isEmpty()) {
			SetDefaultReactionEmoji(text);
			emojiChips->update();
		}
	}, reactionField->lifetime());

	optionsWrap->toggle(DoubleTapEnabled(), anim::type::instant);
	enableToggle->toggledChanges(
	) | rpl::on_next([=](bool checked) {
		optionsWrap->toggle(checked, anim::type::normal);
	}, enableToggle->lifetime());
}

void AddDeletedReplyQuoteSettings(
		not_null<Ui::VerticalLayout*> container,
		not_null<Window::SessionController*> controller) {
	const auto isRu = IsRuLocale();
	Exd::Md3::AddSectionLabel(
		container,
		isRu
			? u"\u0421\u043E\u0445\u0440\u0430\u043D\u0435\u043D\u0438\u0435 \u0446\u0438\u0442\u0430\u0442 \u0443\u0434\u0430\u043B\u0451\u043D\u043D\u044B\u0445 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0439"_q
			: u"Deleted Reply Quotes"_q);

	const auto togglesCard = Exd::Md3::AddCard(container);
	Exd::Md3::AddCardToggle(
		togglesCard,
		isRu
			? u"\u0421\u043E\u0445\u0440\u0430\u043D\u044F\u0442\u044C \u0446\u0438\u0442\u0430\u0442\u044B \u0443\u0434\u0430\u043B\u0451\u043D\u043D\u044B\u0445 \u043E\u0442\u0432\u0435\u0442\u043E\u0432"_q
			: u"Preserve Deleted Reply Quotes"_q,
		DeletedReplyQuoteEnabled(),
		[](bool checked) { SetDeletedReplyQuoteEnabled(checked); });
	Exd::Md3::AddCardToggle(
		togglesCard,
		isRu
			? u"\u0426\u0438\u0442\u0438\u0440\u043E\u0432\u0430\u0442\u044C \u0443\u0434\u0430\u043B\u0451\u043D\u043D\u044B\u0435 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F \u0432 \u043D\u043E\u0432\u044B\u0445 \u043E\u0442\u0432\u0435\u0442\u0430\u0445"_q
			: u"Quote Deleted Messages in New Replies"_q,
		ReplyToDeletedAsQuoteEnabled(),
		[](bool checked) { SetReplyToDeletedAsQuoteEnabled(checked); });

	Ui::AddSkip(container, style::ConvertScale(4));
	Ui::AddDividerText(
		container,
		rpl::single(isRu
			? u"\u0421\u043E\u0445\u0440\u0430\u043D\u044F\u0435\u0442 \u0444\u0440\u0430\u0433\u043C\u0435\u043D\u0442 \u0438 \u0438\u043C\u044F \u043E\u0442\u043F\u0440\u0430\u0432\u0438\u0442\u0435\u043B\u044F \u0432 \u043E\u0442\u0432\u0435\u0442\u0430\u0445 \u043D\u0430 \u0443\u0434\u0430\u043B\u0451\u043D\u043D\u044B\u0435 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F."_q
			: u"Retains the original snippet and sender name in replies to deleted messages, and quotes them in new replies."_q));

	Ui::AddSkip(container, style::ConvertScale(6));
	const auto accountId = controller->session().userId().bare;
	const auto cacheWrap = container->add(object_ptr<Ui::VerticalLayout>(container));
	const auto weakContainer = QPointer<Ui::VerticalLayout>(container);
	const auto weakCache = QPointer<Ui::VerticalLayout>(cacheWrap);
	const auto weakController = base::make_weak(controller);
	const auto rebuildCache = container->lifetime().make_state<Fn<void()>>();
	*rebuildCache = [=] {
		if (!weakCache) {
			return;
		}
		weakCache->clear();
		const auto cacheCard = Exd::Md3::AddCard(weakCache);
		const auto count = RetainedQuotesCount(accountId);
		Exd::Md3::AddCardRow(
			cacheCard,
			isRu
				? u"\u041E\u0447\u0438\u0441\u0442\u0438\u0442\u044C \u043A\u044D\u0448 \u0441\u043E\u0445\u0440\u0430\u043D\u0451\u043D\u043D\u044B\u0445 \u0446\u0438\u0442\u0430\u0442"_q
				: u"Clear Preserved Quotes Cache"_q,
			(isRu
				? u"\u0421\u043E\u0445\u0440\u0430\u043D\u0435\u043D\u043E \u0432 \u043A\u044D\u0448\u0435: %1"_q
				: u"Preserved quotes in cache: %1"_q).arg(count),
			[=] {
				ClearRetainedQuotes(accountId);
				if (weakCache && *rebuildCache) {
					(*rebuildCache)();
				}
				if (const auto c = weakController.get()) {
					c->showToast(isRu
						? u"\u041A\u044D\u0448 \u0441\u043E\u0445\u0440\u0430\u043D\u0451\u043D\u043D\u044B\u0445 \u0446\u0438\u0442\u0430\u0442 \u043E\u0447\u0438\u0449\u0435\u043D."_q
						: u"Preserved quotes cache cleared."_q);
				}
			});
		if (weakContainer && weakContainer->width() > 0) {
			weakCache->resizeToWidth(weakContainer->width());
		}
	};
	(*rebuildCache)();
}

void SetupSettings(
		not_null<Ui::VerticalLayout*> container,
		not_null<Window::SessionController*> controller) {
	const auto isRu = IsRuLocale();
	Exd::Md3::AddSectionLabel(
		container,
		isRu
			? u"\u0414\u043E\u043F\u043E\u043B\u043D\u0438\u0442\u0435\u043B\u044C\u043D\u044B\u0435 \u0444\u0443\u043D\u043A\u0446\u0438\u0438 \u0447\u0430\u0442\u0430"_q
			: u"Chat Extras & Gestures"_q);
	const auto card = Exd::Md3::AddCard(container);
	Exd::Md3::AddCardRow(
		card,
		isRu
			? u"\u0414\u0432\u043E\u0439\u043D\u043E\u0439 \u043A\u043B\u0438\u043A, \u0446\u0438\u0442\u0430\u0442\u044B, \u0437\u0430\u043A\u043B\u0430\u0434\u043A\u0438 \u0438 \u0444\u0438\u043B\u044C\u0442\u0440\u044B"_q
			: u"Double-Tap, Quotes, Bookmarks & Filters"_q,
		isRu
			? u"\u041D\u0430\u0441\u0442\u0440\u043E\u0439\u043A\u0438 \u0436\u0435\u0441\u0442\u043E\u0432, \u043B\u043E\u043A\u0430\u043B\u044C\u043D\u044B\u0445 \u0438\u043C\u0451\u043D \u0438 regex-\u0444\u0438\u043B\u044C\u0442\u0440\u043E\u0432"_q
			: u"Configure gestures, local aliases, bookmarks and regex filters"_q,
		[=] { ShowSettingsBox(controller); });
}


namespace {

struct BookmarkStore {
	bool loaded = false;
	uint64 accountId = 0;
	std::vector<MessageBookmark> items;
};

BookmarkStore &GetBookmarkStore() {
	static BookmarkStore store;
	return store;
}

[[nodiscard]] QString BookmarksFilePath(uint64 accountId) {
	const auto dirPath = QStandardPaths::writableLocation(
		QStandardPaths::AppDataLocation) + u"/molten_bookmarks"_q;
	QDir().mkpath(dirPath);
	return dirPath + u"/acc_%1.json"_q.arg(accountId);
}

void EnsureBookmarksLoaded(uint64 accountId) {
	auto &store = GetBookmarkStore();
	if (store.loaded && store.accountId == accountId) {
		return;
	}
	store.loaded = true;
	store.accountId = accountId;
	store.items.clear();
	QFile f(BookmarksFilePath(accountId));
	if (!f.open(QIODevice::ReadOnly)) {
		return;
	}
	const auto doc = QJsonDocument::fromJson(f.readAll());
	if (!doc.isArray()) {
		return;
	}
	for (const auto &v : doc.array()) {
		const auto o = v.toObject();
		MessageBookmark bm;
		bm.peerId = o.value(u"peerId"_q).toString().toULongLong();
		bm.msgId = o.value(u"msgId"_q).toString().toLongLong();
		bm.chatTitle = o.value(u"chatTitle"_q).toString();
		bm.authorName = o.value(u"authorName"_q).toString();
		bm.snippet = o.value(u"snippet"_q).toString();
		bm.savedAt = o.value(u"savedAt"_q).toVariant().toLongLong();
		if (bm.peerId != 0 && bm.msgId != 0) {
			store.items.push_back(std::move(bm));
		}
	}
}

void SaveBookmarks(uint64 accountId) {
	const auto &store = GetBookmarkStore();
	QJsonArray arr;
	for (const auto &bm : store.items) {
		QJsonObject o;
		o.insert(u"peerId"_q, QString::number(bm.peerId));
		o.insert(u"msgId"_q, QString::number(bm.msgId));
		o.insert(u"chatTitle"_q, bm.chatTitle);
		o.insert(u"authorName"_q, bm.authorName);
		o.insert(u"snippet"_q, bm.snippet);
		o.insert(u"savedAt"_q, qint64(bm.savedAt));
		arr.push_back(o);
	}
	QSaveFile sf(BookmarksFilePath(accountId));
	if (sf.open(QIODevice::WriteOnly)) {
		sf.write(QJsonDocument(arr).toJson(QJsonDocument::Compact));
		sf.commit();
	}
}


} // namespace

bool IsBookmarked(FullMsgId id, uint64 accountId) {
	const auto acc = ResolveAccountId(accountId);
	EnsureBookmarksLoaded(acc);
	const auto &items = GetBookmarkStore().items;
	const auto p = uint64(id.peer.value);
	const auto m = int64(id.msg.bare);
	return std::any_of(items.begin(), items.end(), [&](const MessageBookmark &bm) {
		return bm.peerId == p && bm.msgId == m;
	});
}

bool ToggleBookmark(not_null<const HistoryItem*> item) {
	const auto acc = item->history()->session().userId().bare;
	EnsureBookmarksLoaded(acc);
	auto &items = GetBookmarkStore().items;
	const auto fullId = item->fullId();
	const auto p = uint64(fullId.peer.value);
	const auto m = int64(fullId.msg.bare);
	const auto it = std::find_if(items.begin(), items.end(), [&](const MessageBookmark &bm) {
		return bm.peerId == p && bm.msgId == m;
	});
	if (it != items.end()) {
		items.erase(it);
		SaveBookmarks(acc);
		return false;
	}
	MessageBookmark bm;
	bm.peerId = p;
	bm.msgId = m;
	bm.chatTitle = item->history()->peer->name();
	bm.authorName = item->from() ? item->from()->name() : bm.chatTitle;
	auto rawText = item->originalText().text.simplified();
	if (rawText.isEmpty()) {
		rawText = u"[Media]"_q;
	} else if (rawText.size() > 140) {
		rawText = rawText.left(137) + u"..."_q;
	}
	bm.snippet = rawText;
	bm.savedAt = QDateTime::currentSecsSinceEpoch();
	items.insert(items.begin(), std::move(bm));
	if (items.size() > 1000) {
		items.resize(1000);
	}
	SaveBookmarks(acc);
	return true;
}

void RemoveBookmark(FullMsgId id, uint64 accountId) {
	const auto acc = ResolveAccountId(accountId);
	EnsureBookmarksLoaded(acc);
	auto &items = GetBookmarkStore().items;
	const auto p = uint64(id.peer.value);
	const auto m = int64(id.msg.bare);
	items.erase(
		std::remove_if(items.begin(), items.end(), [&](const MessageBookmark &bm) {
			return bm.peerId == p && bm.msgId == m;
		}),
		items.end());
	SaveBookmarks(acc);
}

std::vector<MessageBookmark> AllBookmarks(uint64 accountId) {
	const auto acc = ResolveAccountId(accountId);
	EnsureBookmarksLoaded(acc);
	return GetBookmarkStore().items;
}

size_t BookmarksCount(uint64 accountId) {
	const auto acc = ResolveAccountId(accountId);
	EnsureBookmarksLoaded(acc);
	return GetBookmarkStore().items.size();
}

void ClearBookmarks(uint64 accountId) {
	const auto acc = ResolveAccountId(accountId);
	EnsureBookmarksLoaded(acc);
	GetBookmarkStore().items.clear();
	SaveBookmarks(acc);
}

void ShowBookmarksBox(not_null<Window::SessionController*> controller) {
	const auto isRu = Lang::LanguageIdOrDefault(Lang::Id()).startsWith(u"ru"_q);
	const auto acc = controller->session().userId().bare;
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"Локальные закладки"_q
			: u"Local Message Bookmarks"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto container = box->verticalLayout();
		const auto weakBox = base::make_weak(box.get());
		const auto weakController = base::make_weak(controller);
		const auto list = AllBookmarks(acc);
		if (list.empty()) {
			const auto card = Exd::Md3::AddCard(container, 12);
			card->add(
				object_ptr<Ui::FlatLabel>(
					card,
					rpl::single(isRu
						? u"Закладок пока нет. Добавьте сообщение через контекстное меню."_q
						: u"No bookmarks yet. Right-click any message to bookmark it locally."_q),
					st::boxDividerLabel),
				style::margins(
					style::ConvertScale(16),
					style::ConvertScale(6),
					style::ConvertScale(16),
					style::ConvertScale(6)));
		} else {
			std::map<uint64, std::vector<MessageBookmark>> grouped;
			std::vector<uint64> peerOrder;
			for (const auto &bm : list) {
				if (grouped.find(bm.peerId) == grouped.end()) {
					peerOrder.push_back(bm.peerId);
				}
				grouped[bm.peerId].push_back(bm);
			}
			for (const auto peerRaw : peerOrder) {
				const auto &group = grouped[peerRaw];
				const auto title = group.front().chatTitle.isEmpty()
					? u"Chat %1"_q.arg(peerRaw)
					: group.front().chatTitle;
				Exd::Md3::AddSectionLabel(container, title);
				const auto card = Exd::Md3::AddCard(container);
				for (const auto &bm : group) {
					Exd::Md3::AddCardRow(
						card,
						bm.authorName.isEmpty() ? title : bm.authorName,
						bm.snippet,
						[=] {
							if (const auto c = weakController.get()) {
								c->showPeerHistory(
									PeerId(bm.peerId),
									Window::SectionShow::Way::Forward,
									MsgId(bm.msgId));
							}
							if (const auto b = weakBox.get()) {
								b->closeBox();
							}
						});
				}
			}
			box->addLeftButton(
				rpl::single(isRu ? u"Очистить все"_q : u"Clear All"_q),
				[=] {
					ClearBookmarks(acc);
					if (const auto c = weakController.get()) {
						c->showToast(isRu ? u"Закладки очищены"_q : u"Bookmarks cleared"_q);
					}
					if (const auto b = weakBox.get()) {
						b->closeBox();
					}
				});
		}
		Ui::AddSkip(container, style::ConvertScale(8));
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

namespace {

struct AccountLocalNames {
	bool loaded = false;
	std::map<uint64, QString> names;
};

struct LocalNamesStore {
	std::map<uint64, AccountLocalNames> accounts;
};

LocalNamesStore &GetLocalNamesStore() {
	static LocalNamesStore store;
	return store;
}

[[nodiscard]] QString LocalNamesPath(uint64 accountId) {
	const auto dirPath = QStandardPaths::writableLocation(
		QStandardPaths::AppDataLocation) + u"/molten_local_names"_q;
	QDir().mkpath(dirPath);
	return dirPath + u"/acc_%1.json"_q.arg(accountId);
}

AccountLocalNames &EnsureLocalNamesLoaded(uint64 accountId) {
	auto &entry = GetLocalNamesStore().accounts[accountId];
	if (entry.loaded) {
		return entry;
	}
	entry.loaded = true;
	entry.names.clear();
	if (!QCoreApplication::instance()) {
		return entry;
	}
	QFile f(LocalNamesPath(accountId));
	if (!f.open(QIODevice::ReadOnly)) {
		return entry;
	}
	const auto obj = QJsonDocument::fromJson(f.readAll()).object();
	for (auto it = obj.begin(); it != obj.end(); ++it) {
		const auto id = it.key().toULongLong();
		const auto val = it.value().toString().trimmed();
		if (id != 0 && !val.isEmpty()) {
			entry.names[id] = val;
		}
	}
	return entry;
}

void SaveLocalNames(uint64 accountId) {
	const auto &entry = EnsureLocalNamesLoaded(accountId);
	QJsonObject obj;
	for (const auto &[id, name] : entry.names) {
		obj.insert(QString::number(id), name);
	}
	QSaveFile sf(LocalNamesPath(accountId));
	if (sf.open(QIODevice::WriteOnly)) {
		sf.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
		sf.commit();
	}
}

struct CompiledRegexRule {
	RegexFilterRule rule;
	QRegularExpression regex;
};

struct AccountRegexFilters {
	bool loaded = false;
	std::vector<CompiledRegexRule> rules;
};

struct RegexFiltersStore {
	std::map<uint64, AccountRegexFilters> accounts;
};

RegexFiltersStore &GetRegexFiltersStore() {
	static RegexFiltersStore store;
	return store;
}

[[nodiscard]] QString RegexFiltersPath(uint64 accountId) {
	const auto dirPath = QStandardPaths::writableLocation(
		QStandardPaths::AppDataLocation) + u"/molten_regex_filters"_q;
	QDir().mkpath(dirPath);
	return dirPath + u"/acc_%1.json"_q.arg(accountId);
}

AccountRegexFilters &EnsureRegexFiltersLoaded(uint64 accountId) {
	auto &entry = GetRegexFiltersStore().accounts[accountId];
	if (entry.loaded) {
		return entry;
	}
	entry.loaded = true;
	entry.rules.clear();
	if (!QCoreApplication::instance()) {
		return entry;
	}
	QFile f(RegexFiltersPath(accountId));
	if (!f.open(QIODevice::ReadOnly)) {
		return entry;
	}
	for (const auto &v : QJsonDocument::fromJson(f.readAll()).array()) {
		const auto o = v.toObject();
		RegexFilterRule r;
		r.pattern = o.value(u"pattern"_q).toString();
		r.peerId = o.value(u"peerId"_q).toString().toULongLong();
		r.enabled = o.value(u"enabled"_q).toBool(true);
		if (!r.pattern.isEmpty()) {
			QRegularExpression re(
				r.pattern,
				QRegularExpression::CaseInsensitiveOption);
			entry.rules.push_back({ std::move(r), std::move(re) });
		}
	}
	return entry;
}

void SaveRegexFilters(uint64 accountId) {
	const auto &entry = EnsureRegexFiltersLoaded(accountId);
	QJsonArray arr;
	for (const auto &item : entry.rules) {
		const auto &r = item.rule;
		QJsonObject o;
		o.insert(u"pattern"_q, r.pattern);
		o.insert(u"peerId"_q, QString::number(r.peerId));
		o.insert(u"enabled"_q, r.enabled);
		arr.push_back(o);
	}
	QSaveFile sf(RegexFiltersPath(accountId));
	if (sf.open(QIODevice::WriteOnly)) {
		sf.write(QJsonDocument(arr).toJson(QJsonDocument::Compact));
		sf.commit();
	}
}

void NotifyPeerNameChanged(
		not_null<Window::SessionController*> controller,
		uint64 peerRaw) {
	if (const auto peer = controller->session().data().peerLoaded(PeerId(peerRaw))) {
		controller->session().changes().peerUpdated(
			peer,
			Data::PeerUpdate::Flag::Name);
	}
	Exd::Md3::RepaintAll();
}

} // namespace

const QString *LocalNamePtr(uint64 peerId, uint64 accountId) {
	if (peerId == 0 || !QCoreApplication::instance()) {
		return nullptr;
	}
	const auto acc = ResolveAccountId(accountId);
	const auto &m = EnsureLocalNamesLoaded(acc).names;
	const auto it = m.find(peerId);
	return (it != m.end() && !it->second.isEmpty()) ? &it->second : nullptr;
}

QString LocalNameFor(uint64 peerId, uint64 accountId) {
	if (const auto ptr = LocalNamePtr(peerId, accountId)) {
		return *ptr;
	}
	return QString();
}

void SetLocalName(uint64 peerId, const QString &alias, uint64 accountId) {
	const auto acc = ResolveAccountId(accountId);
	auto &names = EnsureLocalNamesLoaded(acc).names;
	const auto trimmed = alias.trimmed();
	if (trimmed.isEmpty()) {
		names.erase(peerId);
	} else {
		names[peerId] = trimmed;
	}
	SaveLocalNames(acc);
}

void ClearLocalName(uint64 peerId, uint64 accountId) {
	SetLocalName(peerId, QString(), accountId);
}

void ShowLocalNameBox(
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer) {
	const auto isRu = IsRuLocale();
	const auto peerId = peer->id.value;
	const auto acc = controller->session().userId().bare;
	const auto currentAlias = LocalNameFor(peerId, acc);
	const auto placeholder = currentAlias.isEmpty()
		? peer->name()
		: (isRu
			? u"\u041B\u043E\u043A\u0430\u043B\u044C\u043D\u043E\u0435 \u0438\u043C\u044F (\u043F\u0443\u0441\u0442\u043E \u0434\u043B\u044F \u0441\u0431\u0440\u043E\u0441\u0430)"_q
			: u"Local alias (leave empty to reset)"_q);
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu ? u"Локальное имя"_q : u"Local Name (Alias)"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });
		const auto container = box->verticalLayout();
		const auto card = Exd::Md3::AddCard(container, 8);
		const auto field = card->add(
			object_ptr<Ui::InputField>(
				card,
				st::defaultInputField,
				rpl::single(placeholder),
				currentAlias),
			style::margins(
				style::ConvertScale(16),
				style::ConvertScale(4),
				style::ConvertScale(16),
				style::ConvertScale(8)));
		Ui::AddSkip(container, style::ConvertScale(6));
		Ui::AddDividerText(
			container,
			rpl::single(isRu
				? u"Переопределяет отображаемое имя только на этом устройстве."_q
				: u"Overrides the displayed name locally on this device only."_q));
		box->setFocusCallback([=] { field->setFocusFast(); });
		const auto save = [=] {
			SetLocalName(peerId, field->getLastText(), acc);
			NotifyPeerNameChanged(controller, peerId);
			controller->showToast(field->getLastText().trimmed().isEmpty()
				? (isRu ? u"Локальное имя сброшено"_q : u"Local name cleared"_q)
				: (isRu ? u"Локальное имя сохранено"_q : u"Local name saved"_q));
			box->closeBox();
		};
		field->submits() | rpl::on_next(save, field->lifetime());
		box->addButton(tr::lng_settings_save(), save);
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

void ShowLocalNamesManagerBox(not_null<Window::SessionController*> controller) {
	const auto isRu = IsRuLocale();
	const auto acc = controller->session().userId().bare;
	const auto snapshot = EnsureLocalNamesLoaded(acc).names;
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu ? u"Локальные имена (алиасы)"_q : u"Local Names (Aliases)"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });
		const auto container = box->verticalLayout();
		if (snapshot.empty()) {
			const auto card = Exd::Md3::AddCard(container, 12);
			card->add(
				object_ptr<Ui::FlatLabel>(
					card,
					rpl::single(isRu
						? u"Локальных имён пока нет. Задайте алиас через контекстное меню чата."_q
						: u"No local aliases yet. Right-click a chat to assign a local name."_q),
					st::boxDividerLabel),
				style::margins(
					style::ConvertScale(16),
					style::ConvertScale(6),
					style::ConvertScale(16),
					style::ConvertScale(6)));
		} else {
			Exd::Md3::AddSectionLabel(
				container,
				isRu ? u"Нажмите на строку, чтобы сбросить алиас"_q : u"Click a row to reset alias"_q);
			const auto card = Exd::Md3::AddCard(container);
			for (const auto &[peerRaw, alias] : snapshot) {
				const auto peer = controller->session().data().peerLoaded(PeerId(peerRaw));
				const auto subtitle = (peer && !peer->username().isEmpty())
					? (u"@"_q + peer->username())
					: u"ID %1"_q.arg(peerRaw);
				Exd::Md3::AddCardRow(
					card,
					alias,
					subtitle,
					[=] {
						ClearLocalName(peerRaw, acc);
						NotifyPeerNameChanged(controller, peerRaw);
						controller->showToast(isRu ? u"Алиас удалён"_q : u"Alias removed"_q);
						box->closeBox();
						ShowLocalNamesManagerBox(controller);
					},
					isRu ? u"Сбросить"_q : u"Reset"_q);
			}
		}
		Ui::AddSkip(container, style::ConvertScale(8));
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

std::vector<RegexFilterRule> AllRegexFilters(uint64 accountId) {
	const auto acc = ResolveAccountId(accountId);
	const auto &compiled = EnsureRegexFiltersLoaded(acc).rules;
	auto result = std::vector<RegexFilterRule>();
	result.reserve(compiled.size());
	for (const auto &item : compiled) {
		result.push_back(item.rule);
	}
	return result;
}

bool AddRegexFilter(const QString &pattern, uint64 peerId, uint64 accountId) {
	const auto trimmed = pattern.trimmed();
	if (trimmed.isEmpty()) {
		return false;
	}
	QRegularExpression re(trimmed, QRegularExpression::CaseInsensitiveOption);
	if (!re.isValid()) {
		return false;
	}
	const auto acc = ResolveAccountId(accountId);
	EnsureRegexFiltersLoaded(acc).rules.push_back({
		RegexFilterRule{ trimmed, peerId, true },
		std::move(re),
	});
	SaveRegexFilters(acc);
	return true;
}

void RemoveRegexFilter(int index, uint64 accountId) {
	const auto acc = ResolveAccountId(accountId);
	auto &rules = EnsureRegexFiltersLoaded(acc).rules;
	if (index >= 0 && index < int(rules.size())) {
		rules.erase(rules.begin() + index);
		SaveRegexFilters(acc);
	}
}

bool HasRegexFilters(uint64 accountId) {
	if (!QCoreApplication::instance()) {
		return false;
	}
	const auto acc = ResolveAccountId(accountId);
	const auto &rules = EnsureRegexFiltersLoaded(acc).rules;
	for (const auto &item : rules) {
		if (item.rule.enabled && item.regex.isValid()) {
			return true;
		}
	}
	return false;
}

bool MatchesRegexFilter(uint64 peerId, const QString &text, uint64 accountId) {
	if (text.isEmpty() || !QCoreApplication::instance()) {
		return false;
	}
	const auto acc = ResolveAccountId(accountId);
	const auto &rules = EnsureRegexFiltersLoaded(acc).rules;
	for (const auto &item : rules) {
		const auto &r = item.rule;
		if (!r.enabled || (r.peerId != 0 && r.peerId != peerId)) {
			continue;
		}
		if (item.regex.isValid() && item.regex.match(text).hasMatch()) {
			return true;
		}
	}
	return false;
}

void ShowRegexFiltersBox(not_null<Window::SessionController*> controller) {
	const auto isRu = IsRuLocale();
	const auto acc = controller->session().userId().bare;
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu ? u"Regex-фильтры сообщений"_q : u"Regex Message Filters"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });
		const auto container = box->verticalLayout();
		const auto rules = AllRegexFilters(acc);

		Exd::Md3::AddSectionLabel(container, isRu ? u"Новое правило"_q : u"New Rule"_q);
		const auto inputCard = Exd::Md3::AddCard(container, 8);
		const auto patternField = inputCard->add(
			object_ptr<Ui::InputField>(
				inputCard,
				st::defaultInputField,
				rpl::single(isRu ? u"Регулярное выражение (напр. \\bspam\\b)"_q : u"Regular expression (e.g. \\bspam\\b)"_q)),
			style::margins(
				style::ConvertScale(16),
				style::ConvertScale(4),
				style::ConvertScale(16),
				style::ConvertScale(8)));
		const auto submitRule = [=] {
			if (AddRegexFilter(patternField->getLastText(), 0, acc)) {
				Exd::Md3::RepaintAll();
				controller->showToast(isRu ? u"Фильтр добавлен"_q : u"Regex filter added"_q);
				box->closeBox();
				ShowRegexFiltersBox(controller);
			} else {
				controller->showToast(isRu ? u"Некорректное регулярное выражение"_q : u"Invalid regular expression"_q);
			}
		};
		patternField->submits() | rpl::on_next(submitRule, patternField->lifetime());
		Ui::AddSkip(container, style::ConvertScale(6));
		const auto actionCard = Exd::Md3::AddCard(container);
		Exd::Md3::AddCardRow(
			actionCard,
			isRu ? u"Добавить глобальный фильтр"_q : u"Add Global Regex Filter"_q,
			isRu ? u"Скрывать подходящие сообщения во всех чатах"_q : u"Hide matching messages in all chats"_q,
			submitRule);

		if (!rules.empty()) {
			Exd::Md3::AddSectionLabel(
				container,
				isRu ? u"Активные правила (нажмите для удаления)"_q : u"Active Rules (click to remove)"_q);
			const auto listCard = Exd::Md3::AddCard(container);
			for (int i = 0; i < int(rules.size()); ++i) {
				const auto &r = rules[i];
				const auto scope = (r.peerId == 0)
					? (isRu ? u"Глобальный"_q : u"Global"_q)
					: (isRu ? u"Чат %1"_q.arg(r.peerId) : u"Chat %1"_q.arg(r.peerId));
				Exd::Md3::AddCardRow(
					listCard,
					r.pattern,
					scope,
					[=] {
						RemoveRegexFilter(i, acc);
						Exd::Md3::RepaintAll();
						box->closeBox();
						ShowRegexFiltersBox(controller);
					},
					isRu ? u"Удалить"_q : u"Remove"_q);
			}
		}
		Ui::AddSkip(container, style::ConvertScale(8));
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowSettingsBox(not_null<Window::SessionController*> controller) {
	const auto isRu = IsRuLocale();
	const auto acc = controller->session().userId().bare;
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setWidth(Exd::Md3::BoxWidth());
		box->setTitle(rpl::single(isRu
			? u"\u0427\u0430\u0442: \u0436\u0435\u0441\u0442\u044B, \u0437\u0430\u043A\u043B\u0430\u0434\u043A\u0438 \u0438 \u0444\u0438\u043B\u044C\u0442\u0440\u044B"_q
			: u"Chat Extras & Gestures"_q));
		box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

		const auto container = box->verticalLayout();
		Exd::Md3::AddSectionLabel(
			container,
			isRu
				? u"\u0418\u043D\u0441\u0442\u0440\u0443\u043C\u0435\u043D\u0442\u044B \u0438 \u043F\u0440\u0438\u0432\u0430\u0442\u043D\u043E\u0441\u0442\u044C"_q
				: u"Tools & Privacy"_q);
		const auto toolsCard = Exd::Md3::AddCard(container);
		const auto bmCount = BookmarksCount(acc);
		const auto namesCount = EnsureLocalNamesLoaded(acc).names.size();
		const auto regexCount = AllRegexFilters(acc).size();
		Exd::Md3::AddCardRow(
			toolsCard,
			isRu ? u"\u041B\u043E\u043A\u0430\u043B\u044C\u043D\u044B\u0435 \u0437\u0430\u043A\u043B\u0430\u0434\u043A\u0438"_q : u"Local Message Bookmarks"_q,
			isRu ? u"\u0421\u043E\u0445\u0440\u0430\u043D\u0451\u043D\u043D\u044B\u0435 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u044F \u043D\u0430 \u044D\u0442\u043E\u043C \u0443\u0441\u0442\u0440\u043E\u0439\u0441\u0442\u0432\u0435"_q : u"Messages bookmarked locally on this device"_q,
			[=] { ShowBookmarksBox(controller); },
			bmCount ? QString::number(bmCount) : QString(),
			QColor(),
			QColor(),
			false,
			&st::menuIconSavedMessages);
		Exd::Md3::AddCardRow(
			toolsCard,
			isRu ? u"\u041B\u043E\u043A\u0430\u043B\u044C\u043D\u044B\u0435 \u0438\u043C\u0435\u043D\u0430 (\u0430\u043B\u0438\u0430\u0441\u044B)"_q : u"Local Names (Aliases)"_q,
			isRu ? u"\u041F\u0435\u0440\u0435\u0438\u043C\u0435\u043D\u043E\u0432\u0430\u043D\u0438\u0435 \u043A\u043E\u043D\u0442\u0430\u043A\u0442\u043E\u0432 \u0438 \u0447\u0430\u0442\u043E\u0432 \u043B\u043E\u043A\u0430\u043B\u044C\u043D\u043E"_q : u"Custom local display names for chats and contacts"_q,
			[=] { ShowLocalNamesManagerBox(controller); },
			namesCount ? QString::number(namesCount) : QString(),
			QColor(),
			QColor(),
			false,
			&st::menuIconEdit);
		Exd::Md3::AddCardRow(
			toolsCard,
			isRu ? u"Regex-\u0444\u0438\u043B\u044C\u0442\u0440\u044B \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0439"_q : u"Regex Message Filters"_q,
			isRu ? u"\u0421\u043A\u0440\u044B\u0442\u0438\u0435 \u0441\u043F\u0430\u043C\u0430 \u0438 \u0441\u043E\u043E\u0431\u0449\u0435\u043D\u0438\u0439 \u043F\u043E \u0448\u0430\u0431\u043B\u043E\u043D\u0443"_q : u"Hide spam and unwanted messages by regex pattern"_q,
			[=] { ShowRegexFiltersBox(controller); },
			regexCount ? QString::number(regexCount) : QString(),
			QColor(),
			QColor(),
			false,
			&st::menuIconInfo);

		AddDoubleTapSettings(container, controller);
		AddDeletedReplyQuoteSettings(container, controller);

		Ui::AddSkip(container, style::ConvertScale(8));
		box->addButton(tr::lng_close(), [=] {
			box->closeBox();
		});
	}));
}

} // namespace Exd::ChatExtras
