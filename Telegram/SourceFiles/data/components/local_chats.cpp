#include "data/components/local_chats.h"
#include "data/data_channel.h"
#include "history/history_item.h"
#include "history/view/history_view_element.h"
#include "base/flat_set.h"

#include "core/chat_options.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history.h"
#include "main/main_session.h"
#include "storage/serialize_common.h"
#include "storage/storage_account.h"

namespace Data {
namespace {

using EnhancedSettings::ChatOption;
using EnhancedSettings::Enabled;
constexpr auto kPins = std::string_view("extra_local_pins");
constexpr auto kPositions = std::string_view("chat_reading_positions");
constexpr auto kSaveDelay = crl::time(1000);

template <typename List>
void Read(not_null<Session*> owner, std::string_view key, List &list) {
	auto &session = owner->session();
	const auto bytes = session.local().readPref<QByteArray>(key);
	if (bytes.isEmpty()) {
		return;
	}
	auto stream = Serialize::ByteArrayReader(bytes);
	auto user = quint64();
	auto count = quint32();
	stream >> user >> count;
	if (!stream.ok()
		|| user != SerializePeerId(session.userPeerId())
		|| count > LocalChats::kLimit) {
		return;
	}
	auto entries = List();
	auto ids = base::flat_set<PeerId>();
	for (auto i = 0U; i != count; ++i) {
		auto id = quint64();
		stream >> id;
		const auto peer = DeserializePeerId(id);
		if (!stream.ok() || !peer || !ids.emplace(peer).second) {
			return;
		}
		if constexpr (std::is_same_v<typename List::value_type, PeerId>) {
			entries.push_back(peer);
		} else {
			auto message = qint64();
			auto date = qint32();
			auto shift = qint32();
			stream >> message >> date >> shift;
			if (!stream.ok() || !IsServerMsgId(MsgId(message)) || date <= 0) {
				return;
			}
			entries.push_back({ peer, MsgId(message), date, shift });
		}
	}
	if (stream.atEnd()) {
		list = std::move(entries);
	}
}

template <typename List>
void Write(not_null<Session*> owner, std::string_view key, const List &list) {
	auto &session = owner->session();
	if (list.empty()) {
		session.local().clearPref(key);
		return;
	}
	auto stream = Serialize::ByteArrayWriter();
	stream << SerializePeerId(session.userPeerId()) << quint32(list.size());
	for (const auto &entry : list) {
		if constexpr (std::is_same_v<typename List::value_type, PeerId>) {
			stream << SerializePeerId(entry);
		} else {
			stream << SerializePeerId(entry.peer) << qint64(entry.msg.bare)
				<< qint32(entry.date) << qint32(entry.shift);
		}
	}
	session.local().writePref<QByteArray>(key, std::move(stream).result());
}

} // namespace

LocalChats::LocalChats(not_null<Session*> owner)
: _owner(owner)
, _save([=] { Write(_owner, kPositions, _positions); }) {
	Read(_owner, kPins, _pins);
	if (Enabled(ChatOption::Reading)) {
		Read(_owner, kPositions, _positions);
	}
}

void LocalChats::start() {
	EnhancedSettings::ChatOptionValue(
		ChatOption::LocalPins
	) | rpl::on_next([=] { refreshPins(); }, _lifetime);

	EnhancedSettings::ChatOptionValue(
		ChatOption::Reading
	) | rpl::on_next([=](bool enabled) {
		if (!enabled) {
			_save.cancel();
			_positions.clear();
			_owner->session().local().clearPref(kPositions);
		}
	}, _lifetime);
}

int LocalChats::pinIndex(PeerId id) const {
	const auto i = _indices.find(id);
	return (i == _indices.end()) ? 0 : i->second;
}

const std::vector<PeerId> &LocalChats::pins() const {
	return _pins;
}

rpl::producer<> LocalChats::pinsValue() const {
	return rpl::single(rpl::empty) | rpl::then(_changes.events());
}

bool LocalChats::canPin(not_null<History*> history) const {
	const auto channel = history->peer->asChannel();
	return Enabled(ChatOption::LocalPins)
		&& !history->fixedOnTopIndex()
		&& (!channel || !channel->isCommunity());
}

bool LocalChats::pin(PeerId id) {
	if (_pins.size() >= kLimit || pinIndex(id)) {
		return false;
	}
	_pins.insert(_pins.begin(), id);
	savePins();
	return true;
}

void LocalChats::unpin(PeerId id) {
	if (std::erase(_pins, id)) {
		savePins();
	}
}

void LocalChats::clearPins() {
	_pins.clear();
	savePins();
}

void LocalChats::savePins() {
	Write(_owner, kPins, _pins);
	refreshPins();
	_changes.fire({});
}

void LocalChats::refreshPins() {
	auto was = base::take(_indices);
	if (Enabled(ChatOption::LocalPins)) {
		for (auto i = 0; i != int(_pins.size()); ++i) {
			_indices.emplace(_pins[i], i + 1);
		}
	}
	const auto refresh = [&](PeerId id) {
		if (const auto history = _owner->historyLoaded(id)
			; history && !history->isPinnedDialog(FilterId())) {
			history->updateChatListSortPosition();
			history->updateChatListEntry();
		}
	};
	for (const auto &[id, index] : was) {
		if (index != pinIndex(id)) {
			refresh(id);
		}
	}
	for (const auto id : _pins) {
		if (!was.contains(id) && pinIndex(id)) {
			refresh(id);
		}
	}
}

void LocalChats::rememberScrollTop(not_null<History*> history, bool bottom) {
	if (!Enabled(ChatOption::Reading)) {
		return;
	}
	if (const auto view = history->scrollTopItem) {
		const auto item = view->data();
		remember(history, item->id, item->date(), history->scrollTopOffset);
	} else if (bottom && history->loadedAtBottom()) {
		remember(history, MsgId());
	}
}

void LocalChats::remember(
		not_null<History*> history,
		MsgId msg,
		TimeId date,
		int shift) {
	if (!Enabled(ChatOption::Reading)
		|| (msg && (!IsServerMsgId(msg) || date <= 0))) {
		return;
	}
	const auto peer = history->peer->id;
	const auto i = ranges::find(_positions, peer, &Position::peer);
	if (i == _positions.end() && !msg) {
		return;
	}
	const auto position = Position{ peer, msg, date, shift };
	if (msg && i != _positions.end() && i == _positions.begin()) {
		if (i->msg == msg && i->shift == shift && i->date == date) {
			return;
		}
		*i = position;
	} else {
		if (i != _positions.end()) {
			_positions.erase(i);
		}
		if (msg) {
			_positions.insert(_positions.begin(), position);
			if (_positions.size() > kLimit) {
				_positions.pop_back();
			}
		}
	}
	if (!_save.isActive()) {
		_save.callOnce(kSaveDelay);
	}
}

void LocalChats::flush() {
	if (_save.isActive()) {
		_save.cancel();
		Write(_owner, kPositions, _positions);
	}
}

LocalChats::Position LocalChats::restore(not_null<History*> history) const {
	if (!Enabled(ChatOption::Reading) || _positions.empty()) {
		return {};
	}
	const auto migrated = history->migrateFrom();
	if (history->scrollTopItem
		|| history->listScrollTopItemId
		|| (migrated && (migrated->scrollTopItem || migrated->listScrollTopItemId))
		|| !history->unreadCountKnown()
		|| history->unreadCount()
		|| (migrated && migrated->unreadCount())) {
		return {};
	}
	const auto i = ranges::find(_positions, history->peer->id, &Position::peer);
	return (i == _positions.end()) ? Position() : *i;
}

} // namespace Data
